// burnout-nx (2026-12-29): what the port's own code tells the renderer about a texture, and hears from it, without the
// renderer's headers.
#pragma once

#include <atomic>
#include <cstdint>

namespace renut::gpu {

// Called before a texture's guest bytes are uploaded (rendering thread, State().mutex held), so that the port can paint its
// button icons into the game's own sheet first. It must not call the renderer. Null: none.
using BeforeUploadFn = void (*)(uint32_t resource_va, uint32_t physical, uint32_t guest_format, bool tiled, uint32_t width,
                                uint32_t height);
extern std::atomic<BeforeUploadFn> g_before_upload;

// The CPU has written `size` bytes of this texture. Any thread; not from g_before_upload.
void NoteTextureWritten(uint32_t resource_va, uint32_t guest_address, uint32_t size);

}  // namespace renut::gpu
