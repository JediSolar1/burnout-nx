// Burnout Clips' store: see locker.h.
#include "locker.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "ealobby_shim.h"

namespace ealobby {
namespace {

using Params = std::map<std::string, std::string>;
const BnxHost* H() { return g_bnx_host; }

int Hex(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
bool Alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::string UrlDecode(const std::string& text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '+') {
      out += ' ';
    } else if (text[i] == '%' && i + 2 < text.size() && Hex(text[i + 1]) >= 0 && Hex(text[i + 2]) >= 0) {
      out += char(Hex(text[i + 1]) * 16 + Hex(text[i + 2]));
      i += 2;
    } else {
      out += text[i];
    }
  }
  return out;
}

Params ParseQuery(const std::string& query) {
  Params params;
  size_t start = 0;
  while (start <= query.size()) {
    size_t end = query.find('&', start);
    if (end == std::string::npos) end = query.size();
    const std::string pair = query.substr(start, end - start);
    const size_t eq = pair.find('=');
    if (!pair.empty())
      params[UrlDecode(pair.substr(0, eq))] = eq == std::string::npos ? std::string() : UrlDecode(pair.substr(eq + 1));
    start = end + 1;
  }
  return params;
}

std::string XmlEscape(const std::string& text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

// A name safe to keep as a file: what a persona or a clip may not hold is dropped.
std::string Safe(const std::string& name) {
  std::string out;
  for (const char c : name)
    if (Alnum(c) || c == '_' || c == '-' || c == '.' || c == ' ') out += c;
  while (!out.empty() && (out.front() == '.' || out.front() == ' ')) out.erase(out.begin());
  out = out.substr(0, 64);
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();  // (the card's file system drops them)
  return out;
}
// One line of a .meta file, and a listing's attribute: no line breaks, and not without end.
std::string Line(const std::string& text) {
  std::string out;
  for (const char c : text)
    if (uint8_t(c) >= 32 && out.size() < 256) out += c;
  return out;
}

std::vector<uint8_t> Response(int status, const std::string& type, const void* body, size_t size) {
  const char* reason = status == 200 ? "OK" : "Bad Request";
  const std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\nContent-Type: " + type +
                           "\r\nContent-Length: " + std::to_string(size) + "\r\nConnection: close\r\n\r\n";
  std::vector<uint8_t> out(head.begin(), head.end());
  const auto* bytes = static_cast<const uint8_t*>(body);
  out.insert(out.end(), bytes, bytes + size);
  return out;
}
std::vector<uint8_t> Xml(const std::string& body) { return Response(200, "text/xml", body.data(), body.size()); }
// A failed request: LOCKER with an error attribute that is not 0 (what the game reads), the reason for the log.
std::vector<uint8_t> Error(const std::string& code) { return Xml("<LOCKER error=\"1\" reason=\"" + XmlEscape(code) + "\"/>\n"); }

// "2026.12.29-9:05:07", from seconds since 1970 (the C library's calendar needs thread data a plugin has not).
std::string Date(uint64_t t) {
  const uint64_t s = t % 86400;
  int64_t z = int64_t(t / 86400) + 719468;
  const int64_t era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const int64_t day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9, year = yoe + era * 400 + (month <= 2);
  const auto two = [](uint64_t v) { return std::string(v < 10 ? "0" : "") + std::to_string(v); };
  return std::to_string(year) + "." + std::to_string(month) + "." + std::to_string(day) + "-" + std::to_string(s / 3600) + ":" +
         two(s / 60 % 60) + ":" + two(s % 60);
}

// The end of the headers and the body's length, looked for in the first 16 KB only (a clip is megabytes).
bool Headers(const std::vector<uint8_t>& request, size_t* end, uint64_t* length) {
  std::string head(request.begin(), request.begin() + std::ptrdiff_t(std::min<size_t>(request.size(), 16384)));
  *end = head.find("\r\n\r\n");
  *length = 0;
  if (*end == std::string::npos) return false;
  head.resize(*end);
  for (char& c : head)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  if (const size_t at = head.find("content-length:"); at != std::string::npos) *length = ShimStrtoul(head.c_str() + at + 15, nullptr, 10);
  return true;
}

constexpr char kBody[] = "b4replaybody";

}  // namespace

Locker::Locker(std::string root, std::function<std::string(const std::string&)> persona_for_key,
               std::function<void(const std::string&)> log)
    : root_(std::move(root)), persona_for_key_(std::move(persona_for_key)), log_(std::move(log)) {
  Load();
}

void Locker::Load() {
  struct Found {
    std::string path;
    uint64_t size;
  };
  std::vector<Found> found;
  H()->dir_list(H(), root_.c_str(), 1, [](void* user, const char* path, uint64_t size, uint32_t dir) {
    if (!dir) static_cast<std::vector<Found>*>(user)->push_back({path, size});
  }, &found);
  for (Found& f : found) {
    for (char& c : f.path)
      if (c == '\\') c = '/';
    if (f.path.size() > 5 && f.path.compare(f.path.size() - 5, 5, ".meta") == 0) continue;
    const size_t slash = f.path.rfind('/'), wave = f.path.rfind('~');
    const size_t before = slash == std::string::npos || !slash ? std::string::npos : f.path.rfind('/', slash - 1);
    if (before == std::string::npos || wave == std::string::npos || wave < slash) continue;  // (not one of these files)
    File file;
    file.pers = f.path.substr(before + 1, slash - before - 1);
    file.name = f.path.substr(slash + 1, wave - slash - 1);
    file.type = f.path.substr(wave + 1);
    file.size = f.size;
    if (file.type.size() > 4 && file.type.compare(file.type.size() - 4, 4, ".new") == 0) continue;  // a write that was cut off
    void* data = nullptr;
    size_t size = 0;
    if (H()->file_read(H(), (PathOf(file) + ".meta").c_str(), &data, &size)) {
      const std::string text(static_cast<const char*>(data), size);
      H()->free(H(), data);
      size_t at = 0;
      while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "game") file.game = value;
        else if (key == "attr") file.attr = value;
        else if (key == "desc") file.desc = value;
        else if (key == "locs") file.locs = value;
        else if (key == "date") file.date = value;
        else if (key == "downloads") file.downloads = ShimStrtoul(value.c_str(), nullptr, 10);
      }
    }
    files_.push_back(std::move(file));
  }
}

