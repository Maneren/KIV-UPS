#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>
#include <server/error_tracker.hpp>
#include <server/heartbeat.hpp>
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

private:
  struct Worker {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> done;
  };

  void accept_loop();
  void watchdog(const std::stop_token &stop);
  void handle_client(net::TcpStream stream, const net::SocketAddr &address);
  void serve(const std::shared_ptr<Client> &client, net::TcpStream &stream);
  void reap_workers();

  net::TcpListener listener_;
  LobbyManager lobbies_;
  watchdog::AckTracker acks_;
  watchdog::ErrorTracker errors_;
  watchdog::Heartbeat heartbeat_;
  std::mutex workers_mutex_;
  std::vector<Worker> workers_;
};

} // namespace server
