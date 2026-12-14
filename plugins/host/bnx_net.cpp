// burnout-nx MP-B 0.1.0 (2026-12-06): the plugin network service (BnxHost net_*), on the platform's own sockets.
//
// Like the rest of plugins/host this depends on the C++ library and the platform only: Winsock on Windows, BSD
// sockets (libnx) on the Switch. Handles given to plugins are indexes into a table of this file's, never raw
// descriptors, so a plugin cannot reach a socket of the game's or another plugin's. Every socket is non-blocking.
#include "bnx_net.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
using NativeSocket = SOCKET;
constexpr NativeSocket kNoSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#if defined(__SWITCH__)
#include <switch.h>
#endif
using NativeSocket = int;
constexpr NativeSocket kNoSocket = -1;
#endif

namespace bnx::net {

namespace {

struct Slot {
  NativeSocket fd = kNoSocket;
  const void* owner = nullptr;  // the BnxHost of the plugin that opened it
};

std::mutex g_mutex;
std::vector<Slot> g_slots;
bool g_started = false;
bool g_start_failed = false;
std::string g_start_error;

int LastError() {
#if defined(_WIN32)
  switch (WSAGetLastError()) {
    case WSAEWOULDBLOCK: return BNX_NET_EAGAIN;
    case WSAEINPROGRESS: return BNX_NET_EINPROGRESS;
    case WSAECONNREFUSED: return BNX_NET_ECONNREFUSED;
    case WSAETIMEDOUT: return BNX_NET_ETIMEDOUT;
    case WSAENETUNREACH:
    case WSAEHOSTUNREACH: return BNX_NET_EUNREACH;
    case WSAECONNRESET:
    case WSAECONNABORTED: return BNX_NET_ERESET;
    case WSAEADDRINUSE: return BNX_NET_EINUSE;
    case WSAENETDOWN: return BNX_NET_EDOWN;
    default: return BNX_NET_EOTHER;
  }
#else
  switch (errno) {
    case EAGAIN: return BNX_NET_EAGAIN;
    case EINPROGRESS: return BNX_NET_EINPROGRESS;
    case ECONNREFUSED: return BNX_NET_ECONNREFUSED;
    case ETIMEDOUT: return BNX_NET_ETIMEDOUT;
    case ENETUNREACH:
    case EHOSTUNREACH: return BNX_NET_EUNREACH;
    case ECONNRESET:
    case ECONNABORTED:
    case EPIPE: return BNX_NET_ERESET;
    case EADDRINUSE: return BNX_NET_EINUSE;
    case ENETDOWN: return BNX_NET_EDOWN;
    default: return BNX_NET_EOTHER;
  }
#endif
}

int ErrorFromCode(int code) {
#if defined(_WIN32)
  WSASetLastError(code);
#else
  errno = code;
#endif
  return LastError();
}

void CloseNative(NativeSocket fd) {
#if defined(_WIN32)
  closesocket(fd);
#else
  close(fd);
#endif
}

bool SetNonBlocking(NativeSocket fd) {
#if defined(_WIN32)
  u_long on = 1;
  return ioctlsocket(fd, FIONBIO, &on) == 0;
#else
  const int flags = fcntl(fd, F_GETFL, 0);
  return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

sockaddr_in Address(uint32_t address, uint16_t port) {
  sockaddr_in in;
  std::memset(&in, 0, sizeof(in));
#if defined(__SWITCH__)
  in.sin_len = sizeof(in);
#endif
  in.sin_family = AF_INET;
  in.sin_port = htons(port);
  in.sin_addr.s_addr = address;
  return in;
}

// The native socket behind a plugin's handle, if that plugin owns it.
NativeSocket Lookup(const void* owner, int32_t s) {
  std::lock_guard lock(g_mutex);
  if (s < 0 || size_t(s) >= g_slots.size() || g_slots[s].owner != owner) return kNoSocket;
  return g_slots[s].fd;
}

int32_t Store(const void* owner, NativeSocket fd) {
  std::lock_guard lock(g_mutex);
  for (size_t i = 0; i < g_slots.size(); ++i) {
    if (g_slots[i].fd == kNoSocket) {
      g_slots[i] = {fd, owner};
      return int32_t(i);
    }
  }
  if (g_slots.size() >= 256) return -1;
  g_slots.push_back({fd, owner});
  return int32_t(g_slots.size() - 1);
}

}  // namespace

bool Start(std::string* error) {
  std::lock_guard lock(g_mutex);
  if (g_started) return true;
  if (g_start_failed) {
    if (error) *error = g_start_error;
    return false;
  }
#if defined(_WIN32)
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    g_start_error = "Windows sockets could not be started";
    g_start_failed = true;
  }
#elif defined(__SWITCH__)
  // Shared with the game's own guest sockets (sdk socket_service_start): whichever comes first starts it.
  const Result rc = socketInitializeDefault();
  if (R_FAILED(rc) && rc != MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
    char text[96];
    std::snprintf(text, sizeof(text), "the console's network service did not start (0x%X)", unsigned(rc));
    g_start_error = text;
    g_start_failed = true;
  }
#endif
  if (g_start_failed) {
    if (error) *error = g_start_error;
    return false;
  }
  g_started = true;
  return true;
}

int32_t Open(const void* owner, uint32_t kind) {
  if (!Start(nullptr)) return -1;
  if (kind != BNX_NET_TCP && kind != BNX_NET_UDP) return -1;
  const NativeSocket fd = socket(AF_INET, kind == BNX_NET_TCP ? SOCK_STREAM : SOCK_DGRAM,
                                 kind == BNX_NET_TCP ? IPPROTO_TCP : IPPROTO_UDP);
  if (fd == kNoSocket) return -1;
  if (!SetNonBlocking(fd)) {
    CloseNative(fd);
    return -1;
  }
  if (kind == BNX_NET_TCP) {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
  }
  const int32_t handle = Store(owner, fd);
  if (handle < 0) CloseNative(fd);
  return handle;
}

int32_t Bind(const void* owner, int32_t s, uint32_t address, uint16_t port, uint32_t flags) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  int one = 1;
  if (flags & BNX_NET_REUSE) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof(one));
  if (flags & BNX_NET_BROADCAST) setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&one), sizeof(one));
  const sockaddr_in in = Address(address, port);
  return bind(fd, reinterpret_cast<const sockaddr*>(&in), sizeof(in)) == 0 ? 0 : LastError();
}

