# MP-B-0.1.0: experimental online multiplayer (feasibility and plan)

Status: assessment, 2026-12-06. Branch `claude/mp-b-010` from `main` 5deb57c9. Nothing here is implemented or
tested yet; every "exists" below was checked in the source named, every "unknown" is still open.

## Sources and revisions

| Source | Revision | Licence |
| --- | --- | --- |
| burnout-nx | `main` 5deb57c9 (release-candidate-0.5.2) | GPL-3.0 (repository `LICENSE`) |
| Xerenge, local snapshot `<workspace>/reference/Xerenge-main` | `VERSION` 0.4.19 (no `.git`; the folder is an archive) | GPL-3.0-or-later |
| Xerenge upstream `shipa-2/Xerenge` | `main` cee4424c (2026-11-26), latest release v0.4.19 (tag commit f0337f4, 2026-11-23) | GPL-3.0 |
| Xerenge's SDK fork `shipa-2/rexglue-xerenge` | `main` f2ce659a (2026-11-25); NOT present locally | BSD-style (Tom Clay 2026, parts Xenia/Ben Vanik) |

The local snapshot matches the latest release number; upstream `main` has three days of commits after it (one seen:
an `online_stub` fix, #109). Both projects are GPL-3.0, so adapting Xerenge code into this port is licence-compatible;
copied files keep their headers and the notices go into `THIRD_PARTY_NOTICES.md`. Distributing a build that contains
such code carries GPL-3.0's source obligation (already true of this repository).

## Game and executable

- This port: title 454107DC, executable 0.0.0.4, `default.xex` SHA-256 5258c75d...; strings `MainUS.bin`, so the
  **American** release. Disc image SHA-256 1721d9d1... matches neither image hash Xerenge lists (EU 34c1bd4d...,
  US 7abf689f...): a different dump of the disc (padding or layout), so this does not by itself prove a different
  executable.
- Xerenge states that the EU and US executables have every function at the same address. **Checked:** all 103
  functions `online_stub.cpp` hooks (`sub_82217590` CB4XenonLoginMenuState, `sub_82411A58`
  LobbyApiExtractPlayRecord, the Voip entry points, ...) exist as function boundaries in this port's generated code.
  Same boundaries are strong evidence of the same code; the hooks' field offsets still need a run to confirm.

## What the game does online (from Xerenge's source)

1. XBOX LIVE runs `CB4XenonLoginMenuState` (states 0..11: network manager, player manager, lobby, gamertag
   sign-in, Live connection `onln`, lobby connect, lobby login, terms, configuration).
2. The game finds EA's lobby as an Xbox Live title service: `XOnlineGetServiceInfo(0x45410004)` (XLiveBase message
   0x58007). The answer's address is where the game connects.
3. EA DirtySock speaks the **Aries** protocol: 12-byte header (four-character command, four-character code, total
   length, big-endian) and a `KEY=VALUE` text body. Directory `@dir` on TCP 31860, then the lobby on TCP 31861. The
   port numbers are compiled into the game; a `host:port` override is ignored (Xerenge logs and drops it).
4. Games: `gcre/gjoi/glea/gsta/gset/gsea`, read by the game as LobbyApi play records (OPID/ADDR/LADDR/MADDR...).
   Player ids are an FNV-1a hash of the whole gamertag (`aries.h` `PlayerId`).
5. Race traffic: the game's own peer-to-peer packets over Xbox "secure" sockets addressed by XNADDR. Xerenge's SDK
   fork makes a peer's XNADDR its real IPv4 (and NAT mapping from the lobby); in LAN mode each copy runs its own
   lobby and the joiner's lobby carries traffic to the host's lobby (`ealobby::Server` peer links `xhlo/xjoi/xfwd/xlea`,
   UDP 31859 beacon, NAT rendezvous).
6. Xerenge's game half (`online_stub.cpp`, 1,621 lines, 103 hooks) fakes or bypasses: terms/news/Locker downloads,
   Voip/XHV, several lobby waits, and fixes faults in the login and race flow.

Ports to open for a self-hosted `ealobby` 0.4.19: TCP 31860 (directory), TCP 31861 (lobby), TCP 31862 (Locker,
optional). LAN mode: UDP 31859 (beacon, broadcast + multicast). Race traffic: UDP between players on the port the
game binds (Xbox Live's 3074 per the fork's xlivebase answer, unverified). These are to be confirmed in a PC run, not
assumed.

