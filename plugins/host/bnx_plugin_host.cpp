// burnout-nx plugin host (2026-12-02): see bnx_plugin_host.h.
#include "bnx_plugin_host.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "bnx_module.h"
#include "bnx_net.h"

struct BnxMutex {
  std::mutex m;
};

#ifdef __SWITCH__
#include <sys/statvfs.h>
#endif

namespace bnx {

namespace {

std::string Trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return std::string(s);
}
std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return s;
}

std::filesystem::path FromUtf8(std::string_view s) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}
std::string ToUtf8(const std::filesystem::path& p) {
  const std::u8string u = p.generic_u8string();
  return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

// A file name inside the mod's folder with nothing that leaves it.
bool PlainFileName(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return false;
  return name.find_first_of("/\\:") == std::string::npos;
}

constexpr uint64_t kInstanceMagic = 0x424E58484F535431ull;  // "BNXHOST1"

}  // namespace

// ---- The manifest ---------------------------------------------------------------------------------------------------

const std::string& Manifest::ModuleFile() const {
  static const std::string none;
  const std::string platform = PlatformName();
  if (platform == "switch") return module_switch;
  if (platform == "windows") return module_windows;
  return none;
}

Manifest ParseManifest(const std::string& text) {
  Manifest m;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = Trim(std::string_view(text).substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = Lower(Trim(std::string_view(line).substr(0, eq)));
    const std::string value = Trim(std::string_view(line).substr(eq + 1));
    if (key == "kind") m.plugin = Lower(value) == "plugin";
    else if (key == "id") m.id = Lower(value);
    else if (key == "name") m.name = value;
    else if (key == "version") m.version = value;
    else if (key == "plugin_abi") {
      char* stop = nullptr;
      const unsigned long v = std::strtoul(value.c_str(), &stop, 10);
      m.abi_given = stop != value.c_str() && *stop == 0;
      m.abi = m.abi_given ? uint32_t(v) : 0;
    } else if (key == "host_min") m.host_min = value;
    else if (key == "module_switch") m.module_switch = value;
    else if (key == "module_windows") m.module_windows = value;
    else if (key == "requires") {
      size_t p = 0;
      while (p <= value.size()) {
        size_t c = value.find(',', p);
        if (c == std::string::npos) c = value.size();
        const std::string need = Lower(Trim(std::string_view(value).substr(p, c - p)));
        if (!need.empty()) m.needs.push_back(need);
        p = c + 1;
      }
    }
  }
  return m;
}

bool ReadManifest(const std::filesystem::path& folder, Manifest* out) {
  std::ifstream in(folder / "mod.ini", std::ios::binary);
  if (!in) return false;
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
  *out = ParseManifest(text);
  return true;
}

int CompareVersions(const std::string& a, const std::string& b) {
  const auto next = [](const std::string& s, size_t* at) -> uint64_t {
    if (*at >= s.size() || s[*at] < '0' || s[*at] > '9') {
      *at = s.size();
      return 0;
    }
    uint64_t v = 0;
    while (*at < s.size() && s[*at] >= '0' && s[*at] <= '9') v = v * 10 + uint64_t(s[(*at)++] - '0');
    if (*at < s.size() && s[*at] == '.') ++*at;
    else *at = s.size();
    return v;
  };
  size_t ia = 0, ib = 0;
  while (ia < a.size() || ib < b.size()) {
    const uint64_t va = next(a, &ia), vb = next(b, &ib);
    if (va != vb) return va < vb ? -1 : 1;
  }
  return 0;
}

// ---- One loaded plugin ----------------------------------------------------------------------------------------------

namespace {

struct Instance {
  BnxHost host{};  // first: the plugin's `host` argument is this object's address
  uint64_t magic = kInstanceMagic;
  std::filesystem::path folder;
  std::string folder_name, display, id;
  Module module;
  const BnxPluginInfo* info = nullptr;
  bool init_called = false;

  // The plugin's tasks: one worker, started at the first task.
  std::mutex task_mutex;
  std::condition_variable task_wake, task_idle;
  std::deque<std::pair<BnxTaskFn, void*>> tasks;
  bool worker_started = false, worker_gone = true;
  bool busy = false, stop = false;
  bool service_on = false;  // service_run's thread is there

