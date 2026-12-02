#include <exception>
#include <format>
#include <functional>
#include <server/ack_tracker.hpp>
#include <server/log.hpp>
#include <server/server.hpp>
#include <utils/match.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <optional>
#include <proto/message.hpp>
#include <server/lobby.hpp>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <utils/serde.hpp>
#include <variant>

namespace server {
namespace {

constexpr std::size_t READ_BUFFER_SIZE = 128;
constexpr auto WATCHDOG_INTERVAL = std::chrono::seconds(1);

// A serialized frame without its trailing newline, for logging.
std::string wire_line(const std::string &frame) {
  return frame.substr(0, frame.size() - 1);
}

class SocketClient : public Client {
public:
  SocketClient(net::TcpStream stream, net::SocketAddr address)
      : stream_(std::move(stream)), address_(std::move(address)) {}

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
         std::holds_alternative<proto::Place>(message) ||
         std::holds_alternative<proto::Move>(message) ||
         std::holds_alternative<proto::Ping>(message);
}

void deliver(AckTracker &acks, const Deliveries &deliveries) {
  for (const auto &[recipient, message] : deliveries) {
    if (requires_ack(message)) {
      acks.expect(*recipient, AckTracker::Clock::now());
    }
    recipient->send(message);
  }
}

Deliveries dispatch(
    LobbyManager &lobbies,
    AckTracker &acks,
    const std::shared_ptr<Client> &client,
    const proto::Message &message
) {
  return match::match(
      message,
      [&](const proto::Login &login) {
        return lobbies.handle_login(client, login);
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

// Read and parse all messages from a buffer.
//
// Removes the messages from the buffer.
void read_messages(
    std::string &buffer,
    std::move_only_function<void(proto::Message)> on_success,
    std::move_only_function<void(proto::RejectCode)> on_error
) {
  bool exhausted = false;
  while (!exhausted) {
    match::match(
        proto::take_frame(buffer),
        [&](const proto::IncompleteFrame & /*frame*/) { exhausted = true; },
        [&](const proto::DroppedFrame & /*frame*/) {
          on_error(proto::RejectCode::BadSyntax);
        },
        [&](const proto::Frame &frame) {
          if (auto message = serde::deserialize<proto::Message>(frame.data)) {
            on_success(*message);
          } else {
            on_error(proto::RejectCode::BadSyntax);
          }
        }
    );
  }
}

} // namespace

Server::Server(net::TcpListener listener) : listener_(std::move(listener)) {}

void Server::run() {
  std::jthread const watchdog([this](const std::stop_token &stop) {
    while (!stop.stop_requested()) {
      std::this_thread::sleep_for(WATCHDOG_INTERVAL);
      const auto now = AckTracker::Clock::now();
      for (const auto &ping : heartbeat_.due(now)) {
        try {
          deliver(acks_, {ping});
        } catch (const std::exception &e) {
          log::warn("Failed to ping {}: {}", ping.recipient->name(), e.what());
        }
      }
      acks_.check_and_mark_afk(now);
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
  heartbeat_.connect(client, AckTracker::Clock::now());

  const auto on_message = [&](const proto::Message &message) {
    heartbeat_.touch(*client, AckTracker::Clock::now());
    log::debug(
        "<- {}: {}", client->name(), wire_line(serde::serialize(message))
    );
    deliver(acks_, dispatch(lobbies_, acks_, client, message));
  };

  const auto on_error = [&](const proto::RejectCode &reject) {
    log::warn("{}: malformed input, rejecting", client->name());
    deliver(acks_, {{.recipient = client, .message = proto::Reject{reject}}});
  };

  // Read a chunk, try to parse it as a message (which removes it from the
  // buffer), and repeat
  std::string buffer;
  std::array<char, READ_BUFFER_SIZE> chunk{};
  while (true) {
    const auto read_result = client->stream().read(std::span{chunk});
    if (!read_result) {
      log::warn("Failed to read from {}: {}", address, read_result.error());
      break;
    }

    if (*read_result == 0) {
      break;
    }

    buffer.append(chunk.data(), *read_result);

    read_messages(buffer, on_message, on_error);
  }

  heartbeat_.disconnect(*client);
  acks_.forget(*client);
  deliver(acks_, lobbies_.handle_disconnect(client));
  log::info("Connection closed from {}", address);
}

} // namespace server
