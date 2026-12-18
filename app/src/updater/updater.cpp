// burnout-nx (the in-game updater): the platform half (updater.h). The network is the console's own: BSD sockets and
// the system's TLS service (libnx ssl, the console's trusted certificate authorities, the host name checked), so no
// TLS library is linked in. Everything slow runs on an SDK thread; the UI thread only reads the state and, after the
// install, restarts the NRO (rex/kernel/xam/switch_reload.h: every guest thread paused first, as port 205's relaunch).
#include "updater.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/thread.h>

#include "updater_core.h"

#if defined(__SWITCH__)
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <switch.h>

#include <rex/kernel/xam/switch_reload.h>

#include <bnx_net.h>
extern "C" char** __system_argv;
#endif

#ifndef BURNOUT_NX_RELEASE_VERSION
#error "BURNOUT_NX_RELEASE_VERSION comes from app/CMakeLists.txt (the same variable gives the NRO's version)"
#endif

REXCVAR_DEFINE_BOOL(updater_enabled, true, "Burnout/Updater",
                    "At start, check the latest GitHub release of updater_repository in the background and offer a "
                    "newer NRO (Switch, started from the SD card). Nothing is downloaded unless the player chooses to");
REXCVAR_DEFINE_BOOL(updater_preview, false, "Burnout/Updater",
                    "Show the update popup with a made-up newer release, at the main menu. No network, no download, "
                    "no file written, no restart: for checking the popup's look and buttons");
REXCVAR_DEFINE_STRING(updater_repository, burnout::updater::kDefaultRepository, "Burnout/Updater",
                      "owner/name of the GitHub repository whose latest release is checked");
REXCVAR_DEFINE_STRING(updater_asset_name, burnout::updater::kDefaultAssetName, "Burnout/Updater",
                      "The exact name of the NRO asset in that release");

namespace burnout::updater {
namespace {

std::mutex g_mutex;
std::atomic<int> g_phase{int(Phase::kNone)};
std::atomic<float> g_progress{0.0f};
OfferInfo g_info;          // (g_mutex)
Offer g_offer;             // (g_mutex)
InstallPaths g_paths;      // (g_mutex)
std::string g_message;     // (g_mutex)
void SetPhase(Phase p) { g_phase.store(int(p)); }

#if defined(__SWITCH__)
std::unique_ptr<rex::thread::Thread> g_thread;  // the check, then the download (one at a time)
std::atomic<bool> g_busy{false};

bool StartThread(const char* name, std::function<void()> body) {
  if (g_busy.exchange(true)) return false;
  rex::thread::Thread::CreationParameters params;
  params.stack_size = 256 * 1024;
  auto thread = rex::thread::Thread::Create(params, [body = std::move(body)] {
    body();
    g_busy = false;
  });
  if (!thread) {
    g_busy = false;
    return false;
  }
  thread->set_name(name);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_thread = std::move(thread);  // a finished thread's object is replaced only after g_busy went false
  return true;
}

// ---- HTTPS on the console -------------------------------------------------------------------------------------------
struct TlsSession {
  int fd = -1;
  bool ssl_up = false, ctx_up = false, conn_up = false;
  SslContext ctx{};
  SslConnection conn{};
  ~TlsSession() {
    if (conn_up) sslConnectionClose(&conn);
    if (ctx_up) sslContextClose(&ctx);
    if (fd >= 0) close(fd);
  }
};

// The socket and TLS services, started once for the updater (the game's own sockets share the socket service).
bool StartServices(std::string* why) {
  static std::once_flag once;
  static bool ok = false;
  static std::string reason;
  std::call_once(once, [] {
    // The socket service is shared with the plugins' network and the game's own sockets: bnx::net::Start is the
    // one place that starts it under a lock (and takes "already started" for an answer).
    if (!bnx::net::Start(&reason)) return;
    const Result rc = sslInitialize(3);
    if (R_FAILED(rc) && rc != MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
      reason = "the TLS service did not start";
      return;
    }
    ok = true;
  });
  if (!ok && why) *why = reason;
  return ok;
}

bool Online(std::string* why) {
  bool connected = false;
  if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
    NifmInternetConnectionType type{};
    NifmInternetConnectionStatus status{};
    u32 strength = 0;
    connected = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
                status == NifmInternetConnectionStatus_Connected;
    nifmExit();
  }
  if (!connected && why) *why = "the console is offline";
  return connected;
}

bool Connect(const Url& url, TlsSession* s, std::string* why) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* found = nullptr;
  const std::string port = std::to_string(url.port);
  if (getaddrinfo(url.host.c_str(), port.c_str(), &hints, &found) != 0 || !found) {
    *why = "could not resolve " + url.host;
    return false;
  }
  for (addrinfo* a = found; a && s->fd < 0; a = a->ai_next) {
    const int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd < 0) continue;
    timeval tv{20, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) s->fd = fd;
    else close(fd);
  }
  freeaddrinfo(found);
  if (s->fd < 0) {
    *why = "could not connect to " + url.host;
    return false;
  }
  if (R_FAILED(sslCreateContext(&s->ctx, SslVersion_Auto))) {
    *why = "no TLS context";
    return false;
  }
  s->ctx_up = true;
  if (R_FAILED(sslContextCreateConnection(&s->ctx, &s->conn))) {
    *why = "no TLS connection";
    return false;
  }
  s->conn_up = true;
  // The socket stays this file's to close (DoNotCloseSocket), so it is closed exactly once, after the connection.
  sslConnectionSetOption(&s->conn, SslOptionType_DoNotCloseSocket, true);
  if (socketSslConnectionSetSocketDescriptor(&s->conn, s->fd) == -1 && errno != ENOENT) {
    *why = "the TLS service did not take the socket";
    return false;
  }
  // The certificate chain and the host name are checked against the system's trusted authorities (the defaults,
  // set explicitly so a change of default cannot turn them off), and its dates.
  if (R_FAILED(sslConnectionSetHostName(&s->conn, url.host.c_str(), u32(url.host.size() + 1))) ||
      R_FAILED(sslConnectionSetVerifyOption(&s->conn, SslVerifyOption_PeerCa | SslVerifyOption_HostName |
                                                         SslVerifyOption_DateCheck)) ||
      R_FAILED(sslConnectionSetIoMode(&s->conn, SslIoMode_Blocking))) {
    *why = "the TLS options were refused";
    return false;
  }
  u32 out_size = 0, certs = 0;
  if (R_FAILED(sslConnectionDoHandshake(&s->conn, &out_size, &certs, nullptr, 0))) {
    *why = "the TLS handshake with " + url.host + " failed";
    return false;
  }
  return true;
}

