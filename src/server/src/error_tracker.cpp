#include <server/error_tracker.hpp>

#include <mutex>
#include <server/lobby.hpp>
#include <server/watchdog.hpp>

namespace server::watchdog {

ErrorTracker::Limit ErrorTracker::record(const Client &client, TimePoint now) {
  const std::scoped_lock lock(mutex_);

  auto &errors = errors_[&client];
  errors.push_back(now);

  while (!errors.empty() && now - errors.front() >= WINDOW) {
    errors.pop_front();
  }

  return errors.size() > MAX_ERRORS ? Limit::Exceeded : Limit::Within;
}

void ErrorTracker::forget(const Client &client) {
  const std::scoped_lock lock(mutex_);
  errors_.erase(&client);
}

} // namespace server::watchdog
