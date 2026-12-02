#include <mutex>
#include <server/ack_tracker.hpp>
#include <server/lobby.hpp>

namespace server {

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
  afk_.erase(&client);
}

void AckTracker::forget(const Client &client) {
  const std::scoped_lock lock(mutex_);
  pending_.erase(&client);
  afk_.erase(&client);
}

void AckTracker::check_and_mark_afk(TimePoint now) {
  const std::scoped_lock lock(mutex_);
  for (const auto &[client, deadlines] : pending_) {
    if (!deadlines.empty() && deadlines.front() <= now) {
      afk_.insert(client);
    }
  }
}

bool AckTracker::is_afk(const Client &client) const {
  const std::scoped_lock lock(mutex_);
  return afk_.contains(&client);
}

} // namespace server