int32_t Listen(const void* owner, int32_t s, int32_t backlog) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  return listen(fd, backlog > 0 ? backlog : 8) == 0 ? 0 : LastError();
}

int32_t Accept(const void* owner, int32_t s, uint32_t* address, uint16_t* port) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  sockaddr_in from{};
  socklen_t length = sizeof(from);
  const NativeSocket client = accept(fd, reinterpret_cast<sockaddr*>(&from), &length);
  if (client == kNoSocket) return LastError();
  if (!SetNonBlocking(client)) {
    CloseNative(client);
    return BNX_NET_EOTHER;
  }
  int one = 1;
  setsockopt(client, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
  if (address) *address = from.sin_addr.s_addr;
  if (port) *port = ntohs(from.sin_port);
  const int32_t handle = Store(owner, client);
  if (handle < 0) {
    CloseNative(client);
    return BNX_NET_EOTHER;
  }
  return handle;
}

int32_t Connect(const void* owner, int32_t s, uint32_t address, uint16_t port) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  const sockaddr_in in = Address(address, port);
  if (connect(fd, reinterpret_cast<const sockaddr*>(&in), sizeof(in)) == 0) return 0;
  const int e = LastError();
  return e == BNX_NET_EAGAIN ? BNX_NET_EINPROGRESS : e;  // Winsock says WOULDBLOCK for a connect under way
}

