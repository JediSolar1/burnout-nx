// burnout-nx plugin runtime (2026-12-02): see bnx_runtime.h.
#include <bnx_runtime.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

extern "C" {
const BnxHost* g_bnx_host = nullptr;
}

namespace bnx {

// A small formatter of our own on the Switch: the C library's printf family needs per-thread state the plugin does
// not have. %s %d %i %u %x %X %c %% and the widths / zero padding / l, ll, z lengths that go with them.
static void Format(char* out, size_t room, const char* f, va_list ap) {
  size_t n = 0;
  auto put = [&](char c) {
    if (n + 1 < room) out[n++] = c;
  };
  for (; *f; ++f) {
    if (*f != '%') {
      put(*f);
      continue;
    }
    ++f;
    bool zero = false, left = false;
    for (;; ++f) {
      if (*f == '0') zero = true;
      else if (*f == '-') left = true;
      else break;
    }
    int width = 0;
    while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
    int longs = 0;
    for (;; ++f) {
      if (*f == 'l') ++longs;
      else if (*f == 'z') longs = 2;
      else break;
    }
    char tmp[32];
    const char* s = tmp;
    size_t len = 0;
    switch (*f) {
      case 's': {
        s = va_arg(ap, const char*);
        if (!s) s = "(null)";
        len = std::strlen(s);
        zero = false;
        break;
      }
      case 'c':
        tmp[0] = char(va_arg(ap, int));
        len = 1;
        zero = false;
        break;
      case 'd':
      case 'i':
      case 'u':
      case 'x':
      case 'X': {
        unsigned long long v;
        bool negative = false;
        if (*f == 'd' || *f == 'i') {
          const long long sv = longs >= 2 ? va_arg(ap, long long) : longs == 1 ? va_arg(ap, long) : va_arg(ap, int);
          negative = sv < 0;
          v = negative ? 0ull - static_cast<unsigned long long>(sv) : static_cast<unsigned long long>(sv);
        } else {
          v = longs >= 2 ? va_arg(ap, unsigned long long) : longs == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
        }
        const unsigned base = (*f == 'x' || *f == 'X') ? 16u : 10u;
        const char* digits = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        char rev[24];
        size_t r = 0;
        do {
          rev[r++] = digits[v % base];
          v /= base;
        } while (v);
        if (negative) tmp[len++] = '-';
        while (r) tmp[len++] = rev[--r];
        break;
      }
      case '%':
        tmp[0] = '%';
        len = 1;
        zero = false;
        break;
      case 0:
        --f;
        continue;
      default:  // not supported: shown as written
        tmp[0] = '%';
        tmp[1] = *f;
        len = 2;
        zero = false;
        break;
    }
    const size_t pad = size_t(width) > len ? size_t(width) - len : 0;
    if (!left && !zero)
      for (size_t i = 0; i < pad; ++i) put(' ');
    size_t at = 0;
    if (zero && len && s[0] == '-') put(s[at++]);
    if (!left && zero)
      for (size_t i = 0; i < pad; ++i) put('0');
    for (; at < len; ++at) put(s[at]);
    if (left)
      for (size_t i = 0; i < pad; ++i) put(' ');
  }
  if (room) out[n] = 0;
}

void Log(int level, const char* format, ...) {
  if (!g_bnx_host || !g_bnx_host->log) return;
  char text[512];
  va_list ap;
  va_start(ap, format);
  Format(text, sizeof(text), format, ap);
  va_end(ap);
  g_bnx_host->log(g_bnx_host, level, text);
}

}  // namespace bnx

#if defined(__SWITCH__)
extern "C" {
extern void (*__bnx_init_array_start[])(void);
extern void (*__bnx_init_array_end[])(void);
}
#endif

extern "C" int32_t bnx_runtime_init(const BnxHost* host, uint32_t host_size_min, int32_t (*init)(const BnxHost*)) {
  if (!host || host->abi != BNX_PLUGIN_ABI || host->size < host_size_min || !host->log || !host->alloc || !host->free)
    return -1;  // (nothing can be logged without a host)
  static bool ran = false;
  if (ran) return -2;  // one init for the run
  ran = true;
  g_bnx_host = host;
#if defined(__SWITCH__)
  // The static constructors, now that the heap answers (the host has applied the relocations already).
  for (auto fn = __bnx_init_array_start; fn != __bnx_init_array_end; ++fn)
    if (*fn) (*fn)();
#endif
  return init ? init(host) : 0;
}

#if defined(__SWITCH__)
// ---- The Switch image's own C and C++ support --------------------------------------------------------------------

namespace {

[[noreturn]] void Die(const char* what) {
  if (g_bnx_host && g_bnx_host->log) {
    char text[200];
    const char* head = "plugin stopped: ";
    size_t n = 0;
    for (const char* p = head; *p && n + 1 < sizeof(text); ++p) text[n++] = *p;
    for (const char* p = what ? what : "?"; *p && n + 1 < sizeof(text); ++p) text[n++] = *p;
    text[n] = 0;
    g_bnx_host->log(g_bnx_host, BNX_LOG_ERROR, text);
  }
  __builtin_trap();
}

// The heap: the host's, with the size kept in front for realloc. 16 bytes of header keep the host's 16-byte
// alignment.
struct Header {
  size_t size;
  size_t magic;
};
constexpr size_t kMagic = 0x424E5850484541ull;  // "BNXPHEA"

void* Allocate(size_t size) {
  if (!g_bnx_host) return nullptr;  // (a static constructor that allocates would come here: none may)
  auto* h = static_cast<Header*>(g_bnx_host->alloc(g_bnx_host, size + sizeof(Header)));
  if (!h) return nullptr;
  h->size = size;
  h->magic = kMagic;
  return h + 1;
}
void Release(void* p) {
  if (!p) return;
  Header* h = static_cast<Header*>(p) - 1;
  if (h->magic != kMagic) Die("free of a pointer that is not the plugin's");
  h->magic = 0;
  g_bnx_host->free(g_bnx_host, h);
}

}  // namespace

