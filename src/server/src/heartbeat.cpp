#include <memory>
#include <mutex>
#include <proto/message.hpp>
#include <ranges>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/heartbeat.hpp>
#include <server/log.hpp>

namespace server::watchdog {

void Heartbeat::connect(const std::shared_ptr<Client> &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);
  connections_[client.get()] =
      Connection{.client = client, .last_received = now};
}

void Heartbeat::touch(const Client &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return;
  }
  connection->second.last_received = now;
  connection->second.pinged = false;
}

void Heartbeat::disconnect(const Client &client) {
  const std::scoped_lock lock(mutex_);
  connections_.erase(&client);
}

Deliveries Heartbeat::due(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  Deliveries out;
  for (auto &connection : connections_ | std::views::values) {
    if (!connection.pinged && now - connection.last_received >= IDLE_LIMIT) {
      connection.pinged = true;
      log::debug("{} idle, sending PING", connection.client->name());
      out.push_back({.recipient = connection.client, .message = proto::Ping{}});
    }
  }
  return out;
}

} // namespace server::watchdog
