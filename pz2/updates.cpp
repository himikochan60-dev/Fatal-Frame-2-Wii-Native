#include "updates.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#include "nobk/host.hpp"
#include "nobk/nobk_update.h"
#endif
namespace pz2::updates {
namespace { std::atomic<bool> again{false}; }
bool restarts() { return again; }
#ifdef _WIN32
using nobk::update::Phase;
namespace { std::filesystem::path own; }
void start(const std::string& test) {
    { wchar_t n[1024] = {}; GetModuleFileNameW(nullptr, n, 1023); own = n; }
    const auto home = std::filesystem::path(reinterpret_cast<const char8_t*>(SDL_GetBasePath())); const std::string game = test.empty() ? "zero2" : test; const auto at = test.empty() ? home : home / "userdata" / "update_test";
    nobk::update::Config c; c.game = game; c.path = L"/" + std::wstring(game.begin(), game.end()) + L"/update/latest.txt"; c.public_key_hex = NOBK_UPDATE_KEY; c.install_dir = at; c.staging_dir = home / "userdata" / "update"; nobk::update::Start(c);
}
void frame() { std::string t; if (nobk::update::TakeNotice(&t)) nobk::panel::notice(t); }
void press() {
    const auto s = nobk::update::Get(); switch (s.phase) {
        case Phase::Available: nobk::update::Download(); break; case Phase::Failed: if (s.total > 0) nobk::update::Download(); else nobk::update::Check(); break; case Phase::UpToDate: nobk::update::Check(); break;
        case Phase::Ready: if (nobk::update::Apply()) { again = true; SDL_Event e{}; e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); } break; default: break; }
}
std::string size(uint64_t b) { return std::to_string((b + (1u << 20) - 1) >> 20) + " MB"; }
std::string text() {
    const auto s = nobk::update::Get(); switch (s.phase) {
        case Phase::Checking: return "Checking ..."; case Phase::UpToDate: return "Up to date"; case Phase::Available: return "v" + s.latest; case Phase::Downloading: return "Downloading " + std::to_string(s.total ? int(s.done * 100 / s.total) : 0) + "%";
        case Phase::Ready: return "Install and restart"; case Phase::Failed: return "Failed"; default: return "Off"; }
}
std::string told() {
    const auto s = nobk::update::Get(); const std::string mine = s.current.empty() ? "This is a development build." : "You have v" + s.current + "."; switch (s.phase) {
        case Phase::Checking: return "Asking nobkonline.com for the newest version."; case Phase::UpToDate: return mine + " Nothing newer is out. Select it to ask again.";
        case Phase::Available: return "A newer version is out (" + size(s.total) + "). Select it to download it while you play. " + s.notes; case Phase::Downloading: return size(s.done) + " of " + size(s.total) + ". You can go on playing.";
        case Phase::Ready: return "Everything is here. Save your game first: it closes, installs the new version and starts again."; case Phase::Failed: return "Reason: " + s.error + ". Select it to try again."; default: return "This build has no updates."; }
}
void end() {
    if (!again) return; const std::filesystem::path p = own;   // the name now belongs to the new one
    std::wstring line = L"\"" + p.wstring() + L"\""; STARTUPINFOW s{sizeof s}; PROCESS_INFORMATION i{}; if (CreateProcessW(p.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, p.parent_path().c_str(), &s, &i)) { CloseHandle(i.hThread); CloseHandle(i.hProcess); } else std::fprintf(stderr, "[update] the new version did not start: %lu\n", GetLastError());
}
#else
void start(const std::string&) {} void frame() {} void press() {} std::string text() { return "Off"; } std::string told() { return "Updates come to the Windows version."; } void end() {}
#endif
}
