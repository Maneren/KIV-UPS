#include <cstddef>
#include <optional>
#include <proto/message.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace proto {

namespace {

template <std::size_t I = 0>
std::optional<Message>
parse_message(std::string_view keyword, std::string_view payload) {
  if constexpr (I < std::variant_size_v<Message>) {
    using T = std::variant_alternative_t<I, Message>;
    // Try the next alternative when the keyword does not match.
    if (keyword != T::KEYWORD) {
      return parse_message<I + 1>(keyword, payload);
    }
    auto result = deserialize<T>(payload);
    if (!result.has_value()) {
      return std::nullopt;
    }
    return Message{std::move(*result)};
  } else {
    return std::nullopt;
  }
}

} // namespace

bool requires_ack(const Message &message) {
  return std::visit(
    []<typename T>(const T &) { return T::ACK_REQUIRED; }, message
  );
}

std::string serialize(const Message &message) {
  std::string out{MAGIC};
  wire::write_sep(out);
  // Let the active alternative write its keyword and fields.
  std::visit([&](const auto &m) { wire::write_value(m, out); }, message);
  out.push_back('\n');
  return out;
}

template <> std::optional<Message> deserialize<Message>(std::string_view data) {
  if (data.empty() || data.back() != '\n') {
    return std::nullopt;
  }
  // The size limit covers the whole frame, excluding the trailing newline.
  if (data.size() - 1 > MAX_MESSAGE_SIZE) {
    return std::nullopt;
  }
  if (!wire::consume(data, MAGIC) || !wire::read_sep(data)) {
    return std::nullopt;
  }
  // Strip the trailing newline before decoding the command payload.
  data.remove_suffix(1);
  if (data.empty()) {
    return std::nullopt;
  }
  const auto word = data.substr(0, data.find(SEPARATOR));
  return parse_message(word, data);
}

} // namespace proto