  std::mutex mutexes_lock;
  std::vector<std::unique_ptr<BnxMutex>> mutexes;
};

struct State {
  mutable std::mutex mutex;  // the lists; never held while plugin code runs
  std::string host_version = "0.0.0";
  GameServices services;
  std::vector<std::unique_ptr<Instance>> instances;  // never shrinks: a BnxHost handed out stays valid
  std::vector<PluginStatus> statuses;
  bool shut = false;
};
State& S() {
  static State* s = new State;  // not destroyed: plugin code may still be on a thread at exit
  return *s;
}

Instance* Of(const BnxHost* host) {
  auto* in = reinterpret_cast<Instance*>(const_cast<BnxHost*>(host));
  return in && in->magic == kInstanceMagic ? in : nullptr;
}

void LogLine(int level, const std::string& text) {
  const auto& log = S().services.log;
  if (log) {
    log(level, text);
    return;
  }
  std::fprintf(stderr, "%s%s\n", level == BNX_LOG_ERROR ? "[error] " : level == BNX_LOG_WARN ? "[warn] " : "", text.c_str());
}

// A path the plugin gave, inside its folder. False for anything that could leave it.
bool Resolve(const Instance* in, const char* relative, std::filesystem::path* out) {
  return in && relative && ResolveInFolder(in->folder, relative, out);
}

}  // namespace

bool ResolveInFolder(const std::filesystem::path& folder, const std::string& relative, std::filesystem::path* out) {
  const std::string_view r(relative);
  if (r.size() > 900) return false;
  if (r.find(':') != std::string_view::npos || r.find('\0') != std::string_view::npos) return false;
  if (!r.empty() && (r.front() == '/' || r.front() == '\\')) return false;
  std::filesystem::path result = folder;
  size_t at = 0;
  while (at <= r.size()) {
    size_t end = r.find_first_of("/\\", at);
    if (end == std::string_view::npos) end = r.size();
    const std::string_view part = r.substr(at, end - at);
    at = end + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") return false;
    result /= FromUtf8(part);
  }
  *out = std::move(result);
  return true;
}

