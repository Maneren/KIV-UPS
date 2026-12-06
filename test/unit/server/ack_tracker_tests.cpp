#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <proto/message.hpp>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <string>

namespace {

// Identity only: the tracker never sends to clients.
class Seat : public server::Client {
public:
  [[nodiscard]] std::string name() const override { return "seat"; }

  void send(const proto::Message & /*message*/) override {}
};

using server::watchdog::AckTracker;

constexpr server::TimePoint T0{};

std::shared_ptr<Seat> make_seat() { return std::make_shared<Seat>(); }

} // namespace

TEST(AckTrackerTest, OverdueAckMarksClientAfk) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);

  acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT + std::chrono::milliseconds(1)
  );

  EXPECT_TRUE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, AckWithinTimeoutIsNotAfk) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);

  acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT - std::chrono::milliseconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, AckBeforeDeadlineKeepsClientOff) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);
  acks.acknowledge(*alice);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT * 2);

  EXPECT_FALSE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, AcksAreMatchedInOrder) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);
  acks.expect(alice, T0 + AckTracker::TIMEOUT);
  acks.acknowledge(*alice);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT + std::chrono::seconds(1));
  EXPECT_FALSE(acks.is_afk(*alice));

  acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT + AckTracker::TIMEOUT + std::chrono::seconds(1)
  );
  EXPECT_TRUE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, AckFromAfkClientClearsAfk) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);
  acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT + std::chrono::milliseconds(1)
  );

  acks.acknowledge(*alice);

  EXPECT_FALSE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, UnsolicitedAckIsIgnored) {
  AckTracker acks;
  const auto alice = make_seat();

  acks.acknowledge(*alice);
  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT * 2);

  EXPECT_FALSE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, ForgottenClientIsNoLongerTracked) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);
  acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT + std::chrono::milliseconds(1)
  );

  acks.forget(*alice);

  EXPECT_FALSE(acks.is_afk(*alice));
}

TEST(AckTrackerTest, OverdueClientsAreReportedOnce) {
  AckTracker acks;
  const auto alice = make_seat();
  acks.expect(alice, T0);

  const auto first = acks.check_and_mark_afk(
      T0 + AckTracker::TIMEOUT + std::chrono::milliseconds(1)
  );
  ASSERT_EQ(first.size(), 1);
  EXPECT_EQ(first.front(), alice);

  EXPECT_TRUE(acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT * 2).empty());
}
