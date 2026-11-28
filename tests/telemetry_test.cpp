#include "linux_telemetry.h"
#include "mock_telemetry.h"
#include "monitor_presentation.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <tuple>
#include <cmath>
#include <thread>

namespace {

#define CHECK(expression) \
    do { \
        if (!(expression)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expression); \
    } while (false)

using namespace telemetry;
namespace fs = std::filesystem;

void fixture(const fs::path& path, const char* contents) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path);
    file << contents;
    file.close();
    CHECK(file);
}

void parsing(const fs::path& root) {
    std::istringstream stat(
        "cpu 101 10 20 800 20 1 2 3 66 7\n"
        "cpu0 12 3 4 200 6 1 0 2 9 1\n"
        "cpu2 1 2 3 4\n"
        "cpu3 0 0 broken 40\n"
        "cpu4 900 0 1 300 0 0 0 0\n"
        "intr 3\n");
    const auto counters = parse_cpu_stat(stat);
    CHECK(counters[0] && counters[0]->active == 137 && counters[0]->idle == 820);
    CHECK(counters[1] && counters[1]->active == 22 && counters[1]->idle == 206);
    CHECK(!counters[2] && counters[3] && counters[3]->active == 6 && !counters[4]);

    fixture(root / "proc/stat", "cpu 10 0 0 100\ncpu0 5 0 0 50\ncpu1 5 0 0 50\n");
    fixture(root / "proc/meminfo",
            "MemTotal: 2000 kB\nMemFree: 100 kB\nMemAvailable: 800 kB\nSwapTotal: 800 kB\nSwapFree: 600 kB\n");
    fixture(root / "sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "900000\n");
    fixture(root / "sys/devices/system/cpu/cpu1/cpufreq/cpuinfo_cur_freq", "1100000\n");

    const auto supplies = root / "sys/class/power_supply";
    fixture(supplies / "AC/type", "Mains\n");
    fixture(supplies / "DEVICE/type", "Battery\n");
    fixture(supplies / "DEVICE/scope", "Device\n");
    fixture(supplies / "BAT0/type", "Battery\n");
    fixture(supplies / "BAT0/present", "0\n");
    fixture(supplies / "BAT1/type", "Battery\n");
    fixture(supplies / "BAT1/capacity", "71\n");
    fixture(supplies / "BAT1/status", "Charging\n");

    LinuxProvider provider(root / "proc", root / "sys");
    const auto first = provider.read();
    CHECK(!first.total_cpu && !first.cpu[0]);
    CHECK(first.ram && first.ram->used_kib == 1200 && first.ram->percent() == 60);
    CHECK(first.swap && first.swap->used_kib == 200 && first.swap->percent() == 25);
    CHECK(first.frequency_khz == 1000000);
    CHECK(first.battery.soc == 71 && first.battery.status == BatteryStatus::Charging);

    fixture(root / "proc/stat", "cpu 60 0 0 150\ncpu0 45 0 0 60\ncpu1 15 0 0 90\n");
    const auto next = provider.read();
    CHECK(next.total_cpu == 50 && next.cpu[0] == 80 && next.cpu[1] == 20);
    CHECK(!next.cpu[2] && !next.cpu[3]);
    CHECK(!provider.read().total_cpu);

    fixture(root / "proc/stat", "cpu 6 0 0 15\n");
    CHECK(!provider.read().total_cpu);
    fixture(root / "proc/stat", "cpu 6 0 0 25\ncpu0 2 0 0 5\n");
    const auto reset = provider.read();
    CHECK(reset.total_cpu == 0 && !reset.cpu[0]);
}

void missing_sensors(const fs::path& root) {
    LinuxProvider empty(root / "absent/proc", root / "absent/sys");
    const auto missing = empty.read();
    for (const auto cpu : missing.cpu) CHECK(!cpu);
    CHECK(!missing.total_cpu && !missing.ram && !missing.swap);
    CHECK(!missing.frequency_khz && !missing.battery.soc && !missing.battery.status);

    fixture(root / "proc/meminfo",
            "MemTotal: 1000 kB\nMemAvailable: -5 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n");
    fixture(root / "sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "123MHz\n");
    fixture(root / "sys/class/power_supply/BAT0/type", "Battery\n");
    fixture(root / "sys/class/power_supply/BAT0/capacity", "101\n");
    fixture(root / "sys/class/power_supply/BAT0/status", "Full\n");
    LinuxProvider provider(root / "proc", root / "sys");
    const auto partial = provider.read();
    CHECK(!partial.ram && partial.swap && partial.swap->total_kib == 0 && !partial.swap->percent());
    CHECK(!partial.frequency_khz && !partial.battery.soc && partial.battery.status == BatteryStatus::Full);

    fixture(root / "proc/meminfo", "MemTotal: 1000 kB\nMemAvailable: 1001 kB\nSwapTotal: 4 kB\n");
    const auto invalid = provider.read();
    CHECK(!invalid.ram && !invalid.swap);
}

void history() {
    static_assert(History::capacity == 60);
    History samples;
    CHECK(samples.size() == 0);
    const auto start = Clock::time_point{};
    for (std::size_t i = 0; i < 2 * History::capacity; ++i) {
        Sample sample;
        sample.total_cpu = i % 101;
        samples.push(start + History::interval * i, sample);
    }
    CHECK(samples.size() == History::capacity);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        CHECK(samples[i].cpu == (i + History::capacity) % 101);
        CHECK(samples[i].time == start + History::interval * (i + History::capacity));
    }
    const auto last = samples[samples.size() - 1].time;
    const auto after_gap = last + History::window;
    samples.push(after_gap, {});
    CHECK(samples.size() == 1 && samples[0].time == after_gap);

    // Even a faster producer cannot overrun the array.
    for (std::size_t i = 0; i <= History::capacity; ++i) {
        Sample sample;
        sample.total_cpu = i % 101;
        samples.push(after_gap, sample);
    }
    CHECK(samples.size() == History::capacity && samples[0].cpu == 1);
}

void memory() {
    static_assert(std::is_trivially_copyable_v<History>);
    static_assert(sizeof(History) <= History::capacity * sizeof(HistoryEntry) + 4 * sizeof(std::size_t));

    History samples;
    const auto start = Clock::time_point{};
    for (std::size_t i = 0; i < History::capacity; ++i) {
        samples.push(start + History::interval * i, {});
    }
    const auto* storage = &samples[0];
    for (std::size_t i = History::capacity; i < 21 * History::capacity; ++i) {
        samples.push(start + History::interval * i, {});
        CHECK(samples.size() == History::capacity);
        CHECK(&samples[samples.size() - 1] == storage + i % History::capacity);
    }
    std::cout << sizeof(History) << " bytes of inline storage, including indices\n";
}

void mock() {
    MockProvider first;
    MockProvider second;
    for (std::size_t i = 0; i < History::capacity; ++i) {
        const auto a = first.read();
        const auto b = second.read();
        CHECK(a.cpu == b.cpu && a.total_cpu == b.total_cpu);
        CHECK(a.ram && b.ram && a.ram->used_kib == b.ram->used_kib);
        CHECK(a.swap && b.swap && a.swap->used_kib == b.swap->used_kib);
        CHECK(a.frequency_khz && a.frequency_khz == b.frequency_khz);
        CHECK(a.cpu_temperature_mc && a.cpu_temperature_mc == b.cpu_temperature_mc);
        CHECK(a.battery.soc && a.battery.soc == b.battery.soc && a.battery.status == b.battery.status);
    }
}

void cpu_colors() {
    using screen::cpu_load_band;
    using Band = screen::CpuLoadBand;
    CHECK(cpu_load_band(0) == Band::Green);
    CHECK(cpu_load_band(39) == Band::Green);
    CHECK(cpu_load_band(40) == Band::Yellow);
    CHECK(cpu_load_band(69) == Band::Yellow);
    CHECK(cpu_load_band(70) == Band::Orange);
    CHECK(cpu_load_band(89) == Band::Orange);
    CHECK(cpu_load_band(90) == Band::Red);
    CHECK(cpu_load_band(100) == Band::Red);
    CHECK(cpu_load_band(std::nullopt) == Band::Missing);
}

void history_aggregation() {
    History samples;
    const auto start = Clock::time_point{};
    for (auto point : screen::history_plot(samples)) CHECK(!point.cpu && !point.ram);
    Sample reading;
    reading.total_cpu = 0;
    samples.push(start, reading);
    auto plot = screen::history_plot(samples);
    CHECK(plot.back().cpu == 0 && !plot.back().ram);
    for (std::size_t i = 0; i + 1 < plot.size(); ++i) CHECK(!plot[i].cpu && !plot[i].ram);
    for (int second = 1; second < 122; ++second) {
        reading.total_cpu = second % 101;
        reading.ram = MemoryUsage{static_cast<unsigned>(second % 71), 100};
        samples.push(start + std::chrono::seconds(second), reading);
    }
    plot = screen::history_plot(samples);
    for (std::size_t i = 0; i < plot.size(); ++i) {
        CHECK(plot[i].cpu == (62 + i) % 101 && plot[i].ram == (62 + i) % 71);
    }
}

void history_gaps() {
    const auto start = Clock::time_point{};
    History samples;
    Sample reading;
    reading.total_cpu = 43;
    samples.push(start, reading);
    reading.total_cpu.reset();
    reading.ram = MemoryUsage{62, 100};
    samples.push(start + std::chrono::milliseconds(2999), reading);
    reading.total_cpu = 51;
    samples.push(start + std::chrono::milliseconds(4000), reading);
    const auto plot = screen::history_plot(samples);
    CHECK(plot[55].cpu == 43 && !plot[55].ram);
    CHECK(!plot[56].cpu && !plot[56].ram && !plot[57].cpu && !plot[57].ram);
    CHECK(!plot[58].cpu && plot[58].ram == 62);
    CHECK(plot[59].cpu == 51 && plot[59].ram == 62);
    samples.push(start + std::chrono::seconds(65), {});
    CHECK(samples.size() == 1);
    for (auto point : screen::history_plot(samples)) CHECK(!point.cpu && !point.ram);
}

void temperature() {
    using Band = screen::CpuLoadBand;
    using screen::temperature_degrees;
    CHECK(!temperature_degrees({}));
    CHECK(temperature_degrees(48312) == 48 && temperature_degrees(-1500) == -2);
    CHECK(screen::temperature_band({}) == Band::Missing);
    for (auto [mc, degrees, band] : {std::tuple{54499, 54, Band::Green}, {54500, 55, Band::Yellow},
                                     {69499, 69, Band::Yellow}, {69500, 70, Band::Orange},
                                     {79499, 79, Band::Orange}, {79500, 80, Band::Red}}) {
        CHECK(temperature_degrees(mc) == degrees);
        CHECK(screen::temperature_band(temperature_degrees(mc)) == band);
    }
}

void battery_gauge(const fs::path& root) {
    const auto sys = root / "sys";
    const auto gauge = sys / "class/power_supply/bq27220-0";
    fs::remove_all(sys);
    auto read = [&] { return LinuxProvider(root / "proc", sys).read().battery; };
    CHECK(!read().present && !read().soc);
    fixture(gauge / "present", "1");
    fixture(gauge / "status", "Not charging");
    fixture(gauge / "health", "Good");
    fixture(gauge / "capacity", "98");
    fixture(gauge / "voltage_now", "4162000");
    fixture(gauge / "current_now", "0");
    fixture(gauge / "power_avg", "0");
    fixture(gauge / "charge_full_design", "1750000");
    fixture(gauge / "charge_full", "1685000");
    fixture(gauge / "charge_now", "1268000");
    fixture(gauge / "cycle_count", "3");
    fixture(gauge / "temp", "370");
    LinuxProvider cached(root / "proc", sys);
    const auto first = cached.read();
    CHECK(first.battery_fresh);
    const auto b = first.battery;
    CHECK(b.present == true && b.soc == 98 && b.status == BatteryStatus::NotCharging && b.health == "Good");
    CHECK(b.voltage_uv == 4162000 && b.current_ua == 0 && b.power_avg_uw == 0);
    CHECK(b.charge_full_uah == 1685000 && b.charge_design_uah == 1750000 && b.charge_now_uah == 1268000);
    CHECK(b.cycles == 3 && b.temperature_decic == 370);
    CHECK(b.full_design_percent() && std::abs(*b.full_design_percent() - 96.285714) < 0.00001);
    fixture(gauge / "capacity", "0");
    fixture(gauge / "cycle_count", "0");
    fixture(gauge / "charge_full_design", "0");
    fixture(gauge / "current_now", "-123456");
    fixture(gauge / "power_avg", "-515000");
    fixture(gauge / "temp", "-12");
    fs::remove(gauge / "voltage_now");
    auto partial = read();
    CHECK(partial.soc == 0 && partial.cycles == 0 && !partial.full_design_percent());
    CHECK(partial.current_ua == -123456 && partial.power_avg_uw == -515000 && partial.temperature_decic == -12);
    CHECK(!partial.voltage_uv && partial.status == BatteryStatus::NotCharging);
    fixture(gauge / "current_now", "245300");
    fixture(gauge / "power_avg", "951120");
    fs::permissions(gauge / "temp", fs::perms::none);
    auto positive = read();
    CHECK(positive.current_ua == 245300 && positive.power_avg_uw == 951120);
    std::ifstream probe(gauge / "temp");
    if (!probe) CHECK(!positive.temperature_decic);
    fs::permissions(gauge / "temp", fs::perms::owner_all);
    fixture(gauge / "temp", "37.0");
    fixture(gauge / "capacity", "101");
    fixture(gauge / "current_now", "12\n0");
    fixture(gauge / "power_avg", "2147483648");
    fixture(gauge / "health", "Goof");
    fixture(gauge / "status", "charging?");
    fixture(gauge / "charge_full", "-1");
    fixture(gauge / "cycle_count", std::string(75, '0').c_str());
    fixture(gauge / "present", "2");
    auto bad = read();
    CHECK(!bad.present && !bad.status && !bad.health && !bad.soc && !bad.cycles);
    CHECK(!bad.temperature_decic && !bad.current_ua && !bad.power_avg_uw && !bad.charge_full_uah);
    CHECK(bad.charge_now_uah == 1268000);
    fixture(gauge / "present", "0");
    fixture(gauge / "capacity", "98");
    auto absent = read();
    CHECK(absent.present == false && !absent.soc && !absent.charge_now_uah);
    const auto intervening = cached.read();
    CHECK(!intervening.battery_fresh && intervening.battery.present == true);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    const auto refresh = cached.read();
    CHECK(refresh.battery_fresh && refresh.battery.present == false && !refresh.battery.voltage_uv);
}

void charge_time(const fs::path& root) {
    const auto sys = root / "sys";
    const auto gauge = sys / "class/power_supply/bq27220-0";
    const auto path = gauge / "time_to_full_now";
    fs::remove_all(gauge);
    fixture(gauge / "status", "Charging");
    auto read = [&] { return LinuxProvider(root / "proc", sys).read().battery.time_to_full_seconds; };
    CHECK(!read());
    for (auto bad : {"", "-1", "2147483648", "300 seconds", "5.0", "300\n0"}) {
        fixture(path, bad);
        CHECK(!read());
    }
    fixture(path, "0\n"); CHECK(read() == 0);
    fixture(path, "2147483647"); CHECK(read() == 2147483647);
    fixture(path, "300\n");
    LinuxProvider provider(root / "proc", sys);
    CHECK(provider.read().battery.time_to_full_seconds == 300);
    fs::remove(path);
    fs::create_directory(path); // Opens on Linux, but reading this attribute fails.
    CHECK(!read());
    const auto cached = provider.read();
    CHECK(!cached.battery_fresh && cached.battery.time_to_full_seconds == 300);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    const auto refreshed = provider.read();
    CHECK(refreshed.battery_fresh && refreshed.battery.status == BatteryStatus::Charging);
    CHECK(!refreshed.battery.time_to_full_seconds);
}

void thermal_zones(const fs::path& root) {
#ifdef __linux__
    const auto sys = root / "sys";
    const auto zones = sys / "class/thermal";
    fs::remove_all(zones);
    auto battery = zones / "thermal_zone0";
    auto cpu = zones / "thermal_zone7";
    fixture(battery / "type", "bq27220-0\n");
    fixture(battery / "temp", "37900\n");
    fixture(cpu / "type", "cpu-thermal\n");
    fixture(cpu / "temp", "48312\n");
    LinuxProvider provider(root / "proc", sys);
    CHECK(provider.read().cpu_temperature_mc == 48312);
    for (auto bad : {"", "99999999999999999999999999999999999999", "48000 C", "48.312",
                     "48312\n1", "-40001", "150001"}) {
        fixture(cpu / "temp", bad);
        CHECK(!provider.read().cpu_temperature_mc);
    }
    fs::remove(cpu / "temp");
    CHECK(!provider.read().cpu_temperature_mc);
    fixture(cpu / "temp", "-12500");
    CHECK(provider.read().cpu_temperature_mc == -12500);
    fixture(cpu / "type", "bq27220-0\n");
    fixture(battery / "type", "cpu-thermal\n");
    fixture(battery / "temp", "51001\n");
    CHECK(provider.read().cpu_temperature_mc == 51001);
    fs::remove_all(battery);
    CHECK(!provider.read().cpu_temperature_mc);
    CHECK(!provider.read().cpu_temperature_mc);
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::string_view name = argv[1];
        const auto root = fs::path(argv[2]) / "fixtures" / argv[1];
        if (name == "parsing") parsing(root);
        else if (name == "missing_sensors") missing_sensors(root);
        else if (name == "history") history();
        else if (name == "memory") memory();
        else if (name == "mock") mock();
        else if (name == "cpu_colors") cpu_colors();
        else if (name == "history_aggregation") history_aggregation();
        else if (name == "temperature") temperature();
        else if (name == "charge_time") charge_time(root);
        else if (name == "battery_gauge") battery_gauge(root);
        else if (name == "thermal_zones") thermal_zones(root);
        else if (name == "history_gaps") history_gaps();
        else return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
