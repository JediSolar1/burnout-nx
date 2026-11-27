# Streaming and recording with switch-frame-tap

[switch-frame-tap](https://github.com/TomasUribe/switch-frame-tap) (GPL-2.0) is an Atmosphère sysmodule that streams
the running application's screen to a PC viewer over USB or the network, and the viewer records it to MP4. The port
links nothing from it and calls none of its services: the sysmodule watches the application's `queueBuffer` calls
through a `vi` service mitm, attaches to the process as a debugger (`svcDebugActiveProcess`), reads the finished
frame with `svcReadDebugProcessMemory` and encodes it with the console's VIC and NVENC. Homebrew is captured when it
runs as the application (a forwarder, or the homebrew menu in title-override / application mode), which is how the
port is started anyway.

What that asks of the port, and what the port does about it (2026-11-27):

| Need | Before | Now |
| --- | --- | --- |
| Survive a debugger being attached | The fault handler gave up on **every** fault while a debugger was attached (libnx's rule, kept in `sdk/src/core/exception_handler_switch.cpp`). Faults are normal here (uncommitted guest memory, watched pages, MMIO), so the first one would end the game. | `__nx_exception_ignoredebug = 1`: the debugger still sees each exception first; when it passes it on, the port's handler resolves it as usual. Always on, every build. |
| A presented buffer whose bytes are the picture | Swapchain images had `DkImageFlags_HwCompression`. | `banjo_frame_tap = true` creates them without it (plume `Deko3DOptions::presentCompression`). |
| A colour format the tool has verified (A8B8G8R8) | `B8G8R8A8_UNORM` (the tool lists BGRA as untested). | `banjo_frame_tap = true` presents `R8G8B8A8_UNORM` on deko3d. Pipelines on deko3d do not depend on the target format, so the present pipeline and the frame capture are unchanged. PC/Vulkan keeps B8G8R8A8. |
| Block-linear, at most 1920x1088, at most 10.5 MB a buffer | 1280x720 handheld, 1920x1080 docked, block-linear (deko3d's default). | Unchanged; both fit. |

`banjo_frame_tap` is off by default and on in the `debug-beta` kind's `renut.toml` (`tools/make_release.ps1`). It
is read once at start (`kInitOnly`). The renderer log prints `Swapchain: N images (banjo_frame_tap: R8G8B8A8,
uncompressed)` and `Debugger attached: yes|no` when the device starts, so a tester's log shows whether the stream
was attached. `deko3d.log` adds `, uncompressed` to its `swapchain:` line.

Faults: in normal play the port takes none (`faults/s: emulated read 0, ...` in the 10-second report lines of
recent console logs), so the per-fault debugger round trip should not cost speed; loading may take a few.

Cost: no compression on the two or three swapchain images, written once and read once per frame. Measure before
calling it free; the stream itself also takes memory bandwidth (the tool's `memory_boost` raises the memory clock).

Not covered: installing the sysmodule (it lives in `atmosphere/contents`, outside the port's folder, so testers
install it themselves), and cheats (the tool's reads become about five times slower with the cheat engine on).
