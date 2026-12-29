// burnout-nx MP-B 0.1.0 (2026-12-06): ealobby_shim.h's sockets over the plugin host's net_* calls.
#include "ealobby_shim.h"

namespace ealobby::shim {
namespace {

int g_error = 0;           // errno of the last failed call (one thread uses the server)
uint32_t g_self = 0;       // this console, network order
bool g_home_only = false;

// Per handle: the options set before bind, a shutdown that turns the socket into end-of-stream.
struct Pending {
  SocketHandle s = -1;
  uint32_t flags = 0;
  bool shut = false;
};
std::vector<Pending> g_pending;

Pending* Find(SocketHandle s, bool make) {
  for (auto& p : g_pending)
    if (p.s == s) return &p;
  if (!make) return nullptr;
  g_pending.push_back({s, 0, false});
  return &g_pending.back();
}

const BnxHost* H() { return g_bnx_host; }

// A host BNX_NET_E* code as errno; -1 returned as the POSIX call would.
int Fail(int32_t code) {
  switch (code) {
    case BNX_NET_EAGAIN: g_error = EAGAIN; break;
    case BNX_NET_EINPROGRESS: g_error = EINPROGRESS; break;
    case BNX_NET_ECONNREFUSED: g_error = ECONNREFUSED; break;
    case BNX_NET_ETIMEDOUT: g_error = ETIMEDOUT; break;
    case BNX_NET_EUNREACH: g_error = EHOSTUNREACH; break;
    case BNX_NET_ERESET: g_error = ECONNRESET; break;
    case BNX_NET_EINUSE: g_error = EADDRINUSE; break;
    case BNX_NET_EDOWN: g_error = ENETDOWN; break;
    case BNX_NET_EBADF: g_error = EBADF; break;
    default: g_error = EIO; break;
  }
  return -1;
}

void Fill(sockaddr* out, socklen_t* size, uint32_t address, uint16_t port) {
  if (!out) return;
  sockaddr_in in{};
  in.sin_family = uint16_t(AF_INET);
  in.sin_port = htons(port);
  in.sin_addr.s_addr = address;
  const socklen_t room = size ? *size : socklen_t(sizeof(in));
  std::memcpy(out, &in, size_t(room < socklen_t(sizeof(in)) ? room : socklen_t(sizeof(in))));
  if (size) *size = socklen_t(sizeof(in));
}

bool Read(const sockaddr* a, socklen_t size, uint32_t* address, uint16_t* port) {
  if (!a || size < socklen_t(sizeof(sockaddr_in))) return false;
  sockaddr_in in;
  std::memcpy(&in, a, sizeof(in));
  if (in.sin_family != AF_INET) return false;
  *address = in.sin_addr.s_addr;
  *port = ntohs(in.sin_port);
  return true;
}

}  // namespace

void SetSelfAddress(uint32_t network_order) { g_self = network_order; }
void SetHomeOnly(bool on) { g_home_only = on; }
bool HomeAddress(uint32_t network_order) {
  uint8_t b[4];
  std::memcpy(b, &network_order, 4);
  return b[0] == 10 || b[0] == 127 || (b[0] == 172 && (b[1] & 0xF0) == 16) || (b[0] == 192 && b[1] == 168) || (b[0] == 169 && b[1] == 254);
}

unsigned long ShimStrtoul(const char* text, char** end, int base) {
  const char* p = text;
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
  if (*p == '+') ++p;
  if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
  unsigned long v = 0;
  for (;; ++p) {
    int d;
    if (*p >= '0' && *p <= '9') d = *p - '0';
    else if (*p >= 'a' && *p <= 'z') d = *p - 'a' + 10;
    else if (*p >= 'A' && *p <= 'Z') d = *p - 'A' + 10;
    else break;
    if (d >= base) break;
    v = v * unsigned(base) + unsigned(d);
  }
  if (end) *end = const_cast<char*>(p);
  return v;
}

int ShimScanf(const char* text, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
  const char* t = text;
  int assigned = 0;
  for (const char* f = format; *f; ++f) {
    if (space(*f)) {
      while (space(*t)) ++t;
      continue;
    }
    if (*f != '%') {
      if (*t != *f) break;
      ++t;
      continue;
    }
    ++f;
    size_t width = 0;
    while (*f >= '0' && *f <= '9') width = width * 10 + size_t(*f++ - '0');
    bool is_long = false;
    if (*f == 'l') {
      is_long = true;
      ++f;
    }
    if (*f == 'u') {
      while (space(*t)) ++t;
      if (*t < '0' || *t > '9') break;
      char* end = nullptr;
      const unsigned long v = ShimStrtoul(t, &end, 10);
      t = end;
      if (is_long) *va_arg(args, unsigned long*) = v;
      else *va_arg(args, unsigned*) = unsigned(v);
      ++assigned;
    } else if (*f == 's') {
      while (space(*t)) ++t;
      if (!*t) break;
      char* out = va_arg(args, char*);
      size_t n = 0;
      while (*t && !space(*t) && (width == 0 || n < width)) out[n++] = *t++;
      out[n] = 0;
      ++assigned;
    } else {
      break;  // (no other conversion is used)
    }
  }
  va_end(args);
  return assigned;
}

int LastSocketError() { return g_error; }

std::string SocketErrorString(int code) {
  switch (code) {
    case EAGAIN: return "would block";
    case ECONNREFUSED: return "connection refused";
    case ETIMEDOUT: return "timed out";
    case EHOSTUNREACH: return "host unreachable";
    case ECONNRESET: return "connection reset";
    case EADDRINUSE: return "address in use (another lobby on this console or network port taken)";
    case ENETDOWN: return "network down";
    case EBADF: return "bad socket";
    case EINVAL: return "invalid argument";
    default: return "error " + std::to_string(code);
  }
}

int inet_pton(int family, const char* text, void* out) {
  if (family != AF_INET || !text || !out) return 0;
  uint32_t parts[4] = {};
  int n = 0;
  const char* p = text;
  while (n < 4) {
    if (*p < '0' || *p > '9') return 0;
    uint32_t v = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
      v = v * 10 + uint32_t(*p++ - '0');
      if (++digits > 3 || v > 255) return 0;
    }
    parts[n++] = v;
    if (n < 4) {
      if (*p != '.') return 0;
      ++p;
    }
  }
  if (*p) return 0;
  const uint8_t bytes[4] = {uint8_t(parts[0]), uint8_t(parts[1]), uint8_t(parts[2]), uint8_t(parts[3])};
  std::memcpy(out, bytes, 4);  // network order: the first number first
  return 1;
}

