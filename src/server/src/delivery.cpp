#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/delivery.hpp>
#include <server/log.hpp>
#include <spdlog/spdlog.h>
#include <utils/serde.hpp>

namespace server {

void deliver(
  watchdog::ConnectionRegistry &connections, const Deliveries &deliveries
) {
  const auto now = Clock::now();
  for (const auto &[recipient, message] : deliveries) {
    const auto frame = serde::serialize(message);
    spdlog::debug("-> {}: {}", recipient->name(), log::printable(frame));

    if (proto::requires_ack(message)) {
      connections.expect(recipient, now);
    }

    if (const auto sent = recipient->send(frame); !sent) {
      spdlog::warn("Failed to send to {}: {}", recipient->name(), sent.error());
      connections.forget_acks(*recipient);
      recipient->close();
    }
  }
}

} // namespace server
