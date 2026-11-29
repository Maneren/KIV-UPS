#pragma once

#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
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

  net::TcpListener listener_;
  LobbyManager lobbies_;
  // Declared last so its destructor joins the workers before the lobby state
  // is destroyed.
  threadpool::Threadpool pool_;
};

} // namespace server
