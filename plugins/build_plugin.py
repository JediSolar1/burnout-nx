#!/usr/bin/env python3
"""Build one burnout-nx plugin module (plugins/README.md).

    python plugins/build_plugin.py --target switch  --out out/plugins/poc/poc_switch.bnx  plugins/poc/poc_plugin.cpp
    python plugins/build_plugin.py --target windows --out out/plugins/poc/poc_windows.dll plugins/poc/poc_plugin.cpp

switch:  devkitA64 (DEVKITPRO, default C:/devkitPro). A position-independent image linked with
         plugins/runtime/bnx_plugin.ld, the C++ and C libraries' code it uses inside it. The result is checked: only
         relative relocations, no thread-local data, no undefined symbols.
windows: clang++ for the MSVC ABI (LLVM_BIN, default C:/Program Files/LLVM/bin); run it from a shell that has the
         Visual Studio environment (call tools\\pc_env.bat first, as plugins\\build_plugins.bat does).

The runtime (plugins/runtime/bnx_runtime.cpp) is compiled in with the plugin's sources every time: a plugin is a few
files, and nothing is shared between two plugins' builds.
"""
import argparse
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.join(HERE, "runtime")
INCLUDE = os.path.join(HERE, "include")


def run(cmd):
    print("  " + " ".join(f'"{c}"' if " " in c else c for c in cmd), flush=True)
    r = subprocess.run(cmd)
    if r.returncode:
        sys.exit(f"build_plugin: the command failed ({r.returncode})")


