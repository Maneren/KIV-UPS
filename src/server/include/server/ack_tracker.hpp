#pragma once

#include <chrono>
#include <deque>
#include <mutex>
#include <server/lobby.hpp>
#include <server/watchdog.hpp>
#include <unordered_map>
#include <unordered_set>

namespace server::watchdog {

// Tracks the ACKs each client owes the server. A client whose oldest ACK is
// overdue is marked AFK until it sends an ACK.
class AckTracker {
public:
  static constexpr auto TIMEOUT = std::chrono::seconds(5);

  void expect(const Client &client, TimePoint now = Clock::now());
  void acknowledge(const Client &client);
  void forget(const Client &client);
  void check_and_mark_afk(TimePoint now = Clock::now());
  [[nodiscard]] bool is_afk(const Client &client) const;

private:
  mutable std::mutex mutex_;
  std::unordered_map<const Client *, std::deque<TimePoint>> pending_;
  std::unordered_set<const Client *> afk_;
};

} // namespace server::watchdog
