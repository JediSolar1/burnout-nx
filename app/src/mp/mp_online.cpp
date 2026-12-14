// burnout-nx MP-B 0.1.0 (2026-12-06): see mp_online.h.
#include "mp/mp_online.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include <rex/kernel/xam/online_provider.h>
#include <rex/logging.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace burnout::mp {

namespace {

std::mutex g_mutex;
const void* g_owner = nullptr;
BnxOnline g_online{};  // a copy of the plugin's table
std::atomic<bool> g_registered{false};
std::map<uint32_t, uint32_t> g_public;  // local -> public (network order)

// The SDK's provider, forwarding to the plugin's table.
bool SdkActive(void*) {
  return g_registered.load(std::memory_order_acquire) && g_online.active && g_online.active(g_online.user) != 0;
}
uint32_t SdkService(void*, uint32_t service_id) {
  return g_online.service_address ? g_online.service_address(g_online.user, service_id) : 0;
}
uint32_t SdkLocal(void*) {
  return g_online.local_address ? g_online.local_address(g_online.user) : 0;
}
uint32_t SdkName(void*, char* out, size_t size) {
  return g_online.online_name ? g_online.online_name(g_online.user, out, size) : 0;
}

uint16_t SdkPort(void*) {
  return g_online.service_port ? uint16_t(g_online.service_port(g_online.user)) : 0;
}
uint64_t SdkIdentity(void*) {
  return g_online.identity ? g_online.identity(g_online.user) : 0;
}

const rex::kernel::xam::OnlineProvider kSdkProvider = {&SdkActive, &SdkService, &SdkLocal, &SdkName, nullptr,
                                                       &SdkPort,   &SdkIdentity};

}  // namespace

bool SetPluginOnline(const void* owner, const BnxOnline* online) {
  std::lock_guard lock(g_mutex);
  if (g_owner && g_owner != owner) {
    return false;  // another plugin holds it
  }
  if (!online) {
    rex::kernel::xam::SetOnlineProvider(nullptr);
    g_registered.store(false, std::memory_order_release);
    g_online = {};
    g_owner = nullptr;
    REXLOG_INFO("[mp] online provider cleared: offline answers");
    return true;
  }
  if (online->size < BNX_ONLINE_SIZE_V1 || !online->active) {
    return false;
  }
  // A plugin built for MP-B 0.1.0 has a shorter table: only what it has is copied, the rest stays empty.
  g_online = {};
  std::memcpy(&g_online, online, online->size < sizeof(BnxOnline) ? online->size : sizeof(BnxOnline));
  g_owner = owner;
  g_registered.store(true, std::memory_order_release);
  rex::kernel::xam::SetOnlineProvider(&kSdkProvider);
  REXLOG_INFO("[mp] online provider registered (inactive until the player connects)");
  return true;
}

bool OnlineActive() {
  return SdkActive(nullptr);
}

void NotifyLoginEnded(uint32_t how) {
  if (g_registered.load(std::memory_order_acquire) && g_online.login_ended) {
    g_online.login_ended(g_online.user, how);
  }
}

bool ClipsConnect(uint32_t give_up_ms) {
  return g_registered.load(std::memory_order_acquire) && g_online.clips_connect &&
         g_online.clips_connect(g_online.user, give_up_ms);
}
uint32_t ClipsState() {
  return g_registered.load(std::memory_order_acquire) && g_online.clips_state ? g_online.clips_state(g_online.user) : 0;
}
bool SetPageMode(uint32_t mode) {
  if (!g_registered.load(std::memory_order_acquire) || !g_online.page_mode) return false;
  g_online.page_mode(g_online.user, mode);
  return true;
}
uint32_t LockerPort() {
  return g_registered.load(std::memory_order_acquire) && g_online.locker_port ? g_online.locker_port(g_online.user) : 0;
}

std::string LockerServerAddress() {
  // MP-B 0.1.0 does not use the Locker (Burnout Clips, news), and its server guide starts the server without one
  // (--locker-port 0). Console run 3 (2026-12-06): with the address given here the replay manager's login went to
  // port 31862 of the PC, whose firewall drops what nothing listens for, and the sign-in screen stayed 120 s. A PC
  // run against the same PC never showed it (the server's address was its own, so no Locker).
  // MP-B 0.3.0: the plugin names a Locker port only for a connection BURNOUT CLIPS made to the clip server the player
  // chose (a server that has one); every other connection still gets none.
  if (!LockerPort()) {
    return {};
  }
  if (!OnlineActive()) {
    return {};
  }
  const uint32_t address = SdkService(nullptr, 0x45410004u);
  const uint32_t self = SdkLocal(nullptr);
  // This console's own room never has one (no Locker port is named for it). A clip server on this machine's
  // loopback is a real server (a PC test, PC run x13_clips), so loopback is no longer refused here.
  if (!address || address == self) {
    return {};
  }
  char text[INET_ADDRSTRLEN] = {};
  in_addr in{};
  in.s_addr = address;
  inet_ntop(AF_INET, &in, text, sizeof(text));
  return text;
}

void NoteLobbyAddress(uint32_t local_be, uint32_t public_be) {
  std::lock_guard lock(g_mutex);
  g_public[local_be] = public_be;
}

uint32_t PublicFor(uint32_t local_be) {
  std::lock_guard lock(g_mutex);
  const auto it = g_public.find(local_be);
  return it == g_public.end() ? local_be : it->second;
}

std::string HttpGet(const std::string& host_port, const std::string& path) {
  std::string host = host_port;
  uint16_t port = 80;
  if (const size_t colon = host.find(':'); colon != std::string::npos) {
    port = uint16_t(std::atoi(host.c_str() + colon + 1));
    host.resize(colon);
  }
  in_addr address{};
  if (inet_pton(AF_INET, host.c_str(), &address) != 1) {
    return {};  // an address only: the server's, already resolved
  }
#if defined(_WIN32)
  using Fd = SOCKET;
  const Fd invalid = INVALID_SOCKET;
  auto close_fd = [](Fd fd) { closesocket(fd); };
#else
  using Fd = int;
  const Fd invalid = -1;
  auto close_fd = [](Fd fd) { close(fd); };
#endif
  const Fd fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd == invalid) {
    return {};
  }
  // A few seconds at most for each step.
#if defined(_WIN32)
  DWORD timeout = 4000;
#else
  timeval timeout{4, 0};
#endif
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  sockaddr_in to{};
#if defined(__SWITCH__)
  to.sin_len = sizeof(to);
#endif
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  to.sin_addr = address;
  std::string body;
  if (connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0) {
    const std::string request = "GET " + path + " HTTP/1.0\r\nHost: " + host_port + "\r\nConnection: close\r\n\r\n";
    send(fd, request.data(), int(request.size()), 0);
    std::string reply;
    char buffer[4096];
    for (;;) {
      const auto got = recv(fd, buffer, sizeof(buffer), 0);
      if (got <= 0 || reply.size() > 512 * 1024) break;
      reply.append(buffer, size_t(got));
    }
    const size_t head_end = reply.find("\r\n\r\n");
    if (reply.rfind("HTTP/1.", 0) == 0 && reply.size() > 12 && reply.compare(9, 3, "200") == 0 &&
        head_end != std::string::npos) {
      body = reply.substr(head_end + 4);
    }
  }
  close_fd(fd);
  return body;
}

}  // namespace burnout::mp
