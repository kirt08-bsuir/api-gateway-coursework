#pragma once

#include <chrono>

#include "core/clock.hpp"

namespace gateway::core {

// Time moves only when the test says so: no sleep() in tests
class FakeClock final : public Clock {
public:
    time_point now() const override { return now_; }

    void advance(std::chrono::milliseconds delta) { now_ += delta; }

private:
    time_point now_{};
};

} // namespace gateway::core