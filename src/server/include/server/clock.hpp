#pragma once

#include <chrono>

namespace server {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

} // namespace server
