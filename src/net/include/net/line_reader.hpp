#pragma once

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace net {

class TcpStream;

// Buffers bytes from a TcpStream and yields newline-delimited lines
class LineReader {
public:
  // Lines longer than max_size are truncated to max_size + 1
  explicit LineReader(
    const TcpStream &stream,
    std::size_t max_size = std::numeric_limits<std::size_t>::max()
  );

  [[nodiscard]] std::optional<std::string_view> read_line();

private:
  void append(std::string_view piece);

  const TcpStream &stream_;
  std::size_t max_size_;
  std::string line_;
  std::string buffer_;
  std::size_t offset_ = 0;
};

} // namespace net
