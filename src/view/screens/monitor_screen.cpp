#include "monitor_screen.h"

#include "bindings.h"
#include "fonts/display_fonts.h"
#include "monitor_presentation.h"
#include "theme.h"

#include <fmt/format.h>

#include <cstring>
#include <string>

namespace screen {
namespace {

constexpr int32_t kMargin = 8;
constexpr int32_t kGaugeWidth = 73;
constexpr int32_t kGaugeLabelInset = 2;
constexpr int32_t kPlotX = 160;
constexpr int32_t kPlotWidth = view::kScreenWidth - kMargin - kPlotX;
constexpr int32_t kPlotBorder = 1;

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font,
                viewmodel::BaseViewModel& view_model) {
    auto* result = lv_label_create(parent);
    lv_label_set_text(result, text);
    lv_obj_set_style_text_font(result, font, 0);
    reactive::bind_theme(result, view_model.dark_mode_subject(), reactive::ThemeRole::Text);
    return result;
}

// Integer rounding avoids losing precision when converting a KiB count.
std::uint64_t rounded_mib(std::uint64_t kib) {
    return kib / 1024 + (kib % 1024 >= 512);
}

void update_text(lv_obj_t* label, const std::string& value) {
    if (std::strcmp(lv_label_get_text(label), value.c_str()) != 0) {
        lv_label_set_text(label, value.c_str());
    }
}

int32_t plot_value(telemetry::Percent value) {
    return value ? static_cast<int32_t>(*value) : LV_CHART_POINT_NONE;
}

} // namespace

