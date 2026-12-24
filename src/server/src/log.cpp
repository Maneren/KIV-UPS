#include <server/log.hpp>

namespace server::log {

// Replaces control characters so client-supplied text cannot forge log lines.
std::string printable(std::string_view text) {
  if (text.empty()) {
    return {};
  }

  const auto stripped = text.back() == '\n' ? text.substr(0, text.size() - 1)
                                            : text;

  std::string out;
  out.reserve(stripped.size());
  for (const char c : stripped) {
    out.push_back(std::iscntrl(static_cast<unsigned char>(c)) != 0 ? '?' : c);
  }
  return out;
}

} // namespace server::log
