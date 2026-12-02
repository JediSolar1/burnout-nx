// burnout-nx plugin runtime (2026-12-02): what a plugin written in C++ links besides its own sources.
//
// On the Switch a plugin is a free-standing image: it has the C and C++ libraries' code it uses linked in, but no
// operating system layer of its own (no heap, no files, no threads, no thread-local storage, no exceptions). This
// runtime gives it a heap (the host's alloc / free behind malloc and operator new), runs its static constructors
// before its init, and ends the program with a message where the C++ library would throw. On Windows a plugin is an
// ordinary DLL and almost none of this is needed; the same macro defines it.
//
// A plugin's source:
//
//   #include <bnx_runtime.h>
//   static int32_t Init(const BnxHost* host) { ...; return 0; }
//   BNX_PLUGIN_DEFINE("my-id", "My Plugin", "1.0.0", Init, nullptr)
//
// Rules for plugin code (the Switch build enforces most of them at link time):
//   - no thread_local, no std::thread / std::mutex / std::call_once (use the host's task_run and mutexes: bnx::Lock);
//   - no exceptions and no RTTI (built with -fno-exceptions -fno-rtti);
//   - no <iostream>, no <filesystem>, no stdio files (use the host's file functions);
//   - no floating point through printf / to_string (integers and strings are fine).
#pragma once

#include <bnx_plugin.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>

extern "C" {
// The host, from the plugin's init on (NULL before).
extern const BnxHost* g_bnx_host;
// Called by BNX_PLUGIN_DEFINE's init: keeps the host, checks its size, runs the static constructors (Switch).
int32_t bnx_runtime_init(const BnxHost* host, uint32_t host_size_min, int32_t (*init)(const BnxHost*));
}

namespace bnx {

inline const BnxHost* Host() { return g_bnx_host; }

// printf-style log lines (integers and strings only on the Switch, see above).
void Log(int level, const char* format, ...) __attribute__((format(printf, 2, 3)));

// A host mutex held for a scope.
class Mutex {
 public:
  Mutex() = default;
  Mutex(const Mutex&) = delete;
  Mutex& operator=(const Mutex&) = delete;
  // Made at the first Lock (a static Mutex is constructed before the host is known).
  void lock() {
    if (!m_) m_ = g_bnx_host->mutex_create(g_bnx_host);
    if (m_) g_bnx_host->mutex_lock(g_bnx_host, m_);
  }
  void unlock() {
    if (m_) g_bnx_host->mutex_unlock(g_bnx_host, m_);
  }
  // Call once from init, on one thread, so that no two threads race to make it.
  void Create() {
    if (!m_) m_ = g_bnx_host->mutex_create(g_bnx_host);
  }

 private:
  BnxMutex* m_ = nullptr;
};

class Lock {
 public:
  explicit Lock(Mutex& m) : m_(m) { m_.lock(); }
  ~Lock() { m_.unlock(); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  Mutex& m_;
};

}  // namespace bnx

#if defined(__SWITCH__)
#define BNX_ENTRY_SECTION __attribute__((section(".text.bnx_plugin_main")))  // first in the image (bnx_plugin.ld)
#else
#define BNX_ENTRY_SECTION
#endif

#define BNX_PLUGIN_DEFINE(ID, NAME, VERSION, INIT, SHUTDOWN)                                             \
  static int32_t bnx_init_trampoline_(const BnxHost* host) {                                             \
    return bnx_runtime_init(host, uint32_t(sizeof(BnxHost)), INIT);                                      \
  }                                                                                                      \
  static const BnxPluginInfo bnx_info_ = {BNX_PLUGIN_ABI, uint32_t(sizeof(BnxPluginInfo)), ID, NAME,     \
                                          VERSION, uint32_t(sizeof(BnxHost)), 0u, bnx_init_trampoline_,  \
                                          SHUTDOWN};                                                     \
  extern "C" BNX_PLUGIN_EXPORT BNX_ENTRY_SECTION                                                         \
  const BnxPluginInfo* bnx_plugin_main(uint32_t host_abi) {                                              \
    return host_abi == BNX_PLUGIN_ABI ? &bnx_info_ : nullptr;                                            \
  }
