#pragma once

#include "profiles.h"

namespace cpufreq {
inline constexpr char policy_dir[] = "/sys/devices/system/cpu/cpufreq/policy0/";
Policy read_linux_policy();
} // namespace cpufreq
