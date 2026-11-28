#pragma once

#include <string>
#include <string_view>

namespace videomem {

// Throws invalid_argument on a CLI error. The returned view refers to argv or a literal.
std::string_view request(int argc, const char* const argv[]);
std::string replacement(std::string_view original, std::string_view value);

void check_platform(std::string_view model, std::string_view carrier);
void check_boot_mount(int directory);
void check_device();

// Internal entry point. The CLI supplies only fixed, validated system directories.
int update(int firmware, int backup, int run, std::string_view value);
int run(std::string_view value);

} // namespace videomem
