#pragma once

#include <cstddef>
#include <functional>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <mutex>
#include <proto/message.hpp>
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
// Each started lobby owns the authoritative game; moves are validated against
// it and relayed to both players.
class LobbyManager {
public:
  using GameFactory = std::function<hive::Game()>;

  static constexpr std::size_t MAX_PLAYERS = 2;

  explicit LobbyManager(GameFactory make_game = [] { return hive::Game{}; });

  void handle_login(
      const std::shared_ptr<Client> &client, const proto::Login &login
  );
  void handle_place(
      const std::shared_ptr<Client> &client, const proto::Place &place
  );
  void
  handle_move(const std::shared_ptr<Client> &client, const proto::Move &move);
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
    hive::Game game;
  };

  using LobbyMap = std::unordered_map<std::string, Lobby>;

  void play(
      const std::shared_ptr<Client> &client,
      const hive::Move &move,
      const proto::Message &echo
  );
  static Member *find_member(Lobby &lobby, const Client *client);
  void
  handle_leave_before_end(const Client &client, LobbyMap::iterator lobby_it);
  void close_lobby(LobbyMap::iterator lobby_it);

  static void
  reject(const std::shared_ptr<Client> &client, proto::RejectCode code);
  std::mutex mutex_;
  GameFactory make_game_;
  LobbyMap lobbies_;
  std::unordered_map<const Client *, std::string> membership_;
};

} // namespace server
