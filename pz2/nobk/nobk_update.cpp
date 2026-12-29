// NOBK in-game updates: see nobk_update.h.
// fs::u8path is deprecated in C++20 but still the plain way to make a path from UTF-8 text.
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#include "nobk_update.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include "sdk_compat.h"   // [PZ2] the log
#ifndef REXLOG_WARN
#define REXLOG_WARN REXLOG_INFO
#endif

#pragma comment(lib, "bcrypt.lib")

namespace nobk::update {
namespace {
namespace fs = std::filesystem;

struct FileEntry {
  std::string sha256, path;
  uint64_t size = 0;
};
struct Manifest {
  std::string game, version, base, notes_en, notes_tr;
  std::vector<FileEntry> files;
};

std::mutex g_mutex;
Config g_config;
Status g_status;
Manifest g_latest;                 // the server's newest (verified)
std::vector<FileEntry> g_changes;  // its files that differ from the installed ones
std::string g_latest_text;         // its text, written as nobk_version.txt once applied
std::atomic<bool> g_busy{false};
std::atomic<int> g_notice{0};      // 0 none, 1 pending, 2 shown
std::atomic<int> g_frames{0};

void Set(Phase p, const std::string& error = {}) {
  std::lock_guard lock(g_mutex);
  g_status.phase = p;
  g_status.error = error;
  if (p == Phase::Failed) REXLOG_WARN("[update] failed: {}", error);
}

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string Hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
  return s;
}

bool Unhex(const std::string& h, std::vector<uint8_t>* out) {
  if (h.size() % 2) return false;
  out->clear();
  for (size_t i = 0; i < h.size(); i += 2) {
    auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    const int a = v(h[i]), b = v(h[i + 1]);
    if (a < 0 || b < 0) return false;
    out->push_back(uint8_t(a * 16 + b));
  }
  return true;
}

// ---------------------------------------------------------------- SHA-256 and the signature (Windows CNG)
struct Sha256 {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  Sha256() {
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
      BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0);
  }
  ~Sha256() {
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  }
  void Add(const void* p, size_t n) { if (hash) BCryptHashData(hash, (PUCHAR)p, ULONG(n), 0); }
  std::vector<uint8_t> Done() {
    std::vector<uint8_t> out(32);
    if (!hash || BCryptFinishHash(hash, out.data(), 32, 0) != 0) out.clear();
    return out;
  }
};

std::string FileSha256(const fs::path& p, uint64_t* size) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return {};
  Sha256 h;
  std::vector<char> buf(1 << 20);
  uint64_t total = 0;
  while (f) {
    f.read(buf.data(), std::streamsize(buf.size()));
    const auto n = f.gcount();
    if (n <= 0) break;
    h.Add(buf.data(), size_t(n));
    total += uint64_t(n);
  }
  if (size) *size = total;
  const auto d = h.Done();
  return d.empty() ? std::string() : Hex(d.data(), d.size());
}

// ECDSA P-256 over SHA-256 of `body`; signature r||s (64 bytes, what .NET's ECDsaCng.SignData gives).
bool Verify(const std::string& body, const std::string& sig_hex, const std::string& key_hex) {
  std::vector<uint8_t> key, sig;
  if (!Unhex(key_hex, &key) || key.size() != 64 || !Unhex(sig_hex, &sig) || sig.size() != 64) return false;
  Sha256 h;
  h.Add(body.data(), body.size());
  auto digest = h.Done();
  if (digest.size() != 32) return false;
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0) return false;
  std::vector<uint8_t> blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
  auto* head = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data());
  head->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
  head->cbKey = 32;
  std::memcpy(blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), key.data(), 64);
  BCRYPT_KEY_HANDLE k = nullptr;
  bool ok = BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &k, blob.data(), ULONG(blob.size()), 0) == 0 &&
            BCryptVerifySignature(k, nullptr, digest.data(), 32, sig.data(), 64, 0) == 0;
  if (k) BCryptDestroyKey(k);
  BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

