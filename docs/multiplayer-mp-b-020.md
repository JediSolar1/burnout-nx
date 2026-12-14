# MP-B-0.2.0: experimental online multiplayer, second build

**Experimental.** This page is what changed after [MP-B-0.1.0](multiplayer-mp-b.md), why, and what was tested. The
lobby server is in [multiplayer-server.md](multiplayer-server.md). Multiplayer is not called complete here: see
"Results" for what real clients did.

## Sources and revisions

| Source | Revision | Licence |
| --- | --- | --- |
| burnout-nx | worktree branch `claude/mp-b-010` on `main` 5deb57c9, uncommitted | GPL-3.0 |
| Xerenge, local snapshot `<workspace>/reference/Xerenge-main` | `VERSION` 0.4.19 (an archive, no `.git`) | GPL-3.0-or-later |
| Xerenge upstream `shipa-2/Xerenge` | `main` cee4424c, latest release v0.4.19 (tag f0337f4); unchanged since MP-B-0.1.0 (checked 2026-12-07) | GPL-3.0 |
| Xerenge's SDK fork `shipa-2/rexglue-xerenge` | `main` f2ce659a; unchanged since MP-B-0.1.0; not present locally | BSD-style |

Versions of this build: host `0.5.4`, plugin `multiplayer 0.2.0` (plugin ABI 1, `host_min = 0.5.4`), build name
`MP-B-0.2.0`. An MP-B-0.1.0 host (0.5.3) refuses the 0.2.0 plugin by `host_min` and runs offline.

## The two-Switch report: both players "Burnout", and the match did not load

**Duplicate name, cause found.** MP-B-0.1.0 took the online name from the newest file in `Player Files`, at offset
0x1C. That file holds up to three player slots (names at 0x1C, 0x5C and 0x9C), and 0x1C is the **first slot**, not
the player in use. The first Switch's file has "Burnout" in slot 0 and another name in slot 1, so "Burnout" was sent
whatever the file or the active player was called. The server's log of that session shows both consoles logging in as
`Burnout` with different console ids. Not checked: the second Switch's own file (the console was not reachable).

**Match not loading, cause found in the source and reproduced the other way round.** The lobby and the game tell
players apart **by name only**: a player's id in a game is a hash of the name, and the game finds itself in the
room's player list by name. Two players with one name cannot share a game. The server log of that session shows the
start message and then two minutes of the room's record being sent again and again. On PC, two copies with different
names (`Alpha#070`, `Bravo#051`, then with three-digit tags) joined, launched and raced, and the two Switches, as `SMTP#2498`
and `burn567#2307`, played a whole event and came back to the room (see Results).

## Online name and tag

- The online name is a setting of the multiplayer mod (`mods/multiplayer/multiplayer.ini`), **independent of the
  save**. The save and the player file are never read for it and never written.
- **ONLINE NAME** on the mod's page: X (or A) opens the console keyboard. 1 to 10 characters: letters, digits, space,
  `-`, `_`, `.`. A name that breaks a rule is refused with the reason and the old name stays. Cancel keeps the old
  name. Nothing is cut short silently.
- The name on the network is `NAME#TAG`, for example `burn567#0042`: at most 15 characters, the game's limit for a
  gamertag. The game's own screens show it with the tag.
- **The tag** is four digits (three in the first test build; the owner asked for four on 2026-12-07). The first one comes from the installation's own random number (`install_id`, 64 random
  bits made once and kept in the settings file), not from an address. Left and right on ONLINE NAME change it.
- **Collisions.** On CONNECT the plugin asks the server for its name. A burnout-nx server that already has that
  exact name and tag from another installation answers with the next free tag; the plugin takes it, saves it and says
  so ("YOUR TAG IS NOW #0043"). A stock Xerenge server does not know the question: there, two players with the same
  name and tag still cannot share a game, and the players must change a tag by hand.
- The server is sent a hash of `install_id`, never the number itself, and no address is shown to other players.
- A changed name or tag takes effect at the next CONNECT. A player who is online must leave Xbox Live and connect
  again.

## Servers, ports and presets

