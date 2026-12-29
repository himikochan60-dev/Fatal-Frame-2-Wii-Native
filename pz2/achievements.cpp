#include "achievements.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <imgui.h>
#include "album.h"
#include "collection.h"
#include "menu.h"
#include "clock.h"
#include "ppc_rt.h"
#include "nobk/account.hpp"
#include "nobk/host.hpp"
#include "nobk/sdk_compat.h"
#include "nobk/sdk/online_social.h"
namespace fs = std::filesystem;
namespace pz2::achievements {
namespace {
struct What { int id; const char *name, *how, *icon; };
constexpr What kAll[] = {
    {photo, "First Light", "Take a photograph with the Camera Obscura.", "camera"}, {photos, "Fifty Frames", "Take 50 photographs with the Camera Obscura.", "camera"},
    {fight, "Still Standing", "Live through a fight with a spirit.", "ghost"}, {lost, "Not This Time", "Lose your life in the village.", "moon"}, {lantern, "Red Light", "Save your game at a red lantern.", "lantern"},
    {ghost, "It Was There", "Photograph a spirit for the Ghost List.", "ghost"}, {ghosts_25, "Uninvited Guests", "Have 25 spirits in the Ghost List.", "ghost"}, {ghosts_100, "The Whole Village", "Have 100 spirits in the Ghost List.", "ghost"}, {ghosts_all, "No One Left Unseen", "Have every spirit in the Ghost List.", "ghost"},
    {notes_50, "Page by Page", "Find 50 notes of any kind.", "book"}, {journals, "Every Diary", "Find all the journals.", "book"}, {clippings, "Every Scrap", "Find all the clippings.", "book"}, {manuscripts, "Every Old Page", "Find all the manuscripts.", "book"},
    {faces, "Every Face", "Find all the photographs left in the village.", "camera"}, {maps, "Every Way", "Find all the maps.", "torii"}, {items, "Every Door", "Find all the items.", "key"}, {everything, "Nothing Left Behind", "Complete the Collectibles.", "butterfly"},
    {chapter_1, "Chapter One", "Finish the first chapter.", "torii"}, {chapter_1 + 1, "Chapter Two", "Finish the second chapter.", "torii"}, {chapter_1 + 2, "Chapter Three", "Finish the third chapter.", "torii"}, {chapter_1 + 3, "Chapter Four", "Finish the fourth chapter.", "torii"},
    {chapter_1 + 4, "Chapter Five", "Finish the fifth chapter.", "torii"}, {chapter_1 + 5, "Chapter Six", "Finish the sixth chapter.", "torii"}, {chapter_7, "Chapter Seven", "Finish the seventh chapter.", "torii"}, {story, "Until Morning", "Finish the story.", "butterfly"}, {twice, "Back Again", "Finish the story a second time.", "butterfly"},
    {still, "Standing Still", "Take a picture with the free camera.", "camera"}, {shared, "For All to See", "Send a photograph to the Spirit Album.", "butterfly"}};
constexpr uint32_t kChapter = 0x620A20, kLife = 0x8061F788;   // {chapter from 0, difficulty, times finished}
constexpr float kSeconds = 6;
std::mutex lock; std::map<int, int64_t> got; std::deque<int> cards; fs::path file; std::atomic<bool> changed{true}, unsent{true}; uint8_t* memory = nullptr; double since = 0; bool first = false; std::unique_ptr<rex::ui::ImmediateTexture> icon;
const What* what(int id) { for (const auto& w : kAll) if (w.id == id) return &w; return nullptr; }
std::string icon_file(const What& w) { return std::string(SDL_GetBasePath()) + "data/achievements/" + w.icon + ".png"; }
void send() {
    static std::atomic<bool> busy{false}; if (busy.exchange(true)) return; std::string b = "{\"unlocked\": ["; { std::lock_guard g(lock); for (const auto& [id, at] : got) b += (b.back() == '[' ? "[" : ", [") + std::to_string(id) + ", " + std::to_string(at) + "]"; } b += "]}"; unsent = false;
    std::thread([b] { std::string a; const int s = nobk::online::post("/api/zero2/v1/achievements", b, "application/json", &a); std::fprintf(stderr, "[achievements] sent, %d\n", s); busy = false; }).detach();   // a failure is made good with the next one, or with the next start
}
}
void start(const fs::path& saves, uint8_t* guest) { memory = guest; file = saves / "auto" / "achievements.txt"; std::ifstream in(file); int id; long long at; std::lock_guard g(lock); while (in >> id >> at) if (what(id)) got[id] = at; }
void earn(int id) {
    if (!what(id)) return; std::lock_guard g(lock); if (!got.try_emplace(id, int64_t(std::time(nullptr))).second) return; cards.push_back(id); changed = unsent = true; std::fprintf(stderr, "[achievements] %d %s\n", id, what(id)->name);
    std::error_code ec; fs::create_directories(file.parent_path(), ec); fs::path t = file; t += ".new"; { std::ofstream o(t); for (const auto& [i, at] : got) o << i << ' ' << at << '\n'; } fs::rename(t, file, ec);
}
void step(ppc::Ctx& c) {
    static bool fighting = false; const bool now = int32_t(ppc::rd32(c, c.r[13] - 0x5458)) > 5; if (fighting && !now && int16_t(ppc::rd16(c, kLife)) > 0) earn(fight); fighting = now;
    static int wait = 0; if (++wait < 45) return; wait = 0; const int chapter = int8_t(memory[kChapter]), finished = int8_t(memory[kChapter + 2]);
    if (chapter <= 11) for (int i = 0; i < 7 && i < chapter; ++i) earn(chapter_1 + i); if (finished > 0 && finished < 100) { earn(story); for (int i = 0; i < 7; ++i) earn(chapter_1 + i); } if (finished > 1 && finished < 100) earn(twice);
    menu::ghosts_send(); const auto r = collection::rows(); if (r.size() != 7) return; int notes = 0, f = 0, n = 0; for (size_t i = 0; i < 7; ++i) { if (i < 5) notes += r[i].found; f += r[i].found; n += r[i].all; if (r[i].all && r[i].found >= r[i].all) earn(i < 6 ? journals + int(i) : ghosts_all); }
    if (notes >= 50) earn(notes_50); if (n && f >= n) earn(everything); if (r[6].found >= 1) earn(ghost); if (r[6].found >= 25) earn(ghosts_25); if (r[6].found >= 100) earn(ghosts_100);
}
void opened(const char* p) { if (std::strstr(p, "game_over") || std::strstr(p, "GAME_OVER")) earn(lost); }
void frame() {
    static Uint64 next = 0; const Uint64 t = SDL_GetTicks(); if (t >= next) { next = t + 1000; int taken = 0, free = 0; bool sent = false; for (const auto& p : album::photos()) { (p.name.find("_free") != std::string::npos ? free : taken)++; sent |= p.sent; } if (taken) earn(photo); if (taken >= 50) earn(photos); if (free) earn(still); if (sent) earn(shared); }
    if (unsent && nobk::online::state() == nobk::online::State::signed_in) send();
    if (!changed.exchange(false)) return; std::vector<nobk::panel::Achievement> l; std::lock_guard g(lock); for (const auto& w : kAll) { const auto i = got.find(w.id); l.push_back({uint32_t(w.id), w.name, w.how, w.how, icon_file(w), i == got.end() ? 0 : uint64_t(i->second)}); } nobk::panel::set_achievements(l);
}
void draw() {
    int id; { std::lock_guard g(lock); if (cards.empty()) return; id = cards.front(); } const auto* w = what(id); const double t = double(SDL_GetTicks()) / 1000;
    if (!since) { since = t; first = true; icon.reset(); size_t n = 0; if (void* b = SDL_LoadFile(icon_file(*w).c_str(), &n)) { int x = 0, y = 0; const auto px = rex::ui::DecodeImageRGBA(static_cast<const uint8_t*>(b), n, x, y); SDL_free(b); if (!px.empty()) icon = nobk::panel::picture(uint32_t(x), uint32_t(y), px.data()); } }
    if (t - since < kSeconds) rex::kernel::xam::OnlineAchievementCard(float(t - since), kSeconds, uint32_t(id), w->name, w->how, 0, icon.get(), std::exchange(first, false)); else { since = 0; std::lock_guard g(lock); cards.pop_front(); }
}
std::vector<Row> rows() { std::vector<Row> o; std::lock_guard g(lock); for (const auto& w : kAll) { const auto i = got.find(w.id); o.push_back({w.id, w.name, w.how, i == got.end() ? 0 : i->second}); } return o; }
}
