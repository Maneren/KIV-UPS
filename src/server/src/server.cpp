#include <array>
#include <chrono>
#include <exception>
#include <format>
#include <memory>
#include <mutex>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <net/tcp_iostream.hpp>
#include <proto/message.hpp>
#include <server/ack_tracker.hpp>
#include <server/error_tracker.hpp>
#include <server/lobby.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <utils/control.hpp>
#include <utils/match.hpp>
#include <utils/serde.hpp>
#include <variant>

namespace server {
namespace {

constexpr auto WATCHDOG_INTERVAL = std::chrono::seconds(1);

// A serialized frame without its trailing newline, for logging.
std::string_view wire_line(const std::string_view frame) {
  return frame.substr(0, frame.size() - 1);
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
    log::debug("-> {}: {}", name(), wire_line(frame));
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

// Messages the client answers with an ACK. Replies to its own requests are not
// acknowledged, nor are the sender's own moves, which are answered by an ACK.
bool requires_ack(const proto::Message &message) {
  return std::holds_alternative<proto::GameStart>(message) ||
         std::holds_alternative<proto::GameOver>(message) ||
         std::holds_alternative<proto::Resume>(message) ||
         std::holds_alternative<proto::Place>(message) ||
         std::holds_alternative<proto::Move>(message) ||
         std::holds_alternative<proto::Ping>(message);
}

void deliver(watchdog::AckTracker &acks, const Deliveries &deliveries) {
  const auto now = watchdog::Clock::now();
  for (const auto &[recipient, message] : deliveries) {
    if (requires_ack(message)) {
      acks.expect(*recipient, now);
    }
    recipient->send(message);
  }
}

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
        return lobbies.handle_reconnect(client, reconnect);
      },
      [&](const proto::Ack & /*ack*/) {
        acks.acknowledge(*client);
        return Deliveries{};
      },
      [&](const proto::Place &place) {
        return lobbies.handle_place(client, place);
      },
      [&](const proto::Move &move) {
        return lobbies.handle_move(client, move);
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

void Server::run() {
  std::jthread const watchdog([this](const std::stop_token &stop) {
    while (!stop.stop_requested()) {
      std::this_thread::sleep_for(WATCHDOG_INTERVAL);
      const auto now = watchdog::Clock::now();
      for (const auto &ping : heartbeat_.due(now)) {
        try {
          deliver(acks_, {ping});
        } catch (const std::exception &e) {
          log::warn("Failed to ping {}: {}", ping.recipient->name(), e.what());
        }
      }
      acks_.check_and_mark_afk(now);
      try {
        deliver(acks_, lobbies_.expire_disconnected(now));
      } catch (const std::exception &e) {
        log::warn("Failed to expire disconnected sessions: {}", e.what());
      }
    }
  });

  log::info("Accepting connections");
  for (auto connection : listener_.incoming()) {
    if (!connection) {
      log::error("Failed to accept connection: {}", connection.error());
      break;
    }

    auto &[stream, address] = *connection;
    pool_.spawn([this, stream = std::move(stream), address] mutable {
      try {
        handle_client(std::move(stream), address);
      } catch (const std::exception &e) {
        log::error("Error handling client {}: {}", address, e.what());
      }
    });
  }
}

void Server::handle_client(
    net::TcpStream stream, const net::SocketAddr &address
) {
  const auto client =
      std::make_shared<SocketClient>(std::move(stream), address);

  log::info("Accepted connection from {}", address);
  heartbeat_.connect(client);

  const auto on_message = [&](const std::string &raw,
                              const proto::Message &message) {
    heartbeat_.touch(*client);
    log::debug("<- {}: {}", client->name(), raw);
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
  line.reserve(proto::MAX_LINE);
  net::TcpIostream iostream{client->stream()};

  for (auto line_rng : iostream | std::views::lazy_split('\n')) {
    // Read the line into the buffer, but don't read past the maximum line
    // length.
    line.assign_range(line_rng | std::views::take(proto::MAX_LINE));

    if (line.empty()) {
      continue;
    }

    if (line.size() == proto::MAX_LINE) {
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

  log::debug("EOF from {}", address);
  heartbeat_.disconnect(*client);
  acks_.forget(*client);
  errors_.forget(*client);
  deliver(acks_, lobbies_.handle_disconnect(client));
  log::info("Connection closed from {}", address);
}

} // namespace server