MonitorScreen::MonitorScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void MonitorScreen::build_content(lv_obj_t* content) {
    for (std::size_t i = 0; i < gauges_.size(); ++i) {
        auto& gauge = gauges_[i];
        gauge.card = lv_obj_create(content);
        lv_obj_remove_style_all(gauge.card);
        lv_obj_clear_flag(gauge.card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(gauge.card, kGaugeWidth, 31);
        lv_obj_set_pos(gauge.card, kMargin + static_cast<int32_t>(i) * (kGaugeWidth + 4), 3);
        lv_obj_set_style_radius(gauge.card, 5, 0);
        lv_obj_set_style_bg_opa(gauge.card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(gauge.card, 1, 0);

        const auto name = fmt::format("CPU {}", i);
        auto* caption = label(gauge.card, name.c_str(), &lv_font_montserrat_10, view_model());
        lv_obj_align(caption, LV_ALIGN_TOP_LEFT, kGaugeLabelInset, 4);
        gauge.value = label(gauge.card, "N/A", &zpm_montserrat_13, view_model());
        lv_obj_align(gauge.value, LV_ALIGN_TOP_RIGHT, -kGaugeLabelInset, 2);

        gauge.bar = lv_bar_create(gauge.card);
        lv_obj_remove_style_all(gauge.bar);
        lv_obj_set_size(gauge.bar, kGaugeWidth - 14, 5);
        lv_obj_align(gauge.bar, LV_ALIGN_BOTTOM_MID, 0, -4);
        lv_obj_set_style_radius(gauge.bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_radius(gauge.bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(gauge.bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(gauge.bar, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_bar_set_range(gauge.bar, 0, 100);

        gauge.missing_indicator = lv_obj_create(gauge.bar);
        lv_obj_remove_style_all(gauge.missing_indicator);
        lv_obj_remove_flag(gauge.missing_indicator, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(gauge.missing_indicator, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(gauge.missing_indicator, 9, 3);
        lv_obj_center(gauge.missing_indicator);
        lv_obj_set_style_radius(gauge.missing_indicator, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(gauge.missing_indicator, LV_OPA_COVER, 0);
    }

    auto* frequency_caption = label(content, "CPU freq", &zpm_montserrat_11, view_model());
    lv_obj_set_pos(frequency_caption, kMargin, 36);
    auto* temperature_caption = label(content, "CPU temp", &zpm_montserrat_11, view_model());
    lv_obj_set_pos(temperature_caption, 85, 36);
    frequency_ = label(content, "N/A", &zpm_montserrat_13, view_model());
    lv_obj_set_pos(frequency_, kMargin, 48);
    temperature_ = lv_label_create(content);
    lv_label_set_text(temperature_, "N/A");
    lv_obj_set_style_text_font(temperature_, &zpm_montserrat_13, 0);
    lv_obj_set_pos(temperature_, 85, 48);

    for (std::size_t i = 0; i < memory_.size(); ++i) {
        auto& row = memory_[i];
        const int y = 65 + 29 * static_cast<int>(i);
        auto* name = label(content, i == 0 ? "RAM" : "SWAP", &zpm_montserrat_11, view_model());
        lv_obj_set_pos(name, kMargin, y + 2);
        row.capacity = label(content, "N/A", &zpm_montserrat_13, view_model());
        lv_obj_align(row.capacity, LV_ALIGN_TOP_RIGHT, kPlotX - 7 - view::kScreenWidth, y);
        row.usage = label(content, "used N/A", &lv_font_montserrat_10, view_model());
        lv_obj_set_pos(row.usage, kMargin, y + 15);
        row.remaining = label(content, i == 0 ? "Avail N/A" : "Free N/A", &lv_font_montserrat_10, view_model());
        lv_obj_align(row.remaining, LV_ALIGN_TOP_RIGHT, kPlotX - 7 - view::kScreenWidth, y + 15);
    }
    build_history(content);
    reactive::observe_obj(content, view_model().exit_progress(), [](lv_observer_t* o, lv_subject_t* subject) {
        static_cast<MonitorScreen*>(lv_observer_get_user_data(o))->refresh_countdown(lv_subject_get_int(subject));
    }, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<MonitorScreen*>(lv_observer_get_user_data(observer))->apply_theme();
    }, this);
    reactive::observe_obj(content, view_model().telemetry_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<MonitorScreen*>(lv_observer_get_user_data(observer))->refresh();
    }, this);
}

void MonitorScreen::refresh_countdown(int elapsed) {
    if (elapsed < 0) {
        if (exit_dialog_.panel) exit_dialog_.show(false);
        return;
    }
    if (!exit_dialog_.panel) {
        exit_dialog_.build(root(), 216, 85);
        auto* title = exit_dialog_.label(10, 7, 166, &zpm_montserrat_15);
        lv_label_set_text(title, "Hold Esc to exit");
        seconds_ = exit_dialog_.label(171, 7, 32, &zpm_montserrat_15);
        progress_ = lv_bar_create(exit_dialog_.panel);
        lv_obj_set_pos(progress_, 10, 35);
        lv_obj_set_size(progress_, 190, 6);
        lv_bar_set_range(progress_, 0, 30);
        auto* hint = exit_dialog_.label(10, 51, 190, &zpm_montserrat_13);
        lv_label_set_text(hint, "Release to cancel.");
    }
    exit_dialog_.style(view_model().is_dark_mode(), false);
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_bg_color(progress_, colors.border, LV_PART_MAIN);
    lv_obj_set_style_bg_color(progress_, colors.primary, LV_PART_INDICATOR);
    lv_bar_set_value(progress_, elapsed, LV_ANIM_OFF);
    lv_label_set_text_fmt(seconds_, "%ds", 3 - elapsed / 10);
    exit_dialog_.show(true);
    if (elapsed == 0) lv_obj_update_layout(progress_);
}

void MonitorScreen::build_history(lv_obj_t* content) {
    auto* heading = label(content, "History  (%)", &lv_font_montserrat_10, view_model());
    lv_obj_set_pos(heading, kPlotX, 38);
    cpu_legend_ = lv_label_create(content);
    lv_label_set_text(cpu_legend_, "CPU");
    lv_obj_set_style_text_font(cpu_legend_, &lv_font_montserrat_10, 0);
    lv_obj_set_pos(cpu_legend_, kPlotX + 91, 38);
    ram_legend_ = lv_label_create(content);
    lv_label_set_text(ram_legend_, "RAM");
    lv_obj_set_style_text_font(ram_legend_, &lv_font_montserrat_10, 0);
    lv_obj_set_pos(ram_legend_, kPlotX + 124, 38);

    chart_ = lv_chart_create(content);
    lv_obj_remove_style_all(chart_);
    lv_obj_remove_flag(chart_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(chart_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(chart_, kPlotWidth, 54);
    lv_obj_set_pos(chart_, kPlotX, 52);
    lv_obj_set_style_bg_opa(chart_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(chart_, kPlotBorder, LV_PART_MAIN);
    lv_obj_set_style_line_width(chart_, 1, LV_PART_MAIN);
    lv_obj_set_style_line_width(chart_, 1, LV_PART_ITEMS);
    lv_obj_set_style_size(chart_, 0, 0, LV_PART_INDICATOR);
    lv_chart_set_type(chart_, LV_CHART_TYPE_LINE);
    lv_chart_set_axis_range(chart_, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_chart_set_div_line_count(chart_, 3, 5);
    lv_chart_set_point_count(chart_, telemetry::History::capacity);
    cpu_series_ = lv_chart_add_series(chart_, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);
    ram_series_ = lv_chart_add_series(chart_, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);

    auto* start = label(content, "-60s", &lv_font_montserrat_10, view_model());
    lv_obj_set_pos(start, kPlotX, 108);
    auto* end = label(content, "Now", &lv_font_montserrat_10, view_model());
    lv_obj_align(end, LV_ALIGN_TOP_RIGHT, -kMargin, 108);
}

void MonitorScreen::refresh_memory(std::size_t index, const std::optional<telemetry::MemoryUsage>& memory) {
    auto& row = memory_[index];
    const bool swap = index == 1;
    const char* remaining_name = swap ? "Free" : "Avail";
    const auto percent = memory ? memory->percent() : telemetry::Percent{};
    const bool off = swap && memory && memory->total_kib == 0 && memory->used_kib == 0;
    if (!percent && !off) {
        update_text(row.usage, "used N/A");
        update_text(row.capacity, "N/A");
        update_text(row.remaining, fmt::format("{} N/A", remaining_name));
        return;
    }

    const auto left_kib = memory->total_kib - memory->used_kib;
    update_text(row.usage, off ? "Off" : fmt::format("{}% used", *percent));
    // Whole MiB at device capacities. Keep enough precision on small pools
    // to avoid reporting a positive total as zero or misleading usage ratios.
    const auto kib = memory->total_kib;
    const int decimals = !kib || kib >= 100 * 1024 ? 0 : kib >= 10 * 1024 ? 1 : kib >= 1024 ? 2 : 3;
    constexpr std::array scales{1, 10, 100, 1000};
    const int scale = scales[decimals];
    const auto total = rounded_mib(kib * scale);
    const auto left = rounded_mib(left_kib * scale);
    const auto quantity = [&](std::uint64_t units) {
        return fmt::format("{:.{}f}", static_cast<double>(units) / scale, decimals);
    };
    update_text(row.capacity, fmt::format("{}/{}MiB", quantity(total-left), quantity(total)));
    update_text(row.remaining, fmt::format("{} {} MiB", remaining_name, quantity(left)));
}

void MonitorScreen::refresh() {
    const auto& history = view_model().history();
    if (history.size() == 0) return;
    const auto& sample = view_model().latest();

    for (std::size_t i = 0; i < gauges_.size(); ++i) {
        auto& gauge = gauges_[i];
        const auto value = sample.cpu[i];
        if (value == gauge.utilization) continue;

        const auto band = cpu_load_band(value);
        if (band != cpu_load_band(gauge.utilization)) {
            const auto color = lv_color_hex(cpu_fill_color(band, view_model().is_dark_mode()));
            lv_obj_set_style_bg_color(gauge.bar, color, LV_PART_INDICATOR);
        }
        if (value) {
            lv_label_set_text_fmt(gauge.value, "%u%%", static_cast<unsigned>(*value));
        } else {
            lv_label_set_text(gauge.value, "N/A");
        }
        if (value.has_value() != gauge.utilization.has_value()) {
            lv_obj_set_flag(gauge.missing_indicator, LV_OBJ_FLAG_HIDDEN, value.has_value());
        }
        lv_bar_set_value(gauge.bar, value.value_or(0), LV_ANIM_OFF);
        gauge.utilization = value;
    }
    refresh_memory(0, sample.ram);
    refresh_memory(1, sample.swap);
    update_text(frequency_, sample.frequency_khz
                ? fmt::format("{:.0f} MHz", *sample.frequency_khz / 1000.0) : "N/A");

    const auto degrees = temperature_degrees(sample.cpu_temperature_mc);
    update_text(temperature_, degrees ? fmt::format("{}°C", *degrees) : "N/A");
    const auto band = temperature_band(degrees);
    if (band != temperature_band_) {
        temperature_band_ = band;
        lv_obj_set_style_text_color(temperature_, lv_color_hex(cpu_fill_color(band, view_model().is_dark_mode())), 0);
    }

    refresh_history(history);
}

void MonitorScreen::refresh_history(const telemetry::History& history) {
    const auto points = history_plot(history);

    auto* cpu = lv_chart_get_series_y_array(chart_, cpu_series_);
    auto* ram = lv_chart_get_series_y_array(chart_, ram_series_);
    bool changed = false;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto next_cpu = plot_value(points[i].cpu);
        const auto next_ram = plot_value(points[i].ram);
        changed |= cpu[i] != next_cpu || ram[i] != next_ram;
        cpu[i] = next_cpu;
        ram[i] = next_ram;
    }
    if (changed) lv_chart_refresh(chart_);
}

void MonitorScreen::apply_theme() {
    const bool dark_mode = view_model().is_dark_mode();
    const auto colors = view::palette(dark_mode);
    lv_obj_set_style_text_color(temperature_, lv_color_hex(cpu_fill_color(temperature_band_, dark_mode)), 0);
    const auto neutral = lv_color_hex(cpu_fill_color(CpuLoadBand::Missing, dark_mode));
    for (const auto& gauge : gauges_) {
        lv_obj_set_style_bg_color(gauge.card, colors.button, 0);
        lv_obj_set_style_border_color(gauge.card, colors.border, 0);
        lv_obj_set_style_bg_color(gauge.bar, colors.border, LV_PART_MAIN);
        const auto fill = cpu_fill_color(cpu_load_band(gauge.utilization), dark_mode);
        lv_obj_set_style_bg_color(gauge.bar, lv_color_hex(fill), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(gauge.missing_indicator, neutral, 0);
    }
    lv_obj_set_style_bg_color(chart_, colors.button, LV_PART_MAIN);
    lv_obj_set_style_line_color(chart_, colors.border, LV_PART_MAIN);
    lv_obj_set_style_border_color(chart_, colors.border, LV_PART_MAIN);
    lv_chart_set_series_color(chart_, cpu_series_, colors.primary);
    lv_chart_set_series_color(chart_, ram_series_, colors.info);
    lv_obj_set_style_text_color(cpu_legend_, colors.primary, 0);
    lv_obj_set_style_text_color(ram_legend_, colors.info, 0);
}

} // namespace screen
