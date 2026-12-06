#pragma once

#include <cstddef>
#include <generator>
#include <mutex>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <server/connection.hpp>
#include <string>
#include <string_view>

namespace server {

class SocketConnection : public Connection {
public:
  SocketConnection(net::TcpStream stream, const net::SocketAddr &address);

  [[nodiscard]] std::string_view name() const override;
  std::generator<IncomingFrame> frames(std::size_t max_size) override;
  net::error::result<void> send(std::string_view frame) override;
  void close() override;

private:
  net::TcpStream stream_;
  net::TcpIostream stream_view_;
  std::string name_;
  std::mutex write_mutex_;
};

} // namespace server