extern "C" {

void* malloc(size_t size) { return Allocate(size); }
void free(void* p) { Release(p); }
void* calloc(size_t count, size_t size) {
  if (size && count > SIZE_MAX / size) return nullptr;
  void* p = Allocate(count * size);
  if (p) std::memset(p, 0, count * size);
  return p;
}
void* realloc(void* p, size_t size) {
  if (!p) return Allocate(size);
  if (!size) {
    Release(p);
    return nullptr;
  }
  Header* h = static_cast<Header*>(p) - 1;
  if (h->magic != kMagic) Die("realloc of a pointer that is not the plugin's");
  if (size <= h->size) return p;
  void* q = Allocate(size);
  if (!q) return nullptr;
  std::memcpy(q, p, h->size);
  Release(p);
  return q;
}
void* memalign(size_t alignment, size_t size) { return alignment <= 16 ? Allocate(size) : nullptr; }
void* aligned_alloc(size_t alignment, size_t size) { return memalign(alignment, size); }
int posix_memalign(void** out, size_t alignment, size_t size) {
  *out = memalign(alignment, size);
  return *out ? 0 : 12;  // ENOMEM
}
// The C library's own internal names for the same.
struct _reent;
void* _malloc_r(struct _reent*, size_t size) { return Allocate(size); }
void _free_r(struct _reent*, void* p) { Release(p); }
void* _calloc_r(struct _reent*, size_t count, size_t size) { return calloc(count, size); }
void* _realloc_r(struct _reent*, void* p, size_t size) { return realloc(p, size); }
void* _memalign_r(struct _reent*, size_t alignment, size_t size) { return memalign(alignment, size); }

[[noreturn]] void abort(void) { Die("abort()"); }
[[noreturn]] void _exit(int) { Die("exit()"); }
[[noreturn]] void exit(int) { Die("exit()"); }
int atexit(void (*)(void)) { return 0; }  // nothing is unloaded: nothing to run at exit
int __cxa_atexit(void (*)(void*), void*, void*) { return 0; }
void* __dso_handle = nullptr;
[[noreturn]] void __cxa_pure_virtual(void) { Die("a pure virtual call"); }
// Function-level statics (the plugin is built with -fno-threadsafe-statics, so these are not normally reached).
int __cxa_guard_acquire(uint64_t* guard) { return !*reinterpret_cast<uint8_t*>(guard); }
void __cxa_guard_release(uint64_t* guard) { *reinterpret_cast<uint8_t*>(guard) = 1; }
void __cxa_guard_abort(uint64_t*) {}

}  // extern "C"

void* operator new(size_t size) {
  void* p = Allocate(size ? size : 1);
  if (!p) Die("out of memory");
  return p;
}
void* operator new[](size_t size) { return operator new(size); }
void* operator new(size_t size, const std::nothrow_t&) noexcept { return Allocate(size ? size : 1); }
void* operator new[](size_t size, const std::nothrow_t&) noexcept { return Allocate(size ? size : 1); }
void operator delete(void* p) noexcept { Release(p); }
void operator delete[](void* p) noexcept { Release(p); }
void operator delete(void* p, size_t) noexcept { Release(p); }
void operator delete[](void* p, size_t) noexcept { Release(p); }

// Where the C++ library would throw, the plugin stops with a line in the log (it is built without exceptions).
namespace std {
[[noreturn]] void __throw_bad_alloc() { Die("std::bad_alloc"); }
[[noreturn]] void __throw_bad_array_new_length() { Die("std::bad_array_new_length"); }
[[noreturn]] void __throw_bad_cast() { Die("std::bad_cast"); }
[[noreturn]] void __throw_bad_function_call() { Die("std::bad_function_call"); }
[[noreturn]] void __throw_logic_error(const char* what) { Die(what); }
[[noreturn]] void __throw_domain_error(const char* what) { Die(what); }
[[noreturn]] void __throw_invalid_argument(const char* what) { Die(what); }
[[noreturn]] void __throw_length_error(const char* what) { Die(what); }
[[noreturn]] void __throw_out_of_range(const char* what) { Die(what); }
[[noreturn]] void __throw_out_of_range_fmt(const char* what, ...) { Die(what); }
[[noreturn]] void __throw_runtime_error(const char* what) { Die(what); }
[[noreturn]] void __throw_range_error(const char* what) { Die(what); }
[[noreturn]] void __throw_overflow_error(const char* what) { Die(what); }
[[noreturn]] void __throw_underflow_error(const char* what) { Die(what); }
[[noreturn]] void __throw_system_error(int) { Die("std::system_error"); }
// -D_GLIBCXX_ASSERTIONS (build_plugin.py): a failed check of the C++ library.
[[noreturn]] void __glibcxx_assert_fail(const char*, int, const char* function, const char* condition) noexcept {
  Die(condition ? condition : function ? function : "a C++ library check failed");
}
}  // namespace std

#endif  // __SWITCH__
