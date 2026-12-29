// NOBK "Add to Steam": see nobk_steam.h.
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#include "nobk_steam.h"

#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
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
#include <shellapi.h>

#include <cstdio>

namespace nobk::steam {
namespace fs = std::filesystem;
namespace {

Config g_config;
std::mutex g_mutex;
Status g_status;
std::atomic<bool> g_busy{false};

void Set(Phase p, const std::string& message = {}) {
  std::lock_guard lock(g_mutex);
  g_status.phase = p;
  g_status.message = message;
  if (p == Phase::Failed || p == Phase::Done) std::fprintf(stderr, "[steam] %s\n", message.c_str());
}

std::string Utf8(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string Unquoted(std::string s) {
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
  return s;
}

uint32_t Crc32(const std::string& s) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (unsigned char b : s) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

// ---------------------------------------------------------------- binary VDF (shortcuts.vdf)
// Types: 0 map, 1 string, 2 int32, 3 float32, 7 uint64, 10 int64, 8 end of map. Numbers are kept as raw bytes.
struct Node {
  uint8_t type = 0;
  std::string key, value;  // value: the string, or the number's raw little-endian bytes
  std::vector<Node> kids;
};

bool ReadCStr(const std::string& d, size_t& p, std::string* out) {
  const size_t end = d.find('\0', p);
  if (end == std::string::npos) return false;
  *out = d.substr(p, end - p);
  p = end + 1;
  return true;
}
bool ReadMap(const std::string& d, size_t& p, std::vector<Node>* out, int depth = 0) {
  if (depth > 16) return false;
  while (p < d.size()) {
    Node n;
    n.type = uint8_t(d[p++]);
    if (n.type == 8) return true;
    if (!ReadCStr(d, p, &n.key)) return false;
    size_t bytes = 0;
    switch (n.type) {
      case 0:
        if (!ReadMap(d, p, &n.kids, depth + 1)) return false;
        break;
      case 1:
        if (!ReadCStr(d, p, &n.value)) return false;
        break;
      case 2: case 3: case 4: case 6: bytes = 4; break;
      case 7: case 10: bytes = 8; break;
      default: return false;
    }
    if (bytes) {
      if (p + bytes > d.size()) return false;
      n.value = d.substr(p, bytes);
      p += bytes;
    }
    out->push_back(std::move(n));
  }
  return false;
}
void WriteMap(const std::vector<Node>& nodes, std::string* out) {
  for (const auto& n : nodes) {
    out->push_back(char(n.type));
    *out += n.key;
    out->push_back('\0');
    if (n.type == 0) {
      WriteMap(n.kids, out);
    } else {
      *out += n.value;
      if (n.type == 1) out->push_back('\0');
    }
  }
  out->push_back('\x08');
}
Node Str(const std::string& key, const std::string& v) { return {1, key, v, {}}; }
Node Int(const std::string& key, uint32_t v) {
  std::string raw(4, '\0');
  for (int i = 0; i < 4; ++i) raw[size_t(i)] = char((v >> (8 * i)) & 0xFF);
  return {2, key, raw, {}};
}
uint32_t IntOf(const Node& n) {
  uint32_t v = 0;
  for (size_t i = 0; i < 4 && i < n.value.size(); ++i) v |= uint32_t(uint8_t(n.value[i])) << (8 * i);
  return v;
}
Node* Find(std::vector<Node>& nodes, const std::string& key) {
  for (auto& n : nodes)
    if (Lower(n.key) == Lower(key)) return &n;
  return nullptr;
}

// ---------------------------------------------------------------- where Steam is
bool IsWine() {
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  return ntdll && GetProcAddress(ntdll, "wine_get_version");
}
std::wstring RegString(const wchar_t* key, const wchar_t* name) {
  wchar_t buf[MAX_PATH * 2] = {};
  DWORD size = sizeof(buf);
  if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
  return buf;
}
DWORD RegDword(const wchar_t* key, const wchar_t* name) {
  DWORD v = 0, size = sizeof(v);
  return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : 0;
}
// Windows: the registry. Wine/Proton: the Linux Steam that started the game, through Wine's Z: drive.
fs::path SteamRoot() {
  if (!g_config.test_root.empty()) return g_config.test_root;  // tests: a made-up Steam folder, the real one is left alone
  std::error_code ec;
  if (IsWine()) {
    if (const char* linux_path = std::getenv("STEAM_COMPAT_CLIENT_INSTALL_PATH"); linux_path && *linux_path) {
      std::string p = std::string("Z:") + linux_path;
      for (char& c : p) if (c == '/') c = '\\';
      if (fs::exists(fs::u8path(p) / "userdata", ec)) return fs::u8path(p);
    }
    return {};
  }
  const std::wstring path = RegString(L"Software\\Valve\\Steam", L"SteamPath");
  if (!path.empty() && fs::exists(fs::path(path) / "userdata", ec)) return fs::path(path).make_preferred();
  return {};
}
// The signed-in account's folder, or every account's (userdata\<account id>\config).
std::vector<fs::path> UserConfigDirs(const fs::path& root) {
  std::vector<fs::path> dirs;
  std::error_code ec;
  if (!IsWine() && g_config.test_root.empty())
    if (const DWORD active = RegDword(L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser"); active) {
      const fs::path d = root / "userdata" / std::to_string(active) / "config";
      if (fs::exists(d, ec)) return {d};
    }
  for (auto it = fs::directory_iterator(root / "userdata", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (name.empty() || name == "0" || name.find_first_not_of("0123456789") != std::string::npos) continue;
    if (fs::exists(it->path() / "config", ec)) dirs.push_back(it->path() / "config");
  }
  return dirs;
}
// Steam's process, if it is running (Windows).
HANDLE SteamProcess() {
  const DWORD pid = RegDword(L"Software\\Valve\\Steam\\ActiveProcess", L"pid");
  if (!pid) return nullptr;
  HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return nullptr;
  wchar_t image[MAX_PATH] = {};
  DWORD size = MAX_PATH;
  DWORD code = 0;
  const bool steam = QueryFullProcessImageNameW(h, 0, image, &size) && Lower(Utf8(image)).ends_with("steam.exe") &&
                     GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
  if (!steam) {
    CloseHandle(h);
    return nullptr;
  }
  return h;
}
fs::path SteamExe(const fs::path& root) {
  const std::wstring exe = RegString(L"Software\\Valve\\Steam", L"SteamExe");
  std::error_code ec;
  if (!exe.empty() && fs::exists(exe, ec)) return fs::path(exe).make_preferred();
  return root / "steam.exe";
}

// ---------------------------------------------------------------- the entry and the art
std::string ExeField() { return "\"" + Utf8(g_config.exe.wstring()) + "\""; }
std::string StartDirField() { return "\"" + Utf8(g_config.exe.parent_path().wstring()) + "\\\""; }
bool SameExe(const std::string& field) { return Lower(Unquoted(field)) == Lower(Utf8(g_config.exe.wstring())); }

// The appid of this exe's entry in shortcuts.vdf (0: none, or not readable).
uint32_t ExistingAppId(const fs::path& config_dir) {
  std::ifstream in(config_dir / "shortcuts.vdf", std::ios::binary);
  if (!in) return 0;
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string data = ss.str();
  std::vector<Node> root;
  size_t p = 0;
  if (!ReadMap(data, p, &root)) return 0;
  Node* list = Find(root, "shortcuts");
  if (!list) return 0;
  for (auto& e : list->kids) {
    Node* exe = Find(e.kids, "Exe");
    Node* id = Find(e.kids, "appid");
    if (exe && id && SameExe(exe->value)) return IntOf(*id);
  }
  return 0;
}

// Adds (or refreshes) the entry; returns its appid, 0 on failure (*error).
uint32_t WriteShortcut(const fs::path& config_dir, std::string* error) {
  const fs::path file = config_dir / "shortcuts.vdf";
  std::vector<Node> root;
  std::error_code ec;
  if (fs::exists(file, ec)) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string data = ss.str();
    size_t p = 0;
    if (!data.empty() && !ReadMap(data, p, &root)) {
      *error = "Steam's shortcut list could not be read";
      return 0;
    }
    const fs::path backup = config_dir / "shortcuts.vdf.nobk-backup";
    if (!fs::exists(backup, ec)) fs::copy_file(file, backup, ec);
  }
  Node* list = Find(root, "shortcuts");
  if (!list) {
    root.push_back({0, "shortcuts", {}, {}});
    list = &root.back();
  }
  const std::string icon = Utf8((g_config.art_dir / "icon.ico").wstring());
  for (auto& e : list->kids) {
    Node* exe = Find(e.kids, "Exe");
    Node* id = Find(e.kids, "appid");
    if (exe && id && SameExe(exe->value)) {  // already there: the icon again, keep the rest
      if (Node* n = Find(e.kids, "icon")) n->value = icon;
      std::string out;
      WriteMap(root, &out);
      std::ofstream(file, std::ios::binary | std::ios::trunc) << out;
      return IntOf(*id);
    }
  }
  const uint32_t appid = Crc32(ExeField() + g_config.name) | 0x80000000u;
  Node e{0, std::to_string(list->kids.size()), {}, {}};
  e.kids = {Int("appid", appid), Str("AppName", g_config.name), Str("Exe", ExeField()), Str("StartDir", StartDirField()),
            Str("icon", icon), Str("ShortcutPath", ""), Str("LaunchOptions", g_config.launch_options), Int("IsHidden", 0),
            Int("AllowDesktopConfig", 1), Int("AllowOverlay", 1), Int("OpenVR", 0), Int("Devkit", 0), Str("DevkitGameID", ""),
            Int("DevkitOverrideAppID", 0), Int("LastPlayTime", 0), Str("FlatpakAppID", ""), Node{0, "tags", {}, {}}};
  list->kids.push_back(std::move(e));
  std::string out;
  WriteMap(root, &out);
  const fs::path tmp = config_dir / "shortcuts.vdf.nobk-tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << out;
    if (!f) {
      *error = "Steam's shortcut list could not be written";
      return 0;
    }
  }
  if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    *error = "Steam's shortcut list could not be replaced";
    return 0;
  }
  return appid;
}

// cover (portrait), wide, hero, logo, icon -> config\grid\<appid>p.png, <appid>.png, <appid>_hero.png, ...
int CopyArt(const fs::path& config_dir, uint32_t appid) {
  const fs::path grid = config_dir / "grid";
  std::error_code ec;
  fs::create_directories(grid, ec);
  const std::string id = std::to_string(appid);
  const std::pair<const char*, std::string> files[] = {{"cover.png", id + "p.png"},     {"wide.png", id + ".png"},
                                                       {"hero.png", id + "_hero.png"}, {"logo.png", id + "_logo.png"},
                                                       {"icon.ico", id + "_icon.ico"}};
  int copied = 0;
  for (const auto& [from, to] : files) {
    if (!fs::exists(g_config.art_dir / from, ec)) continue;
    fs::copy_file(g_config.art_dir / from, grid / to, fs::copy_options::overwrite_existing, ec);
    if (!ec) ++copied;
  }
  return copied;
}

void AddNow() {
  Set(Phase::Working);
  const fs::path root = SteamRoot();
  if (root.empty()) {
    Set(Phase::NoSteam, "Steam was not found on this computer.");
    return;
  }
  const auto users = UserConfigDirs(root);
  if (users.empty()) {
    Set(Phase::Failed, "no Steam account has signed in on this computer yet");
    return;
  }
  // Proton / Wine: running from a Steam shortcut already (SteamGameId = appid << 32 | 0x02000000): the art only.
  if (IsWine()) {
    const char* game_id = std::getenv("SteamGameId");
    const uint64_t id = game_id ? std::strtoull(game_id, nullptr, 10) : 0;
    const uint32_t appid = uint32_t(id >> 32);
    if (!(appid & 0x80000000u)) {
      Set(Phase::Failed, "start the game from Steam first (as a non-Steam game), then press A again");
      return;
    }
    int copied = 0;
    for (const auto& u : users) copied += CopyArt(u, appid);
    Set(copied ? Phase::Done : Phase::Failed, copied ? "Cover art added: it shows after Steam restarts." : "the art files are missing");
    return;
  }
  // Windows: Steam must not be running while shortcuts.vdf changes (it writes its own copy when it exits).
  bool restart = false;
  if (HANDLE steam = g_config.test_root.empty() ? SteamProcess() : nullptr) {
    restart = true;
    std::fprintf(stderr, "[steam] closing Steam to add the game\n");
    ShellExecuteW(nullptr, L"open", SteamExe(root).c_str(), L"-shutdown", nullptr, SW_SHOWMINNOACTIVE);
    const DWORD waited = WaitForSingleObject(steam, 45000);
    CloseHandle(steam);
    if (waited != WAIT_OBJECT_0) {
      Set(Phase::Failed, "Steam did not close: close it and press A again");
      return;
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
  std::string error;
  int added = 0;
  for (const auto& u : users) {
    const uint32_t appid = WriteShortcut(u, &error);
    if (!appid) continue;
    CopyArt(u, appid);
    ++added;
  }
  if (restart) ShellExecuteW(nullptr, L"open", SteamExe(root).c_str(), nullptr, nullptr, SW_SHOWMINNOACTIVE);
  if (!added) {
    Set(Phase::Failed, error.empty() ? "nothing was written" : error);
    return;
  }
  Set(Phase::Done, std::string("In your Steam library now") + (restart ? " (Steam restarted)." : ": start Steam to see it."));
}
}  // namespace

void Start(const Config& config) {
  {
    std::lock_guard lock(g_mutex);
    g_config = config;
  }
  const fs::path root = SteamRoot();
  if (root.empty() && !IsWine()) {
    Set(Phase::NoSteam);
    return;
  }
  for (const auto& u : root.empty() ? std::vector<fs::path>{} : UserConfigDirs(root))
    if (ExistingAppId(u)) {
      Set(Phase::Added);
      return;
    }
  if (IsWine()) {  // started from a Steam shortcut: it is in the library already
    const char* game_id = std::getenv("SteamGameId");
    if (game_id && (uint32_t(std::strtoull(game_id, nullptr, 10) >> 32) & 0x80000000u)) {
      Set(Phase::Added);
      return;
    }
  }
  Set(Phase::Idle);
}

Status Get() {
  std::lock_guard lock(g_mutex);
  return g_status;
}

void Add() {
  if (g_busy.exchange(true)) return;
  std::thread([] {
    AddNow();
    g_busy = false;
  }).detach();
}

}  // namespace nobk::steam
