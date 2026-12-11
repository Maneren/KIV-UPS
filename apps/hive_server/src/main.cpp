#include <cli/cli.hpp>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <optional>
#include <proto/message.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <span>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>
#include <utils/parse.hpp>

namespace {

int run(const int argc, const char *const *argv) {
  const auto args = cli::Parser()
                      .long_option("max-players")
                      .long_option("max-lobbies")
                      .parse(argc, argv);

  if (!args) {
    server::log::error("Invalid arguments: {}", args.error().what());
    return EXIT_FAILURE;
  }

  const auto positional = args->positional();

  if (positional.size() >= 2) {
    server::log::error(
      "Usage: {} [--max-players N] [--max-lobbies N] [address]",
      args->executable_name()
    );
    return EXIT_FAILURE;
  }

  const auto max_players_arg = args->get_value("max-players");
  const auto max_lobbies_arg = args->get_value("max-lobbies");

  std::optional<std::size_t> max_players;
  std::optional<std::size_t> max_lobbies;

  if (max_players_arg) {
    max_players = utils::parse_number<std::size_t>(*max_players_arg);
    if (!max_players) {
      server::log::error("Invalid max players argument: {}", *max_players_arg);
      return EXIT_FAILURE;
    }
  }

  if (max_lobbies_arg) {
    max_lobbies = utils::parse_number<std::size_t>(*max_lobbies_arg);
    if (!max_lobbies) {
      server::log::error("Invalid max lobbies argument: {}", *max_lobbies_arg);
      return EXIT_FAILURE;
    }
    if (*max_lobbies > proto::MAX_LOBBY_COUNT) {
      server::log::error(
        "Max lobbies cannot exceed {}", proto::MAX_LOBBY_COUNT
      );
      return EXIT_FAILURE;
    }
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
