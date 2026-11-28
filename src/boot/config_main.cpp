#include "boot_store.h"
#include "linux_policy.h"
#include "recovery_gate.h"
#include <cstdlib>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>

int main(int argc, char** argv) {
    const cpufreq::Profile* profile;
    try { profile = boot::config_target(argc, argv); }
    catch (const std::invalid_argument& e) { std::fprintf(stderr, "%s\n", e.what()); return 2; }
    if (getuid() || geteuid()) return 3;
    try {
        std::optional<uid_t> caller;
        if (const char* uid = getenv("PKEXEC_UID")) caller = boot::parse_uid(uid);
        boot::verify_system_paths();
        boot::Fd etc(boot::open_etc());
        boot::Store store(etc.get(), 0);
        boot::configure(store, profile, caller, boot::enrolled_account, [](const cpufreq::Profile& p) {
            struct stat st{};
            if (lstat(cpufreq::recovery_path, &st) == 0 || errno != ENOENT)
                throw std::runtime_error("Recovery hold or CPU transaction pending");
            const auto policy = cpufreq::read_linux_policy();
            if (policy.current.governor == "userspace" || !cpufreq::supports(policy, p.limits))
                throw std::runtime_error("Unsupported boot profile");
        });
        std::puts("Boot preference verified");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 4; }
}
