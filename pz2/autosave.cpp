#include "autosave.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include "achievements.h"
#include "clock.h"
#include "guest_call.h"
#include "hle/save.h"
#include "keys.h"
#include "menu.h"
#include "pad.h"
#include "ppc_rt.h"
#include "nobk/host.hpp"
namespace fs = std::filesystem;
namespace pz2::autosave {
namespace {
constexpr uint32_t kBlocks = 0x8016C8E8, kRoom = 0x8061F7B0, kLife = 0x8061F788, kRooms = 0x804702F0; constexpr size_t kFile = 546880; constexpr int kKept = 3;
struct Save { int n = 0; std::time_t at = 0; int room = 0; std::string place; };
uint8_t* memory = nullptr; std::atomic<bool> taken{false}, lent{false}; fs::path folder; std::mutex lock; std::vector<Save> list; std::atomic<bool> enabled{true}, at_title{false}, ended{false}, wanted{false}; std::atomic<int> reading{0}; std::atomic<uint64_t> looked{0}, kept_at{0}, ended_at{0}, title_at{0}, began{0};
fs::path file(int n) { return folder / (std::to_string(n) + ".sav"); }
void read_list() {
    std::vector<Save> l; for (int n = 1; n <= kKept; ++n) { std::ifstream in(folder / (std::to_string(n) + ".txt")); Save s; long long t = 0; std::error_code ec; if (in >> t >> s.room && fs::file_size(file(n), ec) == kFile) { s.n = n; s.at = std::time_t(t); std::getline(in >> std::ws, s.place); l.push_back(s); } }
    std::sort(l.begin(), l.end(), [](const Save& a, const Save& b) { return a.at > b.at; }); std::lock_guard g(lock); list = std::move(l);
}
std::vector<Save> saves() { std::lock_guard g(lock); return list; }
std::string place(ppc::Ctx& c, int room) {   // from the name of the room's file: ry00 .. rks14
    const uint32_t p = ppc::rd32(c, kRooms + uint32_t(room) * 24); if ((p >> 24) != 0x80) return "Minakami Village"; char s[48] = {}; for (int i = 0; i < 47; ++i) if (!(s[i] = char(ppc::rd8(c, p + uint32_t(i))))) break; const char* n = std::strrchr(s, '/'); n = n ? n + 1 : s;
    static constexpr const char* kHouses[][2] = {{"ROS", "Osaka House"}, {"RTB", "Tachibana House"}, {"RRY", "Kiryu House"}, {"RKS", "Kurosawa House"}, {"RCH", "Tsuchihara House"}, {"RKH", "Kureha Shrine"}}; for (const auto& h : kHouses) if (!std::strncmp(n, h[0], 3)) return h[1]; return "Minakami Village";
}
void keep(ppc::Ctx& c) {
    // every block of the game's state, as the game lists them for its own file: {address, bytes} up to address 0 with -1 bytes
    ppc::Ctx saved = c; const uint32_t table = (c.r[1] - 0x600) & ~31u; c.r[1] = table - 0x100; uc::call_guest(c, kBlocks, {table, 0, 2});
    std::vector<uint8_t> v; v.reserve(kFile); bool good = true; int blocks = 0; for (int i = 0; i < 100; ++i) { const uint32_t a = ppc::rd32(c, table + uint32_t(i) * 8), n = ppc::rd32(c, table + uint32_t(i) * 8 + 4); if (!a || n == 0xFFFFFFFF) break; if (n > kFile || v.size() + n + 4 > kFile || ((a >> 28) != 8 && (a >> 28) != 9)) { good = false; break; } const uint8_t* m = c.mem + a; v.insert(v.end(), m, m + n); ++blocks; }
    c = saved; if (!good || blocks < 50) { static bool told = false; if (!told) { told = true; std::fprintf(stderr, "[autosave] not this version of the game (%d blocks)\n", blocks); } return; }
    int32_t sum = 0; for (uint8_t b : v) sum += int8_t(b); for (int i = 0; i < 4; ++i) v.push_back(uint8_t(uint32_t(sum) >> (24 - i * 8))); v.resize(kFile);
    Save s; s.at = std::time(nullptr); s.room = ppc::rd8(c, kRoom); s.place = place(c, s.room); const auto l = saves(); s.n = 1; if (int(l.size()) >= kKept) s.n = l.back().n; else while (std::any_of(l.begin(), l.end(), [&](const Save& o) { return o.n == s.n; })) ++s.n;
    std::thread([v = std::move(v), s] {
        std::error_code ec; fs::create_directories(folder, ec); const auto part = folder / "part"; { std::ofstream o(part, std::ios::binary); o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size())); if (!o) return; } fs::remove(folder / (std::to_string(s.n) + ".txt"), ec); fs::rename(part, file(s.n), ec); if (ec) return;
        { std::ofstream o(folder / (std::to_string(s.n) + ".txt")); o << (long long)s.at << ' ' << s.room << ' ' << s.place << '\n'; } read_list(); kept_at = SDL_GetTicks(); std::fprintf(stderr, "[autosave] %d: room %d, %s\n", s.n, s.room, s.place.c_str()); }).detach();
}
// The title offers its saves only when the game's own list says there is one. A player who has never saved at a lantern gets the first place marked while his autosave is loaded, and the mark is taken back on arrival.
constexpr uint32_t kSystem = 0x621128; constexpr size_t kSystemSize = 352; uint8_t system_before[kSystemSize];
[[maybe_unused]] bool first_place_empty() { std::ifstream in(folder.parent_path() / "title/00010000/534C3250/data/play0.bin", std::ios::binary); std::vector<char> v(4096); in.read(v.data(), std::streamsize(v.size())); return in.gcount() < 1 || std::all_of(v.begin(), v.end(), [](char x) { return !x; }); }
constexpr uint32_t kCursor = 0x529DC0;   // New Game, Load Game, Options
void lend() { if (!memory) return; memory[kCursor] = 1; if (lent || memory[kSystem + 0x20]) return; std::memcpy(system_before, memory + kSystem, kSystemSize); for (auto [at, v] : {std::pair{0x07, 1}, {0x20, 1}, {0x23, 1}, {0x2B, 1}, {0x3B, 1}, {0x3F, 1}}) memory[kSystem + uint32_t(at)] = uint8_t(v); lent = true; }
void take_back() { if (lent.exchange(false)) std::memcpy(memory + kSystem, system_before, kSystemSize); }
std::atomic<bool> saved_by_hand{false};   // at a lantern: an autosave follows, so that Continue never lies behind the player's own save
bool is_play(const std::string& p) { const size_t n = p.size(); return n > 10 && p.compare(n - 10, 5, "/play") == 0 && p[n - 5] >= '0' && p[n - 5] <= '9' && p.ends_with(".bin"); }
std::string redirect(const std::string& path, uint32_t mode) { const int n = reading; if (!n && mode != 1 && is_play(path) && enabled) saved_by_hand = true; if (!n || mode != 1 || !is_play(path)) return path; taken = true; std::fprintf(stderr, "[autosave] %s is read from %d\n", path.c_str(), n); return "/auto/" + std::to_string(n) + ".sav"; }
std::string when(std::time_t t) { std::tm a{}, b{}; const std::time_t n = std::time(nullptr);
#ifdef _WIN32
    localtime_s(&a, &t); localtime_s(&b, &n);
#else
    localtime_r(&t, &a); localtime_r(&n, &b);
#endif
    static const char* months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}; char s[64]; if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year) std::snprintf(s, sizeof s, "today, %02d:%02d", a.tm_hour, a.tm_min); else std::snprintf(s, sizeof s, "%d %s, %02d:%02d", a.tm_mday, months[a.tm_mon], a.tm_hour, a.tm_min); return s; }
