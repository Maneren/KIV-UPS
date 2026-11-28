#include <cstddef>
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

int main(const int argc, const char *const *argv) {
  try {
    const std::span args{argv, static_cast<std::size_t>(argc)};

    if (argc > 2) {
      std::println("Usage: {} [address]", args.front());
      return 1;
    }

    const std::string addr_str = args.size() > 1 ? args[1] : "[::]:8080";
    const auto address = net::SocketAddr::from_string(addr_str);

    if (!address) {
      std::println(std::cerr, "Invalid address: {}", addr_str);
      return 1;
    }

    auto listener = net::TcpListener::bind(*address);

    if (!listener) {
      std::println(
          std::cerr, "Failed to bind to {}: {}", addr_str, listener.error()
      );
      return 1;
    }

    std::println("Listening on {}", *address);

    server::Server server{std::move(*listener)};
    server.run();
  } catch (const std::exception &e) {
    std::fputs("Unexpected error: ", stderr);
    std::fputs(e.what(), stderr);
    std::fputc('\n', stderr);
    return 1;
  }

  return 0;
}
