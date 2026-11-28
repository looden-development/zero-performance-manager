#include "asset_manager.h"
#include "base_viewmodel.h"
#include "desktop_simulator_frame.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "theme.h"

#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using namespace std::chrono_literals;
lv_obj_t* label(lv_obj_t* node, std::string_view text) {
    if (lv_obj_check_type(node, &lv_label_class) && lv_label_get_text(node) == text) return node;
    for (unsigned i = 0; i < lv_obj_get_child_count(node); ++i)
        if (auto* found = label(lv_obj_get_child(node, i), text)) return found;
    return nullptr;
}
void verify_bounds(lv_obj_t* parent) {
    lv_area_t card;
    lv_obj_get_coords(parent, &card);
    for (unsigned i = 0; i < lv_obj_get_child_count(parent); ++i) {
        auto* child = lv_obj_get_child(parent,i);
        if (lv_obj_check_type(child, &lv_label_class)) {
            lv_area_t box;
            lv_obj_get_coords(child, &box);
            if (box.x1 < card.x1 || box.y1 < card.y1 || box.x2 > card.x2 || box.y2 > card.y2)
                throw std::runtime_error(lv_label_get_text(child));
        }
        verify_bounds(child);
    }
}
void render(bool dark, const std::string& directory) {
    app::AssetManager assets;
    viewmodel::BaseViewModel vm(true);
    vm.set_dark_mode(dark);
    vm.show_page(model::AppPage::Energy);
    app::DesktopSimulatorFrame frame(assets);
    view::apply_lvgl_theme(frame.display(), dark, &lv_font_montserrat_12);
    app::ScreenManager screens(vm, assets);
    screens.start();
    auto* root = screens.current_screen();
    telemetry::Sample sample;
    sample.battery_fresh = true;
    auto& b = sample.battery;
    b.present = true;
    b.soc = 75;
    b.charge_full_uah = 1685000;
    b.charge_now_uah = 1268000;
    b.voltage_uv = 4163000;
    b.current_ua = -319000;
    b.status = telemetry::BatteryStatus::Discharging;
    auto time = telemetry::Clock::time_point{};
    auto tick = [&] { vm.record(time, sample); time += 5s; };
    auto check_runtime = [&](const char* value, const char* hint, lv_color_t color) {
        // Look inside the runtime panel, since both upper panels can contain Idle or N/A.
        const bool charging = vm.energy().runtime_state() == telemetry::RuntimeState::Charging;
        auto* title = label(root, charging ? "Estimated charge time" : "Estimated runtime");
        if (!title) throw std::runtime_error("Wrong time panel title");
        auto* panel = lv_obj_get_parent(title);
        for (const auto* text : {value, hint}) {
            auto* obj = label(panel, text);
            if (!obj || !lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), color))
                throw std::runtime_error(text);
        }
    };
    auto capture = [&](const char* name, std::initializer_list<const char*> texts) {
        lv_obj_update_layout(root);
        verify_bounds(root);
        for (const auto* text : texts)
            if (!label(root, text)) throw std::runtime_error(text);
        if (!directory.empty() && !platform::screenshot::capture_active_screen(
                directory + "/" + name + (dark ? "-dark.png" : "-light.png")).success)
            throw std::runtime_error("PNG capture failed");
    };
    tick();
    sample.battery_fresh = false;
    vm.record(time-4s,sample);
    if (vm.energy().size() != 1) throw std::runtime_error("Cached gauge was counted twice");
    sample.battery_fresh = true;
    tick(); tick();
    capture("collecting", {"Energy 2/2", "9  Battery <", "Collecting data", "-1.33 W"});
    for (int i=0; i<58; ++i) {
        b.current_ua = -319000 - (i % 9)*9000;
        tick();
    }
    b.current_ua = -319000; tick();
    capture("discharging", {"At current usage", "~3.5 h", "-1.33 W"});
    check_runtime("~3.5 h", "At current usage", view::palette(dark).text);
    b.soc = 100; b.charge_now_uah = 1298000;
    b.status = telemetry::BatteryStatus::Charging;
    b.power_avg_uw = -34000;
    b.voltage_uv = 4235000;
    for (int i=0; i<12; ++i) { b.current_ua = 244000 + (i%4)*6000; tick(); }
    capture("charging-unavailable", {"Estimated charge time", "Charging", "+1.11 W", "N/A"});
    check_runtime("N/A", "Data unavailable", view::palette(dark).text);
    b.time_to_full_seconds = 300; tick();
    capture("charging-low-confidence", {"Charging", "~5 min", "Low confidence"});
    check_runtime("~5 min", "Low confidence", view::palette(dark).warning);
    b.charge_now_uah = 1685000; tick(); // SOC remains at 100% while charging.
    capture("charging-native", {"Estimated charge time", "~5 min", "Gauge estimate"});
    check_runtime("~5 min", "Gauge estimate", view::palette(dark).primary);
    vm.toggle_dark_mode();
    check_runtime("~5 min", "Gauge estimate", view::palette(!dark).primary);
    vm.toggle_dark_mode();
    b.soc.reset(); b.charge_now_uah.reset(); b.charge_full_uah.reset();
    b.time_to_full_seconds = 4800; tick();
    check_runtime("~1h 20m", "Gauge estimate", view::palette(dark).primary);
    b.time_to_full_seconds = 1; tick();
    check_runtime("~1 min", "Gauge estimate", view::palette(dark).primary);
    b.time_to_full_seconds = 3600; tick();
    check_runtime("~1h", "Gauge estimate", view::palette(dark).primary);
    b.time_to_full_seconds = std::numeric_limits<int>::max(); tick();
    check_runtime("~24855 d", "Gauge estimate", view::palette(dark).primary);
    lv_obj_update_layout(root);
    verify_bounds(root);
    b.time_to_full_seconds = 0; tick();
    check_runtime("Finishing", "Still charging", view::palette(dark).primary);
    b.time_to_full_seconds.reset(); tick();
    check_runtime("N/A", "Data unavailable", view::palette(dark).text);
    b.charge_full_uah = 1685000; b.time_to_full_seconds = 300;
    b.status = telemetry::BatteryStatus::NotCharging;
    b.current_ua = 0;
    for (int i=0; i<9; ++i) tick();
    capture("idle", {"Idle", "0.00 W", "N/A"});
    b.status = telemetry::BatteryStatus::Discharging;
    check_runtime("N/A", "Idle", view::palette(dark).text);
    b.current_ua = -320000; b.voltage_uv = 4143000;
    b.soc = 99; b.charge_now_uah = 1286000;
    for (int i=0; i<12; ++i) tick();
    check_runtime("N/A", "Collecting data", view::palette(dark).text);
    tick();
    capture("low-confidence", {"Low confidence", "~4 h", "-1.33 W"});
    check_runtime("~4 h", "Low confidence", view::palette(dark).warning);
    vm.toggle_dark_mode();
    check_runtime("~4 h", "Low confidence", view::palette(!dark).warning);
    vm.toggle_dark_mode();
    b.soc = 76; tick();
    check_runtime("~4 h", "At current usage", view::palette(dark).text);
    b = {};
    for (int i=0; i<4; ++i) tick();
    // A valid point follows missing observations, then a missing endpoint.
    b.current_ua = 0; b.voltage_uv = 4000000; tick(); b = {}; tick();
    capture("unavailable", {"Data unavailable", "N/A"});
    auto* graph = lv_obj_get_parent(label(root, "Battery power · 5 min"));
    auto* chart = lv_obj_get_child_by_type(graph, 0, &lv_chart_class);
    auto* y = lv_chart_get_series_y_array(chart, lv_chart_get_series_next(chart, nullptr));
    if (y[60] != LV_CHART_POINT_NONE || y[59] != 0 || y[58] != LV_CHART_POINT_NONE)
        throw std::runtime_error("Plot gap or valid zero lost");

    b.present = true; b.status = telemetry::BatteryStatus::Discharging;
    b.current_ua = -1000000; b.voltage_uv = 4143000; b.soc = 100;
    b.charge_now_uah = b.charge_full_uah = 1000000;
    for (int i=0; i<13; ++i) tick();
    auto formatted = [&](int charge, const char* expected) {
        b.charge_now_uah = b.charge_full_uah = charge;
        tick();
        check_runtime(expected, "At current usage", view::palette(dark).text);
    };
    formatted(499999, "<0.5 h");
    formatted(500000, "~0.5 h");
    formatted(749999, "~0.5 h");
    formatted(750000, "~1 h");
    formatted(999000000, "~999 h");
    formatted(999000001, ">999 h");
    b.soc = 0; b.charge_now_uah = 0; tick();
    check_runtime("0 h", "At current usage", view::palette(dark).text);
}
} // namespace
int main(int argc, char** argv) {
    lv_init();
    try { for (bool dark : {true,false}) render(dark, argc == 2 ? argv[1] : ""); }
    catch (const std::exception& err) { std::fprintf(stderr, "%s\n", err.what()); return 1; }
    lv_deinit();
}
