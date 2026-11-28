#pragma once

#include "telemetry.h"

namespace screen {

enum class CpuLoadBand { Missing, Green, Yellow, Orange, Red };

constexpr CpuLoadBand cpu_load_band(telemetry::Percent utilization) noexcept {
    if (!utilization) return CpuLoadBand::Missing;
    if (*utilization < 40) return CpuLoadBand::Green;
    if (*utilization < 70) return CpuLoadBand::Yellow;
    if (*utilization < 90) return CpuLoadBand::Orange;
    return CpuLoadBand::Red;
}

std::uint32_t cpu_fill_color(CpuLoadBand band, bool dark_mode) noexcept;

std::optional<int> temperature_degrees(std::optional<int> millidegrees) noexcept;
CpuLoadBand temperature_band(std::optional<int> degrees) noexcept;

struct HistoryPoint {
    telemetry::Percent cpu;
    telemetry::Percent ram;
};
using HistoryPlot = std::array<HistoryPoint, telemetry::History::capacity>;

// One slot per second of age. The newest sample is at the right edge.
HistoryPlot history_plot(const telemetry::History& history) noexcept;

} // namespace screen
