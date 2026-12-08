#pragma once

#include <cstddef>
#include <generator>
#include <memory>
#include <net/error.hpp>
#include <proto/message.hpp>
#include <string_view>
#include <vector>

namespace server {

enum class InvalidFrame : std::uint8_t {
  TooLong,
  Empty,
};

// One complete frame without its newline, or an error (e.g. too long line).
using IncomingFrame = std::expected<std::string_view, InvalidFrame>;

// A duplex transport. Serialization stays outside this interface; a connection
// only moves complete wire frames.
class Connection {
public:
  Connection() = default;
  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;
  Connection(Connection &&) = delete;
  Connection &operator=(Connection &&) = delete;
  virtual ~Connection() = default;

  [[nodiscard]] virtual std::string_view name() const = 0;

  // Yields frames one at a time until the peer closes.
  //
  // Empty optional signal bad frame, e.g., empty or too long line.
  virtual std::generator<IncomingFrame> frames(std::size_t max_size) = 0;

  // Writes one complete frame, including the trailing newline.
  virtual net::error::result<void> send(std::string_view frame) = 0;

  virtual void close() = 0;
};

struct Delivery {
  std::shared_ptr<Connection> recipient;
  proto::Message message;
};

using Deliveries = std::vector<Delivery>;

} // namespace server
