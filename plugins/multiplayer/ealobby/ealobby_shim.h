// burnout-nx MP-B 0.1.0 (2026-12-06): the operating system that Xerenge's ealobby server expects (BSD sockets,
// poll, a steady clock, a random source), made of the plugin host's calls (bnx_plugin.h: net_*, time_ms, random).
// The plugin has no system socket headers: these declarations are the only ones in ealobby's namespace, so the
// server's unchanged calls (socket, bind, poll, ...) land here. One thread (the room's task) uses them.
#pragma once

#include <bnx_runtime.h>

#include <cerrno>
#include <cstdarg>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ratio>
#include <string>
#include <vector>

#ifndef EWOULDBLOCK
#define EWOULDBLOCK EAGAIN
#endif
#ifndef EINPROGRESS
#define EINPROGRESS 115
#endif

namespace ealobby {

// The host's steady clock (std::chrono::steady_clock needs the system's).
struct Clock {
  using rep = int64_t;
  using period = std::milli;
  using duration = std::chrono::duration<rep, period>;
  using time_point = std::chrono::time_point<Clock>;
  static constexpr bool is_steady = true;
  static time_point now() { return time_point(duration(int64_t(g_bnx_host->time_ms(g_bnx_host)))); }
};

// As server.h has it: a descriptor (here the host's handle, >= 0); -1 means none.
using SocketHandle = std::intptr_t;

namespace shim {

using socklen_t = int;
using ssize_t = std::ptrdiff_t;

struct in_addr {
  uint32_t s_addr;
};
struct sockaddr {
  uint16_t sa_family;
  char sa_data[14];
};
struct sockaddr_in {
  uint16_t sin_family;
  uint16_t sin_port;  // network order
  in_addr sin_addr;   // network order
  char sin_zero[8];
};
struct ip_mreq {
  in_addr imr_multiaddr;
  in_addr imr_interface;
};
struct pollfd {
  SocketHandle fd;
  short events;
  short revents;
};

constexpr int AF_INET = 2;
constexpr int SOCK_STREAM = 1;
constexpr int SOCK_DGRAM = 2;
constexpr int SOL_SOCKET = 0xFFFF;
constexpr int SO_REUSEADDR = 0x0004;
#define SO_REUSEPORT SO_REUSEPORT_SHIM
constexpr int SO_REUSEPORT_SHIM = 0x0200;
constexpr int SO_BROADCAST = 0x0020;
constexpr int SO_ERROR = 0x1007;
constexpr int IPPROTO_IP = 0;
constexpr int IPPROTO_TCP = 6;
constexpr int TCP_NODELAY = 1;
constexpr int IP_ADD_MEMBERSHIP = 12;
constexpr int IP_MULTICAST_LOOP = 11;
constexpr int MSG_NOSIGNAL = 0;
constexpr int SHUT_RDWR = 2;
constexpr uint32_t INADDR_ANY = 0;
constexpr uint32_t INADDR_LOOPBACK = 0x7F000001u;
constexpr uint32_t INADDR_BROADCAST = 0xFFFFFFFFu;
constexpr int INET_ADDRSTRLEN = 16;
constexpr short POLLIN = 0x0001;
constexpr short POLLOUT = 0x0004;
constexpr short POLLERR = 0x0008;
constexpr short POLLHUP = 0x0010;

inline uint16_t htons(uint16_t v) { return uint16_t((v >> 8) | (v << 8)); }
inline uint16_t ntohs(uint16_t v) { return htons(v); }
inline uint32_t htonl(uint32_t v) {
  return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}
inline uint32_t ntohl(uint32_t v) { return htonl(v); }

int inet_pton(int family, const char* text, void* out);
const char* inet_ntop(int family, const void* address, char* out, socklen_t size);

SocketHandle socket(int family, int type, int protocol);
int setsockopt(SocketHandle s, int level, int name, const char* value, socklen_t size);
int getsockopt(SocketHandle s, int level, int name, char* value, socklen_t* size);
int bind(SocketHandle s, const sockaddr* address, socklen_t size);
int listen(SocketHandle s, int backlog);
SocketHandle accept(SocketHandle s, sockaddr* address, socklen_t* size);
int connect(SocketHandle s, const sockaddr* address, socklen_t size);
ssize_t send(SocketHandle s, const void* data, size_t size, int flags);
ssize_t recv(SocketHandle s, void* data, size_t size, int flags);
ssize_t sendto(SocketHandle s, const void* data, size_t size, int flags, const sockaddr* to, socklen_t to_size);
ssize_t recvfrom(SocketHandle s, void* data, size_t size, int flags, sockaddr* from, socklen_t* from_size);
int getsockname(SocketHandle s, sockaddr* address, socklen_t* size);
int shutdown(SocketHandle s, int how);
int poll(pollfd* fds, size_t count, int timeout_ms);

// The server's own platform helpers (server.cpp had one set for Windows and one for POSIX).
using NativeSocket = SocketHandle;
constexpr NativeSocket kInvalidNativeSocket = -1;
using PollFd = pollfd;
using SockLen = socklen_t;
inline NativeSocket ToNative(SocketHandle handle) { return handle; }
inline SocketHandle FromNative(NativeSocket socket) { return socket; }
int LastSocketError();
inline bool WouldBlock(int code) { return code == EAGAIN || code == EWOULDBLOCK; }
inline bool Interrupted(int code) { return code == EINTR; }
std::string SocketErrorString(int code);
void CloseNative(NativeSocket socket);
inline bool SetNonBlocking(NativeSocket) { return true; }  // the host's sockets are all non-blocking
inline int PollWait(std::vector<PollFd>& fds, int timeout_ms) { return poll(fds.data(), fds.size(), timeout_ms); }
inline PollFd MakePollFd(SocketHandle handle, short events) { return PollFd{handle, events, 0}; }

// Text to numbers without the C library's locale and errno (newlib's need thread data a plugin has not): the
// forms the server uses. ShimScanf knows %u, %lu, %<width>s, spaces (any run of white space) and literal characters.
int ShimScanf(const char* text, const char* format, ...);
unsigned long ShimStrtoul(const char* text, char** end, int base);
inline unsigned long ShimStoul(const std::string& text, std::size_t* = nullptr, int base = 10) {
  return ShimStrtoul(text.c_str(), nullptr, base);
}
inline int ShimStoi(const std::string& text) {
  const char* p = text.c_str();
  while (*p == ' ') ++p;
  const bool negative = *p == '-';
  if (*p == '-' || *p == '+') ++p;
  const long v = long(ShimStrtoul(p, nullptr, 10));
  return int(negative ? -v : v);
}

// "\xNN" and its terminator (aries.cpp's Printable): the plugin's C library has no snprintf.
inline void ShimHexByte(char out[5], unsigned char c) {
  static const char digits[] = "0123456789ABCDEF";
  out[0] = '\\';
  out[1] = 'x';
  out[2] = digits[c >> 4];
  out[3] = digits[c & 0xF];
  out[4] = 0;
}

// This console's address, for getsockname (the address a client reached the room at).
void SetSelfAddress(uint32_t network_order);
// On: who connects from outside a home network's addresses is dropped at once, and so are their datagrams.
void SetHomeOnly(bool on);
bool HomeAddress(uint32_t network_order);
// A random 32 bits (std::random_device needs the system's).
inline uint32_t RandomWord() { return uint32_t(g_bnx_host->random(g_bnx_host)); }

}  // namespace shim

using namespace shim;

}  // namespace ealobby
