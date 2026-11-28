#include <cli/cli.hpp>
#include <cstdio>
#include <exception>
#include <iostream>
#include <net/listener.h>
#include <net/socket_addr.h>
#include <print>
#include <server/server.h>
#include <span>
#include <string>
#include <utility>

namespace {

int run(const int argc, const char *const *argv) {
  const auto args = cli::Parser().parse(argc, argv);

  if (!args) {
    std::println(std::cerr, "Invalid arguments: {}", args.error().what());
    return EXIT_FAILURE;
  }

  const auto positional = args->positional();

  if (positional.size() >= 2) {
    std::println("Usage: {} [address]", args->executable_name());
    return EXIT_FAILURE;
  }

  const std::string addr_str =
      positional.empty() ? "[::]:8080" : positional.front();
  const auto address = net::SocketAddr::from_string(addr_str);

  if (!address) {
    std::println(std::cerr, "Invalid address: {}", addr_str);
    return EXIT_FAILURE;
  }

  auto listener = net::TcpListener::bind(*address);

  if (!listener) {
    std::println(
        std::cerr, "Failed to bind to {}: {}", addr_str, listener.error()
    );
    return EXIT_FAILURE;
  }

  std::println("Listening on {}", *address);

  server::Server server{std::move(*listener)};
  server.run();
  return EXIT_SUCCESS;
}

} // namespace

int main(const int argc, const char *const *argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    std::fputs("Unexpected error: ", stderr);
    std::fputs(e.what(), stderr);
    std::fputc('\n', stderr);
    return EXIT_FAILURE;
  }
}
