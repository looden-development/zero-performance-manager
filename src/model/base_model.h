/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "energy.h"

namespace model {

enum class AppPage { Monitor, Tuning, Battery, Energy, VideoMem };

struct BaseModel {
    AppPage current_page = AppPage::Monitor;
    bool dark_mode = true;
    void record(telemetry::Clock::time_point time, const telemetry::Sample& sample);
    const telemetry::Sample& latest() const { return latest_; }
    const telemetry::Energy& energy() const { return energy_; }
    const telemetry::History& history() const { return history_; }

private:
    telemetry::Sample latest_;
    telemetry::History history_;
    telemetry::Energy energy_;
};

} // namespace model
