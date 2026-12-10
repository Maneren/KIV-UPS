#include <array>
#include <cstddef>
#include <exception>
#include <gtest/gtest.h>
#include <net/ip_addr.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <thread>

namespace net {

namespace {

constexpr std::array<std::byte, 4> out{
  std::byte{1},
  std::byte{2},
  std::byte{3},
  std::byte{4},
};

} // namespace

TEST(StreamTest, LocalAddrAndExactTransfer) {
  const SocketAddr bind_addr = SocketAddrV4(Ipv4Addr::localhost(), 0);
  const auto listener = TcpListener::bind(bind_addr).value();
  const auto server_addr = listener.local_addr().value();
  ASSERT_NE(server_addr.port(), 0);

  std::exception_ptr server_error;
  std::jthread server([&] {
    try {
      auto [stream, peer] = listener.accept().value();
      std::array<std::byte, out.size()> buf{};
      stream.read_exact(buf).value();
      stream.write_all(buf).value();
    } catch (...) {
      server_error = std::current_exception();
    }
  });

  const auto client = TcpStream::connect(server_addr).value();
  ASSERT_TRUE(client.peer_addr().has_value());
  ASSERT_TRUE(client.set_nodelay(true).has_value());
  ASSERT_TRUE(client.nodelay().value());

  ASSERT_TRUE(client.write_all(out).has_value());
  std::array<std::byte, out.size()> back{};
  ASSERT_TRUE(client.read_exact(back).has_value());
  EXPECT_EQ(back, out);

  server.join();
  if (server_error) {
    std::rethrow_exception(server_error);
  }
}

} // namespace net
