#include <cstddef>
#include <span>
#include <utils/args.hpp>

namespace utils {

[[nodiscard]] Args parse_args(int argc, const char *const argv[]) {
  if (argc <= 0) {
    return {};
  }

  const std::span raw{argv, static_cast<std::size_t>(argc)};
  return {
    .executable_name = raw.front(),
    .arguments = {raw.begin() + 1, raw.end()},
  };
}

} // namespace utils
