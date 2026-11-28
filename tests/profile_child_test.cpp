#include "device_video.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using Reply = platform::ApplyReply;

// Linker wrappers exist only in this Linux test. Exercise the production preflight and
// argv construction without consulting a live installation or executing pkexec.
namespace {
constexpr char broker[] = "/usr/bin/pkexec";
constexpr char helper[] = "/usr/libexec/zero-performance/zpm-cpu-profile";
constexpr char action[] = "/usr/share/polkit-1/actions/org.zero-performance.cpu-profile.policy";
constexpr char marker[] = "/run/zpm-cpu-profile.recovery";
constexpr char video_helper[] = "/usr/libexec/zero-performance/zpm-videomem";
constexpr char video_action[] = "/usr/share/polkit-1/actions/org.zero-performance.videomem.policy";
const char* expected_video = nullptr;
bool simulate_install = false;
bool held = false;
std::string_view missing, unsafe_file;
int broker_calls = 0;
}
extern "C" int __real_lstat(const char*, struct stat*);
extern "C" int __real_access(const char*, int);
extern "C" int __real_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*,
                                  const posix_spawnattr_t*, char* const[], char* const[]);

extern "C" int __wrap_lstat(const char* path, struct stat* st) {
    if (!simulate_install) return __real_lstat(path, st);
    const std::string_view name(path);
    if (name == missing || (name == marker && !held)) { errno = ENOENT; return -1; }
    if (name != marker && name != broker && name != helper && name != action && name != video_helper && name != video_action) { errno = EACCES; return -1; }
    *st = {};
    st->st_mode = S_IFREG | (name == unsafe_file ? 0777 : 0755);
    return 0;
}
extern "C" int __wrap_access(const char* path, int mode) {
    return simulate_install ? 0 : __real_access(path, mode);
}
extern "C" int __wrap_posix_spawn(pid_t* pid, const char* path, const posix_spawn_file_actions_t* actions,
                                  const posix_spawnattr_t* attr, char* const argv[], char* const env[]) {
    if (!simulate_install) return __real_posix_spawn(pid, path, actions, attr, argv, env);
    ++broker_calls;
    if (std::string_view(path) != broker) return EACCES;
    if (expected_video) {
        const bool restore = std::string_view(expected_video) == "restore-default";
        const char* args[]{broker, "--disable-internal-agent", "--user", "root", video_helper,
                           restore ? "restore-default" : "set", restore ? nullptr : expected_video,
                           std::string_view(expected_video) == "16" ? "--accept-limited-mode" : nullptr, nullptr};
        size_t i = 0;
        for (; args[i]; ++i) if (!argv[i] || std::string_view(argv[i]) != args[i]) return EINVAL;
        if (argv[i]) return EINVAL;
        char self[] = "/proc/self/exe", mode[] = "video-noop";
        char* child_args[]{self, mode, nullptr};
        return __real_posix_spawn(pid, self, actions, attr, child_args, env);
    }
    const char* expected[]{broker, "--disable-internal-agent", "--user", "root", helper, "eco"};
    for (size_t i = 0; i < 6; ++i) if (!argv[i] || std::string_view(argv[i]) != expected[i]) return EINVAL;
    if (argv[6]) return EINVAL;
    char executable[] = "/proc/self/exe", mode[] = "ok";
    char* fixture_args[]{executable, mode, nullptr};
    return __real_posix_spawn(pid, executable, actions, attr, fixture_args, env);
}