## What burnout-nx has today

| Piece | State (checked in source) |
| --- | --- |
| Guest sockets (`sdk/src/kernel/xam/xam_net.cpp`, `system/xsocket.cpp`) | Xenia's Winsock layer. `guest_network` defaults **off** (socket() fails like an unplugged cable). Works on PC. On Switch libnx's socket service is never started (only by the log sink) and libnx's `sockaddr_in` differs (BSD `sin_len`): needs host work. |
| XNet identity | Stub: `XNetGetTitleXnAddr` answers loopback, `XNetXnAddrToInAddr` fails, `XNetGetEthernetLinkStatus` 0 (no link), DNS fails. |
| Xbox Live service | `XLiveBaseApp` 0x58007 GetServiceInfo answers `ERROR_CONNECTION_INVALID`; no signed-in-to-Live state. |
| Text entry | `sdk/src/kernel/xam/xam_ui_switch.cpp` already drives the Switch keyboard for the game's name entry. Reusable. |
| Plugin API | ABI 1 (`plugins/include/bnx_plugin.h`): log, memory, mutex, tasks, files, music, guest memory read/write, ImGui pages. **No networking, no text entry, no game-state callbacks.** |
| Player name | Inside the player file (`Player Files`, an `MC02` container; name at offset 0x1C, e.g. "Jeff-nx"), with a 16-byte field before it that looks like a checksum. The XContent header's display name is the fixed "Player Files". |

## What must be in the host and what can be a plugin

**Must be in the main NRO / SDK (cannot be loaded from `mods`):**

- The guest exports (`NetDll_*`, `XNet*`, `XOnline*`, `XamUser*` sign-in) are linked into the SDK; the game calls
  them directly. They gain a **provider hook**: when no network provider is registered they keep today's offline
  answers exactly (offline safety by construction).
- Host BSD sockets on Switch (libnx `socketInitialize`, sockaddr translation, non-blocking/select mapping).
- The game hooks (`REX_HOOK_RAW` over recompiled functions) are compiled and bound by `post_codegen`; they live in
  `app/src`. Each one checks "multiplayer active" first and otherwise calls the original, so a run without the plugin
  executes the same game code as today.

**In the plugin (`mods/multiplayer`, built like Jukebox):**

- The lobby side: `ealobby` (server for LAN hosting, the beacon, peer links), client-side address choice, the
  name rules and collision handling.
- The connection menu, the room page and the mod disclaimer as pages (the existing page system: background kept,
  input owned by the page, B returns with focus restored).
- Settings (`config/multiplayer.ini`: last server only when the player saves it).

**ABI change:** ABI 1 grows at its end (allowed within the ABI): `net_*` socket calls (TCP/UDP, non-blocking,
poll), `net_status` (link up, local IPv4), `text_input` (the Switch keyboard), `set_net_provider` (the table the
SDK exports call), `game_*` queries (active player name, mods loaded). A Jukebox built for 0.5.2 keeps working
(it never reads the new fields); the multiplayer plugin checks the host's structure size and refuses to start on an
older NRO with a message.

## Main risks and blockers

1. **Xerenge's SDK fork is not on this PC.** The XNet half that makes race traffic work (secure addresses, NAT
   mapping, sign-in state, GetServiceInfo) is in `rexglue-xerenge` (`xam_net.cpp` 2,144 lines, `xam_user.cpp`,
   `xlivebase_app.cpp`, `online.h`). Without it, that half has to be rewritten from the game hooks and the
   protocol, and cross-play with Xerenge PCs would be guesswork. **Needs the owner's permission to fetch it**
   (a `git clone` into `reference/`, read and adapted, nothing built from it unasked).
2. Cross-play with Xerenge needs byte-identical behaviour on the lobby and the race traffic: same Aries replies, same
   XNADDR-to-IPv4 scheme, same player-id hash. Unknown until a Switch and a Xerenge PC are run together.
3. Switch socket service memory: libnx's default socket buffers take several MB of the process; the game already
   runs near its limit on the V1 (3.1 GB process). To be measured.
