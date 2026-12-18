/**
 * @file        rex/kernel/xam/switch_reload.h
 * @brief       Switch: load this NRO again through the homebrew loader
 */
#pragma once

#if defined(__SWITCH__)
namespace rex::kernel::xam {

// Asks the homebrew loader to load `nro_path` next (envSetNextLoad, the path as its argv), pauses every guest thread
// but the caller's, flushes the log and ends the process. Does not return. The caller checks envHasNextLoad() first.
[[noreturn]] void ReloadNroNow(const char* nro_path);

}  // namespace rex::kernel::xam
#endif
