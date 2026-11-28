#pragma once

#include "profiles.h"

namespace cpufreq {
inline constexpr char recovery_name[] = "zpm-cpu-profile.recovery";
inline constexpr char recovery_path[] = "/run/zpm-cpu-profile.recovery";

// Caller holds the existing exclusive serialization lock in this trusted run directory.
Result guarded_apply(int run_dir, Writer& writer, const char* id);
}
