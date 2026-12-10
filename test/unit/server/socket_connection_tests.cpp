#include <atomic>
#include <bits/chrono.h>
#include <chrono>
#include <gtest/gtest.h>
#include <net/ip_addr.hpp>
#include <net/listener.hpp>
#include <net/socket_addr.hpp>
#include <net/stream.hpp>
#include <server/socket_connection.hpp>
#include <string>
#include <thread>
#include <utility>

namespace {

using namespace std::chrono_literals;

// Regression test for the blocking watchdog: send() must only enqueue, never
// wait for the peer to read.
TEST(SocketConnectionTest, SendDoesNotBlockOnStalledPeer) {
  const net::SocketAddr bind_addr = net::SocketAddrV4(
    net::Ipv4Addr::localhost(), 0
  );
  const auto listener = net::TcpListener::bind(bind_addr).value();
  const auto server_addr = listener.local_addr().value();

  const auto client = net::TcpStream::connect(server_addr).value();
  auto [stream, peer] = listener.accept().value();

  // Keep the kernel from absorbing the whole frame so a naive blocking send()
  // would be stuck in write().
  ASSERT_TRUE(stream.socket().setopt(SOL_SOCKET, SO_SNDBUF, 4096).has_value());

  server::SocketConnection connection(std::move(stream), peer);

  const std::string frame(512UZ * 1024UZ, 'x');
  std::atomic<bool> returned = false;
  std::thread sender([&] {
    [[maybe_unused]] const auto sent = connection.send(frame);
    returned.store(true);
  });

  const auto deadline = std::chrono::steady_clock::now() + 500ms;
  while (!returned.load() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(5ms);
  }

  const bool was_blocked = !returned.load();
  if (was_blocked) {
    connection.close(); // unblock a stuck send before joining
  }
  sender.join();

  EXPECT_FALSE(was_blocked) << "send() blocked on a peer that is not reading";
}

} // namespace
