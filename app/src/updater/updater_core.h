// burnout-nx (the in-game updater): the portable half. Version numbers, the GitHub release answer, the asset and its
// SHA-256, the skipped version, the HTTP/1.1 response reader and the file swap with its rollback. No platform code and
// no SDK code here: tools/tests/updater_core_test.cpp builds this file alone on a PC.
//
// The platform half (updater.cpp) does the network, the SD card and the restart; updater_dialog.cpp draws the popup.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace burnout::updater {

// ---- Configuration --------------------------------------------------------------------------------------------------
// The repository whose latest release is checked (git remote `origin`, README, docs/releases.md) and the NRO asset
// those releases carry (`burnout-nx.nro`, the name rexglue_switch_add_nro gives the program and the SD card's layout
// uses). Both can be overridden with the cvars updater_repository and updater_asset_name (updater.cpp).
inline constexpr char kDefaultRepository[] = "JediSolar1/burnout-nx";
inline constexpr char kDefaultAssetName[] = "burnout-nx.nro";
inline constexpr char kApiHost[] = "api.github.com";
inline constexpr char kUserAgent[] = "burnout-nx-updater";
// The largest release answer read (GitHub's are a few KB per asset) and the largest NRO taken (0.5.x: about 52 MB).
inline constexpr size_t kMaxApiBytes = 1u << 20;
inline constexpr uint64_t kMaxAssetBytes = 512ull << 20;

// ---- Versions -------------------------------------------------------------------------------------------------------
struct Version {
  uint32_t major = 0, minor = 0, patch = 0;
  bool valid = false;
  bool test = false;  // "PR-0.2.0": the owner's test version, older than 0.2.0 itself
};
// The first "X.Y.Z" (or "X.Y") in `text`, after an optional prefix: "0.5.11", "v0.5.11", "beta-0.5.12",
// "release-candidate-0.6.0". A part over 99999 or no digits at all: invalid.
Version ParseVersion(std::string_view text);
int Compare(const Version& a, const Version& b);  // <0, 0, >0
std::string ToString(const Version& v);            // "0.5.11", "PR-0.2.0"; "?" when invalid

// ---- A minimal JSON reader (GitHub's release answer) -----------------------------------------------------------------
struct Json {
  enum class Type { kNull, kBool, kNumber, kString, kArray, kObject };
  Type type = Type::kNull;
  bool boolean = false;
  double number = 0.0;
  std::string string;
  std::vector<Json> array;        // an array's items, or an object's member values
  std::vector<std::string> keys;  // an object's member names, in order, beside their values in `array`

  const Json* Find(std::string_view key) const;  // an object's member, or null
  std::string Str(std::string_view key) const;   // a string member, or ""
  bool Bool(std::string_view key, bool fallback = false) const;
};
// False (with the reason) on malformed input, more than 64 levels of nesting, or anything after the value.
bool ParseJson(std::string_view text, Json* out, std::string* error);

// ---- The release ----------------------------------------------------------------------------------------------------
struct Asset {
  std::string name, url;  // url: browser_download_url
  uint64_t size = 0;
  std::string sha256;     // 64 lower-case hex digits from GitHub's "digest", or "" when it has none (or a bad one)
};
struct Release {
  std::string tag, name;
  bool draft = false, prerelease = false;
  Version version;  // from the tag, else from the name
  std::vector<Asset> assets;
};
bool ParseRelease(std::string_view json, Release* out, std::string* error);
// "sha256:<64 hex>" (GitHub's asset digest): the hex in lower case. Anything else: false.
bool ParseSha256Digest(std::string_view digest, std::string* hex);
// The asset whose name is exactly `name` (case and all); null when none.
const Asset* FindAsset(const Release& release, std::string_view name);

enum class Verdict {
  kOffer,       // a newer, complete release: show the popup
  kUpToDate,    // not newer than this build
  kSkipped,     // the player chose X for this tag
  kNotFinal,    // a draft or a prerelease (releases/latest should never give one)
  kNoVersion,   // no X.Y.Z in the tag or the name
  kNoAsset,     // no asset with the exact name
  kBadAsset,    // its URL is not https, or its size is 0 or too large
  kNoHash,      // no usable SHA-256 digest
};
const char* VerdictText(Verdict v);
struct Offer {
  Release release;
  Asset asset;
};
Verdict Evaluate(const Release& release, const Version& current, std::string_view asset_name,
                 std::string_view skipped_tag, Offer* offer);

