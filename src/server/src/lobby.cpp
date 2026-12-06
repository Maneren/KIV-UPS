#include <server/lobby.hpp>

#include <algorithm>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <ranges>
#include <server/log.hpp>
#include <utility>
#include <vector>

namespace server {
namespace {

Deliveries
reject(const std::shared_ptr<Client> &client, proto::RejectCode code) {
  return {{.recipient = client, .message = proto::Reject{.code = code}}};
}

} // namespace

LobbyManager::LobbyManager(GameFactory make_game)
    : make_game_(std::move(make_game)) {}

std::shared_ptr<Client> LobbyManager::connection_of(const Session &session) {
  if (const auto *connected = std::get_if<Connected>(&session.presence)) {
    return connected->client;
  }
  return {};
}

Deliveries LobbyManager::handle_login(
    const std::shared_ptr<Client> &client, const proto::Login &login
) {
  const std::scoped_lock lock(mutex_);

  if (connections_.contains(client.get()) || sessions_.contains(login.nick)) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto existing = lobbies_.find(login.lobby);

  if (existing != lobbies_.end() &&
      (existing->second.in_game ||
       existing->second.members.size() >= MAX_PLAYERS)) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (existing == lobbies_.end() && lobbies_.size() >= proto::MAX_LOBBY_COUNT) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto session = std::make_shared<Session>(Session{
      .nick = login.nick,
      .lobby = login.lobby,
      .presence = Connected{.client = client},
  });

  sessions_.emplace(session->nick, session);
  connections_.emplace(client.get(), session);

  if (existing == lobbies_.end()) {
    auto &lobby = lobbies_.try_emplace(login.lobby).first->second;
    lobby.name = login.lobby;
    lobby.members.push_back({.session = session, .color = hive::Player::White});
    log::info("{} opened lobby '{}'", login.nick, login.lobby);

    return {
        {
            .recipient = client,
            .message = proto::LobbyStatus{
                .state = proto::LobbyState::Waiting,
                .position = std::nullopt,
            },
        },
    };
  }

  auto &lobby = existing->second;
  lobby.members.push_back({.session = session, .color = hive::Player::Black});
  lobby.in_game = true;
  lobby.game = make_game_();

  const auto &host = lobby.members.at(0);
  const auto &guest = lobby.members.at(1);
  log::info(
      "Game started in lobby '{}': {} (white) vs {} (black)",
      lobby.name,
      host.session->nick,
      guest.session->nick
  );

  Deliveries out;
  if (auto host_client = connection_of(*host.session)) {
    out.push_back({
        .recipient = std::move(host_client),
        .message = proto::GameStart{
            .color = host.color, .opponent = guest.session->nick
        },
    });
  }
  if (auto guest_client = connection_of(*guest.session)) {
    out.push_back({
        .recipient = std::move(guest_client),
        .message = proto::GameStart{
            .color = guest.color, .opponent = host.session->nick
        },
    });
  }
  return out;
}

ReconnectOutcome LobbyManager::handle_reconnect(
    const std::shared_ptr<Client> &client, const proto::Reconnect &reconnect
) {
  const std::scoped_lock lock(mutex_);

  if (connections_.contains(client.get())) {
    return {.deliveries = reject(client, proto::RejectCode::BadState), .superseded = {}};
  }

  const auto found = sessions_.find(reconnect.nick);
  if (found == sessions_.end()) {
    return {.deliveries = reject(client, proto::RejectCode::BadState), .superseded = {}};
  }

  const auto &session = found->second;
  if (session->lobby != reconnect.lobby) {
    return {.deliveries = reject(client, proto::RejectCode::BadState), .superseded = {}};
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end() ||
      find_member(lobby_it->second, session.get()) == nullptr) {
    sessions_.erase(found);
    return {.deliveries = reject(client, proto::RejectCode::BadState), .superseded = {}};
  }

  std::shared_ptr<Client> superseded;
  if (auto *connected = std::get_if<Connected>(&session->presence)) {
    if (connected->client.get() == client.get()) {
      return {.deliveries = reject(client, proto::RejectCode::BadState), .superseded = {}};
    }
    superseded = connected->client;
    connections_.erase(superseded.get());
    log::warn(
        "Connection for '{}' taken over by {}", session->nick, client->name()
    );
  }

  session->presence = Connected{.client = client};
  connections_.emplace(client.get(), session);

  auto &lobby = lobby_it->second;
  if (!lobby.in_game) {
    log::info(
        "{} reconnected to waiting lobby '{}'", session->nick, lobby.name
    );
    return {
        .deliveries =
            {
                {
                    .recipient = client,
                    .message =
                        proto::LobbyStatus{
                            .state = proto::LobbyState::Waiting,
                            .position = std::nullopt,
                        },
                },
            },
        .superseded = std::move(superseded),
    };
  }

  log::info("{} reconnected to lobby '{}'", session->nick, lobby.name);
  return {
      .deliveries =
          {
              {
                  .recipient = client,
                  .message = resume_message(*session, lobby),
              },
          },
      .superseded = std::move(superseded),
  };
}

Deliveries LobbyManager::handle_place(
    const std::shared_ptr<Client> &client, const proto::Place &place
) {
  return play(client, hive::make_placement(place.pos, place.piece), place);
}

Deliveries LobbyManager::handle_move(
    const std::shared_ptr<Client> &client, const proto::Move &move
) {
  return play(client, hive::make_move(move.from, move.to, move.piece), move);
}

Deliveries LobbyManager::play(
    const std::shared_ptr<Client> &client,
    const hive::Move &move,
    const proto::Message &echo
) {
  const std::scoped_lock lock(mutex_);

  const auto connection = connections_.find(client.get());
  if (connection == connections_.end()) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto &session = connection->second;
  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end() || !lobby_it->second.in_game) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  const auto *sender = find_member(lobby, session.get());
  if (sender == nullptr || lobby.game.is_over()) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (sender->color != lobby.game.current_player()) {
    return reject(client, proto::RejectCode::NotYourTurn);
  }