// ---- the screen: the three saves, at the title (C) and when the game has ended
bool shown = false, after_end = false; int row = 0; float fade = 0, note = 0; Uint64 opened_at = 0;
void close() { if (shown) { shown = false; nobk::panel::set_screen_open(false); } }
void show(bool end) { shown = true; after_end = end; row = 0; opened_at = SDL_GetTicks(); nobk::panel::set_screen_open(true); }
std::atomic<bool> from_end{false}, ask{false};
void go(int i) { const auto l = saves(); from_end = after_end; close(); if (i < 0 || i >= int(l.size())) return; reading = l[size_t(i)].n; wanted = true; }
bool walking() { const uint64_t l = looked; return l && uc::now_ticks() - l < uc::ms_to_ticks(400); }
}
void draw(menu::Pen& to); bool continuing();
void start(const fs::path& saves, uint8_t* guest) { memory = guest; folder = saves / "auto"; read_list(); uc::save_open_redirect = redirect; uc::save_renamed = [](const std::string& to) { if (!reading && enabled && is_play(to)) { saved_by_hand = true; std::fprintf(stderr, "[autosave] the player saved: %s\n", to.c_str()); } }; menu::over = draw; menu::title_offers = [] { return !continuing() && !autosave::saves().empty(); }; menu::title_chosen = [] { ask = true; }; }
void enable(bool on) { enabled = on; }
std::atomic<bool> forced{false}; void now() { forced = true; }
void step(ppc::Ctx& c) {
    static int room = -1; static uint64_t since = 0, last = 0, steady = 0; const uint64_t t = uc::now_ticks(), was = looked; looked = t; at_title = false; if (int16_t(ppc::rd16(c, kLife)) > 0) ended = false;
    if (t - was > uc::ms_to_ticks(400)) steady = t;   // a film, a menu, a talk lay between
    const int now_room = ppc::rd8(c, kRoom); if (now_room != room) { room = now_room; since = t; }
    static bool changed = false; static int kept_room = -1; if (kept_room < 0) kept_room = room;   // the room a game was loaded into is no new one
    if (room != kept_room) changed = true; const bool alive = ppc::rd16(c, kLife) > 0;
    if (saved_by_hand && t - steady > uc::ms_to_ticks(700)) { saved_by_hand = false; forced = true; achievements::earn(achievements::lantern); }
    if (forced.exchange(false) || (enabled && changed && alive && !continuing() && t - since > uc::ms_to_ticks(1500) && t - steady > uc::ms_to_ticks(1500) && (!last || t - last > uc::ms_to_ticks(30000)))) { changed = false; kept_room = room; last = t; keep(c); }
}
void opened(const char* p) {
    const auto has = [&](const char* s) { return std::strstr(p, s) != nullptr; };
    if (has("BGM000_TITLE") || has("bgm000_title")) { at_title = true; title_at = SDL_GetTicks(); ended = false; } else if (has("GAMEOVER") || has("gameover") || has("GAME_OVER") || has("game_over")) { if (!ended.exchange(true)) ended_at = SDL_GetTicks(); }
}
bool continuing() { return began != 0; }
int asks_first() { return !from_end ? 0 : taken ? 2 : 1; }
void frame(double) {
    if (wanted.exchange(false)) { began = SDL_GetTicks(); looked = 0; taken = false; lend(); std::fprintf(stderr, "[autosave] continues from %d\n", reading.load()); }
    if (began) { const bool there = walking(); if (there || SDL_GetTicks() - began > 60000) { std::fprintf(stderr, "[autosave] %s after %.1f s\n", there ? "there" : "did not arrive", (SDL_GetTicks() - began) / 1e3); if (there) take_back(); if (there && !taken) nobk::panel::notice("The autosave could not be loaded. Please try again from the title."); began = 0; reading = 0; } return; }
    if (ask.exchange(false) && !shown) show(false);
    if (ended && !shown && !saves().empty() && SDL_GetTicks() - ended_at > 4500 && SDL_GetTicks() - ended_at < 60000) { ended = false; show(true); }
    if (shown && !after_end && walking()) close();
}
void draw(menu::Pen& to) {   // in the game's own letters and rows (menu.h), on the game's thread
    static Uint64 before = 0; const Uint64 t = SDL_GetTicks(); const float dt = std::min(.1f, float(t - before) / 1000); before = t; fade += ((shown ? 1.f : 0.f) - fade) * std::min(1.f, dt * 10); const bool fresh = kept_at && t - kept_at < 2600; note += ((fresh ? 1.f : 0.f) - note) * std::min(1.f, dt * 6);
    if (note > .02f && walking()) { menu::Pen p{to.to, note}; p.text(36, 414, "Saved", 0xA89E78); }
    const bool keys = pad_hands() == 0, ps = pad_hands() == 2; const auto l = saves();
    if (fade < .01f) return; menu::Pen p{to.to, fade}; p.box(0, 0, 640, 456, 0x000000, after_end ? .82f : .86f);
    p.text(320, 76, "Continue", 0xC8B484, .5f, 1.7f); for (int k = 0; k < 4; ++k) p.line(200 + float(k) * 60, 124, 60);
    const int n = int(l.size()); for (int i = 0; i <= n; ++i) { const float y = 150 + float(i) * 38 + (i == n ? 10 : 0); p.bar(120, y, 400, i == row); const uint32_t c = i == row ? 0xE6E6E6 : 0xA08A5C; if (i == n) { p.text(320, y + 3, after_end ? "Return to Title Screen" : "Back", c, .5f); continue; } p.text(166, y + 3, l[size_t(i)].place, c); p.text(474, y + 3, when(l[size_t(i)].at), c, 1); }
    p.text(320, 408, std::string(keys ? "E" : ps ? "Cross" : "A") + "  Continue        " + (keys ? "Esc" : ps ? "Circle" : "B") + "  Back", 0x94906E, .5f);
}
bool event(const SDL_Event& e) {
    if (!shown) return false;
    const int n = int(saves().size()); const bool fresh = SDL_GetTicks() - opened_at > 350; const auto step_by = [&](int by) { row = (row + by + n + 1) % (n + 1); };
    if (e.type == SDL_EVENT_KEY_DOWN) { switch (e.key.scancode) { case SDL_SCANCODE_W: case SDL_SCANCODE_UP: step_by(-1); break; case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: step_by(1); break; case SDL_SCANCODE_E: case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: if (!e.key.repeat && fresh) go(row); break; case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: if (!e.key.repeat && fresh) close(); break; default: break; } return true; }
    if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) { int w = 1, h = 1; const bool m = e.type == SDL_EVENT_MOUSE_MOTION; if (SDL_Window* v = SDL_GetWindowFromID(m ? e.motion.windowID : e.button.windowID)) SDL_GetWindowSize(v, &w, &h); const float y = (m ? e.motion.y : e.button.y) / float(h) * 100; int over = -1; for (int i = 0; i <= n; ++i) { const float t = (150 + float(i) * 38 + (i == n ? 10 : 0)) / 4.56f; if (y >= t && y < t + 6.6f) over = i; } if (over >= 0) row = over; if (!m && fresh) { if (e.button.button == SDL_BUTTON_RIGHT) close(); else if (over >= 0) go(over); } return true; }
    if (e.type == SDL_EVENT_MOUSE_WHEEL) { step_by(e.wheel.y > 0 ? -1 : 1); return true; }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { switch (e.gbutton.button) { case SDL_GAMEPAD_BUTTON_DPAD_UP: step_by(-1); break; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: step_by(1); break; case SDL_GAMEPAD_BUTTON_SOUTH: if (fresh) go(row); break; case SDL_GAMEPAD_BUTTON_EAST: if (fresh) close(); break; default: break; } return true; }
    return e.type == SDL_EVENT_TEXT_INPUT;
}
}
