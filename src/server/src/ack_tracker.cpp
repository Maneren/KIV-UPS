#include <server/ack_tracker.hpp>

#include <memory>
#include <mutex>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/log.hpp>
#include <vector>

namespace server::watchdog {

void AckTracker::expect(const std::shared_ptr<Client> &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);
  auto &pending = pending_[client.get()];
  pending.client = client;
  pending.deadlines.push_back(now + TIMEOUT);
}

void AckTracker::acknowledge(const Client &client) {
  const std::scoped_lock lock(mutex_);

  const auto pending = pending_.find(&client);
  if (pending == pending_.end()) {
    return;
  }

  pending->second.deadlines.pop_front();
  if (pending->second.deadlines.empty()) {
    pending_.erase(pending);
  }
  if (afk_.erase(&client) > 0) {
    log::info("{} is no longer AFK", client.name());
  }
}

void AckTracker::forget(const Client &client) {
  const std::scoped_lock lock(mutex_);
  pending_.erase(&client);
  afk_.erase(&client);
}

std::vector<std::shared_ptr<Client>>
AckTracker::check_and_mark_afk(TimePoint now) {
  const std::scoped_lock lock(mutex_);

  std::vector<std::shared_ptr<Client>> overdue;
  for (const auto &[client, pending] : pending_) {
    if (
      !pending.deadlines.empty() && pending.deadlines.front() <= now &&
      afk_.insert(client).second
    ) {
      log::warn(
        "{} is AFK: no ACK within {}s", client->name(), TIMEOUT.count()
      );
      overdue.push_back(pending.client);
    }
  }
  return overdue;
}

bool AckTracker::is_afk(const Client &client) const {
  const std::scoped_lock lock(mutex_);
  return afk_.contains(&client);
}

} // namespace server::watchdog
