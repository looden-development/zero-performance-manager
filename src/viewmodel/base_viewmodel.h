/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_model.h"
#include "cpu_tuning.h"
#include "video_tuning.h"
#include "subjects.h"

namespace viewmodel {

class BaseViewModel {
public:
    explicit BaseViewModel(bool mock);

#if USE_DESKTOP
    BaseViewModel(cpufreq::MockPolicy& source, platform::ProfileAuthorization& auth, platform::BootControl* boot = nullptr)
        : BaseViewModel(true) { tuning_.emplace(source, &auth, boot); }
#endif

    lv_subject_t* dark_mode_subject() { return dark_mode_.native(); }
    lv_subject_t* current_page_subject() { return page_.native(); }
    lv_subject_t* telemetry_subject() { return telemetry_update_.native(); }

    bool is_dark_mode() const { return model_.dark_mode; }
    model::AppPage current_page() const { return model_.current_page; }
    bool using_mock() const { return mock_; }
    const telemetry::Sample& latest() const { return model_.latest(); }
    const telemetry::Energy& energy() const { return model_.energy(); }
    const telemetry::History& history() const { return model_.history(); }

    VideoTuning& video() {
        if (!video_) video_.emplace(video_backend_, !USE_DESKTOP && mock_);
        return *video_;
    }
#if USE_DESKTOP
    explicit BaseViewModel(platform::VideoControl& fixture) : BaseViewModel(true) { video_.emplace(fixture); }
#endif

    CpuTuning& tuning() {
        if (!tuning_) {
#if USE_DESKTOP
            tuning_.emplace();
#else
            tuning_.emplace(mock_);
#endif
        }
        return *tuning_;
    }

    void start_exit_hold(telemetry::Clock::time_point now);
    void update_exit_hold(telemetry::Clock::time_point now);
    void cancel_exit_hold();
    bool exit_held() const { return exit_start_.has_value(); }
    lv_subject_t* exit_progress() { return exit_progress_.native(); }

    void set_dark_mode(bool enabled);
    void toggle_dark_mode() { set_dark_mode(!is_dark_mode()); }
    void show_page(model::AppPage page);
    // Returns true when a completed VideoMem request needs the inspection warning in view.
    bool record(telemetry::Clock::time_point time, const telemetry::Sample& sample);
    bool keep_running() const { return !quit_requested_ || (tuning_ && tuning_->pending()) || (video_ && video_->pending()); }
    void request_quit() { quit_requested_ = true; }

private:
    model::BaseModel model_;
    bool mock_;
    std::optional<CpuTuning> tuning_;
#if USE_DESKTOP
    platform::MemoryVideo video_backend_;
#else
    platform::DeviceVideo video_backend_;
#endif
    std::optional<VideoTuning> video_;
    reactive::BoolSubject dark_mode_{model_.dark_mode};
    reactive::IntSubject page_{static_cast<int>(model_.current_page)};
    reactive::IntSubject telemetry_update_;
    std::optional<telemetry::Clock::time_point> exit_start_;
    reactive::IntSubject exit_progress_{-1}; // elapsed tenths of a second, -1 while idle
    bool quit_requested_{};
};

} // namespace viewmodel
