#include <server/socket_connection.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <istream>
#include <mutex>
#include <net/error.hpp>
#include <net/stream.hpp>
#include <server/connection.hpp>
#include <server/log.hpp>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace server {

constexpr std::size_t READ_BUFFER = 512;

SocketConnection::SocketConnection(
  net::TcpStream stream, const net::SocketAddr &address
)
    : stream_(std::move(stream)), stream_view_(stream_),
      name_(std::format("{}", address)) {}

std::string_view SocketConnection::name() const { return name_; }

net::error::result<void> SocketConnection::send(std::string_view frame) {
  const std::scoped_lock lock(write_mutex_);
  const std::span<const char> chars(frame.data(), frame.size());
  return stream_.write_all(std::as_bytes(chars));
}

ReadResult SocketConnection::read_frame(std::size_t max_size) {
  std::string line;
  line.reserve(std::min(max_size + 1, READ_BUFFER));
  bool too_long = false;

  while (true) {
    const auto ch = stream_view_.get();
    if (ch == std::char_traits<char>::eof()) {
      if (line.empty() && !too_long) {
        return Closed{};
      }
      break;
    }
    if (ch == '\n') {
      break;
    }
    if (line.size() < max_size) {
      line.push_back(static_cast<char>(ch));
    } else {
      too_long = true;
    }
  }

  if (too_long) {
    return TooLong{};
  }
  return line;
}

void SocketConnection::close() {
  const auto result = stream_.shutdown(net::Shutdown::Both);
  if (!result) {
    log::debug("Failed to close {}: {}", name(), result.error());
  }
}

} // namespace server
