#include "energy.h"

#include <algorithm>
#include <cmath>

namespace telemetry {
namespace {
using namespace std::chrono_literals;
constexpr auto max_gap = 10s;
constexpr auto window = 60s;
double seconds(Clock::duration elapsed) { return std::chrono::duration<double>(elapsed).count(); }

// Trapezoidal average over the observed portion of the window. Interpolate the
// left boundary only inside a valid interval, never across an unknown interval.
struct Average {
    double integral{}, duration{};
    void include(std::optional<double> a, std::optional<double> b, double dt, double covered) {
        if (!a || !b) return;
        const double left = *b + (*a - *b) * (covered / dt);
        integral += (left + *b) * 0.5 * covered;
        duration += covered;
    }
    std::optional<double> value(std::optional<double> latest) const {
        return duration > 0 ? integral / duration : latest;
    }
};
} // namespace

std::optional<double> EnergyPoint::watts() const {
    if (!voltage_uv || !current_ua) return {};
    return static_cast<double>(*voltage_uv) * *current_ua / 1e12;
}

void Energy::observe(Clock::time_point time, const BatteryReading& battery) {
    EnergyPoint next{time, {}, {}};
    if (battery.present != false) {
        if (battery.voltage_uv && *battery.voltage_uv >= 0) next.voltage_uv = battery.voltage_uv;
        next.current_ua = battery.current_ua;
    }
    const auto power = next.watts();
    const bool discharging = battery.status == BatteryStatus::Discharging && power && *next.current_ua < 0;
    bool connected = false;
    if (count_) {
        const auto& previous = point(count_ - 1);
        const auto elapsed = time - previous.time;
        if (elapsed <= Clock::duration::zero()) return;
        connected = elapsed <= max_gap;
        if (connected && discharging && was_discharging_)
            discharged_wh_ -= (*previous.watts() + *power) * 0.5 * seconds(elapsed) / 3600.0;
    }
    while (count_ && (count_ == capacity || time - point(0).time > 5min)) {
        first_ = (first_ + 1) % capacity;
        --count_;
    }
    points_[(first_ + count_) % capacity] = next;
    ++count_;
    update_averages();
    update_runtime(battery, discharging, connected);
    was_discharging_ = discharging;
}

void Energy::update_averages() {
    const auto& latest = point(count_ - 1);
    const auto cutoff = latest.time - window;
    Average watts, current;
    for (auto i = count_ - 1; i > 0; --i) {
        const auto& end = point(i);
        if (end.time <= cutoff) break;
        const auto& begin = point(i - 1);
        const auto elapsed = end.time - begin.time;
        if (elapsed > max_gap) continue;
        const double dt = seconds(elapsed);
        const double covered = seconds(end.time - std::max(cutoff, begin.time));
        watts.include(begin.watts(), end.watts(), dt, covered);
        current.include(begin.current_ua, end.current_ua, dt, covered);
    }
    avg_watts_ = watts.value(latest.watts());
    avg_current_ = current.value(latest.current_ua);
}

void Energy::update_runtime(const BatteryReading& b, bool discharging, bool connected) {
    const auto now = point(count_ - 1).time;
    hours_.reset();
    if (!connected || !discharging) runtime_start_.reset();
    state_ = RuntimeState::Unavailable;
    if (b.present == false) return;
    if (!discharging) {
        if (b.status == BatteryStatus::Charging) state_ = RuntimeState::Charging;
        if (b.status == BatteryStatus::Full || b.status == BatteryStatus::NotCharging) state_ = RuntimeState::Idle;
        return;
    }
    const auto mismatch = b.charge_mismatch();
    if (!mismatch.has_value()) {
        runtime_start_.reset();
        return;
    }
    if (!runtime_start_) runtime_start_ = now;
    if (now - *runtime_start_ < window) {
        state_ = RuntimeState::Collecting;
        return;
    }
    constexpr double min_load_ua = 10000;
    if (!avg_current_ || -*avg_current_ < min_load_ua) {
        state_ = RuntimeState::LowLoad;
        return;
    }
    const double reported_uah = *b.charge_now_uah;
    const double soc_uah = *b.charge_full_uah * (*b.soc / 100.0);
    const double remaining_uah = *mismatch ? std::min(soc_uah, reported_uah) : soc_uah;
    hours_ = remaining_uah / -*avg_current_;
    state_ = *mismatch ? RuntimeState::LowConfidence : RuntimeState::Estimated;
}

} // namespace telemetry