namespace {

std::string Bounded(const char* s, size_t max);

// ---- The BnxHost functions ------------------------------------------------------------------------------------------

void HostLog(const BnxHost* host, int level, const char* text) {
  const Instance* in = Of(host);
  if (!in || !text) return;
  std::string line = "[plugin " + in->id + "] ";
  line.append(text, strnlen(text, 2000));
  LogLine(level, line);
}
void* HostAlloc(const BnxHost*, size_t size) { return std::malloc(size ? size : 1); }
void HostFree(const BnxHost*, void* p) { std::free(p); }
uint64_t HostTimeMs(const BnxHost*) {
  return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
uint64_t HostRandom(const BnxHost*) {
  static std::mutex m;
  static std::mt19937_64 engine = [] {
    std::random_device rd;
    const uint64_t t = uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
    return std::mt19937_64((uint64_t(rd()) << 32) ^ uint64_t(rd()) ^ (t * 0x9E3779B97F4A7C15ull));
  }();
  std::lock_guard lock(m);
  return engine();
}

BnxMutex* HostMutexCreate(const BnxHost* host) {
  Instance* in = Of(host);
  if (!in) return nullptr;
  auto m = std::make_unique<BnxMutex>();
  BnxMutex* raw = m.get();
  std::lock_guard lock(in->mutexes_lock);
  in->mutexes.push_back(std::move(m));
  return raw;
}
void HostMutexDestroy(const BnxHost* host, BnxMutex* m) {
  Instance* in = Of(host);
  if (!in || !m) return;
  std::lock_guard lock(in->mutexes_lock);
  const auto it = std::find_if(in->mutexes.begin(), in->mutexes.end(), [&](const auto& p) { return p.get() == m; });
  if (it != in->mutexes.end()) in->mutexes.erase(it);
}
void HostMutexLock(const BnxHost*, BnxMutex* m) {
  if (m) m->m.lock();
}
void HostMutexUnlock(const BnxHost*, BnxMutex* m) {
  if (m) m->m.unlock();
}

void Worker(Instance* in) {
  std::unique_lock lock(in->task_mutex);
  for (;;) {
    in->task_wake.wait(lock, [&] { return in->stop || !in->tasks.empty(); });
    if (in->tasks.empty()) break;  // (stop, and nothing left)
    const auto task = in->tasks.front();
    in->tasks.pop_front();
    in->busy = true;
    lock.unlock();
    task.first(task.second);
    lock.lock();
    in->busy = false;
  }
  in->worker_gone = true;
  in->task_idle.notify_all();
}
uint32_t HostTaskRun(const BnxHost* host, BnxTaskFn fn, void* user) {
  Instance* in = Of(host);
  if (!in || !fn) return 0;
  std::lock_guard lock(in->task_mutex);
  if (in->stop) return 0;
  if (!in->worker_started) {
    in->worker_gone = false;
    const auto& start = S().services.start_thread;
    bool made = true;
    if (start) {
      made = start("Plugin " + in->id, [in] { Worker(in); });
    } else {
      std::thread(Worker, in).detach();
    }
    if (!made) {
      in->worker_gone = true;
      return 0;
    }
    in->worker_started = true;
  }
  in->tasks.emplace_back(fn, user);
  in->task_wake.notify_one();
  return 1;
}
uint32_t HostServiceRun(const BnxHost* host, BnxTaskFn fn, void* user) {
  Instance* in = Of(host);
  if (!in || !fn) return 0;
  std::lock_guard lock(in->task_mutex);
  if (in->stop || in->service_on) return 0;
  const auto run = [in, fn, user] {
    fn(user);
    std::lock_guard done(in->task_mutex);
    in->service_on = false;
    in->task_idle.notify_all();
  };
  in->service_on = true;
  if (const auto& start = S().services.start_thread) in->service_on = start("Service " + in->id, run);
  else std::thread(run).detach();
  return in->service_on ? 1 : 0;
}
// Waits for the plugin's queued tasks and its service, and ends its worker.
void StopTasks(Instance* in) {
  std::unique_lock lock(in->task_mutex);
  in->stop = true;
  in->task_wake.notify_all();
  // A minute at most: a task that never returns must not keep the game from closing.
  in->task_idle.wait_for(lock, std::chrono::seconds(60), [&] { return in->worker_gone && !in->service_on; });
}

uint32_t HostFileRead(const BnxHost* host, const char* relative, void** data, size_t* size) {
  if (data) *data = nullptr;
  if (size) *size = 0;
  std::filesystem::path path;
  if (!data || !size || !Resolve(Of(host), relative, &path)) return 0;
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) return 0;
  const std::streamoff length = in.tellg();
  if (length < 0 || uint64_t(length) > (256u << 20)) return 0;
  auto* buffer = static_cast<char*>(std::malloc(size_t(length) + 1));
  if (!buffer) return 0;
  in.seekg(0);
  if (length) in.read(buffer, length);
  if (!in) {
    std::free(buffer);
    return 0;
  }
  buffer[length] = 0;  // (a text file can be used as a C string)
  *data = buffer;
  *size = size_t(length);
  return 1;
}
uint32_t HostFileWrite(const BnxHost* host, const char* relative, const void* data, size_t size) {
  std::filesystem::path path;
  const Instance* in = Of(host);
  if (!Resolve(in, relative, &path) || path == in->folder || (!data && size)) return 0;
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::filesystem::path beside = path;
  beside += ".new";
  {
    std::ofstream out(beside, std::ios::binary | std::ios::trunc);
    if (!out) return 0;
    if (size) out.write(static_cast<const char*>(data), std::streamsize(size));
    out.flush();
    if (!out) {
      out.close();
      std::filesystem::remove(beside, ec);
      return 0;
    }
  }
  std::filesystem::rename(beside, path, ec);
  if (ec) {  // a file system whose rename does not replace (the SD card's)
    ec.clear();
    std::filesystem::remove(path, ec);
    ec.clear();
    std::filesystem::rename(beside, path, ec);
    if (ec) {
      std::error_code ignore;
      std::filesystem::remove(beside, ignore);
      return 0;
    }
  }
  return 1;
}
uint32_t HostDirList(const BnxHost* host, const char* relative, uint32_t recursive, BnxDirFn fn, void* user) {
  std::filesystem::path path;
  if (!fn || !Resolve(Of(host), relative ? relative : "", &path)) return 0;
  std::error_code ec;
  if (!std::filesystem::is_directory(path, ec)) return 0;
  const auto report = [&](const std::filesystem::directory_entry& e) {
    std::error_code e2;
    const bool dir = e.is_directory(e2);
    const uint64_t size = dir ? 0 : uint64_t(e.file_size(e2));
    const std::string rel = ToUtf8(e.path().lexically_relative(Of(host)->folder));
    fn(user, rel.c_str(), e2 ? 0 : size, dir ? 1u : 0u);
  };
  if (recursive) {
    for (std::filesystem::recursive_directory_iterator it(path, std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
      if (it.depth() > 12) it.disable_recursion_pending();
      report(*it);
    }
  } else {
    for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) report(*it);
  }
  return 1;
}
uint32_t HostDirMake(const BnxHost* host, const char* relative) {
  std::filesystem::path path;
  if (!Resolve(Of(host), relative, &path)) return 0;
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  return std::filesystem::is_directory(path, ec) ? 1 : 0;
}
uint32_t HostFileRemove(const BnxHost* host, const char* relative) {
  std::filesystem::path path;
  std::error_code ec;
  if (!Resolve(Of(host), relative, &path) || path == Of(host)->folder || std::filesystem::is_directory(path, ec)) return 0;
  ec.clear();
  std::filesystem::remove(path, ec);
  return ec ? 0 : 1;
}
uint64_t HostDiskFree(const BnxHost* host) {
  const Instance* in = Of(host);
  if (!in) return 0;
#ifdef __SWITCH__  // (its C++ library has no filesystem::space)
  struct statvfs v {};
  return ::statvfs(in->folder.c_str(), &v) == 0 ? uint64_t(v.f_bavail) * uint64_t(v.f_frsize ? v.f_frsize : v.f_bsize) : 0;
#else
  std::error_code ec;
  const auto space = std::filesystem::space(in->folder, ec);
  return ec ? 0 : uint64_t(space.available);
#endif
}
uint64_t HostUnixTime(const BnxHost*) { return uint64_t(std::time(nullptr)); }
const char* HostFolderDisplay(const BnxHost* host) {
  const Instance* in = Of(host);
  return in ? in->display.c_str() : "";
}

uint32_t HostTrackProbe(const BnxHost* host, const char* relative, BnxTrackTags* tags, char* error, size_t error_size) {
  if (error && error_size) error[0] = 0;
  const auto fail = [&](const std::string& why) -> uint32_t {
    if (error && error_size) std::snprintf(error, error_size, "%s", why.c_str());
    return 0;
  };
  BnxTrackTags local{};
  std::filesystem::path path;
  if (!Resolve(Of(host), relative, &path)) return fail("not a path in the plugin's folder");
  const auto& probe = S().services.track_probe;
  if (!probe) return fail("this host has no music decoder");
  std::string why;
  if (!probe(path, &local, &why)) return fail(why.empty() ? "the file cannot be played" : why);
  local.title[sizeof(local.title) - 1] = local.artist[sizeof(local.artist) - 1] = local.album[sizeof(local.album) - 1] = 0;
  if (tags) *tags = local;
  return 1;
}
uint32_t HostMusicSetChooser(const BnxHost* host, const BnxMusicChooser* chooser, void* user) {
  const Instance* in = Of(host);
  const auto& set = S().services.music_set_chooser;
  if (!in || !chooser || chooser->size < offsetof(BnxMusicChooser, on_original_enabled) || !chooser->choose || !set) return 0;
  return set(in->id, in->folder, chooser, user) ? 1 : 0;
}
void HostMusicReevaluate(const BnxHost*) {
  const auto& f = S().services.music_reevaluate;
  if (f) f();
}
int32_t HostOriginalEnabled(const BnxHost*, int32_t number) {
  const auto& f = S().services.original_enabled;
  return f ? int32_t(f(number)) : -1;
}
uint32_t HostSetOriginalEnabled(const BnxHost*, int32_t number, uint32_t enabled) {
  const auto& f = S().services.set_original_enabled;
  return f && f(number, enabled != 0) ? 1 : 0;
}
uint32_t HostMusicStatus(const BnxHost*, BnxMusicStatus* out) {
  const auto& f = S().services.music_status;
  if (!out || out->size < sizeof(BnxMusicStatus) || !f) return 0;
  BnxMusicStatus status{};
  status.size = uint32_t(sizeof(BnxMusicStatus));
  if (!f(&status)) return 0;
  const uint32_t size = out->size;  // (a later, larger structure keeps its own size word)
  std::memcpy(out, &status, sizeof(status));
  out->size = size;
  return 1;
}
uint32_t HostMusicControl(const BnxHost*, uint32_t action) {
  const auto& f = S().services.music_control;
  if (action != BNX_MUSIC_NEXT && action != BNX_MUSIC_PAUSE && action != BNX_MUSIC_RESUME) return 0;
  return f && f(action) ? 1 : 0;
}
uint32_t HostGuestRead(const BnxHost*, uint32_t address, void* dst, uint32_t size) {
  const auto& f = S().services.guest_read;
  return dst && f && f(address, dst, size) ? 1 : 0;
}
uint32_t HostGuestWrite(const BnxHost*, uint32_t address, const void* src, uint32_t size) {
  const auto& f = S().services.guest_write;
  return src && f && f(address, src, size) ? 1 : 0;
}
uint32_t HostGuestAlloc(const BnxHost*, uint32_t size) {
  const auto& f = S().services.guest_alloc;
  return f ? f(size) : 0;
}
uint32_t HostPageRegister(const BnxHost* host, const BnxPage* page) {
  const Instance* in = Of(host);
  const auto& f = S().services.page_register;
  if (!in || !page || page->size < sizeof(BnxPage) || !page->id || !page->menu_label || !page->title || !page->view ||
      !page->row || !page->event || !f)
    return 0;
  return f(in->id, page) ? 1 : 0;
}

// ---- MP-B 0.1.0 ---------------------------------------------------------------------------------------------------
// Sockets: the network service is started at a plugin's first socket. A handle is the plugin's own (owner = its host).
bool NetReady() {
  static std::once_flag once;
  static bool ready = false;
  std::call_once(once, [] {
    std::string error;
    ready = bnx::net::Start(&error);
    LogLine(ready ? BNX_LOG_INFO : BNX_LOG_ERROR, ready ? "[plugins] network service started" : "[plugins] no network service: " + error);
  });
  return ready;
}
int32_t HostNetOpen(const BnxHost* host, uint32_t kind) {
  if (!Of(host) || !NetReady()) return -1;
  return bnx::net::Open(host, kind);
}
int32_t HostNetBind(const BnxHost* host, int32_t s, uint32_t address, uint16_t port, uint32_t flags) {
  return bnx::net::Bind(host, s, address, port, flags);
}
int32_t HostNetListen(const BnxHost* host, int32_t s, int32_t backlog) { return bnx::net::Listen(host, s, backlog); }
int32_t HostNetAccept(const BnxHost* host, int32_t s, uint32_t* address, uint16_t* port) {
  return bnx::net::Accept(host, s, address, port);
}
int32_t HostNetConnect(const BnxHost* host, int32_t s, uint32_t address, uint16_t port) {
  return bnx::net::Connect(host, s, address, port);
}
int32_t HostNetSend(const BnxHost* host, int32_t s, const void* data, uint32_t size) { return bnx::net::Send(host, s, data, size); }
int32_t HostNetRecv(const BnxHost* host, int32_t s, void* data, uint32_t size) { return bnx::net::Recv(host, s, data, size); }
int32_t HostNetSendTo(const BnxHost* host, int32_t s, const void* data, uint32_t size, uint32_t address, uint16_t port) {
  return bnx::net::SendTo(host, s, data, size, address, port);
}
int32_t HostNetRecvFrom(const BnxHost* host, int32_t s, void* data, uint32_t size, uint32_t* address, uint16_t* port) {
  return bnx::net::RecvFrom(host, s, data, size, address, port);
}
int32_t HostNetPoll(const BnxHost* host, BnxNetPoll* items, uint32_t count, uint32_t timeout_ms) {
  return bnx::net::Poll(host, items, count, timeout_ms);
}
int32_t HostNetMulticast(const BnxHost* host, int32_t s, uint32_t group, uint32_t join) {
  return bnx::net::Multicast(host, s, group, join);
}
int32_t HostNetError(const BnxHost* host, int32_t s) { return bnx::net::Error(host, s); }
void HostNetClose(const BnxHost* host, int32_t s) { bnx::net::Close(host, s); }
uint32_t HostNetStatus(const BnxHost*, BnxNetStatus* out) {
  if (!out || out->size < sizeof(BnxNetStatus)) return 0;
  if (!NetReady()) {
    out->link = 0;
    std::snprintf(out->error, sizeof(out->error), "%s", "the console's network service did not start");
    return 1;
  }
  return bnx::net::Status(out) ? 1 : 0;
}
uint32_t HostNetResolve(const BnxHost*, const char* name, uint32_t* address) {
  if (!name || !address || !NetReady()) return 0;
  return bnx::net::Resolve(name, address) ? 1 : 0;
}
uint32_t HostTextInput(const BnxHost*, const char* header, const char* guide, const char* initial, uint32_t max_chars,
                       char* out, size_t out_size) {
  const auto& f = S().services.text_input;
  if (!f || !out || !out_size) return 2;
  std::string text;
  const uint32_t r = f(Bounded(header, 200), Bounded(guide, 400), Bounded(initial, 500), std::clamp<uint32_t>(max_chars, 1, 500), &text);
  if (r == 1) std::snprintf(out, out_size, "%s", text.c_str());
  return r;
}
uint32_t HostOnlineSet(const BnxHost* host, const BnxOnline* online) {
  const auto& f = S().services.online_set;
  if (!Of(host) || !f) return 0;
  if (online && (online->size < BNX_ONLINE_SIZE_V1 || !online->active)) return 0;
  return f(host, online) ? 1 : 0;
}
uint32_t HostPlayerName(const BnxHost*, char* out, size_t size) {
  const auto& f = S().services.player_name;
  std::string name;
  if (!out || !size || !f || !f(&name)) return 0;
  std::snprintf(out, size, "%s", name.c_str());
  return 1;
}
uint32_t HostModsList(const BnxHost*, BnxModFn fn, void* user) {
  const auto& f = S().services.mods_list;
  std::vector<ModEntry> mods;
  if (!fn || !f || !f(&mods)) return 0;
  for (const ModEntry& m : mods) {
    const BnxModInfo info = {m.folder.c_str(), m.id.c_str(), m.name.c_str(), m.version.c_str(),
                             m.enabled ? 1u : 0u, m.plugin ? 1u : 0u, m.running ? 1u : 0u};
    fn(user, &info);
  }
  return 1;
}
uint32_t HostPageOpen(const BnxHost* host, const char* page_id) {
  const Instance* in = Of(host);
  const auto& f = S().services.page_open;
  if (!in || !page_id || !f) return 0;
  return f(in->id) ? 1 : 0;  // (one page per plugin: its id names it)
}
void HostPageClose(const BnxHost* host) {
  const Instance* in = Of(host);
  const auto& f = S().services.page_close;
  if (in && f) f(in->id);
}
uint32_t HostStopping(const BnxHost* host) {
  Instance* in = Of(host);
  if (!in) return 1;
  std::lock_guard lock(in->task_mutex);
  return in->stop ? 1 : 0;
}
uint32_t HostPadConnect(const BnxHost* host, uint32_t user, uint32_t on) {
  const auto& f = S().services.pad_connect;
  return Of(host) && user < 4 && f && f(user, on != 0) ? 1 : 0;
}
uint32_t HostPadSet(const BnxHost* host, uint32_t user, const BnxPad* pad, uint32_t hold_ms) {
  const auto& f = S().services.pad_set;
  return Of(host) && user < 4 && pad && f && f(user, *pad, hold_ms) ? 1 : 0;
}
uint32_t HostGameState(const BnxHost* host, BnxGameState* out) {
  const auto& f = S().services.game_state;
  if (!Of(host) || !out || out->size < sizeof(BnxGameState) || !f) return 0;
  return f(out) ? 1 : 0;
}

// What the plugin held of the network, when its start failed or the game closes.
void ReleaseNetwork(Instance* in) {
  bnx::net::CloseAll(&in->host);
  const auto& f = S().services.online_set;
  if (f) f(&in->host, nullptr);
}

void FillHost(BnxHost* h) {
  h->abi = BNX_PLUGIN_ABI;
  h->size = uint32_t(sizeof(BnxHost));
  h->host_name = "burnout-nx";
  h->platform = PlatformName();
  h->log = &HostLog;
  h->alloc = &HostAlloc;
  h->free = &HostFree;
  h->time_ms = &HostTimeMs;
  h->random = &HostRandom;
  h->mutex_create = &HostMutexCreate;
  h->mutex_destroy = &HostMutexDestroy;
  h->mutex_lock = &HostMutexLock;
  h->mutex_unlock = &HostMutexUnlock;
  h->task_run = &HostTaskRun;
  h->file_read = &HostFileRead;
  h->file_write = &HostFileWrite;
  h->dir_list = &HostDirList;
  h->dir_make = &HostDirMake;
  h->folder_display = &HostFolderDisplay;
  h->track_probe = &HostTrackProbe;
  h->music_set_chooser = &HostMusicSetChooser;
  h->music_reevaluate = &HostMusicReevaluate;
  h->original_enabled = &HostOriginalEnabled;
  h->set_original_enabled = &HostSetOriginalEnabled;
  h->guest_read = &HostGuestRead;
  h->guest_write = &HostGuestWrite;
  h->guest_alloc = &HostGuestAlloc;
  h->page_register = &HostPageRegister;
  h->music_status = &HostMusicStatus;
  h->music_control = &HostMusicControl;
  // MP-B 0.1.0
  h->net_open = &HostNetOpen;
  h->net_bind = &HostNetBind;
  h->net_listen = &HostNetListen;
  h->net_accept = &HostNetAccept;
  h->net_connect = &HostNetConnect;
  h->net_send = &HostNetSend;
  h->net_recv = &HostNetRecv;
  h->net_sendto = &HostNetSendTo;
  h->net_recvfrom = &HostNetRecvFrom;
  h->net_poll = &HostNetPoll;
  h->net_multicast = &HostNetMulticast;
  h->net_error = &HostNetError;
  h->net_close = &HostNetClose;
  h->net_status = &HostNetStatus;
  h->net_resolve = &HostNetResolve;
  h->text_input = &HostTextInput;
  h->online_set = &HostOnlineSet;
  h->player_name = &HostPlayerName;
  h->mods_list = &HostModsList;
  h->page_open = &HostPageOpen;
  h->page_close = &HostPageClose;
  h->stopping = &HostStopping;
  h->pad_connect = &HostPadConnect;
  h->pad_set = &HostPadSet;
  h->game_state = &HostGameState;
  h->file_remove = &HostFileRemove;
  h->disk_free = &HostDiskFree;
  h->unix_time = &HostUnixTime;
  h->service_run = &HostServiceRun;
}

// A string the plugin's descriptor points to, read with a bound (the pointer was checked to be non-null only).
std::string Bounded(const char* s, size_t max) { return s ? std::string(s, strnlen(s, max)) : std::string(); }

}  // namespace

