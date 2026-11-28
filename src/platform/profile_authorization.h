#pragma once

#include "profiles.h"

namespace platform {
enum class ApplyReply {
    Pending, Applied, AlreadyActive, MissingHelper, MissingPolkit, Denied, Cancelled,
    Busy, Failed, Invalid, Interrupted, Recovery
};

class ProfileAuthorization {
public:
    virtual ~ProfileAuthorization() = default;
    virtual ApplyReply start(const cpufreq::Profile& profile) = 0;
    virtual ApplyReply poll() = 0;
    virtual bool recovery_held() const = 0;
};
}
