/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "help_popup.h"
#include "logger.h"
#include "linux_input.h"
#include "linux_telemetry.h"
#include "mock_telemetry.h"
#include "screenshot_service.h"
#include "screen_manager.h"
#include "base_viewmodel.h"
#include "theme.h"
#include "toast.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "zero-performance-manager.conf"
#endif

namespace app {
namespace {

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets, ScreenManager& screens)
        : view_model_(view_model), screens_(screens),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    void dismiss_overlays() {
        help_popup_->hide();
        toast_->hide();
    }

    ~ShortcutController() {
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
    }

private:
    void show_help() {
        toast_->hide();
        if (help_popup_->visible()) {
            help_popup_->hide();
        } else {
            help_popup_->show(view_model_.current_page());
        }
    }

    bool handle_key(uint32_t key) {
        if (key == platform::kKeyPrintScreen) {
            const auto result = platform::screenshot::capture_active_screen();
            if (result.success) {
                LOG_INFO("screenshot saved: {}", result.path);
                const auto filename = std::filesystem::path(result.path).filename().string();
                toast_->show_highlighted("Saved ",
                                         filename,
                                         "",
                                         view::widgets::ToastTone::Success,
                                         5200);
            }
            else {
                LOG_WARN("screenshot failed: {}", result.error);
                toast_->show("Screenshot failed: " + result.error,
                             view::widgets::ToastTone::Error,
                             3200);
            }
            return true;
        }

        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC || key == platform::kKeyHelp || key == '7') help_popup_->hide();
            return true;
        }

        const auto tuning_key = [&](auto& tuning) {
            if (tuning.confirming()) {
                if (key == '4' || key == platform::kKeyHelp || key == '7') {
                    tuning.cancel();
                    if (key == '4') return false;
                    show_help();
                    return true;
                }
                if (key == '6') return false; // theme shortcut also works in the popup
                if (key == LV_KEY_ENTER) tuning.confirm();
                if (key == LV_KEY_ESC) tuning.cancel();
                return true;
            }
            switch (key) {
                case 'z': case LV_KEY_LEFT: tuning.cycle(-1); return true;
                case 'c': case LV_KEY_RIGHT: tuning.cycle(1); return true;
                case 'f': case LV_KEY_UP: tuning.move_focus(-1); return true;
                case 'x': case LV_KEY_DOWN: tuning.move_focus(1); return true;
                case LV_KEY_ENTER: tuning.enter(); return true;
                case '0': tuning.restore_default(); return true;
                case LV_KEY_ESC: view_model_.show_page(model::AppPage::Monitor); return true;
            }
            return false;
        };
        if (view_model_.current_page() == model::AppPage::VideoMem && tuning_key(view_model_.video())) return true;
        if (view_model_.current_page() == model::AppPage::Tuning && tuning_key(view_model_.tuning())) return true;
        if (key == platform::kKeyHelp || key == '7') {
            view_model_.cancel_exit_hold();
            show_help();
            return true;
        }
        if (key == LV_KEY_ESC) {
            if (view_model_.current_page() == model::AppPage::Battery ||
                view_model_.current_page() == model::AppPage::Energy) view_model_.show_page(model::AppPage::Monitor);
            else if (screens_.monitor_active()) view_model_.start_exit_hold(telemetry::Clock::now());
            return true;
        }
        return false;
    }

    static bool global_key_listener(uint32_t key, void* user_data) {
        return static_cast<ShortcutController*>(user_data)->handle_key(key);
    }

    static void key_release_listener(uint32_t key, void* user_data) {
        if (key == LV_KEY_ESC) static_cast<ShortcutController*>(user_data)->view_model_.cancel_exit_hold();
    }

    viewmodel::BaseViewModel& view_model_;
    ScreenManager& screens_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
    // LVGL's default delay spins when the Linux display driver only supplies a tick clock.
    lv_delay_set_cb([](uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

#endif
    if (!platform::init_key_input(display)) {
        lv_display_delete(display);
        return nullptr;
    }
    return display;
}
#endif

} // namespace

int Application::run(const RunOptions& options) {
    logger::Logger::init();
    logger::Logger::set_tag("zpm");
    lv_init();
    struct LvglLifetime {
        ~LvglLifetime() { lv_deinit(); }
    } lvgl_lifetime;

    AssetManager assets;
    viewmodel::BaseViewModel view_model(options.mock);
    ApplicationConfig config;
    std::string config_error;
    if (!load_application_config(APP_CONFIG_FILE, config, config_error)) {
        LOG_WARN("failed to load config {}: {}", APP_CONFIG_FILE, config_error);
    }
    view_model.set_dark_mode(config.dark_mode && !options.light);
    if (options.tuning) {
        view_model.show_page(model::AppPage::Tuning);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    std::unique_ptr<lv_display_t, decltype(&lv_display_delete)> device_display(
        init_device_display(), lv_display_delete);
    auto* display = device_display.get();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize GUI backend");
        return 1;
    }

    view::apply_lvgl_theme(display, view_model.is_dark_mode(), &lv_font_montserrat_12);
#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    std::unique_ptr<telemetry::Provider> provider;
    if (options.mock) {
        provider = std::make_unique<telemetry::MockProvider>();
    } else {
        provider = std::make_unique<telemetry::LinuxProvider>();
    }

    const auto start = telemetry::Clock::now();
    view_model.record(start, provider->read());
    auto next_sample = start + telemetry::History::interval;

    ScreenManager screen_manager(view_model, assets);
    screen_manager.start();

    if (!options.snapshot_path.empty()) {
        lv_timer_handler();
        const auto result = platform::screenshot::capture_active_screen(options.snapshot_path);
        if (!result.success) {
            LOG_ERROR("screenshot failed: {}", result.error);
            return 1;
        }
        LOG_INFO("screenshot saved: {}", result.path);
        return 0;
    }

    ShortcutController shortcuts(view_model, assets, screen_manager);
    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (view_model.keep_running()) {
#if USE_DESKTOP
        if (!simulator_frame.process_events()) {
            view_model.request_quit();
            if (!view_model.keep_running()) break;
        }
#endif
        if (view_model.exit_held()) {
            // Drain queued releases/disconnects before evaluating the hold deadline.
            platform::drain_key_input();
            if (screen_manager.exit_countdown_visible()) view_model.update_exit_hold(telemetry::Clock::now());
            else view_model.cancel_exit_hold();
        }
        const auto now = telemetry::Clock::now();
        if (now >= next_sample) {
            if (view_model.record(now, provider->read())) shortcuts.dismiss_overlays();
            next_sample = now + telemetry::History::interval;
        }
        lv_timer_handler();
        lv_delay_ms(5);
    }

    return 0;
}

} // namespace app
