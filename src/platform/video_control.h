#pragma once

#include "profile_authorization.h"
#include <array>

namespace platform {
inline constexpr std::array video_sizes{16, 32, 64, 96, 128};
struct VideoState {
    // Positive readings are MiB. Zero means unavailable; -1 means unsupported.
    int active{}, configured{};
};
class VideoControl {
public:
    virtual ~VideoControl() = default;
    virtual VideoState read() = 0;
    virtual ApplyReply start(int mib, bool restore) = 0;
    virtual ApplyReply poll() = 0;
};
#if USE_DESKTOP
class MemoryVideo final : public VideoControl {
    VideoState state_{128,128};
public:
    VideoState read() override { return state_; }
    ApplyReply start(int mib, bool) override { state_.configured = mib; return ApplyReply::Applied; }
    ApplyReply poll() override { return ApplyReply::Invalid; }
};
#else
class DeviceVideo;
#endif
}
