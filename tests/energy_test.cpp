#include "energy.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace {
using namespace telemetry;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
bool near(std::optional<double> actual, double expected) {
    return actual && std::abs(*actual - expected) < 1e-9;
}
BatteryReading pack() {
    BatteryReading b;
    b.present = true;
    b.status = BatteryStatus::Discharging;
    b.voltage_uv = 4163000;
    b.current_ua = -319000;
    b.power_avg_uw = 37000;
    b.soc = 75;
    b.charge_full_uah = 1685000;
    b.charge_now_uah = 1268000;
    return b;
}
void power_and_integration() {
    Energy e;
    BatteryReading b = pack();
    auto add = [&](int sec) { e.observe(Clock::time_point{} + 1s * sec, b); };
    add(0);
    CHECK(near(e.point(0).watts(), -1.327997));
    b.current_ua = -1000000; b.voltage_uv = 4000000;
    add(7);
    double wh = (1.327997 + 4) * 0.5 * 7 / 3600;
    CHECK(near(e.discharged_wh(), wh));
    b.status = BatteryStatus::Charging; b.current_ua = 200000; add(12);
    CHECK(near(e.point(2).watts(), 0.8));
    b.status = BatteryStatus::NotCharging; b.current_ua = 0; add(17);
    CHECK(near(e.point(3).watts(), 0));
    b = pack(); add(22);
    b.voltage_uv.reset(); add(27);
    CHECK(!e.point(5).watts());
    b = pack(); add(32); add(43); // Missing -> valid and >10s gaps contribute nothing.
    CHECK(near(e.discharged_wh(), wh));
    add(53);
    CHECK(near(e.discharged_wh(), wh + 10 * 1.327997 / 3600));
    b.present = false; add(58);
    CHECK(!e.point(e.size() - 1).watts() && e.runtime_state() == RuntimeState::Unavailable);
    b = pack(); b.voltage_uv = b.current_ua = std::numeric_limits<int>::max(); add(63);
    CHECK(*e.point(e.size()-1).watts() > 4.6e6);
}
void windows() {
    Energy e;
    auto b = pack();
    // Uniform linear ramp with irregular cadence. The 60s cutoff falls inside
    // an interval; the mean of a linear ramp is its midpoint.
    for (int sec = 0; sec <= 350; sec += 7) {
        b.current_ua = -100000 - 1000 * sec;
        e.observe(Clock::time_point{} + sec * 1s, b);
    }
    CHECK(near(e.average_current_ua(), -420000));
    CHECK(near(e.average_watts(), -0.42 * 4.163));
    for (int sec = 355; sec <= 750; sec += 5) e.observe(Clock::time_point{} + sec*1s, b);
    CHECK(e.size() == 61 && e.point(0).time == Clock::time_point{} + 450s);
    for (unsigned i = 1; i < 61; ++i) CHECK(e.point(i).time - e.point(i-1).time == 5s);
    e.observe(Clock::time_point{} + 1100s, b);
    CHECK(e.size() == 1 && e.runtime_state() == RuntimeState::Collecting);
}
void estimates() {
    Energy e;
    auto b = pack();
    int sec = 0;
    auto add = [&] { e.observe(Clock::time_point{} + sec*1s, b); sec += 5; };
    for (int i=0; i<12; ++i) add();
    CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Collecting);
    add();
    CHECK(near(e.runtime_hours(), 1685 * 0.75 / 319));
    b.soc = 98; add();
    CHECK(near(e.runtime_hours(), 1268.0 / 319) && e.runtime_state() == RuntimeState::LowConfidence && b.soc == 98);
    b = pack(); add(); CHECK(e.runtime_state() == RuntimeState::Estimated);
    b.charge_now_uah.reset(); add(); CHECK(e.runtime_state() == RuntimeState::Unavailable);
    b = pack(); b.charge_full_uah = 0; add(); CHECK(!e.runtime_hours());
    b = pack(); b.soc.reset(); add(); CHECK(e.runtime_state() == RuntimeState::Unavailable);
    b = pack(); b.soc = 101; add(); CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Unavailable);
    b = pack(); b.charge_now_uah = -1; add(); CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Unavailable);
    b = pack(); b.current_ua = 10; add(); CHECK(e.runtime_state() == RuntimeState::Unavailable);
    b.current_ua = 0; b.status = BatteryStatus::NotCharging; add(); CHECK(e.runtime_state() == RuntimeState::Idle);
    b.status = BatteryStatus::Charging; add(); CHECK(e.runtime_state() == RuntimeState::Charging);
    b = pack(); b.current_ua = -9999;
    for (int i=0; i<13; ++i) add();
    CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::LowLoad);
    sec += 6; add(); CHECK(e.runtime_state() == RuntimeState::Collecting);
    b = pack(); b.charge_full_uah = 1000000; b.charge_now_uah = 650000; // Exactly 10 points.
    for (int i=0; i<13; ++i) add();
    CHECK(near(e.runtime_hours(), 750.0/319) && e.runtime_state() == RuntimeState::Estimated);
    --*b.charge_now_uah; add();
    CHECK(near(e.runtime_hours(), 649.999/319) && e.runtime_state() == RuntimeState::LowConfidence);
    b.charge_now_uah = 850000; add();
    CHECK(near(e.runtime_hours(), 750.0/319) && e.runtime_state() == RuntimeState::Estimated);
    ++*b.charge_now_uah; add();
    CHECK(near(e.runtime_hours(), 750.0/319) && e.runtime_state() == RuntimeState::LowConfidence);
    b = pack();
    b.voltage_uv.reset(); add();
    b = pack();
    for (int i=0; i<12; ++i) add();
    CHECK(e.runtime_state() == RuntimeState::Collecting);
    add(); CHECK(e.runtime_hours());
    b.status = BatteryStatus::Charging; b.current_ua = 244000;
    add(); CHECK(!e.runtime_hours());
    b = pack(); add(); CHECK(e.runtime_state() == RuntimeState::Collecting);
}
void physical_snapshot() {
    Energy e;
    auto b = pack();
    auto time = Clock::time_point{};
    auto add = [&] { e.observe(time, b); time += 5s; };
    b.status = BatteryStatus::Charging;
    b.soc = 100; b.charge_now_uah = 1298000; b.current_ua = 244000;
    add(); CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Charging);
    b.status = BatteryStatus::NotCharging; b.current_ua = 0;
    add(); CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Idle);
    b.soc = 99; b.charge_now_uah = 1286000; b.current_ua = -320000; b.voltage_uv = 4143000;
    b.status = BatteryStatus::Discharging;
    for (int i = 0; i < 12; ++i) add();
    CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Collecting);
    add(); CHECK(near(e.runtime_hours(), 4.01875) && e.runtime_state() == RuntimeState::LowConfidence);
    b.charge_now_uah.reset(); add();
    CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::Unavailable);
    b.charge_now_uah = 1286000; b.current_ua = -9999;
    for (int i = 0; i < 13; ++i) add();
    CHECK(!e.runtime_hours() && e.runtime_state() == RuntimeState::LowLoad);
    b.current_ua = -10000;
    for (int i = 0; i < 13; ++i) add();
    CHECK(near(e.runtime_hours(), 128.6) && e.runtime_state() == RuntimeState::LowConfidence);
}
} // namespace
int main() {
    try { power_and_integration(); windows(); estimates(); physical_snapshot(); }
    catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
