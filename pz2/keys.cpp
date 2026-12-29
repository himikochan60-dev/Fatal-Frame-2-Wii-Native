#include "keys.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <imgui.h>
#include "pad.h"
#include "nobk/host.hpp"
#include "nobk/settings.hpp"
namespace pz2::keys {
namespace {
constexpr int kCodes = kMouse + 8, kButtons = 102;
struct Action { const char* label; int key, pad; };   // pad -1: the stick, or fixed because the menus need it
constexpr Action kActions[] = {
    {"Walk forward", SDL_SCANCODE_W, -1}, {"Walk back", SDL_SCANCODE_S, -1}, {"Left", SDL_SCANCODE_A, -1}, {"Right", SDL_SCANCODE_D, -1}, {"Run, lock on to a ghost", SDL_SCANCODE_LSHIFT, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"Look at, pick up, confirm", SDL_SCANCODE_E, SDL_GAMEPAD_BUTTON_SOUTH}, {"Raise the Camera Obscura", kMouse + SDL_BUTTON_RIGHT, kLeftTrigger}, {"Take a photograph", kMouse + SDL_BUTTON_LEFT, kRightTrigger}, {"Lens effect", SDL_SCANCODE_Q, SDL_GAMEPAD_BUTTON_WEST},
    {"Turn round, evade", SDL_SCANCODE_R, SDL_GAMEPAD_BUTTON_RIGHT_STICK}, {"Step to the side (hold)", SDL_SCANCODE_C, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {"Menu", SDL_SCANCODE_TAB, SDL_GAMEPAD_BUTTON_NORTH}, {"Map", SDL_SCANCODE_M, SDL_GAMEPAD_BUTTON_BACK}, {"Your photographs", SDL_SCANCODE_P, -1},
};
constexpr int kCount = int(std::size(kActions));
std::array<std::atomic<std::uint16_t>, kCodes> to_own, to_real; std::array<std::atomic<std::uint8_t>, kButtons> pad_real; std::atomic<unsigned> changes{1};
void plain() { for (int i = 0; i < kCodes; ++i) to_own[i] = to_real[i] = std::uint16_t(i); for (int i = 0; i < kButtons; ++i) pad_real[i] = std::uint8_t(i); }
const bool ready = (plain(), true);
bool allowed(int c) {   // the menus, the panel and the window keep theirs
    if (c >= kMouse) return c > kMouse && c < kCodes;
    if (c <= 0 || c >= SDL_SCANCODE_COUNT || (c >= SDL_SCANCODE_F1 && c <= SDL_SCANCODE_F12)) return false;
    for (int k : {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_LGUI, SDL_SCANCODE_RGUI, SDL_SCANCODE_PRINTSCREEN}) if (c == k) return false;
    return true;
}
bool allowed_pad(int b) { return b == kLeftTrigger || b == kRightTrigger || (b >= 0 && b < SDL_GAMEPAD_BUTTON_COUNT && b != SDL_GAMEPAD_BUTTON_START && b != SDL_GAMEPAD_BUTTON_GUIDE && b != SDL_GAMEPAD_BUTTON_EAST && (b < SDL_GAMEPAD_BUTTON_DPAD_UP || b > SDL_GAMEPAD_BUTTON_DPAD_RIGHT)); }
void put(int mine, int code) { const int before = to_real[mine], other = to_own[code]; to_real[mine] = std::uint16_t(code); to_own[code] = std::uint16_t(mine); to_real[other] = std::uint16_t(before); to_own[before] = std::uint16_t(other); }
void put_pad(int mine, int button) { const int before = pad_real[mine]; for (auto& p : pad_real) if (p == button) { p = std::uint8_t(before); break; } pad_real[mine] = std::uint8_t(button); }
void store() {
    std::string k, p; for (int i = 0; i < kCodes; ++i) if (to_real[i] != i) k += (k.empty() ? "" : " ") + std::to_string(i) + ":" + std::to_string(to_real[i]);
    for (int i = 0; i < kButtons; ++i) if (pad_real[i] != i) p += (p.empty() ? "" : " ") + std::to_string(i) + ":" + std::to_string(pad_real[i]);
    nobk::settings::set("keys", k); nobk::settings::set("buttons", p); ++changes; pad_focus(false); pad_focus(true);   // nothing stays pressed under its old name
}
template <class F> void pairs(const std::string& s, F fn) { const char* p = s.c_str(); for (int a, b, n; std::sscanf(p, "%d:%d%n", &a, &b, &n) == 2;) { fn(a, b); p += n; while (*p == ' ') ++p; } }
// ---- the screen
bool shown = false, waiting = false, for_pad = false; int at = 0; float fade = 0; Uint64 opened = 0, said_until = 0; std::string said; ImVec2 top, cell; int over = -1;
void close() { shown = waiting = false; nobk::panel::set_screen_open(false); }
void say(const std::string& t) { said = t; said_until = SDL_GetTicks() + 3500; }
void press(bool pad) {
    if (at == kCount) { plain(); store(); say("All keys and buttons as at the start"); return; }
    if (at > kCount) { close(); return; }
    if (pad && kActions[at].pad < 0) { say("This stays where it is on a controller"); return; } waiting = true; for_pad = pad;
}
void took(int code) {
    const auto& a = kActions[at]; if (for_pad ? !allowed_pad(code) : !allowed(code)) { say("That one is needed elsewhere. Choose another."); return; }
    if (for_pad) put_pad(a.pad, code); else put(a.key, code); waiting = false; store();
}
void step(int by) { at = (at + by + kCount + 2) % (kCount + 2); }
}
int own(int code) { return code >= 0 && code < kCodes ? int(to_own[code]) : code; }
int real(int code) { return code >= 0 && code < kCodes ? int(to_real[code]) : code; }
int real_pad(int b) { return b >= 0 && b < kButtons ? int(pad_real[b]) : b; }
int own(const SDL_Event& e) { return e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP ? own(int(e.key.scancode)) : e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP ? own(kMouse + e.button.button) : -1; }
bool held(SDL_Gamepad* pad, int code) {
    if (!pad) return false; const int b = real_pad(code); if (b == kLeftTrigger || b == kRightTrigger) return SDL_GetGamepadAxis(pad, b == kLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
    return SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
}
std::string name(int code, bool in_a_text) {
    const int c = real(code);
    if (c >= kMouse) { static constexpr const char* text[] = {"", "the left mouse button", "the mouse wheel button", "the right mouse button", "the back mouse button", "the front mouse button"}; static constexpr const char* key[] = {"", "Left button", "Wheel", "Right button", "Mouse 4", "Mouse 5"}; const int b = std::min(c - kMouse, 5); return in_a_text ? text[b] : key[b]; }
    static constexpr struct { int code; const char* name; } kNames[] = {{SDL_SCANCODE_LSHIFT, "Shift"}, {SDL_SCANCODE_RSHIFT, "R Shift"}, {SDL_SCANCODE_LCTRL, "Ctrl"}, {SDL_SCANCODE_RCTRL, "R Ctrl"}, {SDL_SCANCODE_LALT, "Alt"}, {SDL_SCANCODE_RALT, "Alt Gr"}, {SDL_SCANCODE_CAPSLOCK, "Caps"}, {SDL_SCANCODE_PAGEUP, "PgUp"}, {SDL_SCANCODE_PAGEDOWN, "PgDn"}, {SDL_SCANCODE_INSERT, "Ins"}, {SDL_SCANCODE_DELETE, "Del"}, {SDL_SCANCODE_SPACE, "Space"}, {SDL_SCANCODE_TAB, "Tab"}, {SDL_SCANCODE_ESCAPE, "Esc"}};
    for (const auto& n : kNames) if (n.code == c) return n.name;
    const auto letters = [](const char* s) { std::string t = s ? s : ""; bool good = !t.empty(); for (char q : t) good &= (q >= 'A' && q <= 'Z') || (q >= 'a' && q <= 'z') || (q >= '0' && q <= '9') || q == ' '; if (t.starts_with("Keypad ")) t = "Num " + t.substr(7); if (t.size() == 1 && t[0] >= 'a' && t[0] <= 'z') t[0] = char(t[0] - 32); return good ? t : std::string(); };
    if (const auto t = letters(SDL_GetKeyName(SDL_GetKeyFromScancode(SDL_Scancode(c), SDL_KMOD_NONE, false))); !t.empty()) return t;   // what is printed on this keyboard
    if (const auto t = letters(SDL_GetScancodeName(SDL_Scancode(c))); !t.empty()) return t;
    static constexpr struct { int code; const char* name; } kMarks[] = {{SDL_SCANCODE_MINUS, "Minus"}, {SDL_SCANCODE_EQUALS, "Equals"}, {SDL_SCANCODE_LEFTBRACKET, "Bracket"}, {SDL_SCANCODE_RIGHTBRACKET, "Bracket 2"}, {SDL_SCANCODE_SEMICOLON, "Semicolon"}, {SDL_SCANCODE_APOSTROPHE, "Quote"}, {SDL_SCANCODE_COMMA, "Comma"}, {SDL_SCANCODE_PERIOD, "Period"}, {SDL_SCANCODE_SLASH, "Slash"}, {SDL_SCANCODE_BACKSLASH, "Backslash"}, {SDL_SCANCODE_GRAVE, "Grave"}, {SDL_SCANCODE_NONUSBACKSLASH, "Less"}};
    for (const auto& n : kMarks) if (n.code == c) return n.name; return "Key " + std::to_string(c);
}
std::string pad_name(int b, bool ps) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return ps ? "Cross" : "A"; case SDL_GAMEPAD_BUTTON_EAST: return ps ? "Circle" : "B"; case SDL_GAMEPAD_BUTTON_WEST: return ps ? "Square" : "X"; case SDL_GAMEPAD_BUTTON_NORTH: return ps ? "Triangle" : "Y";
    case SDL_GAMEPAD_BUTTON_BACK: return ps ? "Share" : "Back"; case SDL_GAMEPAD_BUTTON_START: return ps ? "Options" : "Start"; case SDL_GAMEPAD_BUTTON_LEFT_STICK: return ps ? "L3" : "LS"; case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return ps ? "R3" : "RS";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return ps ? "L1" : "LB"; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return ps ? "R1" : "RB"; case kLeftTrigger: return ps ? "L2" : "LT"; case kRightTrigger: return ps ? "R2" : "RT"; case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "Touchpad"; case SDL_GAMEPAD_BUTTON_MISC1: return "Mic"; default: return "Paddle";
    }
}
unsigned version() { return changes; }
void start() {
    pairs(nobk::settings::get("keys"), [](int a, int b) { if (a > 0 && a < kCodes && allowed(b) && to_real[a] != b) put(a, b); });
    pairs(nobk::settings::get("buttons"), [](int a, int b) { if (a >= 0 && a < kButtons && allowed_pad(b)) put_pad(a, b); }); ++changes;
}
void open() { shown = true; waiting = false; at = 0; opened = SDL_GetTicks(); said_until = 0; nobk::panel::set_screen_open(true); }
void draw() {
    fade += ((shown ? 1.f : 0.f) - fade) * std::min(1.f, ImGui::GetIO().DeltaTime * 12); if (fade < .01f) return;
    ImDrawList* d = ImGui::GetBackgroundDrawList(); const ImVec2 s = ImGui::GetIO().DisplaySize; const float u = s.y / 100; ImFont* f = ImGui::GetFont(); const auto ink = [&](int r, int g, int b, float a) { return IM_COL32(r, g, b, int(255 * a * fade)); };
    const auto text = [&](float size, float x, float y, ImU32 c, const std::string& t, float side) { const ImVec2 z = f->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()); d->AddText(f, size, {x - z.x * side, y}, c, t.c_str()); return z.x; };
    d->AddRectFilled({0, 0}, s, ink(6, 4, 6, .88f)); text(5.2f * u, s.x / 2, 4 * u, ink(232, 220, 204, 1), "Keys and buttons", .5f); d->AddRectFilled({s.x / 2 - 14 * u, 11 * u}, {s.x / 2 + 14 * u, 11.25f * u}, ink(168, 40, 34, .9f));
    const int hands = pad_hands(); const bool ps = hands == 2; const float left = s.x / 2 - 58 * u, right = s.x / 2 + 58 * u, high = 4.55f * u; top = {left, 18.5f * u}; cell = {right - left, high};
    const float kx = s.x / 2 + 18 * u, px = s.x / 2 + 45 * u; text(2.1f * u, kx, 14.6f * u, ink(160, 148, 138, 1), "Keyboard and mouse", .5f); text(2.1f * u, px, 14.6f * u, ink(160, 148, 138, 1), "Controller", .5f);
    const float beat = .6f + .4f * std::sin(float(SDL_GetTicks()) * .006f);
    for (int i = 0; i < kCount + 2; ++i) {
        const float y = top.y + i * high + (i >= kCount ? 1.2f * u : 0); if (i == at) { d->AddRectFilled({left, y}, {right, y + high * .94f}, ink(120, 28, 26, .55f), .6f * u); d->AddRectFilled({left, y}, {left + .45f * u, y + high * .94f}, ink(214, 74, 60, 1)); }
        const ImU32 c = i == at ? ink(244, 234, 220, 1) : ink(198, 186, 172, 1); const float ty = y + high * .16f;
        if (i >= kCount) { text(2.7f * u, left + 2.4f * u, ty, c, i == kCount ? "Set everything back" : "Done", 0); continue; }
        const auto& a = kActions[i]; text(2.7f * u, left + 2.4f * u, ty, c, a.label, 0);
        const auto cap = [&](float x, const std::string& t, bool own, bool asks) { const float w = std::max(5.f * u, f->CalcTextSizeA(2.4f * u, FLT_MAX, 0, t.c_str()).x + 2.6f * u); d->AddRectFilled({x - w / 2, y + high * .08f}, {x + w / 2, y + high * .86f}, asks ? ink(214, 74, 60, beat) : own ? ink(62, 54, 54, 1) : ink(96, 44, 38, 1), .7f * u); d->AddRect({x - w / 2, y + high * .08f}, {x + w / 2, y + high * .86f}, ink(150, 138, 126, .5f), .7f * u); text(2.4f * u, x, y + high * .2f, ink(236, 226, 212, 1), t, .5f); };
        const bool asks = waiting && i == at; cap(kx, asks && !for_pad ? "Press a key..." : name(a.key), real(a.key) == a.key, asks && !for_pad);
        if (a.pad >= 0) cap(px, asks && for_pad ? "Press a button..." : pad_name(real_pad(a.pad), ps), real_pad(a.pad) == a.pad, asks && for_pad); else text(2.2f * u, px, y + high * .22f, ink(130, 120, 112, 1), i < 4 ? "Left stick" : "D-pad up", .5f);
    }
    const std::string yes = hands == 0 ? "E" : ps ? "Cross" : "A", no = hands == 0 ? "Esc" : ps ? "Circle" : "B", stop = for_pad ? (ps ? "Options" : "Start") : "Esc";
    const std::string help = SDL_GetTicks() < said_until ? said : waiting ? stop + "  leave it as it is" : yes + "  change        " + no + "  back        A key that is taken changes places"; text(2.3f * u, s.x / 2, 94 * u, ink(196, 184, 170, 1), help, .5f);
}
bool event(const SDL_Event& e) {
    if (!shown) return false; const bool fresh = SDL_GetTicks() - opened > 200;
    if (waiting) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) { if (e.key.scancode == SDL_SCANCODE_ESCAPE) waiting = false; else if (!for_pad) took(int(e.key.scancode)); }
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !for_pad) took(kMouse + e.button.button);
        else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START) waiting = false; else if (for_pad) took(int(e.gbutton.button)); }
        else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && for_pad && e.gaxis.value > 16000 && (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) took(e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? kLeftTrigger : kRightTrigger);
        return e.type != SDL_EVENT_GAMEPAD_ADDED && e.type != SDL_EVENT_GAMEPAD_REMOVED;
    }
    if (e.type == SDL_EVENT_KEY_DOWN) {
        switch (e.key.scancode) { case SDL_SCANCODE_W: case SDL_SCANCODE_UP: step(-1); break; case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: step(1); break; case SDL_SCANCODE_E: case SDL_SCANCODE_RETURN: if (!e.key.repeat && fresh) press(false); break; case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: if (!e.key.repeat && fresh) close(); break; default: break; } return true;
    }
    if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        const float mx = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x, my = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y; const float scale = [&] { SDL_Window* v = SDL_GetWindowFromID(e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.windowID : e.button.windowID); int w = 1, h = 1; if (v) SDL_GetWindowSize(v, &w, &h); return ImGui::GetIO().DisplaySize.y / float(std::max(1, h)); }();
        over = -1; if (cell.y > 0 && mx * scale > top.x && mx * scale < top.x + cell.x) { const float r = (my * scale - top.y) / cell.y; const int i = int(std::floor(r < kCount ? r : r - .26f)); if (r >= 0 && i < kCount + 2) over = i; }
        if (over >= 0) at = over; if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && fresh) { if (e.button.button == SDL_BUTTON_RIGHT) close(); else if (over >= 0) press(false); } return true;
    }
    if (e.type == SDL_EVENT_MOUSE_WHEEL) { step(e.wheel.y > 0 ? -1 : 1); return true; }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { switch (e.gbutton.button) { case SDL_GAMEPAD_BUTTON_DPAD_UP: step(-1); break; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: step(1); break; case SDL_GAMEPAD_BUTTON_SOUTH: if (fresh) press(true); break; case SDL_GAMEPAD_BUTTON_EAST: if (fresh) close(); break; default: break; } return true; }
    return e.type == SDL_EVENT_TEXT_INPUT;
}
}
