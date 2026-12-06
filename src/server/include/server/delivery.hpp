#pragma once

#include <proto/message.hpp>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>

namespace server {

// Whether the client is expected to answer the message with an ACK.
[[nodiscard]] bool requires_ack(const proto::Message &message);

// Sends each delivery, isolating transport failures so one broken recipient
// cannot abort the rest of the batch. Failed recipients are closed and dropped
// from the ACK tracker.
void deliver(watchdog::AckTracker &acks, const Deliveries &deliveries);

} // namespace server