bool check_installation(const cpufreq::Profile& target) {
    simulate_install = true;
    platform::PolkitAuthorization auth;
    for (const auto& test : {std::pair{helper, Reply::MissingHelper}, {broker, Reply::MissingPolkit},
                             {action, Reply::MissingPolkit}}) {
        missing = test.first;
        if (auth.start(target) != test.second) return false;
        missing = {};
        unsafe_file = test.first;
        if (auth.start(target) != test.second) return false;
        unsafe_file = {};
    }
    held = true;
    if (!auth.recovery_held() || auth.start(target) != Reply::Busy || broker_calls) return false;
    held = false;
    if (auth.start(target) != Reply::Pending || broker_calls != 1) return false;
    Reply reply;
    do {
        reply = auth.poll();
        if (reply == Reply::Pending) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (reply == Reply::Pending);
    simulate_install = false;
    return reply == Reply::Applied;
}

int fixture(std::string_view scenario) {
    if (getenv("ZPM_TEST_ENV") || fcntl(42, F_GETFD) >= 0) return 99;
    if (scenario == "signal") raise(SIGTERM);
    if (scenario == "video-noop") { std::puts("VideoMem already configured"); return 0; }
    if (scenario == "ok") std::puts("Eco: Profile applied (effective policy observed)");
    else if (scenario == "boot-ok") std::puts("Boot preference verified");
    else if (scenario == "noop") std::puts("Eco: Already active (effective policy observed)");
    else if (scenario == "overflow") {
        char bytes[8192]{};
        (void)!write(1, bytes, sizeof(bytes));
    } else if (scenario == "invalid") std::puts("Balanced: Profile applied (effective policy observed)");
    else return std::atoi(scenario.data());
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 2) return fixture(argv[1]);
    if (dup2(1, 42) < 0 || setenv("ZPM_TEST_ENV", "present", 1) < 0) return 1;
    const auto& eco = *cpufreq::find_profile("eco");
    if (platform::decode_gpu_reply("gpu=128M") != 128 || platform::decode_gpu_reply("gpu=48M") != 48) return 1;
    for (auto malformed : {"","gpu=0M","128M","gpu=16M extra","gpu=999999999999M"})
        if (platform::decode_gpu_reply(malformed)) return 1;
    for (int mib : platform::video_sizes)
        if (platform::decode_video_config("# comment\r\ngpu_mem="+std::to_string(mib)+"\r\n") != mib) return 1;
    for (auto unsupported : {"","gpu_mem=48","gpu_mem=32\n[cm4]\ngpu_mem=16","include user.txt\ngpu_mem=96"})
        if (platform::decode_video_config(unsupported) != -1) return 1;
    if (!check_installation(eco)) return 1;
    simulate_install = true;
    platform::ProfileChild video;
    for (auto command : {"16","32","64","96","128","restore-default"}) {
        expected_video = command;
        const bool restore = std::string_view(command) == "restore-default";
        if (video.start_video(restore ? 128 : std::atoi(command), restore) != Reply::Pending) return 1;
        Reply reply;
        do { reply = video.poll(); } while (reply == Reply::Pending);
        if (reply != Reply::AlreadyActive) return 1;
    }
    missing = video_action;
    if (video.start_video(32,false) != Reply::MissingPolkit) return 1;
    missing = video_helper;
    if (video.start_video(32,false) != Reply::MissingHelper) return 1;
    missing = {};
    expected_video = nullptr;
    simulate_install = false;
    platform::ProfileChild child;
    for (const auto& test : {std::pair{"ok", Reply::Applied}, {"noop", Reply::AlreadyActive},
             {"126", Reply::Cancelled}, {"127", Reply::Denied}, {"6", Reply::Busy},
             {"4", Reply::Failed}, {"5", Reply::Recovery}, {"signal", Reply::Interrupted},
             {"0", Reply::Invalid}, {"97", Reply::Invalid}, {"overflow", Reply::Invalid}, {"invalid", Reply::Invalid}}) {
        char* args[]{argv[0], const_cast<char*>(test.first), nullptr};
        if (child.spawn(args, eco) != Reply::Pending || child.spawn(args, eco) != Reply::Busy) return 1;
        Reply reply;
        do {
            reply = child.poll();
            if (reply == Reply::Pending) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (reply == Reply::Pending);
        if (reply != test.second || waitpid(-1, nullptr, WNOHANG) != -1 || errno != ECHILD) {
            std::fprintf(stderr, "Child result or reap failed for %s\n", test.first);
            return 1;
        }
    }
    // A runtime success record cannot acknowledge a persistent update.
    for (auto test : {std::pair{"boot-ok", Reply::Applied}, {"ok", Reply::Invalid},
                       {"0", Reply::Invalid}, {"127", Reply::Denied}}) {
        char* args[]{argv[0], const_cast<char*>(test.first), nullptr};
        if (child.spawn(args, nullptr) != Reply::Pending) return 1;
        Reply reply;
        do {
            reply = child.poll();
            if (reply == Reply::Pending) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (reply == Reply::Pending);
        if (reply != test.second) return 1;
    }
    char missing[] = "/no-such-zpm-test-executable";
    char* args[]{missing, nullptr};
    return child.spawn(args, eco) == Reply::MissingPolkit ? 0 : 1;
}
