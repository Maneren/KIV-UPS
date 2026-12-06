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
#include <server/client.hpp>
#include <server/clock.hpp>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace server {

// A reconnect may supersede a live connection. Closing is deferred to the
// caller so the lobby lock is never held during transport I/O.
struct ReconnectOutcome {
  Deliveries deliveries;
  std::shared_ptr<Client> superseded;
};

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
  ReconnectOutcome handle_reconnect(
      const std::shared_ptr<Client> &client, const proto::Reconnect &reconnect
  );
  Deliveries handle_place(
      const std::shared_ptr<Client> &client, const proto::Place &place
  );
  Deliveries
  handle_move(const std::shared_ptr<Client> &client, const proto::Move &move);
  Deliveries handle_leave(const std::shared_ptr<Client> &client);
  Deliveries handle_disconnect(
      const std::shared_ptr<Client> &client, TimePoint now = Clock::now()
  );
  Deliveries expire_disconnected(TimePoint now = Clock::now());
  Deliveries handle_list(const std::shared_ptr<Client> &client);

private:
  struct Connected {
    std::shared_ptr<Client> client;
  };

  struct Disconnected {
    TimePoint since;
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
