// burnout-nx plugin host (2026-12-02): loading one plugin module's code into the process.
//
// Windows: the module is a DLL (LoadLibrary), its entry the export bnx_plugin_main.
// Switch:  the module is a position-independent AArch64 image made by plugins/build_plugin.py (an ELF of type DYN
//          with relative relocations only). Horizon gives a homebrew program no dynamic loader, so the host is one:
//          it copies the image's parts into page-aligned heap memory, adds the load address to each relocation,
//          maps that memory as code (svcMapProcessCodeMemory, the call hbloader itself uses for an NRO) and gives
//          each part its permissions (code: read + execute; constants: read; data: read + write).
// Elsewhere: not supported (the load fails with a message).
//
// A module is loaded once and stays for the run. UnloadModule exists for the module that was loaded and then refused
// (wrong ABI, wrong id) before any of its code but bnx_plugin_main ran.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include <bnx_plugin.h>

namespace bnx {

struct Module {
  BnxPluginMainFn main = nullptr;  // bnx_plugin_main
  void* handle = nullptr;          // Windows: the HMODULE. Switch: the mapped address.
  void* backing = nullptr;         // Switch: the heap memory behind the mapping
  size_t size = 0;                 // Switch: the mapping's length
  explicit operator bool() const { return main != nullptr; }
};

// The file's suffix for this platform's modules: ".dll" (Windows), ".bnx" (Switch).
const char* ModuleSuffix();
// "windows", "switch" or "other".
const char* PlatformName();

// Loads the file. False with a reason in *error (one line, for the log and the MODS page).
bool LoadModule(const std::filesystem::path& file, Module* out, std::string* error);
void UnloadModule(Module* module);

// The checks the Switch loader makes on an image, on any platform (the PC test harness runs them on the Switch
// build's file). True when the image could be mapped; *mapped_size its length in memory.
bool CheckSwitchImage(const uint8_t* data, size_t size, size_t* mapped_size, std::string* error);

}  // namespace bnx