  if (!lobby.game.submit(move)) {
    return reject(client, proto::RejectCode::IllegalMove);
  }

  // Mirror the clients, which both pass a player with no legal action.
  lobby.game.pass_if_stuck();

  Deliveries out;
  for (const auto &member : lobby.members) {
    auto recipient = connection_of(*member.session);
    if (!recipient) {
      continue;
    }
    const bool is_sender = member.session == session;
    out.push_back({
        .recipient = std::move(recipient),
        .message = is_sender ? proto::Message{proto::Ack{}} : echo,
    });
  }

  if (const auto winner = lobby.game.winner()) {
    log::info(
        "Game in lobby '{}' over: {} wins by surround", lobby.name, *winner
    );
    for (const auto &member : lobby.members) {
      auto recipient = connection_of(*member.session);
      if (!recipient) {
        continue;
      }
      out.push_back({
          .recipient = std::move(recipient),
          .message = proto::GameOver{
              .winner = *winner,
              .reason = proto::EndReason::Surround,
          },
      });
    }
  }
  return out;
}

LobbyManager::Member *
LobbyManager::find_member(Lobby &lobby, const Session *session) {
  const auto found =
      std::ranges::find(lobby.members, session, [](const Member &member) {
        return member.session.get();
      });
  return found == lobby.members.end() ? nullptr : &*found;
}

void LobbyManager::close_lobby(LobbyMap::iterator lobby_it) {
  for (const auto &member : lobby_it->second.members) {
    if (const auto *connected =
            std::get_if<Connected>(&member.session->presence)) {
      connections_.erase(connected->client.get());
    }
    sessions_.erase(member.session->nick);
  }
  lobbies_.erase(lobby_it);
}

proto::Message
LobbyManager::resume_message(const Session &session, const Lobby &lobby) {
  const auto self =
      std::ranges::find_if(lobby.members, [&session](const Member &member) {
        return member.session.get() == &session;
      });
  const auto opponent =
      std::ranges::find_if(lobby.members, [&session](const Member &member) {
        return member.session.get() != &session;
      });

  std::vector<proto::Stack> stacks;
  const auto views = lobby.game.board().stacks();
  stacks.reserve(views.size());
  for (const auto &stack : views) {
    stacks.push_back({.pos = stack.ptr, .pieces = stack.pieces});
  }

  return proto::Resume{
      .color = self->color,
      .opponent = opponent == lobby.members.end() ? std::string{}
                                                  : opponent->session->nick,
      .current = lobby.game.current_player(),
      .result = lobby.game.result(),
      .white_turns = lobby.game.turns_taken(hive::Player::White),
      .black_turns = lobby.game.turns_taken(hive::Player::Black),
      .stacks = std::move(stacks),
  };
}

Deliveries LobbyManager::handle_list(const std::shared_ptr<Client> &client) {
  std::vector<proto::LobbyEntry> entries;

  {
    const std::scoped_lock lock(mutex_);
    entries.reserve(lobbies_.size());

    for (const auto &[name, lobby] : lobbies_) {
      if (lobby.in_game || lobby.members.size() >= MAX_PLAYERS) {
        continue;
      }
      entries.push_back(
          proto::LobbyEntry{
              .name = name,
              .occupants = static_cast<unsigned>(lobby.members.size()),
          }
      );
    }
  }

  log::debug("Listing {} open lobbies", entries.size());
  std::ranges::sort(entries, {}, &proto::LobbyEntry::name);
  return {
      {
          .recipient = client,
          .message = proto::LobbyList{.entries = std::move(entries)},
      },
  };
}

