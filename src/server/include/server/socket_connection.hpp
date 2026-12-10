#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <generator>
#include <mutex>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <server/connection.hpp>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>

namespace server {

class SocketConnection final : public Connection {
public:
  SocketConnection(net::TcpStream stream, const net::SocketAddr &address);
  ~SocketConnection() override;

  SocketConnection(const SocketConnection &) = delete;
  SocketConnection &operator=(const SocketConnection &) = delete;
  SocketConnection(SocketConnection &&) = delete;
  SocketConnection &operator=(SocketConnection &&) = delete;

  [[nodiscard]] std::string_view name() const override;
  std::generator<IncomingFrame> frames(std::size_t max_size) override;
  net::error::result<void> send(std::string_view frame) override;
  void close() override;

private:
  void writer_loop(const std::stop_token &stop);

  net::TcpStream stream_;
  net::TcpIostream stream_view_;
  std::string name_;

  std::mutex outbox_mutex_;
  std::condition_variable_any outbox_cv_;
  std::deque<std::string> outbox_;
  std::size_t outbox_bytes_ = 0;
  bool closed_ = false;
  std::jthread writer_;
};

} // namespace server
