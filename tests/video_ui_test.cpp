#include "asset_manager.h"
#include "base_viewmodel.h"
#include "desktop_simulator_frame.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "theme.h"

#include <cstdio>
#include <stdexcept>
using Reply = platform::ApplyReply;
using UI = viewmodel::VideoTuning;
namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
struct Fixture final : platform::VideoControl {
    platform::VideoState state{128,128};
    Reply reply = Reply::Applied;
    bool restore{}, publish = true;
    int calls{}, target{};
    platform::VideoState read() override { return state; }
    Reply start(int mib, bool def) override { ++calls; target=mib; restore=def; return poll(); }
    Reply poll() override {
        if (publish && reply == Reply::Applied) state.configured = target;
        return reply;
    }
};
bool visible_text(lv_obj_t* object, std::string_view text) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return false;
    if (lv_obj_check_type(object, &lv_label_class) &&
        std::string_view(lv_label_get_text(object)).find(text) != std::string_view::npos) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
        if (visible_text(lv_obj_get_child(object, i), text)) return true;
    }
    return false;
}
void fits(lv_obj_t* object) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(object, &lv_label_class)) {
        lv_area_t box, parent;
        lv_obj_get_coords(object,&box);
        lv_obj_get_coords(lv_obj_get_parent(object),&parent);
        check(box.x1>=parent.x1 && box.y1>=parent.y1 && box.x2<=parent.x2 && box.y2<=parent.y2,lv_label_get_text(object));
    }
    for (uint32_t i=0;i<lv_obj_get_child_count(object);++i) fits(lv_obj_get_child(object,i));
}
void run(bool dark, const std::string& directory) {
    Fixture fixture;
    viewmodel::BaseViewModel vm(fixture);
    vm.set_dark_mode(dark);
    vm.show_page(model::AppPage::VideoMem);
    app::AssetManager assets;
    app::DesktopSimulatorFrame frame(assets);
    view::apply_lvgl_theme(frame.display(),dark,&lv_font_montserrat_12);
    app::ScreenManager screens(vm,assets);
    screens.start();
    auto& ui = vm.video();
    auto snap=[&](const char* scene) {
        lv_obj_update_layout(screens.current_screen());
        fits(screens.current_screen());
        if (!directory.empty()) check(platform::screenshot::capture_active_screen(
            directory+"/"+scene+(dark ? "-dark.png" : "-light.png")).success,"Screenshot");
    };
    snap("default");
    ui.select(0);
    check(ui.selected()==16 && ui.state().configured==128 && !ui.reboot_required(),"Unsaved selection");
    ui.enter(); snap("limited-warning"); ui.cancel();
    check(!fixture.calls && !ui.confirming(),"Cancel mutated");
    ui.select(1); ui.enter(); ui.confirm();
    check(ui.state().active==128 && ui.state().configured==32 && ui.reboot_required(),"Independent readback");
    snap("saved-32");
    ui.restore_default(); snap("restore-default"); ui.confirm();
    check(fixture.restore && ui.selected()==32 && !ui.reboot_required() && fixture.state.configured==128,"Restore scope");
    fixture.reply=Reply::Denied;
    ui.enter(); ui.confirm(); check(std::string_view(ui.status())=="Authorization denied","Denial");
    fixture.state={0,-1}; ui.open(); snap("unsupported");
    check(!ui.enabled() && !ui.reboot_required(),"Unsupported / unavailable");
    fixture.state={128,128}; ui.open(); ui.select(0); ui.enter();
    fixture.reply=Reply::Pending; ui.confirm();
    const int calls=fixture.calls; ui.confirm(); ui.restore_default();
    vm.show_page(model::AppPage::Monitor);
    screens.flush_requested_page();
    check(screens.monitor_active(), "Monitor must be on screen before completion");
    const auto now = telemetry::Clock::now();
    vm.start_exit_hold(now);
    vm.update_exit_hold(now + std::chrono::seconds(3));
    check(ui.pending() && vm.keep_running() && fixture.calls==calls,"Pending operation");

    fixture.state.configured = 16; // Effective readback differs from active even on exit 5.
    fixture.reply = Reply::Recovery;
    check(vm.record(now, {}), "Completion must surface inspection");
    screens.flush_requested_page();
    check(vm.keep_running() && !vm.exit_held() && vm.current_page() == model::AppPage::VideoMem,
          "Uncertain save must cancel the queued exit and return to VideoMem");
    check(ui.held() && !ui.enabled() && !ui.reboot_required(), "Inspection must block saves and reboot advice");
    check(!vm.record(now + std::chrono::seconds(1), {}), "Inspection notification must be one-shot");
    check(visible_text(screens.current_screen(), "Ask admin to inspect before retry or reboot.") &&
          !visible_text(screens.current_screen(), "Reboot required"), "Visible inspection warning");
    ui.enter(); ui.confirm(); ui.restore_default(); ui.confirm();
    check(fixture.calls==calls && ui.held(),"Inspection allowed another mutation");
    snap("inspection-required");
    vm.show_page(model::AppPage::Monitor);
    screens.flush_requested_page();
    vm.record(now + std::chrono::seconds(2), {});
    check(screens.monitor_active(), "Inspection redirected deliberate navigation");
    vm.start_exit_hold(now + std::chrono::seconds(3));
    vm.update_exit_hold(now + std::chrono::seconds(6));
    check(!vm.keep_running(), "Deliberate exit after inspection");

    Fixture success;
    viewmodel::BaseViewModel exiting(success);
    auto& save = exiting.video();
    save.open(); save.select(1); save.enter();
    success.reply = Reply::Pending;
    save.confirm();
    exiting.request_quit();
    check(exiting.keep_running(), "Exit must await a pending save");
    success.reply = Reply::Applied;
    check(!exiting.record(now, {}) && !exiting.keep_running() && !save.held() &&
          save.state().configured == 32 && exiting.current_page() == model::AppPage::Monitor,
          "Verified save must honor the queued exit");

    for (Reply result : {Reply::Invalid,Reply::Interrupted,Reply::Applied,Reply::AlreadyActive}) {
        UI independent(fixture);
        independent.open(); independent.select(1); independent.enter();
        fixture.publish=false; fixture.reply=result; independent.confirm();
        check(independent.held(),"Ambiguous save was cleared");
    }
}
}
int main(int argc,char** argv) {
    lv_init();
    try { for (bool dark : {true,false}) run(dark,argc==2 ? argv[1] : ""); }
    catch(const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    lv_deinit();
}
