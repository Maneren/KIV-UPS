#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <unordered_map>
#include <vector>

namespace server {
struct Session;
}

namespace server::watchdog {

// Owns the lifecycle state for every transport: liveness/ping, pending ACKs,
// the malformed-message window, and the bound session.
class ConnectionRegistry {
public:
  static constexpr auto IDLE_LIMIT = std::chrono::seconds(30);
  static constexpr auto ACK_TIMEOUT = std::chrono::seconds(5);
  static constexpr auto ERROR_WINDOW = std::chrono::seconds(10);
  static constexpr std::size_t MAX_ERRORS = 5;

  void connect(
    const std::shared_ptr<Connection> &client, TimePoint now = Clock::now()
  );
  void touch(const Connection &client, TimePoint now = Clock::now());
  void remove(const Connection &client);
  [[nodiscard]] std::vector<std::shared_ptr<Connection>> clients() const;

  // Clients idle long enough to be pinged, each reported once until touched.
  [[nodiscard]] Deliveries due_pings(TimePoint now = Clock::now());

  void expect(
    const std::shared_ptr<Connection> &client, TimePoint now = Clock::now()
  );
  void acknowledge(const Connection &client);
  // Drops pending ACKs without removing the connection itself.
  void forget_acks(const Connection &client);
  // Marks overdue clients AFK and returns those newly marked.
  [[nodiscard]] std::vector<std::shared_ptr<Connection>>
  check_and_mark_afk(TimePoint now = Clock::now());
  [[nodiscard]] bool is_afk(const Connection &client) const;

  // Records an erroneous message and reports whether the client is now over
  // the limit.
  [[nodiscard]] bool record_error(
    const std::shared_ptr<Connection> &client, TimePoint now = Clock::now()
  );

  void attach_session(
    const std::shared_ptr<Connection> &client, std::shared_ptr<Session> session
  );
  [[nodiscard]] std::shared_ptr<Session>
  session_of(const Connection &client) const;
  void detach_session(const Connection &client);

private:
  struct Entry {
    std::shared_ptr<Connection> client;
    std::shared_ptr<Session> session;
    TimePoint last_received;
    bool pinged = false;
    bool afk = false;
    std::deque<TimePoint> ack_deadlines;
    std::deque<TimePoint> errors;
  };

  Entry &entry(const std::shared_ptr<Connection> &client);

  mutable std::mutex mutex_;
  std::unordered_map<const Connection *, Entry> connections_;
};

} // namespace server::watchdog
