#pragma once
#include "video_control.h"
#include "polkit_authorization.h"

namespace platform {
int decode_gpu_reply(std::string_view text);
int decode_video_config(std::string_view bytes);

class DeviceVideo final : public VideoControl {
    ProfileChild child_;
public:
    VideoState read() override;
    ApplyReply start(int mib, bool restore) override { return child_.start_video(mib, restore); }
    ApplyReply poll() override { return child_.poll(); }
};
}
