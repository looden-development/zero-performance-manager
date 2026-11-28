#pragma once

#include "telemetry.h"

namespace telemetry {

class MockProvider final : public Provider {
public:
    Sample read() override;

private:
    std::uint32_t index_ = 0;
};

} // namespace telemetry
