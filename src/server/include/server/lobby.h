#pragma once

#include <cstddef>
#include <hive/types.h>
#include <memory>
#include <mutex>
#include <proto/message.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace server {

// A connected player, abstracted so lobby logic can be tested without sockets.
class Client {
public:
  Client() = default;
  Client(const Client &) = delete;
  Client &operator=(const Client &) = delete;
  Client(Client &&) = delete;
  Client &operator=(Client &&) = delete;
  virtual ~Client() = default;

  virtual void send(const proto::Message &message) = 0;
};

// Direct-join lobbies: the first player waits, the second starts the game.
//
// Listings only include lobbies that are still accepting players. Once a lobby
// has two players it is closed, so further logins are rejected with BAD_STATE.
class LobbyManager {
public:
  static constexpr std::size_t MAX_PLAYERS = 2;

  void handle_login(
      const std::shared_ptr<Client> &client, const proto::Login &login
  );
  void handle_leave(Client &client);
  void handle_list(const std::shared_ptr<Client> &client);

private:
  struct Member {
    std::shared_ptr<Client> client;
    std::string nick;
    hive::Player color;
  };

  struct Lobby {
    std::string name;
    std::vector<Member> members;
    bool in_game = false;
  };

  static void
  reject(const std::shared_ptr<Client> &client, proto::RejectCode code);
  std::mutex mutex_;
  std::unordered_map<std::string, Lobby> lobbies_;
  std::unordered_map<const Client *, std::string> membership_;
};

} // namespace server
