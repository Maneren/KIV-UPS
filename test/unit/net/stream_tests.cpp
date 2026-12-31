#include <array>
#include <cstddef>
#include <exception>
#include <gtest/gtest.h>
#include <net/ip_addr.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <span>
#include <thread>

namespace net {

namespace {

constexpr std::array<std::byte, 4> out{
  std::byte{1},
  std::byte{2},
  std::byte{3},
  std::byte{4},
};

void read_exact(const TcpStream &stream, std::span<std::byte> buf) {
  std::size_t read = 0;
  while (read < buf.size()) {
    const auto chunk = stream.read(buf.subspan(read)).value();
    EXPECT_GT(chunk, 0U);
    read += chunk;
  }
}

void serve_echo(const TcpListener &listener, std::exception_ptr &error) {
  try {
    auto [stream, peer] = listener.accept().value();
    std::array<std::byte, out.size()> buf{};
    read_exact(stream, buf);
    stream.write_all(buf).value();
  } catch (...) {
    error = std::current_exception();
  }
}

void exchange(const SocketAddr &server_addr) {
  const auto client = TcpStream::connect(server_addr).value();
  client.peer_addr().value();

  client.write_all(out).value();
  std::array<std::byte, out.size()> back{};
  read_exact(client, back);
  EXPECT_EQ(back, out);
}

} // namespace

TEST(StreamTest, LocalAddrAndExactTransfer) {
  const SocketAddr bind_addr = SocketAddrV4(Ipv4Addr(127, 0, 0, 1), 0);
  const auto listener = TcpListener::bind(bind_addr).value();
  const auto server_addr = listener.local_addr().value();
  ASSERT_NE(server_addr.port(), 0);

  std::exception_ptr server_error;
  std::jthread server([&] { serve_echo(listener, server_error); });

  exchange(server_addr);

  server.join();
  if (server_error) {
    std::rethrow_exception(server_error);
  }
}

} // namespace net
