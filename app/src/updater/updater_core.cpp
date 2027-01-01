// burnout-nx (the in-game updater): the portable half (updater_core.h).
#include "updater_core.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace burnout::updater {

// ---- Versions -------------------------------------------------------------------------------------------------------
namespace {
bool Digit(char c) { return c >= '0' && c <= '9'; }
bool ReadPart(std::string_view t, size_t* i, uint32_t* out) {
  size_t j = *i;
  uint64_t v = 0;
  while (j < t.size() && Digit(t[j])) {
    v = v * 10 + uint64_t(t[j] - '0');
    if (v > 99999) return false;
    ++j;
  }
  if (j == *i) return false;
  *out = uint32_t(v);
  *i = j;
  return true;
}
}  // namespace

Version ParseVersion(std::string_view t) {
  for (size_t start = 0; start < t.size(); ++start) {
    if (!Digit(t[start]) || (start > 0 && (Digit(t[start - 1]) || t[start - 1] == '.'))) continue;
    Version v;
    size_t i = start;
    if (!ReadPart(t, &i, &v.major) || i >= t.size() || t[i] != '.') continue;
    ++i;
    if (!ReadPart(t, &i, &v.minor)) continue;
    if (i < t.size() && t[i] == '.') {
      size_t k = i + 1;
      if (ReadPart(t, &k, &v.patch)) i = k;
    }
    if (i < t.size() && (Digit(t[i]) || t[i] == '.')) continue;  // "1.2.3.4": not a version of this form
    v.valid = true;
    v.test = t.substr(0, start) == "PR-";
    return v;
  }
  return {};
}

int Compare(const Version& a, const Version& b) {
  if (a.major != b.major) return a.major < b.major ? -1 : 1;
  if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
  if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
  if (a.test != b.test) return a.test ? -1 : 1;
  return 0;
}

std::string ToString(const Version& v) {
  if (!v.valid) return "?";
  char text[48];
  std::snprintf(text, sizeof(text), "%s%u.%u.%u", v.test ? "PR-" : "", v.major, v.minor, v.patch);
  return text;
}

// ---- JSON -----------------------------------------------------------------------------------------------------------
const Json* Json::Find(std::string_view key) const {
  if (type != Type::kObject) return nullptr;
  for (size_t k = 0; k < keys.size() && k < array.size(); ++k)
    if (keys[k] == key) return &array[k];
  return nullptr;
}
std::string Json::Str(std::string_view key) const {
  const Json* j = Find(key);
  return j && j->type == Type::kString ? j->string : std::string();
}
bool Json::Bool(std::string_view key, bool fallback) const {
  const Json* j = Find(key);
  return j && j->type == Type::kBool ? j->boolean : fallback;
}

namespace {
struct JsonReader {
  std::string_view t;
  size_t i = 0;
  std::string error;

