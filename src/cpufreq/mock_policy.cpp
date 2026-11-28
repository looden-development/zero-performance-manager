#include "mock_policy.h"

#include <stdexcept>

namespace cpufreq {

void MockPolicy::write(Attribute attribute, const Limits& target) {
    auto next = requested_;
    switch (attribute) {
        case Attribute::Min: next.min_khz = target.min_khz; break;
        case Attribute::Max: next.max_khz = target.max_khz; break;
        case Attribute::Governor: next.governor = target.governor; break;
    }
    if (!supports(state_, next)) throw std::runtime_error("Invalid simulated write");
    requested_ = next;
    state_.current = requested_;
}

} // namespace cpufreq