Deliveries
LobbyManager::forfeit(const Session &session, LobbyMap::iterator lobby_it) {
  const auto &lobby = lobby_it->second;
  const auto opponent =
      std::ranges::find_if(lobby.members, [&session](const Member &member) {
        return member.session.get() != &session;
      });

  Deliveries out;
  if (!lobby.game.is_over() && opponent != lobby.members.end()) {
    if (auto recipient = connection_of(*opponent->session)) {
      log::info(
          "Game in lobby '{}' forfeited: {} wins",
          lobby.name,
          opponent->session->nick
      );
      out.push_back({
          .recipient = std::move(recipient),
          .message = proto::GameOver{
              .winner = opponent->color,
              .reason = proto::EndReason::Forfeit,
          },
      });
    }
  }

  close_lobby(lobby_it);
  return out;
}

// Removes the client's session from its lobby immediately. Yields nullopt if
// the connection is not bound to a session.
std::optional<Deliveries> LobbyManager::leave(const Client &client) {
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return std::nullopt;
  }

  const auto session = connection->second;
  connections_.erase(connection);

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    sessions_.erase(session->nick);
    return Deliveries{};
  }

  auto &lobby = lobby_it->second;
  const auto pos =
      std::ranges::find(lobby.members, session.get(), [](const Member &member) {
        return member.session.get();
      });
  if (pos == lobby.members.end()) {
    sessions_.erase(session->nick);
    return Deliveries{};
  }

  if (lobby.in_game) {
    return forfeit(*session, lobby_it);
  }

  log::info("{} left lobby '{}'", session->nick, lobby.name);
  lobby.members.erase(pos);
  sessions_.erase(session->nick);
  if (lobby.members.empty()) {
    log::debug("Lobby '{}' is empty, removing it", lobby.name);
    lobbies_.erase(lobby_it);
  }
  return Deliveries{};
}

Deliveries LobbyManager::handle_leave(const std::shared_ptr<Client> &client) {
  const std::scoped_lock lock(mutex_);

  auto out = leave(*client);
  if (!out) {
    return reject(client, proto::RejectCode::BadState);
  }

  out->push_back({.recipient = client, .message = proto::Ack{}});
  return std::move(*out);
}

Deliveries LobbyManager::handle_disconnect(
    const std::shared_ptr<Client> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);

  const auto connection = connections_.find(client.get());
  if (connection == connections_.end()) {
    return {};
  }

  const auto session = connection->second;
  const auto *connected = std::get_if<Connected>(&session->presence);
  connections_.erase(connection);

  if (connected == nullptr || connected->client.get() != client.get()) {
    return {};
  }

  session->presence = Disconnected{.since = now};
  log::info(
      "{} disconnected; holding session for {}s",
      session->nick,
      RECONNECT_GRACE.count()
  );
  return {};
}

Deliveries LobbyManager::expire_disconnected(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Session>> expired;
  for (const auto &session : sessions_ | std::views::values) {
    const auto *disconnected = std::get_if<Disconnected>(&session->presence);
    if (disconnected != nullptr &&
        now - disconnected->since >= RECONNECT_GRACE) {
      expired.push_back(session);
    }
  }

  Deliveries out;
  for (const auto &session : expired) {
    const auto lobby_it = lobbies_.find(session->lobby);
    if (lobby_it == lobbies_.end()) {
      sessions_.erase(session->nick);
      continue;
    }

    auto &lobby = lobby_it->second;
    const auto pos = std::ranges::find(
        lobby.members, session.get(), [](const Member &member) {
          return member.session.get();
        }
    );
    if (pos == lobby.members.end()) {
      sessions_.erase(session->nick);
      continue;
    }

    if (!lobby.in_game) {
      log::info(
          "Session for '{}' expired in waiting lobby '{}'",
          session->nick,
          lobby.name
      );
      lobby.members.erase(pos);
      sessions_.erase(session->nick);
      if (lobby.members.empty()) {
        lobbies_.erase(lobby_it);
      }
      continue;
    }

    log::info("Session for '{}' expired; forfeiting", session->nick);
    auto forfeited = forfeit(*session, lobby_it);
    for (auto &delivery : forfeited) {
      out.push_back(std::move(delivery));
    }
  }
  return out;
}

} // namespace server