  void Space() {
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
  }
  bool Fail(const char* why) {
    if (error.empty()) error = std::string(why) + " at byte " + std::to_string(i);
    return false;
  }
  bool Literal(const char* word) {
    const size_t n = std::strlen(word);
    if (t.substr(i, n) != word) return Fail("bad literal");
    i += n;
    return true;
  }
  static void Utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
      out += char(cp);
    } else if (cp < 0x800) {
      out += char(0xC0 | (cp >> 6));
      out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += char(0xE0 | (cp >> 12));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    } else {
      out += char(0xF0 | (cp >> 18));
      out += char(0x80 | ((cp >> 12) & 0x3F));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    }
  }
  bool Hex4(uint32_t* out) {
    if (i + 4 > t.size()) return Fail("short \\u escape");
    uint32_t v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = t[i++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
      else return Fail("bad \\u escape");
    }
    *out = v;
    return true;
  }
  bool String(std::string* out) {
    if (i >= t.size() || t[i] != '"') return Fail("expected a string");
    ++i;
    while (i < t.size()) {
      const char c = t[i++];
      if (c == '"') return true;
      if (uint8_t(c) < 0x20) return Fail("control character in a string");
      if (c != '\\') {
        *out += c;
        continue;
      }
      if (i >= t.size()) break;
      const char e = t[i++];
      switch (e) {
        case '"': *out += '"'; break;
        case '\\': *out += '\\'; break;
        case '/': *out += '/'; break;
        case 'b': *out += '\b'; break;
        case 'f': *out += '\f'; break;
        case 'n': *out += '\n'; break;
        case 'r': *out += '\r'; break;
        case 't': *out += '\t'; break;
        case 'u': {
          uint32_t cp = 0;
          if (!Hex4(&cp)) return false;
          if (cp >= 0xD800 && cp < 0xDC00) {  // a surrogate pair
            uint32_t lo = 0;
            if (t.substr(i, 2) != "\\u") return Fail("lone surrogate");
            i += 2;
            if (!Hex4(&lo) || lo < 0xDC00 || lo > 0xDFFF) return Fail("bad surrogate pair");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else if (cp >= 0xDC00 && cp < 0xE000) {
            return Fail("lone surrogate");
          }
          Utf8(*out, cp);
          break;
        }
        default: return Fail("bad escape");
      }
    }
    return Fail("unterminated string");
  }
  bool Number(double* out) {
    const size_t start = i;
    if (i < t.size() && t[i] == '-') ++i;
    if (i >= t.size() || !Digit(t[i])) return Fail("bad number");
    if (t[i] == '0') ++i;
    else while (i < t.size() && Digit(t[i])) ++i;
    if (i < t.size() && t[i] == '.') {
      ++i;
      if (i >= t.size() || !Digit(t[i])) return Fail("bad number");
      while (i < t.size() && Digit(t[i])) ++i;
    }
    if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
      ++i;
      if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
      if (i >= t.size() || !Digit(t[i])) return Fail("bad number");
      while (i < t.size() && Digit(t[i])) ++i;
    }
    *out = std::strtod(std::string(t.substr(start, i - start)).c_str(), nullptr);
    return true;
  }
  bool Value(Json* out, int depth) {
    if (depth > 64) return Fail("nested too deeply");
    Space();
    if (i >= t.size()) return Fail("unexpected end");
    const char c = t[i];
    if (c == '{') {
      out->type = Json::Type::kObject;
      ++i;
      Space();
      if (i < t.size() && t[i] == '}') {
        ++i;
        return true;
      }
      for (;;) {
        Space();
        std::string key;
        if (!String(&key)) return false;
        Space();
        if (i >= t.size() || t[i] != ':') return Fail("expected ':'");
        ++i;
        Json v;
        if (!Value(&v, depth + 1)) return false;
        out->keys.push_back(std::move(key));
        out->array.push_back(std::move(v));
        Space();
        if (i < t.size() && t[i] == ',') {
          ++i;
          continue;
        }
        if (i < t.size() && t[i] == '}') {
          ++i;
          return true;
        }
        return Fail("expected ',' or '}'");
      }
    }
    if (c == '[') {
      out->type = Json::Type::kArray;
      ++i;
      Space();
      if (i < t.size() && t[i] == ']') {
        ++i;
        return true;
      }
      for (;;) {
        Json v;
        if (!Value(&v, depth + 1)) return false;
        out->array.push_back(std::move(v));
        Space();
        if (i < t.size() && t[i] == ',') {
          ++i;
          continue;
        }
        if (i < t.size() && t[i] == ']') {
          ++i;
          return true;
        }
        return Fail("expected ',' or ']'");
      }
    }
    if (c == '"') {
      out->type = Json::Type::kString;
      return String(&out->string);
    }
    if (c == 't') {
      out->type = Json::Type::kBool;
      out->boolean = true;
      return Literal("true");
    }
    if (c == 'f') {
      out->type = Json::Type::kBool;
      return Literal("false");
    }
    if (c == 'n') return Literal("null");
    out->type = Json::Type::kNumber;
    return Number(&out->number);
  }
};
}  // namespace

bool ParseJson(std::string_view text, Json* out, std::string* error) {
  JsonReader r{text, 0, {}};
  *out = Json{};
  bool ok = r.Value(out, 0);
  if (ok) {
    r.Space();
    if (r.i != text.size()) ok = r.Fail("trailing data");
  }
  if (!ok && error) *error = r.error;
  return ok;
}

// ---- The release ----------------------------------------------------------------------------------------------------
bool ParseSha256Digest(std::string_view digest, std::string* hex) {
  constexpr std::string_view kPrefix = "sha256:";
  if (digest.size() != kPrefix.size() + 64 || digest.substr(0, kPrefix.size()) != kPrefix) return false;
  std::string h;
  for (char c : digest.substr(kPrefix.size())) {
    if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
    if (!Digit(c) && !(c >= 'a' && c <= 'f')) return false;
    h += c;
  }
  if (hex) *hex = h;
  return true;
}

