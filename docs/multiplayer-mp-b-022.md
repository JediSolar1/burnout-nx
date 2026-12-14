# MP-B-0.2.2: three reports from the console

MP-B-0.2.2 is [MP-B-0.2.0](multiplayer-mp-b-020.md) with a new game program (host 0.5.6). The plugin
(`multiplayer` 0.2.0) and the lobby server are unchanged, byte for byte. Still experimental. (MP-B-0.2.1, host
0.5.5, was packaged an hour earlier with the first two changes only; 0.2.2 replaces it.)

The owner reported three faults on a Switch running 0.2.0 (2026-12-07). This page says what was found for each,
what was changed, and what was tested. Nothing here was seen on a console yet; emulator results are not console
results.

## 1. Names and addresses ran out of the page's frame

**Cause (read in the source).** The page's left frame draws each row as text, tag and value. The value column was
sized for a song's length in the Jukebox (about 105 units wide) and its text had no width limit. The ONLINE page puts
the online name (`NAME#1234`), an address and words such as FIND ROOMS there, so they ran across the frame's edge
into the panel on the right.

**Change (host, `app/src/burnout_mod_pages.cpp`).** A value that does not fit starts further left so that it ends
inside the frame; when it would reach the row's text or tag it is made smaller, down to 60 %; only then is it cut.
The row's text is cut where the value begins. A value that fits is drawn exactly as before, so the Jukebox's page is
unchanged. The heading's value (`MP-B 0.2.0`) is treated the same way.

**Tested on the emulator** (guard build of this revision, run `emu_mp_c2`, the page opened by the test key, with
the reporting console's name and server: `SMTP#2498`, `<server-ip>`, port 31860). Every value ends inside the
left frame at full size (`SMTP#2498`, `<server-ip>`, `FIND ROOMS`, `THIS NETWORK`, and `MP-B 0.2.0` in the
heading), and the panel's lines stay inside the right frame. The PC build could not show it: it does not draw the
port's pages in these test runs at all (its log says the overlay recorded no draws in every multiplayer run since
2026-12-06).

## 2. XBOX LIVE did not always show the connection page

**What the code does.** Choosing XBOX LIVE starts the game's login. The host lets the login's first call run (the
game's own code, offline) and opens the page at the second call if the login is still in its first state.

**A way it can fail (not confirmed on the console).** If that first call already moves the login on, the second
call is no longer in the first state, the page is never opened and the login goes on offline. On PC the first call
never moves on (three openings in a row, runs `mp2_g2` and `mp2_g4`), so this was not reproduced.

**Change (host, `app/src/mp/burnout_online.cpp`).** When the first call of a login moves it out of its first state,
the page is opened right then and the login waits where it stands. The log now says how each login began
(`[mp] offline login ... call 1 of its run, state ...`), so the next console log shows whether this was the case.
A first attempt, holding the first call back, stopped the login on PC (run `mp2_g3`) and was taken out.

**Tested on PC.** With the change, the page opened at three XBOX LIVE presses in a row and the login went on each
time (`mp2_g4`). That shows nothing was broken; it does not show the console's fault is gone.

**Another possible cause, not looked into further:** the page being open but not drawn (as on the PC build). What
the screen showed instead of the page would tell the two apart.

## 3. Stuck on the "returning from game" loading screen after leaving

**Cause (read in that console's own log, `renut_106.1.log`; console clock 21:34:54 to 21:34:59).** After the event
the player chose Leave in the room. The game left the session (`LeaveGame`) and, three seconds later, on its way
back to the menus, ran its login again: `login state 11 -> 0`. The host took every return to state 0 for "the
player left the online menus": it told the plugin the login had ended, the plugin went offline (`You left PC.`),
and because the login was now offline and starting, the ONLINE page came up over the loading screen. It was closed
with B one second later, the login went on offline, the game dropped its lobby connection (the server's log has
the close at the same second), and the loading screen stayed.

**Change (host, `app/src/mp/burnout_online.cpp`).** A login that starts again within a minute of `LeaveGame`,
after a login that had succeeded, is the game's own way back: the plugin is not told, the player stays online and
no page is shown. Everything else is as it was: a login that fails still ends the connection and says so, and
XBOX LIVE chosen from the main menu at another time still shows the page.

**Tested on PC** (run `mp2_r1`): a room was made and left, and XBOX LIVE was chosen again 25 seconds later. The
log shows `the login starts again after a game was left: the player stays online (no page)` and the login going
straight back to done. **Not tested:** the console's own case, leaving the room after a whole event. On PC these
other ways out were also run with 0.2.0's code and all came back to the Xbox Live menu:

| What | Result on PC |
| --- | --- |
| The joiner leaves the room (B, confirm) | Back at the Xbox Live menu; the host stays in the room. |
| The host leaves the room | The joiner is told "The game session you were in no longer exists" and, after A, is back at the Xbox Live menu. |
| Pause in a race, QUIT | RESULTS with LOADING for a few seconds, then the Xbox Live menu. The other copy keeps racing. |
| Back out of Xbox Live to the main menu, XBOX LIVE again | The page opens again and the login goes on. |

## Known issues

Those of 0.2.0, and:

- The PC build does not draw the port's pages in test runs (it answers the test keys, but nothing is shown).
- None of the three changes has run on a console yet.
- After leaving a room, XBOX LIVE chosen again within a minute goes straight in without the page (the same rule
  that fixes fault 3).
