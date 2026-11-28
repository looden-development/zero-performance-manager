#include "asset_manager.h"
#include "base_viewmodel.h"
#include "desktop_simulator_frame.h"
#include "logger.h"
#include "mock_telemetry.h"
#include "monitor_presentation.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "theme.h"

#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

void check(bool condition, const char* error) {
    if (!condition) throw std::runtime_error(error);
}

bool bar_contains(const lv_draw_buf_t& snapshot, const lv_obj_t* card, std::uint32_t color) {
    lv_area_t bar{};
    lv_obj_get_coords(lv_obj_get_child(card, 2), &bar);
    for (int y = bar.y1; y <= bar.y2; ++y) {
        for (int x = bar.x1; x <= bar.x2; ++x) {
            const auto* pixel = snapshot.data + y * snapshot.header.stride + x * 4;
            const auto rgb = (static_cast<std::uint32_t>(pixel[2]) << 16) |
                             (static_cast<std::uint32_t>(pixel[1]) << 8) | pixel[0];
            if (rgb == color) return true;
        }
    }
    return false;
}

using Snapshot = std::unique_ptr<lv_draw_buf_t, decltype(&lv_draw_buf_destroy)>;

Snapshot snapshot(lv_obj_t* root) {
    Snapshot buf(lv_snapshot_take(root, LV_COLOR_FORMAT_ARGB8888), lv_draw_buf_destroy);
    check(buf && buf->header.w == 320 && buf->header.h == 170, "Expected native 320x170 snapshot");
    return buf;
}

void check_gauges(lv_obj_t* root, bool dark_mode) {
    using Band = screen::CpuLoadBand;
    constexpr std::array bands{Band::Green, Band::Yellow, Band::Orange, Band::Red};
    const auto buf = snapshot(root);
    const auto* content = lv_obj_get_child(root, 2);
    for (std::size_t core = 0; core < bands.size(); ++core) {
        const auto* card = lv_obj_get_child(content, core);
        check(bar_contains(*buf, card, screen::cpu_fill_color(bands[core], dark_mode)),
              "Core fill does not match its utilization band");
        lv_area_t caption{}, utilization{};
        lv_obj_get_coords(lv_obj_get_child(card, 0), &caption);
        lv_obj_get_coords(lv_obj_get_child(card, 1), &utilization);
        check(caption.x2 + 2 < utilization.x1, "CPU caption lacks clearance from its percentage");
    }
}

void check_refresh_memory(viewmodel::BaseViewModel& vm, lv_display_t* display,
                          telemetry::MockProvider& mock, telemetry::Clock::time_point latest) {
    const auto update = [&] {
        latest += telemetry::History::interval;
        vm.record(latest, mock.read());
    };

    // Refresh several frames before measuring so layout and renderer caches are populated.
    for (int i = 0; i < 64; ++i) {
        update();
        if (i % 8 == 0) lv_refr_now(display);
    }
    lv_refr_now(display);
    lv_mem_monitor_t warm{};
    lv_mem_monitor(&warm);

    for (std::size_t i = 0; i < 2 * telemetry::History::capacity; ++i) {
        update();
        if (i % 120 == 0) lv_refr_now(display);
    }
    lv_refr_now(display);
    lv_mem_monitor_t after{};
    lv_mem_monitor(&after);

    check(vm.history().size() == telemetry::History::capacity, "Monitor history grew past capacity");
    constexpr std::size_t renderer_cache_margin = 4 * 1024;
    check(after.total_size == warm.total_size && after.free_size + renderer_cache_margin >= warm.free_size,
          "LVGL heap grew beyond the cache margin after two history wraps");
}

lv_obj_t* find_label(lv_obj_t* node, std::string_view text) {
    if (lv_obj_check_type(node, &lv_label_class) && lv_label_get_text(node) == text) return node;
    for (uint32_t i = 0; i < lv_obj_get_child_count(node); ++i) {
        if (auto* hit = find_label(lv_obj_get_child(node, i), text)) return hit;
    }
    return nullptr;
}

void check_labels(lv_obj_t* parent) {
    std::vector<lv_area_t> areas;
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); ++i) {
        auto* obj = lv_obj_get_child(parent, i);
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) continue;
        if (lv_obj_check_type(obj, &lv_label_class)) {
            lv_area_t a{}, limit{};
            lv_obj_get_coords(obj, &a);
            lv_obj_get_coords(parent, &limit);
            check(a.x1 >= limit.x1 && a.x2 <= limit.x2 && a.y1 >= limit.y1 && a.y2 <= limit.y2,
                  lv_label_get_text(obj));
            for (const auto& other : areas)
                if (!(a.x2 < other.x1 || a.x1 > other.x2 || a.y2 < other.y1 || a.y1 > other.y2)) {
                    std::cerr << lv_label_get_text(obj) << " at " << a.x1 << ',' << a.y1 << ".." << a.x2 << ',' << a.y2
                              << " overlaps " << other.x1 << ',' << other.y1 << ".." << other.x2 << ',' << other.y2 << '\n';
                    throw std::runtime_error("Overlapping Monitor labels");
                }
            areas.push_back(a);
        }
        check_labels(obj);
    }
}

