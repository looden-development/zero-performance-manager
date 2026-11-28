/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "screenshot_service.h"

#include "lvgl.h"

#include <png.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>

namespace platform::screenshot {
namespace {

std::string timestamp_filename() {
    const auto now = std::chrono::system_clock::now();
    const auto timestamp = std::chrono::system_clock::to_time_t(now);
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  now.time_since_epoch()) %
                              1000;

    std::tm local_time{};
#if defined(_WIN32)
    localtime_s(&local_time, &timestamp);
#else
    localtime_r(&timestamp, &local_time);
#endif

    char buffer[48]{};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "zpm_%04d%02d%02d_%02d%02d%02d_%03d.png",
                  local_time.tm_year + 1900,
                  local_time.tm_mon + 1,
                  local_time.tm_mday,
                  local_time.tm_hour,
                  local_time.tm_min,
                  local_time.tm_sec,
                  static_cast<int>(milliseconds.count()));
    return buffer;
}

bool write_png(const std::filesystem::path& path,
               const lv_draw_buf_t* snapshot,
               std::string& error) {
    if (!snapshot || !snapshot->data || snapshot->header.cf != LV_COLOR_FORMAT_ARGB8888) {
        error = "Invalid LVGL snapshot";
        return false;
    }

    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = snapshot->header.w;
    image.height = snapshot->header.h;
    image.format = PNG_FORMAT_BGRA;
    const bool success = png_image_write_to_file(&image, path.string().c_str(), 0,
                                                 snapshot->data, snapshot->header.stride, nullptr);
    if (!success) {
        error = image.message;
    }
    png_image_free(&image);
    return success;
}

} // namespace

CaptureResult capture_active_screen(const std::string& requested_path) {
    CaptureResult result;
    auto* screen = lv_screen_active();
    if (!screen) {
        result.error = "No active screen";
        return result;
    }

    const auto path = requested_path.empty() ? std::filesystem::path("screenshot") / timestamp_filename()
                                             : std::filesystem::path(requested_path);
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            result.error = "Unable to create screenshot directory: " + error.message();
            return result;
        }
    }
    lv_obj_update_layout(screen);
    lv_draw_buf_t* snapshot = lv_snapshot_take(screen, LV_COLOR_FORMAT_ARGB8888);
    if (!snapshot) {
        result.error = "LVGL snapshot failed";
        return result;
    }

    result.success = write_png(path, snapshot, result.error);
    lv_draw_buf_destroy(snapshot);
    if (result.success) {
        result.path = path.string();
    }
    return result;
}

} // namespace platform::screenshot