// ---------------------------------------------------------------- HTTPS GET (WinHTTP)
struct H {
  HINTERNET h = nullptr;
  ~H() { if (h) WinHttpCloseHandle(h); }
};

// Calls sink(data, n) for the body; false on any error or a status other than 200 (*http_status: the status, 0 = no answer).
template <typename Sink>
bool Get(const std::wstring& host, const std::wstring& path, Sink&& sink, uint64_t* length = nullptr, DWORD* http_status = nullptr) {
  H session, connection, request;
  session.h = WinHttpOpen(L"NOBK-Update/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session.h)
    session.h = WinHttpOpen(L"NOBK-Update/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session.h) return false;
  WinHttpSetTimeouts(session.h, 10000, 10000, 30000, 60000);
  connection.h = WinHttpConnect(session.h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (!connection.h) return false;
  request.h = WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
  if (!request.h) return false;
  if (!WinHttpSendRequest(request.h, L"Cache-Control: no-cache\r\n", DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.h, nullptr))
    return false;
  DWORD status = 0, size = sizeof(status);
  WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                      WINHTTP_NO_HEADER_INDEX);
  if (http_status) *http_status = status;
  if (status != 200) return false;
  if (length) {
    wchar_t buf[32] = {};
    DWORD bs = sizeof(buf);
    *length = WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, buf, &bs, WINHTTP_NO_HEADER_INDEX)
                  ? _wcstoui64(buf, nullptr, 10) : 0;
  }
  std::vector<char> chunk(1 << 16);
  for (;;) {
    DWORD read = 0;
    if (!WinHttpReadData(request.h, chunk.data(), DWORD(chunk.size()), &read)) return false;
    if (read == 0) return true;
    if (!sink(chunk.data(), size_t(read))) return false;
  }
}

std::wstring Wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

// ---------------------------------------------------------------- manifests
// The signed part is everything before the "sig " line.
bool Parse(const std::string& text, Manifest* m, std::string* body, std::string* sig) {
  std::istringstream in(text);
  std::string line;
  size_t offset = 0;
  bool first = true;
  while (std::getline(in, line)) {
    const size_t line_start = offset;
    offset += line.size() + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (first) {
      if (line != "NOBK-UPDATE 1") return false;
      first = false;
      continue;
    }
    if (line.rfind("sig ", 0) == 0) {
      if (body) *body = text.substr(0, line_start);
      if (sig) *sig = line.substr(4);
      break;
    }
    const size_t sp = line.find(' ');
    const std::string key = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
    if (key == "game") m->game = rest;
    else if (key == "version") m->version = rest;
    else if (key == "base") m->base = rest;
    else if (key == "notes" && rest.rfind("en ", 0) == 0) m->notes_en = rest.substr(3);
    else if (key == "notes" && rest.rfind("tr ", 0) == 0) m->notes_tr = rest.substr(3);
    else if (key == "file") {
      std::istringstream f(rest);
      FileEntry e;
      f >> e.sha256 >> e.size;
      std::getline(f, e.path);
      e.path.erase(0, e.path.find_first_not_of(' '));
      e.sha256 = Lower(e.sha256);
      if (e.sha256.size() == 64 && !e.path.empty()) m->files.push_back(e);
    }
  }
  return !first;
}

// Only plain paths inside the game's folder, never the player's game files, data or settings.
bool SafePath(const std::string& p) {
  if (p.empty() || p.find("..") != std::string::npos || p.find(':') != std::string::npos || p[0] == '/' || p[0] == '\\') return false;
  // Every part of the path checked (review 26 Nov #4: "./Game/x" or ".\\userdata\\x" passed the first-characters
  // test): no empty, "." or ".." part, and the first part is never Game or userdata.
  std::string l = Lower(p);
  std::replace(l.begin(), l.end(), '\\', '/');
  std::vector<std::string> parts;
  for (size_t a = 0;;) {
    const size_t b = l.find('/', a);
    parts.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  for (const auto& part : parts)
    if (part.empty() || part == "." || part == "..") return false;
  if (parts[0] == "game" || parts[0] == "userdata") return false;
  return l != "nobk_version.txt" && l != "resources/nobk_version.txt" && l.find(".toml") == std::string::npos && l != "launcher.json";
}

// Config::only_under (empty: everything SafePath allows)
bool Allowed(const std::string& p) {
  if (g_config.only_under.empty()) return true;
  std::string l = Lower(p);
  std::replace(l.begin(), l.end(), '\\', '/');
  for (const auto& u : g_config.only_under)
    if (!u.empty() && (u.back() == '/' ? l.rfind(u, 0) == 0 : l == u)) return true;
  return false;
}

// [resources] the installed version's manifest: resources\nobk_version.txt (older builds: beside the exe)
fs::path VersionFile() { return g_config.install_dir / "resources" / "nobk_version.txt"; }
void WriteVersionFile(const std::string& text) {
  std::error_code ec;
  fs::create_directories(VersionFile().parent_path(), ec);
  std::ofstream(VersionFile(), std::ios::binary | std::ios::trunc) << text;
  fs::remove(g_config.install_dir / "nobk_version.txt", ec);
}

fs::path Local(const std::string& rel) {
  std::string p = rel;
  std::replace(p.begin(), p.end(), '/', '\\');
  return g_config.install_dir / fs::u8path(p);
}

std::string InstalledVersion() {
  std::ifstream f(VersionFile(), std::ios::binary);
  if (!f) f.open(g_config.install_dir / "nobk_version.txt", std::ios::binary);
  if (!f) return {};
  std::stringstream ss;
  ss << f.rdbuf();
  Manifest m;
  return Parse(ss.str(), &m, nullptr, nullptr) ? m.version : std::string();
}

void CheckNow() {
  Set(Phase::Checking);
  std::string text;
  DWORD http = 0;
  if (!Get(g_config.host, g_config.path, [&](const char* p, size_t n) { text.append(p, n); return text.size() < (4u << 20); }, nullptr,
           &http)) {
    if (http == 404) {  // nothing published for this game yet: what the player has is the newest
      REXLOG_INFO("[update] no update published yet");
      Set(Phase::UpToDate);
    } else {
      Set(Phase::Failed, http ? "the update server answered " + std::to_string(http) : "the update server could not be reached");
    }
    return;
  }
  Manifest m;
  std::string body, sig;
  // [twokeys] public_key_hex holds one or more keys of 128 hex digits each (PC1's and PC2's): any of them may sign
  const bool parsed = Parse(text, &m, &body, &sig) && !sig.empty();
  bool signed_ok = false;
  for (size_t i = 0; parsed && i + 128 <= g_config.public_key_hex.size() && !signed_ok; i += 128)
    signed_ok = Verify(body, sig, g_config.public_key_hex.substr(i, 128));
  if (!signed_ok) {
    REXLOG_WARN("[update] the update manifest failed its signature check: ignored");
    Set(Phase::Failed, "the update could not be verified");
    return;
  }
  const std::string want_base = "https://" + std::string(g_config.host.begin(), g_config.host.end()) + "/";
  if (m.game != g_config.game || m.version.empty() || m.base.rfind(want_base, 0) != 0) {
    Set(Phase::Failed, "the update is not for this game");
    return;
  }
  std::string current;
  {
    std::lock_guard lock(g_mutex);
    current = g_status.current;
    g_status.latest = m.version;
    g_status.notes = m.notes_en;  // (the game's texts are English)
  }
  // Versions are build times (yyyy.MM.dd.HHmm): only a newer one is offered, never an older one (a development
  // build newer than the published release stays as it is). No version file: a development build, offered.
  if (!current.empty() && m.version <= current) {
    bool differ = false;
    if (g_config.verify_installed && m.version == current) {
      for (const auto& f : m.files) {
        if (!SafePath(f.path) || !Allowed(f.path)) continue;
        uint64_t size = 0;
        if (FileSha256(Local(f.path), &size) != f.sha256 || size != f.size) {
          REXLOG_INFO("[update] {} is installed by its version file, but {} differs from the release: offered again",
                      current, f.path);
          differ = true;
          break;
        }
      }
    }
    if (!differ) {
      Set(Phase::UpToDate);
      return;
    }
  }
  std::vector<FileEntry> changes;
  uint64_t total = 0;
  for (const auto& f : m.files) {
    if (!SafePath(f.path) || !Allowed(f.path)) {
      Set(Phase::Failed, "the update lists a file outside the game's folder");
      return;
    }
    uint64_t size = 0;
    if (FileSha256(Local(f.path), &size) == f.sha256 && size == f.size) continue;
    changes.push_back(f);
    total += f.size;
  }
  {
    std::lock_guard lock(g_mutex);
    g_latest = m;
    g_latest_text = text;
    g_changes = changes;
    g_status.total = total;
    g_status.done = 0;
    g_status.files = int(changes.size());
  }
  REXLOG_INFO("[update] {} -> {}: {} file(s), {} bytes", current.empty() ? "dev" : current, m.version, changes.size(), total);
  if (changes.empty()) {  // same files under another version: only the version file
    WriteVersionFile(text);
    std::lock_guard lock(g_mutex);
    g_status.current = m.version;
    g_status.phase = Phase::UpToDate;
    return;
  }
  Set(Phase::Available);
  int expected = 0;
  g_notice.compare_exchange_strong(expected, 1);
}

void DownloadNow() {
  Manifest m;
  std::vector<FileEntry> changes;
  {
    std::lock_guard lock(g_mutex);
    m = g_latest;
    changes = g_changes;
    g_status.done = 0;
  }
  Set(Phase::Downloading);
  const fs::path dir = g_config.staging_dir / fs::u8path(m.version);
  std::error_code ec;
  const std::string host = std::string(g_config.host.begin(), g_config.host.end());
  const std::string base_path = m.base.substr(std::string("https://").size() + host.size());  // "/mk9/update/<v>/files/"
  for (const auto& f : changes) {
    const fs::path to = dir / fs::u8path(f.path);
    fs::create_directories(to.parent_path(), ec);
    uint64_t have = 0;
    if (FileSha256(to, &have) == f.sha256 && have == f.size) {  // from an earlier try
      std::lock_guard lock(g_mutex);
      g_status.done += f.size;
      continue;
    }
    fs::path part = to;
    part += ".part";
    std::string url_path = base_path;
    for (char c : f.path) url_path += c == ' ' ? std::string("%20") : c == '\\' ? std::string("/") : std::string(1, c);
    {
      std::ofstream out(part, std::ios::binary | std::ios::trunc);
      uint64_t got = 0;
      const bool ok = out && Get(g_config.host, Wide(url_path), [&](const char* p, size_t n) {
        got += n;
        if (got > f.size) return false;  // more than the signed manifest says: stop (review 26 Nov #4)
        out.write(p, std::streamsize(n));
        std::lock_guard lock(g_mutex);
        g_status.done += n;
        return bool(out);
      });
      if (!ok) {
        Set(Phase::Failed, "download failed: " + f.path);
        return;
      }
    }
    uint64_t size = 0;
    if (FileSha256(part, &size) != f.sha256 || size != f.size) {
      fs::remove(part, ec);
      Set(Phase::Failed, "a downloaded file was damaged: " + f.path);
      return;
    }
    fs::rename(part, to, ec);
    if (ec) {
      Set(Phase::Failed, "could not save " + f.path);
      return;
    }
  }
  REXLOG_INFO("[update] {} downloaded ({} file(s))", m.version, changes.size());
  Set(Phase::Ready);
}

template <typename F>
void Background(F&& f) {
  if (g_busy.exchange(true)) return;
  std::thread([f = std::forward<F>(f)] {
    f();
    g_busy = false;
  }).detach();
}

void DeleteOld(const fs::path& dir) {
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    const std::string name = Lower(it->path().filename().string());
    if (it->is_directory(ec) && (name == "game" || name == "userdata")) {
      it.disable_recursion_pending();
      continue;
    }
    if (name.size() > 9 && name.compare(name.size() - 9, 9, ".nobk-old") == 0) fs::remove(it->path(), ec);
  }
}
}  // namespace

