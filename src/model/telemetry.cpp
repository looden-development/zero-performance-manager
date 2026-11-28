#include "telemetry.h"

#include <cmath>

namespace telemetry {

std::optional<bool> BatteryReading::charge_mismatch() const noexcept {
    if (!soc || *soc > 100 || !charge_full_uah || *charge_full_uah <= 0 ||
        !charge_now_uah || *charge_now_uah < 0) return std::nullopt;
    return std::abs(*soc - 100.0 * *charge_now_uah / *charge_full_uah) > 10.0;
}

Percent MemoryUsage::percent() const noexcept {
    if (total_kib == 0 || used_kib > total_kib) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(std::round(100.0L * used_kib / total_kib));
}

void History::push(Clock::time_point time, const Sample& sample) noexcept {
    while (size_ > 0 && (size_ == capacity || time - entries_[oldest_].time >= window)) {
        oldest_ = (oldest_ + 1) % capacity;
        --size_;
    }
    entries_[(oldest_ + size_) % capacity] = {time, sample.total_cpu, sample.ram ? sample.ram->percent() : std::nullopt};
    ++size_;
}

const HistoryEntry& History::operator[](std::size_t index) const noexcept {
    return entries_[(oldest_ + index) % capacity];
}

} // namespace telemetry
