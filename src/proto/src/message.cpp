#include <hive/types.hpp>
#include <proto/message.hpp>

namespace proto {

bool requires_ack(const Message &message) {
  return std::visit(
    [](const auto &msg) {
      return std::remove_cvref_t<decltype(msg)>::ACK_REQUIRED;
    },
    message
  );
}

} // namespace proto
