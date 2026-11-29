#include <server/server.h>

#include <array>
#include <cstddef>
#include <iostream>
#include <memory>
#include <mutex>
#include <net/listener.h>
#include <net/socket_addr.h>
#include <net/stream.h>
#include <optional>
#include <print>
#include <proto/message.h>
#include <server/lobby.h>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <utils/serde.h>
#include <variant>

namespace server {
namespace {

constexpr std::size_t READ_BUFFER_SIZE = 4096;

class SocketClient : public Client {
public:
  explicit SocketClient(net::TcpStream stream) : stream_(std::move(stream)) {}

  void send(const proto::Message &message) override {
    const std::scoped_lock lock(write_mutex_);
    const auto frame = serde::serialize(message);
    const auto written = stream_.write_all(std::as_bytes(std::span{frame}));
    if (!written) {
      return;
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
  std::visit(
      [&](const auto &body) {
        using T = std::decay_t<decltype(body)>;

        if constexpr (std::is_same_v<T, proto::Login>) {
          lobbies.handle_login(client, body);
        } else if constexpr (std::is_same_v<T, proto::Place>) {
          lobbies.handle_place(client, body);
        } else if constexpr (std::is_same_v<T, proto::Move>) {
          lobbies.handle_move(client, body);
        } else if constexpr (std::is_same_v<T, proto::Leave>) {
          lobbies.handle_leave(*client);
        } else if constexpr (std::is_same_v<T, proto::ListLobbies>) {
          lobbies.handle_list(client);
        } else {
          client->send(
              proto::Message{proto::Reject{.code = proto::RejectCode::BadState}}
          );
        }
      },
      message
  );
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
      handle_client(std::move(stream), address);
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

    while (true) {
      auto taken = proto::take_frame(buffer);

      if (std::holds_alternative<proto::IncompleteFrame>(taken)) {
        break;
      }

      if (std::holds_alternative<proto::DroppedFrame>(taken)) {
        client->send(
            proto::Message{proto::Reject{.code = proto::RejectCode::BadSyntax}}
        );
        continue;
      }

      auto message = serde::deserialize<proto::Message>(
          std::get<proto::Frame>(taken).frame
      );
      if (!message) {
        client->send(
            proto::Message{proto::Reject{.code = proto::RejectCode::BadSyntax}}
        );
        continue;
      }

      dispatch(lobbies_, client, *message);
    }
  }

  lobbies_.handle_leave(*client);
  std::println("Connection closed from {}", address);
}

} // namespace server
