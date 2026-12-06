#include <server/ack_tracker.hpp>

#include <mutex>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/log.hpp>

namespace server::watchdog {

void AckTracker::expect(const Client &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);
  pending_[&client].push_back(now + TIMEOUT);
}

void AckTracker::acknowledge(const Client &client) {
  const std::scoped_lock lock(mutex_);

  const auto pending = pending_.find(&client);
  if (pending == pending_.end()) {
    return;
  }

  pending->second.pop_front();
  if (pending->second.empty()) {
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

void AckTracker::check_and_mark_afk(TimePoint now) {
  const std::scoped_lock lock(mutex_);
  for (const auto &[client, deadlines] : pending_) {
    if (!deadlines.empty() && deadlines.front() <= now &&
        afk_.insert(client).second) {
      log::warn(
          "{} is AFK: no ACK within {}s", client->name(), TIMEOUT.count()
      );
    }
  }
}

bool AckTracker::is_afk(const Client &client) const {
  const std::scoped_lock lock(mutex_);
  return afk_.contains(&client);
}

} // namespace server::watchdog