int32_t Send(const void* owner, int32_t s, const void* data, uint32_t size) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
#if defined(MSG_NOSIGNAL)
  const int flags = MSG_NOSIGNAL;
#else
  const int flags = 0;
#endif
  const auto sent = send(fd, static_cast<const char*>(data), int(size), flags);
  return sent >= 0 ? int32_t(sent) : LastError();
}

int32_t Recv(const void* owner, int32_t s, void* data, uint32_t size) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  const auto got = recv(fd, static_cast<char*>(data), int(size), 0);
  return got >= 0 ? int32_t(got) : LastError();
}

int32_t SendTo(const void* owner, int32_t s, const void* data, uint32_t size, uint32_t address, uint16_t port) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  const sockaddr_in to = Address(address, port);
  const auto sent = sendto(fd, static_cast<const char*>(data), int(size), 0, reinterpret_cast<const sockaddr*>(&to),
                           sizeof(to));
  return sent >= 0 ? int32_t(sent) : LastError();
}

int32_t RecvFrom(const void* owner, int32_t s, void* data, uint32_t size, uint32_t* address, uint16_t* port) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  sockaddr_in from{};
  socklen_t length = sizeof(from);
  const auto got = recvfrom(fd, static_cast<char*>(data), int(size), 0, reinterpret_cast<sockaddr*>(&from), &length);
  if (got < 0) return LastError();
  if (address) *address = from.sin_addr.s_addr;
  if (port) *port = ntohs(from.sin_port);
  return int32_t(got);
}

int32_t Poll(const void* owner, BnxNetPoll* items, uint32_t count, uint32_t timeout_ms) {
  if (!items || count == 0 || count > 256) return BNX_NET_EOTHER;
#if defined(_WIN32)
  std::vector<WSAPOLLFD> fds(count);
#else
  std::vector<pollfd> fds(count);
#endif
  for (uint32_t i = 0; i < count; ++i) {
    items[i].ready = 0;
    const NativeSocket fd = Lookup(owner, items[i].socket);
    fds[i].fd = fd;  // an unknown handle stays kNoSocket: poll ignores a negative fd (WSAPoll: see below)
    fds[i].events = short(((items[i].want & BNX_NET_READ) ? POLLIN : 0) | ((items[i].want & BNX_NET_WRITE) ? POLLOUT : 0));
    fds[i].revents = 0;
  }
#if defined(_WIN32)
  // WSAPoll rejects INVALID_SOCKET entries; poll only the valid ones.
  std::vector<WSAPOLLFD> valid;
  std::vector<uint32_t> index;
  for (uint32_t i = 0; i < count; ++i)
    if (fds[i].fd != INVALID_SOCKET) {
      valid.push_back(fds[i]);
      index.push_back(i);
    }
  if (valid.empty()) {
    Sleep(timeout_ms);
    return 0;
  }
  const int n = WSAPoll(valid.data(), ULONG(valid.size()), int(timeout_ms));
  if (n < 0) return LastError();
  for (size_t k = 0; k < valid.size(); ++k) fds[index[k]].revents = valid[k].revents;
#else
  const int n = poll(fds.data(), nfds_t(count), int(timeout_ms));
  if (n < 0) return LastError();
#endif
  int32_t ready = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const short r = fds[i].revents;
    if (r & (POLLIN)) items[i].ready |= BNX_NET_READ;
    if (r & POLLOUT) items[i].ready |= BNX_NET_WRITE;
    if (r & (POLLHUP | POLLERR | POLLNVAL)) items[i].ready |= BNX_NET_HUP;
    if (items[i].ready) ++ready;
  }
  return ready;
}

int32_t Multicast(const void* owner, int32_t s, uint32_t group, uint32_t join) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  ip_mreq request{};
  request.imr_multiaddr.s_addr = group;
  request.imr_interface.s_addr = htonl(INADDR_ANY);
  return setsockopt(fd, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP,
                    reinterpret_cast<const char*>(&request), sizeof(request)) == 0
             ? 0
             : LastError();
}

