# MP-B-0.3.1: the four online menus, the Clips gamertag error, the credits rule

MP-B-0.3.1 follows [MP-B-0.3.0](multiplayer-mp-b-030.md): host 0.5.8, plugin `multiplayer` 0.3.1 (needs host 0.5.8),
the lobby server unchanged. It answers the owner's report on MP-B-0.3.0 as installed on a Switch (2026-12-09).

Each claim says where it was checked: **PC** (the Windows build of this revision), **emulator** (Ryujinx, the Switch
guard build of this revision), **console**. Nothing here was run on a console. The PC build does not draw the port's
pages, so every picture is from the emulator; PC results are from the log.

## What was installed

The second Switch's files were read over FTP (nothing written): `burnout-nx.nro` 58,883,712 bytes, SHA-256
`ca9179ff…`, and `multiplayer.bnx` `6ea0960e…`: MP-B-0.3.0 exactly, as packaged. Its logs `renut_042` to `_044` were
read for the three reports.

## 1. "I cannot get to the Xbox Live menu"

**What the console's log shows.** ONLINE opened the page every time. The selected server was the preset "Personal"
on port 31860, where no server runs now (the Tally server is on 32860); each try ended as `Connection cancelled`
after a few seconds. The page gave no clear sign that the server was the problem.

**A second cause, found on the emulator (run `emu_mpb031_b`).** The page counts as open when it is asked for or
shown. The drawing thread took the request and set "shown" a few lines later; the game's thread, which holds the
login while the page is open, could read "not open" in between. It then let the login go on offline: the page stood
over the main menu and CONNECT led nowhere. It happened on the first try in the emulator with this build. The flag is
now set before the request is taken (`app/src/burnout_mod_pages.cpp`). MP-B-0.2.2's "XBOX LIVE did not always show
the page" may have been this; that is not shown.

**Changes.** The new server browser shows each server's real state before connecting, and a failed connection says
what failed and what to do. After the fix the whole path ran on the emulator (run `emu_mpb031_f`): ONLINE, the
browser, CONNECT to Tally, the game's login (state 11), the online main menu, Available Games, Online Settings, Back
to the main menu.

## 2. The four menus (the owner's concepts)

They replace the 0.3.0 page; its routes are gone. The plugin still describes rows and the host draws them
(`BnxPageView.style`, new in this version), so the networking, presets and identity underneath are the 0.3.0 code.

| Concept | Screen | Opens |
| --- | --- | --- |
| `413431.png` | **Online Play**: servers (Community, Tally, your own), LOCAL GAMES, DETAILS | ONLINE on the main menu, while offline |
| `231321.png` | **Online main menu**: AVAILABLE GAMES, QUICK MATCH, CUSTOM MATCH, CREATE MATCH, SCOREBOARDS, OPTIONS | by itself over the game's online main menu, once its login is done |
| `213124124.png` | **Available Games**: the connected server's rooms | AVAILABLE GAMES |
| `54352423.png` | **Online Settings** | Settings in Online Play; Y on the online main menu and in the game's online screens |

- **Online Play.** Status and ping are measured: a TCP connection to the server's directory port, timed. A
  burnout-nx lobby (Tally, your own) is also asked for its room count; Xerenge's community server is only connected
  to, never questioned, before you choose CONNECT. "Players" is not shown: the protocol gives rooms, not a player
  total. A: connect. Right / Left on a server of your own: its address / port. X: delete it (twice). Y: refresh.
  LOCAL GAMES are the rooms heard on this network (the LAN beacon); "Host a game" opens one. Addresses are hidden
  unless SHOW IP ADDRESSES is on. A connection can be cancelled with B; the directory gives up after 8 s, the game's
  login after 30 s, each with a message.
