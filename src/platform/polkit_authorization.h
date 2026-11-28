#pragma once

#include "boot_control.h"
#include <sys/types.h>

namespace platform {
// Sole production caller supplies the fixed argv in PolkitAuthorization::start.
class ProfileChild {
public:
    ProfileChild() = default;
    ~ProfileChild();
    ProfileChild(const ProfileChild&) = delete;
    ProfileChild& operator=(const ProfileChild&) = delete;
    ApplyReply spawn(char* const argv[], const cpufreq::Profile& profile);
    ApplyReply spawn(char* const argv[], const cpufreq::Profile* runtime_target);
    ApplyReply start_video(int mib, bool restore);
    ApplyReply poll();
private:
    int video_target_ = 0;
    pid_t pid_ = -1;
    int output_ = -1;
    const cpufreq::Profile* target_ = nullptr;
};

class PolkitAuthorization final : public ProfileAuthorization, public BootControl {
public:
    ApplyReply start(const cpufreq::Profile& profile) override;
    ApplyReply poll() override { return child_.poll(); }
    BootState read_boot() const override;
    ApplyReply change_boot(const cpufreq::Profile* p) override;
    bool recovery_held() const override;
private:
    ProfileChild child_;
};
}