// ---- The host -------------------------------------------------------------------------------------------------------

PluginHost& PluginHost::Get() {
  static PluginHost host;
  return host;
}

void PluginHost::Configure(std::string host_version, GameServices services) {
  State& s = S();
  std::lock_guard lock(s.mutex);
  s.host_version = std::move(host_version);
  s.services = std::move(services);
}

bool PluginHost::Load(const std::filesystem::path& folder, const std::string& display) {
  State& s = S();
  PluginStatus status;
  status.folder = ToUtf8(folder.filename());
  status.id = Lower(status.folder);
  status.name = status.folder;

  const auto finish = [&](bool ok, std::string problem) {
    status.running = ok;
    status.problem = std::move(problem);
    if (ok)
      LogLine(BNX_LOG_INFO, "[plugins] " + status.folder + ": running (" + status.id + " " + status.version + ")");
    else
      LogLine(BNX_LOG_WARN, "[plugins] " + status.folder + ": not loaded: " + status.problem);
    std::lock_guard lock(s.mutex);
    const auto it = std::find_if(s.statuses.begin(), s.statuses.end(), [&](const PluginStatus& p) { return p.folder == status.folder; });
    if (it != s.statuses.end()) *it = status;
    else s.statuses.push_back(status);
    return ok;
  };

  Manifest manifest;
  if (!ReadManifest(folder, &manifest)) return finish(false, "its mod.ini cannot be read");
  if (!manifest.id.empty()) status.id = manifest.id;
  if (!manifest.name.empty()) status.name = manifest.name;
  status.version = manifest.version;
  if (!manifest.plugin) return finish(false, "its mod.ini does not say kind = plugin");
  if (!manifest.abi_given) return finish(false, "its mod.ini has no plugin_abi");
  if (manifest.abi != BNX_PLUGIN_ABI)
    return finish(false, "it was made for plugin interface " + std::to_string(manifest.abi) + ", this game has " +
                             std::to_string(BNX_PLUGIN_ABI) + (manifest.abi > BNX_PLUGIN_ABI ? " (update the game)" : " (update the mod)"));
  std::string host_version, refused;
  {
    std::lock_guard lock(s.mutex);  // (finish takes it too: nothing returns from inside)
    host_version = s.host_version;
    if (s.shut) refused = "the game is closing";
    for (const auto& other : s.instances)
      if (refused.empty() && other->id == status.id && other->init_called)
        refused = "another mod with the id '" + status.id + "' is loaded already (" + other->folder_name + ")";
  }
  if (!refused.empty()) return finish(false, refused);
  if (!manifest.host_min.empty() && CompareVersions(host_version, manifest.host_min) < 0)
    return finish(false, "it needs burnout-nx " + manifest.host_min + " or newer (this is " + host_version + ")");
  // What it needs: "id" or "id >= 1.2". A plugin that loaded before this one, or (the game's answer) any other mod
  // that is on.
  for (const std::string& need : manifest.needs) {
    const size_t op = need.find(">=");
    const std::string need_id = Trim(std::string_view(need).substr(0, op));
    const std::string need_version = op == std::string::npos ? std::string() : Trim(std::string_view(need).substr(op + 2));
    if (need_id.empty()) continue;
    bool found = false;
    std::string have;
    {
      std::lock_guard lock(s.mutex);
      for (const PluginStatus& p : s.statuses)
        if (p.running && p.id == need_id) {
          found = true;
          have = p.version;
        }
    }
    const auto present = s.services.mod_present;
    if (!found && present) found = present(need_id, &have);
    if (!found) return finish(false, "it needs the mod '" + need_id + "', which is not on (or loads after it)");
    if (!need_version.empty() && CompareVersions(have, need_version) < 0)
      return finish(false, "it needs '" + need_id + "' " + need_version + " or newer (found " + (have.empty() ? "no version" : have) + ")");
  }
  const std::string& file = manifest.ModuleFile();
  if (file.empty()) return finish(false, std::string("it has no module for this system (mod.ini: module_") + PlatformName() + ")");
  if (!PlainFileName(file)) return finish(false, "its module's name must be a file in the mod's own folder");
  const std::filesystem::path module_path = folder / FromUtf8(file);
  std::error_code ec;
  if (!std::filesystem::is_regular_file(module_path, ec)) return finish(false, "its module '" + file + "' is missing");

  auto instance = std::make_unique<Instance>();
  Instance* in = instance.get();
  in->folder = folder;
  in->folder_name = status.folder;
  in->display = display.empty() ? ToUtf8(folder) : display;
  in->id = status.id;
  FillHost(&in->host);

  std::string why;
  if (!LoadModule(module_path, &in->module, &why)) return finish(false, "its module '" + file + "': " + why);

  const BnxPluginInfo* info = in->module.main(BNX_PLUGIN_ABI);
  const auto refuse = [&](std::string problem) {
    UnloadModule(&in->module);  // nothing of it ran but bnx_plugin_main
    return finish(false, std::move(problem));
  };
  if (!info) return refuse("its module does not serve plugin interface " + std::to_string(BNX_PLUGIN_ABI));
  if (info->abi != BNX_PLUGIN_ABI)
    return refuse("its module was built for plugin interface " + std::to_string(info->abi) + ", this game has " + std::to_string(BNX_PLUGIN_ABI));
  if (info->size < sizeof(BnxPluginInfo)) return refuse("its module's descriptor is too short");
  if (!info->id || !info->init) return refuse("its module's descriptor is incomplete");
  const std::string module_id = Bounded(info->id, 64);
  if (module_id != status.id) return refuse("its module is '" + module_id + "', its mod.ini says '" + status.id + "'");
  if (info->host_size_min > sizeof(BnxHost))
    return refuse("its module needs a newer burnout-nx (it uses services this one does not have)");
  const std::string module_version = Bounded(info->version, 32);
  if (!module_version.empty()) status.version = module_version;
  const std::string module_name = Bounded(info->name, 64);
  if (!module_name.empty() && manifest.name.empty()) status.name = module_name;

  in->info = info;
  {
    std::lock_guard lock(s.mutex);
    in->host.host_version = s.host_version.c_str();  // (stable: Configure is called before the first Load)
    s.instances.push_back(std::move(instance));
  }
  in->init_called = true;
  const int32_t rc = info->init(&in->host);
  if (rc != 0) {
    // What it registered is forgotten, its queued tasks finished; its code stays (a thread may still be in it).
    StopTasks(in);
    ReleaseNetwork(in);
    const auto drop = s.services.drop;
    if (drop) drop(in->id);
    in->info = nullptr;
    in->id += " (failed)";  // so a second folder with the same id may still load
    return finish(false, "its start failed (code " + std::to_string(rc) + ")");
  }
  return finish(true, {});
}

