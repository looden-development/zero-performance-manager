#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace telemetry {

constexpr std::size_t kCpuCount = 4;
using Percent = std::optional<std::uint8_t>;
using Clock = std::chrono::steady_clock;

struct MemoryUsage {
    std::uint64_t used_kib;
    std::uint64_t total_kib;

    Percent percent() const noexcept;
};

enum class BatteryStatus { Unknown, Charging, Discharging, Full, NotCharging };

struct BatteryReading {
    std::optional<bool> present;
    Percent soc;
    std::optional<BatteryStatus> status;
    std::optional<std::string> health;
    std::optional<int> voltage_uv;
    std::optional<int> current_ua;
    std::optional<int> power_avg_uw;
    std::optional<int> temperature_decic;
    std::optional<int> charge_now_uah;
    std::optional<int> charge_full_uah;
    std::optional<int> charge_design_uah;
    std::optional<int> cycles;
    std::optional<int> time_to_full_seconds;

    std::optional<bool> charge_mismatch() const noexcept;

    std::optional<double> full_design_percent() const noexcept {
        if (!charge_full_uah || !charge_design_uah || *charge_design_uah == 0) return {};
        return 100.0 * *charge_full_uah / *charge_design_uah;
    }
};

struct Sample {
    std::array<Percent, kCpuCount> cpu{};
    Percent total_cpu;
    std::optional<MemoryUsage> ram;
    std::optional<MemoryUsage> swap;
    std::optional<std::uint64_t> frequency_khz;
    std::optional<int> cpu_temperature_mc;
    BatteryReading battery;
    bool battery_fresh{}; // True only on a gauge refresh, including failed reads.
};

class Provider {
public:
    virtual ~Provider() = default;
    virtual Sample read() = 0;
};

struct HistoryEntry {
    Clock::time_point time;
    Percent cpu;
    Percent ram;
};

class History {
public:
    static constexpr auto window = std::chrono::seconds{60};
    static constexpr auto interval = std::chrono::seconds{1};
    static constexpr std::size_t capacity = window / interval;

    // The producer supplies timestamps in nondecreasing order.
    void push(Clock::time_point time, const Sample& sample) noexcept;
    std::size_t size() const noexcept { return size_; }
    const HistoryEntry& operator[](std::size_t index) const noexcept;

private:
    std::array<HistoryEntry, capacity> entries_{};
    std::size_t oldest_ = 0;
    std::size_t size_ = 0;
};

} // namespace telemetry
