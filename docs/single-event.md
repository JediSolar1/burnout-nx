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

## Still to do

- The entry in the game's own main menu, titled Singleplayer, with a Create Game page in the game's look (the menus
  are Apt/Flash movies in `fe/FeMain.bin`; the main menu's handler has a five-way button table).
- The PS2 mod's options: laps, up to 99 rivals, select rivals, AI mode, traffic checking (Insane), oncoming,
  Crashbreaker, Road Rage time limit and damage critical, Traffic Attack time limit, Burning Lap as Time Attack,
  Finish Session, profile save prompt, the two-digit lap counter.
- What happens after the event (results, retry, back to the menu) has not been seen yet.

The working notes, with every address found so far, are in the project's shared files (`single-event-mod/notes.md`).
