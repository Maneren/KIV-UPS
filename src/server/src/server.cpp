#include <exception>
#include <format>
#include <server/server.hpp>
#include <utils/match.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <memory>
#include <mutex>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <optional>
#include <print>
#include <proto/message.hpp>
#include <server/lobby.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <utils/serde.hpp>
#include <variant>
#include <vector>

namespace server {
namespace {

constexpr std::size_t READ_BUFFER_SIZE = 128;

class SocketClient : public Client {
public:
  explicit SocketClient(net::TcpStream stream) : stream_(std::move(stream)) {}

  void send(const proto::Message &message) override {
    const std::scoped_lock lock(write_mutex_);
    const auto frame = serde::serialize(message);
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
  std::mutex write_mutex_;
};

void dispatch(
    LobbyManager &lobbies,
    const std::shared_ptr<Client> &client,
    const proto::Message &message
) {
  match::match(
      message,
      [&](const proto::Login &login) { lobbies.handle_login(client, login); },
      [&](const proto::Place &place) { lobbies.handle_place(client, place); },
      [&](const proto::Move &move) { lobbies.handle_move(client, move); },
      [&](const proto::Leave & /*leave*/) { lobbies.handle_leave(*client); },
      [&](const proto::ListLobbies & /*list*/) { lobbies.handle_list(client); },
      [&](const auto &) {
        client->send(proto::Reject{.code = proto::RejectCode::BadState});
      }
  );
}

// Read and parse all messages from a buffer.
//
// Returns a vector of messages and/or error codes. If the buffer is empty,
// returns an empty vector.
std::vector<std::variant<proto::Message, proto::RejectCode>>
read_messages(std::string &buffer) {
  std::vector<std::variant<proto::Message, proto::RejectCode>> messages;

  bool exhausted = false;
  while (!exhausted) {
    match::match(
        proto::take_frame(buffer),
        [&](const proto::IncompleteFrame & /*frame*/) { exhausted = true; },
        [&](const proto::DroppedFrame & /*frame*/) {
          messages.emplace_back(proto::RejectCode::BadSyntax);
        },
        [&](const proto::Frame &frame) {
          if (auto message = serde::deserialize<proto::Message>(frame.data)) {
            messages.emplace_back(std::move(*message));
          }

          messages.emplace_back(proto::RejectCode::BadSyntax);
        }
    );
  }

  return messages;
}

} // namespace

Server::Server(net::TcpListener listener) : listener_(std::move(listener)) {}

void Server::run() {
  for (auto connection : listener_.incoming()) {
    if (!connection) {
      std::println(
          std::cerr, "Failed to accept connection: {}", connection.error()
      );
      break;
    }

    auto &[stream, address] = *connection;
    pool_.spawn([this, stream = std::move(stream), address] mutable {
      try {
        handle_client(std::move(stream), address);
      } catch (const std::exception &e) {
        std::println(
            std::cerr, "Error handling client {}: {}", address, e.what()
        );
      }
    });
  }
}

void Server::handle_client(
    net::TcpStream stream, const net::SocketAddr &address
) {
  const auto client = std::make_shared<SocketClient>(std::move(stream));

  std::println("Accepted connection from {}", address);

  std::string buffer;
  std::array<char, READ_BUFFER_SIZE> chunk{};

  while (true) {
    const auto read_result = client->stream().read(std::span{chunk});
    if (!read_result) {
      std::println("Failed to read from {}: {}", address, read_result.error());
      break;
    }

    if (*read_result == 0) {
      break;
    }

    buffer.append(chunk.data(), *read_result);

    for (const auto &message : read_messages(buffer)) {
      match::match(
          message,
          [&](const proto::Message &message) {
            dispatch(lobbies_, client, message);
          },
          [&](const proto::RejectCode &reject) {
            client->send(proto::Reject{reject});
          }
      );
    }
  }

  lobbies_.handle_leave(*client);
  std::println("Connection closed from {}", address);
}

} // namespace server
