#include <cerrno>
#include <chrono>
#include <cstdint>
#include <expected>
#include <net/error.hpp>
#include <net/file_descriptor.hpp>
#include <net/socket.hpp>
#include <net/socket_addr.hpp>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <optional>
#include <sys/socket.h>
#include <sys/time.h>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <utils/functional.hpp>

namespace net {

namespace {

template <typename F>
  requires std::is_integral_v<std::invoke_result_t<F>>
auto retry_on_eintr(F &&fn) -> error::result<std::invoke_result_t<F>> {
  while (true) {
    if (const auto ret = fn(); ret >= 0) {
      return static_cast<std::make_unsigned_t<std::invoke_result_t<F>>>(ret);
    }
    if (errno == EINTR) {
      continue;
    }
    return std::unexpected(error::Os{});
  }
}

} // namespace

Socket::Socket(FileDescriptor &&fd) : fd(std::move(fd)) {}

Socket::Socket(Socket &&other) noexcept : fd(std::move(other.fd)) {}

Socket &Socket::operator=(Socket &&other) noexcept {
  fd = std::move(other.fd);
  return *this;
}

error::result<Socket> Socket::create(int family, int type) {
  const int fd = socket(family, type | SOCK_CLOEXEC, 0);

  return error::from_os(fd).transform([](int raw) {
    return Socket(FileDescriptor(raw));
  });
}

error::result<Socket> Socket::create(const SocketAddr &addr, int type) {
  return create(addr.family(), type);
}

error::result<void> Socket::bind_to(const SocketAddr &addr) const {
  const auto [sockaddr, len] = addr.to_sockaddr();

  return error::from_os(bind(raw_fd(), &sockaddr.sa, len))
    .transform(functional::drop);
}

error::result<Socket>
Socket::accept(sockaddr_union &sockaddr, socklen_t &len, int flags) const {
  return retry_on_eintr(
           [&] {
             return accept4(raw_fd(), &sockaddr.sa, &len, flags | SOCK_CLOEXEC);
           }
  ).transform([](int raw) { return Socket(FileDescriptor(raw)); });
}

error::result<void> Socket::connect(const SocketAddr &addr) const {
  const auto [storage, len] = addr.to_sockaddr();

  while (true) {
    const auto result = ::connect(raw_fd(), &storage.sa, len);

    if (result != -1 || errno == EISCONN) {
      return {};
    }

    if (errno == EINTR) {
      continue;
    }

    return std::unexpected(error::Os{errno});
  }
}

error::result<size_t> Socket::read(void *buf, const size_t len) const {
  return retry_on_eintr([&] { return ::read(raw_fd(), buf, len); });
}

error::result<size_t> Socket::write(const void *buf, const size_t len) const {
  return retry_on_eintr([&] { return ::write(raw_fd(), buf, len); });
}

error::result<size_t>
Socket::send(const void *buf, const size_t len, int flags) const {
  return retry_on_eintr([&] { return ::send(raw_fd(), buf, len, flags); });
}

namespace {

error::result<SocketAddr>
addr_from_fd(int fd, int (*getter)(int, sockaddr *, socklen_t *)) {
  sockaddr_union storage{};
  auto len = sockaddr_union::SIZE;
  if (getter(fd, &storage.sa, &len) == -1) {
    return std::unexpected(error::Os{errno});
  }
  return SocketAddr::from_sockaddr(storage, len);
}

} // namespace

error::result<SocketAddr> Socket::local_addr() const {
  return addr_from_fd(raw_fd(), ::getsockname);
}

error::result<SocketAddr> Socket::peer_addr() const {
  return addr_from_fd(raw_fd(), ::getpeername);
}

error::result<void> Socket::shutdown(Shutdown how) const {
  int flag = 0;
  switch (how) {
  case Shutdown::Read:
    flag = SHUT_RD;
    break;
  case Shutdown::Write:
    flag = SHUT_WR;
    break;
  case Shutdown::Both:
    flag = SHUT_RDWR;
    break;
  default:
    std::unreachable();
  }
  return error::from_os(::shutdown(raw_fd(), flag)).transform(functional::drop);
}

error::result<void> Socket::set_reuseaddr(bool reuse) const {
  const int opt = reuse ? 1 : 0;
  return setopt(SOL_SOCKET, SO_REUSEADDR, opt);
}

error::result<void> Socket::set_nodelay(bool nodelay) const {
  const int opt = nodelay ? 1 : 0;
  return setopt(IPPROTO_TCP, TCP_NODELAY, opt);
}

error::result<bool> Socket::nodelay() const {
  return getopt<int>(IPPROTO_TCP, TCP_NODELAY).transform([](int opt) {
    return opt != 0;
  });
}

namespace {

error::result<void> set_socket_timeout(
  const Socket &sock,
  int optname,
  std::optional<std::chrono::microseconds> timeout
) {
  struct timeval tv{};
  if (timeout) {
    if (timeout->count() < 0) {
      return std::unexpected(
        error::Simple{
          error::ErrorKind::InvalidInput, "Timeout must be non-negative"
        }
      );
    }
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(
      *timeout
    );
    const auto usecs = std::chrono::duration_cast<std::chrono::microseconds>(
      *timeout - secs
    );
    tv.tv_sec = secs.count();
    tv.tv_usec = usecs.count();
  }
  return sock.setopt(SOL_SOCKET, optname, tv);
}

} // namespace

error::result<void> Socket::set_write_timeout(
  std::optional<std::chrono::microseconds> timeout
) const {
  return set_socket_timeout(*this, SO_SNDTIMEO, timeout);
}

} // namespace net
