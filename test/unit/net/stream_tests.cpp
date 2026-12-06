#include <array>
#include <cstddef>
#include <cstring>
#include <gtest/gtest.h>
#include <latch>
#include <net/ip_addr.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <optional>
#include <print>
#include <span>
#include <string_view>
#include <thread>

namespace net {

const static SocketAddr address = SocketAddr::from_string("127.0.0.1:9999")
                                    .value();

constexpr std::string_view message = "Hello, world!";

namespace {

class StreamTest : public ::testing::Test {
  std::optional<std::jthread> server_thread = std::nullopt;
  std::latch server_latch{1};

protected:
  void wait_for_server() { server_latch.wait(); }

  void SetUp() override {
    server_thread.emplace([&] {
      const auto listener = TcpListener::bind(address).value();

      server_latch.count_down();

      auto result = listener.accept();

      if (!result) {
        std::println("Failed to accept connection");
        ASSERT_TRUE(false);
      }

      auto &[client_stream, client_address] = result.value();

      std::println(
        "Accepted connection from {} on socket {}",
        client_address,
        client_stream.socket().raw_fd()
      );

      std::array<std::byte, message.size()> buffer{};
      std::memcpy(buffer.data(), message.data(), message.size());

      const auto write_result = client_stream.write(
        std::span<std::byte>(buffer)
      );

      if (!write_result) {
        std::println("Failed to write to client: {}", write_result.error());
        ASSERT_TRUE(false);
      }
    });
  };

  void TearDown() override {};
};

} // namespace

TEST_F(StreamTest, ClientConnectsToServer) {
  wait_for_server();

  const auto result = TcpStream::connect(address);

  if (!result) {
    std::println("Failed to connect to server: {}", result.error());
    ASSERT_TRUE(false);
  }

  const auto &stream = result.value();

  std::array<char, 128> buffer{};

  const auto read_result = stream.read(std::span<char>(buffer));

  ASSERT_TRUE(read_result);

  const auto recvd_message = std::string_view(
    buffer.data(), read_result.value()
  );

  std::println("Received message: {}", recvd_message);

  ASSERT_EQ(recvd_message, message);
}

TEST(StreamEphemeralTest, LocalAddrAndExactTransfer) {
  const SocketAddr bind_addr = SocketAddrV4(Ipv4Addr::localhost(), 0);
  const auto listener = TcpListener::bind(bind_addr).value();
  const auto server_addr = listener.local_addr().value();
  ASSERT_NE(server_addr.port(), 0);

  const std::jthread server([&] {
    auto [stream, peer] = listener.accept().value();
    std::array<std::byte, 4> buf{};
    ASSERT_TRUE(stream.read_exact(buf).has_value());
    ASSERT_TRUE(stream.write_all(buf).has_value());
  });

  const auto client = TcpStream::connect(server_addr).value();
  ASSERT_TRUE(client.peer_addr().has_value());
  ASSERT_TRUE(client.set_nodelay(true).has_value());
  ASSERT_TRUE(client.nodelay().value());

  const std::array<std::byte, 4> out{
    std::byte{1},
    std::byte{2},
    std::byte{3},
    std::byte{4},
  };
  ASSERT_TRUE(client.write_all(out).has_value());
  std::array<std::byte, 4> back{};
  ASSERT_TRUE(client.read_exact(back).has_value());
  ASSERT_EQ(back, out);
}

} // namespace net
