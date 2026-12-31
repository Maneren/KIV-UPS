#include <hive/types.hpp>
#include <proto/message.hpp>

namespace proto {

bool requires_ack(const Message &message) {
  return std::visit(
    []<typename T>(const T &) { return T::ACK_REQUIRED; }, message
  );
}

} // namespace proto
