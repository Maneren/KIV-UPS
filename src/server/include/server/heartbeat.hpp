#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <server/ack_tracker.hpp>
#include <server/lobby.hpp>
#include <unordered_map>

namespace server {

// Pings each connected client once it has been idle for IDLE_LIMIT. Any
// message received from the client ends the idle period.
class Heartbeat {
public:
  using TimePoint = AckTracker::TimePoint;

  static constexpr auto IDLE_LIMIT = std::chrono::seconds(10);

  void connect(const std::shared_ptr<Client> &client, TimePoint now);
  void touch(const Client &client, TimePoint now);
  void disconnect(const Client &client);
  Deliveries due(TimePoint now);

private:
  struct Connection {
    std::shared_ptr<Client> client;
    TimePoint last_received;
    bool pinged = false;
  };

  mutable std::mutex mutex_;
  std::unordered_map<const Client *, Connection> connections_;
};

} // namespace server
