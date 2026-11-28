#include "video_tuning.h"
#include <algorithm>

namespace viewmodel {
namespace {
bool supported(int value) {
    const auto& sizes = platform::video_sizes;
    return std::find(sizes.begin(), sizes.end(), value) != sizes.end();
}
}
bool VideoTuning::enabled() const {
    return !pending() && !held_ && !preview_ && supported(state_.configured) &&
           (state_.active == 0 || supported(state_.active));
}
const char* VideoTuning::status() const {
    if (held_) return "Administrator inspection required before retry or reboot.";
    if (pending()) return "Saving boot configuration...";
    if (preview_) return "Read-only preview";
    return message_;
}
void VideoTuning::open() {
    state_ = backend_.read();
    dialog_ = focus_ = Selector;
    if (!pending()) {
        const auto& sizes = platform::video_sizes;
        auto it = std::find(sizes.begin(), sizes.end(), state_.configured);
        index_ = it == sizes.end() ? sizes.size()-1 : static_cast<size_t>(it-sizes.begin());
        message_ = "";
    }
    changed_.notify();
}
void VideoTuning::select(size_t i) {
    if (pending() || confirming() || i >= platform::video_sizes.size()) return;
    index_ = i;
    focus_ = Selector;
    message_ = "";
    changed_.notify();
}
void VideoTuning::cycle(int direction) {
    if (!direction || confirming() || pending()) return;
    if (focus_ == Selector) {
        const auto n = platform::video_sizes.size();
        select((index_ + (direction < 0 ? n-1 : 1)) % n);
    } else {
        focus_ = direction < 0 ? Save : Default;
        changed_.notify();
    }
}
void VideoTuning::move_focus(int direction) {
    if (!direction || confirming() || !enabled()) return;
    focus_ = focus_ == Selector ? Save : Selector;
    changed_.notify();
}
void VideoTuning::activate(Control c) {
    if (confirming() || !enabled()) return;
    focus_ = c;
    dialog_ = c == Default ? Default : Save;
    changed_.notify();
}
void VideoTuning::restore_default() {
    if (confirming() || !enabled()) return;
    dialog_ = Default;
    changed_.notify();
}
void VideoTuning::cancel() { dialog_ = Selector; changed_.notify(); }
void VideoTuning::confirm() {
    if (!confirming()) return;
    const bool restore = dialog_ == Default;
    dialog_ = Selector;
    state_ = backend_.read();
    if (enabled()) {
        target_ = restore ? 128 : selected();
        finish(backend_.start(target_, restore));
    } else message_ = "Configuration unavailable";
    changed_.notify();
}
void VideoTuning::poll_request() {
    if (!pending()) return;
    auto result = backend_.poll();
    if (result == platform::ApplyReply::Pending) return;
    finish(result);
    changed_.notify();
}
void VideoTuning::finish(platform::ApplyReply reply) {
    using Reply = platform::ApplyReply;
    if (reply == Reply::Pending) return;
    state_ = backend_.read();
    switch (reply) {
        case Reply::AlreadyActive: case Reply::Applied:
            if (state_.configured != target_) held_ = true;
            else message_ = "Configured value verified";
            break;
        case Reply::Denied: message_ = "Authorization denied"; break;
        case Reply::Cancelled: message_ = "Authorization cancelled"; break;
        case Reply::Busy: message_ = "VideoMem helper busy"; break;
        case Reply::MissingHelper: message_ = "VideoMem helper unavailable"; break;
        case Reply::MissingPolkit: message_ = "VideoMem authorization unavailable"; break;
        case Reply::Failed: message_ = "Save failed. Inspect configuration."; break;
        default: held_ = true; break;
    }
    target_ = 0;
}
}
