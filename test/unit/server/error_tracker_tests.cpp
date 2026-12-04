#include <chrono>
#include <cstddef>
#include <gtest/gtest.h>
#include <proto/message.hpp>
#include <server/error_tracker.hpp>
#include <server/lobby.hpp>
#include <server/watchdog.hpp>
#include <string>

namespace {

// Identity only: the tracker never sends to clients.
class Seat : public server::Client {
public:
  [[nodiscard]] std::string name() const override { return "seat"; }

  void send(const proto::Message & /*message*/) override {}
};

using server::watchdog::ErrorTracker;
using Limit = ErrorTracker::Limit;

constexpr server::watchdog::TimePoint T0{};

} // namespace

TEST(ErrorTrackerTest, BelowLimitDoesNotDisconnect) {
  ErrorTracker errors;
  const Seat alice{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    EXPECT_EQ(errors.record(alice, T0), Limit::Within);
  }
}

TEST(ErrorTrackerTest, GoingOverLimitDisconnects) {
  ErrorTracker errors;
  const Seat alice{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    errors.record(alice, T0);
  }

  EXPECT_EQ(errors.record(alice, T0), Limit::Exceeded);
}

TEST(ErrorTrackerTest, ErrorsOutsideWindowAreForgotten) {
  ErrorTracker errors;
  const Seat alice{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    errors.record(alice, T0);
  }

  EXPECT_EQ(errors.record(alice, T0 + ErrorTracker::WINDOW), Limit::Within);
}

TEST(ErrorTrackerTest, WindowRollsPerError) {
  ErrorTracker errors;
  const Seat alice{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    errors.record(alice, T0 + i * std::chrono::seconds(1));
  }

  // The oldest error has left the window, so a sixth error is still within
  // the limit.
  EXPECT_EQ(errors.record(alice, T0 + ErrorTracker::WINDOW), Limit::Within);

  // The next error fills the window again and goes over the limit.
  EXPECT_EQ(errors.record(alice, T0 + ErrorTracker::WINDOW), Limit::Exceeded);
}

TEST(ErrorTrackerTest, ClientsAreTrackedIndependently) {
  ErrorTracker errors;
  const Seat alice{};
  const Seat bob{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    errors.record(alice, T0);
  }

  EXPECT_EQ(errors.record(bob, T0), Limit::Within);
  EXPECT_EQ(errors.record(alice, T0), Limit::Exceeded);
}

TEST(ErrorTrackerTest, ForgottenClientStartsFresh) {
  ErrorTracker errors;
  const Seat alice{};

  for (std::size_t i = 0; i < ErrorTracker::MAX_ERRORS; ++i) {
    errors.record(alice, T0);
  }

  errors.forget(alice);

  EXPECT_EQ(errors.record(alice, T0), Limit::Within);
}
