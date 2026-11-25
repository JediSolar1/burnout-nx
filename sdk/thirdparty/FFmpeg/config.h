/* Platform dispatcher for the vendored, preconfigured FFmpeg subset.
 * Keep configuration selection local; no configure/download step is needed. */
#pragma once
#if defined(__SWITCH__)
#include "config_switch_aarch64.h"
#elif defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
#include "config_windows_aarch64.h"
#else
#include "config_windows_x86_64.h"
#endif
#elif defined(__ANDROID__)
#if defined(__aarch64__)
#include "config_android_aarch64.h"
#else
#include "config_android_x86_64.h"
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__)
#include "config_macos_aarch64.h"
#else
#include "config_macos_x86_64.h"
#endif
#elif defined(__linux__)
#if defined(__aarch64__)
#include "config_linux_aarch64.h"
#else
#include "config_linux_x86_64.h"
#endif
#else
#error Unsupported FFmpeg platform
#endif
#include "config_masseffect_wmv3.h"
