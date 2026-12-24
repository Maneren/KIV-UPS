#pragma once

#include <string>
#include <string_view>

namespace server::log {

// Replaces control characters so client-supplied text cannot forge log lines.
std::string printable(std::string_view text);

} // namespace server::log
