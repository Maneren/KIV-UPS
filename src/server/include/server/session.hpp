#pragma once

#include <hive/types.hpp>
#include <memory>
#include <optional>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <string>

namespace server {

struct Session {
  std::string nick;
  std::string lobby;
  // Null while the player is disconnected.
  std::shared_ptr<Client> client;
  std::optional<TimePoint> disconnected_since;
  hive::Player color = hive::Player::White;
  bool rematch_vote = false;
};

// The client currently attached to the session, or null while disconnected.
inline std::shared_ptr<Client> connection_of(const Session &session) {
  return session.client;
}

} // namespace server
