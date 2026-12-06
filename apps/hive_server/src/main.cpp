#include <cli/cli.hpp>
#include <cstdlib>
#include <exception>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <span>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>

namespace {

int run(const int argc, const char *const *argv) {
  const auto args = cli::Parser().parse(argc, argv);

  if (!args) {
    server::log::error("Invalid arguments: {}", args.error().what());
    return EXIT_FAILURE;
  }

  const auto positional = args->positional();

  if (positional.size() >= 2) {
    server::log::error("Usage: {} [address]", args->executable_name());
    return EXIT_FAILURE;
  }

  const std::string addr_str = positional.empty() ? "[::]:8080"
                                                  : positional.front();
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
  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    server::log::critical("Unexpected error: {}", e.what());
    return EXIT_FAILURE;
  }
}
