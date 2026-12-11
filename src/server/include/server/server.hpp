#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <server/connection.hpp>
#include <server/lobby.hpp>
#include <stop_token>
#include <thread>
#include <vector>

namespace server {

class Server {
public:
  explicit Server(net::TcpListener listener);
  ~Server();

  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;
  Server(Server &&) = delete;
  Server &operator=(Server &&) = delete;

  void run();

  LobbyManager &lobbies() { return lobbies_; }
  const LobbyManager &lobbies() const { return lobbies_; }

private:
  struct Worker {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> done;
  };

  void accept_loop();
  void watchdog(const std::stop_token &stop);
  void handle_client(net::TcpStream stream, const net::SocketAddr &address);
  void serve(const std::shared_ptr<Connection> &connection);
  void reap_workers();

  net::TcpListener listener_;
  LobbyManager lobbies_;
  std::mutex workers_mutex_;
  std::vector<Worker> workers_;
};

} // namespace server
