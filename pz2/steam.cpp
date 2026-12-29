#include "steam.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "nobk/nobk_steam.h"
namespace pz2::steam {
using nobk::steam::Phase;
void start(const std::filesystem::path& home, const std::string& test) {
    wchar_t exe[MAX_PATH * 2] = {}; GetModuleFileNameW(nullptr, exe, MAX_PATH * 2); nobk::steam::Config c; c.name = "Project Zero 2: PC Edition"; c.exe = exe; c.art_dir = std::filesystem::path(exe).parent_path() / "steam"; c.test_root = test; nobk::steam::Start(c); (void)home;
}
void press() { const auto p = nobk::steam::Get().phase; if (p != Phase::NoSteam && p != Phase::Working) nobk::steam::Add(); }
std::string text() { switch (nobk::steam::Get().phase) { case Phase::NoSteam: return "Steam not found"; case Phase::Idle: return "Add"; case Phase::Added: return "In your library"; case Phase::Working: return "Adding ..."; case Phase::Done: return "Added"; default: return "Not added"; } }
std::string told() {
    const auto s = nobk::steam::Get(); switch (s.phase) {
    case Phase::NoSteam: return "Install Steam and sign in once, then start the game again."; case Phase::Idle: return "Puts the game in your Steam library with its own cover, banner, logo and icon. Steam closes and starts again if it is open.";
    case Phase::Added: return "The game is in your Steam library. Press again to renew its pictures: Steam closes and starts again if it is open."; case Phase::Working: return "Closing Steam, adding the game and its pictures, starting Steam again."; case Phase::Done: return s.message; default: return "Not added: " + s.message + "."; }
}
}
#else
namespace pz2::steam { void start(const std::filesystem::path&, const std::string&) {} void press() {} std::string text() { return "Steam not found"; } std::string told() { return "Only in the Windows version."; } }
#endif
