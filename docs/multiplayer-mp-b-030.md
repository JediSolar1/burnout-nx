# MP-B-0.3.0: Online menu, Burnout Clips servers, and the base's ports 513 to 662

MP-B-0.3.0 is the next experimental multiplayer build after [MP-B-0.2.2](multiplayer-mp-b-022.md): host 0.5.7,
plugin `multiplayer` 0.3.0, and the lobby server as in 0.2.2, also run in Docker as the TALLY server. It still does
not replace the normal single-player release.

Status of each claim: **PC** means tested on the Windows build of this revision; **emulator** means Ryujinx with the
Switch guard build of this revision; **console** means a Switch. Nothing in this release was tested on a console.

## What changed

### Online menu (host `app/src/mp/burnout_online.cpp`, `app/src/burnout_menu_patch.cpp`)

- The main menu's XBOX LIVE is now **ONLINE**. Choosing it always opens the Server Configuration page when offline.
  (PC)
- On the page, **B while connecting** cancels the attempt and returns to the main menu. A connection that has not
  answered after **30 s** gives up and returns to the main menu. (PC)
- In the game's online menus the hint is now **Back B / Server Configuration Y / Select A**, and Y opens the page.
  It fits the hint bar. (PC, after a real login to the TALLY server)
- The page's first row is **AVAILABLE GAMES**, listing rooms with their state: IN PROGRESS, FULL, IN LOBBY, LOCKED.
  (Built. The room list itself is the 0.2.x code.) The game's own Flash online menu is unchanged: its title
  "XBOX LIVE" is a picture, not text, and was left as it is.
- Mods and Configuration stay where they were. In a race they are already reached through Pause > Options > MODS,
  so no new in-race route was added.

### Burnout Clips no longer depends on Online (host and plugin)

- Choosing **BURNOUT CLIPS** never opens the Online page. Before the game acts on the choice, the plugin connects to
  the **clip server** on its own, for up to 2.5 s, and the game's login and its Locker (the clip storage) then go
  to that server. (PC, against TALLY: the login reached its last state in about 150 ms, the replay manager logged
  in to the Locker, and the server logged its requests. FRIENDS CLIPS showed the game's "no friends" text.)
- **X CHANGE CLIP SERVER** on the Burnout Clips screens opens a chooser: COMMUNITY, TALLY, or a saved preset. The
  choice is saved (`clips =` in `multiplayer.ini`) and used the next time BURNOUT CLIPS is opened. (PC: chosen with
  test keys and saved. Emulator: the prompt is drawn on the same overlay as the watermark.)
- Found and fixed on the way (PC):
  - the plugin's own address was 0 until the page had been opened once (it now reads the network first);
  - a server on this PC's loopback address was refused as a clip server;
  - the game makes its Locker before Clips picks a server, so the Locker is now pointed at the clip server when the
    replay manager logs in;
  - choices inside the Clips screens (with the same numbers as the main menu's) were taken for main-menu choices;
    the host now reads the screen id (main menu 0x04, Burnout Clips 0x19).

### Server addresses file: `mods/multiplayer/servers.ini`

Where the two built-in servers connect, one line each:

```
community = 94639.snk.wtf | 31860
tally = <address> | 32860
```

The address, then the directory port. The lobby is on that port + 1 and the Locker on + 2. Edit it while the game is
closed. An empty address turns that server off. The game writes the file with these defaults when it is missing.
The package's copy points TALLY at the PC that runs the Docker server.

### Port credits

`PORT CREDITS:JediSolar1 (Github)` at the top left, from the start screen through the front end and on every page of
the port, not in a race. It sits to the right of the FPS counter (on by default), clear of the game's titles.
(Emulator: seen on the start screen and on the page, run `emu_mpb030_i`.)

### The base's ports 513 to 662

The base (`renut_nx_ultimate_base`, last synced at port 512) is now taken up to `4e6a2970` (port 662), as one
squashed commit (`f7aa772c`). 257 files merged, 9 with conflicts, resolved by hand; five per-XDK renderer files were
patched by hand. Code generation and every post-codegen pass were run again, and the shader package was rebuilt
(128 shaders).

Choices made in the merge:

- **`xam_net.cpp` is this port's, not the base's.** The base's networking changes (ports 528, 605, the overlapped
  receive) overlap the multiplayer code that was tested on the console; they were left out.
- **`kernel_stale_stash_check` is off for Burnout.** On, the game stopped on the emulator as the first race began:
  its OpenMP runtime failed (`fork.cpp(35): procInfo->ptdlist`, then a call to address 0). Turning off the base's
  other new kernel and memory checks did not help; turning off this one alone did (runs `emu_mpb030_a` to `_e`).
- `xgi_app.cpp`: the multiplayer session info when the plugin's provider is active, else the base's port 528 block.

## Tested

- **PC:** the plugin's 36 checks; Clips to TALLY, the X chooser, Y in the online menus, ONLINE, B cancel and the
  30 s give-up (before the merge); Clips and the X chooser again after the merge (`x21_sync`).
- **Emulator** (guard build): boots, both plugins run (jukebox 0.5.1, multiplayer 0.3.0), the page opens, the
  watermark is drawn, a race runs. The guard found 0 differences.
- **Not tested:** a console, an online race between two machines on this build, PGO.

## Limits

- The PC build does not draw the port's overlay in these test runs (its log says the overlay recorded no draws), so
  the watermark and the pages were checked on the emulator only.
- On PC the game's sockets use 127.0.0.2, so the PC's own login reaches only a server on 127.0.0.1. PC tests used a
  loopback copy of the TALLY server.
- The `compose-tally.yaml` file was checked with `docker compose config`; the running TALLY container was started
  with the same image and arguments by `docker run`.
