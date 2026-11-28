#pragma once
#include "subjects.h"
#include "video_control.h"
#if !USE_DESKTOP
#include "device_video.h"
#endif

namespace viewmodel {
class VideoTuning {
public:
    enum Control { Selector, Save, Default };
    VideoTuning(platform::VideoControl& backend, bool preview = false) : backend_(backend), preview_(preview) {}
    void open();
    void select(size_t index);
    void cycle(int direction);
    void move_focus(int direction);
    void activate(Control control);
    void enter() { if (confirming()) confirm(); else activate(focus_); }
    void restore_default();
    void confirm();
    void cancel();
    void poll_request();
    bool confirming() const { return dialog_ != Selector; }
    bool pending() const { return target_ != 0; }
    bool enabled() const;
    bool held() const { return held_; }
    Control focus() const { return focus_; }
    Control dialog() const { return dialog_; }
    size_t index() const { return index_; }
    int selected() const { return platform::video_sizes[index_]; }
    platform::VideoState state() const { return state_; }
    bool reboot_required() const { return !held_ && state_.active > 0 && state_.configured > 0 && state_.active != state_.configured; }
    const char* status() const;
    lv_subject_t* changed() { return changed_.native(); }
private:
    void finish(platform::ApplyReply reply);
    platform::VideoControl& backend_;
    bool preview_, held_{};
    platform::VideoState state_;
    size_t index_ = 4;
    int target_{};
    Control focus_ = Selector, dialog_ = Selector;
    const char* message_ = "";
    reactive::IntSubject changed_;
};
}
