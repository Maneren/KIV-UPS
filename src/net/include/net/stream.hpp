#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <net/error.hpp>
#include <net/socket.hpp>
#include <net/socket_addr.hpp>
#include <optional>
#include <span>
#include <string>
#include <type_traits>

namespace net {

class TcpStream {
  Socket sock;

public:
  explicit TcpStream(Socket &&sock);

  ~TcpStream() = default;

  TcpStream(const TcpStream &) = delete;
  TcpStream(TcpStream &&other) noexcept = default;
  TcpStream &operator=(const TcpStream &) = delete;
  TcpStream &operator=(TcpStream &&other) noexcept = default;

  static error::result<TcpStream> connect(const SocketAddr &addr);
  static error::result<TcpStream> connect(std::span<const SocketAddr> addrs);

  static error::result<TcpStream>
  connect_host(const std::string &host, uint16_t port);

  template <typename T, size_t Extent>
    requires std::is_trivially_copyable_v<T>
  [[nodiscard]] error::result<size_t> read(std::span<T, Extent> buf) const {
    const auto byte_buf = std::as_writable_bytes(buf);
    return sock.read(byte_buf.data(), byte_buf.size());
  };
  template <typename T, size_t Extent>
    requires std::is_trivially_copyable_v<std::remove_const_t<T>>
  [[nodiscard]] error::result<size_t> write(std::span<T, Extent> buf) const {
    const auto byte_buf = std::as_bytes(buf);
    return sock.write(byte_buf.data(), byte_buf.size());
  };

  template <typename T, size_t Extent>
    requires std::is_trivially_copyable_v<std::remove_const_t<T>>
  [[nodiscard]] error::result<size_t>
  send(std::span<T, Extent> buf, int flags = 0) const {
    const auto byte_buf = std::as_bytes(buf);
    return sock.send(byte_buf.data(), byte_buf.size(), flags);
  };

  [[nodiscard]] error::result<void> read_exact(std::span<std::byte> buf) const;
  [[nodiscard]] error::result<void>
  write_all(std::span<const std::byte> buf) const;
  [[nodiscard]] error::result<void>
  send_all(std::span<const std::byte> buf, int flags = 0) const;

  [[nodiscard]] error::result<SocketAddr> peer_addr() const;
  [[nodiscard]] error::result<void> shutdown(Shutdown how) const;
  [[nodiscard]] error::result<void> set_nodelay(bool nodelay) const;
  [[nodiscard]] error::result<bool> nodelay() const;
  [[nodiscard]] error::result<void>
  set_write_timeout(std::optional<std::chrono::microseconds> timeout) const;

  [[nodiscard]] const Socket &socket() const noexcept { return sock; }
};

} // namespace net
