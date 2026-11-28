/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_model.h"

namespace model {

void BaseModel::record(telemetry::Clock::time_point time, const telemetry::Sample& sample) {
    latest_ = sample;
    history_.push(time, sample);
    if (sample.battery_fresh) energy_.observe(time, sample.battery);
}

} // namespace model
