#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace server::watchdog {

// Tracks the ACKs each client owes the server. A client whose oldest ACK is
// overdue is marked AFK until it sends an ACK.
class AckTracker {
public:
  static constexpr auto TIMEOUT = std::chrono::seconds(5);

  void
  expect(const std::shared_ptr<Client> &client, TimePoint now = Clock::now());
  void acknowledge(const Client &client);
  void forget(const Client &client);
  // Marks overdue clients AFK and returns those newly marked so the caller can
  // disconnect them.
  std::vector<std::shared_ptr<Client>>
  check_and_mark_afk(TimePoint now = Clock::now());
  [[nodiscard]] bool is_afk(const Client &client) const;

private:
  struct Pending {
    std::shared_ptr<Client> client;
    std::deque<TimePoint> deadlines;
  };

  mutable std::mutex mutex_;
  std::unordered_map<const Client *, Pending> pending_;
  std::unordered_set<const Client *> afk_;
};

} // namespace server::watchdog
