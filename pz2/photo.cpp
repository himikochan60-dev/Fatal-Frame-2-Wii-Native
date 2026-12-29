#include "photo.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <imgui.h>
#include "clock.h"
#include "album.h"
#include "keys.h"
#include "menu.h"
#include "pad.h"
#include "nobk/host.hpp"
#include "nobk/sdk_compat.h"
#include "render_pixels.h"
namespace fs = std::filesystem;
namespace pz2::photo {
namespace {
struct V { double x = 0, y = 0, z = 0; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } V operator*(V a, double k) { return {a.x * k, a.y * k, a.z * k}; } double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; } V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V about(V v, V n, double by) { const double c = std::cos(by), s = std::sin(by); return v * c + cross(n, v) * s + n * (dot(n, v) * (1 - c)); }
constexpr double kReach = 3000, kPace = 420;   // 250 of the game's units are about a metre
enum class State { off, asked, still } state = State::off; Uint64 since = 0, last = 0, opened = 0; V place, up{0, 1, 0}; double yaw = 0, pitch = 0, roll = 0, zoom = 1, fast = 1; bool shot = false, hints = true; int hush = 0; bool held[SDL_SCANCODE_COUNT]; SDL_Gamepad* pad = nullptr;
std::mutex lock; std::string mine, trouble; bool keeping = false;   // the picture taken last, as the album names it
void share() { std::lock_guard g(lock); if (!mine.empty() && !album::is_sent(mine) && !album::sending(mine)) album::send(mine); }
void leave() { if (state == State::off) return; if (state == State::still) uc::set_clock_slow(1); state = State::off; nobk::panel::set_screen_open(false); }
double stick(SDL_GamepadAxis a) { const double v = pad ? SDL_GetGamepadAxis(pad, a) / 32767. : 0; return std::abs(v) < .14 ? 0 : (v - std::copysign(.14, v)) / .86; }
void axes(V& right, V& over, V& back) { right = about({1, 0, 0}, up, yaw); over = about({0, 1, 0}, up, yaw); back = about({0, 0, 1}, up, yaw); over = about(over, right, pitch); back = about(back, right, pitch); right = about(right, back, roll); over = about(over, back, roll); }
}
bool active() { return state != State::off; } bool frozen() { return state == State::still; } bool bare() { return hush > 0; }
fs::path other; void folder(const fs::path& p) { other = p; }
double stood = 0; double waited() { return stood; }
bool wanted = false; void soon() { wanted = true; }
void toggle() {
    if (active()) { leave(); return; } if (nobk::panel::open()) return;
    float axis[3], pivot[3]; if (!look_wanted() || !look_axis(axis, pivot)) { nobk::panel::notice("The free camera is there while you walk about."); return; }
    const double n = std::hypot(axis[0], axis[1], axis[2]); up = n > 1e-6 ? V{axis[0] / n, axis[1] / n, axis[2] / n} : V{0, 1, 0}; if (up.y < 0) up = up * -1;
    std::fill(std::begin(held), std::end(held), false); place = {}; yaw = pitch = roll = 0; zoom = 1; shot = false; hush = 0; { std::lock_guard g(lock); mine.clear(); trouble.clear(); } state = State::asked; since = last = opened = SDL_GetTicks(); nobk::panel::set_screen_open(true);
}
void frame() {
    const Uint64 t = SDL_GetTicks(); const double dt = std::min(.1, (t - last) / 1e3); last = t; if (wanted && !nobk::panel::open()) { wanted = false; toggle(); } if (!active()) return;
    if (state == State::asked) { if (t - since > 2500) { nobk::panel::notice("The free camera is there while you walk about."); leave(); } return; }   // the last few steps are drawn wide and without the map
    stood += dt;
    if (!pad || !SDL_GamepadConnected(pad)) { pad = nullptr; int n = 0; if (SDL_JoystickID* l = SDL_GetGamepads(&n)) { if (n) pad = SDL_GetGamepadFromID(l[0]); SDL_free(l); } }
    const bool* k = held; const auto key = [&](SDL_Scancode a, SDL_Scancode b) { return (k[a] ? 1. : 0.) - (k[b] ? 1. : 0.); };
    fast = k[SDL_SCANCODE_LSHIFT] ? 3 : k[SDL_SCANCODE_LCTRL] ? .25 : 1; if (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) fast = 3;
    yaw -= stick(SDL_GAMEPAD_AXIS_RIGHTX) * 1.8 * dt / zoom; pitch = std::clamp(pitch - stick(SDL_GAMEPAD_AXIS_RIGHTY) * 1.3 * dt / zoom, -1.45, 1.45);
    if (pad) { zoom = std::clamp(zoom * std::exp((stick(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) - stick(SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) * dt), .6, 5.); }
    roll = std::clamp(roll + key(SDL_SCANCODE_Z, SDL_SCANCODE_X) * .6 * dt, -.8, .8);
    V r, o, b; axes(r, o, b); const double go = kPace * fast * dt; const double lift = key(SDL_SCANCODE_E, SDL_SCANCODE_Q) + (pad ? (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP) ? 1 : 0) - (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? 1 : 0) : 0);
    place = place + r * ((key(SDL_SCANCODE_D, SDL_SCANCODE_A) + stick(SDL_GAMEPAD_AXIS_LEFTX)) * go) + b * ((key(SDL_SCANCODE_S, SDL_SCANCODE_W) + stick(SDL_GAMEPAD_AXIS_LEFTY)) * go) + up * (lift * go);
    if (const double d = std::sqrt(dot(place, place)); d > kReach) place = place * (kReach / d);
}
bool view(std::array<std::array<float, 4>, 3>& m, float& lens) {
    if (!frozen()) return false; V a[3]; axes(a[0], a[1], a[2]); for (int i = 0; i < 3; ++i) m[size_t(i)] = {float(a[i].x), float(a[i].y), float(a[i].z), float(-dot(a[i], place))}; lens = float(zoom); return true;
}
void stand() { if (state == State::asked && SDL_GetTicks() - since > 120) { state = State::still; uc::set_clock_slow(1000000); } }
bool take() { if (hush && !--hush) { shot = false; return true; } return false; }
void kept(const Kept& p) {
    const char* pictures = SDL_GetUserFolder(SDL_FOLDER_PICTURES); const fs::path to = !other.empty() ? other : (pictures ? fs::path(reinterpret_cast<const char8_t*>(pictures)) : fs::current_path()) / "NOBK.Online" / "Project Zero 2";
    uc::RenderPixels q; q.width = p.width; q.height = p.height; q.rgba.assign(static_cast<const uint8_t*>(p.rgba), static_cast<const uint8_t*>(p.rgba) + size_t(p.width) * p.height * 4);
    { std::lock_guard g(lock); mine.clear(); trouble.clear(); keeping = true; } std::thread([to, room = p.room, q = std::move(q)]() mutable { try { std::error_code ec; fs::create_directories(to, ec); std::time_t t = std::time(nullptr); std::tm b{};
#ifdef _WIN32
        localtime_s(&b, &t);
#else
        localtime_r(&t, &b);
#endif
        char n[64]; std::strftime(n, sizeof n, "%Y-%m-%d %H.%M.%S", &b); fs::path f = to / (std::string(n) + ".png"); for (int i = 2; fs::exists(f, ec); ++i) f = to / (std::string(n) + " " + std::to_string(i) + ".png"); uc::save_png(q, f); std::fprintf(stderr, "[photo] %s %ux%u\n", f.string().c_str(), q.width, q.height); const std::string n2 = album::free_shot(std::move(q), room); std::lock_guard g(lock); mine = n2; keeping = false;
    } catch (const std::exception& e) { std::fprintf(stderr, "[photo] %s\n", e.what()); std::lock_guard g(lock); trouble = "The picture could not be saved."; keeping = false; } }).detach();
}
bool event(const SDL_Event& e) {
    if (active() && nobk::panel::sign_in_shown()) { std::fill(std::begin(held), std::end(held), false); return false; }   // sharing asked for the name first
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F10) { toggle(); return true; }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK || e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) if (SDL_Gamepad* p = SDL_GetGamepadFromID(e.gbutton.which); p && SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_LEFT_STICK) && SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) { toggle(); return true; }
    if (!active()) return false; if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.scancode < SDL_SCANCODE_COUNT) held[e.key.scancode] = e.type == SDL_EVENT_KEY_DOWN; if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) std::fill(std::begin(held), std::end(held), false); const bool still = frozen(), fresh = SDL_GetTicks() - opened > 300;
    if (e.type == SDL_EVENT_MOUSE_MOTION) { if (still) { yaw -= e.motion.xrel * .0022 / zoom; pitch = std::clamp(pitch - e.motion.yrel * .0022 / zoom, -1.45, 1.45); } return true; }
    if (e.type == SDL_EVENT_MOUSE_WHEEL) { zoom = std::clamp(zoom * std::exp(e.wheel.y * .08), .6, 5.); return true; }
    const auto press = [&] { if (still && !hush) hush = 3; };
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) { if (e.button.button == SDL_BUTTON_LEFT) press(); else if (e.button.button == SDL_BUTTON_RIGHT && fresh) leave(); return true; }
    if (e.type == SDL_EVENT_KEY_DOWN) { if (!e.key.repeat) switch (e.key.scancode) { case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RETURN: press(); break; case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_F1: if (fresh) leave(); break; case SDL_SCANCODE_R: place = {}; yaw = pitch = roll = 0; zoom = 1; break; case SDL_SCANCODE_H: hints = !hints; break; case SDL_SCANCODE_G: share(); break; default: break; } return true; }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { switch (e.gbutton.button) { case SDL_GAMEPAD_BUTTON_SOUTH: press(); break; case SDL_GAMEPAD_BUTTON_EAST: if (fresh) leave(); break; case SDL_GAMEPAD_BUTTON_NORTH: hints = !hints; break; case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: share(); break; case SDL_GAMEPAD_BUTTON_WEST: place = {}; yaw = pitch = roll = 0; zoom = 1; break; default: break; } return true; }
    return e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION || e.type == SDL_EVENT_TEXT_INPUT;
}
namespace {
// The game's letters, thin golden lines and dark strip, as its own messages have them (menu.h draws the same into the game's picture; here the game stands still).
std::unique_ptr<rex::ui::ImmediateTexture> letters; bool looked = false;
float width(const std::string& s) { float w = 0; for (char c : s) w += menu::glyph(c).step; return w; }
void write(ImDrawList* d, float x, float y, float k, ImU32 c, const std::string& s) {   // k: dots of the screen for one of the game's 456
    const float kx = k * (16.f / 9) / (640.f / 456); for (char ch : s) { const auto g = menu::glyph(ch); if (g.width > 0) d->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(letters.get()))), {x, y}, {x + g.width * kx, y + 24 * k}, {g.u0, g.v0}, {g.u1, g.v1}, c); x += g.step * kx; }
}
}
void draw() {
    if (!frozen() || !hints || hush || nobk::panel::sign_in_shown()) return; ImDrawList* d = ImGui::GetBackgroundDrawList(); const ImVec2 s = ImGui::GetIO().DisplaySize;
    if (!looked) { looked = true; std::vector<uint8_t> v; int w = 0, h = 0; if (menu::letters_rgba(v, w, h)) letters = nobk::panel::picture(uint32_t(w), uint32_t(h), v.data()); } if (!letters) return;
    const int hands = pad_hands(); const bool ps = hands == 2; using Row = std::vector<std::pair<std::string, std::string>>; std::string name, bad; bool busy; { std::lock_guard g(lock); name = mine; bad = trouble; busy = keeping; }
    const Row keys = hands == 0 ? Row{{"Mouse", "Look"}, {"W A S D", "Move"}, {"Q E", "Down, up"}, {"Wheel", "Zoom"}, {"Z X", "Tilt"}, {"Shift", "Faster"}, {"R", "Reset the view"}}
        : ps ? Row{{"Right stick", "Look"}, {"Left stick", "Move"}, {"D-pad", "Up, down"}, {"L2 R2", "Zoom"}, {"R1", "Faster"}, {"Square", "Reset the view"}}
             : Row{{"Right stick", "Look"}, {"Left stick", "Move"}, {"D-pad", "Up, down"}, {"LT RT", "Zoom"}, {"RB", "Faster"}, {"X", "Reset the view"}};
    const Row acts{{hands == 0 ? "Space" : ps ? "Cross" : "A", "Take the picture"}, {hands == 0 ? "H" : ps ? "Triangle" : "Y", "Hide this"}, {hands == 0 ? "Esc" : ps ? "Circle" : "B", "Leave"}};
    Row below; if (!bad.empty()) below = {{"", bad}}; else if (busy) below = {{"", "Keeping the picture ..."}}; else if (!name.empty()) { if (album::is_sent(name)) below = {{"", "It is in the Spirit Album on nobkonline.com"}}; else if (album::sending(name)) below = {{"", "It is on its way ..."}}; else below = {{"", "Kept in your Pictures folder."}, {hands == 0 ? "G" : ps ? "L1" : "LB", "Share it on NOBK.Online"}}; }
    const float gap = 9, apart = 22; const auto wide = [&](const Row& r) { float w = -apart; for (const auto& [k, t] : r) w += (k.empty() ? 0 : width(k) + gap) + width(t) + apart; return w; };
    float u = s.y / 456 * .8f; const float kx = (16.f / 9) / (640.f / 456); u = std::min(u, (s.x * .95f) / (wide(keys) * kx)); const float line = 25 * u, high = line * (below.empty() ? 2 : 3) + 12 * u, top = s.y - high - 10 * u;
    const auto across = [&](float y, float h, ImU32 mid) { const ImU32 none = mid & ~IM_COL32_A_MASK; const float a = s.x * .02f, b = s.x * .12f; d->AddRectFilledMultiColor({a, y}, {b, y + h}, none, mid, mid, none); d->AddRectFilled({b, y}, {s.x - b, y + h}, mid); d->AddRectFilledMultiColor({s.x - b, y}, {s.x - a, y + h}, mid, none, none, mid); };
    across(top, high, IM_COL32(4, 3, 3, 205)); const float thin = std::max(1.f, 1.3f * u); across(top, thin, IM_COL32(190, 158, 98, 255)); across(top + high - thin, thin, IM_COL32(190, 158, 98, 255));
    const auto put = [&](const Row& r, float y) { float x = s.x / 2 - wide(r) * u * kx / 2; for (const auto& [k, t] : r) { if (!k.empty()) { write(d, x, y, u, IM_COL32(230, 212, 160, 255), k); x += (width(k) + gap) * u * kx; } write(d, x, y, u, IM_COL32(160, 154, 122, 255), t); x += (width(t) + apart) * u * kx; } };
    if (!below.empty()) put(below, top + 6 * u); put(keys, top + high - line * 2 - 5 * u); put(acts, top + high - line - 5 * u);
}
}
