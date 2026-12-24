#include <cstddef>
#include <exception>
#include <format>
#include <iostream>
#include <net/line_reader.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <print>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <utils/parse.hpp>
#include <vector>

namespace {

void send_line(net::TcpStream &stream, std::string text) {
  text.push_back('\n');
  (void)stream.write_all(std::as_bytes(std::span{text}));
}

// Lines are terminated by '\n'; tolerate a single trailing '\r'.
std::string_view strip_cr(std::string_view line) {
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  return line;
}

void send_error(net::TcpStream &stream) { send_line(stream, "ERROR"); }

void handle_client(net::TcpStream stream, net::SocketAddr address) {
  std::println("Accepted connection from {}", address);

  net::LineReader reader{stream};
  auto line = reader.read_line();

  if (!line) {
    std::println("Client {} disconnected before HELLO", address);
    return;
  }
  const auto hello = strip_cr(*line);
  if (hello != "HELLO") {
    std::println("Client {}: expected HELLO, got \"{}\"", address, hello);
    send_error(stream);
    return;
  }

  thread_local std::mt19937 rng{std::random_device{}()};
  const auto number = std::uniform_int_distribution<unsigned>(1, 100)(rng);
  send_line(stream, std::format("NUM:{}", number));

  line = reader.read_line();
  if (!line) {
    std::println("Client {} disconnected before answer", address);
    return;
  }
  const auto answer_text = strip_cr(*line);
  const auto answer = utils::parse_number<unsigned>(answer_text);
  if (!answer) {
    std::println(
      "Client {}: expected a number, got \"{}\"", address, answer_text
    );
    send_error(stream);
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
  send_line(stream, correct ? "OK" : "WRONG");
}

} // namespace

int main(const int argc, const char *const *argv) {
  const std::span args{argv, static_cast<std::size_t>(argc)};

  if (argc > 2) {
    std::println("Usage: {} [address]", args.front());
    return 1;
  }

  std::vector<std::jthread> threads;

  try {
    const char *addr_str = args.size() > 1 ? args[1] : "0.0.0.0:8080";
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
