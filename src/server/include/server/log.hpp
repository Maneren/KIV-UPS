#pragma once

#include <cctype>
#include <format>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
#include <utility>

namespace server::log {

// A serialized frame without its trailing newline, for logging.
std::string_view wire_line(std::string_view frame);

// Replaces control characters so client-supplied text cannot forge log lines.
std::string printable(std::string_view text);

// spdlog is built against fmt, so messages are formatted with std::format
// first. This keeps the project's std::formatter specializations in use.
template <typename... Args>
void debug(std::format_string<Args...> fmt, Args &&...args) {
  spdlog::debug(std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void info(std::format_string<Args...> fmt, Args &&...args) {
  spdlog::info(std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void warn(std::format_string<Args...> fmt, Args &&...args) {
  spdlog::warn(std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void error(std::format_string<Args...> fmt, Args &&...args) {
  spdlog::error(std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void critical(std::format_string<Args...> fmt, Args &&...args) {
  spdlog::critical(std::format(fmt, std::forward<Args>(args)...));
}

} // namespace server::log
