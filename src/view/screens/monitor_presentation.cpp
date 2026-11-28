#include "monitor_presentation.h"

namespace screen {

std::uint32_t cpu_fill_color(CpuLoadBand band, bool dark_mode) noexcept {
    switch (band) {
        case CpuLoadBand::Green:   return dark_mode ? 0x63e2b7 : 0x126c45;
        case CpuLoadBand::Yellow:  return dark_mode ? 0xe9cf52 : 0x806400;
        case CpuLoadBand::Orange:  return dark_mode ? 0xff9e4f : 0xa64c11;
        case CpuLoadBand::Red:     return dark_mode ? 0xf8707e : 0xb2223a;
        case CpuLoadBand::Missing: return dark_mode ? 0x9aabba : 0x626974;
    }
    return 0;
}

std::optional<int> temperature_degrees(std::optional<int> mc) noexcept {
    if (!mc) return {};
    return (*mc + (*mc < 0 ? -500 : 500)) / 1000;
}

CpuLoadBand temperature_band(std::optional<int> degrees) noexcept {
    if (!degrees) return CpuLoadBand::Missing;
    if (*degrees < 55) return CpuLoadBand::Green;
    if (*degrees < 70) return CpuLoadBand::Yellow;
    if (*degrees < 80) return CpuLoadBand::Orange;
    return CpuLoadBand::Red;
}

HistoryPlot history_plot(const telemetry::History& history) noexcept {
    HistoryPlot plot{};
    if (!history.size()) return plot;
    const auto newest = history[history.size() - 1].time;
    for (std::size_t i = 0; i < history.size(); ++i) {
        const auto& entry = history[i];
        const auto age = (newest - entry.time) / telemetry::History::interval;
        plot[plot.size() - 1 - static_cast<std::size_t>(age)] = {entry.cpu, entry.ram};
    }
    return plot;
}

} // namespace screen