bool ParseRelease(std::string_view json, Release* out, std::string* error) {
  Json root;
  if (!ParseJson(json, &root, error)) return false;
  if (root.type != Json::Type::kObject) {
    if (error) *error = "the answer is not an object";
    return false;
  }
  *out = Release{};
  out->tag = root.Str("tag_name");
  out->name = root.Str("name");
  if (out->tag.empty()) {
    if (error) *error = "the release has no tag_name";
    return false;
  }
  out->draft = root.Bool("draft", true);  // missing: not taken as final
  out->prerelease = root.Bool("prerelease", true);
  out->version = ParseVersion(out->tag);
  if (!out->version.valid) out->version = ParseVersion(out->name);
  if (const Json* assets = root.Find("assets"); assets && assets->type == Json::Type::kArray) {
    for (const Json& a : assets->array) {
      if (a.type != Json::Type::kObject) continue;
      Asset asset;
      asset.name = a.Str("name");
      asset.url = a.Str("browser_download_url");
      if (const Json* size = a.Find("size"); size && size->type == Json::Type::kNumber && size->number > 0 &&
                                             size->number < 1.0e15)
        asset.size = uint64_t(size->number);
      if (!ParseSha256Digest(a.Str("digest"), &asset.sha256)) asset.sha256.clear();
      out->assets.push_back(std::move(asset));
    }
  }
  return true;
}

const Asset* FindAsset(const Release& release, std::string_view name) {
  for (const Asset& a : release.assets)
    if (a.name == name) return &a;
  return nullptr;
}

const char* VerdictText(Verdict v) {
  switch (v) {
    case Verdict::kOffer: return "a newer release is available";
    case Verdict::kUpToDate: return "already up to date";
    case Verdict::kSkipped: return "the player skipped this version";
    case Verdict::kNotFinal: return "the release is a draft or a prerelease";
    case Verdict::kNoVersion: return "the release's tag has no version number";
    case Verdict::kNoAsset: return "the release has no NRO asset of the expected name";
    case Verdict::kBadAsset: return "the NRO asset's URL or size is not usable";
    case Verdict::kNoHash: return "the NRO asset has no SHA-256 digest";
  }
  return "?";
}

Verdict Evaluate(const Release& release, const Version& current, std::string_view asset_name,
                 std::string_view skipped_tag, Offer* offer) {
  if (release.draft || release.prerelease) return Verdict::kNotFinal;
  if (!release.version.valid) return Verdict::kNoVersion;
  if (current.valid && Compare(release.version, current) <= 0) return Verdict::kUpToDate;
  if (!skipped_tag.empty() && release.tag == skipped_tag) return Verdict::kSkipped;
  const Asset* asset = FindAsset(release, asset_name);
  if (!asset) return Verdict::kNoAsset;
  Url url;
  if (!ParseHttpsUrl(asset->url, &url) || asset->size == 0 || asset->size > kMaxAssetBytes) return Verdict::kBadAsset;
  if (asset->sha256.size() != 64) return Verdict::kNoHash;
  if (offer) {
    offer->release = release;
    offer->asset = *asset;
  }
  return Verdict::kOffer;
}

// ---- The skipped version --------------------------------------------------------------------------------------------
std::string ParseSkipFile(std::string_view text) {
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.substr(0, 5) != "skip=") continue;
    line.remove_prefix(5);
    if (line.empty() || line.size() > 200) return {};
    for (char c : line)
      if (uint8_t(c) < 0x20 || c == 0x7F) return {};
    return std::string(line);
  }
  return {};
}
std::string FormatSkipFile(std::string_view tag) {
  for (char c : tag)
    if (uint8_t(c) < 0x20 || c == 0x7F) return {};
  if (tag.empty() || tag.size() > 200) return {};
  return "skip=" + std::string(tag) + "\n";
}

