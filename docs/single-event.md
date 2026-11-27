# Single events (the Singleplayer mod)

The owner asked for Nahelam's PS2 "Single Event Mod" recreated on this port as a new **Singleplayer** menu: any
one-player mode (Race, Road Rage, Traffic Attack, Crash, Burning Lap, Eliminator) on any track, outside the World Tour.
The PS2 mod is about a hundred code hooks into the PS2 executable; none of it carries over as files, so it is rebuilt
here against the Xbox 360 executable, in stages.

## Stage 1 (written, not yet built or run)

`app/src/burnout_single_event.cpp` and a **Singleplayer** tab in the port's own game menu (A+B+X+Y+L+R).

1. Go to the game's main menu (World Tour, Xbox Live, ...).
2. Open the game menu, go to the Singleplayer tab with L / R.
3. Choose Mode, Location, Route, Car class, Car, Colour, Rivals and Traffic, then **Start event**.

The menu closes and the game loads the event. A combination the game does not have (a route a location lacks, an
empty car slot, a locked car) is refused, and the tab's footer says why.

### How it starts an event

The executable still contains the developers' event menu: its rows are built by `sub_822023D8`, applied by
`sub_822026E8` to a block at `0x825F7A80`, and the menu state's handler `sub_82206500` turns that block into the game's
menu choices and asks the menu flow for the game state. The retail flow never reaches it. The port fills the block the
way `sub_822026E8` does, runs the same car and track checks, and calls the handler from a hook on the main menu
state's update (`sub_8220E140`), so on the game's thread with the main menu current. The hooked function is reached
through its state table only, so no direct call bypasses the hook.

## The main menu's SINGLEPLAYER button (written 2026-11-27, not yet run)

`tools/single_event_menu_patch.py <game>/fe/FeMain.bin <out>/FeMain.bin` writes a copy of the game's menu bundle whose
main menu has a sixth button, SINGLEPLAYER, between MULTIPLAYER and DRIVER DETAILS. The copy is the game's own data:
it goes into a mod folder (`mods/Singleplayer Menu/files/fe/FeMain.bin`, see [mods.md](mods.md)) and never into this
repository. With the mod off the menu is the game's own.

How: `FeMain.bin` is a bundle of named packages (magic `9592E537`, a count, a table of name and offset pairs); the
package `mainmenu` holds an EA Apt movie (big endian, the layout OpenSAGE documents) and its constant file. Frame 0
places five instances of the imported `SmallMenuOption`, 40 units apart, each with an init script that sets `m_label`
and `m_tabIndex`; the class `MainMenu` gives each a handler that calls `MenuScreenManager.SelectedOption(n)`, which
reaches the main menu state (`sub_8220E140`, action 5, r6 = 2, r7 = n; the game answers 0 to 4). The tool adds, in the
package's 1.5 KiB of unused tail: one more placed instance named `btnOptions` (a name the game's script already
registers a focus handler for), its init script, and a frame script whose handlers send option 5 and set the help
line. The constant file has no room, so three of the control class's debug-trace strings become the label, the help
text and the number 5. The port's hook on `sub_8220E140` takes option 5 and opens the Singleplayer page.

Not yet checked on a running game: that a label without a `$` string id is shown as written, and that the script's
`MenuScreenManager.SelectedOption(5)` arrives as r7 = 5.

## The freeze of stage 1 on the console (2026-11-27, build of commit 46a1ad62)

The owner's test: starting an event from the Singleplayer tab left the game frozen. The log of that session shows the
request accepted at the main menu, then the loading screen, the track's and the car's files read (6 s), and then two
minutes of about 835 draws a frame at 60 fps with no further message: the stage is loaded and drawn but the event
never begins. Cause not found yet. What is known from the code: the debug handler builds a one-stage event of its
own (`+552` of the choices), sets "one player, single event" (`+316` = 1, the mode in `+320`) and asks for the game
state; the retail starts also call `sub_821F6898` and set two flags the debug handler leaves alone
(`sub_82210CC0`, action 8). The PS2 mod reaches the same one-player mode through the Multiplayer pages and has to
correct, among others, which in-game menu package the stage loads (`CB4OnePlayerStage::Prepare`); a missing package
would fit a stage that waits for ever. To be settled with a PC run (`burnout_single_event_autostart`).

## Still to do

- The entry in the game's own main menu, titled Singleplayer, with a Create Game page in the game's look (the menus
  are Apt/Flash movies in `fe/FeMain.bin`; the main menu's handler has a five-way button table).
- The PS2 mod's options: laps, up to 99 rivals, select rivals, AI mode, traffic checking (Insane), oncoming,
  Crashbreaker, Road Rage time limit and damage critical, Traffic Attack time limit, Burning Lap as Time Attack,
  Finish Session, profile save prompt, the two-digit lap counter.
- What happens after the event (results, retry, back to the menu) has not been seen yet.

The working notes, with every address found so far, are in the project's shared files (`single-event-mod/notes.md`).
