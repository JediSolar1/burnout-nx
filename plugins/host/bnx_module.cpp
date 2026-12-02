// burnout-nx plugin host (2026-12-02): see bnx_module.h.
#include "bnx_module.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__SWITCH__)
#include <malloc.h>
#include <switch.h>
#endif

namespace bnx {

namespace {

// ---- The image format (ELF64, little endian, AArch64, type DYN) -------------------------------------------------

constexpr size_t kPage = 0x1000;
constexpr size_t kImageMax = 64u << 20;  // a plugin is some hundreds of KB; this only bounds a damaged header

struct Ehdr {
  uint8_t ident[16];
  uint16_t type, machine;
  uint32_t version;
  uint64_t entry, phoff, shoff;
  uint32_t flags;
  uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct Phdr {
  uint32_t type, flags;
  uint64_t offset, vaddr, paddr, filesz, memsz, align;
};
struct Dyn {
  uint64_t tag, value;
};
struct Rela {
  uint64_t offset, info;
  int64_t addend;
};
static_assert(sizeof(Ehdr) == 64 && sizeof(Phdr) == 56 && sizeof(Rela) == 24);

constexpr uint32_t kPtLoad = 1, kPtDynamic = 2, kPtTls = 7;
constexpr uint32_t kPfX = 1, kPfW = 2;
constexpr uint64_t kDtNull = 0, kDtNeeded = 1, kDtRela = 7, kDtRelaSz = 8, kDtRelaEnt = 9, kDtRelrSz = 35, kDtRelr = 36;
constexpr uint32_t kRelRelative = 1027;  // R_AARCH64_RELATIVE

struct Part {
  uint64_t vaddr, memsz, filesz, offset;
  uint32_t flags;
};

struct Image {
  std::vector<Part> parts;
  uint64_t entry = 0;
  uint64_t rela = 0, rela_size = 0;  // addresses in the image
  size_t mapped = 0;                 // length in memory, whole pages
};

std::string Hex(uint64_t v) {
  char b[24];
  std::snprintf(b, sizeof(b), "0x%llx", static_cast<unsigned long long>(v));
  return b;
}

// Reads and checks the headers. Everything the mapper relies on is checked here, so that a damaged or hostile-looking
// file is refused with a sentence instead of crashing the game (it is still not a security boundary: a plugin that
// loads runs with the game's rights).
bool Parse(const uint8_t* d, size_t size, Image* image, std::string* error) {
  const auto fail = [&](std::string why) {
    *error = std::move(why);
    return false;
  };
  if (size < sizeof(Ehdr)) return fail("the file is too short to be a plugin module");
  Ehdr eh;
  std::memcpy(&eh, d, sizeof(eh));
  if (std::memcmp(eh.ident, "\x7f" "ELF", 4) != 0) return fail("not a plugin module (no ELF header)");
  if (eh.ident[4] != 2 || eh.ident[5] != 1) return fail("not a 64-bit little-endian module");
  if (eh.type != 3 || eh.machine != 183) return fail("not a position-independent AArch64 module (built for another system?)");
  if (eh.phentsize != sizeof(Phdr) || eh.phnum == 0 || eh.phnum > 16) return fail("unexpected program header table");
  if (eh.phoff > size || uint64_t(eh.phnum) * sizeof(Phdr) > size - eh.phoff) return fail("the program header table is cut off");

  uint64_t dyn_off = 0, dyn_size = 0;
  bool has_dyn = false;
  uint64_t end = 0;
  for (unsigned i = 0; i < eh.phnum; ++i) {
    Phdr ph;
    std::memcpy(&ph, d + eh.phoff + i * sizeof(Phdr), sizeof(ph));
    if (ph.type == kPtLoad) {
      if (ph.vaddr & (kPage - 1)) return fail("a part of the module does not start on a page");
      if (ph.filesz > ph.memsz) return fail("a part of the module is longer in the file than in memory");
      if (ph.memsz > kImageMax || ph.vaddr > kImageMax) return fail("the module is implausibly large");
      if (ph.offset > size || ph.filesz > size - ph.offset) return fail("a part of the module is cut off (damaged file?)");
      if ((ph.flags & kPfX) && (ph.flags & kPfW)) return fail("a part of the module is both writable and executable");
      if (ph.vaddr < end) return fail("the module's parts overlap or are out of order");
      end = (ph.vaddr + ph.memsz + kPage - 1) & ~uint64_t(kPage - 1);
      image->parts.push_back({ph.vaddr, ph.memsz, ph.filesz, ph.offset, ph.flags});
    } else if (ph.type == kPtDynamic) {
      if (ph.offset > size || ph.filesz > size - ph.offset) return fail("the module's dynamic section is cut off");
      dyn_off = ph.offset;
      dyn_size = ph.filesz;
      has_dyn = true;
    } else if (ph.type == kPtTls && ph.memsz) {
      return fail("the module uses thread-local storage, which a plugin cannot");
    }
  }
  if (image->parts.empty()) return fail("the module has nothing to load");
  if (end == 0 || end > kImageMax) return fail("the module is implausibly large");
  image->mapped = size_t(end);

  if (has_dyn) {
    uint64_t rela_ent = sizeof(Rela);
    for (uint64_t at = 0; at + sizeof(Dyn) <= dyn_size; at += sizeof(Dyn)) {
      Dyn dn;
      std::memcpy(&dn, d + dyn_off + at, sizeof(dn));
      if (dn.tag == kDtNull) break;
      if (dn.tag == kDtNeeded) return fail("the module needs another library, which a plugin cannot");
      if (dn.tag == kDtRelr || dn.tag == kDtRelrSz) return fail("the module uses packed relocations (rebuild it with plugins/build_plugin.py)");
      if (dn.tag == kDtRela) image->rela = dn.value;
      if (dn.tag == kDtRelaSz) image->rela_size = dn.value;
      if (dn.tag == kDtRelaEnt) rela_ent = dn.value;
    }
    if (rela_ent != sizeof(Rela)) return fail("unexpected relocation entry size");
  }

  // Each address the mapper will read or write, checked against the parts.
  const auto in_file = [&](uint64_t va, uint64_t len, uint64_t* off) {
    for (const Part& p : image->parts)
      if (va >= p.vaddr && len <= p.filesz && va - p.vaddr <= p.filesz - len) {
        *off = p.offset + (va - p.vaddr);
        return true;
      }
    return false;
  };
  const auto writable = [&](uint64_t va, uint64_t len) {
    for (const Part& p : image->parts)
      if (va >= p.vaddr && len <= p.memsz && va - p.vaddr <= p.memsz - len) return (p.flags & kPfX) == 0;
    return false;
  };
  if (image->rela_size) {
    uint64_t off = 0;
    if (image->rela_size % sizeof(Rela) || !in_file(image->rela, image->rela_size, &off))
      return fail("the module's relocation table is not inside it");
    for (uint64_t i = 0; i < image->rela_size / sizeof(Rela); ++i) {
      Rela r;
      std::memcpy(&r, d + off + i * sizeof(Rela), sizeof(r));
      if (uint32_t(r.info) != kRelRelative)
        return fail("the module refers to a symbol it does not contain (relocation type " + std::to_string(uint32_t(r.info)) + ")");
      if (!writable(r.offset, 8)) return fail("a relocation at " + Hex(r.offset) + " is outside the module's data");
      if (r.addend < 0 || uint64_t(r.addend) > image->mapped) return fail("a relocation at " + Hex(r.offset) + " points outside the module");
    }
  }
  bool entry_ok = false;
  for (const Part& p : image->parts)
    if ((p.flags & kPfX) && eh.entry >= p.vaddr && eh.entry - p.vaddr < p.filesz && (eh.entry & 3) == 0) entry_ok = true;
  if (!entry_ok) return fail("the module's entry point is not in its code");
  image->entry = eh.entry;
  return true;
}

#if defined(__SWITCH__) || defined(BNX_MODULE_TEST_BUILD)
// The image as it will sit in memory at `base`: the parts copied, the rest zero, the relocations applied.
void Build(const uint8_t* d, const Image& image, uint8_t* memory, uint64_t base) {
  std::memset(memory, 0, image.mapped);
  for (const Part& p : image.parts) std::memcpy(memory + p.vaddr, d + p.offset, size_t(p.filesz));
  if (!image.rela_size) return;
  // (Parse checked the table is in a part's file bytes: it is in `memory` at its own address now.)
  for (uint64_t i = 0; i < image.rela_size / sizeof(Rela); ++i) {
    Rela r;
    std::memcpy(&r, memory + image.rela + i * sizeof(Rela), sizeof(r));
    const uint64_t value = base + uint64_t(r.addend);
    std::memcpy(memory + r.offset, &value, sizeof(value));
  }
}
#endif

[[maybe_unused]] bool ReadFile(const std::filesystem::path& file, std::vector<uint8_t>* data, std::string* error) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in) {
    *error = "the module file cannot be opened";
    return false;
  }
  const std::streamoff length = in.tellg();
  if (length <= 0 || uint64_t(length) > kImageMax) {
    *error = length <= 0 ? "the module file is empty" : "the module file is implausibly large";
    return false;
  }
  data->resize(size_t(length));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(data->data()), length);
  if (!in) {
    *error = "the module file cannot be read";
    return false;
  }
  return true;
}

}  // namespace

