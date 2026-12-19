#include <net/file_descriptor.hpp>
#include <unistd.h>
#include <utility>

namespace net {

FileDescriptor::FileDescriptor() : fd(INVALID_FD) {}
FileDescriptor::FileDescriptor(int fd) : fd(fd) {}
FileDescriptor::~FileDescriptor() { close(); }

FileDescriptor::FileDescriptor(FileDescriptor &&other) noexcept
    : fd(other.release()) {}

int FileDescriptor::release() noexcept { return std::exchange(fd, INVALID_FD); }

FileDescriptor &FileDescriptor::operator=(FileDescriptor &&other) noexcept {
  if (this != &other) {
    close();
    fd = other.release();
  }
  return *this;
}

void FileDescriptor::close() noexcept {
  if (fd != INVALID_FD) {
    ::close(fd);
    fd = INVALID_FD;
  }
}

} // namespace net
