#include "boot_store.h"
#include <array>
#include <charconv>
#include <cerrno>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace boot {
namespace {
constexpr char filename[] = "boot-profile.conf";
constexpr char temporary[] = ".boot-profile.new";
[[noreturn]] void fail(const char* what) { throw std::system_error(errno, std::generic_category(), what); }
void require(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
void secure(int fd, uid_t owner, bool directory, mode_t mode = 0) {
    struct stat st{};
    if (fstat(fd, &st)) fail("stat");
    require(st.st_uid == owner && !(st.st_mode & 0022) &&
            (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink == 1) &&
            (!mode || (st.st_mode & 07777) == mode), "Unsafe boot configuration");
}
int open_dir(int parent, uid_t owner) {
    secure(parent, owner, true);
    int fd = openat(parent, "zero-performance", O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    if (fd < 0 && errno != ENOENT) fail("open configuration directory");
    return fd;
}
bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 64 &&
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-$") == name.npos;
}
}
Fd::~Fd() { if (fd_ >= 0) close(fd_); }
void Fd::close_checked() {
    const int fd = fd_;
    fd_ = -1;
    if (close(fd)) fail("close boot profile");
}
void verify_system_paths() {
    for (const char* path : {"/etc", "/run", "/etc/zero-performance"}) {
        struct stat local{}, host{};
        const auto host_path = std::string("/proc/1/root") + path;
        if (stat(path, &local)) {
            if (std::string_view(path) == "/etc/zero-performance" && errno == ENOENT &&
                stat(host_path.c_str(), &host) < 0 && errno == ENOENT) continue;
            fail("system directory unavailable");
        }
        require(stat(host_path.c_str(), &host) == 0 && local.st_dev == host.st_dev &&
                local.st_ino == host.st_ino, "Private system directory");
    }
}
const cpufreq::Profile* config_target(int argc, const char* const argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "disable") return nullptr;
    if (argc == 3 && std::string_view(argv[1]) == "set") {
        if (auto* p = cpufreq::find_profile(argv[2])) return p;
    }
    throw std::invalid_argument("Expected disable or set PROFILE");
}
int open_etc() {
    int fd = open("/etc", O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail("open /etc");
    return fd;
}
uid_t parse_uid(std::string_view s) {
    uid_t uid{};
    auto parsed = std::from_chars(s.data(), s.data()+s.size(), uid);
    require(parsed.ec == std::errc{} && parsed.ptr == s.data()+s.size() &&
            uid && uid != static_cast<uid_t>(-1) && s == std::to_string(uid), "Invalid issuer UID");
    return uid;
}
std::string encode(const Preference& p) {
    if (!p.profile) return "v1 disabled\n";
    require(valid_name(p.account) && p.uid && p.uid != static_cast<uid_t>(-1), "Invalid issuer");
    return "v1 " + std::string(p.profile->id) + " " + std::to_string(p.uid) + " " + p.account + "\n";
}
Preference parse(std::string_view text) {
    if (text == "v1 disabled\n") return {};
    require(text.size() <= 128 && text.substr(0,3) == "v1 " && text.back() == '\n', "Invalid boot configuration");
    text.remove_prefix(3);
    text.remove_suffix(1);
    auto split = text.find(' ');
    auto* profile = cpufreq::find_profile(text.substr(0,split));
    require(profile && split != text.npos, "Unknown boot profile");
    text.remove_prefix(split+1);
    split = text.find(' ');
    require(split != text.npos && valid_name(text.substr(split+1)), "Invalid boot issuer");
    return {profile, parse_uid(text.substr(0,split)), std::string(text.substr(split+1))};
}
Store::Store(int parent, uid_t owner) : dir_(open_dir(parent, owner)), owner_(owner) {
    if (present()) secure(dir_.get(), owner, true);
}
Preference Store::read() const {
    if (!present()) return {};
    // Inspect type without opening a device/FIFO. Only administrators can change directory entries.
    struct stat st{};
    if (fstatat(dir_.get(), filename, &st, AT_SYMLINK_NOFOLLOW)) {
        if (errno == ENOENT) return {};
        fail("stat configuration");
    }
    require(S_ISREG(st.st_mode), "Invalid configuration file type");
    Fd fd(openat(dir_.get(), filename, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (fd.get() < 0) fail("open boot profile");
    secure(fd.get(), owner_, false, 0644);
    std::array<char,129> bytes{};
    size_t n = 0;
    while (n < bytes.size()) {
        auto r = ::read(fd.get(), bytes.data()+n, bytes.size()-n);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) fail("read boot profile");
        if (!r) break;
        n += static_cast<size_t>(r);
    }
    return parse({bytes.data(), n});
}
int Store::lock() const {
    require(present(), "Boot configuration directory missing");
    int fd = openat(dir_.get(), ".boot-profile.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0) fail("open boot lock");
    try {
        secure(fd, owner_, false, 0600);
        if (flock(fd, LOCK_EX | LOCK_NB)) fail("boot configuration busy");
    } catch (...) { close(fd); throw; }
    return fd;
}
void Store::replace_locked(const Preference& next) const {
    const auto text = encode(next);
    if (encode(read()) != text) {
        Fd fd(openat(dir_.get(), temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (fd.get() < 0) fail("create temporary configuration");
        try {
            if (write(fd.get(), text.data(), text.size()) != static_cast<ssize_t>(text.size()))
                throw std::runtime_error("Incomplete configuration write");
            if (fchmod(fd.get(), 0644) || fsync(fd.get())) fail("sync boot profile");
            fd.close_checked();
            if (renameat(dir_.get(), temporary, dir_.get(), filename)) fail("replace boot profile");
        } catch (...) { unlinkat(dir_.get(), temporary, 0); throw; }
    }
    if (fsync(dir_.get())) fail("sync configuration directory");
    require(encode(read()) == text, "Boot configuration readback failed");
}

std::string enrolled_account(uid_t uid) {
    auto* pw = getpwuid(uid);
    require(uid && pw && pw->pw_uid == uid, "Issuer account unavailable");
    std::string name = pw->pw_name;
    const auto primary = pw->pw_gid;
    require(valid_name(name), "Invalid issuer name");
    auto* runtime = getgrnam("zpm-tuning");
    require(runtime, "Runtime enrollment group missing");
    const gid_t rt = runtime->gr_gid;
    auto* persistence = getgrnam("zpm-boot-tuning");
    require(persistence && persistence->gr_gid != rt, "Boot enrollment group missing or aliased");
    const gid_t bt = persistence->gr_gid;
    int count = 16;
    std::vector<gid_t> groups(count);
    if (getgrouplist(name.c_str(), primary, groups.data(), &count) < 0) {
        require(count > 0 && count <= 65536, "Invalid group list");
        groups.resize(count);
        require(getgrouplist(name.c_str(), primary, groups.data(), &count) >= 0, "Membership lookup failed");
    }
    bool has_rt = false, has_bt = false;
    for (int i=0; i<count; ++i) { has_rt |= groups[i] == rt; has_bt |= groups[i] == bt; }
    require(has_rt && has_bt, "Current enrollment denied");
    return name;
}
void configure(Store& store, const cpufreq::Profile* profile, std::optional<uid_t> caller,
               const Enrolled& enrolled, const std::function<void(const cpufreq::Profile&)>& validate_save) {
    Fd lock(store.lock());
    const auto account = caller ? enrolled(*caller) : std::string{};
    if (profile) {
        require(caller.has_value() && valid_name(account), "Enrolled issuer required");
        validate_save(*profile);
    }
    store.replace_locked({profile, caller.value_or(0), account});
}
int startup(Store& store, const Enrolled& enrolled, const std::function<int(const cpufreq::Profile&)>& apply,
            const std::function<cpufreq::Policy()>& observe) {
    if (!store.present()) return 0;
    Fd lock(store.lock());
    const auto saved = store.read();
    if (!saved.profile) return 0;
    require(enrolled(saved.uid) == saved.account, "Boot issuer changed");
    const auto before = observe();
    cpufreq::validate(before);
    require(before.current.governor != "userspace" && cpufreq::supports(before, saved.profile->limits), "Unsupported boot policy");
    const int result = apply(*saved.profile);
    if (result) return result;
    require(observe().current == saved.profile->limits, "Boot effective policy mismatch");
    return 0;
}
}
