#include "boot_store.h"
#include "linux_policy.h"
#include <cerrno>
#include <cstdio>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>

int main(int argc, char**) {
    if (argc != 1) return 2;
    if (getuid() || geteuid()) return 3;
    try {
        boot::verify_system_paths();
        boot::Fd etc(boot::open_etc());
        boot::Store store(etc.get(), 0);
        const cpufreq::Profile* attempted = nullptr;
        int result = boot::startup(store, boot::enrolled_account, [&](const cpufreq::Profile& p) {
            attempted = &p;
            char helper[] = "/usr/libexec/zero-performance/zpm-cpu-profile";
            for (const char* path : {"/usr", "/usr/libexec", "/usr/libexec/zero-performance", static_cast<const char*>(helper)}) {
                struct stat st{};
                const bool file = std::string_view(path) == helper;
                if (lstat(path, &st) || st.st_uid != 0 || (st.st_mode & 0022) ||
                    (file ? !S_ISREG(st.st_mode) || (st.st_mode & 07000) || st.st_nlink != 1 : !S_ISDIR(st.st_mode)))
                    throw std::runtime_error("Unsafe runtime helper installation");
            }
            char* args[]{helper, const_cast<char*>(p.id), nullptr};
            char lang[] = "LC_ALL=C";
            char* env[]{lang, nullptr};
            pid_t pid;
            if (posix_spawn(&pid, helper, nullptr, nullptr, args, env)) throw std::runtime_error("CPU helper unavailable");
            int status{};
            while (waitpid(pid, &status, 0) < 0) {
                if (errno != EINTR) throw std::runtime_error("CPU helper completion unknown");
            }
            return WIFEXITED(status) ? WEXITSTATUS(status) : 5;
        }, cpufreq::read_linux_policy);
        if (result) std::fprintf(stderr, "Boot profile failed, helper result %d\n", result);
        else std::printf("Boot profile: %s\n", attempted ? attempted->id : "disabled");
        return result;
    } catch (const std::exception& e) { std::fprintf(stderr, "Boot profile failed: %s\n", e.what()); return 4; }
}
