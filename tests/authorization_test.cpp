#include "asset_manager.h"
#include "base_viewmodel.h"
#include "desktop_simulator_frame.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "theme.h"

#include <cstdio>
#include <stdexcept>

namespace {
using Reply = platform::ApplyReply;
void check(bool value, const char* what) {
    if (!value) throw std::runtime_error(what);
}

class MockAuthorization final : public platform::ProfileAuthorization {
public:
    Reply start(const cpufreq::Profile& profile) override {
        ++starts;
        id = profile.id;
        return first;
    }
    Reply poll() override { return done; }
    bool recovery_held() const override { return held; }
    const char* id = nullptr;
    int starts = 0;
    bool held = false;
    Reply first = Reply::Pending, done = Reply::Pending;
};

void submit(viewmodel::CpuTuning& tuning) {
    tuning.request_apply();
    check(tuning.confirming(), "Confirmation missing");
    tuning.confirm();
}

void exercise(bool dark, const std::string& directory) {
    cpufreq::MockPolicy source;
    MockAuthorization auth;
    app::AssetManager assets;
    viewmodel::BaseViewModel vm(source, auth);
    vm.set_dark_mode(dark);
    vm.show_page(model::AppPage::Tuning);
    app::DesktopSimulatorFrame frame(assets);
    check(frame.display(), "SDL display unavailable");
    view::apply_lvgl_theme(frame.display(), dark, &lv_font_montserrat_12);
    app::ScreenManager screens(vm, assets);
    screens.start();
    auto& tuning = vm.tuning();
    auto capture = [&](const char* scene) {
        lv_obj_update_layout(screens.current_screen());
        if (directory.empty()) return;
        std::string path = directory + "/" + scene + (dark ? "" : "-light") + "-320x170.png";
        check(platform::screenshot::capture_active_screen(path).success, "Screenshot failed");
    };
    tuning.select(1);
    submit(tuning);
    check(tuning.pending() && !tuning.available() && !tuning.default_available(), "Request not pending");
    tuning.restore_default(); tuning.enter(); tuning.confirm(); tuning.select(4);
    tuning.poll_request();
    check(tuning.pending() && tuning.index() == 1 && auth.starts == 1, "Duplicate request or lost target");
    // Poll also runs from the existing sample tick on Monitor.
    vm.show_page(model::AppPage::Monitor);
    check(cpufreq::apply(source, auth.id).outcome == cpufreq::Outcome::Applied, "Mock mutation failed");
    auth.done = Reply::Applied;
    vm.record(telemetry::Clock::now(), {});
    check(!tuning.pending() && std::string_view(tuning.active_name()) == "Eco", "Missing independent readback");
    vm.show_page(model::AppPage::Tuning);
    screens.flush_requested_page();
    tuning.select(2);
    submit(tuning);
    cpufreq::apply(source, auth.id);
    tuning.poll_request();
    check(std::string_view(tuning.status()) == "Applied: effective policy verified", "Success missing");
    capture("applied");

    tuning.select(1);
    auth.first = Reply::Applied;
    submit(tuning);
    check(std::string_view(tuning.status()).find("mismatch") != std::string_view::npos, "False success");
    for (const auto& item : {std::pair{Reply::MissingHelper, "helper missing"},
             {Reply::MissingPolkit, "Polkit"}, {Reply::Cancelled, "cancelled"},
             {Reply::Busy, "busy"}, {Reply::Interrupted, "interrupted"},
             {Reply::Failed, "failed"}, {Reply::Invalid, "Invalid"}, {Reply::Denied, "denied"}}) {
        auth.first = item.first;
        submit(tuning);
        check(std::string_view(tuning.status()).find(item.second) != std::string_view::npos, "Error mapping");
        check(std::string_view(tuning.active_name()) == "Balanced", "Changed policy on error");
    }
    capture("authorization-denied");
    tuning.restore_default();
    auth.first = Reply::Pending;
    tuning.confirm();
    check(std::string_view(auth.id) == "balanced" && tuning.pending(), "Default uses wrong path");
    vm.show_page(model::AppPage::Monitor);
    const auto start = telemetry::Clock::now();
    vm.start_exit_hold(start);
    vm.update_exit_hold(start + std::chrono::seconds(3));
    check(vm.keep_running(), "Exit abandoned the pending request");
    auth.held = true;
    auth.done = Reply::Recovery;
    tuning.poll_request();
    check(!vm.keep_running(), "Exit did not complete after pending request resolved");
    vm.show_page(model::AppPage::Tuning);
    auto starts = auth.starts;
    tuning.open(); tuning.refresh_policy(); tuning.enter(); tuning.restore_default(); tuning.confirm();
    check(!tuning.available() && starts == auth.starts, "Exit 5 cleared by effective match");
    capture("recovery-required");
    viewmodel::CpuTuning reopened(source, &auth);
    reopened.open();
    reopened.enter(); reopened.confirm();
    check(!reopened.confirming() && starts == auth.starts && !reopened.default_available(),
          "Restart bypassed boot hold");
    auth.held = false; // Even disappearance cannot erase this UI's observed exit 5.
    tuning.refresh_policy();
    check(!tuning.available(), "Sticky exit 5 lost");
}
}

int main(int argc, char** argv) {
    lv_init();
    try {
        for (bool dark : {true, false}) exercise(dark, argc == 2 ? argv[1] : "");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    lv_deinit();
}
