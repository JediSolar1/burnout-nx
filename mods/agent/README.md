# Agent control (development only)

Lets a program drive the game's controllers 1 to 4, so that split screen needs no second real controller. Off by
default. Turn it on with `agent = on` in `mods/mods.ini` and restart the game.

At its first start the mod writes `agent.ini` beside this file, with its port (31870) and a random key. A program must
send that key first. The connection is plain text, so use it on your own network only. On the PC only programs on the
same PC can connect.

A real controller still works: its input and the agent's are added together. Each input ends by itself after its time,
and all of the agent's controllers are unplugged when its program disconnects (not during a run, below). While one of the port's own menus is
open, the agent's input does not reach the game.

## Commands

One line each; the answer is one line that starts with `ok` or `err`.

| Command | What it does |
| --- | --- |
| `hello KEY` | must be first |
| `state` | the game's screen (hex), whether a message box or a port menu is up, which pads are on and still held |
| `pad P on` / `pad P off` | plugs controller P (1 to 4) in or out |
| `press P BUTTONS MS` | holds buttons, such as `A` or `LB+START` |
| `set P BUTTONS LX LY RX RY LT RT MS` | buttons (`0`: none), sticks -32767 to 32767, triggers 0 to 255 |
| `auto P on` / `auto P off` | the game's own AI drives the car of player 1 or 2 (below) |
| `car P` | that car: who drives, speed, place on the map, whether it is crashed or has finished |
| `rivals hard` / `rivals normal` | the hardest rivals the game can make, and back (below) |
| `rivals` | how many rivals there are, how many attacks and slams the mod has started, who has a target |
| `run clear`, `run add STEP`, `run go`, `run stop` | a run (below) |
| `run state`, `run log N` | whether it is going on; line N of its log |
| `peek ADDRESS BYTES` | reads up to 256 bytes of the game's memory |

`tools/agent.py` is a client for it.

## The game's AI at the wheel

Every race car in the game has an AI driver inside it, a player's car too: the game uses it for the rolling start and
after the finish. `auto P on` keeps it there for the whole event, so a test run drives real lines at racing speed, takes
the same crashes as a rival and drives on by itself. It can be set at any time, also before the race. `auto P off`, or
the end of the connection, gives the car back to the controller.

The controller must stay plugged in (`pad P on`), or the game pauses. When the program that had the controllers goes away,
the pause menu belongs to one of the two players, and the other one's buttons do nothing in it. `agent.py`'s `resume` step
plugs both in again and closes it, and `watch` connects again by itself when the connection is lost. Two runs are alike, not identical: the traffic and
the AI's choices differ.

    python tools/agent.py --ini mods/agent/agent.ini split=0 auto=both watch=600

## Hard rivals

For recordings, where a lot should happen. By itself the game does not let its rivals attack a player's car while the AI
drives it, so with `auto` on they mostly just race. `rivals hard` gives them those cars as targets, lifts the pause from
attacking that a rival gets each time it is put back on the road, and sets every rival's aggression and speed and the
limits of an attack to the top of the game's own scale. It can be set at any time and holds for the events that follow.
`rivals normal`, or the end of the connection, puts back the game's own values.

A split-screen race has no rivals, only the two players. Split-screen road rage has four. The AI in a player's car races
but does not attack: the game keeps that part for its rivals.

    python tools/agent.py --ini mods/agent/agent.ini split=1 auto=both rivals=hard watch=600

## Runs

A run is a list of steps the mod carries out by itself. The program that handed it over may go away, or lose its
connection: the run goes on, and any later connection can read its log.

    python tools/agent.py --ini mods/agent/agent.ini run="split=1 auto=both rivals=hard watch=600 quit again=3"

The steps are `agent.py`'s own (its help lists them); `again=3` starts over three times. The log is also written to
`run-log.txt` beside this file (then `run-log-2.txt` and so on), with every change of the console's network in it. A run
closes a pause menu that opens in the middle of an event.

With `autorun = FILE` in `agent.ini`, the steps in that file of this folder begin at every start of the game, with no
connection at all. Take the line out again afterwards.

On a console, `main` and `split` stop at the player files: the game saves to the chosen one by itself, so look at a picture
first and then use the step `file`.

## Whole sessions with nx-autodev

`tools/console.py` joins this mod with nx-autodev's `swkit`: it installs the mod, starts the game on three or four cores,
hands over a run, takes pictures, measures both connections, closes the game and collects its logs. See its help.

Core 3 also carries the console's Wi-Fi. A game that keeps it busy (four cores) stalls or drops the network.
