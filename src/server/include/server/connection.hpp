#pragma once

#include <cstddef>
#include <memory>
#include <net/error.hpp>
#include <proto/message.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace server {

struct TooLong {};
struct Closed {};

// One complete frame (without its newline), an overlong line, or EOF.
using ReadResult = std::variant<std::string, TooLong, Closed>;

// A duplex transport. Framing and serialization stay outside this interface;
// a connection only moves complete wire frames.
class Connection {
public:
  Connection() = default;
  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;
  Connection(Connection &&) = delete;
  Connection &operator=(Connection &&) = delete;
  virtual ~Connection() = default;

  [[nodiscard]] virtual std::string_view name() const = 0;

  // Writes one complete frame, including the trailing newline.
  virtual net::error::result<void> send(std::string_view frame) = 0;

  // Blocks until one frame, EOF, or an overlong line.
  virtual ReadResult read_frame(std::size_t max_size) = 0;

  virtual void close() = 0;
};

struct Delivery {
  std::shared_ptr<Connection> recipient;
  proto::Message message;
};

using Deliveries = std::vector<Delivery>;

} // namespace server
