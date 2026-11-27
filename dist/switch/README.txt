burnout-nx: Burnout Revenge (Xbox 360, title 454107DC) on the Nintendo Switch
=============================================================================

WORK IN PROGRESS. There is no release package yet. This page describes the layout of a test build and will become
the package's README when the port is qualified (docs/known-issues.md lists what is open).

A ReXGlue static recompilation built from the ultimate base: its SDK fork, its post-codegen CPU passes and reNut's
Direct3D-level renderer on plume's deko3d back end (no NVK). Your own game files are needed. A built NRO holds the
recompiled game code, so NROs are never distributed: you build yours from your own disc.

Credits: reNut's renderer by masterspike52 (its author permits its reuse in these ports), the ultimate base and the
ports whose fixes it carries, renut-nx, sa2-nx, NetherSX2_nx by NaGaa95 (MIT), battd_nx, bejeweled3-nx and the zuma
ports. GPL-3.0 where the sources are.

SD card layout
--------------
sdmc:/switch/burnout-nx/burnout-nx.nro     the program
sdmc:/switch/burnout-nx/renut.toml         player settings, read over the settings compiled into the NRO
                                           (app/burnout_switch_defaults.toml). Delete it and the next start writes
                                           the short default one (app/burnout_switch.toml).
sdmc:/switch/burnout-nx/game_root/         the disc's files: default.xex, data/, fe/, tracks/, sound/, ovid/ ...
                                           (extract your ISO; the ISO itself is not read). About 3.8 GB.
sdmc:/switch/burnout-nx/mods/              mods, one folder each (made at the first start, with a README.txt):
                                           mods/<mod>/files/... replaces game_root/... while the mod is on. Switched
                                           on and off in the game menu's Mods tab or in mods/mods.ini, for the next
                                           start. docs/mods.md.
sdmc:/switch/burnout-nx/logs/              written by the port: renut_001.log, deko3d.log, rex_stderr.log,
                                           rex/rex_profile.log

The executable must be version 0.0.0.4 (XDK 2.0.2417.0). No title update and no DLC are used.

Starting it
-----------
From the homebrew menu in application mode (the album applet has too little memory). A player file has to be created in game before the menus open. Buttons map by position: Xbox A is
the Switch's B, Xbox X is Y, Start is PLUS, the right trigger is ZR.

Builds
------
Guard build      checks every machine copy against its original while it runs. Larger and slower. For correctness
                 tests only: draw no speed conclusion from it.
Everyday build   for playing and measuring.

tools/stage_switch_latest.ps1 lays the newest build out in this shape under out/switch_latest and writes
BUILD_INFO.txt with what that build can do.

Not done yet
------------
renut_play.toml, renut_ab.toml, the matching ELF and source snapshot for console profiles, the four-core forwarder
and the web installer page.
