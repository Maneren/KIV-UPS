#include <cstddef>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <proto/message.hpp>
#include <string>
#include <utils/serde.hpp>

namespace {

std::filesystem::path corpus_path() {
  return std::filesystem::path{TEST_FIXTURES_DIR} / "wire_frames.txt";
}

} // namespace

TEST(ProtoTest, SharedWireCorpusRoundTrips) {
  std::ifstream corpus(corpus_path());
  ASSERT_TRUE(corpus.is_open()) << corpus_path();

  std::size_t checked = 0;
  std::string line;
  while (std::getline(corpus, line)) {
    if (line.empty() || line.starts_with('#')) {
      continue;
    }

    const auto decoded = serde::deserialize<proto::Message>(line + "\n");
    ASSERT_TRUE(decoded.has_value()) << line;
    EXPECT_EQ(serde::serialize(*decoded), line + "\n");
    ++checked;
  }

  EXPECT_GT(checked, 0U);
}