void run(const char* output, const std::filesystem::path& scenes) {
    logger::Logger::init();
    lv_init();
    struct LvglLifetime {
        ~LvglLifetime() { lv_deinit(); }
    } lvgl_lifetime;
    app::AssetManager assets;
    viewmodel::BaseViewModel vm(true);
    app::DesktopSimulatorFrame simulator(assets);
    check(simulator.display() != nullptr, "SDL simulator display unavailable");
    view::apply_lvgl_theme(simulator.display(), true, &lv_font_montserrat_12);
    simulator.bind_dark_mode(vm.dark_mode_subject());

    telemetry::MockProvider mock;
    const auto start = telemetry::Clock::now();
    constexpr auto history_samples = static_cast<int>(telemetry::History::capacity);
    app::ScreenManager screens(vm, assets);
    screens.start();
    auto* root = screens.current_screen();
    check(root != nullptr, "Monitor screen unavailable");
    auto capture = [&](const char* stage, bool dark) {
        vm.set_dark_mode(dark);
        lv_obj_update_layout(root);
        check_labels(root);
        if (!scenes.empty()) {
            const auto path = scenes / (std::string(stage) + (dark ? "" : "-light") + "-320x170.png");
            check(platform::screenshot::capture_active_screen(path.string()).success, "Native capture failed");
        }
    };
    for (int i = 0; i < history_samples - 1; ++i) {
        vm.record(start + i * telemetry::History::interval, mock.read());
        if (i == 0) for (bool dark : {true, false}) capture("startup", dark);
    }
    auto current = mock.read();
    current.cpu = {24, 56, 78, 100};
    current.total_cpu = 65;
    current.frequency_khz = 600000;
    auto latest = start + telemetry::History::interval * (history_samples - 1);
    vm.record(latest, current);
    for (bool dark : {true, false}) capture("full-history", dark);
    using Band = screen::CpuLoadBand;
    struct Scene { const char* filename; std::optional<int> mc; const char* text; Band band; };
    const Scene temperatures[] = {{"normal", 48312, "48°C", Band::Green}, {"yellow", 55000, "55°C", Band::Yellow},
        {"orange", 70000, "70°C", Band::Orange}, {"red", 80000, "80°C", Band::Red},
        {"unavailable", {}, "N/A", Band::Missing}};
    for (const auto& scene : temperatures) {
        latest += telemetry::History::interval;
        current.cpu_temperature_mc = scene.mc;
        vm.record(latest, current);
        for (bool dark : {true, false}) {
            capture(scene.filename, dark);
            const auto* temp = find_label(root, scene.text);
            const auto* freq = find_label(root, "600 MHz");
            check(temp && freq && lv_obj_get_y(temp) == lv_obj_get_y(freq), "Frequency-temperature row");
            check(lv_color_to_u32(lv_obj_get_style_text_color(temp, LV_PART_MAIN)) ==
                  lv_color_to_u32(lv_color_hex(screen::cpu_fill_color(scene.band, dark))), "Temperature color");
            check(lv_color_to_u32(lv_obj_get_style_text_color(freq, LV_PART_MAIN)) ==
                  lv_color_to_u32(view::palette(dark).text), "Frequency color");
            lv_font_glyph_dsc_t glyph{};
            check(lv_font_get_glyph_dsc(lv_obj_get_style_text_font(temp, LV_PART_MAIN), &glyph, 0xb0, 0) &&
                  !glyph.is_placeholder && glyph.box_w > 0, "Missing degree glyph");
        }
    }
    vm.tuning().select(4);
    vm.tuning().request_apply();
    vm.tuning().confirm();
    lv_obj_update_layout(root);
    auto* badge = find_label(root, "Sim: Performance");
    check(badge, "Active profile header");
    // Exercise the longer framebuffer text in the native layout.
    lv_label_set_text(badge, "Active: Performance");
    current.frequency_khz = 1000000;
    current.cpu_temperature_mc = 150000;
    current.ram = telemetry::MemoryUsage{1023 * 1024, 1023 * 1024};
    current.swap = current.ram;
    latest += telemetry::History::interval;
    vm.record(latest, current);
    lv_obj_update_layout(root);
    check_labels(root);
    vm.set_dark_mode(true);
    const auto* content = lv_obj_get_child(root, 2);
    const auto* chart = lv_obj_get_child_by_type(content, 0, &lv_chart_class);
    check(chart && lv_chart_get_type(chart) == LV_CHART_TYPE_LINE, "Expected a line chart");
    check(lv_obj_get_width(chart) == 152 && lv_obj_get_height(chart) == 54, "Native history plot dimensions");
    check(find_label(root, "SWAP") && find_label(root, "-60s") && find_label(root, "Now"), "Monitor labels");
    for (auto removed : {"Battery", "Mock / read-only", "Linux / read-only"}) {
        check(!find_label(root, removed), removed);
    }
    check(lv_chart_get_point_count(chart) == 60, "Chart must use one slot per second");
    check(lv_obj_get_style_width(chart, LV_PART_INDICATOR) == 0 &&
          lv_obj_get_style_height(chart, LV_PART_INDICATOR) == 0,
          "Chart must not show point markers");

    check_gauges(root, true);
    if (output) {
        const auto capture = platform::screenshot::capture_active_screen(output);
        if (!capture.success) throw std::runtime_error(capture.error);
    }
    vm.set_dark_mode(false);
    check_gauges(root, false);

    current.cpu[0] = 0;
    current.cpu[1] = std::nullopt;
    vm.record(latest + telemetry::History::interval, current);
    auto buf = snapshot(root);
    const auto* zero = lv_obj_get_child(content, 0);
    const auto* missing = lv_obj_get_child(content, 1);
    check(std::string_view(lv_label_get_text(lv_obj_get_child(zero, 1))) == "0%",
          "Zero is an available reading");
    check(!bar_contains(*buf, zero, screen::cpu_fill_color(screen::CpuLoadBand::Missing, false)),
          "Zero must not show a missing-data indicator");
    check(std::string_view(lv_label_get_text(lv_obj_get_child(missing, 1))) == "N/A",
          "Missing utilization did not display N/A");
    check(bar_contains(*buf, missing, screen::cpu_fill_color(screen::CpuLoadBand::Missing, false)),
          "Missing utilization lacks a neutral indicator");
    check(!bar_contains(*buf, missing, screen::cpu_fill_color(screen::CpuLoadBand::Yellow, false)),
          "Missing utilization kept the previous colored fill");
    buf.reset();
    lv_label_set_text(badge, "Sim: Performance");
    // Real ZPM-05A totals, with fixed synthetic headroom to distinguish
    // available/free measurements from used memory and nominal ARM capacity.
    struct LayoutCase {
        unsigned ram_kib, swap_mib;
        const char *ram_ratio, *ram_percent, *swap_ratio, *swap_percent;
    };
    const LayoutCase capacities[] = {
        {361392,352,"226/353MiB","64% used","91/352MiB","26% used"},
        {392048,382,"256/383MiB","67% used","121/382MiB","32% used"},
        {424752,414,"288/415MiB","69% used","153/414MiB","37% used"},
        {457456,446,"320/447MiB","72% used","185/446MiB","41% used"},
        {473808,462,"336/463MiB","73% used","201/462MiB","44% used"}
    };
    current.cpu = {24, 56, 78, 100};
    current.cpu_temperature_mc = 48312;
    auto record = [&] {
        latest += telemetry::History::interval;
        vm.record(latest, current);
    };
    for (const auto& c : capacities) {
        current.ram = telemetry::MemoryUsage{c.ram_kib - 127 * 1024, c.ram_kib};
        current.swap = telemetry::MemoryUsage{(c.swap_mib - 261) * 1024, c.swap_mib * 1024};
        record();
        for (bool dark : {true,false}) {
            const auto scene = "memory-" + std::to_string(c.ram_kib);
            capture(scene.c_str(), dark);
            for (auto text : {c.ram_ratio, c.ram_percent, c.swap_ratio, c.swap_percent, "Avail 127 MiB", "Free 261 MiB"})
                check(find_label(root, text), text);
        }
    }
    current.ram.reset();
    current.swap = telemetry::MemoryUsage{0,0};
    record();
    for (bool dark : {true,false}) {
        capture("memory-off",dark);
        for (auto text : {"Avail N/A", "Off", "0/0MiB", "Free 0 MiB"}) check(find_label(root,text),text);
    }
    current.ram = telemetry::MemoryUsage{1200,2000};
    current.swap.reset();
    record();
    for (auto text : {"60% used","1.17/1.95MiB","Avail 0.78 MiB","Free N/A"})
        check(find_label(root,text),text);
    current.swap = telemetry::MemoryUsage{0,512};
    record();
    check(find_label(root,"0% used") && find_label(root,"Free 0.500 MiB"), "Small enabled swap");
    check_refresh_memory(vm, simulator.display(), mock, latest + telemetry::History::interval);
}

} // namespace

int main(int argc, char** argv) {
    const bool scenes = argc == 3 && std::string_view(argv[1]) == "--scenes";
    if (argc > 2 && !scenes) return 2;
    try {
        run(argc == 2 ? argv[1] : nullptr, scenes ? argv[2] : "");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
