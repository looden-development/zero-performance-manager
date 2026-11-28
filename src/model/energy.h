#pragma once

#include "telemetry.h"

namespace telemetry {

enum class RuntimeState { Unavailable, Charging, Idle, Collecting, LowLoad, Estimated, LowConfidence };

struct EnergyPoint {
    Clock::time_point time{};
    std::optional<int> voltage_uv;
    std::optional<int> current_ua;
    std::optional<double> watts() const;
};

class Energy {
public:
    static constexpr std::size_t capacity = 61;
    void observe(Clock::time_point time, const BatteryReading& battery);
    std::size_t size() const { return count_; }
    const EnergyPoint& point(std::size_t index) const { return points_[(first_ + index) % capacity]; }
    std::optional<double> average_watts() const { return avg_watts_; }
    std::optional<double> average_current_ua() const { return avg_current_; }
    double discharged_wh() const { return discharged_wh_; }
    RuntimeState runtime_state() const { return state_; }
    std::optional<double> runtime_hours() const { return hours_; }

private:
    void update_averages();
    void update_runtime(const BatteryReading& battery, bool discharging, bool connected);
    std::array<EnergyPoint, capacity> points_{};
    std::size_t first_{}, count_{};
    bool was_discharging_{};
    std::optional<Clock::time_point> runtime_start_;
    std::optional<double> avg_watts_, avg_current_, hours_;
    double discharged_wh_{};
    RuntimeState state_ = RuntimeState::Unavailable;
};

} // namespace telemetry
