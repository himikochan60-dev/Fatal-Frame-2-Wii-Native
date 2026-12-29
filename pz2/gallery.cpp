#include "gallery.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <filesystem>
#include <SDL3/SDL.h>
#include <imgui.h>
#include "achievements.h"
#include "album.h"
#include "autosave.h"
#include "photo.h"
#include "keys.h"
#include "pad.h"
#include "nobk/host.hpp"
#include "nobk/sdk_compat.h"
namespace pz2::gallery {
namespace {
struct Loaded { int w = 0, h = 0; std::vector<std::uint8_t> rgba; }; struct Shown { std::unique_ptr<rex::ui::ImmediateTexture> texture; float aspect = 1; };
bool shown = false; int at = 0; float slide = 0, fade = 0; std::vector<album::Photo> list; std::map<std::string, Shown> pictures; std::set<std::string> asked;
std::mutex lock; std::map<std::string, Loaded> arrived; Uint64 opened = 0;
void load(std::string name) {   // its own thread: read, unpack, half size (the screen shows it smaller than it was taken)
    std::ifstream in(std::filesystem::u8path(album::file(name)), std::ios::binary); const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}}; Loaded l; l.rgba = rex::ui::DecodeImageRGBA(bytes.data(), bytes.size(), l.w, l.h);
    while (l.w > 1300 && !l.rgba.empty()) { Loaded s; s.w = l.w / 2; s.h = l.h / 2; s.rgba.resize(std::size_t(s.w) * s.h * 4); for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) for (int c = 0; c < 4; ++c) { const auto p = [&](int a, int b) { return int(l.rgba[(std::size_t(b) * l.w + a) * 4 + c]); }; s.rgba[(std::size_t(y) * s.w + x) * 4 + c] = std::uint8_t((p(x * 2, y * 2) + p(x * 2 + 1, y * 2) + p(x * 2, y * 2 + 1) + p(x * 2 + 1, y * 2 + 1) + 2) / 4); } l = std::move(s); }
    std::lock_guard g(lock); arrived[name] = std::move(l);
}
void close() { shown = false; nobk::panel::set_screen_open(false); }
void move(int by) { if (list.empty()) return; const int to = std::clamp(at + by, 0, int(list.size()) - 1); slide += float(to - at); at = to; }
void send() { if (at < int(list.size()) && !list[at].sent && !album::sending(list[at].name)) album::send(list[at].name); }
std::string day(const std::string& n) {   // 2026-12-28_08-50-27.png
    int y = 0, m = 0, d = 0, h = 0, i = 0; if (std::sscanf(n.c_str(), "%d-%d-%d_%d-%d", &y, &m, &d, &h, &i) != 5 || m < 1 || m > 12) return n;
    static const char* months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}; char t[64]; std::snprintf(t, sizeof t, "%d %s %d, %02d:%02d", d, months[m - 1], y, h, i); return t;
}
void draw() {
    fade += ((shown ? 1.f : 0.f) - fade) * std::min(1.f, ImGui::GetIO().DeltaTime * 12); if (fade < .01f) { if (!shown && !pictures.empty()) { pictures.clear(); asked.clear(); } return; }
    { std::lock_guard g(lock); for (auto& [n, l] : arrived) if (!l.rgba.empty()) pictures[n] = {nobk::panel::picture(std::uint32_t(l.w), std::uint32_t(l.h), l.rgba.data()), float(l.w) / float(l.h)}; arrived.clear(); }
    if (shown) list = album::photos(); at = std::clamp(at, 0, std::max(0, int(list.size()) - 1)); slide *= std::exp(-ImGui::GetIO().DeltaTime * 14);
    ImDrawList* d = ImGui::GetBackgroundDrawList(); const ImVec2 s = ImGui::GetIO().DisplaySize; const float u = s.y / 100; ImFont* f = ImGui::GetFont(); const auto ink = [&](int r, int g, int b, float a) { return IM_COL32(r, g, b, int(255 * a * fade)); };
    d->AddRectFilled({0, 0}, s, ink(6, 4, 6, .88f));
    const auto text = [&](float size, float x, float y, ImU32 c, const std::string& t, float side) { const ImVec2 z = f->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()); d->AddText(f, size, {x - z.x * side, y}, c, t.c_str()); return z.x; };
    text(5.2f * u, s.x / 2, 4 * u, ink(232, 220, 204, 1), "Your photographs", .5f);
    d->AddRectFilled({s.x / 2 - 14 * u, 11 * u}, {s.x / 2 + 14 * u, 11.25f * u}, ink(168, 40, 34, .9f));
    const bool keys = pad_hands() == 0, ps = pad_hands() == 2; const std::string yes = keys ? "E" : ps ? "Cross" : "A", no = keys ? "Esc" : ps ? "Circle" : "B";
    if (list.empty()) { text(3 * u, s.x / 2, 46 * u, ink(200, 188, 174, 1), "No photographs yet. Raise the Camera Obscura and take one.", .5f); text(2.4f * u, s.x / 2, 92 * u, ink(170, 158, 146, 1), no + "  back", .5f); return; }
    int coming = 0;
    for (const int k : {-3, 3, -2, 2, -1, 1, 0}) {   // the one in the middle large and on top, its neighbours smaller and darker beside it
        const int i = at + k; if (i < 0 || i >= int(list.size())) continue; const auto& p = list[std::size_t(i)];
        if (!asked.contains(p.name) && coming < 2) { asked.insert(p.name); ++coming; std::thread(load, p.name).detach(); }
        const float o = float(k) + slide, n = std::min(1.f, std::fabs(o)), big = 1 - n * .52f, h = 56 * u * big; const auto t = pictures.find(p.name); const float w = h * (t == pictures.end() ? 1.467f : t->second.aspect), x = s.x / 2 + (o < 0 ? -1.f : 1.f) * (n * 63 * u + std::max(0.f, std::fabs(o) - 1) * 42 * u), y = 43 * u, edge = 1.1f * u * big, light = std::max(0.f, 1 - n * .55f - std::max(0.f, std::fabs(o) - 1) * .3f);
        d->AddRectFilled({x - w / 2 - edge, y - h / 2 - edge}, {x + w / 2 + edge, y + h / 2 + edge * 1.2f}, ink(int(214 * light), int(204 * light), int(188 * light), 1));
        if (t == pictures.end()) d->AddRectFilled({x - w / 2, y - h / 2}, {x + w / 2, y + h / 2}, ink(20, 18, 20, 1)); else d->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(t->second.texture.get()))), {x - w / 2, y - h / 2}, {x + w / 2, y + h / 2}, {0, 0}, {1, 1}, ink(int(255 * light), int(255 * light), int(255 * light), 1));
        if (p.sent) { const ImVec2 c{x + w / 2 - 2.4f * u * big, y - h / 2 + 2.4f * u * big}; const float r = 1.9f * u * big; d->AddCircleFilled(c, r, ink(168, 40, 34, light)); const ImVec2 v[3] = {{c.x - r * .45f, c.y}, {c.x - r * .1f, c.y + r * .38f}, {c.x + r * .5f, c.y - r * .36f}}; d->AddPolyline(v, 3, ink(255, 244, 230, light), 0, std::max(1.5f, r * .2f)); }
    }
    const auto& p = list[std::size_t(at)]; const bool going = album::sending(p.name); char where[32]; std::snprintf(where, sizeof where, "%d / %d", at + 1, int(list.size()));
    text(2.9f * u, s.x / 2, 75 * u, ink(232, 220, 204, 1), day(p.name), .5f); text(2.3f * u, s.x / 2, 79.2f * u, ink(160, 148, 138, 1), where, .5f);
    text(2.7f * u, s.x / 2, 83.4f * u, p.sent ? ink(226, 120, 98, 1) : ink(190, 178, 166, 1), p.sent ? "In the Spirit Album" : going ? "On its way..." : "Only on this PC", .5f);
    const std::string help = std::string(p.sent || going ? "" : yes + "  send to the Spirit Album        ") + (keys ? "A / D  choose        " : "Left / Right  choose        ") + no + "  back"; text(2.4f * u, s.x / 2, 92 * u, ink(196, 184, 170, 1), help, .5f);
}
}
void start() { nobk::panel::set_screen([] { if (photo::bare()) return; draw(); keys::draw(); photo::draw(); achievements::draw(); }, [](const SDL_Event& e) { return event(e) || keys::event(e) || autosave::event(e); }); }
void open() { list = album::photos(); at = 0; slide = 0; shown = true; opened = SDL_GetTicks(); nobk::panel::set_screen_open(true); }
bool event(const SDL_Event& e) {
    if (!shown) return false;
    if (e.type == SDL_EVENT_KEY_DOWN && keys::own(e) == SDL_SCANCODE_P) { if (!e.key.repeat && SDL_GetTicks() - opened > 150) close(); return true; }
    if (e.type == SDL_EVENT_KEY_DOWN) {
        switch (e.key.scancode) {
        case SDL_SCANCODE_A: case SDL_SCANCODE_LEFT: move(-1); break; case SDL_SCANCODE_D: case SDL_SCANCODE_RIGHT: move(1); break;
        case SDL_SCANCODE_E: case SDL_SCANCODE_RETURN: if (!e.key.repeat) send(); break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: if (!e.key.repeat && SDL_GetTicks() - opened > 150) close(); break; default: break; }
        return true;
    }
    if (e.type == SDL_EVENT_MOUSE_WHEEL) { move(e.wheel.y > 0 ? -1 : 1); return true; }
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) { int w = 1, h = 1; if (SDL_Window* v = SDL_GetWindowFromID(e.button.windowID)) SDL_GetWindowSize(v, &w, &h); if (e.button.button == SDL_BUTTON_RIGHT) close(); else if (e.button.x < w * .3f) move(-1); else if (e.button.x > w * .7f) move(1); else send(); return true; }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (e.gbutton.button) { case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: move(-1); break; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: move(1); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: send(); break; case SDL_GAMEPAD_BUTTON_EAST: close(); break; case SDL_GAMEPAD_BUTTON_DPAD_UP: if (SDL_GetTicks() - opened > 150) close(); break; default: break; }
        return true;
    }
    return e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_MOUSE_MOTION;
}
}
