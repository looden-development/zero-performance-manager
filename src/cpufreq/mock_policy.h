#pragma once

#include "profiles.h"

namespace cpufreq {

class MockPolicy : public Writer {
public:
    Policy read() override { return state_; }
    void write(Attribute attribute, const Limits& target) override;

protected:
    Policy state_{true, "cpufreq-dt", {0, 1, 2, 3}, {600000, 700000, 800000, 900000, 1000000},
                  {"powersave", "conservative", "ondemand", "performance", "userspace", "schedutil"},
                  {"ondemand", 600000, 1000000}};
    Limits requested_ = state_.current;
};

} // namespace cpufreq
