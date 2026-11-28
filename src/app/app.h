/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace app {

struct RunOptions {
    bool mock = false;
    bool light = false;
    bool tuning = false;
    std::string snapshot_path;
};

class Application {
public:
    int run(const RunOptions& options);
};

} // namespace app