// One GET over HTTPS, redirects followed (https only, five at most). The body goes to `sink`; `status` is the last
// response's. False with `why` on any transport failure.
bool HttpsGet(std::string url_text, bool api, const HttpResponse::BodySink& sink, int* status,
              int64_t* content_length, std::string* why) {
  for (int hop = 0; hop < 6; ++hop) {
    Url url;
    if (!ParseHttpsUrl(url_text, &url)) {
      *why = "not an https URL: " + url_text;
      return false;
    }
    TlsSession s;
    if (!Connect(url, &s, why)) return false;
    std::string request = "GET " + url.path + " HTTP/1.1\r\nHost: " + url.host + "\r\nUser-Agent: " + kUserAgent +
                          "\r\nAccept: " + (api ? "application/vnd.github+json" : "application/octet-stream") +
                          "\r\n" + (api ? "X-GitHub-Api-Version: 2022-11-28\r\n" : "") +
                          "Accept-Encoding: identity\r\nConnection: close\r\n\r\n";
    for (size_t sent = 0; sent < request.size();) {
      u32 n = 0;
      if (R_FAILED(sslConnectionWrite(&s.conn, request.data() + sent, u32(request.size() - sent), &n)) || n == 0) {
        *why = "the request could not be sent";
        return false;
      }
      sent += n;
    }
    bool redirect = false;
    HttpResponse response([&](const uint8_t* data, size_t size) {
      if (redirect) return true;  // a redirect's body is ignored
      return sink(data, size);
    });
    std::vector<uint8_t> buffer(64 * 1024);
    for (;;) {
      u32 n = 0;
      const Result rc = sslConnectionRead(&s.conn, buffer.data(), u32(buffer.size()), &n);
      if (R_FAILED(rc) || n == 0) break;  // the close (or an error: Finish decides)
      if (!response.Feed(buffer.data(), n)) {
        *why = "bad response: " + response.error();
        return false;
      }
      if (response.HeadersDone() && !redirect) {
        const int code = response.status();
        redirect = code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
      }
      if (response.Complete()) break;
    }
    if (!response.Finish()) {
      *why = "incomplete response: " + response.error();
      return false;
    }
    *status = response.status();
    if (redirect) {
      url_text = response.Header("location");
      continue;
    }
    if (content_length) *content_length = response.ContentLength();
    return true;
  }
  *why = "too many redirects";
  return false;
}

