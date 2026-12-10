#include <cstddef>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <proto/message.hpp>
#include <string>
#include <string_view>
#include <utils/serde.hpp>
#include <vector>

namespace {

std::vector<std::string> load_frames(std::string_view name) {
  const auto path = std::filesystem::path{TEST_FIXTURES_DIR} / name;
  std::ifstream corpus{path};
  EXPECT_TRUE(corpus.is_open()) << path;

  std::vector<std::string> frames;
  std::string line;
  while (std::getline(corpus, line)) {
    if (!line.empty() && !line.starts_with('#')) {
      frames.push_back(std::move(line));
    }
  }
  return frames;
}

void expect_round_trip(const std::vector<std::string> &frames) {
  ASSERT_FALSE(frames.empty());
  for (const auto &frame : frames) {
    const auto decoded = serde::deserialize<proto::Message>(frame + "\n");
    ASSERT_TRUE(decoded.has_value()) << frame;
    EXPECT_EQ(serde::serialize(*decoded), frame + "\n");
  }
}

} // namespace

TEST(ProtoTest, SharedClientCorpusRoundTrips) {
  expect_round_trip(load_frames("wire_frames.txt"));
}

TEST(ProtoTest, SharedServerCorpusRoundTrips) {
  expect_round_trip(load_frames("server_frames.txt"));
}

TEST(ProtoTest, SharedMalformedCorpusIsRejected) {
  const auto frames = load_frames("malformed_frames.txt");
  ASSERT_FALSE(frames.empty());
  for (const auto &frame : frames) {
    EXPECT_FALSE(serde::deserialize<proto::Message>(frame + "\n").has_value())
      << frame;
  }
}
