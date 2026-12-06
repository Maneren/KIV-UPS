#include <server/delivery.hpp>

#include <exception>
#include <proto/message.hpp>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/connection_registry.hpp>
#include <server/log.hpp>
#include <variant>

namespace server {

bool requires_ack(const proto::Message &message) {
  return std::holds_alternative<proto::GameStart>(message) ||
         std::holds_alternative<proto::GameOver>(message) ||
         std::holds_alternative<proto::Resume>(message) ||
         std::holds_alternative<proto::Place>(message) ||
         std::holds_alternative<proto::Move>(message) ||
         std::holds_alternative<proto::Ping>(message);
}

void deliver(
  watchdog::ConnectionRegistry &connections, const Deliveries &deliveries
) {
  const auto now = Clock::now();
  for (const auto &[recipient, message] : deliveries) {
    if (requires_ack(message)) {
      connections.expect(recipient, now);
    }

    try {
      recipient->send(message);
    } catch (const std::exception &e) {
      log::warn("Failed to send to {}: {}", recipient->name(), e.what());
      connections.forget_acks(*recipient);
      try {
        recipient->close();
      } catch (const std::exception &close_error) {
        log::debug(
          "Failed to close {}: {}", recipient->name(), close_error.what()
        );
      }
    }
  }
}

} // namespace server
