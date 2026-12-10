#include <gtest/gtest.h>
#include <string_view>
#include <utils/args.hpp>
#include <vector>

namespace {

TEST(ArgsTest, EmptyArgcReturnsEmptyArgs) {
  const auto args = utils::parse_args(0, nullptr);

  EXPECT_TRUE(args.executable_name.empty());
  EXPECT_TRUE(args.arguments.empty());
}

TEST(ArgsTest, ExecutableOnlyHasNoArguments) {
  const char *argv[] = {"hive_server"};

  const auto args = utils::parse_args(1, argv);

  EXPECT_EQ(args.executable_name, "hive_server");
  EXPECT_TRUE(args.arguments.empty());
}

TEST(ArgsTest, ArgumentsPreserveOrder) {
  const char *argv[] = {"hive_server", "--port", "9000", "--verbose"};

  const auto args = utils::parse_args(4, argv);

  EXPECT_EQ(args.executable_name, "hive_server");
  EXPECT_EQ(
    args.arguments,
    (std::vector<std::string_view>{"--port", "9000", "--verbose"})
  );
}

} // namespace