struct SdFileOps : FileOps {
  bool Exists(const std::string& p) override {
    FILE* f = std::fopen(p.c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
  }
  bool Rename(const std::string& a, const std::string& b) override { return std::rename(a.c_str(), b.c_str()) == 0; }
  bool Remove(const std::string& p) override { return std::remove(p.c_str()) == 0; }
};

std::string ReadSmallFile(const std::string& path) {
  std::string out;
  if (FILE* f = std::fopen(path.c_str(), "rb")) {
    char buf[512];
    size_t n = std::fread(buf, 1, sizeof(buf), f);
    out.assign(buf, n);
    std::fclose(f);
  }
  return out;
}

// ---- The check (the boot thread) ------------------------------------------------------------------------------------
void Check() {
  const std::string repo = REXCVAR_GET(updater_repository), asset_name = REXCVAR_GET(updater_asset_name);
  const char* nro = (__system_argv && __system_argv[0]) ? __system_argv[0] : "";
  auto quiet = [](const std::string& why) { REXLOG_INFO("[updater] no update offered: {}", why); };
  if (!ValidRepository(repo)) return quiet("updater_repository '" + repo + "' is not owner/name");
  if (asset_name.empty()) return quiet("updater_asset_name is empty");
  if (!SupportedNroPath(nro)) return quiet(std::string("not started as an NRO on the SD card ('") + nro + "')");
  if (!envHasNextLoad()) return quiet("the homebrew loader cannot restart the NRO here");
  std::string why;
  if (!StartServices(&why) || !Online(&why)) return quiet(why);
  std::string body;
  int status = 0;
  const std::string url = std::string("https://") + kApiHost + LatestReleasePath(repo);
  const bool got = HttpsGet(url, true, [&](const uint8_t* d, size_t n) {
    if (body.size() + n > kMaxApiBytes) return false;
    body.append(reinterpret_cast<const char*>(d), n);
    return true;
  }, &status, nullptr, &why);
  if (!got) return quiet(why);
  if (status == 403 || status == 429) return quiet("GitHub's rate limit (HTTP " + std::to_string(status) + ")");
  if (status == 404) return quiet("no published release (or the repository is private): HTTP 404 for " + repo);
  if (status != 200) return quiet("GitHub answered HTTP " + std::to_string(status));
  Release release;
  if (!ParseRelease(body, &release, &why)) return quiet("the release answer did not parse: " + why);
  const InstallPaths paths = PathsFor(nro);
  const std::string skipped = ParseSkipFile(ReadSmallFile(paths.skip));
  const Version current = ParseVersion(BURNOUT_NX_RELEASE_VERSION);
  Offer offer;
  const Verdict verdict = Evaluate(release, current, asset_name, skipped, &offer);
  if (verdict != Verdict::kOffer)
    return quiet(std::string(VerdictText(verdict)) + " (this build " + ToString(current) + ", latest '" + release.tag +
                 "' " + ToString(release.version) + ")");
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_offer = offer;
    g_paths = paths;
    g_info = {ToString(current), ToString(release.version), release.tag, false};
  }
  REXLOG_INFO("[updater] {} available (this build {}): {} bytes, SHA-256 {}", release.tag, ToString(current),
              offer.asset.size, offer.asset.sha256);
  SetPhase(Phase::kOffer);
}

// ---- The download and the install (after A or Y) --------------------------------------------------------------------
void DownloadAndInstall(bool keep_backup) {
  Offer offer;
  InstallPaths paths;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    offer = g_offer;
    paths = g_paths;
  }
  auto fail = [&](const std::string& why) {
    std::remove(paths.download.c_str());
    REXLOG_WARN("[updater] the update to {} failed: {}", offer.release.tag, why);
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_message = why;
    }
    SetPhase(Phase::kFailed);
  };
  std::string why;
  if (!StartServices(&why) || !Online(&why)) return fail(why);
  std::remove(paths.download.c_str());  // a leftover of an interrupted download
  FILE* f = std::fopen(paths.download.c_str(), "wb");
  if (!f) return fail("could not write " + paths.download);
  Sha256 hash;
  uint64_t written = 0;
  bool write_failed = false, oversize = false;
  int status = 0;
  int64_t length = -1;
  const bool got = HttpsGet(offer.asset.url, false, [&](const uint8_t* d, size_t n) {
    if (written + n > offer.asset.size) {  // more than the release says: stop
      oversize = true;
      return false;
    }
    if (std::fwrite(d, 1, n, f) != n) {
      write_failed = true;
      return false;
    }
    hash.Add(d, n);
    written += n;
    g_progress.store(float(double(written) / double(offer.asset.size)));
    return true;
  }, &status, &length, &why);
  const bool closed = std::fclose(f) == 0;
  if (write_failed || !closed) return fail("the SD card refused the download (is it full?)");
  if (oversize) return fail("the download is larger than the release says");
  if (!got) return fail(why);
  if (status != 200) return fail("the download answered HTTP " + std::to_string(status));
  if (written != offer.asset.size)
    return fail("the download is " + std::to_string(written) + " bytes, the release says " +
                std::to_string(offer.asset.size));
  const std::string digest = hash.HexDigest();
  if (digest != offer.asset.sha256) return fail("the download's SHA-256 does not match the release's");
  REXLOG_INFO("[updater] {} downloaded and checked: {} bytes, SHA-256 {}", offer.release.tag, written, digest);
  SdFileOps ops;
  std::string note;
  if (!InstallDownload(ops, paths, keep_backup, &why, &note)) return fail(why);
  if (!note.empty()) REXLOG_WARN("[updater] {}", note);
  // A skipped version that is now installed is no longer of interest.
  std::remove(paths.skip.c_str());
  REXLOG_INFO("[updater] {} installed in place of {}{}; restarting", offer.release.tag, paths.nro,
              keep_backup ? " (the previous NRO kept)" : "");
  SetPhase(Phase::kRestart);
}
#endif  // __SWITCH__

}  // namespace