// ---- URLs and paths -------------------------------------------------------------------------------------------------
bool ParseHttpsUrl(std::string_view text, Url* out) {
  constexpr std::string_view kScheme = "https://";
  if (text.size() <= kScheme.size()) return false;
  for (size_t k = 0; k < kScheme.size(); ++k)
    if (std::tolower(uint8_t(text[k])) != kScheme[k]) return false;
  std::string_view rest = text.substr(kScheme.size());
  const size_t slash = rest.find_first_of("/?#");
  std::string_view authority = rest.substr(0, slash);
  if (authority.empty() || authority.find('@') != std::string_view::npos) return false;
  Url u;
  if (const size_t colon = authority.rfind(':'); colon != std::string_view::npos) {
    uint32_t port = 0;
    size_t k = colon + 1;
    if (k == authority.size()) return false;
    for (; k < authority.size(); ++k) {
      if (!Digit(authority[k])) return false;
      port = port * 10 + uint32_t(authority[k] - '0');
      if (port > 65535) return false;
    }
    if (port == 0) return false;
    u.port = uint16_t(port);
    authority = authority.substr(0, colon);
  }
  if (authority.empty()) return false;
  for (char c : authority)
    if (!(std::isalnum(uint8_t(c)) || c == '-' || c == '.')) return false;
  u.host.assign(authority);
  for (char& c : u.host) c = char(std::tolower(uint8_t(c)));
  std::string_view path = slash == std::string_view::npos ? std::string_view("/") : rest.substr(slash);
  if (const size_t hash = path.find('#'); hash != std::string_view::npos) path = path.substr(0, hash);
  u.path = path.empty() || path[0] != '/' ? "/" + std::string(path) : std::string(path);
  for (char c : u.path)
    if (uint8_t(c) <= 0x20 || c == 0x7F) return false;  // no spaces or control bytes in the request line
  if (out) *out = std::move(u);
  return true;
}

bool ValidRepository(std::string_view repo) {
  const size_t slash = repo.find('/');
  if (slash == std::string_view::npos || slash == 0 || slash + 1 >= repo.size() ||
      repo.find('/', slash + 1) != std::string_view::npos || repo.size() > 140)
    return false;
  for (char c : repo)
    if (!(std::isalnum(uint8_t(c)) || c == '-' || c == '_' || c == '.' || c == '/')) return false;
  return repo.substr(slash + 1) != "." && repo.substr(slash + 1) != "..";
}

std::string LatestReleasePath(std::string_view repo) { return "/repos/" + std::string(repo) + "/releases/latest"; }

bool SupportedNroPath(std::string_view path) {
  constexpr std::string_view kSd = "sdmc:/";
  if (path.size() <= kSd.size() + 4) return false;
  for (size_t k = 0; k < kSd.size(); ++k)
    if (std::tolower(uint8_t(path[k])) != kSd[k]) return false;
  std::string ext(path.substr(path.size() - 4));
  for (char& c : ext) c = char(std::tolower(uint8_t(c)));
  if (ext != ".nro") return false;
  if (path.find("/../") != std::string_view::npos || path.find("/./") != std::string_view::npos ||
      path.find('\\') != std::string_view::npos)
    return false;
  const size_t name = path.rfind('/');
  return name != std::string_view::npos && name + 1 < path.size() - 4;  // a name before ".nro"
}

InstallPaths PathsFor(std::string_view nro) {
  InstallPaths p;
  p.nro.assign(nro);
  p.download = p.nro + ".download";
  p.backup = p.nro + ".bak";
  p.old = p.nro + ".old";
  const size_t slash = p.nro.rfind('/');
  p.skip = (slash == std::string::npos ? std::string() : p.nro.substr(0, slash + 1)) + "updater_skip.txt";
  return p;
}

// ---- SHA-256 (FIPS 180-4) -------------------------------------------------------------------------------------------
namespace {
constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
}  // namespace

Sha256::Sha256()
    : h_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19} {}

void Sha256::Block(const uint8_t* p) {
  uint32_t w[64];
  for (int k = 0; k < 16; ++k)
    w[k] = uint32_t(p[4 * k]) << 24 | uint32_t(p[4 * k + 1]) << 16 | uint32_t(p[4 * k + 2]) << 8 | p[4 * k + 3];
  for (int k = 16; k < 64; ++k) {
    const uint32_t s0 = Rotr(w[k - 15], 7) ^ Rotr(w[k - 15], 18) ^ (w[k - 15] >> 3);
    const uint32_t s1 = Rotr(w[k - 2], 17) ^ Rotr(w[k - 2], 19) ^ (w[k - 2] >> 10);
    w[k] = w[k - 16] + s0 + w[k - 7] + s1;
  }
  uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
  for (int k = 0; k < 64; ++k) {
    const uint32_t t1 = h + (Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25)) + ((e & f) ^ (~e & g)) + kK[k] + w[k];
    const uint32_t t2 = (Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e, h_[5] += f, h_[6] += g, h_[7] += h;
}

void Sha256::Add(const void* data, size_t size) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  total_ += size;
  while (size) {
    if (used_ == 0 && size >= 64) {
      Block(p);
      p += 64;
      size -= 64;
      continue;
    }
    const size_t take = std::min(size, 64 - used_);
    std::memcpy(buf_ + used_, p, take);
    used_ += take;
    p += take;
    size -= take;
    if (used_ == 64) {
      Block(buf_);
      used_ = 0;
    }
  }
}

