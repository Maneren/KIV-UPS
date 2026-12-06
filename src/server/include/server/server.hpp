#pragma once

#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>
#include <server/error_tracker.hpp>
#include <server/heartbeat.hpp>
#include <server/lobby.hpp>
#include <threadpool/threadpool.hpp>

namespace server {

class Server {
public:
  explicit Server(net::TcpListener listener);

  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;
  Server(Server &&) = delete;
  Server &operator=(Server &&) = delete;
  ~Server() = default;

  void run();

private:
  void handle_client(net::TcpStream stream, const net::SocketAddr &address);
  void serve(const std::shared_ptr<Client> &client, net::TcpStream &stream);

  net::TcpListener listener_;
  LobbyManager lobbies_;
  watchdog::AckTracker acks_;
  watchdog::ErrorTracker errors_;
  watchdog::Heartbeat heartbeat_;
  // Declared last so its destructor joins the workers before the lobby state
  // is destroyed.
  threadpool::Threadpool pool_;
};

} // namespace server
