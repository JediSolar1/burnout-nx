// burnout-nx MP-B 0.1.0: the room (room.cpp: the plugin's copy of Xerenge's ealobby over the host's sockets) on
// the PC, through the game's own network service (plugins/host/bnx_net.cpp). A stand-in host serves the plugin's
// calls; a client asks the directory on 127.0.0.1:31860 for the lobby, as the game does, then reaches the lobby.
// Built and run by plugins/test/run_pc_tests.py. Exit code 0: every check passed.
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <bnx_runtime.h>

#include "bnx_net.h"
#include "ealobby/ealobby_shim.h"
#include "ealobby/locker.h"
#include "multiplayer_core.h"
#include "room.h"

// ---- A host for the room's code (the parts it uses) -------------------------------------------------------------
namespace {
BnxHost g_host{};
const void* const kPluginOwner = &g_host;
int g_client_owner = 0;  // the test's own sockets
std::map<std::string, std::string> g_files;  // the plugin's folder
uint64_t g_free = 4ull << 30;                // what the card has free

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
  g_host.alloc = [](const BnxHost*, size_t n) { return std::malloc(n); };
  g_host.free = [](const BnxHost*, void* p) { std::free(p); };
  g_host.file_read = [](const BnxHost*, const char* path, void** data, size_t* size) -> uint32_t {
    const auto it = g_files.find(path);
    if (it == g_files.end()) return 0;
    *data = std::malloc(it->second.size() + 1);
    std::memcpy(*data, it->second.data(), it->second.size());
    *size = it->second.size();
    return 1;
  };
  g_host.file_write = [](const BnxHost*, const char* path, const void* data, size_t size) -> uint32_t {
    g_files[path].assign(static_cast<const char*>(data), size);
    return 1;
  };
  g_host.file_remove = [](const BnxHost*, const char* path) -> uint32_t { return g_files.erase(path), 1; };
  g_host.dir_list = [](const BnxHost*, const char* folder, uint32_t, BnxDirFn fn, void* user) -> uint32_t {
    for (const auto& [path, data] : g_files)
      if (path.rfind(std::string(folder) + "/", 0) == 0) fn(user, path.c_str(), data.size(), 0);
    return 1;
  };
  g_host.disk_free = [](const BnxHost*) -> uint64_t { return g_free; };
  g_host.unix_time = [](const BnxHost*) -> uint64_t { return 1798564349; };  // 2026-12-29 17:12:29 UTC
  g_bnx_host = &g_host;
}

