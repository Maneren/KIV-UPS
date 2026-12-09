#include <server/log.hpp>

namespace server::log {

// A serialized frame without its trailing newline, for logging.
std::string_view wire_line(std::string_view frame) {
  return frame.empty() || frame.back() != '\n'
           ? frame
           : frame.substr(0, frame.size() - 1);
}

// Replaces control characters so client-supplied text cannot forge log lines.
std::string printable(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    out.push_back(std::iscntrl(static_cast<unsigned char>(c)) != 0 ? '?' : c);
  }
  return out;
}

} // namespace server::log
