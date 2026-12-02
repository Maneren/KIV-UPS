#include <server/lobby.hpp>

#include <algorithm>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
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

Deliveries LobbyManager::handle_login(
    const std::shared_ptr<Client> &client, const proto::Login &login
) {
  const std::scoped_lock lock(mutex_);

  if (membership_.contains(client.get())) {
    return reject(client, proto::RejectCode::BadState);
  }

  const auto existing = lobbies_.find(login.lobby);

  if (existing == lobbies_.end()) {
    auto &lobby = lobbies_.try_emplace(login.lobby).first->second;
    lobby.name = login.lobby;
    lobby.members.emplace_back(client, login.nick, hive::Player::White);
    membership_.emplace(client.get(), login.lobby);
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

  if (lobby.in_game || lobby.members.size() >= MAX_PLAYERS) {
    return reject(client, proto::RejectCode::BadState);
  }

  lobby.members.emplace_back(client, login.nick, hive::Player::Black);
  membership_.emplace(client.get(), login.lobby);
  lobby.in_game = true;
  lobby.game = make_game_();

  const auto &host = lobby.members.at(0);
  const auto &guest = lobby.members.at(1);
  log::info(
      "Game started in lobby '{}': {} (white) vs {} (black)",
      lobby.name,
      host.nick,
      guest.nick
  );

  return {
      {
          .recipient = host.client,
          .message =
              proto::GameStart{.color = host.color, .opponent = guest.nick},
      },
      {
          .recipient = guest.client,
          .message =
              proto::GameStart{.color = guest.color, .opponent = host.nick},
      },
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

  const auto membership = membership_.find(client.get());
  const auto lobby_it = membership == membership_.end()
                            ? lobbies_.end()
                            : lobbies_.find(membership->second);
  if (lobby_it == lobbies_.end() || !lobby_it->second.in_game) {
    return reject(client, proto::RejectCode::BadState);
  }

  auto &lobby = lobby_it->second;
  const auto *sender = find_member(lobby, client.get());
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
    const bool is_sender = member.client.get() == client.get();
    out.push_back({
        .recipient = member.client,
        .message = is_sender ? proto::Message{proto::Ack{}} : echo,
    });
  }

  if (const auto winner = lobby.game.winner()) {
    log::info(
        "Game in lobby '{}' over: {} wins by surround", lobby.name, *winner
    );
    for (const auto &member : lobby.members) {
      out.push_back({
          .recipient = member.client,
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
LobbyManager::find_member(Lobby &lobby, const Client *client) {
  const auto found =
      std::ranges::find_if(lobby.members, [client](const Member &member) {
        return member.client.get() == client;
      });
  return found == lobby.members.end() ? nullptr : &*found;
}

void LobbyManager::close_lobby(LobbyMap::iterator lobby_it) {
  for (const auto &member : lobby_it->second.members) {
    membership_.erase(member.client.get());
  }
  lobbies_.erase(lobby_it);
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
      {.recipient = client,
       .message = proto::LobbyList{.entries = std::move(entries)}}
  };
}

Deliveries
LobbyManager::forfeit(const Client &client, LobbyMap::iterator lobby_it) {
  const auto &lobby = lobby_it->second;
  const auto opponent =
      std::ranges::find_if(lobby.members, [&client](auto &entry) {
        return entry.client.get() != &client;
      });

  Deliveries out;
  if (!lobby.game.is_over() && opponent != lobby.members.end()) {
    log::info(
        "Game in lobby '{}' forfeited: {} wins", lobby.name, opponent->nick
    );
    out.push_back({
        .recipient = opponent->client,
        .message = proto::GameOver{
            .winner = opponent->color,
            .reason = proto::EndReason::Forfeit,
        },
    });
  }

  close_lobby(lobby_it);
  return out;
}

// Removes the client from its lobby, returning the messages for the others.
// Yields nullopt if the client is not in any lobby.
std::optional<Deliveries> LobbyManager::detach(const Client &client) {
  const auto member = membership_.find(&client);
  if (member == membership_.end()) {
    return std::nullopt;
  }

  const auto lobby_it = lobbies_.find(member->second);
  membership_.erase(member);

  if (lobby_it == lobbies_.end()) {
    return Deliveries{};
  }

  auto &lobby = lobby_it->second;
  const auto pos = std::ranges::find_if(lobby.members, [&client](auto &entry) {
    return entry.client.get() == &client;
  });
  if (pos == lobby.members.end()) {
    return Deliveries{};
  }

  if (lobby.in_game) {
    return forfeit(client, lobby_it);
  }

  log::info("{} left lobby '{}'", pos->nick, lobby.name);
  lobby.members.erase(pos);
  if (lobby.members.empty()) {
    log::debug("Lobby '{}' is empty, removing it", lobby.name);
    lobbies_.erase(lobby_it);
  }
  return Deliveries{};
}

Deliveries LobbyManager::handle_leave(const std::shared_ptr<Client> &client) {
  const std::scoped_lock lock(mutex_);

  auto out = detach(*client);
  if (!out) {
    return reject(client, proto::RejectCode::BadState);
  }

  out->push_back({.recipient = client, .message = proto::Ack{}});
  return std::move(*out);
}

Deliveries
LobbyManager::handle_disconnect(const std::shared_ptr<Client> &client) {
  const std::scoped_lock lock(mutex_);
  return detach(*client).value_or(Deliveries{});
}

} // namespace server
