#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <exception>
#include <format>
#include <memory>
#include <mutex>
#include <net/error.hpp>
#include <net/listener.hpp>
#include <net/socket.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <proto/message.hpp>
#include <ranges>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/delivery.hpp>
#include <server/error_tracker.hpp>
#include <server/lobby.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <utils/control.hpp>
#include <utils/match.hpp>
#include <utils/serde.hpp>
#include <vector>

namespace server {
namespace {

constexpr auto WATCHDOG_INTERVAL = std::chrono::seconds(1);

// A serialized frame without its trailing newline, for logging.
std::string_view wire_line(const std::string_view frame) {
  return frame.substr(0, frame.size() - 1);
}

// Replaces control characters so client-supplied text cannot forge log lines.
std::string printable(const std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    out.push_back(std::iscntrl(static_cast<unsigned char>(c)) != 0 ? '?' : c);
  }
  return out;
}

class SocketClient : public Client {
public:
  SocketClient(net::TcpStream stream, net::SocketAddr address)
      : stream_(std::move(stream)), address_(address) {}

  [[nodiscard]] std::string name() const override {
    return std::format("{}", address_);
  }

  void send(const proto::Message &message) override {
    const std::scoped_lock lock(write_mutex_);
    const auto frame = serde::serialize(message);
    log::debug("-> {}: {}", name(), printable(wire_line(frame)));
    const auto written = stream_.write_all(std::as_bytes(std::span{frame}));
    if (!written) {
      throw std::runtime_error(
        std::format("Failed to write to socket: {}", written.error())
      );
    }
  }

  void close() override {
    const auto result = stream_.shutdown(net::Shutdown::Both);
    if (!result) {
      log::debug("Failed to close {}: {}", name(), result.error());
    }
  }

  [[nodiscard]] net::TcpStream &stream() noexcept { return stream_; }

private:
  net::TcpStream stream_;
  net::SocketAddr address_;
  std::mutex write_mutex_;
};

Deliveries dispatch(
  LobbyManager &lobbies,
  watchdog::AckTracker &acks,
  const std::shared_ptr<Client> &client,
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
      acks.acknowledge(*client);
      return Deliveries{};
    },
    [&](const proto::Place &place) {
      return lobbies.handle_place(client, place);
    },
    [&](const proto::Move &move) { return lobbies.handle_move(client, move); },
    [&](const proto::RematchVote & /*rematch*/) {
      return lobbies.handle_rematch(client);
    },
    [&](const proto::Leave & /*leave*/) {
      return lobbies.handle_leave(client);
    },
    [&](const proto::ListLobbies & /*list*/) {
      return lobbies.handle_list(client);
    },
    [&](const auto &) -> Deliveries {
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
    for (const auto &client : heartbeat_.clients()) {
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
    log::debug("Reaped {} workers", counter);
  }
}

void Server::watchdog(const std::stop_token &stop) {
  while (!stop.stop_requested()) {
    std::this_thread::sleep_for(WATCHDOG_INTERVAL);
    const auto now = Clock::now();

    for (const auto &ping : heartbeat_.due(now)) {
      try {
        deliver(acks_, {ping});
      } catch (const std::exception &e) {
        log::warn("Failed to ping {}: {}", ping.recipient->name(), e.what());
      }
    }

    for (const auto &client : acks_.check_and_mark_afk(now)) {
      log::warn("Disconnecting {}: missing ACK", client->name());
      try {
        client->close();
      } catch (const std::exception &e) {
        log::warn("Failed to close {}: {}", client->name(), e.what());
      }
    }

    try {
      deliver(acks_, lobbies_.expire_disconnected(now));
    } catch (const std::exception &e) {
      log::warn("Failed to expire disconnected sessions: {}", e.what());
    }

    reap_workers();
  }
}

void Server::accept_loop() {
  log::info("Accepting connections");
  for (auto connection : listener_.incoming()) {
    if (!connection) {
      const auto &error = connection.error();
      if (
        error.kind() == net::error::ErrorKind::Interrupted ||
        error.kind() == net::error::ErrorKind::ConnectionAborted ||
        error.kind() == net::error::ErrorKind::WouldBlock
      ) {
        log::warn("Transient accept failure: {}", error);
        continue;
      }
      log::error("Failed to accept connection: {}", error);
      break;
    }

    auto &[stream, address] = *connection;
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::jthread worker(
      [this, stream = std::move(stream), address, done] mutable {
        try {
          handle_client(std::move(stream), address);
        } catch (const std::exception &e) {
          log::error("Error handling client {}: {}", address, e.what());
        } catch (...) {
          log::error("Unknown error handling client {}", address);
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
  const auto client = std::make_shared<SocketClient>(
    std::move(stream), address
  );

  log::info("Accepted connection from {}", address);
  heartbeat_.connect(client);

  try {
    serve(client, client->stream());
  } catch (const std::exception &e) {
    log::error("Error while handling {}: {}", client->name(), e.what());
  } catch (...) {
    log::error("Unknown error while handling {}", client->name());
  }

  log::debug("EOF from {}", address);
  heartbeat_.disconnect(*client);
  acks_.forget(*client);
  errors_.forget(*client);
  deliver(acks_, lobbies_.handle_disconnect(client));
  log::info("Connection closed from {}", address);
}

void Server::serve(
  const std::shared_ptr<Client> &client, net::TcpStream &stream
) {
  const auto on_message =
    [&](const std::string &raw, const proto::Message &message) {
      heartbeat_.touch(*client);
      log::debug("<- {}: {}", client->name(), printable(raw));
      deliver(acks_, dispatch(lobbies_, acks_, client, message));
    };

  // Returns Break when the client has sent too many erroneous messages and
  // must be disconnected.
  const auto on_error = [&](const proto::RejectCode &reject) {
    deliver(acks_, {{.recipient = client, .message = proto::Reject{reject}}});
    if (errors_.record(*client) == watchdog::ErrorTracker::Limit::Exceeded) {
      log::warn(
        "{}: too many erroneous messages, disconnecting", client->name()
      );
      client->close();
      return utils::ControlFlow::Break;
    }
    return utils::ControlFlow::Continue;
  };

  std::string line;
  line.reserve(proto::MAX_LINE + 1);
  net::TcpIostream iostream{stream};

  for (const auto line_rng : iostream | std::views::lazy_split('\n')) {
    // Read one byte past the protocol limit so an exactly-limit line is
    // accepted while an overlong one is detected without buffering it.
    line.assign_range(line_rng | std::views::take(proto::MAX_LINE + 1));

    if (line.empty()) {
      continue;
    }

    if (line.size() > proto::MAX_LINE) {
      log::warn("{}: too long input, rejecting", client->name());
      if (on_error(proto::RejectCode::BadSyntax) == utils::ControlFlow::Break) {
        break;
      }
    } else if (auto message = serde::deserialize<proto::Message>(line)) {
      on_message(line, *message);
    } else {
      log::warn("{}: malformed input, rejecting", client->name());
      if (on_error(proto::RejectCode::BadSyntax) == utils::ControlFlow::Break) {
        break;
      }
    }
  }
}

} // namespace server
