/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include <iostream>
#include <string_view>

#if !USE_DESKTOP
#include <unistd.h>
#endif

namespace {

void usage(std::ostream& out) {
    out << "Usage: zero-performance-manager [--mock [--demo-history]] [--light] [--tuning]"
           " [--snapshot PATH]\n";
}

} // namespace

int main(int argc, char** argv) {
    app::RunOptions options;
    bool legacy_demo_history = false; // Accept older mock launch commands with an empty history.
#if !defined(__linux__)
    options.mock = true;
#endif
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--help") {
            usage(std::cout);
            return 0;
        }
        if (argument == "--mock") options.mock = true;
        else if (argument == "--demo-history") legacy_demo_history = true;
        else if (argument == "--light") options.light = true;
        else if (argument == "--tuning") options.tuning = true;
        else if (argument == "--snapshot" && i + 1 < argc && argv[i + 1][0] != '\0') {
            options.snapshot_path = argv[++i];
        } else {
            usage(std::cerr);
            return 2;
        }
    }
    if (legacy_demo_history && !options.mock) {
        std::cerr << "--demo-history requires --mock\n";
        return 2;
    }

#if !USE_DESKTOP
    if (geteuid() == 0 || getuid() != geteuid() || getgid() != getegid()) {
        std::cerr << "Run the framebuffer UI as an ordinary user.\n";
        return 1;
    }
#endif
    return app::Application{}.run(options);
}