// ---- Burnout Clips' store (locker.cpp): one request, its answer --------------------------------------------------
static std::vector<uint8_t> Request(const std::string& query, const std::string& body = {}) {
  const std::string text = (body.empty() ? "GET " : "POST ") + ("/easo/editorial/common/2006/locker/locker.jsp?site=easo&" + query) +
                           " HTTP/1.1\r\nHost: x\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
  return {text.begin(), text.end()};
}
static void TestLocker() {
  using ealobby::Locker;
  const auto persona = [](const std::string& key) { return key == "k1" ? std::string("BURN#042") : key == "k2" ? std::string("OTHER#007") : key; };
  const auto quiet = [](const std::string&) {};
  auto locker = std::make_unique<Locker>("clips", persona, quiet);
  const auto ask = [&](const std::string& query, const std::string& body = {}) {
    const auto request = Request(query, body);
    CHECK(Locker::Complete(request));
    const auto answer = locker->Handle(request);
    return std::string(answer.begin(), answer.end());
  };
  const auto ok = [](const std::string& a) { return a.find("<LOCKER error=\"0\"") != std::string::npos; };
  const auto put = [&](const std::string& key, const std::string& name, const std::string& type, const std::string& body, const char* more = "") {
    return ask("cmd=put&lkey=" + key + "&name=" + name + "&type=" + type + "&game=BURNOUT&desc=A+crash" + more, body);
  };
  // Saved, listed, read back, replaced only when asked, deleted.
  CHECK(ok(put("k1", "CLIP%201", "b4replaybody", "first")) && ok(put("k1", "CLIP%201", "b4replayhead2", "head")));
  const std::string list = ask("cmd=dir&lkey=k1");
  CHECK(list.find("numFiles=\"2\"") != std::string::npos && list.find("name=\"CLIP 1\" size=\"5\" type=\"b4replaybody\"") != std::string::npos);
  CHECK(list.find("date=\"2026.12.29-17:12:29\"") != std::string::npos && list.find("pers=\"BURN042\"") != std::string::npos);
  CHECK(put("k1", "CLIP%201", "b4replaybody", "second").find("EXISTS") != std::string::npos);
  CHECK(ask("cmd=get&lkey=k1&name=CLIP%201&type=b4replaybody").ends_with("\r\n\r\nfirst"));
  CHECK(ok(put("k1", "CLIP%201", "b4replaybody", "second", "&over=1")));
  // Another player may read it (counted) and may not write or delete there; an unknown key may do nothing.
  CHECK(ask("cmd=get&lkey=k2&pers=BURN042&name=CLIP%201&type=b4replaybody").ends_with("second"));
  CHECK(locker->Clips().size() == 1 && locker->Clips()[0].downloads == 1 && locker->Clips()[0].persona == "BURN042");
  CHECK(ask("cmd=del&lkey=k2&pers=BURN042&name=CLIP%201").find("NOAUTH") != std::string::npos);
  CHECK(put("k2", "X", "b4replaybody", "x", "&pers=BURN042").find("NOAUTH") != std::string::npos);
  CHECK(ask("cmd=put&lkey=&name=X&type=b4replaybody", "x").find("NOAUTH") != std::string::npos);
  // Nothing leaves the folder.
  put("k1", "..%2F..%2Fevil", "..%2Fb", "x");
  for (const auto& [path, data] : g_files) CHECK(path.rfind("clips/BURN042/", 0) == 0 && path.find("..") == std::string::npos);
  CHECK(ok(ask("cmd=del&lkey=k1&name=....evil&type=b")));
  // Started again: the same clips, and a write that was cut off is not one.
  g_files["clips/BURN042/CLIP 9~b4replaybody.new"] = "half";
  const std::string before = ask("cmd=dir&lkey=k1");
  locker = std::make_unique<Locker>("clips", persona, quiet);
  CHECK(ask("cmd=dir&lkey=k1").size() == before.size() && locker->Clips().size() == 1 && locker->Clips()[0].downloads == 1);
  // 64 clips a player, with both files of the last one; the 65th is refused, nothing stored is lost, a replacement goes.
  g_files.clear();
  locker = std::make_unique<Locker>("clips", persona, quiet);
  for (int i = 0; i < 64; ++i) {
    const std::string name = "CLIP%20NUMBER%20" + std::to_string(100 + i);
    CHECK(ok(put("k1", name, "b4replaybody", "body")) && ok(put("k1", name, "b4replayhead2", "head")));
  }
  CHECK(g_files.size() == 256 && locker->Clips().size() == 64);
  std::printf("  64 clips: a list of %zu bytes\n", ask("cmd=dir&lkey=k1").size());
  CHECK(ask("cmd=dir&lkey=k1").size() < 0x7000);
  CHECK(put("k1", "ONE%20MORE", "b4replaybody", "body").find("FULL") != std::string::npos && g_files.size() == 256);
  CHECK(ok(put("k1", "CLIP%20NUMBER%20100", "b4replaybody", "again", "&over=1")) && ok(put("k2", "MINE", "b4replaybody", "body")));
  CHECK(ok(ask("cmd=del&lkey=k1&name=CLIP%20NUMBER%20100&type=b4replaybody")) && ok(ask("cmd=del&lkey=k1&name=CLIP%20NUMBER%20100")));
  CHECK(ok(put("k1", "ONE%20MORE", "b4replaybody", "body")));
  // 64 MB a player, 256 MB together, 500 MB free on the card (0: not known, refused too), 8 MB a file.
  g_files.clear();
  locker = std::make_unique<Locker>("clips", persona, quiet);
  const std::string big(7u << 20, 'x');
  int kept = 0;
  while (kept < 20 && ok(put("k1", "B" + std::to_string(kept), "b4replaybody", big))) ++kept;
  CHECK(kept == 9 && locker->Bytes() <= Locker::kMaxPlayerBytes);  // 63 MB
  for (int p = 0; p < 6; ++p)
    for (int i = 0; i < 9; ++i) put("PLAYER" + std::to_string(p), "B" + std::to_string(i), "b4replaybody", big);
  CHECK(locker->Bytes() <= Locker::kMaxBytes && locker->Bytes() > Locker::kMaxBytes - (9u << 20));
  CHECK(ok(ask("cmd=del&lkey=k1&name=B0")));
  g_free = (500ull << 20) + 1000;
  CHECK(put("k1", "SMALL", "b4replaybody", "x").find("FULL") != std::string::npos);
  g_free = 0;
  CHECK(put("k1", "SMALL", "b4replaybody", "x").find("FULL") != std::string::npos);
  g_free = 4ull << 30;
  CHECK(ok(put("k1", "SMALL", "b4replaybody", "x")));
  auto huge = Request("cmd=put&lkey=k1&name=H&type=b4replaybody", "x");
  std::string text(huge.begin(), huge.end());
  text.replace(text.find("Content-Length: 1"), 17, "Content-Length: 99999999");
  huge.assign(text.begin(), text.end());
  CHECK(Locker::Complete(huge));  // answered at once, not waited for
  const auto refused = locker->Handle(huge);
  CHECK(std::string(refused.begin(), refused.end()).find("TOOBIG") != std::string::npos);
  auto part = Request("cmd=put&lkey=k1&name=P&type=b4replaybody", "12345");
  part.pop_back();
  CHECK(!Locker::Complete(part));
  g_files.clear();
  const auto ip = [](uint8_t a, uint8_t b, uint8_t c, uint8_t d) { return uint32_t(a) | uint32_t(b) << 8 | uint32_t(c) << 16 | uint32_t(d) << 24; };
  CHECK(ealobby::shim::HomeAddress(ip(192, 168, 1, 5)) && ealobby::shim::HomeAddress(ip(10, 0, 0, 1)) && ealobby::shim::HomeAddress(ip(172, 31, 0, 1)));
  CHECK(!ealobby::shim::HomeAddress(ip(172, 32, 0, 1)) && !ealobby::shim::HomeAddress(ip(8, 8, 8, 8)) && !ealobby::shim::HomeAddress(ip(192, 169, 0, 1)));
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

  // LOCALHOST: the same lobby with Burnout Clips' store, asked over TCP 31862 as the game asks.
  CHECK(mp::room::Start(loopback, &error, true));
  run.store(true);
  std::thread clips([&] {
    while (run.load()) mp::room::Step(50);
  });
  CHECK(Ask(loopback, mp::kDirectoryPort, "@dir", "PROD=burnout-nx-room-test\n", &command, &body));
  const int32_t h = bnx::net::Open(me, BNX_NET_TCP);
  bnx::net::Connect(me, h, loopback, 31862);
  BnxNetPoll w{h, BNX_NET_WRITE, 0};
  CHECK(bnx::net::Poll(me, &w, 1, 3000) > 0 && bnx::net::Error(me, h) == 0);
  const auto ask = Request("cmd=dir&pers=NOBODY");
  bnx::net::Send(me, h, ask.data(), uint32_t(ask.size()));
  std::string answer;
  for (int i = 0; i < 30 && answer.find("</LOCKER>") == std::string::npos; ++i) {
    BnxNetPoll q{h, BNX_NET_READ, 0};
    if (bnx::net::Poll(me, &q, 1, 100) <= 0) continue;
    char buffer[1024];
    const int32_t n = bnx::net::Recv(me, h, buffer, sizeof(buffer));
    if (n <= 0) break;
    answer.append(buffer, size_t(n));
  }
  bnx::net::Close(me, h);
  CHECK(answer.find("<LOCKER error=\"0\" pers=\"NOBODY\"") != std::string::npos);
  run.store(false);
  clips.join();
  mp::room::Stop();
  TestLocker();

  std::printf("room_test: %s\n", g_failed ? "FAILED" : "all checks passed");
  return g_failed ? 1 : 0;
}
