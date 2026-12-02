#pragma once

#include <cstddef>
#include <functional>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <mutex>
#include <optional>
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

  [[nodiscard]] virtual std::string name() const = 0;
  virtual void send(const proto::Message &message) = 0;
};

struct Delivery {
  std::shared_ptr<Client> recipient;
  proto::Message message;
};

using Deliveries = std::vector<Delivery>;

// Direct-join lobbies: the first player waits, the second starts the game.
class LobbyManager {
public:
  using GameFactory = std::function<hive::Game()>;

  static constexpr std::size_t MAX_PLAYERS = 2;

  explicit LobbyManager(GameFactory make_game = [] { return hive::Game{}; });

  Deliveries handle_login(
      const std::shared_ptr<Client> &client, const proto::Login &login
  );
  Deliveries handle_place(
      const std::shared_ptr<Client> &client, const proto::Place &place
  );
  Deliveries
  handle_move(const std::shared_ptr<Client> &client, const proto::Move &move);
  Deliveries handle_leave(const std::shared_ptr<Client> &client);
  Deliveries handle_disconnect(const std::shared_ptr<Client> &client);
  Deliveries handle_list(const std::shared_ptr<Client> &client);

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

  Deliveries play(
      const std::shared_ptr<Client> &client,
      const hive::Move &move,
      const proto::Message &echo
  );
  std::optional<Deliveries> detach(const Client &client);
  Deliveries forfeit(const Client &client, LobbyMap::iterator lobby_it);
  static Member *find_member(Lobby &lobby, const Client *client);
  void close_lobby(LobbyMap::iterator lobby_it);

  std::mutex mutex_;
  GameFactory make_game_;
  LobbyMap lobbies_;
  std::unordered_map<const Client *, std::string> membership_;
};

} // namespace server
