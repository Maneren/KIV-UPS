#include <exception>
#include <iostream>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <print>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <utils/args.hpp>
#include <utils/parse.hpp>

namespace {

// Lines are terminated by '\n'; tolerate a single trailing '\r'.
void strip_cr(std::string &line) {
  if (!line.empty() && line.back() == '\r') {
    line.pop_back();
  }
}

void send_error(net::TcpIostream &io) { io << "ERROR\n" << std::flush; }

void handle_client(net::TcpStream stream, net::SocketAddr address) {
  std::println("Accepted connection from {}", address);

  net::TcpIostream io{stream};
  std::string line;

  if (!std::getline(io, line)) {
    std::println("Client {} disconnected before HELLO", address);
    return;
  }
  strip_cr(line);
  if (line != "HELLO") {
    std::println("Client {}: expected HELLO, got \"{}\"", address, line);
    send_error(io);
    return;
  }

  thread_local std::mt19937 rng{std::random_device{}()};
  const auto number = std::uniform_int_distribution<unsigned>(1, 100)(rng);
  io << "NUM:" << number << '\n' << std::flush;

  if (!std::getline(io, line)) {
    std::println("Client {} disconnected before answer", address);
    return;
  }
  strip_cr(line);
  const auto answer = utils::parse_number<unsigned>(line);
  if (!answer) {
    std::println("Client {}: expected a number, got \"{}\"", address, line);
    send_error(io);
    return;
  }

  const bool correct = *answer == 2 * number;
  std::println(
    "Client {}: answered {}, expected {} -> {}",
    address,
    *answer,
    2 * number,
    correct ? "OK" : "WRONG"
  );
  io << (correct ? "OK\n" : "WRONG\n") << std::flush;
}

} // namespace

int main(const int argc, const char *const *argv) {
  const auto args = utils::parse_args(argc, argv);

  if (args.arguments.size() > 1) {
    std::println("Usage: {} [address]", args.executable_name);
    return 1;
  }

  std::vector<std::jthread> threads;

  try {
    const auto addr_str = args.arguments.empty() ? "0.0.0.0:8080"
                                                 : args.arguments.front();
    const auto address = net::SocketAddr::from_string(addr_str);

    if (!address) {
      std::println("Invalid address: {}", addr_str);
      return 1;
    }

    const auto listener = net::TcpListener::bind(*address);

    if (!listener) {
      std::println("Failed to bind to {}: {}", addr_str, listener.error());
      return 1;
    }

    std::println("Listening on {}", *address);

    for (auto connection : listener->incoming()) {
      if (!connection) {
        std::println("Failed to accept connection: {}", connection.error());
        break;
      }

      auto &[stream, client_address] = *connection;

      threads.emplace_back(handle_client, std::move(stream), client_address);
    }
  } catch (const std::exception &e) {
    std::println(std::cerr, "Unexpected error: {}", e.what());
    return 1;
  }

  return 0;
}
