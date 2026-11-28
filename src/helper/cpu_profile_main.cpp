#include "linux_policy.h"
#include "recovery_gate.h"

#include <fcntl.h>
#include <linux/magic.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <cstdio>
#include <stdexcept>
#include <system_error>

namespace {
class Fd {
public:
    explicit Fd(int value) : value_(value) {
        if (value < 0) throw std::system_error(errno, std::generic_category(), "open");
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { if (value_ >= 0) ::close(value_); }
    int get() const { return value_; }
    void close_checked() {
        const int fd = value_;
        value_ = -1;
        if (::close(fd) < 0) throw std::system_error(errno, std::generic_category(), "close");
    }
private:
    int value_;
};

class SysfsWriter final : public cpufreq::Writer {
public:
    cpufreq::Policy read() override { return cpufreq::read_linux_policy(); }
    void write(cpufreq::Attribute field, const cpufreq::Limits& target) override {
        const char* name;
        std::string value;
        switch (field) {
            case cpufreq::Attribute::Min: name = "scaling_min_freq"; value = std::to_string(target.min_khz); break;
            case cpufreq::Attribute::Max: name = "scaling_max_freq"; value = std::to_string(target.max_khz); break;
            case cpufreq::Attribute::Governor: name = "scaling_governor"; value = target.governor; break;
            default: throw std::runtime_error("Unknown attribute");
        }
        const auto path = std::string(cpufreq::policy_dir) + name;
        Fd fd(open(path.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW));
        struct statfs fs{};
        if (fstatfs(fd.get(), &fs) != 0 || fs.f_type != SYSFS_MAGIC)
            throw std::runtime_error("Expected sysfs attribute");
        value += '\n';
        const auto written = ::write(fd.get(), value.data(), value.size());
        if (written < 0) throw std::system_error(errno, std::generic_category(), name);
        if (static_cast<size_t>(written) != value.size()) throw std::runtime_error("Short sysfs write");
        fd.close_checked();
    }
};
} // namespace

int main(int argc, char** argv) {
    const auto* profile = cpufreq::parse_request(argc, argv);
    if (!profile) {
        std::fputs("Usage: zpm-cpu-profile {max-battery|eco|balanced|power|performance}\n", stderr);
        return 2;
    }
    if (getuid() != 0 || geteuid() != 0) {
        std::fputs("Permission denied: authenticated root invocation required\n", stderr);
        return 3;
    }
    try {
        Fd run(open("/run", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        struct stat parent{};
        struct statfs mount{};
        if (fstat(run.get(), &parent) != 0 || parent.st_uid != 0 || (parent.st_mode & 0022) ||
            fstatfs(run.get(), &mount) != 0 || mount.f_type != TMPFS_MAGIC)
            throw std::runtime_error("Expected protected tmpfs /run");
        // A private tmpfs mounted by a service cannot preserve a device-wide hold.
        struct stat boot_run{};
        if (stat("/proc/1/root/run", &boot_run) != 0 ||
            boot_run.st_dev != parent.st_dev || boot_run.st_ino != parent.st_ino)
            throw std::runtime_error("CPU tuning requires the system /run");
        Fd lock(openat(run.get(), "zpm-cpu-profile.lock", O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600));
        struct stat st{};
        if (fstat(lock.get(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0 ||
            st.st_nlink != 1 || (st.st_mode & 0077)) throw std::runtime_error("Unsafe helper lock");
        if (flock(lock.get(), LOCK_EX | LOCK_NB) != 0) {
            if (errno == EWOULDBLOCK) {
                std::fputs("CPU profile lock busy\n", stderr);
                return 6;
            }
            throw std::system_error(errno, std::generic_category(), "CPU profile lock");
        }
        // Finish the short transaction (including rollback) if the terminal disconnects.
        sigset_t signals;
        sigemptyset(&signals);
        for (int sig : {SIGHUP, SIGINT, SIGQUIT, SIGTERM}) sigaddset(&signals, sig);
        if (sigprocmask(SIG_BLOCK, &signals, nullptr) != 0)
            throw std::system_error(errno, std::generic_category(), "signal mask");
        SysfsWriter backend;
        const auto result = cpufreq::guarded_apply(run.get(), backend, profile->id);
        const bool ok = result.outcome == cpufreq::Outcome::Applied || result.outcome == cpufreq::Outcome::AlreadyActive;
        std::fprintf(ok ? stdout : stderr, "%s: %s\n", profile->name, result.message.c_str());
        if (result.outcome == cpufreq::Outcome::RollbackIncomplete) return 5;
        return ok ? 0 : 4;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 4;
    }
}
