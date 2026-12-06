#include <server/lobby.hpp>

#include <algorithm>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <ranges>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/log.hpp>
#include <server/session.hpp>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace server {
namespace {

Deliveries
reject(const std::shared_ptr<Client> &client, proto::RejectCode code) {
  return {{.recipient = client, .message = proto::Reject{.code = code}}};
}

void deliver_to(
  Deliveries &out, const Session &session, proto::Message message
) {
  if (auto client = connection_of(session)) {
    out.push_back(
      {.recipient = std::move(client), .message = std::move(message)}
    );
  }
}

void append(Deliveries &out, Deliveries more) {
  out.insert(
    out.end(),
    std::make_move_iterator(more.begin()),
    std::make_move_iterator(more.end())
  );
}

ReconnectOutcome bad_reconnect(const std::shared_ptr<Client> &client) {
  return {
    .deliveries = reject(client, proto::RejectCode::BadState),
    .superseded = {},
  };
}

} // namespace

LobbyManager::LobbyManager(GameFactory make_game)
    : make_game_(std::move(make_game)) {}

Deliveries LobbyManager::handle_login(
  const std::shared_ptr<Client> &client, const proto::Login &login
) {
  const std::scoped_lock lock(mutex_);

  if (connections_.contains(client.get()) || sessions_.contains(login.nick)) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto existing = lobbies_.find(login.lobby);

  if (
    existing != lobbies_.end() &&
    (existing->second.in_game() || existing->second.is_full())
  ) {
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
    return open_lobby(client, session, login.lobby);
  }
  return join_lobby(existing->second, session);
}

