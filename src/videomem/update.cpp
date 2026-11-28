#include "videomem.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <linux/magic.h>
#include <signal.h>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <system_error>
#include <unistd.h>

namespace videomem {
namespace {
constexpr char config[] = "config.txt";
constexpr char previous[] = "zpm-videomem.previous";
constexpr int read_flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
[[noreturn]] void fail(const char* what) { throw std::system_error(errno, std::generic_category(), what); }
void require(bool condition, const char* what) { if (!condition) throw std::runtime_error(what); }

class Fd {
public:
    explicit Fd(int fd) : value(fd) { if (fd < 0) fail("open"); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { if (value >= 0) close(value); }
    int get() const { return value; }
    void close_checked() {
        const int fd = value;
        value = -1;
        if (close(fd)) fail("close");
    }
private:
    int value;
};

struct stat info(int fd) {
    struct stat st{};
    if (fstat(fd, &st)) fail("fstat");
    return st;
}
void trusted(const struct stat& st, bool directory) {
    require(st.st_uid == geteuid() && !(st.st_mode & 0022) &&
            (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink == 1),
            "Unexpected ownership, permissions or file type");
}
bool same_file(const struct stat& a, const struct stat& b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
std::string read_bytes(int fd, size_t limit) {
    std::string data;
    char buffer[4096];
    for (;;) {
        const ssize_t n = read(fd, buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("read");
        if (!n) return data;
        require(data.size() + n <= limit, "File too large");
        data.append(buffer, n);
    }
}
struct Snapshot { struct stat st; std::string data; };
bool matches(const Snapshot& a, const Snapshot& b) {
    return same_file(a.st, b.st) && a.data == b.data && a.st.st_mode == b.st.st_mode &&
           a.st.st_mtim.tv_sec == b.st.st_mtim.tv_sec && a.st.st_mtim.tv_nsec == b.st.st_mtim.tv_nsec;
}
Snapshot snapshot(int dir, const char* name) {
    struct stat entry{};
    if (fstatat(dir, name, &entry, AT_SYMLINK_NOFOLLOW)) fail(name);
    trusted(entry, false);
    require(entry.st_dev == info(dir).st_dev, "Unexpected file filesystem");
    Fd fd(openat(dir, name, read_flags));
    auto st = info(fd.get());
    trusted(st, false);
    require(same_file(entry, st) && st.st_size > 0 && st.st_size <= 65536, "Invalid configuration file");
    auto bytes = read_bytes(fd.get(), 65536);
    require(bytes.size() == static_cast<size_t>(st.st_size), "Configuration size changed");
    return {st, std::move(bytes)};
}
void no_alternates(int dir) {
    for (auto name : {"boot.txt", "autoboot.txt", "tryboot.txt", "boot.img", "tryboot.img"}) {
        struct stat entry{};
        if (!fstatat(dir, name, &entry, AT_SYMLINK_NOFOLLOW))
            throw std::runtime_error("Alternate boot configuration present");
        if (errno != ENOENT) fail(name);
    }
}
void sync_fd(int fd, const char* where) { if (fsync(fd)) fail(where); }

// Fixed scratch names are exclusively created under a locked, protected directory.
// A pre-existing name (including a stale file after interruption) is never adopted.
class Staged {
public:
    Staged(int dir, const char* name) : dir_(dir), name_(name),
        fd_(openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)) {}
    Staged(const Staged&) = delete;
    ~Staged() { if (name_) unlinkat(dir_, name_, 0); }
    void prepare(const std::string& data) {
        size_t pos = 0;
        while (pos < data.size()) {
            auto n = write(fd_.get(), data.data() + pos, data.size() - pos);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) fail("write temporary file");
            require(n > 0, "Short temporary write");
            pos += n;
        }
        sync_fd(fd_.get(), "sync temporary file");
        fd_.close_checked();
        require(snapshot(dir_, name_).data == data, "Temporary file verification failed");
    }
    void publish(const char* destination) {
        if (renameat(dir_, name_, dir_, destination)) fail("rename temporary file");
        name_ = nullptr;
    }
private:
    int dir_;
    const char* name_;
    Fd fd_;
};
void save_backup(int dir, const std::string& bytes) {
    struct stat st{};
    if (!fstatat(dir, previous, &st, AT_SYMLINK_NOFOLLOW)) {
        trusted(st, false);
        require((st.st_mode & 07777) == 0600 && st.st_dev == info(dir).st_dev, "Unsafe existing backup");
    } else if (errno != ENOENT) fail("stat backup");
    Staged backup(dir, ".zpm-videomem.previous.new");
    backup.prepare(bytes);
    backup.publish(previous);
    sync_fd(dir, "sync backup directory");
    const auto saved = snapshot(dir, previous);
    require(saved.data == bytes && (saved.st.st_mode & 07777) == 0600, "Backup verification failed");
}
void system_directory(int fd, const char* system_path) {
    struct stat system{};
    if (stat(system_path, &system)) fail("system directory");
    const auto st = info(fd);
    trusted(st, true);
    require(same_file(system, st), "Private system directory");
}
std::string property(const char* path) {
    Fd fd(open(path, read_flags));
    struct statfs fs{};
    require(!fstatfs(fd.get(), &fs) && fs.f_type == SYSFS_MAGIC, "Device tree unavailable");
    auto value = read_bytes(fd.get(), 128);
    require(!value.empty() && value.back() == '\0', "Invalid device-tree property");
    value.pop_back();
    return value;
}
} // namespace

void check_platform(std::string_view model, std::string_view carrier) {
    require(model == "Raspberry Pi Compute Module 0 Rev 1.0" && carrier == "cardputerzero,powerfail-suo",
            "Unsupported module or Cardputer carrier");
}
void check_device() {
    check_platform(property("/sys/firmware/devicetree/base/model"),
                   property("/sys/firmware/devicetree/base/powerfail/compatible"));
}
void check_boot_mount(int dir) {
    struct statfs fs{};
    require(!fstatfs(dir, &fs) && fs.f_type == MSDOS_SUPER_MAGIC, "Expected FAT boot filesystem");
    struct stat device{};
    require(!lstat("/dev/mmcblk0p1", &device) && S_ISBLK(device.st_mode) &&
            info(dir).st_dev == device.st_rdev, "Expected boot partition mmcblk0p1");
    struct statx mount{};
    require(!statx(dir, "", AT_EMPTY_PATH, STATX_MNT_ID, &mount) && (mount.stx_mask & STATX_MNT_ID),
            "Boot mount identity unavailable");
    std::ifstream mounts("/proc/self/mountinfo");
    std::string line;
    while (std::getline(mounts, line)) {
        std::istringstream fields(line);
        unsigned long long id;
        std::string parent, device_number, root, point, field;
        if (!(fields >> id >> parent >> device_number >> root >> point) || id != mount.stx_mnt_id) continue;
        while (fields >> field && field != "-") {}
        require(root == "/" && point == "/boot/firmware" && fields >> field && field == "vfat",
                "Expected root of vfat mount at /boot/firmware");
        return;
    }
    throw std::runtime_error("Boot mount missing");
}

int update(int firmware, int backup, int run_dir, std::string_view value) {
    trusted(info(firmware), true);
    trusted(info(backup), true);
    trusted(info(run_dir), true);
    Fd lock(openat(run_dir, "zpm-videomem.lock", O_RDWR | O_NONBLOCK | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600));
    const auto st = info(lock.get());
    trusted(st, false);
    require((st.st_mode & 07777) == 0600, "Unsafe operation lock");
    if (flock(lock.get(), LOCK_EX | LOCK_NB)) {
        if (errno != EWOULDBLOCK) fail("operation lock");
        std::fputs("VideoMem lock busy\n", stderr);
        return 6;
    }
    no_alternates(firmware);
    const auto before = snapshot(firmware, config);
    const auto next = replacement(before.data, value);
    if (next == before.data) {
        std::puts("VideoMem already configured");
        return 0;
    }
    require(before.st.st_mode & S_IWUSR, "Read-only config.txt");
    save_backup(backup, before.data);
    Staged staged(firmware, "zpmvm.tmp");
    staged.prepare(next);
    no_alternates(firmware);
    require(matches(before, snapshot(firmware, config)), "Configuration changed during update");
    try {
        staged.publish(config);
    } catch (const std::system_error& e) {
        bool original_visible = false;
        try { original_visible = matches(before, snapshot(firmware, config)); }
        catch (const std::exception&) { /* The namespace could not be verified. */ }
        if (e.code().value() != EIO && original_visible) throw;
        std::fprintf(stderr, "Uncertain boot rename: %s. Preserve backup and inspect before reboot.\n", e.what());
        return 5;
    }
    try {
        sync_fd(firmware, "sync boot directory");
        if (syncfs(firmware)) fail("sync boot filesystem");
        require(snapshot(firmware, config).data == next, "Final readback mismatch");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Uncertain after replacement: %s. Preserve backup and inspect before reboot.\n", e.what());
        return 5;
    }
    std::printf("VideoMem configured: %.*s MiB for next boot\n", static_cast<int>(value.size()), value.data());
    return 0;
}

int run(std::string_view value) {
    check_device();
    constexpr int dir_flags = read_flags | O_DIRECTORY;
    Fd root(open("/", dir_flags));
    Fd boot(openat(root.get(), "boot", dir_flags));
    trusted(info(boot.get()), true);
    Fd firmware(openat(boot.get(), "firmware", dir_flags));
    system_directory(firmware.get(), "/proc/1/root/boot/firmware");
    check_boot_mount(firmware.get());
    Fd var(openat(root.get(), "var", dir_flags));
    trusted(info(var.get()), true);
    Fd backup(openat(var.get(), "lib", dir_flags));
    system_directory(backup.get(), "/proc/1/root/var/lib");
    require(info(backup.get()).st_dev == info(root.get()).st_dev, "Backup must be on the root filesystem");
    Fd run_dir(openat(root.get(), "run", dir_flags));
    system_directory(run_dir.get(), "/proc/1/root/run");
    struct statfs fs{};
    require(!fstatfs(run_dir.get(), &fs) && fs.f_type == TMPFS_MAGIC, "Expected system tmpfs lock directory");
    // Let a short transaction finish across an ordinary terminal disconnect.
    sigset_t blocked;
    sigemptyset(&blocked);
    for (int signal : {SIGHUP, SIGINT, SIGQUIT, SIGTERM}) sigaddset(&blocked, signal);
    if (sigprocmask(SIG_BLOCK, &blocked, nullptr)) fail("signal mask");
    umask(0077);
    return update(firmware.get(), backup.get(), run_dir.get(), value);
}
} // namespace videomem
