#include "polkit_authorization.h"
#include "recovery_gate.h"
#include "boot_store.h"

#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace platform {
namespace {
constexpr char pkexec[] = "/usr/bin/pkexec";
constexpr char helper[] = "/usr/libexec/zero-performance/zpm-cpu-profile";
constexpr char action[] = "/usr/share/polkit-1/actions/org.zero-performance.cpu-profile.policy";

constexpr char boot_helper[] = "/usr/libexec/zero-performance/zpm-boot-config";
constexpr char boot_action[] = "/usr/share/polkit-1/actions/org.zero-performance.boot-profile.policy";

bool installed(const char* path, bool executable) {
    struct stat st{};
    return lstat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 0022) &&
           (!executable || access(path, X_OK) == 0);
}
}

bool PolkitAuthorization::recovery_held() const {
    struct stat st{};
    return lstat(cpufreq::recovery_path, &st) == 0 || errno != ENOENT;
}

ApplyReply PolkitAuthorization::start(const cpufreq::Profile& profile) {
    if (recovery_held()) return ApplyReply::Busy;
    if (!installed(helper, true)) return ApplyReply::MissingHelper;
    if (!installed(pkexec, true) || !installed(action, false)) return ApplyReply::MissingPolkit;
    const char* const args[]{pkexec, "--disable-internal-agent", "--user", "root", helper, profile.id, nullptr};
    return child_.spawn(const_cast<char* const*>(args), profile);
}

BootState PolkitAuthorization::read_boot() const {
    try {
        boot::Fd etc(boot::open_etc());
        boot::Store store(etc.get(), 0);
        auto value = store.read();
        bool available = store.present() && installed(boot_helper, true) && installed(pkexec, true) &&
                         installed(boot_action, false) && installed("/usr/libexec/zero-performance/zpm-boot-start", false) &&
                         installed("/usr/lib/systemd/system/zpm-apply-boot-profile.service", false);
        bool own = false;
        if (value.profile && value.uid == getuid()) {
            const auto* account = getpwuid(value.uid);
            own = account && value.account == account->pw_name;
        }
        return {true, available, value.profile, own};
    } catch (const std::exception&) { return {}; }
}
ApplyReply PolkitAuthorization::change_boot(const cpufreq::Profile* profile) {
    if (!read_boot().manageable) return ApplyReply::MissingHelper;
    const char* const args[]{pkexec, "--disable-internal-agent", "--user", "root", boot_helper,
                             profile ? "set" : "disable", profile ? profile->id : nullptr, nullptr};
    return child_.spawn(const_cast<char* const*>(args), nullptr);
}

ApplyReply ProfileChild::start_video(int mib, bool restore) {
    constexpr char video_helper[] = "/usr/libexec/zero-performance/zpm-videomem";
    constexpr char video_action[] = "/usr/share/polkit-1/actions/org.zero-performance.videomem.policy";
    if (pid_ > 0) return ApplyReply::Busy;
    if ((restore && mib != 128) || (mib != 16 && mib != 32 && mib != 64 && mib != 96 && mib != 128))
        return ApplyReply::Invalid;
    if (!installed(video_helper, true)) return ApplyReply::MissingHelper;
    if (!installed(pkexec, true) || !installed(video_action, false)) return ApplyReply::MissingPolkit;
    const auto number = std::to_string(mib);
    const char* const args[]{pkexec, "--disable-internal-agent", "--user", "root", video_helper,
        restore ? "restore-default" : "set", restore ? nullptr : number.c_str(),
        mib == 16 ? "--accept-limited-mode" : nullptr, nullptr};
    const auto result = spawn(const_cast<char* const*>(args), nullptr);
    if (result == ApplyReply::Pending) video_target_ = mib;
    return result;
}

ProfileChild::~ProfileChild() {
    // Normal GUI shutdown drains a pending request in the event loop. Also reap on unwinding.
    if (pid_ > 0) while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
    if (output_ >= 0) close(output_);
}

ApplyReply ProfileChild::spawn(char* const argv[], const cpufreq::Profile& profile) {
    return spawn(argv, &profile);
}

ApplyReply ProfileChild::spawn(char* const argv[], const cpufreq::Profile* runtime_target) {
    if (pid_ > 0) return ApplyReply::Busy;
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) != 0) return ApplyReply::Failed;
    // Keep the source of dup2 above standard fds even if APPLaunch closed one of them.
    const int writer = fcntl(pipefd[1], F_DUPFD_CLOEXEC, 3);
    close(pipefd[1]);
    if (writer < 0) {
        close(pipefd[0]);
        return ApplyReply::Failed;
    }
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc == 0) {
        rc = posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
        if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, writer, 1);
        if (!rc) rc = posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
        if (!rc) rc = posix_spawn_file_actions_addclosefrom_np(&actions, 3);
        char path[] = "PATH=/usr/sbin:/usr/bin:/sbin:/bin";
        char locale[] = "LC_ALL=C";
        char* env[]{path, locale, nullptr};
        pid_t child;
        if (!rc) rc = posix_spawn(&child, argv[0], &actions, nullptr, argv, env);
        if (!rc) pid_ = child;
        posix_spawn_file_actions_destroy(&actions);
    }
    close(writer);
    if (rc != 0) {
        close(pipefd[0]);
        return rc == ENOENT ? ApplyReply::MissingPolkit : ApplyReply::Failed;
    }
    output_ = pipefd[0];
    target_ = runtime_target;
    video_target_ = 0;
    return ApplyReply::Pending;
}

ApplyReply ProfileChild::poll() {
    if (pid_ < 0) return ApplyReply::Invalid;
    int status{};
    const auto result = waitpid(pid_, &status, WNOHANG);
    if (result == 0 || (result < 0 && errno == EINTR)) return ApplyReply::Pending;
    pid_ = -1;
    // Only a short, complete success record is valid. Never display arbitrary child text.
    char bytes[257];
    ssize_t n;
    do { n = read(output_, bytes, sizeof(bytes)); } while (n < 0 && errno == EINTR);
    char extra;
    const bool complete = n > 0 && read(output_, &extra, 1) == 0;
    close(output_);
    output_ = -1;
    if (result < 0 || !WIFEXITED(status)) return ApplyReply::Interrupted;
    switch (WEXITSTATUS(status)) {
        case 0: {
            if (!complete || n >= static_cast<ssize_t>(sizeof(bytes))) return ApplyReply::Invalid;
            const std::string_view record(bytes, static_cast<size_t>(n));
            if (video_target_) {
                if (record == "VideoMem already configured\n") return ApplyReply::AlreadyActive;
                return record == "VideoMem configured: " + std::to_string(video_target_) + " MiB for next boot\n"
                    ? ApplyReply::Applied : ApplyReply::Invalid;
            }
            if (!target_) return record == "Boot preference verified\n" ? ApplyReply::Applied : ApplyReply::Invalid;
            const auto prefix = std::string(target_->name) + ": ";
            if (record == prefix + "Profile applied (effective policy observed)\n") return ApplyReply::Applied;
            if (record == prefix + "Already active (effective policy observed)\n") return ApplyReply::AlreadyActive;
            return ApplyReply::Invalid;
        }
        case 3: case 127: return ApplyReply::Denied;
        case 4: return ApplyReply::Failed;
        case 5: return ApplyReply::Recovery;
        case 6: return ApplyReply::Busy;
        case 126: return ApplyReply::Cancelled;
        default: return ApplyReply::Invalid;
    }
}
}
