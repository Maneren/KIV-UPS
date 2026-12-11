#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/session.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace server {

// Direct-join lobby: the first player waits, the second starts the game.
class Lobby {
public:
  static constexpr std::size_t MAX_PLAYERS = 2;

  Lobby() = default;

  [[nodiscard]] bool in_game() const noexcept { return in_game_; }
  [[nodiscard]] bool is_full() const noexcept {
    return members_.size() >= MAX_PLAYERS;
  }
  [[nodiscard]] bool empty() const noexcept { return members_.empty(); }
  [[nodiscard]] std::size_t size() const noexcept { return members_.size(); }
  [[nodiscard]] const std::vector<std::shared_ptr<Session>> &
  members() const noexcept {
    return members_;
  }

  Session &add(std::shared_ptr<Session> session);
  Session *find(const Session *session);
  [[nodiscard]] const Session *find(const Session *session) const;
  [[nodiscard]] std::shared_ptr<Session> find(std::string_view nick);
  Session *find_opponent(const Session *session);
  [[nodiscard]] const Session *find_opponent(const Session *session) const;
  bool remove(const Session *session);

  bool vote_rematch(const Session *session);
  [[nodiscard]] bool all_voted_rematch() const noexcept;

  void start(hive::Game game);
  // Return the lobby to a joinable waiting state, keeping its members.
  void reopen_for_waiting();
  [[nodiscard]] hive::Game &game() noexcept { return game_; }
  [[nodiscard]] const hive::Game &game() const noexcept { return game_; }

  [[nodiscard]] Deliveries broadcast(const proto::Message &message) const;
  [[nodiscard]] proto::Message resume_message(const Session &session) const;

private:
  std::vector<std::shared_ptr<Session>> members_;
  bool in_game_ = false;
  hive::Game game_;
};

// A reconnect may supersede a live connection. Closing is deferred to the
// caller so the lobby lock is never held during transport I/O.
struct ReconnectOutcome {
  Deliveries deliveries;
  std::shared_ptr<Connection> superseded;
};

class LobbyManager {
public:
  using GameFactory = std::function<hive::Game()>;

  static constexpr auto RECONNECT_GRACE = std::chrono::seconds(30);

  explicit LobbyManager(GameFactory make_game = [] { return hive::Game{}; });

  void set_player_count_limit(std::size_t limit) {
    player_count_limit_ = limit;
  }
  void set_lobby_count_limit(std::size_t limit) { lobby_count_limit_ = limit; }

  [[nodiscard]] std::size_t player_count_limit() const noexcept {
    return player_count_limit_;
  }
  [[nodiscard]] std::size_t lobby_count_limit() const noexcept {
    return lobby_count_limit_;
  }

  [[nodiscard]] watchdog::ConnectionRegistry &registry() noexcept {
    return registry_;
  }
  [[nodiscard]] const watchdog::ConnectionRegistry &registry() const noexcept {
    return registry_;
  }

  Deliveries handle_login(
    const std::shared_ptr<Connection> &client, const proto::Login &login
  );
  ReconnectOutcome handle_reconnect(
    const std::shared_ptr<Connection> &client, const proto::Reconnect &reconnect
  );
  Deliveries handle_place(
    const std::shared_ptr<Connection> &client, const proto::Place &place
  );
  Deliveries handle_move(
    const std::shared_ptr<Connection> &client, const proto::Move &move
  );
  Deliveries handle_rematch(const std::shared_ptr<Connection> &client);
  Deliveries handle_forfeit(const std::shared_ptr<Connection> &client);
  Deliveries handle_leave(const std::shared_ptr<Connection> &client);
  void handle_disconnect(
    const std::shared_ptr<Connection> &client, TimePoint now = Clock::now()
  );
  Deliveries expire_disconnected(TimePoint now = Clock::now());
  Deliveries handle_list(const std::shared_ptr<Connection> &client);

private:
  using LobbyMap = std::unordered_map<std::string, Lobby>;

  Deliveries open_lobby(
    const std::shared_ptr<Connection> &client,
    const std::shared_ptr<Session> &session,
    const std::string &name
  );
  Deliveries join_lobby(Lobby &lobby, const std::shared_ptr<Session> &session);
  Deliveries play(
    const std::shared_ptr<Connection> &client,
    const hive::Move &move,
    const proto::Message &echo
  );
  Deliveries leave(const Connection &client);
  // Remove a departing player from an active game; the survivor wins by
  // disconnect and stays in the lobby's game-over state.
  Deliveries abandon(const Session &session, LobbyMap::iterator lobby_it);
  // Reopen the lobby and report the waiting status, ready for the future queue.
  Deliveries enter_waiting_or_queue(const Session &session);
  void remove_waiting(const Session &session, LobbyMap::iterator lobby_it);
  void close_lobby(LobbyMap::iterator lobby_it);
  [[nodiscard]] Session *find_session(std::string_view nick);
  [[nodiscard]] std::size_t session_count() const;

  std::mutex mutex_;
  GameFactory make_game_;
  watchdog::ConnectionRegistry registry_;
  LobbyMap lobbies_;

  std::size_t player_count_limit_ = std::numeric_limits<std::size_t>::max();
  std::size_t lobby_count_limit_ = proto::MAX_LOBBY_COUNT;
};

} // namespace server
