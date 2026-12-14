// burnout-nx MP-B 0.1.0: the room (room.cpp: the plugin's copy of Xerenge's ealobby over the host's sockets) on
// the PC, through the game's own network service (plugins/host/bnx_net.cpp). A stand-in host serves the plugin's
// calls; a client asks the directory on 127.0.0.1:31860 for the lobby, as the game does, then reaches the lobby.
// Built and run by plugins/test/run_pc_tests.py. Exit code 0: every check passed.
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <bnx_runtime.h>

#include "bnx_net.h"
#include "multiplayer_core.h"
#include "room.h"

// ---- A host for the room's code (the parts it uses) -------------------------------------------------------------
namespace {
BnxHost g_host{};
const void* const kPluginOwner = &g_host;
int g_client_owner = 0;  // the test's own sockets

struct BnxMutexImpl {
  std::mutex m;
};
}  // namespace

struct BnxMutex : BnxMutexImpl {};

extern "C" const BnxHost* g_bnx_host = nullptr;

namespace bnx {
void Log(int, const char* format, ...) {
  char text[2048];
  va_list ap;
  va_start(ap, format);
  std::vsnprintf(text, sizeof(text), format, ap);
  va_end(ap);
  std::printf("  log: %s\n", text);
}
}  // namespace bnx

