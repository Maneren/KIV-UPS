#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <net/line_reader.hpp>
#include <net/stream.hpp>
#include <span>
#include <string>
#include <string_view>

namespace net {

namespace {

constexpr std::size_t READ_BUFFER_SIZE = 512;

} // namespace

LineReader::LineReader(const TcpStream &stream, const std::size_t max_size)
    : stream_(stream), max_size_(max_size) {}

void LineReader::append(const std::string_view piece) {
  if (line_.size() > max_size_) {
    return;
  }
  const auto limit = max_size_ == std::numeric_limits<std::size_t>::max()
                       ? max_size_
                       : max_size_ + 1;
  const auto room = limit - line_.size();
  line_.append(piece.substr(0, std::min(piece.size(), room)));
}

std::optional<std::string_view> LineReader::read_line() {
  line_.clear();

  while (true) {
    const auto newline = buffer_.find('\n', offset_);
    if (newline != std::string::npos) {
      append(std::string_view(buffer_).substr(offset_, newline - offset_));
      offset_ = newline + 1;
      if (offset_ == buffer_.size()) {
        buffer_.clear();
        offset_ = 0;
      }
      return std::string_view{line_};
    }

    if (offset_ < buffer_.size()) {
      append(std::string_view(buffer_).substr(offset_));
    }
    buffer_.clear();
    offset_ = 0;

    std::array<char, READ_BUFFER_SIZE> chunk{};
    const auto got = stream_.read(std::span(chunk));
    if (!got || *got == 0) {
      if (line_.empty()) {
        return std::nullopt;
      }
      return std::string_view{line_};
    }
    buffer_.assign(chunk.data(), *got);
  }
}

} // namespace net
