# MP-B: running your own lobby server on a PC

The MP-B builds are **experimental**. This page is about the lobby server only. What has and has not been tested is
in [multiplayer-mp-b.md](multiplayer-mp-b.md) (MP-B-0.1.0) and [multiplayer-mp-b-020.md](multiplayer-mp-b-020.md)
(MP-B-0.2.0).

The lobby server is Xerenge's `ealobby`. Xerenge is GPL-3.0-or-later, from https://github.com/shipa-2/Xerenge, and
its source is in `rexglue/src/ealobby` and `rexglue/tools/ealobby`. Every fact below comes from that source, at
Xerenge 0.4.19.

From MP-B-0.2.0 the server that burnout-nx builds is Xerenge's with a few additions, made by `tools/mp/bnx_lobby.py`
as checked text replacements (the script's header lists them): a name with its four-digit tag is refused to a second
installation, a room can have a password, the plugin can ask for the list of rooms, and a player whose connection
died without closing is dropped after 75 seconds. The game's own protocol is unchanged: stock Xerenge and MP-B-0.1.0
are served as before, and an MP-B-0.2.0 game works with a stock Xerenge server, without those extras. The patched
source is written to `out/ealobby/src` with Xerenge's licence beside it, and it stays GPL-3.0-or-later.

## What the server does, and what the players do

- **The lobby server** (`ealobby`) stands in for EA's servers, which are gone. It does three things:
  - it answers the game's first question on the **directory** port ("where is the lobby?");
  - it runs the **lobby**: logins, the player list, creating, finding and joining games, and each game's record;
  - it helps two players behind routers reach each other (a UDP "rendezvous" on the directory port).
- **The players' consoles and PCs** carry the race itself, player to player. The server does not relay a race.
- A standalone server also keeps **Burnout Clips** (the Locker) and serves the game's **News**. burnout-nx MP-B does
  not use either. (2026-12-29: LOCALHOST on the Clip Server page does keep clips, see below.) Turn them off with `--locker-port 0`; that also stops the server from calling GitHub for news.

## LOCALHOST: the server inside the game (2026-12-29)

BURNOUT CLIPS > CHANGE CLIP SERVER > LOCALHOST runs the lobby and the Locker inside the game (`plugins/multiplayer/room.cpp`,
`ealobby/locker.cpp`; the same ports as below, 31862 too). Chosen once, it starts again when Burnout Clips are opened.

- **Home network only:** connections and datagrams from outside the private address ranges are dropped, no router is asked for a port.
  Do not forward these ports to a console.
- **Storage:** `mods/multiplayer/clips/<player>/`, a clip is two files and their `.meta`. Limits: 64 clips and 64 MB a player, 256 MB
  together, 8 MB a file, and 500 MB of the card stay free. When a limit is reached a new clip is refused; nothing stored is deleted.
- **One lobby a console:** a room hosted while LOCALHOST runs opens in it, and closing the room leaves LOCALHOST on. While a room is
  open that was hosted without it, LOCALHOST does not start.

## Ports and protocols

| Port | Protocol | What | Needed |
| --- | --- | --- | --- |
| 31860 | TCP | directory (`@dir`: tells the game where the lobby is) | yes |
| 31861 | TCP | lobby (EA's Aries protocol: KEY=VALUE messages) | yes |
| 31860 | UDP | rendezvous for players behind routers (`XNAT1` messages) | over the internet |
| 31862 | TCP | Locker (Burnout Clips) and News, over HTTP | no (`--locker-port 0`) |
| 31859 | UDP | LAN beacon between lobbies that run *inside* games (Xerenge's local multiplayer, a burnout-nx room) | not for a standalone server |

The game itself only knows 31860. MP-B-0.1.0's address entry refused any other port for that reason. From
MP-B-0.2.0 a server preset has its own PORT field: the game's connection to 31860 is sent to that port instead, and
the lobby port is whatever the server's directory answers. Start the server with matching ports:
`--directory-port <port> --lobby-port <port>`. The rendezvous for players behind routers stays on UDP 31860 in the
game, so a custom port is for a home network or a forwarded TCP port, not for strangers behind two routers.

## Building it (Windows)

You need the same clang that builds burnout-nx (`C:\Program Files\LLVM\bin`) and a Visual Studio environment
(`tools\pc_env.bat`). From this repository's root:

```bat
call tools\pc_env.bat
tools\mp\build_ealobby.bat <path to a Xerenge checkout>
```

The result is `out\ealobby\ealobby.exe` (a second argument gives another file name, which is needed while a server
is running, because Windows keeps its file locked). Nothing is downloaded.

## Docker (prepared, not run here)

`tools/mp/docker/Dockerfile` and `tools/mp/docker/compose.yaml` build and run the same patched source on Linux.
Building downloads the Debian base image and its compiler package, so do it only when you want that.

```bat
python tools\mp\bnx_lobby.py <path to a Xerenge checkout> out\ealobby\src
set ADVERTISE=<the address players will type>
docker compose -f tools\mp\docker\compose.yaml up --build
```

- **Ports:** 31860 TCP and UDP, 31861 TCP. `DIRECTORY_PORT` and `LOBBY_PORT` change the published ports.
- **ADVERTISE is required.** Inside a container the server cannot see which address a player reached it at, so it
  must be told the address to hand out: the PC's address on your network, or your public address or name.
- **Volumes:** none. The server keeps nothing on disk with the Locker off. Room passwords and name claims live in
  memory and are gone when it stops.
- **Stop it** with Ctrl+C or `docker compose -f tools\mp\docker\compose.yaml down`.
- **Status:** these two files have not been built or run. On the PC where they were written, Docker Desktop was
  installed but not started, and no Linux compiler was available to check that the source compiles there. Xerenge
  builds the same source for Linux and the Switch, and the additions use only what that source already uses.

## Starting and stopping it

```bat
out\ealobby\ealobby.exe --locker-port 0
```

- It serves on every address of the PC (`--host 0.0.0.0` is the default).
- It writes its log to the window: one line per connection and per message it handles.
- **Stop it with Ctrl+C.**
- `--advertise <pc-ip>` makes the directory send players to that address. Use it when the PC has several network
  adapters, or when it sits behind a router and players come from the internet. Without it, the server answers with
  the address the player reached it at.

Find the PC's address with `ipconfig`. Look for "IPv4 Address" under the adapter the network uses, for example
`192.168.x.y`.

### The Windows firewall

The first time `ealobby.exe` listens, Windows asks whether to allow it. On a home network, allow **Private networks**
only. MP-B's tools never change firewall settings themselves. If you said no, allow `ealobby.exe` for private
networks under Windows Security > Firewall > Allow an app.

## A Switch and a PC on one network (no internet needed)

1. Start `ealobby.exe --locker-port 0` on the PC and note its IPv4 address.
2. On the Switch: burnout-nx MP-B-0.1.0 with the Multiplayer mod on. Choose XBOX LIVE in the game's menu to open the
   ONLINE page.
3. Set SERVER to PRIVATE, then press A on PRIVATE ADDRESS and type the PC's address. You can leave out `:31860`.
4. Choose CONNECT TO SERVER. Read the mod notice, then choose CONTINUE.
5. The page checks that the server answers as an ealobby directory, then the game logs in.

**Port forwarding is not needed for this.** Everything stays on your own network.

### A room instead of a PC server

HOST A ROOM (THIS NETWORK) opens the same lobby on the Switch itself. Other consoles, and Xerenge copies in local
multiplayer mode on the same network, find the games through the beacon on UDP 31859. No PC is needed.

Only one lobby can run per device, because the ports are fixed. A PC that runs `ealobby` cannot also host a Xerenge
local-multiplayer lobby.

## Over the internet (only with the owner's say-so)

Nothing in MP-B opens the console or the PC to the internet. If you decide to host for players outside your home:

- forward TCP 31860 and TCP 31861 to the PC, plus UDP 31860 for the rendezvous;
- start the server with `--advertise <your public address>`.

Each player's console must also be reachable for the race traffic. That part is not verified in MP-B-0.1.0; see
[multiplayer-mp-b.md](multiplayer-mp-b.md).

Opening ports exposes the server to anyone who finds it. ealobby has no accounts and no passwords. Do it only on a
network you control, and close the forwarding when you are done. Xerenge's community server (`94639.snk.wtf`) is
already public, so it needs none of this.

## Version compatibility

- The server and the game speak EA's protocol of 2005, which does not change. Any Xerenge ealobby of 0.4.x answers
  the directory question as burnout-nx expects. burnout-nx checks that the answer is an `@dir` with an ADDR and a
  PORT; anything else is reported as incompatible.
- MP-B-0.1.0's room is the ealobby of Xerenge 0.4.19 (the copy is made by `tools/mp/port_ealobby.py`).
- A player's name must be unique among the players in one game. The lobby tells players apart by a hash of the name
  (Xerenge's `PlayerId`). ealobby does not refuse a second player with the same name. The room page warns about it,
  but a PC server or the community server will not.

## Troubleshooting

| What you see | Likely cause |
| --- | --- |
| "the connection was refused" | `ealobby.exe` is not running, or it runs on another PC |
| "no answer within 8 seconds" | the firewall blocks it, or the address is wrong |
| "did not answer as a lobby server" | something else listens on 31860 |
| "ports 31860/31861 could not be opened" (room) | another lobby already runs on this device |
| The server's log shows the connection, then nothing | see the console's log, `burnout-nx.log`, lines with `[multiplayer]` and `--online:` |
