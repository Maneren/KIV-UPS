#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <server/lobby.hpp>
#include <server/watchdog.hpp>
#include <unordered_map>

namespace server::watchdog {

// Counts erroneous messages per client in a rolling window. A client that
// sends more than MAX_ERRORS within WINDOW is abusive and should be
// disconnected.
class ErrorTracker {
public:
  static constexpr auto WINDOW = std::chrono::seconds(10);
  static constexpr std::size_t MAX_ERRORS = 5;

  enum class Limit : std::uint_fast8_t {
    Within,
    Exceeded,
  };

  // Records an error for the client and reports whether it is now over the
  // limit.
  Limit record(const Client &client, TimePoint now = Clock::now());
  void forget(const Client &client);

private:
  mutable std::mutex mutex_;
  std::unordered_map<const Client *, std::deque<TimePoint>> errors_;
};

} // namespace server::watchdog
