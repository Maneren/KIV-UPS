#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <net/error.hpp>
#include <net/socket.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <utils/functional.hpp>

namespace net {

TcpStream::TcpStream(Socket &&sock) : sock(std::move(sock)) {};

namespace {

template <typename F, std::ranges::input_range R>
  requires std::invocable<F, const SocketAddr &> &&
           std::convertible_to<
             std::invoke_result_t<F, const SocketAddr &>,
             error::result<TcpStream>>
error::result<TcpStream> connect_each(const R &addrs, F connect_one) {
  std::optional<error::IoError> last_error;

  for (const auto &addr : addrs) {
    auto stream = connect_one(addr);
    if (stream) {
      return stream;
    }
    last_error = std::move(stream).error();
  }

  if (last_error) {
    return std::unexpected(std::move(*last_error));
  }

  return std::unexpected(
    error::Simple{
      error::ErrorKind::InvalidInput, "could not connect to any address"
    }
  );
}

template <typename Span, typename Op>
error::result<void>
pump_all(Span buf, Op op, error::ErrorKind empty_kind, std::string_view msg) {
  size_t done = 0;
  while (done < buf.size()) {
    auto ret = op(buf.subspan(done));
    if (!ret) {
      return std::unexpected(std::move(ret).error());
    }
    if (*ret == 0) {
      return std::unexpected(error::Simple{empty_kind, msg});
    }
    done += *ret;
  }
  return {};
}

} // namespace

error::result<TcpStream> TcpStream::connect(const SocketAddr &addr) {
  return Socket::create(addr, SOCK_STREAM)
    .and_then([&](auto &&sock) {
      return sock.connect(addr).transform([&] { return std::move(sock); });
    })
    .transform(functional::Constructor<TcpStream>());
}

error::result<TcpStream> TcpStream::connect(std::span<const SocketAddr> addrs) {
  return connect_each(addrs, [](const auto &addr) {
    return TcpStream::connect(addr);
  });
}

error::result<TcpStream>
TcpStream::connect_host(const std::string &host, uint16_t port) {
  return SocketAddr::resolve(host, port).and_then([](const auto &addrs) {
    return TcpStream::connect(addrs);
  });
}

error::result<void> TcpStream::read_exact(std::span<std::byte> buf) const {
  return pump_all(
    buf,
    [this](auto chunk) { return read(chunk); },
    error::ErrorKind::UnexpectedEof,
    "eof while reading exact bytes"
  );
}

error::result<void> TcpStream::write_all(std::span<const std::byte> buf) const {
  return pump_all(
    buf,
    [this](auto chunk) { return write(chunk); },
    error::ErrorKind::WriteZero,
    "failed to write all bytes"
  );
}

error::result<void>
TcpStream::send_all(std::span<const std::byte> buf, int flags) const {
  return pump_all(
    buf,
    [this, flags](auto chunk) { return send(chunk, flags); },
    error::ErrorKind::WriteZero,
    "failed to send all bytes"
  );
}

error::result<SocketAddr> TcpStream::peer_addr() const {
  return sock.peer_addr();
}

error::result<void> TcpStream::shutdown(Shutdown how) const {
  return sock.shutdown(how);
}

error::result<void> TcpStream::set_nodelay(bool nodelay) const {
  return sock.set_nodelay(nodelay);
}

error::result<bool> TcpStream::nodelay() const { return sock.nodelay(); }

error::result<void> TcpStream::set_write_timeout(
  std::optional<std::chrono::microseconds> timeout
) const {
  return sock.set_write_timeout(timeout);
}

} // namespace net
