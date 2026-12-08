#include <csignal>
#include <cstdlib>
#include <exception>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>
#include <utils/args.hpp>

namespace {

int run(const int argc, const char *const *argv) {
  const auto args = utils::parse_args(argc, argv);

  if (args.arguments.size() >= 2) {
    server::log::error("Usage: {} [address]", args.executable_name);
    return EXIT_FAILURE;
  }

  const auto addr_str = args.arguments.empty() ? "[::]:8080"
                                               : args.arguments.front();
  const auto address = net::SocketAddr::from_string(addr_str);

  if (!address) {
    server::log::error("Invalid address: {}", addr_str);
    return EXIT_FAILURE;
  }

  auto listener = net::TcpListener::bind(*address);

  if (!listener) {
    server::log::error("Failed to bind to {}: {}", addr_str, listener.error());
    return EXIT_FAILURE;
  }

  server::log::info("Listening on {}", *address);

  server::Server server{std::move(*listener)};
  server.run();
  return EXIT_SUCCESS;
}

} // namespace

int main(const int argc, const char *const *argv) {
  spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
  spdlog::set_level(spdlog::level::debug);

  // Source - https://stackoverflow.com/a/108192
  // Posted by dvorak, modified by community. See post 'Timeline' for change
  // history Retrieved 2026-12-08, License - CC BY-SA 4.0
  std::signal(SIGPIPE, SIG_IGN);

  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    server::log::critical("Unexpected error: {}", e.what());
    return EXIT_FAILURE;
  }
}
