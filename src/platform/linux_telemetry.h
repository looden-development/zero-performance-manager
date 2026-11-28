#pragma once

#include "telemetry.h"

#include <filesystem>
#include <istream>

namespace telemetry {

struct CpuCounters {
    std::uint64_t active;
    std::uint64_t idle;
};

// Index 0 is the Linux aggregate, followed by cpu0 through cpu3.
using CpuReadings = std::array<std::optional<CpuCounters>, kCpuCount + 1>;

CpuReadings parse_cpu_stat(std::istream& input);
void parse_meminfo(std::istream& input, Sample& sample);

class LinuxProvider final : public Provider {
public:
    explicit LinuxProvider(std::filesystem::path proc = "/proc",
                           std::filesystem::path sys = "/sys");
    Sample read() override;

private:
    std::filesystem::path proc_;
    std::filesystem::path sys_;
    std::optional<int> read_cpu_temperature();
    std::filesystem::path cpu_zone_;
    Clock::time_point next_zone_search_ = Clock::time_point::min();
    BatteryReading battery_;
    Clock::time_point next_battery_read_ = Clock::time_point::min();
    CpuReadings previous_{};
};

} // namespace telemetry
