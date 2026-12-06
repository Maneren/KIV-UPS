#pragma once

#include <proto/message.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>

namespace server {

// Sends each delivery, isolating transport failures so one broken recipient
// cannot abort the rest of the batch. Failed recipients are closed and dropped
// from ACK tracking.
void deliver(
  watchdog::ConnectionRegistry &connections, const Deliveries &deliveries
);

} // namespace server
