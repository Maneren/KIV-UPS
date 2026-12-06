#include <algorithm>
#include <exception>
#include <iostream>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <print>
#include <ranges>
#include <string>
#include <string_view>
#include <utils/args.hpp>
#include <utils/parse.hpp>

constexpr auto ECHO_PORT = 2001;
constexpr auto REVERSE_PORT = 2002;
constexpr auto CALCULATE_PORT = 2003;

namespace {

int test_calculate(const std::string &address, const utils::Args &args) {
  const auto &positional = args.arguments;

  if (positional.size() != 3) {
    std::println(
      std::cerr,
      "Usage: {} a op b (expected 3 arguments, got {})",
      args.executable_name,
      positional.size()
    );
    return 1;
  }

  const auto a = utils::parse_number<long>(positional[0]);
  const auto operation = positional[1];
  const auto b = utils::parse_number<long>(positional[2]);

  if (!a.has_value() || !b.has_value()) {
    std::println("Invalid number");
    return 1;
  }

  std::println("Connecting to {}:{}", address, CALCULATE_PORT);
  auto stream = net::TcpStream::connect_host(address, CALCULATE_PORT);
  if (!stream) {
    std::println("Failed to connect to server: {}", stream.error());
    return 1;
  }

  std::println("Connected to {}", *stream->peer_addr());

  net::TcpIostream iostream{*stream};

  std::string received;
  constexpr auto HEADER_LINES = 4;
  for (const auto _ : std::views::iota(0, HEADER_LINES)) {
    std::getline(iostream, received);
    std::println("Received: {}", received);
  }

  std::println("Sending: {}|{}|{}", operation, a, b);
  iostream << operation << '|' << *a << '|' << *b << '\n' << std::flush;

  std::getline(iostream, received);
  std::println("Received: {}", received);

  return 0;
}

void test_echo(const std::string &address) {
  std::println("Connecting to {}:{}", address, ECHO_PORT);
  auto stream = net::TcpStream::connect_host(address, ECHO_PORT);
  if (!stream) {
    std::println("Failed to connect to server: {}", stream.error());
    return;
  }

  std::println("Connected to {}", *stream->peer_addr());

  net::TcpIostream iostream{*stream};

  const auto *const line = "Hello World";
  std::println("Sending: {}", line);
  iostream << line << '\n' << std::flush;

  std::string received;
  std::getline(iostream, received);
  std::println("Received: {}", received);

  if (received != line) {
    std::println(
      std::cerr, R"(Echo response was "{}" instead of "{}")", received, line
    );
  }
}

void test_reverse(const std::string &address) {
  std::println("Connecting to {}:{}", address, REVERSE_PORT);
  auto stream = net::TcpStream::connect_host(address, REVERSE_PORT);
  if (!stream) {
    std::println("Failed to connect to server: {}", stream.error());
    return;
  }

  std::println("Connected to {}", *stream->peer_addr());

  net::TcpIostream iostream{*stream};

  std::string line;
  std::getline(iostream, line);
  std::println("Received: {}", line);

  std::ranges::reverse(line);
  std::println("Sending: {}", line);
  iostream << line << '\n' << std::flush;

  std::getline(iostream, line);
  std::println("Received: {}", line);
}

} // namespace

int main(const int argc, const char *const *argv) {
  try {
    constexpr auto address = "kiv-ubl.kiv.zcu.cz";
    const auto args = utils::parse_args(argc, argv);

    test_echo(address);
    test_reverse(address);
    if (const auto res = test_calculate(address, args); res != 0) {
      return res;
    }
  } catch (const std::exception &e) {
    std::cerr << "Unexpected error: " << e.what() << '\n';
    return 1;
  }

  return 0;
}
