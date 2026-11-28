#include "battery_screen.h"

#include "bindings.h"
#include "monitor_presentation.h"
#include "fonts/display_fonts.h"
#include "theme.h"
#include <fmt/format.h>

namespace screen {
namespace {

const char* status_text(const telemetry::BatteryReading& battery) {
    if (battery.present == false) return "No battery";
    if (!battery.status) return "N/A";
    using State = telemetry::BatteryStatus;
    switch (*battery.status) {
        case State::Charging: return "Charging";
        case State::Discharging: return "Discharging";
        case State::Full: return "Full";
        case State::NotCharging: return "Idle";
        case State::Unknown: return "Unknown";
    }
    return "N/A";
}

void update(lv_obj_t* label, const std::string& text) {
    if (text != lv_label_get_text(label)) lv_label_set_text(label, text.c_str());
}

std::string mah(std::optional<int> value) {
    return value ? fmt::format("{:.0f}", *value / 1000.0) : "N/A";
}

} // namespace

BatteryScreen::BatteryScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }

void BatteryScreen::build_content(lv_obj_t* content) {
    auto* theme = view_model().dark_mode_subject();
    auto panel = [&](int x, int width) {
        auto* card = lv_obj_create(content);
        lv_obj_remove_style_all(card);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(card, x, 4);
        lv_obj_set_size(card, width, 112);
        // The shared button theme reapplies padding on each toggle. Keep card
        // geometry fixed and update just the colors for these read-only panels.
        reactive::observe_obj(card, theme, [](lv_observer_t* obs, lv_subject_t* subject) {
            auto* panel = lv_observer_get_target_obj(obs);
            const auto colors = view::palette(lv_subject_get_int(subject) != 0);
            lv_obj_set_style_bg_color(panel, colors.button, 0);
            lv_obj_set_style_border_color(panel, colors.border, 0);
        });
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, 4, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_pad_all(card, 0, 0);
        return card;
    };
    auto label = [](lv_obj_t* card, const char* text, const lv_font_t* font,
                     lv_align_t align, int x, int y) {
        auto* obj = lv_label_create(card);
        lv_label_set_text(obj, text);
        lv_obj_set_style_text_font(obj, font, 0);
        lv_obj_align(obj, align, x, y);
        return obj;
    };
    constexpr int gauge_width = 110;
    auto* gauge = panel(4, gauge_width);
    label(gauge, "State of charge", &zpm_montserrat_11, LV_ALIGN_TOP_LEFT, 7, 8);
    soc_ = label(gauge, "", &lv_font_montserrat_28, LV_ALIGN_TOP_LEFT, 6, 27);
    track_ = lv_obj_create(gauge);
    lv_obj_remove_style_all(track_);
    lv_obj_set_size(track_, gauge_width - 2 * 8, 5);
    lv_obj_align(track_, LV_ALIGN_TOP_MID, 0, 69);
    fill_ = lv_obj_create(track_);
    lv_obj_remove_style_all(fill_);
    lv_obj_set_height(fill_, 5);
    for (auto* obj : {track_, fill_}) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(obj, 2, 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    }
    status_ = label(gauge, "", &lv_font_montserrat_14, LV_ALIGN_TOP_LEFT, 7, 84);
    auto* details = panel(118, 198);
    constexpr std::array names{"Voltage", "Current", "Battery temp", "Cycles", "Full/Des"};
    for (unsigned i = 0; i < names.size(); ++i) {
        int y = 5 + 21 * i;
        label(details, names[i], &zpm_montserrat_11, LV_ALIGN_TOP_LEFT, 6, y + 1);
        values_[i] = label(details, "", &zpm_montserrat_13, LV_ALIGN_TOP_RIGHT, -6, y);
    }
    reactive::observe_obj(content, theme, [](lv_observer_t* o, lv_subject_t*) {
        auto& page = *static_cast<BatteryScreen*>(lv_observer_get_user_data(o));
        auto colors = view::palette(page.view_model().is_dark_mode());
        lv_obj_set_style_bg_color(page.track_, colors.border, 0);
        lv_obj_set_style_bg_color(page.fill_, colors.primary, 0);
        page.update_status_color();
    }, this);
    reactive::observe_obj(content, view_model().telemetry_subject(), [](lv_observer_t* o, lv_subject_t*) {
        static_cast<BatteryScreen*>(lv_observer_get_user_data(o))->refresh();
    }, this);
}

void BatteryScreen::update_status_color() {
    const auto& battery = view_model().latest().battery;
    const bool dark = view_model().is_dark_mode();
    auto color = view::palette(dark).text;
    if (battery.present != false && battery.status == telemetry::BatteryStatus::Charging)
        color = lv_color_hex(cpu_fill_color(CpuLoadBand::Green, dark));
    else if (battery.present != false && battery.status == telemetry::BatteryStatus::Discharging)
        color = lv_color_hex(cpu_fill_color(CpuLoadBand::Red, dark));
    if (!lv_color_eq(lv_obj_get_style_text_color(status_, LV_PART_MAIN), color))
        lv_obj_set_style_text_color(status_, color, 0);
}

void BatteryScreen::refresh() {
    const auto& b = view_model().latest().battery;
    update(soc_, b.soc ? fmt::format("{}%", *b.soc) : "N/A");
    const auto width = lv_pct(b.soc.value_or(0));
    if (lv_obj_get_style_width(fill_, LV_PART_MAIN) != width) lv_obj_set_width(fill_, width);
    update(status_, status_text(b));
    update_status_color();
    update(values_[0], b.voltage_uv ? fmt::format("{:.3f} V", *b.voltage_uv / 1e6) : "N/A");
    update(values_[1], !b.current_ua ? "N/A" : *b.current_ua == 0 ? "0 mA" :
                       fmt::format("{:+g} mA", *b.current_ua / 1000.0));
    update(values_[2], b.temperature_decic ? fmt::format("{:.1f} °C", *b.temperature_decic / 10.0) : "N/A");
    update(values_[3], b.cycles ? fmt::format("{}", *b.cycles) : "N/A");
    const auto capacity = b.charge_full_uah || b.charge_design_uah ?
            fmt::format("{}/{} mAh", mah(b.charge_full_uah), mah(b.charge_design_uah)) : "N/A";
    if (capacity != lv_label_get_text(values_[4])) {
        lv_point_t size{};
        lv_text_get_size(&size, capacity.c_str(), &zpm_montserrat_13, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        // Reserve room for Full/Des, the gap and the two card insets.
        lv_obj_set_style_text_font(values_[4], size.x <= 134 ? &zpm_montserrat_13 : &zpm_montserrat_11, 0);
        update(values_[4], capacity);
    }
}

} // namespace screen
