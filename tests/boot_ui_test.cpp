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
using Control = viewmodel::CpuTuning::Control;
void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }

struct Boot final : platform::BootControl {
    platform::BootState state{true,true,nullptr,true};
    Reply result=Reply::Applied;
    bool update=true;
    int calls=0;
    const cpufreq::Profile* target{};
    platform::BootState read_boot() const override { return state; }
    Reply change_boot(const cpufreq::Profile* p) override {
        ++calls;
        target=p;
        return poll();
    }
    Reply poll() override {
        if (result==Reply::Applied && update) state.saved=target;
        return result;
    }
};
struct Runtime final : platform::ProfileAuthorization {
    cpufreq::MockPolicy& cpu;
    explicit Runtime(cpufreq::MockPolicy& p):cpu(p){}
    Reply result=Reply::Applied;
    bool held=false;
    int calls=0;
    const cpufreq::Profile* target{};
    Reply start(const cpufreq::Profile& p) override { ++calls; target=&p; return poll(); }
    Reply poll() override {
        if (result==Reply::Applied) cpufreq::apply(cpu,target->id);
        return result;
    }
    bool recovery_held() const override { return held; }
};

void run(bool dark, std::string directory) {
    cpufreq::MockPolicy cpu;
    Boot boot;
    Runtime runtime(cpu);
    app::AssetManager assets;
    viewmodel::BaseViewModel vm(cpu,runtime,&boot);
    vm.set_dark_mode(dark);
    vm.show_page(model::AppPage::Tuning);
    app::DesktopSimulatorFrame frame(assets);
    view::apply_lvgl_theme(frame.display(),dark,&lv_font_montserrat_12);
    app::ScreenManager screens(vm,assets);
    screens.start();
    auto& ui=vm.tuning();
    auto capture=[&](const char* scene) {
        if (directory.empty()) return;
        lv_obj_update_layout(screens.current_screen());
        const auto file=directory+"/"+scene+(dark ? "-dark.png" : "-light.png");
        check(platform::screenshot::capture_active_screen(file).success,"Screenshot failed");
    };
    auto perform=[&](Control c) { ui.activate(c); check(ui.confirming(),"Missing confirmation"); ui.confirm(); };
    capture("disabled");
    ui.select(3);
    ui.move_focus(1); check(ui.focus()==Control::Apply,"Grid down");
    ui.cycle(1); check(ui.focus()==Control::SetBoot,"Grid right");
    ui.enter(); check(ui.confirming() && !boot.calls,"Premature boot write");
    capture("power-boot-warning");
    ui.cancel(); ui.enter(); ui.confirm();
    check(boot.state.saved==&ui.selected() && ui.policy()->current.governor=="ondemand" && !runtime.calls,
          "Save changed runtime");
    capture("saved-power-active-balanced");
    ui.select(4); ui.request_apply(); capture("performance-runtime-warning"); ui.cancel();
    ui.activate(Control::SetBoot); capture("performance-boot-warning"); ui.cancel();
    perform(Control::Apply);
    check(std::string(ui.active_name())=="Performance" && boot.state.saved->id==std::string_view("power"),"Apply changed preference");
    capture("active-performance-saved-power");
    ui.activate(Control::DisableBoot); ui.cancel();
    check(boot.state.saved,"Cancel disabled boot");
    perform(Control::DisableBoot);
    check(!boot.state.saved && runtime.calls==1,"Disable changed runtime");
    perform(Control::SetBoot);
    ui.restore_default(); capture("restore-default"); ui.cancel();
    boot.result=Reply::Denied;
    perform(Control::Default);
    check(runtime.calls==1 && boot.state.saved && std::string(ui.status()).find("denied")!=std::string::npos,"Failed disable ran runtime");
    capture("authorization-denied");
    boot.result=Reply::Applied;
    boot.update=false;
    perform(Control::Default);
    check(runtime.calls==1 && std::string(ui.status()).find("mismatch")!=std::string::npos,"Unverified disable ran runtime");
    boot.update=true;
    runtime.result=Reply::Denied;
    perform(Control::Default);
    check(!boot.state.saved && std::string(ui.status()).find("Boot disabled; runtime authorization denied")!=std::string::npos,"Partial restore lost");
    capture("restore-partial");
    runtime.result=Reply::Pending;
    perform(Control::SetBoot);
    boot.result=Reply::Pending;
    perform(Control::Default);
    auto calls=boot.calls;
    ui.confirm(); ui.enter(); ui.restore_default();
    check(ui.pending() && calls==boot.calls && runtime.calls==2,"Concurrent restore");
    boot.result=Reply::Applied;
    ui.poll_request();
    check(ui.pending() && !boot.state.saved && runtime.calls==3,"Restore phases");
    runtime.result=Reply::Applied;
    ui.poll_request();
    check(!ui.pending() && std::string(ui.active_name())=="Balanced" && !boot.state.saved,"Restore readback");
    boot.state={false,false,nullptr,false}; ui.refresh_policy();
    check(!ui.default_available() && ui.available() && !ui.enabled(Control::SetBoot),"Missing boot components blocked runtime");
    runtime.held=true; ui.refresh_policy();
    check(!ui.available() && !ui.enabled(Control::SetBoot),"Recovery gate bypass");
}
}
int main(int argc,char** argv) {
    lv_init();
    try { for(bool dark:{true,false}) run(dark,argc==2 ? argv[1] : ""); }
    catch(const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    lv_deinit();
}
