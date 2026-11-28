#include "asset_manager.h"
#include "base_viewmodel.h"
#include "desktop_simulator_frame.h"
#include "screen_manager.h"
#include "monitor_presentation.h"
#include "screenshot_service.h"
#include "theme.h"

#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
lv_obj_t* find_label(lv_obj_t* root, std::string_view text) {
    if (lv_obj_check_type(root, &lv_label_class) && lv_label_get_text(root) == text) return root;
    for (unsigned i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* found = find_label(lv_obj_get_child(root, i), text)) return found;
    return nullptr;
}

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

lv_area_t bounds(lv_obj_t* obj) {
    lv_area_t box;
    lv_obj_get_coords(obj, &box);
    return box;
}

void check_footer(lv_obj_t* root, const char* active, bool dark) {
    lv_obj_update_layout(root);
    const char* fourth = find_label(root, "Battery 1/2") ? "9  Energy >" :
                         find_label(root, "Energy 2/2") ? "9  Battery <" : "9  Battery";
    const char* third = find_label(root, "Tuning 1/2") ? "8 VideoMem >" : "8  Tuning";
    const std::array names{"4  Monitor", "6  Theme", third, fourth};
    const auto palette = view::palette(dark);
    for (int i = 0; i < 4; ++i) {
        auto* label = find_label(root, names[i]);
        check(label, "Missing navigation label");
        auto slot = bounds(lv_obj_get_parent(label));
        auto text = bounds(label);
        check(slot.x1 == 80*i && slot.x2 == 80*i+79, "Footer slot width or position");
        check(std::abs(text.x1-slot.x1 - (slot.x2-text.x2)) <= 1 && text.x1 >= slot.x1, "Footer centering");
        auto color = std::string_view(active) == names[i] ? palette.primary : palette.text;
        check(lv_color_eq(lv_obj_get_style_text_color(label, LV_PART_MAIN), color), "Footer highlight");
    }
}

void check_gauge(lv_obj_t* root, int percent, const char* status_text, lv_color_t color) {
    lv_obj_update_layout(root);
    auto* gauge = lv_obj_get_parent(find_label(root, "State of charge"));
    auto* track = lv_obj_get_child_by_type(gauge, 0, &lv_obj_class);
    check(track && lv_obj_get_child_count(track) == 1, "Missing SOC track");
    auto card = bounds(gauge);
    auto bar = bounds(track);
    auto fill = bounds(lv_obj_get_child(track, 0));
    check(bar.x1-card.x1 == 8 && card.x2-bar.x2 == 8, "Unequal SOC bar margins");
    check(fill.x1 == bar.x1 && fill.x2 <= bar.x2 &&
          lv_area_get_width(&fill) == lv_area_get_width(&bar) * percent / 100, "SOC fill extent");
    // The unavailable scene has several N/A labels. Select the status within the gauge.
    auto* status = lv_obj_get_child(gauge, -1);
    check(lv_label_get_text(status) == std::string_view(status_text), "Gauge status");
    check(lv_color_eq(lv_obj_get_style_text_color(status, LV_PART_MAIN), color), "Gauge status color");
    auto text = bounds(status);
    check(text.x1 >= card.x1+6 && text.x2 <= card.x2-6 && text.y2 < card.y2, "Status text clipped");
}

void check_capacity(lv_obj_t* root, const char* value) {
    lv_obj_update_layout(root);
    auto* key = find_label(root, "Full/Des");
    auto* label = find_label(root, value);
    check(key && label, "Missing capacity row");
    auto panel = bounds(lv_obj_get_parent(key));
    auto left = bounds(key);
    auto right = bounds(label);
    check(left.x2+4 < right.x1 && right.x2 <= panel.x2-6, "Capacity row collision");
}

