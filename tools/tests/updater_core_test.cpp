// burnout-nx (the in-game updater): app/src/updater/updater_core.cpp, the portable half.
//  - Versions: tags with prefixes, two- and three-part numbers, comparisons, rejects.
//  - GitHub's releases/latest answer: the fields, the asset of the exact name, digests good and bad.
//  - Evaluate: offer, up to date, skipped (only that tag; a later one is offered), prerelease, missing hash ...
//  - The skip file, https URLs, the NRO path rule, SHA-256 against known vectors.
//  - The HTTP reader: Content-Length, chunked (split anywhere), up to close, malformed.
//  - The swap: success with and without the backup, the rollback when the new NRO cannot be put in place.
//
// Build: clang++ -std=c++20 -O2 -I app/src/updater tools/tests/updater_core_test.cpp app/src/updater/updater_core.cpp
//        -o updater_core_test && ./updater_core_test   (exit 0: all pass)
#include "updater_core.h"

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

using namespace burnout::updater;

namespace {
int failures = 0;
int checks = 0;
void Check(bool ok, const char* what) {
  ++checks;
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}
Version V(uint32_t a, uint32_t b, uint32_t c) { return Version{a, b, c, true}; }
bool Same(const Version& a, const Version& b) { return a.valid == b.valid && (!a.valid || Compare(a, b) == 0); }

const char* kHashA = "d297578ba4260d6a47e14778b82e4bf0f1e6bb4e542ed0e266082e4097085495";

std::string ReleaseJson(const std::string& tag, bool prerelease, const std::string& asset_name,
                        const std::string& digest, const std::string& url = "",
                        const std::string& size = "51997275") {
  const std::string u = url.empty() ? "https://github.com/JediSolar1/burnout-nx/releases/download/" + tag + "/" + asset_name
                                    : url;
  return R"({"url":"https://api.github.com/repos/JediSolar1/burnout-nx/releases/1","tag_name":")" + tag +
         R"(","name":"Burnout NX )" + tag + R"(","draft":false,"prerelease":)" + (prerelease ? "true" : "false") +
         R"(,"author":{"login":"x","id":1},"assets":[{"name":"README.txt","size":10,"digest":"sha256:)" +
         std::string(kHashA) + R"(","browser_download_url":"https://github.com/a/b/c"},{"name":")" + asset_name +
         R"(","size":)" + size + R"(,"digest":)" + (digest.empty() ? "null" : "\"" + digest + "\"") +
         R"(,"browser_download_url":")" + u + R"("}],"body":"Fixes \"quoted\" things\nand é 😀"})";
}

struct FakeFs : FileOps {
  std::set<std::string> files;
  std::set<std::string> fail_rename_to;
  std::set<std::string> fail_remove;
  bool Exists(const std::string& p) override { return files.count(p) != 0; }
  bool Rename(const std::string& a, const std::string& b) override {
    if (!files.count(a) || files.count(b) || fail_rename_to.count(b)) return false;
    files.erase(a);
    files.insert(b);
    return true;
  }
  bool Remove(const std::string& p) override {
    if (fail_remove.count(p)) return false;
    return files.erase(p) != 0;
  }
};

std::string Feed(const std::string& raw, size_t step, bool* ok, int* status, bool* complete) {
  std::string body;
  HttpResponse r([&](const uint8_t* d, size_t n) {
    body.append(reinterpret_cast<const char*>(d), n);
    return true;
  });
  *ok = true;
  for (size_t i = 0; i < raw.size() && *ok; i += step)
    *ok = r.Feed(reinterpret_cast<const uint8_t*>(raw.data()) + i, std::min(step, raw.size() - i));
  *complete = *ok && r.Finish();
  *status = r.status();
  return body;
}
}  // namespace