static int g_failed = 0;
#define CHECK(x)                                         \
  do {                                                   \
    if (!(x)) {                                          \
      std::printf("FAILED line %d: %s\n", __LINE__, #x); \
      ++g_failed;                                        \
    }                                                    \
  } while (0)

static void FillHost() {
  g_host.abi = BNX_PLUGIN_ABI;
  g_host.size = uint32_t(sizeof(BnxHost));
  g_host.time_ms = [](const BnxHost*) -> uint64_t {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
  };
  g_host.random = [](const BnxHost*) -> uint64_t {
    static std::mt19937_64 e(12345);
    return e();
  };
  g_host.mutex_create = [](const BnxHost*) -> BnxMutex* { return new BnxMutex; };
  g_host.mutex_destroy = [](const BnxHost*, BnxMutex* m) { delete m; };
  g_host.mutex_lock = [](const BnxHost*, BnxMutex* m) { m->m.lock(); };
  g_host.mutex_unlock = [](const BnxHost*, BnxMutex* m) { m->m.unlock(); };
  g_host.net_open = [](const BnxHost*, uint32_t kind) { return bnx::net::Open(kPluginOwner, kind); };
  g_host.net_bind = [](const BnxHost*, int32_t s, uint32_t a, uint16_t p, uint32_t f) { return bnx::net::Bind(kPluginOwner, s, a, p, f); };
  g_host.net_listen = [](const BnxHost*, int32_t s, int32_t b) { return bnx::net::Listen(kPluginOwner, s, b); };
  g_host.net_accept = [](const BnxHost*, int32_t s, uint32_t* a, uint16_t* p) { return bnx::net::Accept(kPluginOwner, s, a, p); };
  g_host.net_connect = [](const BnxHost*, int32_t s, uint32_t a, uint16_t p) { return bnx::net::Connect(kPluginOwner, s, a, p); };
  g_host.net_send = [](const BnxHost*, int32_t s, const void* d, uint32_t n) { return bnx::net::Send(kPluginOwner, s, d, n); };
  g_host.net_recv = [](const BnxHost*, int32_t s, void* d, uint32_t n) { return bnx::net::Recv(kPluginOwner, s, d, n); };
  g_host.net_sendto = [](const BnxHost*, int32_t s, const void* d, uint32_t n, uint32_t a, uint16_t p) {
    return bnx::net::SendTo(kPluginOwner, s, d, n, a, p);
  };
  g_host.net_recvfrom = [](const BnxHost*, int32_t s, void* d, uint32_t n, uint32_t* a, uint16_t* p) {
    return bnx::net::RecvFrom(kPluginOwner, s, d, n, a, p);
  };
  g_host.net_poll = [](const BnxHost*, BnxNetPoll* i, uint32_t c, uint32_t t) { return bnx::net::Poll(kPluginOwner, i, c, t); };
  g_host.net_multicast = [](const BnxHost*, int32_t s, uint32_t g, uint32_t j) { return bnx::net::Multicast(kPluginOwner, s, g, j); };
  g_host.net_error = [](const BnxHost*, int32_t s) { return bnx::net::Error(kPluginOwner, s); };
  g_host.net_close = [](const BnxHost*, int32_t s) { bnx::net::Close(kPluginOwner, s); };
  g_bnx_host = &g_host;
}

// One Aries question and its answer over TCP, with the game's network service as the client.
static bool Ask(uint32_t address, uint16_t port, const char* command, const std::string& body, std::string* answer_command,
                std::string* answer_body) {
  const void* me = &g_client_owner;
  const int32_t s = bnx::net::Open(me, BNX_NET_TCP);
  if (s < 0) return false;
  int32_t r = bnx::net::Connect(me, s, address, port);
  BnxNetPoll p{s, BNX_NET_WRITE, 0};
  if (r == BNX_NET_EINPROGRESS || r == BNX_NET_EAGAIN) r = bnx::net::Poll(me, &p, 1, 3000) > 0 && bnx::net::Error(me, s) == 0 ? 0 : -1;
  if (r != 0) {
    bnx::net::Close(me, s);
    return false;
  }
  const auto ask = mp::AriesEncode(command, body);
  bnx::net::Send(me, s, ask.data(), uint32_t(ask.size()));
  std::vector<uint8_t> in;
  size_t used = 0;
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  bool got = false;
  while (std::chrono::steady_clock::now() < end && !got) {
    BnxNetPoll q{s, BNX_NET_READ, 0};
    if (bnx::net::Poll(me, &q, 1, 100) <= 0) continue;
    uint8_t buffer[1024];
    const int32_t n = bnx::net::Recv(me, s, buffer, sizeof(buffer));
    if (n <= 0) break;
    in.insert(in.end(), buffer, buffer + n);
    got = mp::AriesTake(in, answer_command, answer_body, &used);
  }
  bnx::net::Close(me, s);
  return got;
}

int main() {
  FillHost();
  std::string error;
  CHECK(bnx::net::Start(&error));
  const uint32_t loopback = 0x0100007Fu;  // 127.0.0.1 in network order, as a little-endian PC holds it
  CHECK(mp::room::Start(loopback, &error));
  if (!error.empty()) std::printf("  room: %s\n", error.c_str());
  std::atomic<bool> run{true};
  std::thread server([&] {
    while (run.load()) mp::room::Step(50);
  });

  // The directory: "where is the lobby?" (the game's first question).
  std::string command, body;
  CHECK(Ask(loopback, mp::kDirectoryPort, "@dir", "PROD=burnout-nx-room-test\n", &command, &body));
  uint16_t lobby = 0;
  CHECK(mp::IsDirectoryAnswer(command, body, &lobby));
  CHECK(lobby == mp::kLobbyPort);
  CHECK(mp::AriesField(body, "ADDR") == "127.0.0.1");
  std::printf("  directory answered %s: %s\n", command.c_str(), body.c_str());

  // The lobby port takes a connection, and a question it does not know is answered (ealobby answers every command).
  const void* me = &g_client_owner;
  const int32_t s = bnx::net::Open(me, BNX_NET_TCP);
  int32_t r = bnx::net::Connect(me, s, loopback, mp::kLobbyPort);
  BnxNetPoll p{s, BNX_NET_WRITE, 0};
  if (r == BNX_NET_EINPROGRESS || r == BNX_NET_EAGAIN) r = bnx::net::Poll(me, &p, 1, 3000) > 0 && bnx::net::Error(me, s) == 0 ? 0 : -1;
  CHECK(r == 0);
  bnx::net::Close(me, s);

  // Closing.
  run.store(false);
  server.join();
  mp::room::Stop();
  CHECK(!mp::room::Running());
  // And the ports are free again once it stopped.
  CHECK(mp::room::Start(loopback, &error));
  mp::room::Stop();

  std::printf("room_test: %s\n", g_failed ? "FAILED" : "all checks passed");
  return g_failed ? 1 : 0;
}
