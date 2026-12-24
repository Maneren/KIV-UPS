#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <mutex>
#include <net/error.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/delivery.hpp>
#include <server/lobby.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <server/socket_connection.hpp>
#include <spdlog/spdlog.h>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <utils/match.hpp>
#include <utils/serde.hpp>
#include <vector>

namespace server {
namespace {

constexpr auto WATCHDOG_INTERVAL = std::chrono::seconds(1);

Deliveries dispatch(
  LobbyManager &lobbies,
  watchdog::ConnectionRegistry &connections,
  const std::shared_ptr<Connection> &client,
  const proto::Message &message
) {
  return match::match(
    message,
    [&](const proto::Login &login) {
      return lobbies.handle_login(client, login);
    },
    [&](const proto::Reconnect &reconnect) {
      auto outcome = lobbies.handle_reconnect(client, reconnect);
      if (outcome.superseded) {
        outcome.superseded->close();
      }
      return std::move(outcome.deliveries);
    },
    [&](const proto::Ack & /*ack*/) {
      connections.acknowledge(*client);
      return Deliveries{};
    },
    [&](const proto::Place &place) {
      return lobbies.handle_place(client, place);
    },
    [&](const proto::Move &move) { return lobbies.handle_move(client, move); },
    [&](const proto::RematchVote & /*rematch*/) {
      return lobbies.handle_rematch(client);
    },
    [&](const proto::Forfeit & /*forfeit*/) {
      return lobbies.handle_forfeit(client);
    },
    [&](const proto::Leave & /*leave*/) {
      return lobbies.handle_leave(client);
    },
    [&](const proto::ListLobbies & /*list*/) {
      return lobbies.handle_list(client);
    },
    [&](const auto &) -> Deliveries {
      spdlog::warn("{}: unsupported client message rejected", client->name());
      return {
        {
          .recipient = client,
          .message = proto::Reject{.code = proto::RejectCode::BadState},
        },
      };
    }
  );
}

} // namespace

Server::Server(net::TcpListener listener) : listener_(std::move(listener)) {}

Server::~Server() {
  try {
    spdlog::info("Shutting down server");
    for (const auto &client : lobbies_.registry().clients()) {
      client->close();
    }

    const std::scoped_lock lock(workers_mutex_);
    for (auto &worker : workers_) {
      worker.thread.join();
    }
  } catch (...) {
    std::fputs("server shutdown failed\n", stderr);
  }
}

void Server::reap_workers() {
  const std::scoped_lock lock(workers_mutex_);
  std::size_t counter = 0;
  std::erase_if(workers_, [&counter](Worker &worker) {
    if (!worker.done->load()) {
      return false;
    }
    worker.thread.join();
    counter++;
    return true;
  });
  if (counter > 0) {
    spdlog::debug("Reaped {} workers", counter);
  }
}

void Server::watchdog(const std::stop_token &stop) {
  while (!stop.stop_requested()) {
    std::this_thread::sleep_for(WATCHDOG_INTERVAL);
    const auto now = Clock::now();
    auto &connections = lobbies_.registry();

    for (const auto &ping : connections.due_pings(now)) {
      deliver(connections, {ping});
    }

    for (const auto &client : connections.check_and_mark_afk(now)) {
      spdlog::warn("Disconnecting {}: missing ACK", client->name());
      try {
        client->close();
      } catch (const std::exception &e) {
        spdlog::warn("Failed to close {}: {}", client->name(), e.what());
      }
    }

    deliver(connections, lobbies_.expire_disconnected(now));

    reap_workers();
  }
}

void Server::accept_loop() {
  spdlog::info("Accepting connections");
  for (auto connection : listener_.incoming()) {
    if (!connection) {
      const auto &error = connection.error();
      if (
        error.kind() == net::error::ErrorKind::Interrupted ||
        error.kind() == net::error::ErrorKind::ConnectionAborted ||
        error.kind() == net::error::ErrorKind::WouldBlock
      ) {
        spdlog::warn("Transient accept failure: {}", error);
        continue;
      }
      spdlog::error("Failed to accept connection: {}", error);
      break;
    }

    auto &[stream, address] = *connection;
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::jthread worker(
      [this, stream = std::move(stream), address, done] mutable {
        try {
          handle_client(std::move(stream), address);
        } catch (const std::exception &e) {
          spdlog::error("Error handling client {}: {}", address, e.what());
        } catch (...) {
          spdlog::error("Unknown error handling client {}", address);
        }
        done->store(true);
      }
    );

    const std::scoped_lock lock(workers_mutex_);
    workers_.emplace_back(std::move(worker), std::move(done));
  }
}

void Server::run() {
  std::jthread const watchdog_thread([this](const std::stop_token &stop) {
    watchdog(stop);
  });
  accept_loop();
}

void Server::handle_client(
  net::TcpStream stream, const net::SocketAddr &address
) {
  const auto connection = std::make_shared<SocketConnection>(
    std::move(stream), address
  );

  spdlog::info("Accepted connection from {}", address);
  lobbies_.registry().connect(connection);

  try {
    serve(connection);
  } catch (const std::exception &e) {
    spdlog::error("Error while handling {}: {}", connection->name(), e.what());
  } catch (...) {
    spdlog::error("Unknown error while handling {}", connection->name());
  }

  spdlog::debug("EOF from {}", address);
  deliver(lobbies_.registry(), lobbies_.handle_disconnect(connection));
  lobbies_.registry().remove(*connection);
  spdlog::info("Connection closed from {}", address);
}

void Server::serve(const std::shared_ptr<Connection> &connection) {
  const auto on_message =
    [&](std::string_view raw, const proto::Message &message) {
      lobbies_.registry().touch(*connection);
      spdlog::debug("<- {}: {}", connection->name(), log::printable(raw));
      deliver(
        lobbies_.registry(),
        dispatch(lobbies_, lobbies_.registry(), connection, message)
      );
    };

  // Returns true when the client has sent too many erroneous messages and must
  // be disconnected.
  const auto on_error = [&] {
    deliver(
      lobbies_.registry(),
      {
        {
          .recipient = connection,
          .message = proto::Reject{proto::RejectCode::BadSyntax},
        },
      }
    );
    if (lobbies_.registry().record_error(connection)) {
      spdlog::warn(
        "{}: too many erroneous messages, disconnecting", connection->name()
      );
      connection->close();
      return true;
    }
    return false;
  };

  for (const auto frame : connection->frames(proto::MAX_MESSAGE_SIZE)) {
    if (!frame) {
      if (frame.error() == InvalidFrame::TooLong) {
        spdlog::warn("{}: too long line, rejecting", connection->name());
        if (on_error()) {
          break;
        }
        continue;
      }

      if (frame.error() == InvalidFrame::Empty) {
        continue;
      }
    }

    std::string wire{*frame};
    wire.push_back('\n');
    if (auto message = serde::deserialize<proto::Message>(wire)) {
      on_message(*frame, *message);
    } else {
      spdlog::warn("{}: malformed input, rejecting", connection->name());
      if (on_error()) {
        break;
      }
    }
  }
}

} // namespace server
