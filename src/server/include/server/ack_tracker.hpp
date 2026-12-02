#pragma once

#include <chrono>
#include <deque>
#include <mutex>
#include <server/lobby.hpp>
#include <unordered_map>
#include <unordered_set>

namespace server {

// Tracks the ACKs each client owes the server. A client whose oldest ACK is
// overdue is marked AFK until it sends an ACK.
class AckTracker {
public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  static constexpr auto TIMEOUT = std::chrono::seconds(10);

  void expect(const Client &client, TimePoint now);
  void acknowledge(const Client &client);
  void forget(const Client &client);
  void check_and_mark_afk(TimePoint now);
  [[nodiscard]] bool is_afk(const Client &client) const;

private:
  mutable std::mutex mutex_;
  std::unordered_map<const Client *, std::deque<TimePoint>> pending_;
  std::unordered_set<const Client *> afk_;
};

} // namespace server