// ---- The skipped version (a small text file beside the NRO) ---------------------------------------------------------
// "skip=<tag>\n". Other lines are kept out; a tag with a control character is refused.
std::string ParseSkipFile(std::string_view text);
std::string FormatSkipFile(std::string_view tag);

// ---- URLs and paths -------------------------------------------------------------------------------------------------
struct Url {
  std::string host, path;  // path with its query, starting with '/'
  uint16_t port = 443;
};
// https only, no user info; false for anything else (http, a relative URL, an empty host).
bool ParseHttpsUrl(std::string_view text, Url* out);
// "owner/name" with GitHub's characters only.
bool ValidRepository(std::string_view repo);
std::string LatestReleasePath(std::string_view repo);  // "/repos/<repo>/releases/latest"

// Whether the running NRO's path (argv[0]) is one the updater may replace: "sdmc:/.../<name>.nro", no "..".
bool SupportedNroPath(std::string_view path);
struct InstallPaths {
  std::string nro, download, backup, old, skip;
};
// burnout-nx.nro -> burnout-nx.nro.download, burnout-nx.nro.bak, burnout-nx.nro.old, updater_skip.txt beside it.
InstallPaths PathsFor(std::string_view nro);

// ---- SHA-256 --------------------------------------------------------------------------------------------------------
class Sha256 {
 public:
  Sha256();
  void Add(const void* data, size_t size);
  std::string HexDigest();  // finishes; lower case
 private:
  void Block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t used_ = 0;
  uint64_t total_ = 0;
};

// ---- HTTP/1.1 response reader ---------------------------------------------------------------------------------------
// Fed the bytes as they come; gives the status, the headers (names in lower case) and the body (Content-Length,
// chunked, or up to the end of the connection).
class HttpResponse {
 public:
  using BodySink = std::function<bool(const uint8_t* data, size_t size)>;  // false stops the transfer
  explicit HttpResponse(BodySink sink) : sink_(std::move(sink)) {}
  // False on a malformed response or when the sink stopped it (error() says which).
  bool Feed(const uint8_t* data, size_t size);
  // The connection ended: true when the body is complete.
  bool Finish();
  bool HeadersDone() const { return state_ != State::kHeaders; }
  bool Complete() const { return state_ == State::kDone; }
  int status() const { return status_; }
  const std::string& error() const { return error_; }
  std::string Header(std::string_view lower_name) const;
  // Content-Length, or -1 without one.
  int64_t ContentLength() const { return content_length_; }

 private:
  enum class State { kHeaders, kBody, kChunkSize, kChunkData, kChunkDataEnd, kTrailer, kDone, kFailed };
  bool Fail(std::string why);
  bool ParseHeaders();
  bool Deliver(const uint8_t* data, size_t size);

  BodySink sink_;
  State state_ = State::kHeaders;
  std::string head_;  // header bytes, then a chunk-size line or trailer line
  int status_ = 0;
  std::map<std::string, std::string> headers_;
  bool chunked_ = false;
  int64_t content_length_ = -1;
  uint64_t remaining_ = 0;
  std::string error_;
};

// ---- The swap -------------------------------------------------------------------------------------------------------
struct FileOps {
  virtual ~FileOps() = default;
  virtual bool Exists(const std::string& path) = 0;
  virtual bool Rename(const std::string& from, const std::string& to) = 0;
  virtual bool Remove(const std::string& path) = 0;
};
// The checked download (paths.download) in place of the NRO. The NRO goes to `.old` first; when the download cannot
// take its place, `.old` goes back (the rollback). Then `.old` becomes `.bak` (keep_backup) or is removed. A step
// after the swap that fails leaves the new NRO in place and says so in `note`. False: nothing changed but the download
// removed, `error` says why.
bool InstallDownload(FileOps& ops, const InstallPaths& paths, bool keep_backup, std::string* error, std::string* note);

}  // namespace burnout::updater