- **Online main menu.** It is the port's page over the game's own menu. AVAILABLE GAMES is the port's; the other five
  are handed to the game through the dispatch its own menu calls (option numbers read from PC runs: 0, 1, 2, 4, 13),
  so they do exactly what the game's items do. B is the game's own Back. Where an item leaves the game's menu up
  with message boxes (QUICK MATCH's questions, "no games found"), the port's menu comes back once the last box is
  answered. The game's sixth item, INFORMATION, is not in the concept and not in the menu.
- **Available Games.** Session / host, players of capacity, status (IN LOBBY, IN PROGRESS, FULL), password where
  the server says so. **Ping per room is "-"**: the protocol has none (the server's ping is in Online Play). A room
  in progress cannot be joined; the page says so. Joining asks the server for the room, then runs the game's QUICK
  MATCH, which enters it. Rooms listed "near the server" are other consoles' LAN rooms it hears.
- **Online Settings.** COMMUNITY SERVER and TALLY (FEATURED) SERVER, ON / OFF: whether each is listed in Online Play.
  **One server is connected at a time**; the page says so. SHOW IP ADDRESSES, off by default; the preview shows
  "HIDDEN", or a documentation address (203.0.113.42) when on, never a real one. Below the concept's rows: ONLINE
  NAME (A: keyboard; Left / Right: the tag), MY ROOMS (open or password), NETWORK DIAGNOSTICS, GAME OPTIONS (the
  port's CONFIGURATION page; B there returns here), BACK.
- The mod notice before going online, the diagnostics and Burnout Clips' server chooser are steps of these screens,
  drawn in the settings' style.
- `servers.ini` still says where Community and Tally are; a console's own file is never overwritten (the game writes
  it only when it is missing).

**The "XBOX LIVE" heading.** On the game's own online screens (custom match, scoreboards ...) the heading is a
picture inside the game's menu movie, not text; the port's pages draw "ONLINE" instead, and the game's main-menu
row and help texts say ONLINE. The picture itself was not replaced: that needs a new texture built into the menu
package the port already rewrites in memory, which was not attempted in this version. The game's files are not
edited either way.

**Tested.** PC (log): the browser's CONNECT, the login, the online main menu opening, CREATE MATCH and SCOREBOARDS
reaching the game's screens (runs `y07_flow`, `y08_flow`, and `y06_ids` for the numbers), Y to the settings, B to
the main menu. Emulator (pictures): all four screens and the mod notice, runs `emu_mpb031_b` and `_f`. **Not
tested:** a room shown in Available Games and joined from it on this build (no second player was used), QUICK
MATCH's return to the port's menu after its message boxes, the keyboard steps (ADD SERVER, name, password: the
emulator and PC have no keyboard here), a console.

## 3. Burnout Clips: "The active gamertag has changed"

**Reproduced on PC** (run `y01_clips`): BURNOUT CLIPS, then DOWNLOADED CLIPS.

**Cause.** The game's sign-in manager keeps the gamertag each player had when they signed in. When a system screen
closes (the device selector a clip list opens) it asks for the name again; a different name means "another player
signed in" to it, and it returns to the title screen. On a 360 the name is the same offline and on Live. Here Clips
goes online under the custom online name, so the name did change under the game, by the port's own doing.

**Fix (`app/src/mp/burnout_online.cpp`, the hook on the manager's notification handler).** The game's record follows
the identity the port tells it: the online name while online, the profile's again once offline. The game's
comparison still runs: a change the port did not make would still be reported. The player file is not touched (it
is found by the profile's XUID, which never changed: the log lists `B13EBABEBABEBABE/…/Player Files` as before).

**Tested on PC** (run `y02_clips`, and again on the final build): the same steps now show the game's own "no clips"
message and stay in Burnout Clips; backing out and opening the list again works. X CHANGE CLIP SERVER is kept.
**Not tested:** a clip actually downloaded and played (the Tally server's Locker had none), after a name change, a
console.

## 4. Port credits

Shown from the start screen through the loading of the player file; hidden once the game's main menu is up; shown
on the four menus above; hidden everywhere else and in races. The rule reads the game's own screen id (the opening
and start screens 6 to 9, the main menu 4), not a clock; returning to the start screen shows it again. The line sits
right of the FPS counter. **Emulator:** seen on the player-file screen, absent on the main menu, present on each of
the four menus (run `emu_mpb031_f`).

## Other changes

- The game's Y prompt in its online screens reads "Online Settings" (was "Server Configuration").
- `multiplayer.ini` gains `list_community`, `list_tally`, `show_ip`. 0.3.0's file is read as it is.
- Test runs only: `burnout_test_screen_script` (a menu choice made when a given screen is up; emulator speed varies
  too much for timed presses) and `mod_pages_test_keys` parts per page opening. Both are off unless set.

## Known limits

- Everything in "Not tested" above. No console run, no two-player run, no PGO on this build.
- The emulator ran the online screens at 12 to 20 fps; the emulator's speed is not the console's.
- Scripted test presses reach the game under an open page (real pads do not: the page holds them).