Deliveries LobbyManager::open_lobby(
  const std::shared_ptr<Client> &client,
  const std::shared_ptr<Session> &session,
  const std::string &name
) {
  auto &lobby = lobbies_.try_emplace(name).first->second;
  lobby.add(session, hive::Player::White);

  log::info("{} opened lobby '{}'", session->nick, name);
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

Deliveries LobbyManager::join_lobby(
  Lobby &lobby, const std::shared_ptr<Session> &session
) {
  lobby.add(session, hive::Player::Black);
  lobby.start(make_game_());

  const auto &host = lobby.members().front();
  const auto &guest = lobby.members().back();
  log::info(
    "Game started in lobby '{}': {} (white) vs {} (black)",
    session->lobby,
    host.session->nick,
    guest.session->nick
  );

  Deliveries out;
  out.reserve(2);
  deliver_to(
    out,
    *host.session,
    proto::GameStart{.color = host.color, .opponent = guest.session->nick}
  );
  deliver_to(
    out,
    *guest.session,
    proto::GameStart{.color = guest.color, .opponent = host.session->nick}
  );
  return out;
}

ReconnectOutcome LobbyManager::handle_reconnect(
  const std::shared_ptr<Client> &client, const proto::Reconnect &reconnect
) {
  const std::scoped_lock lock(mutex_);

  if (connections_.contains(client.get())) {
    return bad_reconnect(client);
  }

  const auto found = sessions_.find(reconnect.nick);
  if (found == sessions_.end()) {
    return bad_reconnect(client);
  }

  const auto &session = found->second;
  if (session->lobby != reconnect.lobby) {
    return bad_reconnect(client);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (
    lobby_it == lobbies_.end() ||
    lobby_it->second.find(session.get()) == nullptr
  ) {
    sessions_.erase(found);
    return bad_reconnect(client);
  }

  std::shared_ptr<Client> superseded;
  if (const auto *connected = std::get_if<Connected>(&session->presence)) {
    if (connected->client.get() == client.get()) {
      return bad_reconnect(client);
    }
    superseded = connected->client;
    connections_.erase(superseded.get());
    log::warn(
      "Connection for '{}' taken over by {}", session->nick, client->name()
    );
  }

  session->presence = Connected{.client = client};
  connections_.emplace(client.get(), session);

  const auto &lobby = lobby_it->second;
  if (!lobby.in_game()) {
    log::info(
      "{} reconnected to waiting lobby '{}'", session->nick, lobby_it->first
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

  log::info("{} reconnected to lobby '{}'", session->nick, lobby_it->first);
  return {
    .deliveries =
      {
        {
          .recipient = client,
          .message = lobby.resume_message(*session),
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
  if (lobby_it == lobbies_.end() || !lobby_it->second.in_game()) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  const auto *sender = lobby.find(session.get());
  if (sender == nullptr || lobby.game().is_over()) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (sender->color != lobby.game().current_player()) {
    return reject(client, proto::RejectCode::NotYourTurn);
  }

  if (!lobby.game().submit(move)) {
    return reject(client, proto::RejectCode::IllegalMove);
  }

  // Mirror the clients, which both pass a player with no legal action.
  lobby.game().pass_if_stuck();

  Deliveries out;
  for (const auto &member : lobby.members()) {
    deliver_to(
      out,
      *member.session,
      member.session == session ? proto::Message{proto::Ack{}} : echo
    );
  }

  if (const auto winner = lobby.game().winner()) {
    log::info(
      "Game in lobby '{}' over: {} wins by surround", lobby_it->first, *winner
    );
    append(
      out,
      lobby.broadcast(
        proto::GameOver{
          .winner = *winner,
          .reason = proto::EndReason::Surround,
        }
      )
    );
  }
  return out;
}

Deliveries LobbyManager::handle_rematch(const std::shared_ptr<Client> &client) {
  const std::scoped_lock lock(mutex_);

  const auto connection = connections_.find(client.get());
  if (connection == connections_.end()) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto &session = connection->second;
  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  if (
    lobby.find(session.get()) == nullptr || !lobby.in_game() ||
    !lobby.game().is_over()
  ) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (!lobby.vote_rematch(session.get())) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (!lobby.all_voted_rematch()) {
    return {
      {
        .recipient = client,
        .message = proto::LobbyStatus{
          .state = proto::LobbyState::RematchWait,
          .position = std::nullopt,
        },
      },
    };
  }

  lobby.start(make_game_());
  log::info("Rematch started in lobby '{}'", lobby_it->first);

  Deliveries out;
  out.reserve(lobby.size());
  for (const auto &member : lobby.members()) {
    const auto *opponent = lobby.find_opponent(member.session.get());
    deliver_to(
      out,
      *member.session,
      proto::GameStart{
        .color = member.color,
        .opponent = opponent == nullptr ? std::string{}
                                        : opponent->session->nick,
      }
    );
  }
  return out;
}

Deliveries LobbyManager::handle_leave(const std::shared_ptr<Client> &client) {
  const std::scoped_lock lock(mutex_);

  auto result = leave(*client);
  result.deliveries.push_back({.recipient = client, .message = proto::Ack{}});
  return std::move(result.deliveries);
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
    if (
      disconnected != nullptr && now - disconnected->since >= RECONNECT_GRACE
    ) {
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
    if (lobby.find(session.get()) == nullptr) {
      sessions_.erase(session->nick);
      continue;
    }

    if (!lobby.in_game()) {
      log::info(
        "Session for '{}' expired in waiting lobby '{}'",
        session->nick,
        lobby_it->first
      );
      remove_waiting(*session, lobby_it);
      continue;
    }

    log::info("Session for '{}' expired; forfeiting", session->nick);
    append(out, forfeit(*session, lobby_it));
  }
  return out;
}

Deliveries LobbyManager::handle_list(const std::shared_ptr<Client> &client) {
  std::vector<proto::LobbyEntry> entries;

  {
    const std::scoped_lock lock(mutex_);
    entries.reserve(lobbies_.size());

    for (const auto &[name, lobby] : lobbies_) {
      if (lobby.in_game() || lobby.is_full()) {
        continue;
      }
      entries.push_back(
        proto::LobbyEntry{
          .name = name,
          .occupants = static_cast<unsigned>(lobby.size()),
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

LobbyManager::LeaveResult LobbyManager::leave(const Client &client) {
  const auto connection = connections_.find(&client);
  if (connection == connections_.end()) {
    return {};
  }

  const auto session = connection->second;
  connections_.erase(connection);

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    sessions_.erase(session->nick);
    return {.bound = true, .deliveries = {}};
  }

  auto &lobby = lobby_it->second;
  if (lobby.find(session.get()) == nullptr) {
    sessions_.erase(session->nick);
    return {.bound = true, .deliveries = {}};
  }

  if (lobby.in_game()) {
    return {.bound = true, .deliveries = forfeit(*session, lobby_it)};
  }

  log::info("{} left lobby '{}'", session->nick, lobby_it->first);
  remove_waiting(*session, lobby_it);
  return {.bound = true, .deliveries = {}};
}

Deliveries
LobbyManager::forfeit(const Session &session, LobbyMap::iterator lobby_it) {
  auto &lobby = lobby_it->second;

  Deliveries out;
  if (!lobby.game().is_over()) {
    if (const auto *opponent = lobby.find_opponent(&session)) {
      log::info(
        "Game in lobby '{}' forfeited: {} wins",
        lobby_it->first,
        opponent->session->nick
      );
      deliver_to(
        out,
        *opponent->session,
        proto::GameOver{
          .winner = opponent->color,
          .reason = proto::EndReason::Forfeit,
        }
      );
    }
  }

  close_lobby(lobby_it);
  return out;
}

void LobbyManager::remove_waiting(
  const Session &session, LobbyMap::iterator lobby_it
) {
  auto &lobby = lobby_it->second;
  lobby.remove(&session);
  sessions_.erase(session.nick);

  if (lobby.empty()) {
    log::debug("Lobby '{}' is empty, removing it", lobby_it->first);
    lobbies_.erase(lobby_it);
  }
}

void LobbyManager::close_lobby(LobbyMap::iterator lobby_it) {
  for (const auto &member : lobby_it->second.members()) {
    if (
      const auto *connected = std::get_if<Connected>(&member.session->presence)
    ) {
      connections_.erase(connected->client.get());
    }
    sessions_.erase(member.session->nick);
  }
  lobbies_.erase(lobby_it);
}

} // namespace server
