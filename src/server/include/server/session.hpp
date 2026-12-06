#pragma once

#include <memory>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <string>
#include <variant>

namespace server {

struct Connected {
  std::shared_ptr<Client> client;
};

struct Disconnected {
  TimePoint since;
};

using Presence = std::variant<Connected, Disconnected>;

struct Session {
  std::string nick;
  std::string lobby;
  Presence presence;
};

// The client currently attached to the session, or null while disconnected.
inline std::shared_ptr<Client> connection_of(const Session &session) {
  if (const auto *connected = std::get_if<Connected>(&session.presence)) {
    return connected->client;
  }
  return {};
}

} // namespace server