int32_t Error(const void* owner, int32_t s) {
  const NativeSocket fd = Lookup(owner, s);
  if (fd == kNoSocket) return BNX_NET_EBADF;
  int code = 0;
  socklen_t length = sizeof(code);
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&code), &length) != 0) return LastError();
  return code == 0 ? 0 : ErrorFromCode(code);
}

void Close(const void* owner, int32_t s) {
  NativeSocket fd = kNoSocket;
  {
    std::lock_guard lock(g_mutex);
    if (s < 0 || size_t(s) >= g_slots.size() || g_slots[s].owner != owner) return;
    fd = g_slots[s].fd;
    g_slots[s] = {};
  }
  if (fd != kNoSocket) CloseNative(fd);
}

void CloseAll(const void* owner) {
  std::vector<NativeSocket> closing;
  {
    std::lock_guard lock(g_mutex);
    for (auto& slot : g_slots)
      if (slot.owner == owner && slot.fd != kNoSocket) {
        closing.push_back(slot.fd);
        slot = {};
      }
  }
  for (const NativeSocket fd : closing) CloseNative(fd);
}

bool Status(BnxNetStatus* out) {
  std::string error;
  const bool started = Start(&error);
  out->link = 0;
  out->address = 0;
  out->netmask = 0;
  out->error[0] = 0;
  if (!started) {
    std::snprintf(out->error, sizeof(out->error), "%s", error.c_str());
    return true;
  }
#if defined(__SWITCH__)
  // nifm: is the console connected, and with which address.
  if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
    NifmInternetConnectionStatus status{};
    NifmInternetConnectionType type{};
    u32 strength = 0;
    if (R_FAILED(nifmGetInternetConnectionStatus(&type, &strength, &status)) ||
        status != NifmInternetConnectionStatus_Connected) {
      std::snprintf(out->error, sizeof(out->error), "the console is not connected to a network");
    } else {
      u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
      if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)) && ip) {
        out->link = 1;
        out->address = ip;
        out->netmask = mask;
      } else {
        std::snprintf(out->error, sizeof(out->error), "the console has no network address yet");
      }
    }
    nifmExit();
  } else {
    std::snprintf(out->error, sizeof(out->error), "the console's network settings could not be read");
  }
#else
  // The address the system would use to reach outside: a UDP "connect" (no packet is sent) and getsockname.
  const NativeSocket fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (fd != kNoSocket) {
    sockaddr_in probe = Address(inet_addr("192.0.2.1"), 9);  // TEST-NET-1: never routed, nothing is sent
    sockaddr_in local{};
    socklen_t length = sizeof(local);
    if (connect(fd, reinterpret_cast<sockaddr*>(&probe), sizeof(probe)) == 0 &&
        getsockname(fd, reinterpret_cast<sockaddr*>(&local), &length) == 0 && local.sin_addr.s_addr) {
      out->link = 1;
      out->address = local.sin_addr.s_addr;
      // MP-B 0.2.0, PC test runs only: BNX_LOCAL_ADDRESS (see the SDK's xsocket.cpp) is this copy's address.
      in_addr test{};
      if (const char* text = std::getenv("BNX_LOCAL_ADDRESS"); text && *text && inet_pton(AF_INET, text, &test) == 1)
        out->address = test.s_addr;
    } else {
      std::snprintf(out->error, sizeof(out->error), "this PC has no network route");
    }
    CloseNative(fd);
  }
#endif
  return true;
}

bool Resolve(const char* name, uint32_t* address) {
  if (!name || !*name || !address || !Start(nullptr)) return false;
  in_addr direct{};
  if (inet_pton(AF_INET, name, &direct) == 1) {
    *address = direct.s_addr;
    return true;
  }
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* found = nullptr;
  if (getaddrinfo(name, nullptr, &hints, &found) != 0 || !found) return false;
  *address = reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr.s_addr;
  freeaddrinfo(found);
  return true;
}

}  // namespace bnx::net
