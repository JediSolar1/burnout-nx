"""MP-B: port Xerenge 0.4.19's rexglue/src/online_stub.cpp into burnout-nx as app/src/mp/burnout_online.cpp.

Mechanical changes only (each asserted): the --online/--online_fake_lobby cvars become the online provider's state
(always a real lobby: Faking() is false), Xerenge's lobby/HTTP helpers and the SDK fork's NoteLobbyAddress become
this port's (mp_online.h), ealobby::PlayerId is a local copy. The hook bodies are Xerenge's.
"""
import pathlib, sys

xer = pathlib.Path(sys.argv[1])  # reference/Xerenge-main
dst = pathlib.Path(sys.argv[2])  # bnx-mp

src = (xer / 'rexglue/src/online_stub.cpp').read_text(encoding='utf-8')
s = src.replace('\r\n', '\n')


def rep(a, b, count=1):
    global s
    n = s.count(a)
    assert n == count, (n, a[:90])
    s = s.replace(a, b)


header = """// burnout-nx MP-B 0.1.0 (2026-12-06): the game half of online play, ported from Xerenge.
//
// Source: Xerenge 0.4.19 (https://github.com/shipa-2/Xerenge), rexglue/src/online_stub.cpp, GPL-3.0-or-later,
// by shipa-2 and contributors. Ported with mechanical changes only (tools/mp/port_online.py records each):
//   - "--online" is this port's online provider (mp_online.h): off unless the multiplayer mod has been chosen
//     at XBOX LIVE and has connected. Off, every hook calls the game's own code unchanged.
//   - Always a real lobby server (Xerenge's --real-lobby): the fake-lobby stand-ins are never taken.
//   - Xerenge's lobby address, HTTP fetch and the SDK fork's NoteLobbyAddress are this port's (mp_online.h).
// The original comments follow.
//
"""
rep('// --online: take the title through its Xbox Live login to the online menus.', header +
    '// --online: take the title through its Xbox Live login to the online menus.')

rep('#include <rex/kernel/xam/online.h>\n', '')
rep('#include "ealobby/aries.h"\n#include "guest_memory.h"\n#include "online_lobby.h"\n',
    '#include "mp/mp_online.h"\n#include "mp/xerenge_guest_memory.h"\n')
rep("""REXCVAR_DECLARE(bool, online);
REXCVAR_DECLARE(std::string, lobby_server);
// Off, the lobby is not stood in for: the title talks to a lobby server (ours,
// tools/ealobby) and hears its real answers. On until that server does the job.
REXCVAR_DEFINE_BOOL(online_fake_lobby, true, "Network",
                    "With --online, stand in for EA's lobby servers inside the title (off: talk to "
                    "a real lobby server)");
""", """// burnout-nx: no cvars. Online() is the provider's state; Faking() is always false (a real lobby server).
""")
rep("""bool Online() {
  return REXCVAR_GET(online);
}""", """bool Online() {
  return burnout::mp::OnlineActive();
}""")
rep("""bool Faking() {
  return REXCVAR_GET(online) && REXCVAR_GET(online_fake_lobby);
}""", """bool Faking() {
  return false;  // burnout-nx: always a real lobby server
}""")
rep('xerenge::online::LobbyServerAddress()', 'burnout::mp::LockerServerAddress()')
rep('xerenge::online::HttpGet(host, "/news")', 'burnout::mp::HttpGet(host, "/news")')
rep('rex::kernel::xam::NoteLobbyAddress(local_be, public_be);', 'burnout::mp::NoteLobbyAddress(local_be, public_be);')
rep('ealobby::PlayerId(GuestText(base, ctx.r4.u32))', 'burnout::mp::PlayerId(GuestText(base, ctx.r4.u32))')

out = dst / 'app/src/mp/burnout_online.cpp'
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(s, encoding='utf-8', newline='\n')

gm = (xer / 'rexglue/src/guest_memory.h').read_text(encoding='utf-8').replace('\r\n', '\n')
gm = ("// burnout-nx MP-B: copied unchanged from Xerenge 0.4.19 rexglue/src/guest_memory.h (GPL-3.0-or-later).\n" + gm)
(dst / 'app/src/mp/xerenge_guest_memory.h').write_text(gm, encoding='utf-8', newline='\n')
print('ported', out, len(s.splitlines()), 'lines')