std::string Sha256::HexDigest() {
  const uint64_t bits = total_ * 8;
  const uint8_t pad = 0x80;
  Add(&pad, 1);
  const uint8_t zero = 0;
  while (used_ != 56) Add(&zero, 1);
  uint8_t len[8];
  for (int k = 0; k < 8; ++k) len[k] = uint8_t(bits >> (56 - 8 * k));
  Add(len, 8);
  static const char kHex[] = "0123456789abcdef";
  std::string out;
  for (uint32_t v : h_)
    for (int s = 28; s >= 0; s -= 4) out += kHex[(v >> s) & 0xF];
  return out;
}

// ---- HTTP/1.1 response reader ---------------------------------------------------------------------------------------
bool HttpResponse::Fail(std::string why) {
  if (error_.empty()) error_ = std::move(why);
  state_ = State::kFailed;
  return false;
}

std::string HttpResponse::Header(std::string_view lower_name) const {
  auto it = headers_.find(std::string(lower_name));
  return it == headers_.end() ? std::string() : it->second;
}

bool HttpResponse::Deliver(const uint8_t* data, size_t size) {
  if (size && sink_ && !sink_(data, size)) return Fail("the transfer was stopped");
  return true;
}

bool HttpResponse::ParseHeaders() {
  // head_ holds everything up to and including the blank line.
  size_t at = head_.find("\r\n");
  const std::string status_line = head_.substr(0, at);
  if (status_line.size() < 12 || status_line.compare(0, 7, "HTTP/1.") != 0 || status_line[8] != ' ' ||
      !Digit(status_line[9]) || !Digit(status_line[10]) || !Digit(status_line[11]))
    return Fail("bad status line");
  status_ = (status_line[9] - '0') * 100 + (status_line[10] - '0') * 10 + (status_line[11] - '0');
  at += 2;
  while (at < head_.size()) {
    const size_t end = head_.find("\r\n", at);
    if (end == std::string::npos || end == at) break;
    const std::string line = head_.substr(at, end - at);
    at = end + 2;
    const size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0) return Fail("bad header line");
    std::string name = line.substr(0, colon);
    for (char& c : name) c = char(std::tolower(uint8_t(c)));
    size_t v0 = colon + 1, v1 = line.size();
    while (v0 < v1 && (line[v0] == ' ' || line[v0] == '\t')) ++v0;
    while (v1 > v0 && (line[v1 - 1] == ' ' || line[v1 - 1] == '\t')) --v1;
    std::string value = line.substr(v0, v1 - v0);
    if (name == "content-length" && headers_.count(name) && headers_[name] != value)
      return Fail("conflicting Content-Length");
    headers_[name] = value;
  }
  std::string te = Header("transfer-encoding");
  for (char& c : te) c = char(std::tolower(uint8_t(c)));
  chunked_ = te.find("chunked") != std::string::npos;
  if (!te.empty() && !chunked_) return Fail("unsupported Transfer-Encoding");
  if (const std::string cl = Header("content-length"); !cl.empty() && !chunked_) {
    uint64_t v = 0;
    for (char c : cl) {
      if (!Digit(c)) return Fail("bad Content-Length");
      v = v * 10 + uint64_t(c - '0');
      if (v > (1ull << 40)) return Fail("bad Content-Length");
    }
    content_length_ = int64_t(v);
    remaining_ = v;
  }
  head_.clear();
  const bool no_body = status_ == 204 || status_ == 304 || (status_ >= 100 && status_ < 200);
  if (no_body || (!chunked_ && content_length_ == 0)) state_ = State::kDone;
  else state_ = chunked_ ? State::kChunkSize : State::kBody;
  return true;
}

