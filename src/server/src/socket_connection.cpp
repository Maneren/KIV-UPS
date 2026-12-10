#include <chrono>
#include <cstddef>
#include <cstdio>
#include <expected>
#include <format>
#include <generator>
#include <mutex>
#include <net/error.hpp>
#include <net/socket.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <ranges>
#include <server/connection.hpp>
#include <server/log.hpp>
#include <server/socket_connection.hpp>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

namespace server {
namespace {

// Bounds memory held for a peer that is not draining its socket. Once the
// outbox is full, send() fails and delivery closes the connection.
constexpr std::size_t MAX_OUTBOX_BYTES = 1UZ << 20U;

// A peer that never reads would otherwise pin a writer thread in write()
// forever. Combined with the bounded outbox this bounds that stall.
constexpr auto WRITE_TIMEOUT = std::chrono::seconds(5);

} // namespace

SocketConnection::SocketConnection(
  net::TcpStream stream, const net::SocketAddr &address
)
    : stream_(std::move(stream)), stream_view_(stream_),
      name_(std::format("{}", address)) {
  if (const auto set = stream_.set_write_timeout(WRITE_TIMEOUT); !set) {
    log::warn("Failed to set write timeout for {}: {}", name_, set.error());
  }
  writer_ = std::jthread([this](const std::stop_token &stop) {
    writer_loop(stop);
  });
}

SocketConnection::~SocketConnection() {
  try {
    close();
  } catch (...) {
    std::fputs("failed to close connection\n", stderr);
  }
  writer_.request_stop();
  outbox_cv_.notify_all();
}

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
  {
    const std::scoped_lock lock(outbox_mutex_);
    if (closed_) {
      return std::unexpected(
        net::error::Simple{
          net::error::ErrorKind::NotConnected, "connection is closed"
        }
      );
    }
    if (outbox_bytes_ + frame.size() > MAX_OUTBOX_BYTES) {
      return std::unexpected(
        net::error::Simple{
          net::error::ErrorKind::WouldBlock, "send queue is full"
        }
      );
    }
    outbox_bytes_ += frame.size();
    outbox_.emplace_back(frame);
  }
  outbox_cv_.notify_one();
  return {};
}

void SocketConnection::close() {
  {
    const std::scoped_lock lock(outbox_mutex_);
    if (closed_) {
      return;
    }
    closed_ = true;
  }
  outbox_cv_.notify_all();

  const auto result = stream_.shutdown(net::Shutdown::Both);
  if (!result) {
    log::debug("Failed to close {}: {}", name_, result.error());
  }
}

void SocketConnection::writer_loop(const std::stop_token &stop) {
  while (true) {
    std::string frame;
    {
      std::unique_lock lock(outbox_mutex_);
      outbox_cv_.wait(lock, stop, [this] {
        return closed_ || !outbox_.empty();
      });

      if (closed_ || stop.stop_requested()) {
        return;
      }

      frame = std::move(outbox_.front());
      outbox_.pop_front();
      outbox_bytes_ -= frame.size();
      lock.unlock();
    }

    const std::span<const char> chars(frame.data(), frame.size());
    const auto sent = stream_.send_all(std::as_bytes(chars), MSG_NOSIGNAL);

    if (!sent) {
      log::warn("Failed to send to {}: {}", name_, sent.error());
      close();
      return;
    }
  }
}

} // namespace server
