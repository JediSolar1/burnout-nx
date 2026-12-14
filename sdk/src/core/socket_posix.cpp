#include <rex/net/socket.h>
#include <rex/platform.h>

static_assert(REX_PLATFORM_LINUX || REX_PLATFORM_MAC, "This file is POSIX-only");

#include <cerrno>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#if defined(__SWITCH__)
#include <switch.h>
#endif

namespace rex::net {

int socket_close(SocketHandle handle) {
  return close(static_cast<int>(handle));
}

int socket_ioctl(SocketHandle handle, uint32_t cmd, uint8_t* arg) {
  return ioctl(static_cast<int>(handle), cmd, arg);
}

// burnout-nx MP-B: errno as the Winsock code the guest reads from WSAGetLastError.
uint32_t last_error_wsa() {
  switch (errno) {
    case EINTR: return 10004;
    case EBADF: return 10009;
    case EACCES: return 10013;
    case EFAULT: return 10014;
    case EINVAL: return 10022;
    case EMFILE: return 10024;
    case EAGAIN: return 10035;  // EWOULDBLOCK
    case EINPROGRESS: return 10036;
    case EALREADY: return 10037;
    case ENOTSOCK: return 10038;
    case EMSGSIZE: return 10040;
    case EADDRINUSE: return 10048;
    case EADDRNOTAVAIL: return 10049;
    case ENETDOWN: return 10050;
    case ENETUNREACH: return 10051;
    case ECONNABORTED: return 10053;
    case ECONNRESET: return 10054;
    case ENOBUFS: return 10055;
    case EISCONN: return 10056;
    case ENOTCONN: return 10057;
    case ETIMEDOUT: return 10060;
    case ECONNREFUSED: return 10061;
    case EHOSTUNREACH: return 10065;
    default: return errno ? 10022 : 0;
  }
}

int socket_set_nonblocking(SocketHandle handle, bool on) {
  const int fd = static_cast<int>(handle);
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) return -1;
  return fcntl(fd, F_SETFL, on ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK));
}

int socket_bytes_waiting(SocketHandle handle) {
  int waiting = 0;
  if (ioctl(static_cast<int>(handle), FIONREAD, &waiting) != 0) return -1;
  return waiting;
}

bool socket_service_start() {
#if defined(__SWITCH__)
  // The log sink may already have started it (log_network); a second socketInitialize fails, so ask first.
  static const bool ok = [] {
    const Result rc = socketInitializeDefault();
    return R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
  }();
  return ok;
#else
  return true;
#endif
}

}  // namespace rex::net
