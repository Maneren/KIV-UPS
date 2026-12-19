#pragma once

namespace net {

class FileDescriptor {
  int fd;
  constexpr static int INVALID_FD = -1;

public:
  FileDescriptor();
  explicit FileDescriptor(int fd);
  ~FileDescriptor();

  FileDescriptor(const FileDescriptor &) = delete;
  FileDescriptor &operator=(const FileDescriptor &) = delete;

  FileDescriptor(FileDescriptor &&other) noexcept;
  FileDescriptor &operator=(FileDescriptor &&other) noexcept;

  void close() noexcept;

  /// Release ownership without closing. Returns the raw fd, or -1.
  [[nodiscard]] int release() noexcept;

  [[nodiscard]] int raw() const noexcept { return fd; }
};

} // namespace net
