#include <algorithm>
#include <cstddef>
#include <format>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/lobby.hpp>
#include <server/session.hpp>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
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

hive::Player opposite(hive::Player player) {
  return player == hive::Player::White ? hive::Player::Black
                                       : hive::Player::White;
}

ReconnectOutcome bad_reconnect(
  const std::shared_ptr<Connection> &client, std::string_view reason
) {
  spdlog::warn("{}: reconnect rejected: {}", client->name(), reason);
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
    spdlog::warn(
      "{}: login rejected for '{}': already joined", client->name(), login.nick
    );
    return reject(client, proto::RejectCode::BadState);
  }

  const auto existing = lobbies_.find(login.lobby);
  const bool needs_queue = existing != lobbies_.end() &&
                           (existing->second.in_game() ||
                            existing->second.is_full());

  if (
    session_count() >= player_count_limit_ ||
    (existing == lobbies_.end() && lobbies_.size() >= lobby_count_limit_)
  ) {
    spdlog::warn(
      "{}: login to '{}' rejected: server full ({} players, {} lobbies)",
      client->name(),
      login.lobby,
      session_count(),
      lobbies_.size()
    );
    return reject(client, proto::RejectCode::BadState);
  }

  const auto session = std::make_shared<Session>();
  session->nick = login.nick;
  session->lobby = login.lobby;
  session->client = client;

  registry_.attach_session(client, session);

  if (existing == lobbies_.end()) {
    return open_lobby(client, session, login.lobby);
  }
  if (needs_queue) {
    return enqueue_lobby(existing->second, session);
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

  spdlog::info("{} opened lobby '{}'", session->nick, name);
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
  session->color = opposite(lobby.members().front()->color);
  lobby.add(session);
  lobby.start(make_game_());

  const auto &host = *lobby.members().front();
  const auto &guest = *lobby.members().back();
  spdlog::info(
    "Game started in lobby '{}': {} vs {}",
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

Deliveries LobbyManager::enqueue_lobby(
  Lobby &lobby, const std::shared_ptr<Session> &session
) {
  lobby.enqueue(session);
  const auto position = lobby.queue_size();
  spdlog::info(
    "{} queued in lobby '{}' at position {}",
    session->nick,
    session->lobby,
    position
  );

  Deliveries out;
  deliver_to(
    out,
    *session,
    proto::LobbyStatus{
      .state = proto::LobbyState::Queued,
      .position = position,
    }
  );
  return out;
}

Deliveries LobbyManager::fill_seats(Lobby &lobby, std::string_view name) {
  Deliveries out;

  while (!lobby.in_game() && !lobby.is_full() && !lobby.queue_empty()) {
    const auto promoted = lobby.pop_queued();
    promoted->color = lobby.empty() ? hive::Player::White
                                    : opposite(lobby.members().front()->color);
    lobby.add(promoted);
    spdlog::info(
      "{} promoted from the queue in lobby '{}'", promoted->nick, name
    );
    deliver_to(
      out,
      *promoted,
      proto::LobbyStatus{
        .state = proto::LobbyState::Promoted,
        .position = std::nullopt,
      }
    );
  }

  if (!lobby.in_game() && lobby.is_full()) {
    lobby.start(make_game_());
    spdlog::info("Game started in lobby '{}' from the queue", name);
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
  } else if (lobby.size() == 1) {
    deliver_to(
      out,
      *lobby.members().front(),
      proto::LobbyStatus{
        .state = proto::LobbyState::Waiting,
        .position = std::nullopt,
      }
    );
  }

  append(out, notify_queue_positions(lobby));
  return out;
}

Deliveries LobbyManager::notify_queue_positions(Lobby &lobby) {
  Deliveries out;
  std::size_t position = 0;
  for (const auto &session : lobby.queue()) {
    ++position;
    deliver_to(
      out,
      *session,
      proto::LobbyStatus{
        .state = proto::LobbyState::Queued,
        .position = position,
      }
    );
  }
  return out;
}

ReconnectOutcome LobbyManager::handle_reconnect(
  const std::shared_ptr<Connection> &client, const proto::Reconnect &reconnect
) {
  const std::scoped_lock lock(mutex_);

  if (registry_.session_of(*client)) {
    return bad_reconnect(client, "connection already has a session");
  }

  const auto lobby_it = lobbies_.find(reconnect.lobby);
  if (lobby_it == lobbies_.end()) {
    return bad_reconnect(
      client, std::format("lobby '{}' does not exist", reconnect.lobby)
    );
  }

  const auto session = lobby_it->second.find_any(reconnect.nick);
  if (!session) {
    return bad_reconnect(
      client,
      std::format("'{}' is not in lobby '{}'", reconnect.nick, reconnect.lobby)
    );
  }

  std::shared_ptr<Connection> superseded;
  if (session->client) {
    if (session->client.get() == client.get()) {
      return bad_reconnect(client, "connection already owns the session");
    }
    superseded = session->client;
    registry_.detach_session(*superseded);
    spdlog::warn(
      "Connection for '{}' taken over by {}", session->nick, client->name()
    );
  }

  const bool was_disconnected = session->disconnected_since.has_value();
  session->client = client;
  session->disconnected_since.reset();
  registry_.attach_session(client, session);

  const auto &lobby = lobby_it->second;
  if (const auto position = lobby.queue_position(session.get())) {
    spdlog::info(
      "{} reconnected to the queue in lobby '{}' at position {}",
      session->nick,
      lobby_it->first,
      *position
    );
    return {
      .deliveries =
        {
          {
            .recipient = client,
            .message =
              proto::LobbyStatus{
                .state = proto::LobbyState::Queued,
                .position = position,
              },
          },
        },
      .superseded = std::move(superseded),
    };
  }

  if (!lobby.in_game()) {
    spdlog::info(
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

  spdlog::info("{} reconnected to lobby '{}'", session->nick, lobby_it->first);

  Deliveries out;
  if (was_disconnected && !lobby.game().is_over()) {
    if (const auto *opponent = lobby.find_opponent(session.get())) {
      spdlog::info(
        "Notifying {} that {} is back in lobby '{}'",
        opponent->nick,
        session->nick,
        lobby_it->first
      );
      deliver_to(
        out,
        *opponent,
        proto::OpponentStatus{.state = proto::OpponentState::Back}
      );
    }
  }
  out.push_back(
    {.recipient = client, .message = lobby.resume_message(*session)}
  );

  return {
    .deliveries = std::move(out),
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
    spdlog::warn("{}: move rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end() || !lobby_it->second.in_game()) {
    spdlog::warn(
      "{}: move rejected in lobby '{}': no active game",
      session->nick,
      session->lobby
    );
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  const auto *sender = lobby.find(session.get());
  if (sender == nullptr || lobby.game().is_over()) {
    spdlog::warn(
      "{}: move rejected in lobby '{}': game is not running",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  if (sender->color != lobby.game().current_player()) {
    spdlog::warn(
      "{}: move rejected in lobby '{}': not their turn",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::NotYourTurn);
  }

  if (!lobby.game().submit(move)) {
    spdlog::warn(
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
    spdlog::info(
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
    spdlog::warn("{}: rematch rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    spdlog::warn(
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
    spdlog::warn(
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
    spdlog::warn(
      "{}: rematch vote failed in lobby '{}'", session->nick, lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  if (!lobby.all_voted_rematch()) {
    spdlog::info(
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
  spdlog::info("Rematch started in lobby '{}'", lobby_it->first);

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
    spdlog::warn("{}: forfeit rejected: no session", client->name());
    return reject(client, proto::RejectCode::BadState);
  }

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    spdlog::warn(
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
    spdlog::warn(
      "{}: forfeit rejected in lobby '{}': no active game",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  const auto *opponent = lobby.find_opponent(session.get());
  if (opponent == nullptr) {
    spdlog::warn(
      "{}: forfeit rejected in lobby '{}': no opponent",
      session->nick,
      lobby_it->first
    );
    return reject(client, proto::RejectCode::BadState);
  }

  lobby.game().set_result(win_result(opponent->color));
  spdlog::info(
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

Deliveries LobbyManager::handle_disconnect(
  const std::shared_ptr<Connection> &client, TimePoint now
) {
  const std::scoped_lock lock(mutex_);

  const auto session = registry_.session_of(*client);
  if (!session) {
    spdlog::debug("{}: disconnected without a session", client->name());
    return {};
  }

  registry_.detach_session(*client);

  if (!session->client || session->client.get() != client.get()) {
    spdlog::debug(
      "{}: stale connection for '{}' disconnected",
      client->name(),
      session->nick
    );
    return {};
  }

  session->client.reset();
  session->disconnected_since = now;
  spdlog::info(
    "{} disconnected; holding session for {}s",
    session->nick,
    RECONNECT_GRACE.count()
  );

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    spdlog::debug(
      "{}: lobby '{}' vanished during disconnect", session->nick, session->lobby
    );
    return {};
  }

  auto &lobby = lobby_it->second;
  if (!lobby.in_game() || lobby.game().is_over()) {
    spdlog::debug(
      "{}: disconnected outside an active game in lobby '{}'",
      session->nick,
      lobby_it->first
    );
    return {};
  }

  const auto *opponent = lobby.find_opponent(session.get());
  if (opponent == nullptr) {
    spdlog::debug(
      "{}: disconnected with no opponent in lobby '{}'",
      session->nick,
      lobby_it->first
    );
    return {};
  }

  spdlog::info(
    "Notifying {} that {} is away in lobby '{}'",
    opponent->nick,
    session->nick,
    lobby_it->first
  );

  Deliveries out;
  deliver_to(
    out, *opponent, proto::OpponentStatus{.state = proto::OpponentState::Away}
  );
  return out;
}

Deliveries LobbyManager::expire_disconnected(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Session>> expired;
  for (const auto &entry : lobbies_) {
    const auto collect =
      [&expired, now](const std::vector<std::shared_ptr<Session>> &sessions) {
        for (const auto &session : sessions) {
          if (
            session->disconnected_since &&
            now - *session->disconnected_since >= RECONNECT_GRACE
          ) {
            expired.push_back(session);
          }
        }
      };
    collect(entry.second.members());
    collect(entry.second.queue());
  }

  Deliveries out;
  for (const auto &session : expired) {
    const auto lobby_it = lobbies_.find(session->lobby);
    if (lobby_it == lobbies_.end()) {
      spdlog::debug(
        "Expired session '{}' has no lobby '{}'", session->nick, session->lobby
      );
      continue;
    }

    auto &lobby = lobby_it->second;
    if (lobby.find_queued(session.get()) != nullptr) {
      spdlog::info(
        "Session for '{}' expired in the queue of lobby '{}'",
        session->nick,
        lobby_it->first
      );
      lobby.dequeue(session.get());
      append(out, notify_queue_positions(lobby));
      continue;
    }

    if (lobby.find(session.get()) == nullptr) {
      spdlog::debug(
        "Expired session '{}' is no longer in lobby '{}'",
        session->nick,
        lobby_it->first
      );
      continue;
    }

    if (!lobby.in_game()) {
      spdlog::info(
        "Session for '{}' expired in waiting lobby '{}'",
        session->nick,
        lobby_it->first
      );
      append(out, remove_waiting(*session, lobby_it));
      continue;
    }

    spdlog::info("Session for '{}' expired; forfeiting", session->nick);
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

    // Full and in-progress lobbies stay listed so clients can queue for them.
    for (const auto &[name, lobby] : lobbies_) {
      entries.push_back(
        proto::LobbyEntry{
          .name = name,
          .occupants = lobby.size(),
        }
      );
    }
  }

  spdlog::debug(
    "{} requested lobby list: {} listed", client->name(), entries.size()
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
    spdlog::debug("{}: leave ignored without a session", client.name());
    return {};
  }

  registry_.detach_session(client);

  const auto lobby_it = lobbies_.find(session->lobby);
  if (lobby_it == lobbies_.end()) {
    spdlog::warn(
      "{}: leave from missing lobby '{}'", session->nick, session->lobby
    );
    return {};
  }

  auto &lobby = lobby_it->second;
  if (lobby.find_queued(session.get()) != nullptr) {
    spdlog::info(
      "{} left the queue in lobby '{}'", session->nick, lobby_it->first
    );
    lobby.dequeue(session.get());
    return notify_queue_positions(lobby);
  }

  if (lobby.find(session.get()) == nullptr) {
    return {};
  }

  if (!lobby.in_game()) {
    spdlog::info("{} left lobby '{}'", session->nick, lobby_it->first);
    return remove_waiting(*session, lobby_it);
  }

  if (!lobby.game().is_over()) {
    return abandon(*session, lobby_it);
  }

  // Leaving a finished game: the survivor returns to waiting for a new player.
  spdlog::info("{} left finished lobby '{}'", session->nick, lobby_it->first);
  lobby.remove(session.get());
  if (lobby.empty()) {
    return close_lobby(lobby_it);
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
    return close_lobby(lobby_it);
  }

  Deliveries out;
  if (was_over) {
    append(out, enter_waiting_or_queue(*opponent));
    return out;
  }

  lobby.game().set_result(win_result(opponent->color));
  spdlog::info(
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
  spdlog::info(
    "{} is waiting for an opponent in '{}'", session.nick, lobby_it->first
  );
  return fill_seats(lobby, lobby_it->first);
}

Deliveries LobbyManager::remove_waiting(
  const Session &session, LobbyMap::iterator lobby_it
) {
  auto &lobby = lobby_it->second;
  lobby.remove(&session);

  if (!lobby.empty()) {
    spdlog::debug(
      "Removed '{}' from waiting lobby '{}' with {} member(s) left",
      session.nick,
      lobby_it->first,
      lobby.size()
    );
    return {};
  }

  if (!lobby.queue_empty()) {
    return fill_seats(lobby, lobby_it->first);
  }

  spdlog::debug("Lobby '{}' is empty, removing it", lobby_it->first);
  lobbies_.erase(lobby_it);
  return {};
}

Deliveries LobbyManager::close_lobby(LobbyMap::iterator lobby_it) {
  auto &lobby = lobby_it->second;
  if (!lobby.queue_empty()) {
    spdlog::info("Lobby '{}' is empty; promoting the queue", lobby_it->first);
    lobby.reopen_for_waiting();
    return fill_seats(lobby, lobby_it->first);
  }

  for (const auto &member : lobby.members()) {
    if (member->client) {
      registry_.detach_session(*member->client);
    }
  }
  spdlog::info("Closing empty lobby '{}'", lobby_it->first);
  lobbies_.erase(lobby_it);
  return {};
}

Session *LobbyManager::find_session(std::string_view nick) {
  for (auto &entry : lobbies_) {
    if (const auto session = entry.second.find_any(nick)) {
      return session.get();
    }
  }
  return nullptr;
}

std::size_t LobbyManager::session_count() const {
  return std::ranges::fold_left(
    lobbies_, std::size_t{0}, [](std::size_t count, const auto &entry) {
      return count + entry.second.size() + entry.second.queue_size();
    }
  );
}

} // namespace server