bool PluginHost::Running(const std::string& id) const {
  State& s = S();
  std::lock_guard lock(s.mutex);
  return std::any_of(s.statuses.begin(), s.statuses.end(), [&](const PluginStatus& p) { return p.running && p.id == id; });
}

std::vector<PluginStatus> PluginHost::List() const {
  State& s = S();
  std::lock_guard lock(s.mutex);
  return s.statuses;
}

PluginStatus PluginHost::Status(const std::string& folder_name) const {
  State& s = S();
  std::lock_guard lock(s.mutex);
  for (const PluginStatus& p : s.statuses)
    if (p.folder == folder_name) return p;
  PluginStatus none;
  none.id.clear();
  return none;
}

void PluginHost::Shutdown() {
  State& s = S();
  std::vector<Instance*> running;
  {
    std::lock_guard lock(s.mutex);
    if (s.shut) return;
    s.shut = true;
    for (const auto& in : s.instances)
      if (in->info) running.push_back(in.get());
  }
  for (auto it = running.rbegin(); it != running.rend(); ++it) {
    StopTasks(*it);
    if ((*it)->info->shutdown) (*it)->info->shutdown();
    ReleaseNetwork(*it);
    LogLine(BNX_LOG_INFO, "[plugins] " + (*it)->folder_name + ": stopped");
  }
}

}  // namespace bnx