4. Race synchronisation is the game's own; the port's frame pacing (the stutter on core 3 in a HOME-tile start)
   could cause desync. Only a two-machine race shows it.
5. Renaming: the player file holds a checksum-like field. Rewriting the file directly is unsafe until that field is
   understood. Safe route: change the name in the game's loaded player data and let the game save through its own
   code (which computes its own checksum). Backup first, isolated test saves only.
6. Hosting on the Switch: running `ealobby` inside the game (Xerenge's LAN mode) needs listening sockets on the
   console; libnx supports them, but it is untested here. It is a game room plus its own small lobby, not a
   public server.

## Plan (milestones as asked, with what each needs)

1. Offline safety: provider hooks in the SDK and ABI extension; with no plugin the guest answers are unchanged.
   Proof: PC race and the Jukebox with and without `mods/multiplayer`; Switch guard build in Ryujinx.
2. Save name: read the active player name from guest memory (find the field via the loaded player file);
   X → RENAME on Save/Load through the game's own save. Tests on copies of `out/pc_user`.
3. Network init on Switch: libnx sockets, link and IPv4 status, shown in the menu; failure paths.
4. Lobby: PC `ealobby` (built from Xerenge's `tools/ealobby`), PC build of this port logs in through the real
   login flow.
5-6. Session and race between two PC copies of this port, then Switch + PC copy of this port.
7. Cross-play with a Xerenge 0.4.19 PC build (needs Xerenge built on this PC: its SDK fork and deps are downloads,
   so a separate yes).
8-9. Two Switches (one V1 here) and internet: later, internet only with the owner's yes.

Rough estimates (estimates, revised as the work shows more): milestones 1-2 and the menus about 2 working days;
3-4 about 1-2 days; 5-6 several days and the most uncertain; 7 depends on building Xerenge. A finished,
console-tested two-player race is not a one-session result.

## Results so far (2026-12-06, evening)

What was run, and where. "PC" is the Windows build of this branch; nothing below was run on a console or in the
emulator unless it says so.

| Milestone | State | Evidence |
| --- | --- | --- |
| 1. Offline safety | PC: with no multiplayer mod the game boots, loads a player file and reaches a race as before; the login hook does nothing. With the mod on and never used, the same. | PC runs `mp_menu4` (no mod), `mp_live1` |
| 2. Save name | The name is read from the newest player file (MC02, name at 0x1C). Rename: **stopped**, see below. | PC runs; `out/mp_test` copies |
| 3. Network start | PC: the plugin's network service starts on first use. Switch: not run yet. | `[plugins] network service started` |
| 4. Lobby | PC: the plugin reaches a lobby server on the same PC (TCP 31860), and the game then logs in to it (directory, key exchange, auth, persona) and shows the XBOX LIVE main menu. | PC runs `mp_live4`, `mp_live5`; the server's log |
| 5. Session | PC, one player: CREATE MATCH registers a game on the server and the game shows its match lobby with the player file's name. A second player joining: not run. | PC run `mp_match3` |
| 6. Race | Not run. | |
| 7. Cross-play with Xerenge | Not run. The quality-of-service probes use Xerenge's wire format (UDP 3075), read from its SDK source. | |
| 8. Two Switches | Not run. | |
| 9. Internet | Not run; needs the owner's approval. | |

### Fixed on the way

- **The ONLINE page opened at boot.** The game calls the login's `Action` once at startup, alone, in state 0. The
  page now opens only at the second call of a run of calls on consecutive frames (what happens after XBOX LIVE is
  chosen).
- **The login stopped at "connecting to Live".** EA's DirtySock waits for `XNET_GET_XNADDR_ONLINE`, a connection
  to the service (`XNetServerToInAddr`, `XNetConnect`, `XNetGetConnectStatus`) and then the gamertag. All are answered
  only while the plugin's provider is active.
- **The gamertag was the profile's ("User").** `XamUserGetName` now gives the online name (the player file's name)
  while online.
- **"No matchmaking".** The title checks the multiplayer privilege (`XamUserCheckPrivilege`, 254); granted while
  online.
- **The host's session information was empty.** `XGISessionCreate` now fills the 60 bytes (random session id, this
  console's XNADDR, random key) and the nonce while online.

### In the SDK (all only while the provider is active; offline answers unchanged)

`XNetGetTitleXnAddr` (LAN address, online flags, an identity made from the address), `XNetGetEthernetLinkStatus`,
`XNetServerToInAddr`, `XNetConnect`, `XNetGetConnectStatus`, `XNetCreateKey`, `XNetRegisterKey`,
`XNetUnregisterKey`, `XNetUnregisterInAddr`, `XNetXnAddrToInAddr`, `XNetInAddrToXnAddr`, `XNetInAddrToString`,
`XNetQosListen`, `XNetQosLookup`, `WSARecvFrom` (with a pending receive), `WSAGetOverlappedResult`, `getsockname`,
`getpeername`, `XamUserGetSigninState`, `XamUserGetSigninInfo`, `XamUserGetName`, `XamUserCheckPrivilege`,
`XOnlineGetServiceInfo`, `XGISessionCreate`. The code is this project's own; the behaviour was read from the Xerenge
SDK fork (`shipa-2/rexglue-xerenge`, `main` at f2ce659a4f92ad9756e2cbddcebe93070ea111a2, 2026-11-25; a local
reference clone made with the owner's permission, nothing of it is built or copied here), which answers the same
calls under its `online` key. Not taken over: its NAT rendezvous (`XSocket::SetNatServer`, UDP 31860 on the lobby
server), which play between two different networks would need.

Still stubs that the game called during these runs: `XNetLogonGetTitleID`, `XNetLogonGetMachineID`,
`XamShowGamerCardUIForXUID`.

### Rename: stopped, with the evidence

- The player file (`Player Files`, MC02) has a 0x1C-byte header, section A (0xC0 bytes: the name as text at 0x1C)
  and section B (0x5268 bytes: the name again as UTF-16BE). The header holds three checksums: section A at 0x10,
  section B at 0x14, the first 0x18 bytes at 0x18. The routine is in the game's writer (`sub_82091DD8`): start from
  the complement of the first four bytes, then for each next byte `c = ((c << 8) | byte) ^ table[c >> 24]`
  (polynomial 0x04C11DB7), and complement the result. It reproduces all three stored values of a real file.
- A copy with both names changed and all three checksums recomputed is refused by the game: "The player file is
  damaged" (PC run `mp_rename1`, a 15-character name). A same-length rename (`mp_rename2`) did not reach the online
  menus: its last capture shows "The player file is empty" after the scripted presses had moved on, so whether that
  file loaded was not established. There is at least one more check that was not found, or a limit on the name.
- Therefore no rename ships in MP-B-0.1.0. The safe way is through the game: its own name entry writes the name
  (keyboard callback `sub_82111378`, the menu state's field at +2200, then `sub_82222908`) and its own save writes
  the file. That needs the Save/Load screen identified (the current screen's id is at 0x82A528B0 + 764) and the live
  name fields found; not done.
- The Save/Load menu shows three player file slots; nothing here tells them apart yet.

### No Xbox Live account or membership

Nothing here signs in to Microsoft's service, and none is needed (the owner's requirement, 2026-12-06). While the
player is connected through the ONLINE page the SDK answers the title's sign-in state, gamertag and privilege checks
itself, and the title talks only to the chosen lobby server. Membership tier and privileges are not real Xbox Live
entitlements; friends, achievements sync, leaderboards and Burnout Clips sharing are not provided.

### Known limits of this build

- Online name: the player file's name, 1 to 15 printable ASCII characters, no space at either end; never cut. The
  lobby server and the gamertag field take 15.
- Two players with the same profile XUID (every burnout-nx install uses the same default) have not been tried
  against each other.
- The Switch build of this branch is the everyday build (no profile-guided optimisation): slower than a release.
- The port's pages cannot be seen in the PC build (known before MP-B): the ONLINE page's picture is unverified until
  an emulator or console run.

## Results, later the same evening (2026-12-06, emulator and console)

Each line says where it ran. Emulator results are not console results.

| What | Where | Result |
| --- | --- | --- |
| Boot with the jukebox and multiplayer plugins | Ryujinx, guard build (run `emu_mp_b1`) | Both plugins run ("2 of 2"); no page at boot; the game reaches its menus. |
| The ONLINE page | Ryujinx, opened by the test key | Opens, takes its keys, "network service started". Its picture was not captured (the window capture missed the emulator's window). |
| Boot | Console (handheld), everyday build | Title screen and main menu at 60 FPS. |
| ONLINE page and CONNECT | Console | A CONNECT from the page reached the lobby server on a PC on the same network: the server logged the console's probe and answered it. |
| The game's login after that CONNECT | Console | **Did not happen**: no second connection reached the server, and the game was back at its main menu. Cause not established (the log is locked while the game runs). |
| Console network while the game runs | Console | **Drops**: the console answered a ping only a few seconds at a time (10 to 60 s gaps), from the first minute after launch, before any network code of this branch had run. In the homebrew menu it was steady (a 54 MB upload without a retry). Whether older builds do the same was not measured. |
| A network that goes silent after CONNECT | PC (run `mp_bh1`, a proxy that passes the probe and then holds every connection silent) | The game shows its own sign-in message, then "$ServerDisconnectTimeout" after 60 s, and the menus work again. |

Deployment on the console followed the owner's rules: the screen and the running title were checked first; the
player files, `mods.ini` and `renut.toml` were copied to the PC and the player file also to a new folder on the
card; the NRO in use was renamed to a unique `.bak` name; every uploaded file was read back and its SHA-256
compared. Nothing was deleted.

## Results, console runs 1 to 3 (2026-12-06, night)

All on the console (handheld), everyday build, against the lobby server on a PC of the same network. Corrections
to the table above are marked.

| Run | What happened | Cause and fix |
| --- | --- | --- |
| 1 | CONNECT reached the server; the game's own login did not start and the main menu came back. **Correction:** the cause is now established. | The test's virtual controller was controller 1, so the player's own pad was controller 2, whose user was not signed in: the login went from "preparing the player manager" to the title's gamertag selection and back to its start. While online play is active a signed-in guest now counts as signed in to Live, and the plugin is told when a login ends (`BnxOnline::login_ended`: 0 failed, 1 the player left, 2 the title asked for a sign-in) and shows its page with a message instead of leaving a dead menu entry. |
| 2 | The ONLINE page and the mod notice were seen on hardware. The login reached the lobby and the game then stopped with the system's error screen. | `XNetQosLookup` started a `std::thread` and detached it. **On the Switch a `std::thread` cannot be started in this build**: the constructor fails and `detach()` throws, which ends the game. The receive poller, the QoS responder and the QoS lookups run on `rex::thread::Thread` now (the lookups on one worker with a queue). The notice's sentence was cut after two lines: it is the panel's note now, which the host wraps. |
| 3 | Login to the lobby (auth, pers, news, cate), the game's XBOX LIVE main menu, CREATE MATCH, the match room with the player's name, leaving the room and the online menus. No crash; 60 FPS in the menus. The sign-in screen stayed up for 120 s before the menu came. | The replay manager logged in to the Locker (Burnout Clips) on port 31862 of the server, which the guide starts without one; the PC's firewall dropped the connection instead of refusing it. MP-B does not use the Locker: the host gives the game no Locker address now. |
| 3, second player | The PC build, logged in to the same server as "Jeff-nx", found the console's match with QUICK MATCH and joined it on the lobby; the console listed both players. The direct link (DirtySock CommUDP, UDP port 8192 on both sides, each side with the other's right address) did not come up: both sides gave up after 10 s and the host removed the PC player. | Not established. Neither log said which datagrams were lost; binds and the first datagrams each way are logged from the next build on. |

**Correction to "Console network while the game runs":** the drops also happen with the game closed, in the homebrew
menu (the file transfers of runs 2 and 3 met them). They belong to this network or console, not to the game or to
this branch.

Input on the console: the remote controller the tests use becomes controller 1 and moves the handheld controls to
controller 2. The game's menus follow the controller that pressed START.

## Results, console runs 4 to 8 (2026-12-06 night to 2026-12-07)

All on the console against the lobby server on the PC, with this port's PC build as the second player ("Jeff-nx").
Not a real Xerenge copy, and not a second Switch.

| Run | Build change | Result (hardware) |
| --- | --- | --- |
| 4, 5 | No Locker address for the game; `[net]` tracing | Sign-in takes seconds instead of 120 s. Room created. The PC player's link timed out: UDP flowed both ways, each side read one datagram only. |
| 6 | Online XUID per install; `WSAWaitForMultipleEvents` waits for any event | The PC player joined and was listed in the Switch's room. 30 s later `PlayerNatCompleteCallback ok=0` on both sides and the host removed the joiner. |
| 7 | The game's player-message socket is opened when the login is online | Messages between the players flow from the Switch to the PC. The Switch refused the bind to UDP port 1000 (`errno 13`), so the PC's own messages to port 1000 were lost. Same failure after 30 s. |
| 8 | libnx asked for the system socket service first (`BsdServiceType_Auto`) | No difference: the bind to port 1000 is still refused. Change taken out again. |
| 9 | Port 1000 workaround (below) | The NAT step completes on both sides (`PlayerNatCompleteCallback ok=1`, `PlayerNATFinalised res=1`; the PC logs the Switch on port 11000 for game port 1000). LAUNCH GAME loads an online race on both (Race 1/3, POS 1/2). Each side shows the other's car; the Switch drove at 55 to 60 FPS. |

### Causes found and fixed

1. **Same XUID on every install.** The CommUDP address string ends in `#$xuidA-$xuidB` and the two ends take their
   roles from it. `OnlineXuid` (xam_user.cpp) gives the online identity a low half made from the online name and the
   local address while the provider is active. The profile's own XUID (saves, content) is unchanged.
2. **`WSAWaitForMultipleEvents` waited for all events.** `wait_all` was passed straight to
   `xeNtWaitForMultipleObjectsEx`, whose wait type is 0 for all and 1 for any. The game's receive thread waits on two
   sockets' events, so it woke only when both had data. Xerenge's SDK fork has the conversion.
3. **The game's own message socket was never opened.** The title's messages between the players of a game (the NAT
   details among them) do not use the CommUDP link. They go through `CGtNetworkAdapter`'s UDP socket on port 1000
   (Connect 0x8236ABA0 opens it, Send 0x8236ADA0, Recv 0x823610F8). The title connects that adapter once, at boot
   (`CB4NetworkManager::Prepare`, 0x8222E590, from the boot sequence). Xerenge is online from its command line, so the
   socket opens there. Here online play starts later: at boot the socket call fails, the adapter is left "connected"
   with socket -1, and the login's Prepare finds the manager ready (state 28) and does not connect again.
   `OpenAdapterSocket` (burnout_online.cpp) runs the adapter's own open step when the login reaches state 6 and the
   socket is -1. No new hook: it calls the game's function from the existing login hook.
4. **The Switch refuses UDP ports below 1024** to a homebrew program. The game's port is 1000 on every player.
   xsocket.cpp now binds the port + 10000 when the bind is refused with EACCES, and for a datagram socket the game
   bound below 1024:
   - a datagram from another source port than the game's own teaches where that player really is; later datagrams
     to that player's game port go there, and the game is shown the game port as the sender's;
   - a Switch that has not heard from a player yet also sends a copy to the port + 10000 (for another Switch).
   A PC build never sends the second copy. A peer that does neither (Xerenge as it is) would send to port 1000 of a
   Switch, where nothing listens: Switch against a stock Xerenge copy is therefore not expected to work until the
   Switch can bind port 1000 or Xerenge learns the same rule. PC against PC is unchanged (both bind 1000).

### Still open

- A race to the finish and the return to the room were not run. Run 9 stopped after the start: the PC player is a
  scripted run that ends by itself.
- A player who vanishes is not noticed in the race. Seven minutes after the PC process ended, the Switch still
  listed that player and kept sending it about 20 datagrams a second. Cause not established.
- In run 9 the PC's picture at the countdown was washed-out yellow, and the PC player had a crossed-speaker icon in
  the room's READY column. Neither was looked into.
- The console's log keeps only its last part, so the Switch-side lines of the join (the bind to 11000, the NAT
  callbacks) were gone when the log was fetched. The evidence for them is the PC's log and the two screens.
- Not tested: two Switches (the second copy to port + 10000 exists for this), HOST A ROOM with the game on the
  console, a stock Xerenge copy, internet play.
- `Unimplemented XLIVEBASE message 0005800E` appears when a player joins (also unanswered in Xerenge's SDK fork).
  Not shown to matter so far.
- The `[net]` tracing (binds, the first 40 datagrams each way, the first 60 overlapped calls) is still in the SDK.
