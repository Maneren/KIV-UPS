#include <algorithm>
#include <format>
#include <optional>
#include <proto/wire.hpp>
#include <string>
#include <string_view>
#include <utils/parse.hpp>

namespace proto::wire {

namespace {

// Printable ASCII excluding space, usable as the first and last name character.
constexpr bool is_name_edge_char(char c) { return c >= '!' && c <= '~'; }

// Printable ASCII including space, for interior name characters.
constexpr bool is_name_char(char c) { return c >= ' ' && c <= '~'; }

// Fixed two-digit prefix, used by the length-prefixed name fields.
std::optional<unsigned> read_fixed2(std::string_view &ctx) {
  if (ctx.size() < 2) {
    return std::nullopt;
  }
  const auto value = utils::parse_number<unsigned>(ctx.substr(0, 2));
  if (!value.has_value()) {
    return std::nullopt;
  }
  ctx.remove_prefix(2);
  return value;
}

} // namespace

bool consume(std::string_view &input, std::string_view prefix) {
  if (!input.starts_with(prefix)) {
    return false;
  }
  input.remove_prefix(prefix.size());
  return true;
}

bool consume(std::string_view &input, char prefix) {
  if (!input.starts_with(prefix)) {
    return false;
  }
  input.remove_prefix(1);
  return true;
}

void write_sep(std::string &out) { out.push_back(SEPARATOR); }

bool read_sep(std::string_view &ctx) { return consume(ctx, SEPARATOR); }

void write_text(std::string &out, std::string_view text) { out.append(text); }

// Length-prefixed name: 2-digit len + raw chars.
void write_name(std::string_view name, std::string &out) {
  out += std::format("{:02}{}", name.size(), name);
}

std::optional<std::string> read_name(std::string_view &ctx) {
  const auto len = read_fixed2(ctx);
  if (!len.has_value() || *len < MIN_NAME_LEN || *len > MAX_NAME_LEN) {
    return std::nullopt;
  }
  if (ctx.size() < *len) {
    return std::nullopt;
  }
  const auto view = ctx.substr(0, *len);
  // Validate all bytes and require printable non-space edges.
  const bool valid_chars = std::ranges::all_of(view, is_name_char) &&
                           is_name_edge_char(view.front()) &&
                           is_name_edge_char(view.back());
  if (!valid_chars) {
    return std::nullopt;
  }
  ctx.remove_prefix(*len);
  return std::string(view);
}

} // namespace proto::wire
