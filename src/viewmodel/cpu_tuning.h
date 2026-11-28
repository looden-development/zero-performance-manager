#pragma once

#include "profiles.h"
#include "subjects.h"
#include "boot_control.h"
#if USE_DESKTOP
#include "mock_policy.h"
#else
#include "polkit_authorization.h"
#endif
#include <optional>

namespace viewmodel {

class CpuTuning {
public:
    enum class Dialog { None, Apply, SetBoot, DisableBoot, Restore };
    enum class Control { Profile, Apply, SetBoot, DisableBoot, Default };

    void open();
    void refresh_policy(bool include_boot = true);
    bool enabled(Control control) const;
    void activate(Control control);
    const platform::BootState& boot_state() const { return boot_; }
    void poll_request();
    bool pending() const { return pending_ != nullptr; }
    void cycle(int direction);
    void select(size_t index);
    void move_focus(int direction);
    void enter();
    void restore_default();
    void request_apply();
    void confirm();
    void cancel();

    const cpufreq::Profile& selected() const { return cpufreq::profiles[index_]; }
    size_t index() const { return index_; }
    const char* active_name() const;
    bool available() const;
    bool default_available() const;
    bool confirming() const { return dialog_ != Dialog::None; }
    Dialog dialog() const { return dialog_; }
    Control focus() const { return focus_; }
    const std::optional<cpufreq::Policy>& policy() const { return state_; }
    const char* status() const;
    lv_subject_t* changed() { return changed_.native(); }

#if USE_DESKTOP
    CpuTuning() = default;
    explicit CpuTuning(cpufreq::MockPolicy& simulation, platform::ProfileAuthorization* auth = nullptr, platform::BootControl* boot = nullptr)
        : backend_(simulation), authorization_(auth), boot_control_(boot ? boot : &memory_boot_) {}
#else
    explicit CpuTuning(bool mock_telemetry) : preview_(mock_telemetry) {}
#endif
private:
    bool read_policy();
    bool read_boot();
    void run_runtime(const cpufreq::Profile& target);
    void finish_boot(platform::ApplyReply reply, const cpufreq::Profile& target);
    Dialog operation_ = Dialog::None;
    bool boot_phase_{};
    bool restoring_runtime_{};
    platform::BootState boot_;
    void finish(platform::ApplyReply reply, const cpufreq::Profile& target);
    bool check_gate();
    bool blocked() const { return pending() || recovery_ || gate_ || preview_; }
    const cpufreq::Profile* pending_ = nullptr;
    bool recovery_ = false;
    bool gate_ = false;
    bool preview_ = false;
    std::optional<cpufreq::Policy> state_;
    size_t index_ = 2;
    Dialog dialog_ = Dialog::None;
    Control focus_ = Control::Profile;
    std::string message_;
    reactive::IntSubject changed_;
#if USE_DESKTOP
    cpufreq::MockPolicy simulation_;
    cpufreq::MockPolicy& backend_ = simulation_;
    platform::ProfileAuthorization* authorization_ = nullptr;
    platform::MemoryBootControl memory_boot_;
    platform::BootControl* boot_control_ = &memory_boot_;
#else
    platform::PolkitAuthorization device_;
    platform::ProfileAuthorization* authorization_ = &device_;
    platform::BootControl* boot_control_ = &device_;
#endif
};

} // namespace viewmodel