void run(bool dark, const std::string& directory) {
    app::AssetManager assets;
    viewmodel::BaseViewModel vm(true);
    vm.set_dark_mode(dark);
    vm.show_page(model::AppPage::Battery);
    app::DesktopSimulatorFrame frame(assets);
    view::apply_lvgl_theme(frame.display(), dark, &lv_font_montserrat_12);
    app::ScreenManager screens(vm, assets);
    screens.start();
    auto* root = screens.current_screen();
    check_footer(root, "9  Energy >", dark);
    telemetry::Sample sample;
    auto scene = [&](const char* name, std::initializer_list<const char*> expected) {
        vm.record(telemetry::Clock::now(), sample);
        lv_obj_update_layout(screens.current_screen());
        for (auto* text : expected) {
            if (!find_label(screens.current_screen(), text)) throw std::runtime_error(text);
        }
        if (!directory.empty()) {
            const auto path = directory + "/" + name + (dark ? "-dark.png" : "-light.png");
            if (!platform::screenshot::capture_active_screen(path).success) throw std::runtime_error(path);
        }
    };
    auto& b = sample.battery;
    using Status = telemetry::BatteryStatus;
    b.present = true;
    b.soc = 98;
    b.status = Status::NotCharging;
    b.health = "Good";
    b.voltage_uv = 4162000;
    b.current_ua = 0;
    b.temperature_decic = 370;
    b.cycles = 3;
    b.charge_now_uah = 1268000;
    b.charge_full_uah = 1685000;
    b.charge_design_uah = 1750000;
    b.power_avg_uw = 0;
    scene("snapshot", {"98%", "Idle", "4.162 V", "0 mA", "37.0 °C", "3", "1685/1750 mAh"});
    check_gauge(root, 98, "Idle", view::palette(dark).text);
    check_capacity(root, "1685/1750 mAh");
    b.soc = 61;
    b.current_ua = 245300;
    b.status = Status::Charging;
    scene("charging", {"61%", "Charging", "+245.3 mA"});
    auto green = [](bool theme) { return lv_color_hex(screen::cpu_fill_color(screen::CpuLoadBand::Green, theme)); };
    check_gauge(root, 61, "Charging", green(dark));
    vm.toggle_dark_mode();
    check_gauge(root, 61, "Charging", green(!dark));
    check_capacity(root, "1685/1750 mAh");
    check_footer(root, "9  Energy >", !dark);
    vm.toggle_dark_mode();
    b.soc = 42;
    b.status = Status::Discharging;
    b.current_ua = -185000;
    scene("discharging", {"42%", "Discharging", "-185 mA"});
    check_gauge(root, 42, "Discharging", lv_color_hex(screen::cpu_fill_color(screen::CpuLoadBand::Red, dark)));
    b = {};
    scene("unavailable", {"State of charge", "N/A"});
    if (find_label(screens.current_screen(), "-185 mA") || find_label(screens.current_screen(), "0 mA"))
        throw std::runtime_error("Unavailable current retained a measurement");
    check_gauge(root, 0, "N/A", view::palette(dark).text);
    b.soc = 0;
    b.status = Status::Charging;
    b.current_ua = -1000;
    b.charge_full_uah = 12345000;
    b.charge_design_uah = 15000000;
    vm.record(telemetry::Clock::now(), sample);
    check(find_label(root, "0%"), "Empty gauge label");
    check_gauge(root, 0, "Charging", green(dark));
    check_capacity(root, "12345/15000 mAh");
    b.soc = 100;
    b.status = Status::Full;
    b.charge_full_uah = b.charge_design_uah = 2147483647;
    vm.record(telemetry::Clock::now(), sample);
    check(find_label(root, "100%"), "Full gauge label");
    check_gauge(root, 100, "Full", view::palette(dark).text);
    check_capacity(root, "2147484/2147484 mAh");
    b.status = Status::Unknown;
    b.charge_full_uah.reset();
    b.charge_design_uah = 1750730;
    vm.record(telemetry::Clock::now(), sample);
    if (!find_label(screens.current_screen(), "N/A/1751 mAh")) throw std::runtime_error("Partial capacity");
    check_gauge(root, 100, "Unknown", view::palette(dark).text);
    b = {};
    b.present = false;
    vm.record(telemetry::Clock::now(), sample);
    check_gauge(root, 0, "No battery", view::palette(dark).text);
    for (const char* destination : {"4  Monitor", "8  Tuning", "9  Battery"}) {
        auto* button = lv_obj_get_parent(find_label(screens.current_screen(), destination));
        lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        screens.flush_requested_page();
        check_footer(screens.current_screen(), vm.current_page() == model::AppPage::Battery ? "9  Energy >" : vm.current_page() == model::AppPage::Tuning ? "8 VideoMem >" : destination, dark);
    }
}
} // namespace

int main(int argc, char** argv) {
    lv_init();
    try {
        for (bool dark : {true, false}) run(dark, argc == 2 ? argv[1] : "");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    lv_deinit();
}
