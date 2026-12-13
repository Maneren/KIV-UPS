#include <algorithm>
#include <cstddef>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <ranges>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/lobby.hpp>
#include <server/log.hpp>
#include <server/session.hpp>
#include <string>
#include <utility>
#include <vector>

namespace server {
namespace {

Deliveries
reject(const std::shared_ptr<Connection> &client, proto::RejectCode code) {
  return {{.recipient = client, .message = proto::Reject{.code = code}}};
}

void deliver_to(
  Deliveries &out, const Session &session, proto::Message message
) {
  if (const std::shared_ptr<Connection> &client = session.client) {
    out.push_back({.recipient = client, .message = std::move(message)});
  }
}

void append(Deliveries &out, Deliveries more) {
  out.insert(
    out.end(),
    std::make_move_iterator(more.begin()),
    std::make_move_iterator(more.end())
  );
}

hive::GameResult win_result(hive::Player winner) {
  return winner == hive::Player::White ? hive::GameResult::WhiteWins
                                       : hive::GameResult::BlackWins;
}

ReconnectOutcome bad_reconnect(const std::shared_ptr<Connection> &client) {
  return {
    .deliveries = reject(client, proto::RejectCode::BadState),
    .superseded = {},
  };
}

} // namespace

LobbyManager::LobbyManager(GameFactory make_game)
    : make_game_(std::move(make_game)) {}

Deliveries LobbyManager::handle_login(
  const std::shared_ptr<Connection> &client, const proto::Login &login
) {
  const std::scoped_lock lock(mutex_);

  if (registry_.session_of(*client) || find_session(login.nick) != nullptr) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto existing = lobbies_.find(login.lobby);

  if (
    existing != lobbies_.end() &&
    (existing->second.in_game() || existing->second.is_full())
  ) {
    return reject(client, proto::RejectCode::BadState);
  }

  if (
    session_count() >= player_count_limit_ ||
    (existing == lobbies_.end() && lobbies_.size() >= lobby_count_limit_)
  ) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto session = std::make_shared<Session>();
  session->nick = login.nick;
  session->lobby = login.lobby;
  session->client = client;

  registry_.attach_session(client, session);

  if (existing == lobbies_.end()) {
    return open_lobby(client, session, login.lobby);
  }
  return join_lobby(existing->second, session);
}

Deliveries LobbyManager::open_lobby(
  const std::shared_ptr<Connection> &client,
  const std::shared_ptr<Session> &session,
  const std::string &name
) {
  auto &lobby = lobbies_.try_emplace(name).first->second;
  session->color = hive::Player::White;
  lobby.add(session);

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
  session->color = hive::Player::Black;
  lobby.add(session);
  lobby.start(make_game_());

  const auto &host = *lobby.members().front();
  const auto &guest = *lobby.members().back();
  log::info(
    "Game started in lobby '{}': {} (white) vs {} (black)",
    session->lobby,
    host.nick,
    guest.nick
  );

  Deliveries out;
  out.reserve(2);
  deliver_to(
    out, host, proto::GameStart{.color = host.color, .opponent = guest.nick}
  );
  deliver_to(
    out, guest, proto::GameStart{.color = guest.color, .opponent = host.nick}
  );
  return out;
}

ReconnectOutcome LobbyManager::handle_reconnect(
  const std::shared_ptr<Connection> &client, const proto::Reconnect &reconnect
) {
  const std::scoped_lock lock(mutex_);

  if (registry_.session_of(*client)) {
    return bad_reconnect(client);
  }

  const auto lobby_it = lobbies_.find(reconnect.lobby);
  if (lobby_it == lobbies_.end()) {
    return bad_reconnect(client);
  }

  auto session = lobby_it->second.find(reconnect.nick);
  if (!session) {
    return bad_reconnect(client);
  }

  std::shared_ptr<Connection> superseded;
  if (session->client) {
    if (session->client.get() == client.get()) {
      return bad_reconnect(client);
    }
    superseded = session->client;
    registry_.detach_session(*superseded);
    log::warn(
      "Connection for '{}' taken over by {}", session->nick, client->name()
    );
  }

  session->client = client;
  session->disconnected_since.reset();
  registry_.attach_session(client, session);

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
  const std::shared_ptr<Connection> &client, const proto::Place &place
) {
  return play(client, hive::make_placement(place.pos, place.piece), place);
}

Deliveries LobbyManager::handle_move(
  const std::shared_ptr<Connection> &client, const proto::Move &move
) {
  return play(client, hive::make_move(move.from, move.to, move.piece), move);
}

Deliveries LobbyManager::play(
  const std::shared_ptr<Connection> &client,
  const hive::Move &move,
  const proto::Message &echo
) {
  const std::scoped_lock lock(mutex_);

  const auto session = registry_.session_of(*client);
  if (!session) {
    log::warn("{}: move rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end() || !lobby_it->second.in_game()) {
    log::warn(
      "{}: move rejected in lobby '{}': no active game",
      session->nick,
      session->lobby
    );
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  const auto *sender = lobby.find(session.get());
  if (sender == nullptr || lobby.game().is_over()) {
    log::warn(
      "{}: move rejected in lobby '{}': game is not running",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  if (sender->color != lobby.game().current_player()) {
    log::warn(
      "{}: move rejected in lobby '{}': not their turn",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::NotYourTurn);
  }

  if (!lobby.game().submit(move)) {
    log::warn(
      "{}: illegal move rejected in lobby '{}'", session->nick, lobby_it->first
    );
    return reject(client, proto::RejectCode::IllegalMove);
  }

  // Mirror the clients, which both pass a player with no legal action.
  lobby.game().pass_if_stuck();

  Deliveries out;
  for (const auto &member : lobby.members()) {
    deliver_to(
      out, *member, member == session ? proto::Message{proto::Ack{}} : echo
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

Deliveries
LobbyManager::handle_rematch(const std::shared_ptr<Connection> &client) {
  const std::scoped_lock lock(mutex_);

  const auto session = registry_.session_of(*client);
  if (!session) {
    log::warn("{}: rematch rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    log::warn(
      "{}: rematch rejected: lobby '{}' does not exist",
      session->nick,
      session->lobby
    );
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  if (
    lobby.find(session.get()) == nullptr || !lobby.in_game() ||
    !lobby.game().is_over()
  ) {
    log::warn(
      "{}: rematch rejected in lobby '{}': no finished game",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  // A lone survivor of a forced forfeit cannot wait for an opponent vote.
  if (lobby.size() == 1) {
    return enter_waiting_or_queue(*session);
  }

  if (!lobby.vote_rematch(session.get())) {
    log::warn(
      "{}: rematch vote failed in lobby '{}'", session->nick, lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  if (!lobby.all_voted_rematch()) {
    log::info(
      "{} voted for a rematch in lobby '{}'", session->nick, lobby_it->first
    );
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
    const auto *opponent = lobby.find_opponent(member.get());
    deliver_to(
      out,
      *member,
      proto::GameStart{
        .color = member->color,
        .opponent = opponent == nullptr ? std::string{} : opponent->nick,
      }
    );
  }
  return out;
}

Deliveries
LobbyManager::handle_forfeit(const std::shared_ptr<Connection> &client) {
  const std::scoped_lock lock(mutex_);

  const auto session = registry_.session_of(*client);
  if (!session) {
    log::warn("{}: forfeit rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    log::warn(
      "{}: forfeit rejected: lobby '{}' does not exist",
      session->nick,
      session->lobby
    );
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  if (
    lobby.find(session.get()) == nullptr || !lobby.in_game() ||
    lobby.game().is_over()
  ) {
    log::warn(
      "{}: forfeit rejected in lobby '{}': no active game",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  const auto *opponent = lobby.find_opponent(session.get());
  if (opponent == nullptr) {
    log::warn(
      "{}: forfeit rejected in lobby '{}': no opponent",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  lobby.game().set_result(win_result(opponent->color));
  log::info(
    "Game in lobby '{}' forfeited: {} wins", lobby_it->first, opponent->nick
  );

  // Both players stay in the lobby so they can vote for a rematch.
  return lobby.broadcast(
    proto::GameOver{
      .winner = opponent->color,
      .reason = proto::EndReason::Forfeit,
    }
  );
}

Deliveries
LobbyManager::handle_leave(const std::shared_ptr<Connection> &client) {
  const std::scoped_lock lock(mutex_);

  auto deliveries = leave(*client);
  deliveries.push_back({.recipient = client, .message = proto::Ack{}});
  return deliveries;
}

void LobbyManager::handle_disconnect(
  const std::shared_ptr<Connection> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);

  const auto session = registry_.session_of(*client);
  if (!session) {
    return;
  }

  registry_.detach_session(*client);

  if (!session->client || session->client.get() != client.get()) {
    return;
  }

  session->client.reset();
  session->disconnected_since = now;
  log::info(
    "{} disconnected; holding session for {}s",
    session->nick,
    RECONNECT_GRACE.count()
  );
}

Deliveries LobbyManager::expire_disconnected(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Session>> expired;
  for (auto &entry : lobbies_) {
    for (const auto &session : entry.second.members()) {
      if (
        session->disconnected_since &&
        now - *session->disconnected_since >= RECONNECT_GRACE
      ) {
        expired.push_back(session);
      }
    }
  }

  Deliveries out;
  for (const auto &session : expired) {
    const auto lobby_it = lobbies_.find(session->lobby);
    if (lobby_it == lobbies_.end()) {
      continue;
    }

    auto &lobby = lobby_it->second;
    if (lobby.find(session.get()) == nullptr) {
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
    append(out, abandon(*session, lobby_it));
  }
  return out;
}

Deliveries
LobbyManager::handle_list(const std::shared_ptr<Connection> &client) {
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

  log::debug(
    "{} requested lobby list: {} open", client->name(), entries.size()
  );
  std::ranges::sort(entries, {}, &proto::LobbyEntry::name);
  return {
    {
      .recipient = client,
      .message = proto::LobbyList{.entries = std::move(entries)},
    },
  };
}

Deliveries LobbyManager::leave(const Connection &client) {
  const auto session = registry_.session_of(client);
  if (!session) {
    log::debug("{}: leave ignored without a session", client.name());
    return {};
  }

  registry_.detach_session(client);

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    return {};
  }

  auto &lobby = lobby_it->second;
  if (lobby.find(session.get()) == nullptr) {
    return {};
  }

  if (!lobby.in_game()) {
    log::info("{} left lobby '{}'", session->nick, lobby_it->first);
    remove_waiting(*session, lobby_it);
    return {};
  }

  if (!lobby.game().is_over()) {
    return abandon(*session, lobby_it);
  }

  // Leaving a finished game: the survivor returns to waiting for a new player.
  log::info("{} left finished lobby '{}'", session->nick, lobby_it->first);
  lobby.remove(session.get());
  if (lobby.empty()) {
    close_lobby(lobby_it);
    return {};
  }
  return enter_waiting_or_queue(*lobby.members().front());
}

Deliveries
LobbyManager::abandon(const Session &session, LobbyMap::iterator lobby_it) {
  auto &lobby = lobby_it->second;
  const bool was_over = lobby.game().is_over();
  const auto *opponent = lobby.find_opponent(&session);
  lobby.remove(&session);

  if (opponent == nullptr) {
    close_lobby(lobby_it);
    return {};
  }

  Deliveries out;
  if (was_over) {
    append(out, enter_waiting_or_queue(*opponent));
    return out;
  }

  lobby.game().set_result(win_result(opponent->color));
  log::info(
    "Game in lobby '{}' abandoned: {} wins by disconnect",
    lobby_it->first,
    opponent->nick
  );
  deliver_to(
    out,
    *opponent,
    proto::GameOver{
      .winner = opponent->color,
      .reason = proto::EndReason::Disconnect,
    }
  );
  return out;
}

Deliveries LobbyManager::enter_waiting_or_queue(const Session &session) {
  const auto lobby_it = lobbies_.find(session.lobby);
  if (lobby_it == lobbies_.end()) {
    return {};
  }

  auto &lobby = lobby_it->second;
  if (lobby.find(&session) == nullptr) {
    return {};
  }

  lobby.reopen_for_waiting();
  log::info(
    "{} is waiting for an opponent in '{}'", session.nick, lobby_it->first
  );

  // Future queue support emits LOBBY QUEUED with a position from this path.
  Deliveries out;
  deliver_to(
    out,
    session,
    proto::LobbyStatus{
      .state = proto::LobbyState::Waiting,
      .position = std::nullopt,
    }
  );
  return out;
}

void LobbyManager::remove_waiting(
  const Session &session, LobbyMap::iterator lobby_it
) {
  auto &lobby = lobby_it->second;
  lobby.remove(&session);

  if (lobby.empty()) {
    log::debug("Lobby '{}' is empty, removing it", lobby_it->first);
    lobbies_.erase(lobby_it);
  }
}

void LobbyManager::close_lobby(LobbyMap::iterator lobby_it) {
  for (const auto &member : lobby_it->second.members()) {
    if (member->client) {
      registry_.detach_session(*member->client);
    }
  }
  lobbies_.erase(lobby_it);
}

Session *LobbyManager::find_session(std::string_view nick) {
  for (auto &entry : lobbies_) {
    if (auto session = entry.second.find(nick)) {
      return session.get();
    }
  }
  return nullptr;
}

std::size_t LobbyManager::session_count() const {
  return std::ranges::fold_left(
    lobbies_, std::size_t{0}, [](std::size_t count, const auto &entry) {
      return count + entry.second.size();
    }
  );
}

} // namespace server