bool Locker::WriteMeta(const File& f) const {
  const std::string text = "game=" + f.game + "\nattr=" + f.attr + "\ndesc=" + f.desc + "\nlocs=" + f.locs + "\ndate=" + f.date +
                           "\ndownloads=" + std::to_string(f.downloads) + "\n";
  return H()->file_write(H(), (PathOf(f) + ".meta").c_str(), text.data(), text.size()) != 0;
}

Locker::File* Locker::Find(const std::string& pers, const std::string& name, const std::string& type) {
  for (File& f : files_)
    if (f.pers == pers && f.name == name && (type.empty() || f.type == type)) return &f;
  return nullptr;
}

uint64_t Locker::Bytes() const {
  uint64_t all = 0;
  for (const File& f : files_) all += f.size;
  return all;
}

std::string Locker::List(const std::string& pers) const {
  std::string rows;
  uint64_t bytes = 0;
  uint32_t count = 0;
  for (const File& f : files_) {
    if (f.pers != pers) continue;
    bytes += f.size;
    ++count;
    rows += "<FILE name=\"" + XmlEscape(f.name) + "\" size=\"" + std::to_string(f.size) + "\" type=\"" + XmlEscape(f.type) +
            "\" game=\"" + XmlEscape(f.game) + "\" attr=\"" + XmlEscape(f.attr) + "\" desc=\"" + XmlEscape(f.desc) +
            "\" date=\"" + XmlEscape(f.date) + "\" pers=\"" + XmlEscape(pers) + "\" locs=\"" + XmlEscape(f.locs) + "\"/>\n";
  }
  return "<LOCKER error=\"0\" pers=\"" + XmlEscape(pers) + "\" maxBytes=\"" + std::to_string(kMaxPlayerBytes) + "\" numBytes=\"" +
         std::to_string(bytes) + "\" maxFiles=\"" + std::to_string(kMaxClips * 2) + "\" numFiles=\"" + std::to_string(count) +
         "\">\n" + rows + "</LOCKER>\n";
}

// `f` is what would be stored; the file it replaces (old_size) still counts until then.
const char* Locker::Full(const File& f, uint64_t old_size, bool new_file) const {
  std::vector<std::string> names;
  uint64_t mine = 0;
  for (const File& have : files_) {
    if (have.pers != f.pers) continue;
    mine += have.size;
    if (std::find(names.begin(), names.end(), have.name) == names.end()) names.push_back(have.name);
  }
  const bool new_clip = std::find(names.begin(), names.end(), f.name) == names.end();
  if (new_clip && names.size() >= kMaxClips) return "64 clips are stored";
  const uint64_t more = f.size + (new_clip ? kSecondHalf : 0);
  if (mine - old_size + more > kMaxPlayerBytes) return "the player's 64 MB are used";
  if (Bytes() - old_size + more > kMaxBytes) return "the server's 256 MB are used";
  if (H()->disk_free(H()) < kKeepFree + more) return "less than 500 MB would stay free on the card";  // (0: not known)
  if (new_file && List(f.pers).size() + 200 + 6 * (f.name.size() + f.game.size() + f.attr.size() + f.desc.size() + f.locs.size()) > kMaxListing)
    return "the list of clips would be too long for the game";
  return nullptr;
}

