#pragma once

#include <memory>
#include <proto/message.hpp>
#include <string>
#include <vector>

namespace server {

// A connected player, abstracted so lobby logic can be tested without sockets.
class Client {
public:
  Client() = default;
  Client(const Client &) = delete;
  Client &operator=(const Client &) = delete;
  Client(Client &&) = delete;
  Client &operator=(Client &&) = delete;
  virtual ~Client() = default;

  [[nodiscard]] virtual std::string name() const = 0;
  virtual void send(const proto::Message &message) = 0;
  // Request that the transport stop; used when a reconnect supersedes it.
  virtual void close() {}
};

struct Delivery {
  std::shared_ptr<Client> recipient;
  proto::Message message;
};

using Deliveries = std::vector<Delivery>;

} // namespace server
