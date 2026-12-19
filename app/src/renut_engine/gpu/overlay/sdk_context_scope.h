// burnout-nx (2026-12-19): imgui_own_copy.h. Nothing on the Switch, which has one Dear ImGui.
#pragma once

#include <imgui.h>

#include <rex/ui/imgui_dialog.h>

struct SdkContextScope {
#if defined(_WIN32)
  SdkContextScope() : previous(ImGui::GetCurrentContext()) {
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(rex::ui::CurrentImGuiContext()));
  }
  ~SdkContextScope() { ImGui::SetCurrentContext(previous); }
  ImGuiContext* previous;
#else
  SdkContextScope() {}
#endif
};
