#include "energy_screen.h"

#include "bindings.h"
#include "fonts/display_fonts.h"
#include "theme.h"
#include <algorithm>
#include <cmath>
#include <fmt/format.h>

namespace screen {
namespace {
const char* context(const telemetry::BatteryReading& b) {
    using Status = telemetry::BatteryStatus;
    if (!b.status || b.present == false) return "N/A";
    switch (*b.status) {
        case Status::Charging: return "Charging";
        case Status::Discharging: return "Discharging";
        case Status::NotCharging: return "Idle";
        case Status::Full: return "Full";
        case Status::Unknown: return "Unknown";
    }
    return "N/A";
}

const char* runtime_hint(telemetry::RuntimeState state) {
    using State = telemetry::RuntimeState;
    switch (state) {
        case State::Collecting: return "Collecting data";
        case State::Estimated: return "At current usage";
        case State::LowConfidence: return "Low confidence";
        case State::LowLoad: return "Low discharge current";
        case State::Charging: return "Charging";
        case State::Idle: return "Idle";
        case State::Unavailable: return "Data unavailable";
    }
    return "Data unavailable";
}

std::string power_text(std::optional<double> watts) {
    if (!watts) return "N/A";
    if (*watts == 0) return "0.00 W";
    if (std::abs(*watts) >= 1000) return fmt::format("{:+.2g} W", *watts);
    return fmt::format("{:+.2f} W", *watts);
}

std::string charge_time_text(int seconds) {
    if (seconds == 0) return "Finishing";
    const int minutes = seconds / 60 + (seconds % 60 != 0);
    if (minutes < 60) return fmt::format("~{} min", minutes);
    if (minutes >= 100 * 60) return fmt::format("~{} d", (minutes + 720) / 1440);
    if (minutes % 60 == 0) return fmt::format("~{}h", minutes / 60);
    return fmt::format("~{}h {}m", minutes / 60, minutes % 60);
}

std::string hours_text(std::optional<double> hours) {
    if (!hours) return "N/A";
    if (*hours == 0) return "0 h";
    if (*hours < 0.5) return "<0.5 h";
    if (*hours > 999) return ">999 h";
    return fmt::format("~{:g} h", std::round(*hours * 2) / 2);
}
} // namespace

EnergyScreen::EnergyScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }

