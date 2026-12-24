#include <CLI/CLI.hpp>
#include <algorithm>
#include <cstddef>
#include <exception>
#include <format>
#include <iostream>
#include <net/line_reader.hpp>
#include <net/stream.hpp>
#include <optional>
#include <print>
#include <ranges>
#include <span>
#include <string>
#include <utils/parse.hpp>
#include <vector>

constexpr auto ECHO_PORT = 2001;
constexpr auto REVERSE_PORT = 2002;
constexpr auto CALCULATE_PORT = 2003;

namespace {

void send_line(const net::TcpStream &stream, std::string text) {
  text.push_back('\n');
  (void)stream.write_all(std::as_bytes(std::span{text}));
}

int test_calculate(
  const std::string &address, int argc, const char *const *argv
) {
  CLI::App app;
  std::optional<std::string> operation;
  std::vector<std::string> numbers;

  app.add_option("-o,--operation", operation);
  app.add_option("numbers", numbers)->expected(2);

  try {
    app.parse(argc, argv);
  } catch (const CLI::ParseError &e) {
    std::println("Failed to parse arguments: {}", e.what());
    return 1;
  }

  if (!operation) {
    std::println("Missing operation");
    return 1;
  }

  const auto a = utils::parse_number<long>(numbers[0]);
  const auto b = utils::parse_number<long>(numbers[1]);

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

  net::LineReader reader{*stream};

  constexpr auto HEADER_LINES = 4;
  for (const auto _ : std::views::iota(0, HEADER_LINES)) {
    const auto received = reader.read_line().value_or("");
    std::println("Received: {}", received);
  }

  std::println("Sending: {}|{}|{}", *operation, *a, *b);
  send_line(*stream, std::format("{}|{}|{}", *operation, *a, *b));

  const auto received = reader.read_line().value_or("");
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

  net::LineReader reader{*stream};

  const auto *const line = "Hello World";
  std::println("Sending: {}", line);
  send_line(*stream, line);

  const auto received = reader.read_line().value_or("");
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

  net::LineReader reader{*stream};

  auto line = std::string{reader.read_line().value_or("")};
  std::println("Received: {}", line);

  std::ranges::reverse(line);
  std::println("Sending: {}", line);
  send_line(*stream, line);

  line = reader.read_line().value_or("");
  std::println("Received: {}", line);
}

} // namespace

int main(const int argc, const char *const *argv) {
  try {
    constexpr auto address = "kiv-ubl.kiv.zcu.cz";

    test_echo(address);
    test_reverse(address);
    if (const auto res = test_calculate(address, argc, argv); res != 0) {
      return res;
    }
  } catch (const std::exception &e) {
    std::cerr << "Unexpected error: " << e.what() << '\n';
    return 1;
  }

  return 0;
}