- **SERVER** steps through the community server and the saved presets. A preset has a name, an address and a
  **PORT** (default 31860, the game's directory port). NEW PRESET, RENAME PRESET and REMOVE PRESET (A twice) manage
  them; the 0.1.0 settings file becomes a preset named PRIVATE.
- A custom port works end to end: the game's connection to 31860 is sent to the preset's port, and the lobby port is
  the one the server's directory answers. Tested on PC with a server on 41860 and 41861.
- **The community server** is `94639.snk.wtf`, the address Xerenge's installer fills in ("the server everyone plays
  on"). It is Xerenge's lobby, run by someone outside this project; the operator is not named in Xerenge's source or
  documents, so none is claimed here. Checked 2026-12-07: the name resolves and TCP 31860 and 31861 accept a
  connection. No game was played there with this build, and its availability is not promised.

## OPEN LOBBIES

- **OPEN LOBBIES** on the mod's page lists rooms from two sources, each row labelled: rooms that consoles on this
  network host (found by the LAN beacon), and the rooms of the selected preset's server (asked for with LIST). The
  community server is never asked by itself.
- A row shows the host's name, players and capacity, OPEN or RACING, and a lock for a room with a password.
  REFRESH asks again; a room that is gone is no longer in the answer. The page says when it is searching, when
  there are no rooms, when the server did not answer, when a room is full, and when a join failed.
- Choosing a room connects to its server, and the server remembers the choice: **the player's next QUICK MATCH
  enters that room.** The page says so when it closes.
- **Limit:** there is no OPEN LOBBIES entry inside the game's own Xbox Live menu. The list is on the mod's page,
  which opens when XBOX LIVE is chosen. To get back to it, leave Xbox Live with B and choose XBOX LIVE again.
  Adding an entry to the game's own menu needs the menu's code, which has not been worked out.

## Room passwords

- **MY ROOMS** switches between OPEN and PASSWORD; the password (1 to 16 characters) is typed on the console
  keyboard, kept in memory until the game closes, and never written to a file or a log (the server's log shows
  `(hidden)`).
- The server checks it: a join or a quick match from a player who did not give the right password is refused or
  skips the room. A stock Xerenge server has no passwords; the page says the rooms are open there.
- This is an access check on the server. It is **not encryption**: the lobby's messages are plain text on the
  network, as EA's protocol is.

## Starting a race

The game has its own ready rule and this build relies on it: a joined player presses START (SET READY), and the
host's LAUNCH GAME stays greyed out until every listed player is ready. A player appears in the list once it has
joined the room. Nothing in this build starts a race on a timer.

## A player who vanishes

- The game closes its lobby connection when it leaves a room or exits; the server then removes the player and tells
  the others. When the host goes, the server makes the next player the host.
- A console that loses Wi-Fi or goes to sleep closes nothing. Xerenge's server pinged such a connection every 20
  seconds but never looked at the answer, so the player stayed listed until TCP gave up (minutes). The burnout-nx
  server drops a logged-in connection it has heard nothing from for 75 seconds.

## Mods notice

Before CONNECT, HOST or a join the page lists the installed mods and says: "Some mods may be incompatible with
online play and could cause crashes or synchronization problems." Each mod is marked: the multiplayer mod itself,
VERIFIED (the Jukebox: it changes music only), or UNTESTED (every other mod). No mod is known to be incompatible
yet, so none is marked so. The page says how to turn a mod off (Pause > Options > MODS, then restart). CONTINUE goes
on, B goes back, and the notice never changes a mod. The plugin sends the server a hash of the mods that change the
game; a room row whose hash differs from this console's is logged as a warning.

## Diagnostics

DIAGNOSTICS on the page runs a list of checks and writes `mods/multiplayer/diagnostics.txt`: the build, the name and
tag, the network link and address, whether the selected server's directory answered and whether it is a burnout-nx
or a Xerenge lobby, the LAN scan, and the last connection result. It contains no password. It says "the directory
answered", which is not the same as a race connection: only a race between two players proves that path. Nothing on
the router or a firewall is changed.

## AI rivals

Not offered, and nothing was added. A race room's GAME OPTIONS page (room, Settings, GAME OPTIONS) has four
entries: GAME MODE, VEHICLE TOP SPEED, LAPS and ROUNDS. There is no AI setting to turn on, so AI rivals would mean
inventing cars the game's online code does not have. Only the RACE mode's page was looked at.

## What is in the host and what is in the plugin

Unchanged in shape from MP-B-0.1.0: the plugin (`multiplayer.bnx`, `multiplayer.dll`) holds the page, the settings,
the lobby server for a hosted room and all the decisions; the host holds the hooks into the game and the SDK
answers. New in the host for 0.2.0, all inactive without the plugin:

- two more optional functions on the plugin's online interface: `service_port` (the directory port) and `identity`
  (the installation's number, mixed into the console id the game reports). A 0.1.0 plugin, which has neither, is
  still accepted.
- the SDK sends the game's connection to port 31860 to `service_port` when the plugin gives one.
- PC only, for tests: `BNX_LOCAL_ADDRESS` (two copies on one PC with their own loopback addresses) and
  `BNX_TEST_TEXT` (answers for the keyboard).

The Jukebox, saves, settings and the offline game are untouched: without the plugin, with it turned off, or with a
plugin the host refuses, XBOX LIVE answers as it always did.

## Results (2026-12-07)

Each line says where it ran. PC results are not console results, and "server log" means the lobby server's log was
the only evidence.

| What | Where | Result |
| --- | --- | --- |
| Plugin rules and loader checks | PC, `plugins/test/run_pc_tests.py` | 36 passed, 0 failed (after the four-digit change). |
| Server additions by script (`out/mp_test/probe.py`) | PC | Name in use answers the next free tag; a wrong room password is refused and the right one accepted; the list shows a room's players and RACING; no password appears in the log. |
| Custom port | PC, server on 41860 and 41861 | The game logged in through the preset's port. |
| Two copies, different names | PC, two copies on loopback addresses | Joined one room, the joiner set ready, the host launched, both raced. All three rounds ran to the finish; both copies sent their results and showed the final RESULTS screen with both names (`Alpha#0070` 18 points, `Alpha#0071` 15). The test script had no press for Continue, so the walk back into the room was not seen on PC. |
| Host's game closed at the results screen | PC, process ended | The other copy kept running on the results screen and the server made it the room's host. |
| Launch while the joiner is not ready | PC | The host's START did nothing (no start message reached the server). |
| Password room from OPEN LOBBIES | PC | The room showed with a lock, the password was asked for, and QUICK MATCH entered that room. |
| Same name and same tag on two installations | PC | The second was moved to the next tag and told so; both were in one room as `Alpha#0070` and `Alpha#0071`. |
| A player that goes silent | PC, the joining copy frozen | Removed from the room 73 s later; the host's list went back to one player. |
| A player whose game is closed | PC, process ended | The server closed the room or removed the player at once. |
| Online name typed on the console keyboard, four-digit tag | Two Switches, server log | The consoles logged in as `SMTP#2498` and `burn567#2307`: two names, neither from a save. |
| Two Switches in one room | Two Switches, server log | One made a room, the other joined by QUICK MATCH, the host launched, and both reported being in the game. |
| Two Switches, a whole event | Two Switches (the owner played), server log | 15 minutes after the launch both left the race, both sent their results for the same event (both names, points for each, lap and race times, about 12.5 minutes in total), the host reopened the room and the room still held both players. What the screens showed is the owner's to confirm. |
| Offline start without the plugin | Emulator | **Not run**: the emulator script takes a guard build only, and no guard build of this revision was made. |
| AI rivals | PC, one copy in a room | GAME OPTIONS shows GAME MODE, VEHICLE TOP SPEED, LAPS, ROUNDS and nothing about AI. |

Not tested: internet play, the community server beyond a connection test, stock Xerenge against this build, a
Switch against a PC copy with this build, a room hosted on a console, Docker.

## Known issues

- The game's "IS ON YOUR TAIL" banner cuts the start of a long name (`pha#070` for `Alpha#070`). Lists show it whole.
- No OPEN LOBBIES entry inside the game's own Xbox Live menu (see above).
- With a custom port, the rendezvous for players behind routers still uses UDP 31860.
- A stock Xerenge server gives none of: tag collisions resolved, passwords, the room list, the silent-player drop.
- AI rivals: the game has no such setting for an online race (see AI rivals above). Nothing was added.
- The return from the final RESULTS screen to the room was seen in the server log for two Switches, not in a picture.
