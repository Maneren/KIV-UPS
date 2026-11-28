#include <server/lobby.h>

#include <algorithm>
#include <hive/types.h>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.h>
#include <utility>
#include <vector>

namespace server {

void LobbyManager::handle_login(
    const std::shared_ptr<Client> &client, const proto::Login &login
) {
  const std::scoped_lock lock(mutex_);

  if (membership_.contains(client.get())) {
    reject(client, proto::RejectCode::BadState);
    return;
  }

  const auto existing = lobbies_.find(login.lobby);

  if (existing == lobbies_.end()) {
    auto &lobby = lobbies_.try_emplace(login.lobby).first->second;
    lobby.name = login.lobby;
    lobby.members.push_back(
        Member{
            .client = client,
            .nick = login.nick,
            .color = hive::Player::White,
        }
    );
    membership_.emplace(client.get(), login.lobby);

    client->send(
        proto::Message{proto::LobbyStatus{
            .state = proto::LobbyState::Waiting,
            .position = std::nullopt,
        }}
    );
    return;
  }

  auto &lobby = existing->second;

  if (lobby.in_game || lobby.members.size() >= MAX_PLAYERS) {
    reject(client, proto::RejectCode::BadState);
    return;
  }

  lobby.members.push_back(
      Member{
          .client = client,
          .nick = login.nick,
          .color = hive::Player::Black,
      }
  );
  membership_.emplace(client.get(), login.lobby);
  lobby.in_game = true;

  const auto &host = lobby.members.at(0);
  const auto &guest = lobby.members.at(1);

  host.client->send(
      proto::Message{
          proto::GameStart{.color = host.color, .opponent = guest.nick}
      }
  );
  guest.client->send(
      proto::Message{
          proto::GameStart{.color = guest.color, .opponent = host.nick}
      }
  );
}

void LobbyManager::handle_list(const std::shared_ptr<Client> &client) {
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

  std::ranges::sort(entries, {}, &proto::LobbyEntry::name);
  client->send(proto::Message{proto::LobbyList{.entries = std::move(entries)}});
}

void LobbyManager::handle_leave(Client &client) {
  const std::scoped_lock lock(mutex_);

  const auto member = membership_.find(&client);
  if (member == membership_.end()) {
    return;
  }

  const auto lobby_it = lobbies_.find(member->second);
  membership_.erase(member);

  if (lobby_it == lobbies_.end()) {
    return;
  }

  auto &lobby = lobby_it->second;
  const auto pos = std::ranges::find_if(lobby.members, [&client](auto &entry) {
    return entry.client.get() == &client;
  });
  if (pos == lobby.members.end()) {
    return;
  }

  if (lobby.in_game) {
    const auto opponent =
        std::ranges::find_if(lobby.members, [&client](auto &entry) {
          return entry.client.get() != &client;
        });

    if (opponent != lobby.members.end()) {
      opponent->client->send(
          proto::Message{proto::GameOver{
              .winner = opponent->color,
              .reason = proto::EndReason::Forfeit,
          }}
      );
    }

    lobbies_.erase(lobby_it);
    return;
  }

  lobby.members.erase(pos);
  if (lobby.members.empty()) {
    lobbies_.erase(lobby_it);
  }
}

void LobbyManager::reject(
    const std::shared_ptr<Client> &client, proto::RejectCode code
) {
  client->send(proto::Message{proto::Reject{.code = code}});
}

} // namespace server