int main() {
  // ---- Versions ----
  Check(Same(ParseVersion("0.5.11"), V(0, 5, 11)), "plain version");
  Check(Same(ParseVersion("v0.5.11"), V(0, 5, 11)), "v prefix");
  Check(Same(ParseVersion("beta-0.5.12"), V(0, 5, 12)), "beta- prefix");
  Check(Same(ParseVersion("release-candidate-0.6.0"), V(0, 6, 0)), "release-candidate- prefix");
  Check(Same(ParseVersion("pre-release-0.3.2"), V(0, 3, 2)), "pre-release- prefix");
  Check(Same(ParseVersion("v1.2"), V(1, 2, 0)), "two parts");
  Check(Same(ParseVersion("1.0.0-rc1"), V(1, 0, 0)), "suffix after the number");
  Check(!ParseVersion("pre-releases").valid, "no number");
  Check(!ParseVersion("").valid, "empty");
  Check(!ParseVersion("v1").valid, "one part");
  Check(!ParseVersion("1.2.3.4").valid, "four parts");
  Check(!ParseVersion("v100000.0.0").valid, "a part too large");
  Check(Compare(V(0, 5, 11), V(0, 5, 2)) > 0, "11 > 2 numerically");
  Check(Compare(V(0, 10, 0), V(0, 9, 99)) > 0, "minor beats patch");
  Check(Compare(V(1, 0, 0), V(0, 99, 99)) > 0, "major beats minor");
  Check(Compare(V(0, 5, 11), V(0, 5, 11)) == 0, "equal");
  Check(ToString(V(0, 5, 11)) == "0.5.11", "ToString");
  Check(ToString(Version{}) == "?", "ToString invalid");
  const Version pr = ParseVersion("PR-0.2.0");
  Check(pr.valid && ToString(pr) == "PR-0.2.0", "test version");
  Check(Compare(V(0, 1, 1), pr) < 0, "a test version is not offered the last release");
  Check(Compare(V(0, 2, 0), pr) > 0, "a test version is offered its own release");

  // ---- JSON ----
  {
    Json j;
    std::string err;
    Check(ParseJson(R"({"a":[1,2.5e3,-0,true,false,null],"b":{"c":"é"}})", &j, &err), "json ok");
    Check(j.Find("a") && j.Find("a")->array.size() == 6, "json array");
    Check(j.Find("b") && j.Find("b")->Str("c") == "\xC3\xA9", "json \\u escape");
    Check(!ParseJson(R"({"a":1,})", &j, &err), "json trailing comma");
    Check(!ParseJson(R"({"a":1} x)", &j, &err), "json trailing data");
    Check(!ParseJson(R"({"a":"x)", &j, &err), "json unterminated");
    Check(!ParseJson(std::string(100, '[') + std::string(100, ']'), &j, &err), "json too deep");
    Check(!ParseJson(R"("\ud800")", &j, &err), "json lone surrogate");
    Check(!ParseJson("{\"a\":\"\x01\"}", &j, &err), "json control char");
    Check(!ParseJson("", &j, &err), "json empty");
  }

  // ---- The release ----
  const Version current = V(0, 5, 11);
  const std::string digest = std::string("sha256:") + kHashA;
  {
    Release r;
    std::string err;
    Check(ParseRelease(ReleaseJson("v0.5.12", false, "burnout-nx.nro", digest), &r, &err), "release parses");
    Check(r.tag == "v0.5.12" && Same(r.version, V(0, 5, 12)) && !r.draft && !r.prerelease, "release fields");
    Check(r.assets.size() == 2, "two assets");
    const Asset* a = FindAsset(r, "burnout-nx.nro");
    Check(a && a->size == 51997275 && a->sha256 == kHashA, "asset fields");
    Check(!FindAsset(r, "Burnout-NX.nro") && !FindAsset(r, "burnout-nx.nro.zip") && !FindAsset(r, "burnout-nx"),
          "asset name matched exactly");
    Offer offer;
    Check(Evaluate(r, current, "burnout-nx.nro", "", &offer) == Verdict::kOffer, "newer: offered");
    Check(offer.asset.name == "burnout-nx.nro" && offer.release.tag == "v0.5.12", "the offer's asset");
    Check(Evaluate(r, V(0, 5, 12), "burnout-nx.nro", "", nullptr) == Verdict::kUpToDate, "same: up to date");
    Check(Evaluate(r, V(0, 6, 0), "burnout-nx.nro", "", nullptr) == Verdict::kUpToDate, "older: up to date");
    Check(Evaluate(r, current, "burnout-nx.nro", "v0.5.12", nullptr) == Verdict::kSkipped, "skipped tag");
    Check(Evaluate(r, current, "burnout-nx.nro", "v0.5.11", nullptr) == Verdict::kOffer,
          "another skipped tag: this one is still offered");
    Check(Evaluate(r, current, "other.nro", "", nullptr) == Verdict::kNoAsset, "no asset of that name");
  }
  {
    Release r;
    std::string err;
    ParseRelease(ReleaseJson("v0.5.13", true, "burnout-nx.nro", digest), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNotFinal, "prerelease refused");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", ""), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNoHash, "null digest");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", "sha256:1234"), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNoHash, "short digest");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", std::string("sha1:") + kHashA), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNoHash, "wrong digest algorithm");
    std::string bad = digest;
    bad[20] = 'g';
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", bad), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNoHash, "non-hex digest");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", digest, "http://github.com/x/y"), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kBadAsset, "http URL refused");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", digest, "", "0"), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kBadAsset, "size 0 refused");
    ParseRelease(ReleaseJson("v0.5.13", false, "burnout-nx.nro", digest, "", "9999999999"), &r, &err);
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kBadAsset, "size too large refused");
    ParseRelease(ReleaseJson("latest", false, "burnout-nx.nro", digest), &r, &err);
    r.name = "no number";
    Check(Evaluate(r, current, "burnout-nx.nro", "", nullptr) == Verdict::kNoVersion, "no version");
    std::string upper = digest;
    for (size_t k = 7; k < upper.size(); ++k) upper[k] = char(std::toupper(uint8_t(upper[k])));
    std::string hex;
    Check(ParseSha256Digest(upper, &hex) && hex == kHashA, "upper-case digest taken in lower case");
    Check(!ParseRelease(R"({"message":"Not Found"})", &r, &err), "404 answer: no tag");
    Check(!ParseRelease("[]", &r, &err), "not an object");
    Check(!ParseRelease("<html>", &r, &err), "not JSON");
    Check(ParseRelease(R"({"tag_name":"v9.0.0","assets":[]})", &r, &err) && r.draft && r.prerelease,
          "missing draft/prerelease: not final");
  }

  // ---- The skip file ----
  Check(ParseSkipFile(FormatSkipFile("v0.5.12")) == "v0.5.12", "skip round trip");
  Check(ParseSkipFile("# note\r\nskip=v1.0.0\r\n") == "v1.0.0", "skip with CRLF and a comment");
  Check(ParseSkipFile("") == "", "skip empty");
  Check(ParseSkipFile("skip=\n") == "", "skip with no tag");
  Check(FormatSkipFile("a\nb").empty(), "skip refuses a newline");

  // ---- URLs, repositories and paths ----
  {
    Url u;
    Check(ParseHttpsUrl("https://api.github.com/repos/a/b/releases/latest", &u) && u.host == "api.github.com" &&
              u.path == "/repos/a/b/releases/latest" && u.port == 443,
          "https url");
    Check(ParseHttpsUrl("HTTPS://Example.COM:8443/x?y=1#frag", &u) && u.host == "example.com" && u.port == 8443 &&
              u.path == "/x?y=1",
          "https url with port, query, fragment");
    Check(ParseHttpsUrl("https://h", &u) && u.path == "/", "https url without path");
    Check(!ParseHttpsUrl("http://github.com/x", &u), "http refused");
    Check(!ParseHttpsUrl("https://user:pw@github.com/x", &u), "user info refused");
    Check(!ParseHttpsUrl("https:///x", &u), "empty host refused");
    Check(!ParseHttpsUrl("https://github.com/a b", &u), "space refused");
    Check(!ParseHttpsUrl("https://github.com:0/", &u), "port 0 refused");
    Check(!ParseHttpsUrl("/relative", &u), "relative refused");
    Check(ValidRepository("JediSolar1/burnout-nx"), "repo ok");
    Check(!ValidRepository("JediSolar1") && !ValidRepository("a/b/c") && !ValidRepository("/b") &&
              !ValidRepository("a/") && !ValidRepository("a/b?x") && !ValidRepository("a/.."),
          "bad repos refused");
    Check(LatestReleasePath("JediSolar1/burnout-nx") == "/repos/JediSolar1/burnout-nx/releases/latest", "api path");
    Check(SupportedNroPath("sdmc:/switch/burnout-nx/burnout-nx.nro"), "sd nro");
    Check(SupportedNroPath("SDMC:/switch/burnout-nx/Burnout-NX.NRO"), "sd nro, case");
    Check(!SupportedNroPath("romfs:/burnout-nx.nro"), "not the sd card");
    Check(!SupportedNroPath(""), "no argv[0] (Ryujinx)");
    Check(!SupportedNroPath("sdmc:/switch/burnout-nx/burnout-nx.elf"), "not an nro");
    Check(!SupportedNroPath("sdmc:/switch/../x.nro"), "dot dot refused");
    Check(!SupportedNroPath("sdmc:/switch/.nro"), "no name");
    const InstallPaths p = PathsFor("sdmc:/switch/burnout-nx/burnout-nx.nro");
    Check(p.download == "sdmc:/switch/burnout-nx/burnout-nx.nro.download" &&
              p.backup == "sdmc:/switch/burnout-nx/burnout-nx.nro.bak" &&
              p.old == "sdmc:/switch/burnout-nx/burnout-nx.nro.old" &&
              p.skip == "sdmc:/switch/burnout-nx/updater_skip.txt",
          "install paths");
  }

  // ---- SHA-256 (FIPS 180-4 vectors) ----
  {
    Sha256 a;
    Check(a.HexDigest() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
    Sha256 b;
    b.Add("abc", 3);
    Check(b.HexDigest() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
    Sha256 c;
    const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    c.Add(two, std::strlen(two));
    Check(c.HexDigest() == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256 two blocks");
    Sha256 d;
    std::string million(1000000, 'a');
    for (size_t k = 0; k < million.size(); k += 777) d.Add(million.data() + k, std::min<size_t>(777, million.size() - k));
    Check(d.HexDigest() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "sha256 a million a's");
  }

  // ---- HTTP ----
  {
    bool ok, complete;
    int status;
    const std::string cl = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 5\r\n\r\nhelloEXTRA";
    for (size_t step : {1, 3, 1000}) {
      Check(Feed(cl, step, &ok, &status, &complete) == "hello" && ok && complete && status == 200, "content-length");
    }
    const std::string chunked =
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\n6;ext=1\r\npedia \r\nE\r\nin \r\n\r\nchunks.\r\n0"
        "\r\nX-Trailer: 1\r\n\r\n";
    for (size_t step : {1, 2, 7, 4096}) {
      Check(Feed(chunked, step, &ok, &status, &complete) == "Wikipedia in \r\n\r\nchunks." && ok && complete,
            "chunked, split anywhere");
    }
    Check(Feed("HTTP/1.1 200 OK\r\n\r\nup to close", 4, &ok, &status, &complete) == "up to close" && complete,
          "body up to the close");
    Feed("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort", 4, &ok, &status, &complete);
    Check(ok && !complete, "short body is incomplete");
    Feed("HTTP/1.1 302 Found\r\nLocation: https://x/y\r\nContent-Length: 0\r\n\r\n", 5, &ok, &status, &complete);
    Check(complete && status == 302, "redirect");
    Feed("HTTP/1.1 403 rate limit exceeded\r\nContent-Length: 2\r\n\r\n{}", 5, &ok, &status, &complete);
    Check(complete && status == 403, "403 read");
    Feed("garbage\r\n\r\n", 5, &ok, &status, &complete);
    Check(!ok, "bad status line");
    Feed("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", 1, &ok, &status, &complete);
    Check(!ok, "bad chunk size");
    Feed("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\n\r\n", 1, &ok, &status, &complete);
    Check(!ok, "unsupported transfer encoding");
    Feed("HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab", 1, &ok, &status, &complete);
    Check(!ok, "conflicting content-length");
    Feed("HTTP/1.1 200 OK\r\nContent", 3, &ok, &status, &complete);
    Check(ok && !complete, "closed in the headers");
    // A sink that stops: the transfer stops.
    HttpResponse stop([](const uint8_t*, size_t) { return false; });
    const std::string body = "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabc";
    Check(!stop.Feed(reinterpret_cast<const uint8_t*>(body.data()), body.size()), "sink stops the transfer");
    HttpResponse hdr(nullptr);
    const std::string h = "HTTP/1.1 302 Found\r\nLOCATION:   https://a/b  \r\n\r\n";
    hdr.Feed(reinterpret_cast<const uint8_t*>(h.data()), h.size());
    Check(hdr.Header("location") == "https://a/b", "header names lower case, values trimmed");
  }

  // ---- The swap ----
  {
    const InstallPaths p = PathsFor("sdmc:/switch/burnout-nx/burnout-nx.nro");
    std::string err, note;
    FakeFs fs;
    fs.files = {p.nro, p.download};
    Check(InstallDownload(fs, p, false, &err, &note) && fs.files == std::set<std::string>{p.nro}, "install, no backup");
    fs.files = {p.nro, p.download, p.backup};
    Check(InstallDownload(fs, p, true, &err, &note) && fs.files == std::set<std::string>{p.nro, p.backup},
          "install with backup replaces the old backup");
    fs.files = {p.nro, p.download, p.old};
    Check(InstallDownload(fs, p, true, &err, &note) && fs.files == std::set<std::string>{p.nro, p.backup},
          "a stale .old from an interrupted run is cleared");
    fs.files = {p.nro, p.download};
    fs.fail_rename_to = {p.nro};  // the new NRO cannot be put in place ... but the rollback is a rename to it too
    Check(!InstallDownload(fs, p, false, &err, &note) && fs.files == std::set<std::string>{p.old, p.download},
          "both renames refused: the previous NRO left as .old, the download kept, both said");
    Check(err.find(p.old) != std::string::npos, "the error names .old");
    // The rollback: a filesystem that refuses the download's rename only.
    struct RefuseDownload : FakeFs {
      std::string download;
      bool Rename(const std::string& a, const std::string& b) override {
        if (a == download) return false;
        return FakeFs::Rename(a, b);
      }
    } fs2;
    fs2.download = p.download;
    fs2.files = {p.nro, p.download};
    Check(!InstallDownload(fs2, p, true, &err, &note) && fs2.files == std::set<std::string>{p.nro},
          "rollback: the previous NRO restored, the download removed");
    FakeFs fs3;
    fs3.files = {p.nro};
    Check(!InstallDownload(fs3, p, false, &err, &note) && fs3.files == std::set<std::string>{p.nro},
          "no download: nothing changes");
    FakeFs fs4;
    fs4.files = {p.nro, p.download};
    fs4.fail_rename_to = {p.old};
    Check(!InstallDownload(fs4, p, false, &err, &note) && fs4.files == std::set<std::string>{p.nro},
          "the NRO cannot be moved aside: nothing changes, the download removed");
    FakeFs fs5;
    fs5.files = {p.nro, p.download};
    fs5.fail_rename_to = {p.backup};
    Check(InstallDownload(fs5, p, true, &err, &note) && fs5.files == std::set<std::string>{p.nro, p.old} &&
              note.find(".old") != std::string::npos,
          "the backup rename fails after the swap: the update stands, .old kept and noted");
  }

  if (failures) {
    std::printf("updater_core: %d of %d checks failed\n", failures, checks);
    return 1;
  }
  std::printf("updater_core: all %d checks pass\n", checks);
  return 0;
}
