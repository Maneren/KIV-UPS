#include <server/delivery.hpp>

namespace server {

bool requires_ack(const proto::Message &message) {
  return std::holds_alternative<proto::GameStart>(message) ||
         std::holds_alternative<proto::GameOver>(message) ||
         std::holds_alternative<proto::Resume>(message) ||
         std::holds_alternative<proto::Place>(message) ||
         std::holds_alternative<proto::Move>(message) ||
         std::holds_alternative<proto::Ping>(message);
}

void deliver(watchdog::AckTracker &acks, const Deliveries &deliveries) {
  const auto now = Clock::now();
  for (const auto &[recipient, message] : deliveries) {
    if (requires_ack(message)) {
      acks.expect(*recipient, now);
    }
    recipient->send(message);
  }
}

} // namespace server
