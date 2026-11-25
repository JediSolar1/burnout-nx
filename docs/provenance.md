# Provenance and dependency inventory

Where each part of this repository came from and under which licence. [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)
is the formal notice; this page is the working inventory behind it.

## How the tree was made

The repository started on 2026-11-19 as a copy of the files of
[renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base) (GPL-3.0), without its
history. That base is itself public and states that it holds no game files and no code generated from a game.

At the first publication every file was compared with the base snapshot it was copied from:

| Class | Files | Meaning |
| --- | --- | --- |
| Identical to the base | 23,293 | Inherited unchanged, with the base's own licences and notices |
| Modified from the base | 63 | The base's file with this port's changes; same licence as the file |
| New in this port | 20 at that time, plus the onboarding pages | Written for this port; licence of the folder they are in |

The 83 modified or new files were each read for embedded data before they were staged. None contains game code,
game data, shader code or an image of the executable. They hold addresses, offsets, counts and descriptions
obtained by reading the executable, which is what makes the port work with that one file and no other.

## Licences by folder

| Folder | Licence | Origin |
| --- | --- | --- |
| `app/` (except `app/thirdparty`), `tools/`, `docs/`, root pages | GPL-3.0 (`LICENSE`) | the base and the ports it gathers; this port |
| `app/src/renut_engine/gpu` | no licence file upstream; reused with its author's permission, distributed here under the repository's terms as in the base | reNut (masterspike52) through banjo-nx's adaptation |
| `sdk/` (except `sdk/thirdparty`) | BSD-3-Clause (`sdk/LICENSE`) | ReXGlue SDK (Tom Clay), portions from Xenia; the Horizon layer from nfsmw-nx |
| `shaders/`, `app/thirdparty/reblue-XenosRecomp` | MIT | XenosRecomp (hedge-dev) with the ports' changes |
| `app/thirdparty/plume` | MIT | plume (renderbag); deko3d backend from banjo-nx |
| `app/thirdparty/uam` | zlib; MIT for imported Mesa files; MPL-2.0 for SwitchWakerHD's patches | uam (fincs) |
| `app/thirdparty/imgui`, `sdk/thirdparty/imgui` | MIT | Dear ImGui, with its fonts (ProggyTiny MIT-style, Roboto and Cousine Apache-2.0, Karla OFL-1.1) |
| `app/thirdparty/smaa` | MIT | SMAA |

## Vendored libraries in `sdk/thirdparty`

| Library | Licence | Licence file in tree |
| --- | --- | --- |
| FFmpeg (libavcodec, libavutil) | LGPL-2.1-or-later | `COPYING.LGPLv2.1`, `LICENSE.md` |
| libmspack | LGPL-2.1 | `libmspack/COPYING.LIB` |
| glslang | BSD-3-Clause and others | `LICENSE.txt` |
| SPIRV-Tools | Apache-2.0 | `LICENSE` |
| SPIRV-Headers, Vulkan-Headers | MIT, Apache-2.0 | `LICENSE`, `LICENSE.md` |
| Vulkan-Loader | Apache-2.0 | `LICENSE.txt` |
| Vulkan Memory Allocator | MIT | `LICENSE.txt` |
| MoltenVK (ICD description only) | Apache-2.0 | `LICENSE` |
| fmt, spdlog | MIT | `LICENSE` |
| xxHash | BSD-2-Clause | `LICENSE` |
| SIMDe | MIT | `COPYING` |
| toml++ | MIT | `LICENSE` |
| o1heap | MIT | `LICENSE` |
| utfcpp | BSL-1.0 | `LICENSE` |
| CLI11 | BSD-3-Clause | `LICENSE` |
| inja (with nlohmann/json) | MIT | `LICENSE` |
| Catch2 | BSL-1.0 | `LICENSE.txt` |
| SDL3 | zlib | `LICENSE.txt` |
| Tracy | BSD-3-Clause | `LICENSE` |
| aes_128 | MIT | `LICENSE` |
| stb_image | public domain or MIT | in the header |
| tiny-aes-c | Unlicense | in the source |
| renderdoc_app.h | MIT | in the header |
| disruptorplus | MIT upstream (lewissbaker/disruptorplus); no licence text in the vendored headers | none in tree |
| crypto (RC4, Rijndael, SHA-256) | BSD-style and public domain, per file | in each file |
| disasm (PowerPC disassembler from GNU binutils) | GPL | in each file |
| dxbc checksum (AMD), dxc API headers (Microsoft, University of Illinois/NCSA licence), `pe/pe_image.h` (Microsoft PE format declarations) | per file | in each file |

`app/thirdparty/plume/contrib` carries D3D12MemoryAllocator (MIT), metal-cpp (Apache-2.0), volk (MIT),
Vulkan-Headers and VulkanMemoryAllocator. `app/thirdparty/reblue-XenosRecomp/thirdparty` carries fmt, smol-v
(public domain or MIT), xxHash and zstd (BSD-3-Clause or GPL-2.0).

All of the above are identical to the base's copies except two files with port changes:
`app/thirdparty/plume/CMakeLists.txt` (the NVK archive check only when NVK is linked) and
`app/thirdparty/reblue-XenosRecomp/XenosRecomp/shader_recompiler.cpp` (POSITION1 as an interpolator).

## Not vendored: you install these

devkitA64, libnx (ISC), deko3d (zlib), uam, LLVM, the Visual Studio Build Tools, Python, RenderDoc (MIT; its DXC
library and SPIR-V tools are used at build time and are not redistributed here).

## Items kept as the upstream projects publish them

- `sdk/thirdparty/pe/pe_image.h` carries a Microsoft copyright line. It is unchanged from the public ReXGlue SDK and
  Xenia trees.
- `sdk/thirdparty/vulkan-loader/tests/framework/data/binaries/*` are the loader's own dummy test libraries.
- `tools/forwarder/*.npdm` and `sdk/src/core/forwarder_npdm.inc` are homebrew metadata built from the JSON beside
  them, inherited from the base; they describe other ports and are unused here.
- `app/src/me/masseffect/*` and `app/src/native/shaders/*` hold host shader bytecode written for the renderer by the
  source ports (output ramp and EDRAM depth conversions). They are not game shaders.

## Trademarks

Burnout and Burnout Revenge are trademarks of Electronic Arts Inc. Nintendo Switch is a trademark of Nintendo. Xbox
360 is a trademark of Microsoft. This project is not affiliated with or endorsed by any of them, and ships none of
their artwork.
