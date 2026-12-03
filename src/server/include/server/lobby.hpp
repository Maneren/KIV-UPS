#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <server/watchdog.hpp>
#include <string>
#include <unordered_map>
#include <variant>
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
  // Request that the transport stop; used when a reconnect supersedes it.
  virtual void close() {}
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
  static constexpr auto RECONNECT_GRACE = std::chrono::seconds(30);

  explicit LobbyManager(GameFactory make_game = [] { return hive::Game{}; });

  Deliveries handle_login(
      const std::shared_ptr<Client> &client, const proto::Login &login
  );
  Deliveries handle_reconnect(
      const std::shared_ptr<Client> &client, const proto::Reconnect &reconnect
  );
  Deliveries handle_place(
      const std::shared_ptr<Client> &client, const proto::Place &place
  );
  Deliveries
  handle_move(const std::shared_ptr<Client> &client, const proto::Move &move);
  Deliveries handle_leave(const std::shared_ptr<Client> &client);
  Deliveries handle_disconnect(
      const std::shared_ptr<Client> &client,
      watchdog::TimePoint now = watchdog::Clock::now()
  );
  Deliveries
  expire_disconnected(watchdog::TimePoint now = watchdog::Clock::now());
  Deliveries handle_list(const std::shared_ptr<Client> &client);

private:
  struct Connected {
    std::shared_ptr<Client> client;
  };

  struct Disconnected {
    watchdog::TimePoint since;
  };

  using Presence = std::variant<Connected, Disconnected>;

  struct Session {
    std::string nick;
    std::string lobby;
    Presence presence;
  };

  struct Member {
    std::shared_ptr<Session> session;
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
  std::optional<Deliveries> leave(const Client &client);
  Deliveries forfeit(const Session &session, LobbyMap::iterator lobby_it);
  static Member *find_member(Lobby &lobby, const Session *session);
  static std::shared_ptr<Client> connection_of(const Session &session);
  static proto::Message
  resume_message(const Session &session, const Lobby &lobby);
  void close_lobby(LobbyMap::iterator lobby_it);

  std::mutex mutex_;
  GameFactory make_game_;
  LobbyMap lobbies_;
  std::unordered_map<std::string, std::shared_ptr<Session>> sessions_;
  std::unordered_map<const Client *, std::shared_ptr<Session>> connections_;
};

} // namespace server
