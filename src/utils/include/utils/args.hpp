#pragma once

#include <string_view>
#include <vector>

namespace utils {

struct Args {
  std::string_view executable_name;
  std::vector<std::string_view> arguments;
};

[[nodiscard]] Args parse_args(int argc, const char *const argv[]);

} // namespace utils
