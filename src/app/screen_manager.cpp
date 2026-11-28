/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "screen_manager.h"

#include "monitor_screen.h"
#include "battery_screen.h"
#include "energy_screen.h"
#include "tuning_screen.h"

namespace app {
namespace {

void flush_requested_page_async(void* user_data) {
    auto* manager = static_cast<ScreenManager*>(user_data);
    if (manager) {
        manager->flush_requested_page();
    }
}

void current_page_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* manager = static_cast<ScreenManager*>(lv_observer_get_target(observer));
    if (!manager) {
        return;
    }

    manager->request_page(static_cast<model::AppPage>(lv_subject_get_int(subject)));
}

} // namespace

ScreenManager::ScreenManager(viewmodel::BaseViewModel& view_model, AssetManager& assets)
    : view_model_(view_model), assets_(assets) {}

ScreenManager::~ScreenManager() {
    lv_async_call_cancel(flush_requested_page_async, this);

    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
}

void ScreenManager::start() {
    if (page_observer_) {
        return;
    }

    requested_page_ = view_model_.current_page();
    flush_requested_page();

    page_observer_ = lv_subject_add_observer_with_target(view_model_.current_page_subject(),
                                                         current_page_observer,
                                                         this,
                                                         nullptr);
}

void ScreenManager::show_monitor_screen() {
    load_screen(std::make_unique<screen::MonitorScreen>(view_model_, assets_));
    loaded_page_ = model::AppPage::Monitor;
    has_loaded_page_ = true;
}

void ScreenManager::show_tuning_screen() {
    load_screen(std::make_unique<screen::TuningScreen>(view_model_, assets_));
    loaded_page_ = requested_page_;
    has_loaded_page_ = true;
}

void ScreenManager::request_page(model::AppPage page) {
    requested_page_ = page;

    if (page_switch_scheduled_ || (has_loaded_page_ && page == loaded_page_)) {
        return;
    }

    page_switch_scheduled_ = lv_async_call(flush_requested_page_async, this) == LV_RESULT_OK;
}

void ScreenManager::flush_requested_page() {
    page_switch_scheduled_ = false;

    if (has_loaded_page_ && requested_page_ == loaded_page_) {
        return;
    }

    if (requested_page_ == model::AppPage::Tuning || requested_page_ == model::AppPage::VideoMem) {
        show_tuning_screen();
        return;
    }

    if (requested_page_ == model::AppPage::Battery || requested_page_ == model::AppPage::Energy) {
        if (requested_page_ == model::AppPage::Energy) {
            load_screen(std::make_unique<screen::EnergyScreen>(view_model_, assets_));
        } else {
            load_screen(std::make_unique<screen::BatteryScreen>(view_model_, assets_));
        }
        loaded_page_ = requested_page_;
        has_loaded_page_ = true;
        return;
    }
    show_monitor_screen();
}

lv_obj_t* ScreenManager::current_screen() const {
    return current_screen_ ? current_screen_->root() : nullptr;
}

bool ScreenManager::monitor_active() const {
    return has_loaded_page_ && loaded_page_ == model::AppPage::Monitor &&
           current_screen() == lv_screen_active() && view_model_.current_page() == loaded_page_;
}

bool ScreenManager::exit_countdown_visible() const {
    return monitor_active() && static_cast<const screen::MonitorScreen&>(*current_screen_).countdown_visible();
}

void ScreenManager::load_screen(std::unique_ptr<screen::BaseScreen> next_screen) {
    if (!next_screen || !next_screen->root()) {
        return;
    }

    lv_screen_load(next_screen->root());
    current_screen_ = std::move(next_screen);
}

} // namespace app
