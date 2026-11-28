#include "mock_policy.h"
#include "recovery_gate.h"

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}
class FaultPolicy : public cpufreq::MockPolicy {
public:
    bool interrupt = false;
    int writes = 0;
    void write(cpufreq::Attribute field, const cpufreq::Limits& next) override {
        ++writes;
        MockPolicy::write(field, next);
        if (interrupt) raise(SIGKILL);
        throw std::runtime_error("ambiguous store");
    }
};
}

int main() {
    char path[] = "/tmp/zpm-gate-test.XXXXXX";
    check(mkdtemp(path), "private fixture directory");
    int dir = open(path, O_DIRECTORY | O_CLOEXEC | O_RDONLY);
    check(dir >= 0, "open fixture");
    try {
        using cpufreq::Outcome;
        cpufreq::MockPolicy clean;
        auto run = [&](cpufreq::Writer& backend, const char* id) {
            return cpufreq::guarded_apply(dir, backend, id).outcome;
        };
        for (const auto& profile : cpufreq::profiles)
            check(run(clean, profile.id) == Outcome::Applied, "good transaction retained gate");
        check(run(clean, "performance") == Outcome::AlreadyActive, "no-op");
        check(run(clean, "unknown") == Outcome::Rejected, "bad id");
        FaultPolicy faulty;
        check(run(faulty, "power") == Outcome::RollbackIncomplete, "partial store");
        check(faulty.writes > 0 && run(clean, "performance") == Outcome::RollbackIncomplete,
              "no-op bypassed exit 5");
        struct stat st{};
        check(fstatat(dir, cpufreq::recovery_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
              S_ISREG(st.st_mode) && (st.st_mode & 0077) == 0, "unsafe marker");
        // Start an independent synthetic boot in another private directory.
        check(mkdirat(dir, "next-boot", 0700) == 0, "new boot");
        const int next = openat(dir, "next-boot", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        const auto child = fork();
        check(child >= 0, "fork");
        if (!child) {
            FaultPolicy interrupted;
            interrupted.interrupt = true;
            cpufreq::guarded_apply(next, interrupted, "power");
            _exit(1);
        }
        int status;
        check(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
              "interruption after possible mutation");
        check(cpufreq::guarded_apply(next, clean, "performance").outcome == Outcome::RollbackIncomplete,
              "process death cleared recovery marker");
        close(next);
        check(cpufreq::guarded_apply(-1, clean, "eco").outcome == Outcome::Rejected, "unsafe gate admitted write");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        close(dir);
        std::filesystem::remove_all(path);
        return 1;
    }
    close(dir);
    std::filesystem::remove_all(path);
}
