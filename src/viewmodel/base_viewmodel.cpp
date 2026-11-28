/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

namespace viewmodel {

BaseViewModel::BaseViewModel(bool mock) : mock_(mock) {}

void BaseViewModel::set_dark_mode(bool enabled) {
    model_.dark_mode = enabled;
    dark_mode_.set(enabled);
}

void BaseViewModel::show_page(model::AppPage page) {
    if (page != current_page()) cancel_exit_hold();
    model_.current_page = page;
    page_.set(static_cast<int>(page));
}

bool BaseViewModel::record(telemetry::Clock::time_point time, const telemetry::Sample& sample) {
    model_.record(time, sample);
    bool show_inspection = false;
    if (video_ && video_->pending()) {
        video_->poll_request();
        if (video_->held()) {
            quit_requested_ = false;
            show_page(model::AppPage::VideoMem);
            show_inspection = true;
        }
    }
    if (tuning_ && tuning_->pending()) tuning_->poll_request();
    if (tuning_) tuning_->refresh_policy(current_page() == model::AppPage::Tuning);
    telemetry_update_.notify();
    return show_inspection;
}

void BaseViewModel::start_exit_hold(telemetry::Clock::time_point now) {
    if (current_page() != model::AppPage::Monitor || exit_start_) return;
    exit_start_ = now;
    exit_progress_.set(0);
}

void BaseViewModel::update_exit_hold(telemetry::Clock::time_point now) {
    if (!exit_start_) return;
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - *exit_start_).count();
    if (elapsed >= 3000) {
        request_quit();
    } else if (exit_progress_.value() != elapsed / 100) {
        exit_progress_.set(static_cast<int>(elapsed / 100));
    }
}

void BaseViewModel::cancel_exit_hold() {
    if (!exit_start_) return;
    exit_start_.reset();
    exit_progress_.set(-1);
}

} // namespace viewmodel
