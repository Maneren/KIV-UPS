#include <CLI/CLI.hpp>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <optional>
#include <server/log.hpp>
#include <server/server.hpp>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>

namespace {

int run(const int argc, const char *const *argv) {
  CLI::App app{"Hive server"};

  std::optional<std::size_t> max_players;
  std::optional<std::size_t> max_lobbies;
  std::string addr_str = "[::]:8080";

  app.add_option("--max-players", max_players)->check(CLI::NonNegativeNumber);
  app.add_option("--max-lobbies", max_lobbies)->check(CLI::NonNegativeNumber);
  app.add_option("address", addr_str);

  try {
    app.parse(argc, argv);
  } catch (const CLI::CallForHelp &e) {
    app.exit(e);
    return EXIT_SUCCESS;
  } catch (const CLI::ParseError &e) {
    server::log::error("Invalid arguments: {}", e.what());
    return EXIT_FAILURE;
  }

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

  auto &lobbies = server.lobbies();

  if (max_players) {
    lobbies.set_player_count_limit(*max_players);
    server::log::info("Max players: {}", *max_players);
  }

  if (max_lobbies) {
    lobbies.set_lobby_count_limit(*max_lobbies);
    server::log::info("Max lobbies: {}", *max_lobbies);
  }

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
