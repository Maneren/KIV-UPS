#include <cerrno>
#include <net/error.hpp>
#include <string>
#include <string_view>
#include <utility>

namespace net::error {

SimpleMessage::SimpleMessage(ErrorKind kind, std::string msg) noexcept
    : kind{kind}, msg{std::move(msg)} {}

ErrorKind IoError::kind() const {
  return visit(
    [](const Os &os) { return from_errno(os.code); },
    [](const Simple &simple) { return simple.kind; },
    [](const SimpleMessage &simple) { return simple.kind; }
  );
}

std::string_view to_string(error::ErrorKind kind) {
  switch (kind) {
  case ErrorKind::AddrInUse:
    return "address in use";
  case ErrorKind::AddrNotAvailable:
    return "address not available";
  case ErrorKind::BrokenPipe:
    return "broken pipe";
  case ErrorKind::ConnectionAborted:
    return "connection aborted";
  case ErrorKind::ConnectionRefused:
    return "connection refused";
  case ErrorKind::ConnectionReset:
    return "connection reset";
  case ErrorKind::Interrupted:
    return "operation interrupted";
  case ErrorKind::InvalidInput:
    return "invalid input parameter";
  case ErrorKind::NotFound:
    return "entity not found";
  case ErrorKind::NotConnected:
    return "not connected";
  case ErrorKind::Other:
    return "other error";
  case ErrorKind::OutOfMemory:
    return "out of memory";
  case ErrorKind::PermissionDenied:
    return "permission denied";
  case ErrorKind::TimedOut:
    return "timed out";
  case ErrorKind::UnexpectedEof:
    return "unexpected end of file";
  case ErrorKind::Unsupported:
    return "unsupported";
  case ErrorKind::WouldBlock:
    return "operation would block";
  case ErrorKind::WriteZero:
    return "write zero";
  }
  std::unreachable();
}

ErrorKind from_errno(int code) {
  switch (code) {
  case EACCES:
  case EPERM:
    return ErrorKind::PermissionDenied;
  case EADDRINUSE:
    return ErrorKind::AddrInUse;
  case EADDRNOTAVAIL:
    return ErrorKind::AddrNotAvailable;
  case EAGAIN:
#if EWOULDBLOCK != EAGAIN
  case EWOULDBLOCK:
#endif
    return ErrorKind::WouldBlock;
  case ECONNABORTED:
    return ErrorKind::ConnectionAborted;
  case ECONNREFUSED:
    return ErrorKind::ConnectionRefused;
  case ECONNRESET:
    return ErrorKind::ConnectionReset;
  case EINTR:
    return ErrorKind::Interrupted;
  case EINVAL:
    return ErrorKind::InvalidInput;
  case ENOENT:
    return ErrorKind::NotFound;
  case ENOMEM:
    return ErrorKind::OutOfMemory;
  case ENOSYS:
#ifdef EOPNOTSUPP
  case EOPNOTSUPP:
#endif
#ifdef ENOTSUP
#if ENOTSUP != EOPNOTSUPP
  case ENOTSUP:
#endif
#endif
    return ErrorKind::Unsupported;
  case ENOTCONN:
    return ErrorKind::NotConnected;
  case EPIPE:
    return ErrorKind::BrokenPipe;
  case ETIMEDOUT:
    return ErrorKind::TimedOut;
  default:
    return ErrorKind::Other;
  }
}

} // namespace net::error
