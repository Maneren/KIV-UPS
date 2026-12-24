#include <memory>
#include <mutex>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/session.hpp>
#include <spdlog/spdlog.h>
#include <utility>
#include <vector>

namespace server::watchdog {

ConnectionRegistry::Entry &
ConnectionRegistry::entry(const std::shared_ptr<Connection> &client) {
  auto &connection = connections_[client.get()];
  connection.client = client;
  return connection;
}

void ConnectionRegistry::connect(
  const std::shared_ptr<Connection> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);
  auto &connection = connections_[client.get()];
  connection = Entry{};
  connection.client = client;
  connection.last_received = now;
}

void ConnectionRegistry::touch(const Connection &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return;
  }
  connection->second.last_received = now;
  connection->second.pinged = false;
}

void ConnectionRegistry::remove(const Connection &client) {
  const std::scoped_lock lock(mutex_);
  connections_.erase(&client);
}

std::vector<std::shared_ptr<Connection>> ConnectionRegistry::clients() const {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Connection>> out;
  out.reserve(connections_.size());
  for (const auto &connection : connections_) {
    out.push_back(connection.second.client);
  }
  return out;
}

Deliveries ConnectionRegistry::due_pings(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  Deliveries out;
  for (auto &[key, connection] : connections_) {
    if (!connection.pinged && now - connection.last_received >= IDLE_LIMIT) {
      connection.pinged = true;
      spdlog::debug("{} idle, sending PING", connection.client->name());
      out.push_back({.recipient = connection.client, .message = proto::Ping{}});
    }
  }
  return out;
}

void ConnectionRegistry::expect(
  const std::shared_ptr<Connection> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);
  entry(client).ack_deadlines.push_back(now + ACK_TIMEOUT);
}

void ConnectionRegistry::acknowledge(const Connection &client) {
  const std::scoped_lock lock(mutex_);

  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return;
  }

  auto &state = connection->second;
  if (state.ack_deadlines.empty()) {
    return;
  }

  state.ack_deadlines.pop_front();
  if (state.afk) {
    state.afk = false;
    spdlog::info("{} is no longer AFK", client.name());
  }
}

void ConnectionRegistry::forget_acks(const Connection &client) {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return;
  }
  connection->second.ack_deadlines.clear();
  connection->second.afk = false;
}

std::vector<std::shared_ptr<Connection>>
ConnectionRegistry::check_and_mark_afk(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Connection>> overdue;
  for (auto &[key, connection] : connections_) {
    if (
      !connection.ack_deadlines.empty() &&
      connection.ack_deadlines.front() <= now && !connection.afk
    ) {
      connection.afk = true;
      spdlog::info(
        "{} is AFK: no ACK within {}s",
        connection.client->name(),
        ACK_TIMEOUT.count()
      );
      overdue.push_back(connection.client);
    }
  }
  return overdue;
}

bool ConnectionRegistry::is_afk(const Connection &client) const {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  return connection != connections_.end() && connection->second.afk;
}

bool ConnectionRegistry::record_error(
  const std::shared_ptr<Connection> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);

  auto &errors = entry(client).errors;
  errors.push_back(now);

  while (!errors.empty() && now - errors.front() >= ERROR_WINDOW) {
    errors.pop_front();
  }

  const bool over_limit = errors.size() > MAX_ERRORS;
  spdlog::debug(
    "{}: {} error(s) within {}s{}",
    client->name(),
    errors.size(),
    ERROR_WINDOW.count(),
    over_limit ? ", over limit" : ""
  );
  return over_limit;
}

void ConnectionRegistry::attach_session(
  const std::shared_ptr<Connection> &client, std::shared_ptr<Session> session
) {
  const std::scoped_lock lock(mutex_);
  spdlog::debug("{} attached to session '{}'", client->name(), session->nick);
  entry(client).session = std::move(session);
}

std::shared_ptr<Session>
ConnectionRegistry::session_of(const Connection &client) const {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  return connection == connections_.end() ? nullptr
                                          : connection->second.session;
}

void ConnectionRegistry::detach_session(const Connection &client) {
  const std::scoped_lock lock(mutex_);
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return;
  }
  const auto session = connection->second.session;
  connection->second.session.reset();
  if (session) {
    spdlog::debug(
      "{} detached from session '{}'", client.name(), session->nick
    );
  }
}

} // namespace server::watchdog
