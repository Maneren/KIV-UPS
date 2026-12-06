#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <unordered_map>
#include <vector>

namespace server::watchdog {

// Pings each connected client once it has been idle for IDLE_LIMIT. Any
// message received from the client ends the idle period.
class Heartbeat {
public:
  static constexpr auto IDLE_LIMIT = std::chrono::seconds(10);

  void
  connect(const std::shared_ptr<Client> &client, TimePoint now = Clock::now());
  void touch(const Client &client, TimePoint now = Clock::now());
  void disconnect(const Client &client);
  Deliveries due(TimePoint now = Clock::now());
  // Snapshot of connected clients, used to stop transports on shutdown.
  [[nodiscard]] std::vector<std::shared_ptr<Client>> clients() const;

private:
  struct Connection {
    std::shared_ptr<Client> client;
    TimePoint last_received;
    bool pinged = false;
  };

  mutable std::mutex mutex_;
  std::unordered_map<const Client *, Connection> connections_;
};

} // namespace server::watchdog