const char* inet_ntop(int family, const void* address, char* out, socklen_t size) {
  if (family != AF_INET || !address || !out || size < INET_ADDRSTRLEN) return nullptr;
  const auto* b = static_cast<const uint8_t*>(address);
  const std::string text = std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." +
                           std::to_string(b[3]);
  std::memcpy(out, text.c_str(), text.size() + 1);  // (15 characters at most; size >= 16)
  return out;
}

SocketHandle socket(int family, int type, int) {
  if (family != AF_INET) {
    g_error = EINVAL;
    return -1;
  }
  const int32_t s = H()->net_open(H(), type == SOCK_DGRAM ? BNX_NET_UDP : BNX_NET_TCP);
  if (s < 0) return Fail(s);
  Pending* p = Find(s, true);
  p->flags = 0;
  p->shut = false;
  return s;
}

int setsockopt(SocketHandle s, int level, int name, const char* value, socklen_t size) {
  if (level == SOL_SOCKET && (name == SO_REUSEADDR || name == SO_REUSEPORT_SHIM)) {
    Find(s, true)->flags |= BNX_NET_REUSE;
    return 0;
  }
  if (level == SOL_SOCKET && name == SO_BROADCAST) {
    Find(s, true)->flags |= BNX_NET_BROADCAST;
    return 0;
  }
  if (level == IPPROTO_IP && name == IP_ADD_MEMBERSHIP && value && size >= socklen_t(sizeof(ip_mreq))) {
    ip_mreq m;
    std::memcpy(&m, value, sizeof(m));
    const int32_t r = H()->net_multicast(H(), int32_t(s), m.imr_multiaddr.s_addr, 1);
    return r < 0 ? Fail(r) : 0;
  }
  return 0;  // TCP_NODELAY (the host sets it), IP_MULTICAST_LOOP (the host's default)
}

int getsockopt(SocketHandle s, int level, int name, char* value, socklen_t* size) {
  if (level == SOL_SOCKET && name == SO_ERROR && value && size && *size >= socklen_t(sizeof(int))) {
    const int32_t e = H()->net_error(H(), int32_t(s));
    int code = 0;
    if (e < 0) {
      Fail(e);
      code = g_error;
    }
    std::memcpy(value, &code, sizeof(code));
    *size = socklen_t(sizeof(int));
    return 0;
  }
  g_error = EINVAL;
  return -1;
}

int bind(SocketHandle s, const sockaddr* address, socklen_t size) {
  uint32_t a = 0;
  uint16_t port = 0;
  if (!Read(address, size, &a, &port)) {
    g_error = EINVAL;
    return -1;
  }
  const Pending* p = Find(s, false);
  const int32_t r = H()->net_bind(H(), int32_t(s), a, port, p ? p->flags : 0);
  return r < 0 ? Fail(r) : 0;
}

int listen(SocketHandle s, int backlog) {
  const int32_t r = H()->net_listen(H(), int32_t(s), backlog);
  return r < 0 ? Fail(r) : 0;
}

