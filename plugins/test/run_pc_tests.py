#!/usr/bin/env python3
"""Builds the proof-of-concept plugin (Windows and Switch, plus its two faulty variants) and the PC test harness, then
runs the harness. From the repository root, in a shell with the Visual Studio environment (tools\\pc_env.bat):

    python plugins/test/run_pc_tests.py [--no-switch]

Everything is written under out/plugins/ (ignored). Exit code 0: every check passed.
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGINS = os.path.dirname(HERE)
ROOT = os.path.dirname(PLUGINS)
OUT = os.path.join(ROOT, "out", "plugins")
BUILD = os.path.join(PLUGINS, "build_plugin.py")


def run(cmd, **kw):
    print("> " + " ".join(f'"{c}"' if " " in c else c for c in cmd), flush=True)
    r = subprocess.run(cmd, **kw)
    if r.returncode:
        sys.exit(f"run_pc_tests: failed ({r.returncode})")


def plugin(target, out, sources, defines=()):
    cmd = [sys.executable, BUILD, "--target", target, "--out", out]
    for d in defines:
        cmd += ["-D", d]
    run(cmd + sources)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-switch", action="store_true", help="skip the Switch module (no devkitA64 here)")
    args = ap.parse_args()

    poc = [os.path.join(PLUGINS, "poc", "poc_plugin.cpp")]
    d = os.path.join(OUT, "poc")
    good = plugin("windows", os.path.join(d, "poc.dll"), poc)
    wrong = plugin("windows", os.path.join(d, "poc_wrong_abi.dll"), poc, ["POC_WRONG_ABI"])
    fail = plugin("windows", os.path.join(d, "poc_fail_init.dll"), poc, ["POC_FAIL_INIT"])
    switch = None if args.no_switch else plugin("switch", os.path.join(d, "poc.bnx"), poc)

    llvm = os.environ.get("LLVM_BIN", "C:/Program Files/LLVM/bin")
    harness = os.path.join(OUT, "test", "plugin_harness.exe")
    os.makedirs(os.path.dirname(harness), exist_ok=True)
    host = os.path.join(PLUGINS, "host")
    run([os.path.join(llvm, "clang++.exe"), "--target=x86_64-pc-windows-msvc", "-std=c++20", "-O1", "-g", "-Wall",
         "-Wextra", "-D_CRT_SECURE_NO_WARNINGS", "-DBNX_MODULE_TEST_BUILD=1", "-I", os.path.join(PLUGINS, "include"),
         os.path.join(HERE, "plugin_harness.cpp"), os.path.join(host, "bnx_module.cpp"),
         os.path.join(host, "bnx_plugin_host.cpp"), os.path.join(host, "bnx_net.cpp"), "-lws2_32", "-fuse-ld=lld",
         "-o", harness])

    # The Jukebox plugin: its song-choice rules as a plain program, and the module itself for both platforms (a module
    # that does not link is a failure here, not at the first run).
    jb = os.path.join(PLUGINS, "jukebox")
    rules = os.path.join(OUT, "test", "jukebox_core_test.exe")
    run([os.path.join(llvm, "clang++.exe"), "--target=x86_64-pc-windows-msvc", "-std=c++20", "-O2",
         "-D_CRT_SECURE_NO_WARNINGS", os.path.join(jb, "jukebox_core_test.cpp"), "-fuse-ld=lld", "-o", rules])
    run([rules])
    jd = os.path.join(OUT, "jukebox")
    plugin("windows", os.path.join(jd, "jukebox.dll"), [os.path.join(jb, "jukebox_plugin.cpp")])
    if not args.no_switch:
        plugin("switch", os.path.join(jd, "jukebox.bnx"), [os.path.join(jb, "jukebox_plugin.cpp")])

    # MP-B 0.1.0: the multiplayer plugin's rules, its room (Xerenge's lobby over the game's network service) on
    # 127.0.0.1, and the module for both platforms.
    mpd = os.path.join(PLUGINS, "multiplayer")
    mp_rules = os.path.join(OUT, "test", "multiplayer_core_test.exe")
    run([os.path.join(llvm, "clang++.exe"), "--target=x86_64-pc-windows-msvc", "-std=c++20", "-O2",
         "-D_CRT_SECURE_NO_WARNINGS", os.path.join(mpd, "multiplayer_core_test.cpp"), "-fuse-ld=lld", "-o", mp_rules])
    run([mp_rules])
    mp_room = os.path.join(OUT, "test", "room_test.exe")
    run([os.path.join(llvm, "clang++.exe"), "--target=x86_64-pc-windows-msvc", "-std=c++20", "-O1", "-g",
         "-D_CRT_SECURE_NO_WARNINGS", "-I", os.path.join(PLUGINS, "include"), "-I", os.path.join(PLUGINS, "runtime"),
         "-I", host, "-I", mpd, os.path.join(mpd, "room_test.cpp"), os.path.join(mpd, "room.cpp"),
         os.path.join(mpd, "ealobby", "ealobby_shim.cpp"), os.path.join(mpd, "ealobby", "server.cpp"),
         os.path.join(mpd, "ealobby", "aries.cpp"), os.path.join(mpd, "ealobby", "locker.cpp"),
         os.path.join(host, "bnx_net.cpp"), "-lws2_32", "-fuse-ld=lld",
         "-o", mp_room])
    run([mp_room])
    mp_sources = [os.path.join(mpd, f) for f in ("multiplayer_plugin.cpp", "room.cpp")] + \
                 [os.path.join(mpd, "ealobby", f) for f in ("ealobby_shim.cpp", "server.cpp", "aries.cpp", "locker.cpp")]
    md = os.path.join(OUT, "multiplayer")
    run([sys.executable, BUILD, "--target", "windows", "--out", os.path.join(md, "multiplayer.dll"), "-I", mpd] + mp_sources)
    if not args.no_switch:
        run([sys.executable, BUILD, "--target", "switch", "--out", os.path.join(md, "multiplayer.bnx"), "-I", mpd] + mp_sources)

    # 2026-12-29: the Agent control plugin: its rules and the driven controllers', and the module for both platforms.
    ag = os.path.join(PLUGINS, "agent")
    ag_rules = os.path.join(OUT, "test", "agent_pads_test.exe")
    run([os.path.join(llvm, "clang++.exe"), "--target=x86_64-pc-windows-msvc", "-std=c++20", "-O1", "-Wall", "-Wextra",
         "-D_CRT_SECURE_NO_WARNINGS", "-I", os.path.join(ROOT, "sdk", "include"), "-I", ag,
         os.path.join(ag, "agent_pads_test.cpp"), "-fuse-ld=lld", "-o", ag_rules])
    run([ag_rules])
    ad = os.path.join(OUT, "agent")
    plugin("windows", os.path.join(ad, "agent.dll"), [os.path.join(ag, "agent_plugin.cpp")])
    if not args.no_switch:
        plugin("switch", os.path.join(ad, "agent.bnx"), [os.path.join(ag, "agent_plugin.cpp")])

    work = os.path.join(OUT, "test", "work")
    os.makedirs(work, exist_ok=True)
    cmd = [harness, work, good, wrong, fail] + ([switch] if switch else [])
    print("> " + " ".join(cmd), flush=True)
    r = subprocess.run(cmd)
    print("run_pc_tests: " + ("all checks passed" if r.returncode == 0 else f"FAILED ({r.returncode})"))
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