void StartAtBoot() {
  if (REXCVAR_GET(updater_preview)) {
    const Version current = ParseVersion(BURNOUT_NX_RELEASE_VERSION);
    Version next = current;
    next.patch += 1;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_info = {ToString(current), ToString(next), "v" + ToString(next), true};
    }
    REXLOG_INFO("[updater] preview: the popup offers a made-up {} (no network, no files, no restart)", ToString(next));
    SetPhase(Phase::kOffer);
    return;
  }
  if (!REXCVAR_GET(updater_enabled)) {
    REXLOG_INFO("[updater] no update check: updater_enabled is off");
    return;
  }
#if defined(__SWITCH__)
  if (!StartThread("Updater check", [] { Check(); }))
    REXLOG_WARN("[updater] no update check: its thread could not start");
#else
  REXLOG_INFO("[updater] no update check: the updater replaces the Switch NRO only");
#endif
}

Phase CurrentPhase() { return Phase(g_phase.load()); }

bool GetOffer(OfferInfo* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_info.available.empty()) return false;
  *out = g_info;
  return true;
}

float Progress() { return g_progress.load(); }

std::string Message() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_message;
}

void Install(bool keep_backup) {
  if (CurrentPhase() != Phase::kOffer) return;
  bool preview;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    preview = g_info.preview;
  }
  g_progress = 0.0f;
  if (preview) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_message = keep_backup ? "PREVIEW: Y would download, check and install it, keeping the current NRO as .bak"
                              : "PREVIEW: A would download, check and install it, then restart";
    }
    REXLOG_INFO("[updater] preview: {} pressed; nothing was downloaded or changed", keep_backup ? "Y" : "A");
    SetPhase(Phase::kPreviewDone);
    return;
  }
#if defined(__SWITCH__)
  SetPhase(Phase::kDownloading);
  REXLOG_INFO("[updater] the player chose {}: downloading", keep_backup ? "INSTALL + KEEP BACKUP" : "INSTALL & RESTART");
  if (!StartThread("Updater download", [keep_backup] { DownloadAndInstall(keep_backup); })) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_message = "the download could not start";
    }
    SetPhase(Phase::kFailed);
  }
#else
  SetPhase(Phase::kClosed);
#endif
}

void NotNow() {
  if (CurrentPhase() != Phase::kOffer) return;
  REXLOG_INFO("[updater] NOT NOW: offered again at the next start");
  SetPhase(Phase::kClosed);
}

void SkipThisVersion() {
  if (CurrentPhase() != Phase::kOffer) return;
  OfferInfo info;
  InstallPaths paths;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    info = g_info;
    paths = g_paths;
  }
  if (info.preview) {
    REXLOG_INFO("[updater] preview: SKIP THIS VERSION ({}); nothing written", info.tag);
  } else {
#if defined(__SWITCH__)
    // A small file on the UI thread, once, after the player's press.
    const std::string text = FormatSkipFile(info.tag);
    FILE* f = text.empty() ? nullptr : std::fopen(paths.skip.c_str(), "wb");
    const bool ok = f && std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f) std::fclose(f);
    if (ok) REXLOG_INFO("[updater] SKIP THIS VERSION: {} is not offered again ({})", info.tag, paths.skip);
    else REXLOG_WARN("[updater] SKIP THIS VERSION: {} could not be written", paths.skip);
#endif
  }
  SetPhase(Phase::kClosed);
}

void Dismiss() {
  const Phase p = CurrentPhase();
  if (p == Phase::kFailed || p == Phase::kPreviewDone) SetPhase(Phase::kClosed);
}

void RestartNow() {
  if (CurrentPhase() != Phase::kRestart) return;
#if defined(__SWITCH__)
  std::string nro;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    nro = g_paths.nro;
  }
  rex::kernel::xam::ReloadNroNow(nro.c_str());
#else
  SetPhase(Phase::kClosed);
#endif
}

}  // namespace burnout::updater
