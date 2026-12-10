#pragma once

#include <cstddef>
#include <expected>
#include <generator>
#include <memory>
#include <net/error.hpp>
#include <proto/message.hpp>
#include <server/connection.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <utils/serde.hpp>
#include <vector>

namespace test_support {

// A transport double that records frames instead of writing to a socket.
class FakeConnection : public server::Connection {
public:
  explicit FakeConnection(std::string name = "seat", bool fails = false)
      : name_(std::move(name)), fails_(fails) {}

  [[nodiscard]] std::string_view name() const override { return name_; }

  net::error::result<void> send(std::string_view frame) override {
    if (fails_) {
      return std::unexpected(net::error::Os{});
    }
    sent_frames_.emplace_back(frame);
    return {};
  }

  std::generator<server::IncomingFrame>
  frames(std::size_t /*max_size*/) override {
    co_return;
  }

  void close() override { closed_ = true; }

  [[nodiscard]] const std::vector<std::string> &sent_frames() const {
    return sent_frames_;
  }

  [[nodiscard]] bool is_closed() const { return closed_; }

  [[nodiscard]] std::vector<proto::Message> sent_messages() const {
    std::vector<proto::Message> out;
    out.reserve(sent_frames_.size());
    for (const auto &frame : sent_frames_) {
      if (auto message = serde::deserialize<proto::Message>(frame)) {
        out.push_back(std::move(*message));
      }
    }
    return out;
  }

private:
  std::string name_;
  bool fails_;
  std::vector<std::string> sent_frames_;
  bool closed_ = false;
};

using FakeConnectionPtr = std::shared_ptr<FakeConnection>;

inline FakeConnectionPtr
make_connection(std::string name = "seat", bool fails = false) {
  return std::make_shared<FakeConnection>(std::move(name), fails);
}

} // namespace test_support
