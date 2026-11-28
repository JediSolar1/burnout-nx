#!/usr/bin/env python3
"""burnout-nx: the SD maker as a folder a player can download, extract and run.

    python tools/sd_maker/make_bundle.py [--out <folder>] [--name <name>]

Writes <out>/<name>.zip (default out/sd_maker/bundle/burnout-nx-sd-maker.zip) with only the installer's own files:

    Burnout SD Maker.bat            double-click to open the window
    README.txt                      what it needs and how to use it
    LICENSE, THIRD_PARTY_NOTICES.md
    nro/PUT_YOUR_NRO_HERE.txt       where a finished burnout-nx.nro goes
    tools/burnout_sd_maker.bat, tools/sd_maker/*.py, tools/extract_iso.py, tools/burnout_media/*.py
    docs/sd-maker.md, docs/media-compression-burnout.md

The files keep their places in the repository, so the tool finds them the same way in both. No game file, no NRO and
no compiled code goes in: the script lists what it packs and stops if anything else would. Python is not packed
either (docs/sd-maker.md, "Releasing the tool", says why and what a player installs).
"""
import argparse
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))

FILES = [
    "LICENSE",
    "THIRD_PARTY_NOTICES.md",
    "docs/sd-maker.md",
    "docs/media-compression-burnout.md",
    "tools/burnout_sd_maker.bat",
    "tools/extract_iso.py",
    "tools/sd_maker/sd_maker.py",
    "tools/sd_maker/sd_maker_gui.py",
    "tools/burnout_media/asf.py",
    "tools/burnout_media/compress_game_root.py",
    "tools/burnout_media/hevc_asf_pack.py",
]
ALLOWED = (".py", ".bat", ".md", ".txt", "LICENSE")

LAUNCHER = """@echo off
rem Opens the Burnout Revenge SD card maker.
call "%~dp0tools\\burnout_sd_maker.bat" %*
"""

NRO_NOTE = """Put a finished burnout-nx.nro here and the SD maker offers it by itself.

The NRO is Burnout Revenge's own code, recompiled for the Switch. It is made from a disc and is not part of this
download. Two ways to get one:
  - build it: in the window, Advanced options, "Build it on this PC from the disc", with the burnout-nx source and
    the development tools installed (the source's BUILDING.md);
  - use one you built before on another PC.
"""

README = """Burnout Revenge for Nintendo Switch: SD card maker
====================================================

This tool turns YOUR OWN Burnout Revenge (Xbox 360, North America, title 454107DC) disc image into the folder the
Switch port runs from:

    <SD card>/switch/burnout-nx/burnout-nx.nro     the game program
    <SD card>/switch/burnout-nx/renut.toml         settings
    <SD card>/switch/burnout-nx/game_root/         your disc's files

It contains no game files, no disc image and no game program. Never share the folder it makes.

You need
  - Windows 10 or 11 (64-bit).
  - Python 3.10 or newer from python.org, installed with its default options ("tcl/tk" and "py launcher" on).
  - Your disc as a plain .iso.
  - A burnout-nx.nro (see nro/PUT_YOUR_NRO_HERE.txt), or the burnout-nx source and its development tools to build it.
  - A Switch with custom firmware (Atmosphere) and a homebrew menu.
  Optional, for compression:
  - "Smaller":  the lz4 module:  py -m pip install lz4
  - "Smallest": also ffmpeg and ffprobe on PATH (with an NVIDIA card, or built with libx265).

Use
  1. Double-click "Burnout SD Maker.bat".
  2. Choose the disc image, then the SD card (or a folder), the build mode and the compression.
  3. Press Build. The tool checks everything first, shows its progress, and checks what it wrote before it says Done.
  4. If you chose a folder, copy its "switch" folder to the root of the SD card.
  5. On the console start "Burnout Revenge" from the homebrew menu, opened in application mode
     (hold R while starting any game).

If something fails, the window says what went wrong and what to do. "Save log..." writes the log to a file you can
send along with a question. More detail: docs/sd-maker.md.
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default=os.path.join(REPO, "out", "sd_maker", "bundle"))
    ap.add_argument("--name", default="burnout-nx-sd-maker")
    args = ap.parse_args()
    for rel in FILES:
        if not (rel.endswith(ALLOWED) or os.path.basename(rel) in ALLOWED):
            sys.exit("%s is not a kind of file the bundle may hold" % rel)
        if not os.path.isfile(os.path.join(REPO, rel)):
            sys.exit("missing %s" % rel)
    os.makedirs(args.out, exist_ok=True)
    target = os.path.join(args.out, args.name + ".zip")
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for rel in FILES:
            z.write(os.path.join(REPO, rel), "%s/%s" % (args.name, rel))
        z.writestr("%s/Burnout SD Maker.bat" % args.name, LAUNCHER.replace("\n", "\r\n"))
        z.writestr("%s/README.txt" % args.name, README.replace("\n", "\r\n"))
        z.writestr("%s/nro/PUT_YOUR_NRO_HERE.txt" % args.name, NRO_NOTE.replace("\n", "\r\n"))
        names = z.namelist()
    print("%s: %d files, %d bytes" % (target, len(names), os.path.getsize(target)))
    for name in names:
        print("  " + name)
    return 0


if __name__ == "__main__":
    sys.exit(main())