def check_switch_image(path):
    """The image must be loadable by the host's mapper: ET_DYN AArch64, three PT_LOADs at most, RELATIVE relocations
    only, an entry point inside the code."""
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        sys.exit("build_plugin: not a 64-bit little-endian ELF")
    e_type, e_machine = struct.unpack_from("<HH", d, 16)
    e_entry, e_phoff = struct.unpack_from("<QQ", d, 24)
    e_phentsize, e_phnum = struct.unpack_from("<HH", d, 54)
    if e_type != 3 or e_machine != 183:
        sys.exit(f"build_plugin: type {e_type} machine {e_machine}: not a position-independent AArch64 image")
    loads, dyn = [], None
    for i in range(e_phnum):
        p_type, p_flags, p_offset, p_vaddr, _, p_filesz, p_memsz, _ = struct.unpack_from("<IIQQQQQQ", d, e_phoff + i * e_phentsize)
        if p_type == 1:
            loads.append((p_vaddr, p_memsz, p_filesz, p_offset, p_flags))
        elif p_type == 2:
            dyn = (p_offset, p_filesz)
        elif p_type == 7 and p_memsz:
            sys.exit("build_plugin: the image has thread-local storage")
    if not loads or dyn is None:
        sys.exit("build_plugin: no loadable part or no dynamic section")
    for vaddr, _, _, _, _ in loads:
        if vaddr & 0xFFF:
            sys.exit("build_plugin: a part does not start on a page")
    if not any(v <= e_entry < v + m and f & 1 for v, m, _, _, f in loads):
        sys.exit("build_plugin: the entry point is not in the code")
    tags = {}
    for off in range(dyn[0], dyn[0] + dyn[1], 16):
        tag, val = struct.unpack_from("<QQ", d, off)
        if tag == 0:
            break
        tags[tag] = val
    if 1 in tags:
        sys.exit("build_plugin: the image needs another library (DT_NEEDED)")
    if 36 in tags or 35 in tags:
        sys.exit("build_plugin: packed relative relocations (DT_RELR) are not supported by the host")
    rela, relasz = tags.get(7, 0), tags.get(8, 0)

    def file_off(va):
        for vaddr, memsz, filesz, offset, _ in loads:
            if vaddr <= va < vaddr + filesz:
                return offset + (va - vaddr)
        sys.exit(f"build_plugin: address {va:#x} is not in the file")

    count = 0
    if relasz:
        base = file_off(rela)
        for i in range(relasz // 24):
            r_offset, r_info, _ = struct.unpack_from("<QQq", d, base + i * 24)
            if r_info & 0xFFFFFFFF != 1027:  # R_AARCH64_RELATIVE
                sys.exit(f"build_plugin: relocation type {r_info & 0xFFFFFFFF} at {r_offset:#x}: the plugin refers to a "
                         "symbol it does not define (only relative relocations can be loaded)")
            count += 1
    size = max(v + m for v, m, _, _, _ in loads)
    print(f"  image: {len(d)} bytes on disk, {size} bytes mapped, {len(loads)} parts, {count} relocations, entry {e_entry:#x}")


def build_switch(args):
    dkp = os.environ.get("DEVKITPRO", "C:/devkitPro")
    if dkp.startswith("/") and os.name == "nt":  # an MSYS path (/opt/devkitpro) on Windows; on Linux it is real
        dkp = "C:/devkitPro"
    gxx = os.path.join(dkp, "devkitA64", "bin", "aarch64-none-elf-g++")
    strip = os.path.join(dkp, "devkitA64", "bin", "aarch64-none-elf-strip")
    flags = ["-std=gnu++20", "-O2", "-g0", "-fPIE", "-march=armv8-a+crc+crypto", "-mtune=cortex-a57", "-mtp=soft",
             "-ffunction-sections", "-fdata-sections", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
             "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fvisibility=hidden", "-fno-use-cxa-atexit",
             "-Wall", "-Wextra", "-D__SWITCH__", "-DBNX_PLUGIN_BUILD=1", "-I", INCLUDE, "-I", RUNTIME,
             # The C++ library's own checks (an index past the end stops the plugin with a line in the log). This
             # also has std::string's members compiled here, without exceptions, instead of taken from the library's
             # ready-made copy, which brings the library's exception machinery (and that needs threads).
             "-D_GLIBCXX_ASSERTIONS"]
    flags += [f"-D{d}" for d in args.define] + [x for i in args.include for x in ("-I", i)]
    link =["-nostdlib", "-pie", "-Wl,--no-dynamic-linker", "-Wl,-z,text", "-Wl,-z,now",
            "-Wl,-z,nodynamic-undefined-weak", "-Wl,--gc-sections", "-Wl,--no-undefined", "-Wl,--build-id=none",
            "-Wl,-T," + os.path.join(RUNTIME, "bnx_plugin.ld").replace("\\", "/"),
            "-Wl,-Map," + (args.out + ".map").replace("\\", "/")]
    unstripped = args.out + ".unstripped.elf"
    run([gxx] + flags + [os.path.join(RUNTIME, "bnx_runtime.cpp")] + args.sources + link +
        ["-Wl,--start-group", "-lstdc++", "-lm", "-lc", "-lgcc", "-Wl,--end-group", "-o", unstripped])
    run([strip, "--strip-all", "-o", args.out, unstripped])
    check_switch_image(args.out)


def build_windows(args):
    llvm = os.environ.get("LLVM_BIN", "C:/Program Files/LLVM/bin")
    clang = os.path.join(llvm, "clang++.exe")
    flags = ["--target=x86_64-pc-windows-msvc", "-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti", "-Wall",
             "-DBNX_PLUGIN_BUILD=1", "-D_CRT_SECURE_NO_WARNINGS", "-I", INCLUDE, "-I", RUNTIME]
    flags += [f"-D{d}" for d in args.define] + [x for i in args.include for x in ("-I", i)]
    run([clang] + flags + [os.path.join(RUNTIME, "bnx_runtime.cpp")] + args.sources +
        ["-shared", "-fuse-ld=lld", "-o", args.out])
    print(f"  dll: {os.path.getsize(args.out)} bytes")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", required=True, choices=("switch", "windows"))
    ap.add_argument("--out", required=True)
    ap.add_argument("-D", dest="define", action="append", default=[])
    ap.add_argument("-I", dest="include", action="append", default=[])
    ap.add_argument("sources", nargs="+")
    args = ap.parse_args()
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    (build_switch if args.target == "switch" else build_windows)(args)
    print(f"build_plugin: {args.out}")


if __name__ == "__main__":
    main()
