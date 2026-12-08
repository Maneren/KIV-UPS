#include <format>
#include <mutex>
#include <net/error.hpp>
#include <net/stream.hpp>
#include <ranges>
#include <server/connection.hpp>
#include <server/log.hpp>
#include <server/socket_connection.hpp>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace server {

SocketConnection::SocketConnection(
  net::TcpStream stream, const net::SocketAddr &address
)
    : stream_(std::move(stream)), stream_view_(stream_),
      name_(std::format("{}", address)) {}

std::string_view SocketConnection::name() const { return name_; }

std::generator<IncomingFrame> SocketConnection::frames(std::size_t max_size) {
  std::string line;
  line.reserve(max_size);

  for (const auto line_rng : stream_view_ | std::views::lazy_split('\n')) {
    // assign_range would work too, but it doesn't reuse the allocation of
    // `line` due to exception safety guarantees
    line.clear();
    // Take one extra byte so a frame exactly `max_size` long is accepted while
    // anything longer is detected and rejected.
    line.append_range(line_rng | std::views::take(max_size + 1));

    if (line.empty()) {
      co_yield std::unexpected(InvalidFrame::Empty);
    } else if (line.size() > max_size) {
      co_yield std::unexpected(InvalidFrame::TooLong);
    } else {
      co_yield line;
    }
  }
}

net::error::result<void> SocketConnection::send(std::string_view frame) {
  const std::scoped_lock lock(write_mutex_);
  const std::span<const char> chars(frame.data(), frame.size());
  return stream_.write_all(std::as_bytes(chars));
}

void SocketConnection::close() {
  const auto result = stream_.shutdown(net::Shutdown::Both);
  if (!result) {
    log::debug("Failed to close {}: {}", name(), result.error());
  }
}

} // namespace server