void EnergyScreen::build_content(lv_obj_t* content) {
    auto* theme = view_model().dark_mode_subject();
    auto panel = [&](int x, int y, int w, int h) {
        auto* obj = lv_obj_create(content);
        lv_obj_remove_style_all(obj);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(obj, x, y);
        lv_obj_set_size(obj, w, h);
        lv_obj_set_style_radius(obj, 4, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
        reactive::observe_obj(obj, theme, [](lv_observer_t* obs, lv_subject_t* subject) {
            const auto colors = view::palette(lv_subject_get_int(subject) != 0);
            auto* target = lv_observer_get_target_obj(obs);
            lv_obj_set_style_bg_color(target, colors.button, 0);
            lv_obj_set_style_border_color(target, colors.border, 0);
        });
        return obj;
    };
    auto label = [](lv_obj_t* parent, const char* text, int x, int y, const lv_font_t* font) {
        auto* obj = lv_label_create(parent);
        lv_label_set_text(obj, text);
        lv_obj_set_style_text_font(obj, font, 0);
        lv_obj_align(obj, x < 0 ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, x, y);
        return obj;
    };
    auto* left = panel(4, 2, 166, 57);
    label(left, "Battery power", 6, 2, &zpm_montserrat_11);
    mode_ = label(left, "", -5, 3, &lv_font_montserrat_10);
    power_ = label(left, "N/A", 6, 15, &lv_font_montserrat_20);
    average_ = label(left, "60s avg   N/A", 6, 39, &zpm_montserrat_11);
    auto* right = panel(173, 2, 143, 57);
    time_title_ = label(right, "Estimated runtime", 6, 2, &zpm_montserrat_11);
    runtime_ = label(right, "N/A", 6, 15, &lv_font_montserrat_20);
    hint_ = label(right, "Data unavailable", 6, 39, &zpm_montserrat_11);
    auto* graph = panel(4, 62, 312, 57);
    label(graph, "Battery power · 5 min", 6, 1, &zpm_montserrat_11);
    session_ = label(graph, "Discharged  0.000 Wh", -6, 1, &zpm_montserrat_11);
    upper_ = label(graph, "+0.5", 5, 13, &lv_font_montserrat_10);
    label(graph, "0 W", 5, 28, &lv_font_montserrat_10);
    lower_ = label(graph, "-0.5", 5, 42, &lv_font_montserrat_10);
    chart_ = lv_chart_create(graph);
    lv_obj_remove_style_all(chart_);
    lv_obj_remove_flag(chart_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(chart_, 40, 18);
    lv_obj_set_size(chart_, 264, 32);
    lv_obj_set_style_line_width(chart_, 1, LV_PART_MAIN);
    lv_obj_set_style_line_width(chart_, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(chart_, 2, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(chart_, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_chart_set_div_line_count(chart_, 3, 0);
    lv_chart_set_axis_range(chart_, LV_CHART_AXIS_PRIMARY_Y, -1000, 1000);
    lv_chart_set_point_count(chart_, telemetry::Energy::capacity);
    series_ = lv_chart_add_series(chart_, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);
    reactive::observe_obj(content, theme, [](lv_observer_t* obs, lv_subject_t* subject) {
        auto& page = *static_cast<EnergyScreen*>(lv_observer_get_user_data(obs));
        const auto colors = view::palette(lv_subject_get_int(subject) != 0);
        lv_obj_set_style_line_color(page.chart_, colors.text_disabled, LV_PART_MAIN);
        lv_chart_set_series_color(page.chart_, page.series_, colors.info);
        page.update_time_panel();
    }, this);
    reactive::observe_obj(content, view_model().telemetry_subject(), [](lv_observer_t* obs, lv_subject_t*) {
        static_cast<EnergyScreen*>(lv_observer_get_user_data(obs))->refresh();
    }, this);
}

void EnergyScreen::update_time_panel() {
    const auto& energy = view_model().energy();
    const auto state = energy.runtime_state();
    const auto colors = view::palette(view_model().is_dark_mode());
    const bool charging = state == telemetry::RuntimeState::Charging;
    lv_label_set_text(time_title_, charging ? "Estimated charge time" : "Estimated runtime");
    auto color = colors.text;
    if (charging) {
        const auto& b = view_model().latest().battery;
        const auto seconds = b.time_to_full_seconds;
        const bool valid = seconds && *seconds >= 0;
        const char* hint = "Data unavailable";
        if (valid) {
            const bool mismatch = b.charge_mismatch().value_or(false);
            color = mismatch ? colors.warning : colors.primary;
            hint = *seconds == 0 ? "Still charging" : mismatch ? "Low confidence" : "Gauge estimate";
        }
        lv_label_set_text(runtime_, valid ? charge_time_text(*seconds).c_str() : "N/A");
        lv_label_set_text(hint_, hint);
    } else {
        if (state == telemetry::RuntimeState::LowConfidence) color = colors.warning;
        lv_label_set_text(runtime_, hours_text(energy.runtime_hours()).c_str());
        lv_label_set_text(hint_, runtime_hint(state));
    }
    lv_obj_set_style_text_color(runtime_, color, 0);
    lv_obj_set_style_text_color(hint_, color, 0);
}

void EnergyScreen::refresh() {
    const auto& energy = view_model().energy();
    if (!energy.size()) return;
    const auto& latest = energy.point(energy.size() - 1);
    if (rendered_ == latest.time) return;
    rendered_ = latest.time;
    lv_label_set_text(power_, power_text(latest.watts()).c_str());
    lv_label_set_text(mode_, context(view_model().latest().battery));
    lv_label_set_text(average_, fmt::format("60s avg   {}", power_text(energy.average_watts())).c_str());
    update_time_panel();
    const auto wh = energy.discharged_wh();
    lv_label_set_text(session_, fmt::format("Discharged  {} Wh", wh < 1000 ? fmt::format("{:.3f}", wh) :
                                            fmt::format("{:.3g}", wh)).c_str());

    double limit = 0.5;
    for (std::size_t i = 0; i < energy.size(); ++i)
        while (std::abs(energy.point(i).watts().value_or(0)) > limit) limit *= 2;
    const auto scale = limit < 1000 ? fmt::format("{:g}", limit) : fmt::format("{:.1g}", limit);
    lv_label_set_text(upper_, ("+" + scale).c_str());
    lv_label_set_text(lower_, ("-" + scale).c_str());
    auto* values = lv_chart_get_series_y_array(chart_, series_);
    std::fill_n(values, telemetry::Energy::capacity, LV_CHART_POINT_NONE);
    for (std::size_t i = 0; i < energy.size(); ++i) {
        const auto& p = energy.point(i);
        const auto age = (latest.time - p.time) / std::chrono::seconds(5);
        const auto watts = p.watts();
        values[telemetry::Energy::capacity - 1 - age] = watts ?
            static_cast<int32_t>(std::round(1000 * *watts / limit)) : LV_CHART_POINT_NONE;
    }
    lv_chart_refresh(chart_);
}
} // namespace screen
