#!/usr/bin/env python3
"""burnout-nx MP-B 0.1.0 (2026-12-06): wires the multiplayer interface into the main program (run once, from the
repository root). Each edit is an exact replacement that must match once; nothing is written unless all match.

  plugins/include/bnx_plugin.h       BNX_PAGE_BACK, BnxPageView.back_event/select_*, BnxHost.stopping
  plugins/host/bnx_plugin_host.*     the new host calls (net_*, text_input, online_set, player_name, mods_list,
                                     page_open/close, stopping); sockets and the provider freed with the plugin
  app/src/burnout_plugins.cpp        the game's side of those services
  app/src/burnout_mod_pages.*        B handed to a page that asks for it, the cursor moved by the page, a page
                                     closed by its plugin, "XBOX LIVE" over a page opened from the Live menu
  app/src/renut_engine/dlc_install.* UserDataRoot() (where the player file is)
  app/src/mp/burnout_online.cpp      XBOX LIVE opens the multiplayer plugin's page before the login goes on
  app/CMakeLists.txt                 the new files; 0.5.3; ws2_32 (PC)
  plugins/test/run_pc_tests.py       the harness links the network service
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
files = {}


def edit(path, old, new, count=1):
    full = os.path.join(ROOT, path)
    if path not in files:
        files[path] = open(full, encoding="utf-8", newline="").read()
    text = files[path]
    crlf = "\r\n" in text
    if crlf:
        old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    n = text.count(old)
    if n != count:
        sys.exit(f"patch_host: {path}: {old[:70]!r} found {n} times, expected {count}")
    files[path] = text.replace(old, new)


# ---- bnx_plugin.h ------------------------------------------------------------------------------------------------
H = "plugins/include/bnx_plugin.h"
edit(H, "       BNX_PAGE_ALT = 9        /* 0.5.2: alt_button on the chosen row */ };",
     "       BNX_PAGE_ALT = 9,       /* 0.5.2: alt_button on the chosen row */\n"
     "       BNX_PAGE_BACK = 10      /* MP-B 0.1.0: B, when the view asks for it (back_event) */ };")
edit(H, "  BnxPagePanel panel;\n} BnxPageView;",
     "  BnxPagePanel panel;\n"
     "  /* -- MP-B 0.1.0 (host_min = 0.5.3 for a plugin that writes these) -- */\n"
     "  uint32_t back_event;    /* 1: B is sent as BNX_PAGE_BACK and the page stays open (a page with levels goes up\n"
     "                             one itself; page_close ends it). 0: B closes the page, as before. */\n"
     "  uint32_t select_serial; /* when it changes, the host moves the cursor to select_row (focus after a level) */\n"
     "  uint32_t select_row;\n"
     "} BnxPageView;")
edit(H, "  /* Text entry with the system keyboard (the Switch's software keyboard; a dialog on the PC). Blocks until the\n"
        "   * player confirms (1, `out` filled, UTF-8) or cancels (0, `out` untouched). Call it from a page event or a task. */",
     "  /* Text entry with the system keyboard (the Switch's software keyboard). Blocks until the player confirms (1,\n"
     "   * `out` filled, UTF-8) or cancels (0, `out` untouched); 2 when this platform has no keyboard for plugins (the\n"
     "   * PC build). Call it from a task, never from a page callback. */")
edit(H, "  /* Closes the plugin's open page, as B on its first level would. */\n  void (*page_close)(const struct BnxHost* host);\n",
     "  /* Closes the plugin's open page, as B on its first level would. */\n  void (*page_close)(const struct BnxHost* host);\n"
     "  /* 1 once the game is closing: a task that loops (a server) returns soon after. */\n"
     "  uint32_t (*stopping)(const struct BnxHost* host);\n")

# ---- bnx_plugin_host.h -------------------------------------------------------------------------------------------
HH = "plugins/host/bnx_plugin_host.h"
edit(HH, "struct GameServices {\n",
     "// MP-B 0.1.0: one mod folder, for mods_list.\n"
     "struct ModEntry {\n  std::string folder, id, name, version;\n  bool enabled = false, plugin = false, running = false;\n};\n\n"
     "struct GameServices {\n")
edit(HH, "  std::function<void(const std::string& plugin_id)> drop;\n",
     "  std::function<void(const std::string& plugin_id)> drop;\n"
     "  // MP-B 0.1.0. text_input: 1 accepted (out set), 0 cancelled, 2 no keyboard here.\n"
     "  std::function<uint32_t(const std::string& header, const std::string& guide, const std::string& initial,\n"
     "                         uint32_t max_chars, std::string* out)>\n"
     "      text_input;\n"
     "  // The online provider; `owner` is the plugin's BnxHost (NULL online: cleared, if this owner holds it).\n"
     "  std::function<bool(const void* owner, const BnxOnline* online)> online_set;\n"
     "  std::function<bool(std::string* name)> player_name;\n"
     "  std::function<bool(std::vector<ModEntry>* mods)> mods_list;\n"
     "  std::function<bool(const std::string& plugin_id)> page_open;\n"
     "  std::function<void(const std::string& plugin_id)> page_close;\n")

# ---- bnx_plugin_host.cpp -----------------------------------------------------------------------------------------
HC = "plugins/host/bnx_plugin_host.cpp"
edit(HC, '#include "bnx_module.h"\n', '#include "bnx_module.h"\n#include "bnx_net.h"\n')
edit(HC, "\nvoid FillHost(BnxHost* h) {\n",
     r'''
// ---- MP-B 0.1.0 ---------------------------------------------------------------------------------------------------
// Sockets: the network service is started at a plugin's first socket. A handle is the plugin's own (owner = its host).
bool NetReady() {
  static std::once_flag once;
  static bool ready = false;
  std::call_once(once, [] {
    std::string error;
    ready = bnx::net::Start(&error);
    LogLine(ready ? BNX_LOG_INFO : BNX_LOG_ERROR, ready ? "[plugins] network service started" : "[plugins] no network service: " + error);
  });
  return ready;
}
int32_t HostNetOpen(const BnxHost* host, uint32_t kind) {
  if (!Of(host) || !NetReady()) return -1;
  return bnx::net::Open(host, kind);
}
int32_t HostNetBind(const BnxHost* host, int32_t s, uint32_t address, uint16_t port, uint32_t flags) {
  return bnx::net::Bind(host, s, address, port, flags);
}
int32_t HostNetListen(const BnxHost* host, int32_t s, int32_t backlog) { return bnx::net::Listen(host, s, backlog); }
int32_t HostNetAccept(const BnxHost* host, int32_t s, uint32_t* address, uint16_t* port) {
  return bnx::net::Accept(host, s, address, port);
}
int32_t HostNetConnect(const BnxHost* host, int32_t s, uint32_t address, uint16_t port) {
  return bnx::net::Connect(host, s, address, port);
}
int32_t HostNetSend(const BnxHost* host, int32_t s, const void* data, uint32_t size) { return bnx::net::Send(host, s, data, size); }
int32_t HostNetRecv(const BnxHost* host, int32_t s, void* data, uint32_t size) { return bnx::net::Recv(host, s, data, size); }
int32_t HostNetSendTo(const BnxHost* host, int32_t s, const void* data, uint32_t size, uint32_t address, uint16_t port) {
  return bnx::net::SendTo(host, s, data, size, address, port);
}
int32_t HostNetRecvFrom(const BnxHost* host, int32_t s, void* data, uint32_t size, uint32_t* address, uint16_t* port) {
  return bnx::net::RecvFrom(host, s, data, size, address, port);
}
int32_t HostNetPoll(const BnxHost* host, BnxNetPoll* items, uint32_t count, uint32_t timeout_ms) {
  return bnx::net::Poll(host, items, count, timeout_ms);
}
int32_t HostNetMulticast(const BnxHost* host, int32_t s, uint32_t group, uint32_t join) {
  return bnx::net::Multicast(host, s, group, join);
}
int32_t HostNetError(const BnxHost* host, int32_t s) { return bnx::net::Error(host, s); }
void HostNetClose(const BnxHost* host, int32_t s) { bnx::net::Close(host, s); }
uint32_t HostNetStatus(const BnxHost*, BnxNetStatus* out) {
  if (!out || out->size < sizeof(BnxNetStatus)) return 0;
  if (!NetReady()) {
    out->link = 0;
    std::snprintf(out->error, sizeof(out->error), "%s", "the console's network service did not start");
    return 1;
  }
  return bnx::net::Status(out) ? 1 : 0;
}
uint32_t HostNetResolve(const BnxHost*, const char* name, uint32_t* address) {
  if (!name || !address || !NetReady()) return 0;
  return bnx::net::Resolve(name, address) ? 1 : 0;
}
uint32_t HostTextInput(const BnxHost*, const char* header, const char* guide, const char* initial, uint32_t max_chars,
                       char* out, size_t out_size) {
  const auto& f = S().services.text_input;
  if (!f || !out || !out_size) return 2;
  std::string text;
  const uint32_t r = f(Bounded(header, 200), Bounded(guide, 400), Bounded(initial, 500), std::clamp<uint32_t>(max_chars, 1, 500), &text);
  if (r == 1) std::snprintf(out, out_size, "%s", text.c_str());
  return r;
}
uint32_t HostOnlineSet(const BnxHost* host, const BnxOnline* online) {
  const auto& f = S().services.online_set;
  if (!Of(host) || !f) return 0;
  if (online && (online->size < sizeof(BnxOnline) || !online->active)) return 0;
  return f(host, online) ? 1 : 0;
}
uint32_t HostPlayerName(const BnxHost*, char* out, size_t size) {
  const auto& f = S().services.player_name;
  std::string name;
  if (!out || !size || !f || !f(&name)) return 0;
  std::snprintf(out, size, "%s", name.c_str());
  return 1;
}
uint32_t HostModsList(const BnxHost*, BnxModFn fn, void* user) {
  const auto& f = S().services.mods_list;
  std::vector<ModEntry> mods;
  if (!fn || !f || !f(&mods)) return 0;
  for (const ModEntry& m : mods) {
    const BnxModInfo info = {m.folder.c_str(), m.id.c_str(), m.name.c_str(), m.version.c_str(),
                             m.enabled ? 1u : 0u, m.plugin ? 1u : 0u, m.running ? 1u : 0u};
    fn(user, &info);
  }
  return 1;
}
uint32_t HostPageOpen(const BnxHost* host, const char* page_id) {
  const Instance* in = Of(host);
  const auto& f = S().services.page_open;
  if (!in || !page_id || !f) return 0;
  return f(in->id) ? 1 : 0;  // (one page per plugin: its id names it)
}
void HostPageClose(const BnxHost* host) {
  const Instance* in = Of(host);
  const auto& f = S().services.page_close;
  if (in && f) f(in->id);
}
uint32_t HostStopping(const BnxHost* host) {
  Instance* in = Of(host);
  if (!in) return 1;
  std::lock_guard lock(in->task_mutex);
  return in->stop ? 1 : 0;
}

// What the plugin held of the network, when its start failed or the game closes.
void ReleaseNetwork(Instance* in) {
  bnx::net::CloseAll(&in->host);
  const auto& f = S().services.online_set;
  if (f) f(&in->host, nullptr);
}

void FillHost(BnxHost* h) {
''')
edit(HC, "  h->music_control = &HostMusicControl;\n}\n",
     "  h->music_control = &HostMusicControl;\n"
     "  // MP-B 0.1.0\n"
     "  h->net_open = &HostNetOpen;\n  h->net_bind = &HostNetBind;\n  h->net_listen = &HostNetListen;\n"
     "  h->net_accept = &HostNetAccept;\n  h->net_connect = &HostNetConnect;\n  h->net_send = &HostNetSend;\n"
     "  h->net_recv = &HostNetRecv;\n  h->net_sendto = &HostNetSendTo;\n  h->net_recvfrom = &HostNetRecvFrom;\n"
     "  h->net_poll = &HostNetPoll;\n  h->net_multicast = &HostNetMulticast;\n  h->net_error = &HostNetError;\n"
     "  h->net_close = &HostNetClose;\n  h->net_status = &HostNetStatus;\n  h->net_resolve = &HostNetResolve;\n"
     "  h->text_input = &HostTextInput;\n  h->online_set = &HostOnlineSet;\n  h->player_name = &HostPlayerName;\n"
     "  h->mods_list = &HostModsList;\n  h->page_open = &HostPageOpen;\n  h->page_close = &HostPageClose;\n"
     "  h->stopping = &HostStopping;\n}\n")
edit(HC, "    StopTasks(in);\n    const auto drop = s.services.drop;\n",
     "    StopTasks(in);\n    ReleaseNetwork(in);\n    const auto drop = s.services.drop;\n")
edit(HC, "    if ((*it)->info->shutdown) (*it)->info->shutdown();\n",
     "    if ((*it)->info->shutdown) (*it)->info->shutdown();\n    ReleaseNetwork(*it);\n")
# Bounded is defined after FillHost: declare it earlier.
edit(HC, "// ---- The BnxHost functions ---",
     "std::string Bounded(const char* s, size_t max);\n\n// ---- The BnxHost functions ---")

# ---- dlc_install: the user data root ---------------------------------------------------------------------------
edit("app/src/renut_engine/dlc_install.h", "void SetUserDataRoot(const std::filesystem::path &root);\n",
     "void SetUserDataRoot(const std::filesystem::path &root);\n"
     "// burnout-nx MP-B 0.1.0: the root set above (the profiles' folders and their saves are under it).\n"
     "const std::filesystem::path &UserDataRoot();\n")
edit("app/src/renut_engine/dlc_install.cpp", "void SetUserDataRoot(const fs::path &root) {\n    g_user_data_root = root;\n}\n",
     "void SetUserDataRoot(const fs::path &root) {\n    g_user_data_root = root;\n}\n\n"
     "const fs::path &UserDataRoot() {\n    return g_user_data_root;\n}\n")

# ---- burnout_mod_pages -----------------------------------------------------------------------------------------
MH = "app/src/burnout_mod_pages.h"
edit(MH, "enum class From { kPause = 0, kDriverDetails = 1, kOverlay = 2 };",
     "// MP-B 0.1.0: kXboxLive, the multiplayer plugin's page opened from the game's XBOX LIVE.\n"
     "enum class From { kPause = 0, kDriverDetails = 1, kOverlay = 2, kXboxLive = 3 };")
edit(MH, "bool RegisterPluginPage(const std::string& plugin_id, const BnxPage* page);\n",
     "bool RegisterPluginPage(const std::string& plugin_id, const BnxPage* page);\n"
     "// MP-B 0.1.0, any thread: closes the plugin's page if it is the one open (as B on its first level).\n"
     "void ClosePlugin(const std::string& plugin_id);\n"
     "// Has the plugin registered its page?\n"
     "bool HasPluginPage(const std::string& plugin_id);\n")
MC = "app/src/burnout_mod_pages.cpp"
edit(MC, "bool IsOpen() { return g_open.load() || g_request.load() != 0; }\n",
     "bool IsOpen() { return g_open.load() || g_request.load() != 0; }\n"
     "void ClosePlugin(const std::string& plugin_id) {\n"
     "  std::lock_guard<std::mutex> lock(g_pages_mutex);\n"
     "  g_close_plugin = plugin_id;\n"
     "}\n"
     "bool HasPluginPage(const std::string& plugin_id) {\n"
     "  std::lock_guard<std::mutex> lock(g_pages_mutex);\n"
     "  for (const auto& p : g_pages)\n"
     "    if (p.plugin == plugin_id) return true;\n"
     "  return false;\n"
     "}\n")
edit(MC, "void OpenPlugin(const std::string& plugin_id, const std::string& menu_label, From from) {\n",
     "std::string g_close_plugin;  // MP-B 0.1.0: a plugin asked to close its page (g_pages_mutex)\n\n"
     "void OpenPlugin(const std::string& plugin_id, const std::string& menu_label, From from) {\n")
edit(MC, "             s.from == From::kPause ? \"PAUSED\" : s.from == From::kDriverDetails ? \"DRIVER DETAILS\" : \"BURNOUT REVENGE\");",
     "             s.from == From::kPause ? \"PAUSED\" : s.from == From::kDriverDetails ? \"DRIVER DETAILS\"\n"
     "             : s.from == From::kXboxLive ? \"XBOX LIVE\" : \"BURNOUT REVENGE\");")
# The view's MP-B fields.
edit(MC, "  std::string player_state, player_button[3], player_action[3];\n",
     "  std::string player_state, player_button[3], player_action[3];\n"
     "  bool back_event = false;      // MP-B 0.1.0: B goes to the page (BNX_PAGE_BACK)\n"
     "  uint32_t select_serial = 0;   // the page's last cursor request\n")
edit(MC, "        v.list = int(std::min<uint32_t>(view.rows, 4096));\n",
     "        v.back_event = view.back_event != 0;  // MP-B 0.1.0\n"
     "        if (view.select_serial != v.select_serial) {\n"
     "          v.select_serial = view.select_serial;\n"
     "          s.row = int(view.select_row);  // (clamped to the rows below)\n"
     "          s.last_highlight = -1;\n"
     "        }\n"
     "        v.list = int(std::min<uint32_t>(view.rows, 4096));\n")
edit(MC, "      const PluginView& v = s.view;\n      const int songs = v.list, rows = v.list + v.footers;\n",
     "      const PluginView& v = s.view;\n      const int songs = v.list, rows = v.list + v.footers;\n"
     "      if (rows) s.row = std::clamp(s.row, 0, rows - 1);\n"
     "      bool close_asked = false;  // MP-B 0.1.0: the plugin closes its own page (page_close)\n"
     "      {\n"
     "        std::lock_guard<std::mutex> lock(g_pages_mutex);\n"
     "        if (!g_close_plugin.empty()) {\n"
     "          close_asked = g_close_plugin == s.plugin;\n"
     "          g_close_plugin.clear();\n"
     "        }\n"
     "      }\n")
edit(MC, "        if (Pressed(back, ImGuiKey_Escape, false)) {\n          page.event(page.user, BNX_PAGE_CLOSED, 0);\n",
     "        const bool back_pressed = Pressed(back, ImGuiKey_Escape, false);\n"
     "        if (back_pressed && v.back_event && !close_asked) {\n"
     "          page.event(page.user, BNX_PAGE_BACK, uint32_t(s.row));  // MP-B 0.1.0: the page goes up a level itself\n"
     "          s.view_time = -10.0;\n"
     "          REXLOG_INFO(\"[pages] {}: B (to the page)\", s.plugin);\n"
     "        } else if (back_pressed || close_asked) {\n"
     "          page.event(page.user, BNX_PAGE_CLOSED, 0);\n")

# ---- burnout_plugins.cpp: the services ----------------------------------------------------------------------------
P = "app/src/burnout_plugins.cpp"
edit(P, '#include "burnout_trax.h"\n',
     '#include "burnout_trax.h"\n#include "mp/mp_online.h"\n#include "renut_engine/dlc_install.h"\n\n'
     '#include <fstream>\n#include <string>\n\n#include <rex/string/utf8.h>\n\n'
     '#if defined(__SWITCH__)\n'
     'namespace rex::kernel::xam {\n'
     'enum class SwitchKeyboardResult { kAccepted, kCancelled, kUnavailable };\n'
     'SwitchKeyboardResult ShowSwitchKeyboard(const std::u16string& title, const std::u16string& description,\n'
     '                                        const std::u16string& default_text, uint32_t flags, uint32_t max_chars,\n'
     '                                        std::u16string& out_text);\n'
     '}  // namespace rex::kernel::xam\n'
     '#endif\n')
edit(P, "bnx::GameServices Services() {\n",
     r'''// MP-B 0.1.0: the active player file's name, as last saved: <user data root>/<profile>/454107DC/00000001/
// Player Files/Player Files, an MC02 file whose name is a NUL-ended string at offset 0x1C. The newest of the
// profiles' files when there are several.
bool ReadPlayerName(std::string* name) {
  std::error_code ec;
  const std::filesystem::path& root = renut::dlc::UserDataRoot();
  if (root.empty()) return false;
  std::filesystem::path best;
  std::filesystem::file_time_type best_time{};
  for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
    const auto file = entry.path() / "454107DC" / "00000001" / "Player Files" / "Player Files";
    if (!std::filesystem::is_regular_file(file, ec)) continue;
    const auto when = std::filesystem::last_write_time(file, ec);
    if (best.empty() || when > best_time) {
      best = file;
      best_time = when;
    }
  }
  if (best.empty()) return false;
  std::ifstream in(best, std::ios::binary);
  char head[0xE0] = {};
  in.read(head, sizeof(head));
  if (in.gcount() < std::streamsize(sizeof(head)) || std::memcmp(head, "MC02", 4) != 0) return false;
  const char* text = head + 0x1C;
  *name = std::string(text, strnlen(text, sizeof(head) - 0x1C));
  return true;
}

bnx::GameServices Services() {
''')
edit(P, "    burnout::mod_pages::DropPluginPages(id);\n  };\n  return s;\n}\n",
     "    burnout::mod_pages::DropPluginPages(id);\n  };\n"
     r'''  // MP-B 0.1.0
  s.text_input = [](const std::string& header, const std::string& guide, const std::string& initial, uint32_t max_chars,
                    std::string* out) -> uint32_t {
#if defined(__SWITCH__)
    std::u16string text;
    const auto r = rex::kernel::xam::ShowSwitchKeyboard(rex::string::to_utf16(header), rex::string::to_utf16(guide),
                                                        rex::string::to_utf16(initial), 0, max_chars, text);
    if (r == rex::kernel::xam::SwitchKeyboardResult::kUnavailable) return 2;
    if (r != rex::kernel::xam::SwitchKeyboardResult::kAccepted) return 0;
    *out = rex::string::to_utf8(text);
    return 1;
#else
    (void)header, (void)guide, (void)initial, (void)max_chars, (void)out;
    return 2;  // the PC build: the plugin's settings file instead
#endif
  };
  s.online_set = [](const void* owner, const BnxOnline* online) { return burnout::mp::SetPluginOnline(owner, online); };
  s.player_name = [](std::string* name) { return ReadPlayerName(name); };
  s.mods_list = [](std::vector<bnx::ModEntry>* mods) {
    for (const rex::filesystem::ModInfo& m : rex::filesystem::ListMods())
      mods->push_back({m.folder, m.id, m.name, m.version, m.enabled, m.plugin, m.running});
    return true;
  };
  s.page_open = [](const std::string& id) {
    if (!burnout::mod_pages::HasPluginPage(id)) return false;
    burnout::mod_pages::OpenPlugin(id, id, burnout::mod_pages::From::kOverlay);
    return true;
  };
  s.page_close = [](const std::string& id) { burnout::mod_pages::ClosePlugin(id); };
  return s;
}
''')

# ---- burnout_online.cpp: XBOX LIVE opens the plugin's page first ------------------------------------------------
O = "app/src/mp/burnout_online.cpp"
edit(O, '#include "mp/mp_online.h"\n',
     '#include "mp/mp_online.h"\n#include "burnout_mod_pages.h"\n#include <bnx_plugin_host.h>\n')
edit(O, "REX_HOOK_RAW(sub_82217590) {\n  if (!Online()) {\n    __imp__sub_82217590(ctx, base);\n    return;\n  }\n",
     r'''// burnout-nx MP-B: when the multiplayer plugin runs and the player is not online yet, a new login (state 0) first
// opens the plugin's ONLINE page (CONNECT / HOST A ROOM). The login waits (its Action is not run) while the page is
// open; once it closes the login goes on: online when the player connected, else offline as without the plugin (the
// game says it cannot reach Xbox Live and goes back). Without the plugin nothing changes.
namespace {
uint32_t g_gate_self = 0, g_gate_last = 0xFFFFFFFFu;
bool g_gate_waiting = false, g_gate_seen_open = false;
}  // namespace

REX_HOOK_RAW(sub_82217590) {
  if (!Online()) {
    const uint32_t self = ctx.r3.u32;
    const uint32_t state = LoadU32(base, self + 0x140);
    const bool fresh = state == 0 && (self != g_gate_self || g_gate_last != 0);
    if (fresh && !g_gate_waiting && bnx::PluginHost::Get().Running("multiplayer") &&
        burnout::mod_pages::HasPluginPage("multiplayer")) {
      REXLOG_INFO("[mp] XBOX LIVE: the ONLINE page first (the login waits)");
      burnout::mod_pages::OpenPlugin("multiplayer", "ONLINE", burnout::mod_pages::From::kXboxLive);
      g_gate_waiting = true;
      g_gate_seen_open = false;
    }
    g_gate_self = self;
    if (g_gate_waiting) {
      const bool open = burnout::mod_pages::IsOpen();
      g_gate_seen_open = g_gate_seen_open || open;
      if (open || !g_gate_seen_open) {
        g_gate_last = state;
        return;  // the page is up (or about to be): hold the login
      }
      g_gate_waiting = false;
      REXLOG_INFO("[mp] XBOX LIVE: the page closed; the login goes on {}", Online() ? "online" : "offline");
      if (Online()) {
        g_gate_last = state;
        goto online;
      }
    }
    __imp__sub_82217590(ctx, base);
    g_gate_last = LoadU32(base, self + 0x140);
    return;
  }
online:
''')

# ---- CMake ---------------------------------------------------------------------------------------------------------
C = "app/CMakeLists.txt"
edit(C, "    ../plugins/host/bnx_plugin_host.cpp\n",
     "    ../plugins/host/bnx_plugin_host.cpp\n"
     "    # MP-B 0.1.0 (EXPERIMENTAL): the plugins' network service, the bridge to the SDK's Xbox Live answers, and the\n"
     "    # game hooks of Xerenge's online mode (tools/mp/port_online.py). All offline unless the multiplayer plugin\n"
     "    # connects.\n"
     "    ../plugins/host/bnx_net.cpp\n"
     "    src/mp/mp_online.cpp\n"
     "    src/mp/burnout_online.cpp\n")
edit(C, 'set(BURNOUT_NX_VERSION "0.5.2")', 'set(BURNOUT_NX_VERSION "0.5.3")  # MP-B-0.1.0: 0.5.2 + the multiplayer interface')
edit(C, "if(WIN32)\n# Game icon pending; do not carry the example icon.\n    add_executable(renut WIN32 ${RENUT_SOURCES})\nelse()\n"
        "    add_executable(renut ${RENUT_SOURCES})\nendif()\n",
     "if(WIN32)\n# Game icon pending; do not carry the example icon.\n    add_executable(renut WIN32 ${RENUT_SOURCES})\n"
     "    target_link_libraries(renut PRIVATE ws2_32)  # MP-B 0.1.0: bnx_net.cpp, mp_online.cpp\nelse()\n"
     "    add_executable(renut ${RENUT_SOURCES})\nendif()\n")
edit(C, "set_property(SOURCE src/burnout_plugins.cpp APPEND PROPERTY COMPILE_DEFINITIONS\n",
     "target_include_directories(renut PRIVATE \"${CMAKE_CURRENT_SOURCE_DIR}/src\")  # MP-B: \"mp/...\" and \"renut_engine/...\"\n"
     "set_property(SOURCE src/burnout_plugins.cpp APPEND PROPERTY COMPILE_DEFINITIONS\n")

# ---- the PC test harness links the network service ------------------------------------------------------------------
T = "plugins/test/run_pc_tests.py"
edit(T, '         os.path.join(host, "bnx_plugin_host.cpp"), "-fuse-ld=lld", "-o", harness])',
     '         os.path.join(host, "bnx_plugin_host.cpp"), os.path.join(host, "bnx_net.cpp"), "-lws2_32", "-fuse-ld=lld",\n'
     '         "-o", harness])')

for path, text in files.items():
    with open(os.path.join(ROOT, path), "w", encoding="utf-8", newline="") as f:
        f.write(text)
    print("patch_host: edited", path)
