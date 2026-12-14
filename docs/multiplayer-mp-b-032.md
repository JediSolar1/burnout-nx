# MP-B-0.3.2: the owner's eleven reports on MP-B-0.3.1

Host 0.5.9, plugin `multiplayer` 0.3.2 (needs host 0.5.9), the lobby server unchanged. This page goes through the
eleven reports of 2026-12-09 in order: the cause, the change, what was tested and where.

**PC** means the Windows build of this revision (its log; it does not draw the port's pages). **Emulator** means
Ryujinx with the Switch guard build of this revision. **Console**: nothing here ran on a console, and the consoles
did not answer on the network when this work began, so the installed build could not be read again (MP-B-0.3.1 was
never installed by this thread: the owner installed it).

## 1. A match option opened the old Xbox Live menu, and the new menu came back after a few seconds

**Reproduced on PC** (run `z01_tree`): QUICK MATCH, the game's "ranked?" question came up, and two seconds later the
port's menu opened again over it.

**Causes.**

1. 0.3.1 gave the port's menu back on a timer unless one of the game's message boxes had come up after the item was
   handed over, and compared with a time it had set 0.6 s too late. QUICK MATCH's question counted as "no box".
2. The game's pad block lapsed under every page of the port. The base's port 524 (taken with ports 513 to 662) lets
   the block go when the menu that set it has not reported a draw for 500 ms, once any menu has reported one. Only
   the game menu (CONTROLS, the button-combination menu) reported. From its first opening in a session, every page
   lost the block half a second after it opened: a press went to the page and to the game's menu under it. An A on
   the new menu also chose the game's own item; a B closed the page and the menu behind it.
3. The game's own online main menu was drawn behind its message boxes and for a moment at every hand-over.

**Changes.** The pages report their draws and hold the block for as long as they are up. The port's menu is shown
only while the game's message-box object says no box is waiting (its answer callback, `0x82A528B0 + 520`; PC run
`z05_probe`), never on a timer. While the port's menu stands for the game's, the game's own menu movie for that
screen is not drawn at all (the boxes still are). The cursor returns to the row the player left.

The game's own screens behind the items (custom match, create match, scoreboards, the online options, information)
are the game's, as before: they are what does the work. Their "XBOX LIVE" heading is a picture in the game's menu
movie and is unchanged.

**Tested on PC** (run `z08_items`): CUSTOM MATCH, CREATE MATCH, SCOREBOARDS, ONLINE OPTIONS and INFORMATION each
reached its screen, stood there 6 s with nothing returning by itself, and B came back to the port's menu. QUICK
MATCH (run `z06_items`): the menu stayed away for the 5.7 s the question was up and through "searching" and "no
games found". AVAILABLE GAMES: as in 0.3.1. **Not tested:** real pad input on a console (the PC and emulator tests
press through test keys, which is why cause 2 was not seen before 0.3.1 shipped).

## 2. Entering and leaving Online repeatedly broke sign-in

**Reproduced on PC** (run `z10_switch`): connect to one server, leave, connect to another. The page said CONNECTED
TO the second; the game went on talking to the first.

**Cause.** Leaving the game's online menus does not log the game out. It keeps its lobby connection, suspended, and
the next ONLINE resumes it without asking where the lobby is. Meanwhile the port's page had let the player pick
another server or another name. And the lobby server drops a suspended connection after 75 s of silence (its own
log), after which a resume is a sign-in that never completes.

**Change** (`app/src/mp/burnout_online.cpp`). An entry from the main menu always makes the game log in from its
first step. A resume is kept only for the login that starts again right after a game was left. The old connection
is dropped by the server: at once when the same name logs in again, else after its 75 s.

**Tested on PC.** Seven connect/leave cycles in a row with a refused server in the middle (run `z14_cycles`: seven
full logins, the server closing each old connection as the next arrived, the refusal reported with what to do);
Tally, a second server, Tally again, then the same again (run `z13_switch`). Cancelling with B and the 30 s give-up
are the 0.3.0 code and were not run again.

## 3. ONLINE NAME, 5. MY ROOMS, 8. the settings' layout

- ONLINE NAME and MY ROOMS have no arrows. A opens the keyboard. Cancelling changes nothing. The name never changes
  the tag (Left / Right no longer do anything there). The save file's name is not involved.
