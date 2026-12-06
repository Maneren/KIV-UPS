#pragma once

#include <hive/types.hpp>
#include <memory>
#include <optional>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <string>

namespace server {

struct Session {
  std::string nick;
  std::string lobby;
  // Null while the player is disconnected.
  std::shared_ptr<Connection> client;
  std::optional<TimePoint> disconnected_since;
  hive::Player color = hive::Player::White;
  bool rematch_vote = false;
};

// The client currently attached to the session, or null while disconnected.
inline std::shared_ptr<Connection> connection_of(const Session &session) {
  return session.client;
}

} // namespace server