void Start(const Config& config) {
  {
    std::lock_guard lock(g_mutex);
    g_config = config;
    g_status = {};
    g_status.current = InstalledVersion();
  }
  DeleteOld(config.install_dir);
  if ((config.public_key_hex.empty() || config.public_key_hex.size() % 128 != 0) || config.path.empty()) {
    REXLOG_INFO("[update] off (no update key in this build)");
    return;
  }
  Background(CheckNow);
}

Status Get() {
  std::lock_guard lock(g_mutex);
  return g_status;
}

void Check() {
  if (!g_config.public_key_hex.empty() && g_config.public_key_hex.size() % 128 == 0) Background(CheckNow);
}

void Download() {
  bool have;
  {
    std::lock_guard lock(g_mutex);
    have = !g_changes.empty();
  }
  if (!have) return Check();  // (a failed check: check again)
  if (Get().phase == Phase::Available || Get().phase == Phase::Failed) Background(DownloadNow);
}

bool Apply() {
  if (g_busy || Get().phase != Phase::Ready) return false;
  Manifest m;
  std::vector<FileEntry> changes;
  std::string text;
  {
    std::lock_guard lock(g_mutex);
    m = g_latest;
    changes = g_changes;
    text = g_latest_text;
  }
  const fs::path dir = g_config.staging_dir / fs::u8path(m.version);
  struct Done { fs::path target, old; bool had_old; };
  std::vector<Done> done;
  auto roll_back = [&] {
    for (auto it = done.rbegin(); it != done.rend(); ++it) {
      MoveFileExW(it->target.c_str(), (dir / "rollback.tmp").c_str(), MOVEFILE_REPLACE_EXISTING);
      if (it->had_old) MoveFileExW(it->old.c_str(), it->target.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
  };
  std::error_code ec;
  for (const auto& f : changes) {
    const fs::path from = dir / fs::u8path(f.path), target = Local(f.path);
    fs::path old = target;
    old += ".nobk-old";
    fs::create_directories(target.parent_path(), ec);
    const bool had_old = fs::exists(target, ec);
    // The running exe and loaded DLLs can be renamed (not overwritten): move them aside first.
    if (had_old && !MoveFileExW(target.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
      roll_back();
      Set(Phase::Failed, "could not replace " + f.path);
      return false;
    }
    if (!MoveFileExW(from.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
      if (had_old) MoveFileExW(old.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
      roll_back();
      Set(Phase::Failed, "could not install " + f.path);
      return false;
    }
    done.push_back({target, old, had_old});
  }
  WriteVersionFile(text);
  fs::remove_all(dir, ec);
  REXLOG_INFO("[update] {} installed ({} file(s)); restarting", m.version, changes.size());
  return true;
}

bool TakeNotice(std::string* text) {
  if (g_notice.load() != 1) return false;
  if (g_frames.fetch_add(1) < 600) return false;  // ~10 s of the game on screen first
  int expected = 1;
  if (!g_notice.compare_exchange_strong(expected, 2)) return false;
  const Status s = Get();
  *text = "Update v" + s.latest + " is available: F1 > SETTINGS > Update.";
  if (!s.notes.empty()) *text += " " + s.notes;
  return true;
}

}  // namespace nobk::update