bool CheckSwitchImage(const uint8_t* data, size_t size, size_t* mapped_size, std::string* error) {
  Image image;
  std::string why;
  if (!Parse(data, size, &image, &why)) {
    if (error) *error = why;
    return false;
  }
  if (mapped_size) *mapped_size = image.mapped;
#if defined(BNX_MODULE_TEST_BUILD)
  // The test harness: the image is also laid out as the Switch loader would, between two guard blocks that must
  // come out untouched (a write outside the image is the fault the checks exist to rule out).
  constexpr size_t kGuard = 256;
  std::vector<uint8_t> memory(image.mapped + 2 * kGuard, 0xA5);
  Build(data, image, memory.data() + kGuard, 0x7100000000ull);
  for (size_t i = 0; i < kGuard; ++i)
    if (memory[i] != 0xA5 || memory[kGuard + image.mapped + i] != 0xA5) {
      if (error) *error = "TEST FAILURE: the loader wrote outside the image";
      std::abort();
    }
#endif
  return true;
}

#if defined(_WIN32)

const char* ModuleSuffix() { return ".dll"; }
const char* PlatformName() { return "windows"; }

bool LoadModule(const std::filesystem::path& file, Module* out, std::string* error) {
  *out = {};
  std::error_code ec;
  const std::filesystem::path full = std::filesystem::absolute(file, ec);
  if (ec || !std::filesystem::is_regular_file(full, ec)) {
    *error = "the module file is missing";
    return false;
  }
  // Without the message box Windows shows for a DLL that is not one.
  const UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  const HMODULE module = LoadLibraryExW(full.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  const DWORD code = GetLastError();
  SetErrorMode(old_mode);
  if (!module) {
    *error = code == ERROR_BAD_EXE_FORMAT ? "not a module for this system (damaged, or built for another one)"
                                          : "Windows could not load the module (error " + std::to_string(code) + ")";
    return false;
  }
  const FARPROC main = GetProcAddress(module, BNX_PLUGIN_MAIN_NAME);
  if (!main) {
    FreeLibrary(module);
    *error = "the module has no " BNX_PLUGIN_MAIN_NAME " (not a burnout-nx plugin)";
    return false;
  }
  out->main = reinterpret_cast<BnxPluginMainFn>(reinterpret_cast<void*>(main));
  out->handle = module;
  return true;
}

void UnloadModule(Module* module) {
  if (module->handle) FreeLibrary(static_cast<HMODULE>(module->handle));
  *module = {};
}

#elif defined(__SWITCH__)

namespace {

// hbloader passes the process handle; an emulator runs the NRO without a loader, and the current-process
// pseudo-handle stands in (as sdk/src/core/guest_memory_switch.cpp does).
Handle Proc() {
  const Handle h = envGetOwnProcessHandle();
  return h != INVALID_HANDLE ? h : CUR_PROCESS_HANDLE;
}

std::string ResultText(const char* what, Result rc) {
  char b[96];
  std::snprintf(b, sizeof(b), "%s failed (0x%x)", what, unsigned(rc));
  return b;
}

}  // namespace

const char* ModuleSuffix() { return ".bnx"; }
const char* PlatformName() { return "switch"; }

bool LoadModule(const std::filesystem::path& file, Module* out, std::string* error) {
  *out = {};
  std::vector<uint8_t> data;
  if (!ReadFile(file, &data, error)) return false;
  Image image;
  if (!Parse(data.data(), data.size(), &image, error)) return false;

  auto* backing = static_cast<uint8_t*>(memalign(kPage, image.mapped));
  if (!backing) {
    *error = "out of memory for the module";
    return false;
  }
  // The address first, then the image built for that address, then the mapping: all under the address-space lock,
  // so nothing else takes the address in between.
  virtmemLock();
  void* address = virtmemFindCodeMemory(image.mapped, kPage);
  Result rc = 0;
  if (address) {
    Build(data.data(), image, backing, reinterpret_cast<uint64_t>(address));
    rc = svcMapProcessCodeMemory(Proc(), reinterpret_cast<u64>(address), reinterpret_cast<u64>(backing), image.mapped);
  }
  virtmemUnlock();
  if (!address || R_FAILED(rc)) {
    free(backing);
    *error = address ? ResultText("mapping the module", rc) : "no address space for the module";
    return false;
  }
  const u64 base = reinterpret_cast<u64>(address);
  for (const Part& p : image.parts) {
    const u64 length = (p.memsz + kPage - 1) & ~u64(kPage - 1);
    if (!length) continue;
    const u32 perm = (p.flags & kPfX) ? Perm_Rx : (p.flags & kPfW) ? Perm_Rw : Perm_R;
    rc = svcSetProcessMemoryPermission(Proc(), base + p.vaddr, length, perm);
    if (R_FAILED(rc)) {
      svcUnmapProcessCodeMemory(Proc(), base, reinterpret_cast<u64>(backing), image.mapped);
      free(backing);
      *error = ResultText("setting the module's memory permissions", rc);
      return false;
    }
  }
  armICacheInvalidate(address, image.mapped);
  out->main = reinterpret_cast<BnxPluginMainFn>(base + image.entry);
  out->handle = address;
  out->backing = backing;
  out->size = image.mapped;
  return true;
}

void UnloadModule(Module* module) {
  if (module->handle && module->backing) {
    const Result rc = svcUnmapProcessCodeMemory(Proc(), reinterpret_cast<u64>(module->handle),
                                                reinterpret_cast<u64>(module->backing), module->size);
    if (R_SUCCEEDED(rc)) free(module->backing);  // (when it failed the memory stays mapped: it is left alone)
  }
  *module = {};
}

#else

const char* ModuleSuffix() { return ".so"; }
const char* PlatformName() { return "other"; }
bool LoadModule(const std::filesystem::path&, Module* out, std::string* error) {
  *out = {};
  *error = "plugins are not supported on this system";
  return false;
}
void UnloadModule(Module* module) { *module = {}; }

#endif

}  // namespace bnx