- MY ROOMS: A sets a password or changes the one set; Y removes it. The value says OPEN or PASSWORD SET, never the
  password. The password is checked by a burnout-nx lobby (Tally, a hosted game); Xerenge's community server has
  none, and the page says so when one is set. It is kept in memory only and is not logged.
- GAME OPTIONS is drawn as a framed band whether chosen or not; BACK is plain until chosen. The description bar is
  gone from this screen; a result ("Addresses are hidden.") is one small line under BACK.

**Tested:** emulator pictures (see the package). The keyboard itself cannot be opened on PC or the emulator;
setting, changing and wrong passwords between two consoles were **not tested** on this build.

## 4. A three-digit tag per installation

- The tag is three digits (`#042`), made once per installation from its own 64 random bits (made at first start
  from the console's random source; nothing is fixed at build time) and kept in `multiplayer.ini`.
- **Migration.** A file with a four-digit tag is copied to `multiplayer.ini.bak-4digit-tag` first. `0042` stays
  `042`. Any other four-digit tag is replaced by the installation's three-digit one. (PC run `z04_quick`: `0229`
  became `#229`.)
- **What tells players apart** is not the tag: the installation's number (never shown, never an address) goes to
  the lobby as IDENT and makes the game's player id. On a burnout-nx lobby a name and tag held by another
  installation is refused with the next free tag, which the plugin takes, saves and announces; that is the only
  thing that changes a tag.
- The name on the wire is `NAME#042`, 14 characters at most; the game's field takes 15. Nothing is cut.
- Xerenge's own community server knows names only: two players with the same name and tag cannot share a game
  there, as before.

**Tested:** the unit checks (36 pass, with the new tag cases) and the migration on PC. **Not tested:** two consoles
with the same name, a forced collision, on this build.

## 6, 7, 10. OPTIONS, and B going back one level

GAME OPTIONS (Online Settings) and OPTIONS (the online main menu) open one OPTIONS menu: the plugins' pages
(JUKEBOX), MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS: the pages the port's rows open from the game's own Options in
Driver Details and in a race, not copies of them. From the online main menu it also has ONLINE OPTIONS (the game's
own online options screen) and INFORMATION (the game's sixth menu item, handed to the game as its other items are).
B on a page returns to OPTIONS on the same row; B on OPTIONS returns to the screen that opened it.

The game's own Options screen (the Flash menu of Driver Details and the pause) cannot be opened from the online
menus: it belongs to those screens. Its own rows (volumes, the takedown camera) are therefore not in this menu.

"B closes every menu" in a race was cause 2 of report 1 (the pad block lapsing). **Tested on PC** (`z08_items`):
MODS, CONFIGURATION, ACHIEVEMENTS each opened and came back to OPTIONS; INFORMATION and ONLINE OPTIONS reached the
game's screens and came back to the online menu. **Not tested:** CONTROLS from this menu, held and rapid B on a
real pad, the pause menu in a race.

## 9. RECONNECT in Change Clip Server

**Found on PC** (run `z15_reconnect`): BURNOUT CLIPS opened a second time in a session came up offline after a 12 s
wait: the plugin was still online from the first time, so no connection was made, and the game's restarted login
was then taken for "the player left". This is probably the reported lock. Fixed: every opening of BURNOUT CLIPS
ends what was left and connects afresh.

RECONNECT drops Burnout Clips' own connection (never an online game's: that is refused with a message), asks the
chosen clip server again and goes online only when it answers. It shows "Reconnecting...", the result, or why it
failed; B cancels. The game's own login is made anew when BURNOUT CLIPS is opened from the main menu, and the page
says so. **Tested on PC** (`z16_reconnect`): RECONNECT, then BURNOUT CLIPS three times in a row online, the Locker
reached each time, no "gamertag has changed". **Not tested:** an unavailable clip server, cancel, on a console.

## 11. TAKEDOWN CAMERA in a race: not in this build

Where the game keeps this setting, and whether a change applies during a race, has not been found yet. Nothing was
added, rather than a switch that might not do what it says.

## Also

- Test runs only: `burnout_test_screen_script` steps `SCREEN:-` (wait) and `SCREEN:b` (B after 6 s on a screen).
- The 0.3.1 rule for the credits line is unchanged.
