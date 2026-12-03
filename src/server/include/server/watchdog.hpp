#pragma once

#include <chrono>

namespace server::watchdog {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

} // namespace server::watchdog