SocketHandle accept(SocketHandle s, sockaddr* address, socklen_t* size) {
  uint32_t a = 0;
  uint16_t port = 0;
  const int32_t r = H()->net_accept(H(), int32_t(s), &a, &port);
  if (r < 0) return Fail(r);
  if (g_home_only && !HomeAddress(a)) {
    H()->net_close(H(), r);
    return Fail(BNX_NET_EAGAIN);
  }
  Pending* p = Find(r, true);
  p->flags = 0;
  p->shut = false;
  Fill(address, size, a, port);
  return r;
}

int connect(SocketHandle s, const sockaddr* address, socklen_t size) {
  uint32_t a = 0;
  uint16_t port = 0;
  if (!Read(address, size, &a, &port)) {
    g_error = EINVAL;
    return -1;
  }
  const int32_t r = H()->net_connect(H(), int32_t(s), a, port);
  return r < 0 ? Fail(r) : 0;
}

ssize_t send(SocketHandle s, const void* data, size_t size, int) {
  const int32_t r = H()->net_send(H(), int32_t(s), data, uint32_t(size > 0x7FFFFFFF ? 0x7FFFFFFF : size));
  return r < 0 ? Fail(r) : ssize_t(r);
}

ssize_t recv(SocketHandle s, void* data, size_t size, int) {
  if (const Pending* p = Find(s, false); p && p->shut) return 0;  // shut down: the end of the stream
  const int32_t r = H()->net_recv(H(), int32_t(s), data, uint32_t(size > 0x7FFFFFFF ? 0x7FFFFFFF : size));
  return r < 0 ? Fail(r) : ssize_t(r);
}

ssize_t sendto(SocketHandle s, const void* data, size_t size, int, const sockaddr* to, socklen_t to_size) {
  uint32_t a = 0;
  uint16_t port = 0;
  if (!Read(to, to_size, &a, &port)) {
    g_error = EINVAL;
    return -1;
  }
  const int32_t r = H()->net_sendto(H(), int32_t(s), data, uint32_t(size), a, port);
  return r < 0 ? Fail(r) : ssize_t(r);
}

ssize_t recvfrom(SocketHandle s, void* data, size_t size, int, sockaddr* from, socklen_t* from_size) {
  uint32_t a = 0;
  uint16_t port = 0;
  const int32_t r = H()->net_recvfrom(H(), int32_t(s), data, uint32_t(size), &a, &port);
  if (r < 0) return Fail(r);
  if (g_home_only && !HomeAddress(a)) return Fail(BNX_NET_EAGAIN);
  Fill(from, from_size, a, port);
  return ssize_t(r);
}

int getsockname(SocketHandle, sockaddr* address, socklen_t* size) {
  Fill(address, size, g_self, 0);
  return 0;
}

int shutdown(SocketHandle s, int) {
  Find(s, true)->shut = true;
  return 0;
}

void CloseNative(NativeSocket s) {
  if (s < 0) return;
  H()->net_close(H(), int32_t(s));
  for (size_t i = 0; i < g_pending.size(); ++i)
    if (g_pending[i].s == s) {
      g_pending.erase(g_pending.begin() + std::ptrdiff_t(i));
      break;
    }
}

int poll(pollfd* fds, size_t count, int timeout_ms) {
  std::vector<BnxNetPoll> items;
  std::vector<size_t> at;
  int shut_ready = 0;
  for (size_t i = 0; i < count; ++i) {
    fds[i].revents = 0;
    if (fds[i].fd < 0) continue;
    if (const Pending* p = Find(fds[i].fd, false); p && p->shut) {  // reads as closed at once
      fds[i].revents = POLLIN;
      ++shut_ready;
      continue;
    }
    uint32_t want = 0;
    if (fds[i].events & POLLIN) want |= BNX_NET_READ;
    if (fds[i].events & POLLOUT) want |= BNX_NET_WRITE;
    items.push_back({int32_t(fds[i].fd), want, 0});
    at.push_back(i);
  }
  if (items.empty()) return shut_ready;
  const int32_t n = H()->net_poll(H(), items.data(), uint32_t(items.size()), shut_ready ? 0u : uint32_t(timeout_ms < 0 ? 1000 : timeout_ms));
  if (n < 0) return Fail(n);
  int ready = shut_ready;
  for (size_t k = 0; k < items.size(); ++k) {
    short r = 0;
    if (items[k].ready & BNX_NET_READ) r |= POLLIN;
    if (items[k].ready & BNX_NET_WRITE) r |= POLLOUT;
    if (items[k].ready & BNX_NET_HUP) r |= POLLHUP;
    fds[at[k]].revents = r;
    if (r) ++ready;
  }
  return ready;
}

}  // namespace ealobby::shim