bool Locker::Complete(const std::vector<uint8_t>& request) {
  size_t end = 0;
  uint64_t length = 0;
  if (!Headers(request, &end, &length)) return request.size() >= 16384;  // (no request of the game's: answered with an error)
  return length > kMaxRequest || request.size() >= end + 4 + length;
}

std::vector<uint8_t> Locker::Handle(const std::vector<uint8_t>& request) {
  size_t head_end = 0;
  uint64_t length = 0;
  if (!Headers(request, &head_end, &length)) return Response(400, "text/plain", "", 0);
  if (length > kMaxRequest) return Error("TOOBIG");
  const std::string head(request.begin(), request.begin() + std::ptrdiff_t(head_end));
  const uint8_t* const body = request.data() + head_end + 4;
  const size_t body_size = size_t(length);  // (Complete waited for it)
  const std::string line = head.substr(0, head.find("\r\n"));
  const size_t sp1 = line.find(' ');  // "GET /path?query HTTP/1.1"
  const size_t sp2 = sp1 == std::string::npos ? sp1 : line.find(' ', sp1 + 1);
  if (sp2 == std::string::npos) return Response(400, "text/plain", "", 0);
  const std::string method = line.substr(0, sp1), target = line.substr(sp1 + 1, sp2 - sp1 - 1);
  const size_t q = target.find('?');
  Params params = ParseQuery(q == std::string::npos ? std::string() : target.substr(q + 1));
  if (method == "POST" && !params.count("cmd") && body_size < 16384)  // the fields may come in the body as a form
    for (auto& [key, value] : ParseQuery(std::string(reinterpret_cast<const char*>(body), body_size))) params.emplace(key, value);
  const std::string cmd = params["cmd"];
  const std::string self = Safe(persona_for_key_(params["lkey"]));
  const std::string pers = params["pers"].empty() ? self : Safe(params["pers"]);
  log_("locker: " + method + " cmd=" + Line(cmd) + " pers=" + pers + " name=" + Safe(params["name"]) + " type=" + Safe(params["type"]) +
       " (" + std::to_string(body_size) + " bytes)" + (self.empty() ? " - unknown lkey" : ""));
  if (pers.empty()) return Error("NOAUTH");
  if (cmd == "dir") return Xml(List(pers));
  const std::string name = Safe(params["name"]);
  if (name.empty()) return Error("BADNAME");
  const std::string type = Safe(params["type"]);
  File* const have = Find(pers, name, cmd == "put" ? (type.empty() ? std::string("-") : type) : type);
  if (cmd == "get") {
    void* data = nullptr;
    size_t size = 0;
    if (!have || !H()->file_read(H(), PathOf(*have).c_str(), &data, &size)) return Error("NOFILE");
    std::vector<uint8_t> out = Response(200, "application/octet-stream", data, size);
    H()->free(H(), data);
    if (pers != self && have->type == kBody) {  // fetched by someone else: counts towards the top 20
      ++have->downloads;
      WriteMeta(*have);
    }
    return out;
  }
  if (pers != self) return Error("NOAUTH");  // writing: only to one's own locker
  if (cmd == "del") {
    if (have) {
      const std::string path = PathOf(*have);
      if (!H()->file_remove(H(), path.c_str())) return Error("WRITE");
      H()->file_remove(H(), (path + ".meta").c_str());
      files_.erase(files_.begin() + (have - files_.data()));
    }
    return Xml(List(pers));
  }
  if (cmd == "put") {
    if (type.empty()) return Error("BADNAME");
    if (have && params["over"] != "1" && params["over"] != "true") return Error("EXISTS");
    File f;
    f.pers = pers, f.name = name, f.type = type;
    f.game = Line(params["game"]), f.attr = Line(params["attr"]), f.desc = Line(params["desc"]), f.locs = Line(params["locs"]);
    f.date = Date(H()->unix_time(H()));
    f.size = body_size;
    if (have) f.downloads = have->downloads;
    if (const char* why = Full(f, have ? have->size : 0, !have)) {
      log_("locker: refused, nothing changed: " + std::string(why));
      return Error("FULL");
    }
    if (!H()->file_write(H(), PathOf(f).c_str(), body, body_size)) return Error("WRITE");  // (beside, then renamed over)
    WriteMeta(f);
    if (have) *have = f;
    else files_.push_back(f);
    return Xml(List(pers));
  }
  return Error("BADCMD");
}

std::vector<Locker::Clip> Locker::Clips() const {
  std::vector<Clip> clips;
  for (const File& f : files_)
    if (f.type == kBody) clips.push_back({f.pers, f.name, f.downloads});
  std::stable_sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.downloads > b.downloads; });
  return clips;
}

}  // namespace ealobby
