#include "mock_telemetry.h"

namespace telemetry {
namespace {

std::uint32_t triangle(std::uint32_t phase, std::uint32_t half_period) {
    phase %= 2 * half_period;
    return phase <= half_period ? phase : 2 * half_period - phase;
}

} // namespace

Sample MockProvider::read() {
    const auto t = index_++;
    Sample sample;
    unsigned sum = 0;
    for (std::size_t i = 0; i < sample.cpu.size(); ++i) {
        const auto phase = t + static_cast<std::uint32_t>(i) * 139;
        const auto load = 7 + triangle(phase, 130) / 3 + triangle(phase, 35);
        sample.cpu[i] = static_cast<std::uint8_t>(load);
        sum += load;
    }
    sample.total_cpu = static_cast<std::uint8_t>(sum / sample.cpu.size());
    const auto ram_percent = 50 + triangle(t, 370) / 27 + triangle(t, 91) / 17;
    constexpr std::uint64_t ram_kib = 2 * 1024 * 1024;
    sample.ram = MemoryUsage{ram_kib * ram_percent / 100, ram_kib};
    sample.swap = MemoryUsage{64 * 1024 + triangle(t, 120) * 256, 512 * 1024};
    sample.frequency_khz = 600000 + (*sample.total_cpu / 10) * 200000;
    sample.cpu_temperature_mc = static_cast<int>(48312 + triangle(t, 120) * 75);
    sample.battery_fresh = (t % 5 == 0);
    sample.battery.soc = static_cast<std::uint8_t>(92 - (t / 60) % 15);
    sample.battery.status = BatteryStatus::Discharging;
    sample.battery.present = true;
    sample.battery.health = "Good";
    sample.battery.voltage_uv = 3912000;
    sample.battery.current_ua = -185000;
    sample.battery.power_avg_uw = -723720;
    sample.battery.temperature_decic = 328;
    sample.battery.charge_now_uah = 1534000;
    sample.battery.charge_full_uah = 1685000;
    sample.battery.charge_design_uah = 1750000;
    sample.battery.cycles = 3;
    return sample;
}

} // namespace telemetry