bool HttpResponse::Feed(const uint8_t* data, size_t size) {
  size_t i = 0;
  while (i < size) {
    switch (state_) {
      case State::kFailed: return false;
      case State::kDone: return true;  // anything after the body is ignored (Connection: close)
      case State::kHeaders: {
        head_ += char(data[i++]);
        if (head_.size() > 64 * 1024) return Fail("headers too large");
        if (head_.size() >= 4 && head_.compare(head_.size() - 4, 4, "\r\n\r\n") == 0 && !ParseHeaders()) return false;
        break;
      }
      case State::kBody: {
        size_t take = size - i;
        if (content_length_ >= 0) take = size_t(std::min<uint64_t>(take, remaining_));
        if (!Deliver(data + i, take)) return false;
        i += take;
        if (content_length_ >= 0) {
          remaining_ -= take;
          if (remaining_ == 0) state_ = State::kDone;
        }
        break;
      }
      case State::kChunkSize:
      case State::kTrailer: {
        head_ += char(data[i++]);
        if (head_.size() > 4096) return Fail("chunk line too long");
        if (head_.size() < 2 || head_.compare(head_.size() - 2, 2, "\r\n") != 0) break;
        const std::string line = head_.substr(0, head_.size() - 2);
        head_.clear();
        if (state_ == State::kTrailer) {
          if (line.empty()) state_ = State::kDone;
          break;
        }
        uint64_t v = 0;
        size_t k = 0;
        for (; k < line.size(); ++k) {
          const char c = char(std::tolower(uint8_t(line[k])));
          if (Digit(c)) v = v * 16 + uint64_t(c - '0');
          else if (c >= 'a' && c <= 'f') v = v * 16 + uint64_t(c - 'a' + 10);
          else break;
          if (v > (1ull << 40)) return Fail("chunk too large");
        }
        if (k == 0 || (k < line.size() && line[k] != ';' && line[k] != ' ')) return Fail("bad chunk size");
        if (v == 0) state_ = State::kTrailer;
        else {
          remaining_ = v;
          state_ = State::kChunkData;
        }
        break;
      }
      case State::kChunkData: {
        const size_t take = size_t(std::min<uint64_t>(size - i, remaining_));
        if (!Deliver(data + i, take)) return false;
        i += take;
        remaining_ -= take;
        if (remaining_ == 0) state_ = State::kChunkDataEnd;
        break;
      }
      case State::kChunkDataEnd: {
        head_ += char(data[i++]);
        if (head_.size() == 2) {
          if (head_ != "\r\n") return Fail("chunk not followed by CRLF");
          head_.clear();
          state_ = State::kChunkSize;
        }
        break;
      }
    }
  }
  return state_ != State::kFailed;
}

bool HttpResponse::Finish() {
  if (state_ == State::kBody && content_length_ < 0 && !chunked_) state_ = State::kDone;  // body up to the close
  if (state_ == State::kDone) return true;
  if (state_ != State::kFailed) Fail(state_ == State::kHeaders ? "the connection closed before the headers"
                                                               : "the connection closed before the body's end");
  return false;
}

// ---- The swap -------------------------------------------------------------------------------------------------------
bool InstallDownload(FileOps& ops, const InstallPaths& paths, bool keep_backup, std::string* error, std::string* note) {
  auto fail = [&](const std::string& why) {
    ops.Remove(paths.download);
    if (error) *error = why;
    return false;
  };
  if (!ops.Exists(paths.download)) return fail("the download is missing");
  if (ops.Exists(paths.old) && !ops.Remove(paths.old)) return fail("a stale " + paths.old + " could not be removed");
  if (!ops.Rename(paths.nro, paths.old)) return fail("the running NRO could not be moved aside");
  if (!ops.Rename(paths.download, paths.nro)) {
    // The rollback: the previous NRO back in its place.
    if (!ops.Rename(paths.old, paths.nro)) {
      if (error)
        *error = "the new NRO could not be put in place and the previous one could not be restored: it is " + paths.old;
      return false;
    }
    return fail("the new NRO could not be put in place; the previous one was restored");
  }
  if (keep_backup) {
    if (ops.Exists(paths.backup) && !ops.Remove(paths.backup)) {
      if (note) *note = "the previous NRO is kept as " + paths.old + " (an older backup could not be removed)";
      return true;
    }
    if (!ops.Rename(paths.old, paths.backup)) {
      if (note) *note = "the previous NRO is kept as " + paths.old;
      return true;
    }
    if (note) *note = "the previous NRO is kept as " + paths.backup;
  } else if (!ops.Remove(paths.old)) {
    if (note) *note = "the previous NRO could not be removed: " + paths.old;
  }
  return true;
}

}  // namespace burnout::updater
