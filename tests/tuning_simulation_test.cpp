#include "base_viewmodel.h"

#include <cstdio>
#include <stdexcept>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void exercise(bool mock_telemetry) {
    viewmodel::BaseViewModel vm(mock_telemetry);
    auto& tuning = vm.tuning();
    tuning.open();
    const auto& balanced = cpufreq::find_profile("balanced")->limits;
    check(tuning.policy() && tuning.policy()->current == balanced, "Desktop starts in simulated Balanced");
    tuning.cycle(1);
    check(tuning.selected().id == std::string_view("power"), "Profile selection");
    tuning.confirm();
    check(tuning.policy()->current == balanced, "Missing Apply confirmation");
    tuning.request_apply();
    tuning.cancel();
    tuning.confirm();
    check(tuning.policy()->current == balanced, "Cancellation changed CPU state");
    tuning.request_apply();
    check(tuning.confirming() && tuning.policy()->current == balanced, "Apply wrote before confirmation");
    tuning.confirm();
    check(tuning.policy()->current == cpufreq::find_profile("power")->limits, "Confirmed simulation failed");
    tuning.open();
    check(tuning.selected().id == std::string_view("power"), "Simulated state lost between page visits");
    tuning.restore_default();
    check(tuning.dialog() == viewmodel::CpuTuning::Dialog::Restore &&
          !(tuning.policy()->current == balanced), "Restore Default must ask first");
    tuning.cancel();
    check(tuning.selected().limits == cpufreq::find_profile("power")->limits, "Cancelling lost selection");
    tuning.restore_default();
    tuning.confirm();
    check(tuning.policy()->current == balanced, "Restore Default failed");
}
class ExternalPolicy : public cpufreq::MockPolicy {
public:
    void set(cpufreq::Limits limits) { state_.current = requested_ = std::move(limits); }
    void remove_default_governor() { state_.governors.erase("ondemand"); }
};

void external_changes() {
    ExternalPolicy source;
    viewmodel::CpuTuning tuning(source);
    tuning.open();
    tuning.cycle(1);
    tuning.request_apply();
    source.set(cpufreq::find_profile("eco")->limits);
    tuning.refresh_policy();
    check(std::string_view(tuning.active_name()) == "Eco" && tuning.confirming() &&
          tuning.selected().limits == cpufreq::find_profile("power")->limits, "External change overwrote edit");
    source.set({"schedutil", 700000, 900000});
    tuning.refresh_policy();
    check(std::string_view(tuning.active_name()) == "Custom", "Valid custom triple");
    source.set({"invalid", 700000, 900000});
    tuning.refresh_policy();
    check(!tuning.confirming() && std::string_view(tuning.active_name()) == "N/A", "Invalid reading");
    source.set(cpufreq::find_profile("max-battery")->limits);
    source.remove_default_governor();
    tuning.refresh_policy();
    tuning.move_focus(1);
    check(tuning.focus() == viewmodel::CpuTuning::Control::Profile && !tuning.default_available(),
          "Disabled default received focus");
    tuning.open();
    check(tuning.selected().limits == source.read().current, "Entry failed to reread active policy");
}
} // namespace

int main(int argc, char**) {
    lv_init();
    try {
        if (argc > 1) external_changes();
        else {
            exercise(false); // Host telemetry still gets an isolated, writable in-memory policy.
            exercise(true);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    lv_deinit();
}
