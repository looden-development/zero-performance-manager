#pragma once

#include "profile_authorization.h"
namespace platform {
struct BootState {
    bool readable{};
    bool manageable{};
    const cpufreq::Profile* saved{};
    bool own{};
    bool operator==(const BootState& other) const {
        return readable == other.readable && manageable == other.manageable && saved == other.saved && own == other.own;
    }
};
class BootControl {
public:
    virtual ~BootControl() = default;
    virtual BootState read_boot() const = 0;
    virtual ApplyReply change_boot(const cpufreq::Profile* profile) = 0; // nullptr disables
    virtual ApplyReply poll() = 0;
};
#if USE_DESKTOP
class MemoryBootControl final : public BootControl {
public:
    BootState read_boot() const override { return {true, true, saved_, true}; }
    ApplyReply change_boot(const cpufreq::Profile* p) override { saved_ = p; return ApplyReply::Applied; }
    ApplyReply poll() override { return ApplyReply::Invalid; }
private:
    const cpufreq::Profile* saved_{};
};
#endif
}
