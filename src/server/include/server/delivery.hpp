#pragma once

#include <proto/message.hpp>
#include <server/client.hpp>
#include <server/connection_registry.hpp>

namespace server {

// Whether the client is expected to answer the message with an ACK.
[[nodiscard]] bool requires_ack(const proto::Message &message);

// Sends each delivery, isolating transport failures so one broken recipient
// cannot abort the rest of the batch. Failed recipients are closed and dropped
// from ACK tracking.
void deliver(
  watchdog::ConnectionRegistry &connections, const Deliveries &deliveries
);

} // namespace server
