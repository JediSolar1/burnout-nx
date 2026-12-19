// burnout-nx (2026-12-19), the PC only. The program has a Dear ImGui of its own beside the SDK's (gpu.cmake says why), so
// the port's pages (burnout_mod_pages.cpp, game_menu.cpp) drew into a context that nothing presents: on the PC they
// answered keys and could not be seen. Both copies are the same 1.92.5 sources: a page takes the SDK's context for the
// length of its draw (SdkContextScope). The program's copy keeps its current context per thread, so that reNut's own
// overlay, on another thread, is not disturbed.
#pragma once

struct ImGuiContext;

#if defined(_WIN32)
extern thread_local ImGuiContext* g_renut_imgui_context;
#endif
#if defined(RENUT_IMGUI_OWN_COPY)
#define GImGui g_renut_imgui_context  // imgui_internal.h: a program's own current context
#endif
