#include <bit>
// Keyboard, mouse and controller as the Wii Remote and Nunchuk the game asks for (KPADReadEx, WPADProbe), and a look of our own instead of the remote's tilt.
#include "pad.h"
#include "keys.h"
#include "autosave.h"
#include "achievements.h"
#include "collection.h"
#include "menu.h"
#include "ppc_rt.h"
#include "clock.h"
#include "guest_call.h"
#include "gx_write_watch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <sstream>
#include <tuple>
#include <vector>
namespace {
struct Key { SDL_Scancode code; uint32_t button; };
// the same in every place; what depends on the place is in keys()
constexpr Key kKeys[] = {{SDL_SCANCODE_E, pz2::kA}, {SDL_SCANCODE_RETURN, pz2::kA}, {SDL_SCANCODE_TAB, pz2::kMinus}, {SDL_SCANCODE_I, pz2::kMinus}, {SDL_SCANCODE_M, pz2::kPlus}, {SDL_SCANCODE_C, pz2::kC}, {SDL_SCANCODE_ESCAPE, pz2::kOne}, {SDL_SCANCODE_2, pz2::kTwo},
    {SDL_SCANCODE_UP, pz2::kUp}, {SDL_SCANCODE_DOWN, pz2::kDown}, {SDL_SCANCODE_LEFT, pz2::kLeft}, {SDL_SCANCODE_RIGHT, pz2::kRight}};
constexpr uint32_t kRun = pz2::kZ;
std::atomic<int> hands{0};
std::mutex lock;
bool down[SDL_SCANCODE_COUNT]; uint32_t mouse; float x, y, w = 1280, h = 720; bool inside, focused = true;
struct Step { double at, until; uint32_t buttons; float sx, sy; bool turn = false; }; std::vector<Step> script; uint64_t start = uc::now_ticks();
pz2::PadSettings set; bool blocked = false, starting = false; uint64_t starting_at = 0;
// Native look: what the mouse (and the right stick) turned since the game last asked, in radians. Up is negative, as in the game.
constexpr double kRadiansPerDot = 0.0022; double look_yaw = 0, look_pitch = 0, field_pitch = 0; uint64_t looked_at = 0; double done_yaw = 0, pitch_high = 1, pitch_low = -1; bool held_look = false; float look_line[6] = {0, 1, 0, 0, 0, -700}; bool face_camera = false, free_held = false, wish = false; double free_at = 0, wish_angle = 0; uint64_t free_seen = 0; bool look_field = false;
bool look_active() { return looked_at && uc::now_ticks() - looked_at < uc::ms_to_ticks(250); }
// a controller, any that SDL knows (DualSense without Steam Input among them)
SDL_Gamepad* pad = nullptr; uint64_t pad_looked = 0; bool run_on = false, run_was = false; uint64_t turn_until = 0, shook_until = 0, jolted_until = 0;
struct PadKey { SDL_GamepadButton code; uint32_t button; };
constexpr PadKey kPad[] = {{SDL_GAMEPAD_BUTTON_SOUTH, pz2::kA}, {SDL_GAMEPAD_BUTTON_NORTH, pz2::kMinus}, {SDL_GAMEPAD_BUTTON_BACK, pz2::kPlus}, {SDL_GAMEPAD_BUTTON_START, pz2::kOne}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, pz2::kC}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, kRun},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, pz2::kUp}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, pz2::kDown}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, pz2::kLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, pz2::kRight}};
void stick(SDL_GamepadAxis ax, SDL_GamepadAxis ay, float& sx, float& sy) {   // round dead zone, the rest spread over the whole way
    const float a = SDL_GetGamepadAxis(pad, ax) / 32767.f, b = SDL_GetGamepadAxis(pad, ay) / 32767.f, n = std::hypot(a, b), z = float(set.deadzone);
    if (n <= z) { sx = sy = 0; return; } const float k = std::min(1.f, (n - z) / (.96f - z)) / n; sx = a * k; sy = b * k;
}
uint64_t played = 0; bool from_play = false;   // tests: times counted from the first moment the player has control
double clock_for(bool, uint64_t now) { return !from_play ? double(now - start) / uc::kTimebaseHz : played ? double(now - played) / uc::kTimebaseHz : -1; }
// where the player is: the look the game asked for last tells it
enum class Place { other, field, finder }; uint64_t field_at = 0, finder_at = 0;
Place place() { const uint64_t now = uc::now_ticks(), last = std::max(field_at, finder_at); return !last || now - last > uc::ms_to_ticks(250) ? Place::other : finder_at > field_at ? Place::finder : Place::field; }
uint64_t finder_pulse = 0, place_since = 0; Place place_was = Place::other; bool finder_was = false, raised = false, asked_up = false, aim_menu = false; int wheel = 0; uint64_t wheel_until = 0; uint32_t wheel_key = 0;
bool pad_button(SDL_GamepadButton b) { return pad && focused && pz2::keys::held(pad, b); }
bool pad_trigger(SDL_GamepadAxis a) { return pad && focused && pz2::keys::held(pad, a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? pz2::keys::kLeftTrigger : pz2::keys::kRightTrigger); }
// ---- the walker of the tests
double auto_from = -1; struct Stop { int room; double x, z; }; std::vector<Stop> way; size_t way_at = 0; std::map<std::tuple<int, int, int>, int> been; double auto_at = 0, auto_x = 0, auto_z = 0, auto_aim = 0, auto_flip = 1; int auto_stuck = 0;
bool lantern = false, saving = false; std::atomic<bool> menu_opened{false}; double menu_at = -100, menu_left = -100;
// tests: a spirit of the game's own list (8048E3F0, 120 bytes each: place at +4) comes before her; the ten in the game stand at 805D1360, 1792 bytes each, +948 what they do
std::vector<int> ghosts; size_t ghost_at = 0; double ghost_due = 0, ghost_from = 0; bool defend = true; uint32_t ghost_place = 0; int ghost_slot = -1;
constexpr uint32_t kGhosts = 0x8048E3F0, kSlots = 0x805D1360, kSlot = 1792;
int alive(ppc::Ctx& c) { for (int i = 0; ghost_at && i < 10; ++i) { const uint32_t s = kSlots + uint32_t(i) * kSlot; if (ppc::rd32(c, s + 948) && int16_t(ppc::rd16(c, s + 1152)) == ghosts[ghost_at - 1] && !ppc::rd8(c, s + 1179)) return i; } return -1; }
void call_ghost(ppc::Ctx& c, double t) {   // guest thread, while walking
    if (!ghost_due) for (int i = 0; i < 4 && ppc::rd8(c, 0x8061FD08); ++i) { ppc::Ctx saved = c; c.r[1] = (c.r[1] - 0x400) & ~31u; uc::call_guest(c, 0x8012DD70, {}); c = saved; }   // the script's PHOTO_UNLOCK
    if (!ghost_due) for (uint32_t kind : {10u, 1u, 2u, 3u}) { const uint32_t i = 0x805E46C8 + kind * 8; std::fprintf(stderr, "[ghost] item %u: %08X %08X\n", kind, ppc::rd32(c, i), ppc::rd32(c, i + 4)); }   // 10 = the camera
    if (!ghost_due) ghost_due = t + 4; const int slot = alive(c); { static double said = 0; if (t - said > 1) { said = t; const uint32_t s = kSlots + uint32_t(std::max(slot, 0)) * kSlot; std::fprintf(stderr, "[ghost] %.1f slot %d state %d life %d mode %d at %.0f %.0f %.0f her %.0f %.0f finder %d\n", t, slot, int(ppc::rd32(c, s + 948)), int(int16_t(ppc::rd16(c, 0x8061F788))), int(ppc::rd32(c, c.r[13] - 0x5458)),
        ghost_place ? ppc::rdf32(c, s + ghost_place) : 0, ghost_place ? ppc::rdf32(c, s + ghost_place + 4) : 0, ghost_place ? ppc::rdf32(c, s + ghost_place + 8) : 0, ppc::rdf32(c, 0x8061F6E0), ppc::rdf32(c, 0x8061F6E8), int(place() == Place::finder)); } }
    if (slot >= 0) { ghost_due = t + 4; ghost_slot = slot; if (!ghost_place) for (uint32_t o = 0; o + 12 <= kSlot; o += 4) if (std::fabs(ppc::rdf32(c, kSlots + uint32_t(slot) * kSlot + o) - ppc::rdf32(c, kGhosts + uint32_t(ghosts[ghost_at - 1]) * 120 + 4)) < 60 && std::fabs(ppc::rdf32(c, kSlots + uint32_t(slot) * kSlot + o + 8) - ppc::rdf32(c, kGhosts + uint32_t(ghosts[ghost_at - 1]) * 120 + 12)) < 60) { ghost_place = o; std::fprintf(stderr, "[ghost] place at +%u\n", o); break; } return; }
    ghost_slot = -1; if (t < ghost_due || ghost_at >= ghosts.size()) return; ghost_due = t + 6; const uint32_t id = uint32_t(ghosts[ghost_at++]), row = kGhosts + id * 120; const float yaw = ppc::rdf32(c, 0x8061F994);
    ppc::wr32(c, row + 4, std::bit_cast<uint32_t>(ppc::rdf32(c, 0x8061F6E0) + std::sin(yaw) * 1500)); ppc::wr32(c, row + 8, ppc::rd32(c, 0x8061F6E4)); ppc::wr32(c, row + 12, std::bit_cast<uint32_t>(ppc::rdf32(c, 0x8061F6E8) + std::cos(yaw) * 1500));
    ppc::Ctx saved = c; c.r[1] = (c.r[1] - 0x400) & ~31u; const uint32_t came = uc::call_guest(c, 0x8009A28C, {0, id, 0, 0, 1}); c = saved; std::fprintf(stderr, "[ghost] %u called: %d\n", id, int(came)); ghost_from = t;
}
void hunt(ppc::Ctx& c, double t, uint32_t& held) {   // the finder up, the lock held, a photograph every two seconds; or she stands and takes it
    if (const uint8_t state = ppc::rd8(c, 0x8061F7BC); state == 2 || state == 3) { static int tap = -1; if (const int n = int(t * 5); defend && n != tap) tap = n, shook_until = uc::now_ticks() + uc::ms_to_ticks(90); return; }   // held: tap as a player would
    if (place() == Place::finder) { ghost_slot = alive(c); static double said = 0; if (t - said > 1) { said = t; std::fprintf(stderr, "[hunt] %.1f slot %d state %d life %d mode %d\n", t, ghost_slot, ghost_slot < 0 ? 0 : int(ppc::rd32(c, kSlots + uint32_t(ghost_slot) * kSlot + 948)), int(int16_t(ppc::rd16(c, 0x8061F788))), int(ppc::rd32(c, c.r[13] - 0x5458))); } }
    if (ghost_slot < 0 || !defend || t - ghost_from < 5) { if (place() == Place::other && std::fmod(t, 2) < .15) held |= pz2::kA; if (place() == Place::finder && std::fmod(t, 2) < .15) held |= pz2::kB; return; }
    const uint32_t s = kSlots + uint32_t(ghost_slot) * kSlot; if (ghost_place) { const double want = std::atan2(ppc::rdf32(c, s + ghost_place) - ppc::rdf32(c, 0x8061F6E0), ppc::rdf32(c, s + ghost_place + 8) - ppc::rdf32(c, 0x8061F6E8)); static double turned = 0; if (t - turned > .2) { turned = t; look_yaw += std::clamp(std::remainder(want - ppc::rdf32(c, 0x8061F994), 6.2831853), -.8, .8); } }
    if (place() == Place::finder) { if (std::fmod(t, 16) < 8) held |= pz2::kZ; { static double told = 0; if (t - told > 2) { told = t; std::fprintf(stderr, "[hunt] film: waits %u ready %u, trigger %d %d %d, press %04X %04X\n", ppc::rd16(c, 0x8061E294), ppc::rd16(c, 0x8061E2A0), int(ppc::rd16(c, ppc::rd32(c, ppc::rd32(c, c.r[13] - 19348) + 48))), int(ppc::rd16(c, ppc::rd32(c, ppc::rd32(c, c.r[13] - 19348) + 52))), int(ppc::rd16(c, ppc::rd32(c, ppc::rd32(c, c.r[13] - 19348) + 60))), ppc::rd16(c, 0x8061F9B4), ppc::rd16(c, 0x8061F9B6)); } } ppc::wr16(c, 0x8061E2A0, 1);   /* a camera given by the test has no film time of its own: ready */ if (std::fmod(t, 2.2) < .25) held |= pz2::kA; } else if (std::fmod(t, 1.6) < .12) held |= place() == Place::field ? pz2::kB : pz2::kA;
}
void walk(ppc::Ctx& c, double t, uint32_t& held, float& sx, float& sy) {
    if (!ghosts.empty()) { held = 0; sx = sy = 0; if (!played) { if (std::fmod(t, 2) < .15) held = pz2::kA; } else hunt(c, t, held); return; }
    const bool look = looked_at && uc::now_ticks() - looked_at < uc::ms_to_ticks(1200); held = 0; sx = sy = 0;
    if (!look && ppc::rd8(c, 0x8061F7BC) == 0x13) { static double since = 0; if (!since || t - since > 60) since = t; held = (t - since > 40 && std::fmod(t, 1.5) < .15) || (t - since > 3 && t - since < 3.15) ? pz2::kB : t - since > 5 && std::fmod(t, 2.5) < .15 ? pz2::kA : 0; return; }   // something looked at
    const bool save_here = saving && way.size() && way.back().room == ppc::rd8(c, 0x8061F7B0) && std::hypot(way.back().x - ppc::rdf32(c, 0x8061F6E0), way.back().z - ppc::rdf32(c, 0x8061F6E8)) < 1100;
    if (!look && save_here) { static double from = 0, last = 0; static int turn = 0; if (t - last > 1) from = t, ++turn; last = t; const double u = t - from; lantern = true; held = turn == 1 ? (u > 5 && std::fmod(u, 3) < .15 ? pz2::kB : 0) : u > 3 && u < 60 && std::fmod(u, 3) < .15 ? pz2::kA : u > 3 && u < 60 && std::fmod(u, 3) > 1.5 && std::fmod(u, 3) < 1.65 ? pz2::kLeft : u > 60 && std::fmod(u, 3) < .15 ? pz2::kB : 0; return; }   // the route ends at a lantern: its card, then yes to everything
    if (!played) { if (std::fmod(t, 2) < .15) held = pz2::kA; return; }   // still in the menus: yes
    if (menu_opened.exchange(false)) menu_at = t;
    if (!look && t - menu_at < 60) { menu_left = t; const double u = t - menu_at, p = std::fmod(u, 3); held = p < .15 ? pz2::kA : p > 1.5 && p < 1.65 ? pz2::kLeft : 0; return; }   // a lantern met on the way: saves
    if (look) menu_at = -100;
    if (!look) { const double p = std::fmod(t, 1.2); if (p < .15) held = pz2::kOne; else if (p > .5 && p < .65) held = pz2::kA; else if (p > .85 && p < 1.0) held = pz2::kB; return; }   // a film, a talk, a card
    const double x = ppc::rdf32(c, 0x8061F6E0), z = ppc::rdf32(c, 0x8061F6E8), yaw = ppc::rdf32(c, 0x8061F994); const int room = ppc::rd8(c, 0x8061F7B0);
    sy = 1; held |= pz2::kZ; if (std::fmod(t, .9) < .15 && t > auto_from + 12 && t - menu_left > 10 && !(been[{room, int(std::floor(x / 250)), int(std::floor(z / 250))}] > 40)) held |= pz2::kA;
    if (t - auto_at < .4) return;
    const double moved = std::hypot(x - auto_x, z - auto_z); auto_at = t; auto_x = x; auto_z = z; const auto cell = [&](double u, double v) { return std::tuple(room, int(std::floor(u / 250)), int(std::floor(v / 250))); }; ++been[cell(x, z)];
    while (way_at < way.size() && (way[way_at].room != room || std::hypot(way[way_at].x - x, way[way_at].z - z) < 300)) { if (way[way_at].room != room && std::none_of(way.begin() + std::ptrdiff_t(way_at), way.end(), [&](const Stop& s) { return s.room == room; })) break; ++way_at; }
    static size_t aim_at = 0; static double aim_since = 0; if (aim_at != way_at || !aim_since) { aim_at = way_at; aim_since = t; }
    if (way_at < way.size() && way[way_at].room != room && t - aim_since > 12) for (size_t k = way_at; k-- > 0;) if (way[k].room == room) { way_at = k; aim_since = t - 6; aim_at = k; break; }   // did not leave the room: back to its last stop
    if (way_at < way.size() && way[way_at].room == room && t - aim_since > 12) {   // lost on the way for 12 s: put there, a test goes on
        std::fprintf(stderr, "[pz2] walker set down at %.0f,%.0f\n", way[way_at].x, way[way_at].z); ppc::wr32(c, 0x8061F6E0, std::bit_cast<uint32_t>(float(way[way_at].x))); ppc::wr32(c, 0x8061F6E8, std::bit_cast<uint32_t>(float(way[way_at].z))); aim_since = t; return;
    }
    if (way_at < way.size() && way[way_at].room == room && !(moved < 40 && auto_stuck > 1)) { double turn = std::atan2(way[way_at].x - x, way[way_at].z - z) - yaw; turn = std::remainder(turn, 6.2831853); if (moved < 40) { ++auto_stuck; turn += (auto_stuck & 1 ? .9 : -.9); } else auto_stuck = 0; look_yaw += turn; return; }
    if (saving && lantern && way.size() && way.back().room == room) {   // the card was shown: looks for the lantern in all directions from the end of the route
        static double put = 0; static int side = 0; static double base = yaw; if (t - put > 2.4) { put = t; ++side; look_yaw += std::remainder(base + (side & 1 ? 1 : -1) * (side / 2) * .35 - yaw, 6.2831853); ppc::wr32(c, 0x8061F6E0, std::bit_cast<uint32_t>(float(way.back().x))); ppc::wr32(c, 0x8061F6E8, std::bit_cast<uint32_t>(float(way.back().z))); std::fprintf(stderr, "[pz2] walker looks %d\n", side); } return;
    }
    double best = 1e9, turn = 0; const bool stuck = moved < 40; auto_stuck = stuck ? auto_stuck + 1 : 0;
    for (int k = -8; k <= 8; ++k) {   // where has it not been? straight on is a little better, a wall ahead much worse
        const double a = yaw + k * .3927; double cost = std::abs(k) * .35 + (stuck && std::abs(k) <= auto_stuck ? 60 : 0);
        for (double d = 250; d <= 1000; d += 250) if (const auto it = been.find(cell(x + std::sin(a) * d, z + std::cos(a) * d)); it != been.end()) cost += it->second * (d == 250 ? 1.5 : .7);
        cost += double(std::rand() % 100) / 100; if (cost < best) best = cost, turn = k * .3927;
    }
    look_yaw += turn; if (auto_stuck > 7) auto_stuck = 0;
}
void keys(uint32_t& held, float& sx, float& sy) {   // what a key means here (lock held, sticks already read)
    const Place at = place(); const uint64_t now = uc::now_ticks();
    const bool aim = (mouse & pz2::kB) || down[SDL_SCANCODE_F] || pad_trigger(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), run = down[SDL_SCANCODE_LSHIFT] || down[SDL_SCANCODE_RSHIFT] || (held & kRun);
    const bool special = down[SDL_SCANCODE_Q] || pad_button(SDL_GAMEPAD_BUTTON_WEST), back = pad_button(SDL_GAMEPAD_BUTTON_EAST);
    held &= ~kRun; if (mouse & pz2::kA) held |= pz2::kA; if (pad_trigger(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) held |= pz2::kA; if (mouse & pz2::kC) held |= at == Place::finder ? pz2::kZ : pz2::kC;
    if (at != place_was) place_was = at, place_since = now;
    if (at == Place::other) {   // menus, films, and the moment the camera goes up or down: there a held aim button is not "back", only one pressed anew is
        if (aim && !finder_was) aim_menu = true; if (!aim) aim_menu = false; if (finder_pulse && now - finder_pulse < uc::ms_to_ticks(1500)) aim_menu = false;
        if (aim_menu || back || down[SDL_SCANCODE_ESCAPE] || down[SDL_SCANCODE_BACKSPACE]) held |= pz2::kB; if (run) held |= kRun; if (special) held |= pz2::kC; if (down[SDL_SCANCODE_SPACE]) held |= pz2::kA; run_on = false; finder_was = aim; return;
    }
    // the viewfinder: the game's button turns it on and off. Held on the PC like every aim button, unless the player wants it the old way
    aim_menu = false;
    if (set.finder_hold) {   // a new wish goes out at once, the same one again only after the game has stood still in the wrong place for a while (it may not listen while a photograph appears)
        const bool up = at == Place::finder; if (aim) raised = true;
        if (up != aim && (aim || raised) && (asked_up != aim || !finder_pulse || now - std::max(finder_pulse, place_since) > uc::ms_to_ticks(900))) finder_pulse = now, asked_up = aim;
        if (!aim && !up && (!finder_pulse || now - finder_pulse > uc::ms_to_ticks(1500))) raised = false; if (up == aim && asked_up != aim && now - finder_pulse > uc::ms_to_ticks(1500)) asked_up = aim; finder_was = aim;
    }
    else { if (aim && !finder_was) finder_pulse = now; finder_was = aim; }
    if (finder_pulse && now - finder_pulse < uc::ms_to_ticks(100) && at == Place::field && free_held) face_camera = true;
    if (finder_pulse && now - finder_pulse < uc::ms_to_ticks(100)) held |= pz2::kB; if (back) held |= pz2::kB;
    if (at == Place::finder) {
        if (run) held |= pz2::kZ;                         // locks on to a ghost
        if (special) held |= pz2::kZ | pz2::kC;           // the lens's power
        if (wheel && now > wheel_until + uc::ms_to_ticks(60)) { wheel_key = wheel > 0 ? pz2::kRight : pz2::kLeft; wheel += wheel > 0 ? -1 : 1; wheel_until = now + uc::ms_to_ticks(80); }   // the next film
        if (now < wheel_until) held |= wheel_key;
        return;
    }
    wheel = 0;
    bool running = run; if (set.run_toggle) { if (run && !run_was) run_on = !run_on; if (sx == 0 && sy == 0) run_on = false; running = run_on; } run_was = run;
    if (running) held |= kRun;
    if (set.free_move && !(held & pz2::kC) && free_seen && now - free_seen < uc::ms_to_ticks(120)) {   // she goes where the keys point, seen from the camera; pz2::hle_Pz2FieldLook turns her there
        const float n = std::min(1.f, std::hypot(sx, sy)); wish = n > .2f; if (wish) { wish_angle = std::atan2(double(sx), double(sy)); sy = n; sx = 0; } } else wish = false;
    if (set.modern && std::fabs(sx) > .3f) held |= pz2::kC;   // sideways is a step to the side: the mouse does the turning
}
struct Turn { double at, yaw, pitch; }; std::vector<Turn> turns;
void take(double& yaw, double& pitch) {   // lock held
    const uint64_t now = uc::now_ticks(); if (!played) played = now; const double t = clock_for(true, now); looked_at = now;
    for (auto& s : turns) if (s.at >= 0 && t >= s.at) { look_yaw += s.yaw / 57.29578; look_pitch += s.pitch / 57.29578; s.at = -1; }
    if (pad && !blocked && focused) {   // the right stick turns at a speed: 150 degrees a second at the end of its way, finer near the middle
        float a, b; stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, a, b); const double dt = std::min(.1, double(now - pad_looked) / uc::kTimebaseHz), n = std::hypot(a, b), v = 2.6 * n * dt * set.stick_speed;
        look_yaw += a * v; look_pitch -= b * v * .7 * (set.stick_invert ? -1 : 1);
    }
    pad_looked = now;
    yaw = look_yaw; pitch = look_pitch; look_yaw = look_pitch = 0;
}
uint32_t last_held; float last_x, last_y;
}
namespace pz2 {
void pad_settings(const PadSettings& s) { std::lock_guard g(lock); set = s; }
bool look_axis(float* axis, float* pivot) { std::lock_guard g(lock); std::copy(look_line, look_line + 3, axis); std::copy(look_line + 3, look_line + 6, pivot); return look_field; }
bool look_done(double* o) { std::lock_guard g(lock); o[0] = done_yaw; o[1] = field_pitch; return look_active() && !held_look; }
bool look_now(double* o) {
    std::lock_guard g(lock); double yaw = look_yaw, pitch = look_pitch; const uint64_t now = uc::now_ticks();
    if (pad && !blocked && focused) { float a, b; stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, a, b); const double dt = std::min(.05, double(now - pad_looked) / uc::kTimebaseHz), v = 2.6 * std::hypot(a, b) * dt * set.stick_speed; yaw += a * v; pitch -= b * v * .7 * (set.stick_invert ? -1 : 1); }
    o[0] = done_yaw + yaw; o[1] = std::clamp(field_pitch + pitch, pitch_low, pitch_high); return look_active() && !held_look && !blocked;
}
void pad_blocked(bool on) { std::lock_guard g(lock); if (on && !blocked) { std::fill(std::begin(down), std::end(down), false); mouse = 0; look_yaw = look_pitch = 0; run_on = false; } blocked = on; }
void pad_auto(double from, const std::string& route) { if (from >= 0) auto_from = from; std::istringstream in(route); std::string w; double x, z; int r; while (in >> w) if (std::sscanf(w.c_str(), "%d:%lf,%lf", &r, &x, &z) == 3) way.push_back({r, x, z}); }
void pad_starting(bool on) { starting_at = uc::now_ticks(); std::lock_guard g(lock); starting = on; }
void save_menu() { menu_opened = true; }
void ghosts_come(const std::string& list, bool fights) { std::istringstream in(list); int n; while (in >> n) ghosts.push_back(n); defend = fights; }
std::atomic<double> test_clock{0}; int tour_stops = 0; void tour(int n) { tour_stops = n; }
void tour_step(ppc::Ctx& c) {
    if (!tour_stops) return; struct P { float x, y, z; }; static std::vector<P> floor, stops; static int row = 0, at = -1; static double from = 0; constexpr int kHalf = 230; constexpr float kStep = 300; const double t = test_clock; const uint32_t room = ppc::rd8(c, 0x8061F7B0);
    if (!from) from = t; if (t - from < 1.5) return;
    if (row <= 2 * kHalf) {
        ppc::Ctx saved = c; const uint32_t m = (c.r[1] - 0x400) & ~31u; c.r[1] = m - 0x100;
        for (int n = 0; n < 14 && row <= 2 * kHalf; ++n, ++row) for (int k = -kHalf; k <= kHalf; ++k) {
            const float x = float(k) * kStep + 20, z = float(row - kHalf) * kStep + 20; float y = -30000; for (int deep = 0; deep < 4; ++deep) {
                ppc::wr32(c, m, std::bit_cast<uint32_t>(x)); ppc::wr32(c, m + 4, std::bit_cast<uint32_t>(y)); ppc::wr32(c, m + 8, std::bit_cast<uint32_t>(z)); ppc::wr32(c, m + 12, std::bit_cast<uint32_t>(1.f)); ppc::wr32(c, m + 20, std::bit_cast<uint32_t>(y));
                uc::call_guest(c, 0x800EE9B4, {m + 16, m, room, 0, m + 32}); const float h = ppc::rdf32(c, m + 20); if (h == y || !(std::fabs(h) < 60000)) break; floor.push_back({x, h, z}); y = h + 1150;
            }
        }
        c = saved; if (row <= 2 * kHalf) return;
        std::map<std::pair<int, int>, std::vector<float>> g; const auto cell = [&](const P& p) { return std::pair(int(std::floor(p.x / kStep)), int(std::floor(p.z / kStep))); }; for (auto& p : floor) g[cell(p)].push_back(p.y);
        const auto near = [&](const P& p, int r) { int n = 0; const auto q = cell(p); for (int i = -r; i <= r; ++i) for (int j = -r; j <= r; ++j) if (const auto it = g.find({q.first + i, q.second + j}); it != g.end()) for (float v : it->second) if (std::fabs(v - p.y) < 120) { ++n; break; } return n; };
        std::vector<P> good; for (int r = 2; r >= 0 && good.size() < 8; --r) { good.clear(); for (auto& p : floor) if (near(p, r) == (2 * r + 1) * (2 * r + 1)) good.push_back(p); }
        float cx = 0, cy = 0, cz = 0; for (auto& p : good) cx += p.x, cy += p.y, cz += p.z; if (good.size()) { const float n = float(good.size()); cx /= n; cy /= n; cz /= n; }
        std::fprintf(stderr, "[tour] room %u: %zu places with a floor, %zu open, middle %.0f %.0f %.0f\n", room, floor.size(), good.size(), cx, cy, cz);
        while (good.size() && int(stops.size()) < tour_stops) { const P* best = nullptr; float far = -1; for (auto& p : good) { float d = 1e18f; for (auto& q : stops) d = std::min(d, (p.x - q.x) * (p.x - q.x) + (p.z - q.z) * (p.z - q.z) + 4 * (p.y - q.y) * (p.y - q.y)); if (stops.empty()) d = 1e9f - (p.x - cx) * (p.x - cx) - (p.z - cz) * (p.z - cz); if (d > far) far = d, best = &p; } stops.push_back(*best); }
        floor = {{cx, cy, cz}};
    }
    const int now = std::max(0, int(std::floor((t - 24) / 2.5))); if (now == at || now >= int(stops.size())) return; at = now; const P p = stops[size_t(at)]; float yaw = at ? std::atan2(floor[0].x - p.x, floor[0].z - p.z) + (at & 1 ? .45f : -.45f) : 0;
    for (uint32_t a : {0x8061F6E0u, 0x8061F6F0u}) { ppc::wr32(c, a, std::bit_cast<uint32_t>(p.x)); ppc::wr32(c, a + 4, std::bit_cast<uint32_t>(p.y)); ppc::wr32(c, a + 8, std::bit_cast<uint32_t>(p.z)); } ppc::wr32(c, 0x8061F994, std::bit_cast<uint32_t>(yaw));
    std::fprintf(stderr, "[tour] %d: %.0f %.0f %.0f\n", at, p.x, p.y, p.z);
}
bool at_lantern() { saving = true; return lantern; }
void play_script() { from_play = true; }
double play_time() { std::lock_guard g(lock); return clock_for(false, uc::now_ticks()); }
int pad_hands() { return hands; }
bool look_wanted() { std::lock_guard g(lock); return look_active(); }
void look_script(const std::string& text) { std::istringstream in(text); std::string w; while (in >> w) { Turn t{}; if (std::sscanf(w.c_str(), "%lf:%lf:%lf", &t.at, &t.yaw, &t.pitch) == 3) turns.push_back(t); } }
void pad_window(float a, float b) { std::lock_guard g(lock); w = std::max(1.f, a); h = std::max(1.f, b); }
void pad_focus(bool on) { std::lock_guard g(lock); focused = on; if (!on) { std::fill(std::begin(down), std::end(down), false); mouse = 0; } }
static void shaking(float dx, float dy) {   // the mouse goes back and forth: every turn of direction after a real stroke is one shake, from the second one on
    static float run[2] = {}; static uint64_t turned[2] = {}; const float d[2] = {dx, dy}; const uint64_t now = uc::now_ticks();
    for (int i = 0; i < 2; ++i) if (d[i] != 0) { if (run[i] * d[i] < 0) { if (std::fabs(run[i]) > 40) { if (now - turned[i] < uc::ms_to_ticks(400)) shook_until = jolted_until = now + uc::ms_to_ticks(90); turned[i] = now; } run[i] = 0; } run[i] += d[i]; }
}
void pad_event(const SDL_Event& e) {
    std::lock_guard g(lock);
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || (e.type == SDL_EVENT_MOUSE_MOTION && std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) > 6)) hands = 0;
    else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(int(e.gaxis.value)) > 16000)) { const auto t = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_UNKNOWN; hands = t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5 ? 2 : 1; }
    if (e.type == SDL_EVENT_GAMEPAD_ADDED) { if (!pad) pad = SDL_OpenGamepad(e.gdevice.which); return; }
    if (e.type == SDL_EVENT_GAMEPAD_REMOVED) { if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = nullptr; int n = 0; if (auto* ids = SDL_GetGamepads(&n)) { if (n) pad = SDL_OpenGamepad(ids[0]); SDL_free(ids); } } return; }
    const int code = keys::own(e); if (((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) && (code == SDL_SCANCODE_R || (code == SDL_SCANCODE_SPACE && place() != Place::other))) turn_until = uc::now_ticks() + uc::ms_to_ticks(120);
    if (code >= 0) {
        const bool on = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (code >= keys::kMouse) { const int m = code - keys::kMouse; const uint32_t b = m == SDL_BUTTON_LEFT ? kA : m == SDL_BUTTON_RIGHT ? kB : m == SDL_BUTTON_MIDDLE ? kC : 0; if (on) mouse |= b; else mouse &= ~b; } else if (code < SDL_SCANCODE_COUNT) down[code] = on;
    }
    else if (e.type == SDL_EVENT_MOUSE_MOTION) { shaking(e.motion.xrel, e.motion.yrel); x = e.motion.x; y = e.motion.y; inside = true; if (look_active()) { look_yaw += e.motion.xrel * kRadiansPerDot * set.mouse_speed; look_pitch -= e.motion.yrel * kRadiansPerDot * set.mouse_speed * (set.mouse_invert ? -1 : 1); } }
    else if (e.type == SDL_EVENT_MOUSE_WHEEL) wheel = std::clamp(wheel + (e.wheel.y > 0 ? 1 : -1), -3, 3);
    else if (e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) inside = false;
}
bool pad_script(const std::string& text) {
    std::istringstream in(text); std::string word;
    while (in >> word) {
        const auto c = word.find(':'); if (c == std::string::npos) return false;
        const auto d = word.find(':', c + 1); const std::string name = word.substr(c + 1, d == std::string::npos ? d : d - c - 1);
        Step s{std::atof(word.c_str()), 0, 0, 0, 0}; s.until = s.at + (d == std::string::npos ? 0.15 : std::atof(word.c_str() + d + 1));
        const std::pair<const char*, uint32_t> names[] = {{"A", kA}, {"B", kB}, {"C", kC}, {"Z", kZ}, {"PLUS", kPlus}, {"MINUS", kMinus}, {"ONE", kOne}, {"TWO", kTwo}, {"UP", kUp}, {"DOWN", kDown}, {"LEFT", kLeft}, {"RIGHT", kRight}, {"HOME", kHome}};
        bool known = false; for (auto [n, b] : names) if (name == n) { s.buttons = b; known = true; }
        if (name == "TURN") { s.turn = true; known = true; } if (name == "STICKU") { s.sy = 1; known = true; } if (name == "STICKD") { s.sy = -1; known = true; } if (name == "STICKL") { s.sx = -1; known = true; } if (name == "STICKR") { s.sx = 1; known = true; }
        if (!known) return false; script.push_back(s);
    }
    return true;
}
}
void hle_Pz2Swing(ppc::Ctx& c) {   // 8000ABB0 / 8000AAE0(out, pad, channel): how the remote / the Nunchuk is being moved. The game only ever looks whether the third number is large: a swing
    const uint32_t out = c.r[3], from = uint32_t(c.lr); bool swung; { std::lock_guard g(lock); const uint64_t now = uc::now_ticks(); const bool turns = from == 0x80125C94 || from == 0x80125CD0, finder = from == 0x80127D30, steady = from >= 0x80287000 && from < 0x8028A000;   // turning round and evading belong to R / Space alone; the Haunted House measures how still the hand is: only a real shake counts there
        swung = !blocked && !c.r[5] && (now < turn_until || (now < (steady ? jolted_until : shook_until) && !turns && !finder)); }
    ppc::wrf32(c, out, 0); ppc::wrf32(c, out + 4, 0); ppc::wrf32(c, out + 8, swung ? 3.f : 0.f); ppc::wr32(c, out + 12, ppc::rd32(c, c.r[2] - 32728));
}
void hle_Pz2KPADReadEx(ppc::Ctx& c) {
    const uint32_t channel = c.r[3], buffer = c.r[4], count = c.r[5], error = c.r[6];
    if (channel || !count || (buffer >> 28) < 8) { if (error) ppc::wr32(c, error, uint32_t(-1)); c.r[3] = 0; return; }
    uint32_t held = 0; float sx = 0, sy = 0, px = 0, py = 0; bool valid, shake;
    {
        std::lock_guard g(lock);
        for (const auto& k : kKeys) if (down[k.code]) held |= k.button;
        sx = float(down[SDL_SCANCODE_D]) - float(down[SDL_SCANCODE_A]); sy = float(down[SDL_SCANCODE_W]) - float(down[SDL_SCANCODE_S]);
        if (pad && focused) {
            for (const auto& k : kPad) if (pz2::keys::held(pad, k.code)) held |= k.button; { static bool was = false; const bool now = pz2::keys::held(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK); if (now && !was) turn_until = uc::now_ticks() + uc::ms_to_ticks(120); was = now; }
            float a, b; stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, a, b); sx += a; sy -= b;
            float ra, rb; stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, ra, rb); static float side = 0; static uint64_t sided = 0; const float to = std::fabs(ra) > std::fabs(rb) ? ra : rb;   // the right stick thrown from one side to the other
            if (std::fabs(to) > .7f && to * side <= 0) { const uint64_t t0 = uc::now_ticks(); if (side != 0 && t0 - sided < uc::ms_to_ticks(400)) shook_until = jolted_until = t0 + uc::ms_to_ticks(90); side = to; sided = t0; }
        }
        {   // where the remote was shaken (a spirit or a hand holds her): the act button tapped, or the mouse or right stick shaken; while something has her (player +EC 1 to 10) any new press. Who asks decides: hle_Pz2Swing
            static uint32_t before = 0; const uint32_t now = held | (sx > .5f ? 1u << 24 : sx < -.5f ? 1u << 25 : 0) | (sy > .5f ? 1u << 26 : sy < -.5f ? 1u << 27 : 0) | (down[SDL_SCANCODE_SPACE] ? 1u << 28 : 0) | (mouse & pz2::kA ? 1u << 29 : 0) | (mouse & pz2::kB ? 1u << 30 : 0); const uint8_t state = ppc::rd8(c, 0x8061F7BC);
            if (const uint32_t pressed = now & ~before, kActs = pz2::kA | 1u << 29; pressed && (pressed & kActs || (state && state < 11))) shook_until = uc::now_ticks() + uc::ms_to_ticks(90); before = now;
        }
        shake = uc::now_ticks() < turn_until;
        if (blocked) { held = 0; sx = sy = 0; shake = false; }
        const double t = clock_for(false, uc::now_ticks());
        if (starting) {
            const double since = double(uc::now_ticks() - starting_at) / uc::kTimebaseHz, u = std::fmod(double(uc::now_ticks() - start) / uc::kTimebaseHz, 1.); const bool resumes = pz2::autosave::continuing(); const int asks = resumes ? pz2::autosave::asks_first() : 0;
            static uint64_t list_at = 0; if (asks != 2) list_at = uc::now_ticks(); const double l = std::fmod(double(uc::now_ticks() - list_at) / uc::kTimebaseHz, 2.), q = std::fmod(l, .5);   // the first save, yes, and back when the list was not ready yet
            if (asks == 2) held = q > .1 && q < .25 ? l < .5 || (l > 1 && l < 1.5) ? pz2::kA : l < 1 ? pz2::kLeft : pz2::kRight : 0;
            else held = u < .15 ? resumes && !asks && since < 3 ? pz2::kB : pz2::kA : asks && u > .5 && u < .65 ? pz2::kLeft : 0;
            sx = sy = 0;
        }
        if (from_play && !played && !starting) { const double r = double(uc::now_ticks() - start) / uc::kTimebaseHz, in = std::fmod(r, 2.); const int k = int(r / 2) % 3; if (r > 5 && in < .15) held |= pz2::kA; }
        for (const auto& s : script) if (t >= s.at && t < s.until) { held |= s.buttons; sx += s.sx; sy += s.sy; shake |= s.turn; }
        if (auto_from >= 0 && t > auto_from) walk(c, t, held, sx, sy); else if (!blocked) keys(held, sx, sy);
        if (const float n = std::hypot(sx, sy); n > 1) { sx /= n; sy /= n; }
        px = std::clamp(x / w * 2 - 1, -1.f, 1.f); py = std::clamp(y / h * 2 - 1, -1.f, 1.f); valid = inside && focused && !blocked;
    }
    if (!starting && !blocked) pz2::menu::input(c, held, sx, sy);
    const uint32_t pressed = held & ~last_held, released = last_held & ~held; last_held = held;
    std::memset(c.mem + (buffer & 0x3FFFFFFF), 0, 0xF0); gx::note_write_range(buffer, 0xF0);
    ppc::wr32(c, buffer, held); ppc::wr32(c, buffer + 4, pressed); ppc::wr32(c, buffer + 8, released);
    ppc::wrf32(c, buffer + 0x10, -1); ppc::wrf32(c, buffer + 0x18, 1);   // at rest: gravity only
    if (shake) { ppc::wrf32(c, buffer + 0x14, 3); ppc::wrf32(c, buffer + 0x18, 3.2f); }   // the flick of the remote that turns Mio round
    ppc::wrf32(c, buffer + 0x20, px); ppc::wrf32(c, buffer + 0x24, py); ppc::wrf32(c, buffer + 0x28, px - last_x); ppc::wrf32(c, buffer + 0x2C, py - last_y); ppc::wrf32(c, buffer + 0x30, std::hypot(px - last_x, py - last_y));
    last_x = px; last_y = py;
    ppc::wrf32(c, buffer + 0x34, 1); ppc::wrf32(c, buffer + 0x48, 1); ppc::wrf32(c, buffer + 0x58, 1);
    ppc::wr8(c, buffer + 0x5C, 1); ppc::wr8(c, buffer + 0x5E, valid ? 2 : 0); ppc::wr8(c, buffer + 0x5F, 5);
    ppc::wrf32(c, buffer + 0x60, sx); ppc::wrf32(c, buffer + 0x64, sy); ppc::wrf32(c, buffer + 0x6C, -1); ppc::wrf32(c, buffer + 0x74, 1);
    if (error) ppc::wr32(c, error, 0);
    c.r[3] = 1;
}
void hle_Pz2WPADProbe(ppc::Ctx& c) {
    const bool on = c.r[3] == 0; if (c.r[4]) ppc::wr32(c, c.r[4], on ? 1 : 0xFD);
    c.r[3] = on ? 0 : uint32_t(-1);
}

// ---- the look. The game turns its camera with the tilt of the remote: a target angle is pushed slowly and the camera follows it later still. Here the mouse sets both at once.
namespace {
constexpr uint32_t kPlayer = 0x8061F6D0, kPlayerYaw = kPlayer + 0x2C4, kPlayerState = kPlayer + 0xB4, kTurningRound = 0x07819800;
bool turn_player(ppc::Ctx& c, double by) {   // Mio's own direction: the camera behind her, and the light in her hand, go with it
    { std::lock_guard g(lock); held_look = ppc::rd32(c, kPlayerState) & kTurningRound; if (!held_look) done_yaw += by; }
    if (by == 0 || (ppc::rd32(c, kPlayerState) & kTurningRound)) return false;
    double yaw = ppc::rdf32(c, kPlayerYaw) + by; while (yaw > 3.14159265) yaw -= 6.2831853; while (yaw < -3.14159265) yaw += 6.2831853; ppc::wrf32(c, kPlayerYaw, float(yaw)); return true;
}
double turned_by(double to, double from) { return std::remainder(to - from, 6.283185307179586); }
// Free movement: the mouse turns the camera and only the camera; Mio turns to where the keys send her and walks straight on. When she stands, moving the mouse turns her with it: the light goes where the player looks.
bool free_move(ppc::Ctx& c, uint32_t camera, double by) {
    // The camera follows her by this part of the way each step (r13 - 6E24, .15 as made): none while the mouse has it.
    static float follow = 0; const uint32_t part = c.r[13] - 0x6E24; if (const float now_part = ppc::rdf32(c, part); now_part != 0) follow = now_part;
    struct Part { ppc::Ctx& c; uint32_t at; float made; bool held = false; ~Part() { ppc::wrf32(c, at, held ? 0.f : made); } } soft{c, part, follow};
    std::lock_guard g(lock); const uint64_t now = uc::now_ticks(); const bool gap = !free_seen || now - free_seen > uc::ms_to_ticks(250);
    if (!set.free_move || (ppc::rd32(c, kPlayerState) & kTurningRound)) { free_held = false; free_seen = 0; return false; }
    free_seen = now; if (gap) free_held = false;
    if (face_camera) { face_camera = false; if (free_held) { ppc::wrf32(c, kPlayerYaw, float(free_at)); ppc::wrf32(c, kPlayer + 0x54, float(free_at)); } }
    if (!free_held && !wish && by == 0) return false;   // nothing asked yet: the game's own soft follow
    if (!free_held) free_at = ppc::rdf32(c, camera + 0x15C); free_held = true; held_look = false; done_yaw += by; free_at = std::remainder(free_at + by, 6.283185307179586);
    static double stand = 0; static uint64_t moved_at = 0; if (wish) moved_at = now; if (by != 0) stand = 1; else if (wish) stand = 0;
    const double body = ppc::rdf32(c, kPlayerYaw); double to = body; if (wish) to = free_at + wish_angle; else if (stand > 0) to = free_at;
    const double off = turned_by(to, body), step = std::clamp(off * .45, -.42, .42); double yaw = std::fabs(off) < .002 ? std::remainder(to, 6.283185307179586) : std::remainder(body + step, 6.283185307179586);
    ppc::wrf32(c, kPlayerYaw, float(yaw)); ppc::wrf32(c, camera + 0x15C, float(free_at)); soft.held = true; return true;
}
void look(ppc::Ctx& c, uint32_t camera, uint32_t allowed, uint32_t limits, bool behind) {
    double yaw, pitch; { std::lock_guard g(lock); take(yaw, pitch); }
    if (allowed & 1) {
        const double high = ppc::rdf32(c, limits + 0xC), low = ppc::rdf32(c, limits + 0x10), now = std::clamp(ppc::rdf32(c, camera + 0x64) + pitch, low, high);
        ppc::wrf32(c, camera + 0x64, float(now)); ppc::wrf32(c, camera + 0x60, float(now)); { std::lock_guard g(lock); field_pitch = now; pitch_high = high; pitch_low = low; }
        // The camera behind her turns to that angle a fifth of the way each step (a quaternion at +4C, here only up and down): there at once, like the sideways look.
        if (behind && pitch != 0 && std::fabs(ppc::rdf32(c, camera + 0x50)) < .001 && std::fabs(ppc::rdf32(c, camera + 0x54)) < .001) { ppc::wrf32(c, camera + 0x4C, float(std::sin(now / 2))); ppc::wrf32(c, camera + 0x58, float(std::cos(now / 2))); }
    }
    if (allowed & 2) { ppc::wrf32(c, camera + 0x70, 0); 
        if (behind && free_move(c, camera, yaw)) return;
        const bool turned = turn_player(c, yaw);
        if (turned && !behind && yaw != 0) {   // the viewfinder looks along her body (+54), which waits for her to walk
            double at = ppc::rdf32(c, kPlayer + 0x54) + yaw; while (at > 3.14159265) at -= 6.2831853; while (at < -3.14159265) at += 6.2831853; ppc::wrf32(c, kPlayer + 0x54, float(at));
        }
        if (turned && behind) {   // the camera behind her goes 12 % of the way each step (+15C is where it has got to): with the mouse it has to be there at once. Her other turns keep the soft follow.
            double at = ppc::rdf32(c, camera + 0x15C) + yaw; while (at > 3.14159265) at -= 6.2831853; while (at < -3.14159265) at += 6.2831853; ppc::wrf32(c, camera + 0x15C, float(at));
        } }
}
}
namespace {
void line_of(ppc::Ctx& c, uint32_t camera, bool finder) {   // +4 where the camera stands, +10 what it looks at, +13C the place of Mio it goes round
    const auto at = [&](uint32_t o) { return std::array<float, 3>{ppc::rdf32(c, camera + o), ppc::rdf32(c, camera + o + 4), ppc::rdf32(c, camera + o + 8)}; }; const auto eye = at(4), to = at(0x10), mid = at(0x13C);
    float f[3], n = 0; for (int i = 0; i < 3; ++i) { f[i] = to[i] - eye[i]; n += f[i] * f[i]; } n = std::sqrt(n); if (!(n > 1)) return; for (auto& v : f) v /= n; const float flat = std::hypot(f[0], f[2]); if (flat < .2f) return;
    const float d[3] = {mid[0] - eye[0], 0, mid[2] - eye[2]}, ahead = f[0] * d[0] + f[2] * d[2];   // the height of the point does not matter: the line is upright
    std::lock_guard g(lock); look_line[0] = 0; look_line[1] = flat; look_line[2] = f[1]; look_line[4] = 0; look_field = true;
    if (finder) { look_line[3] = look_line[5] = 0; return; }   // through the camera she turns on the spot
    look_line[3] = std::clamp((f[2] * d[0] - f[0] * d[2]) / flat, -600.f, 600.f); look_line[5] = -std::clamp(ahead / flat / flat, 100.f, 1500.f);
}
}
std::atomic<unsigned> field_count{0}; unsigned pz2::field_looks() { return field_count; }
void hle_Pz2FieldLook(ppc::Ctx& c) {   // 80188D98(camera, allowed)
    ++field_count; pz2::tour_step(c); if (!ghosts.empty()) call_ghost(c, pz2::test_clock); pz2::autosave::step(c); pz2::collection::step(); pz2::achievements::step(c); { std::lock_guard g(lock); field_at = uc::now_ticks(); }
    const uint32_t camera = c.r[3], allowed = c.r[4]; uc::call_guest(c, 0x80188CE0, {camera}); const uint32_t mode = c.r[3];
    if (ppc::rd8(c, camera + 0x214) || mode > 5) { c.r[3] = 0; return; }
    look(c, camera, allowed, 0x804E4198 + mode * 0x14, true); line_of(c, camera, false); c.r[3] = 1;
}
void hle_Pz2FinderLook(ppc::Ctx& c) {   // 8018A9C8(camera, allowed): through the viewfinder
    { std::lock_guard g(lock); finder_at = uc::now_ticks(); }
    const uint32_t camera = c.r[3], allowed = c.r[4]; const float moving = ppc::rdf32(c, camera + 0x11C);
    if (ppc::rd8(c, camera + 0x160) || (moving != 0 && moving < ppc::rdf32(c, c.r[2] - 0x52D0))) { c.r[3] = 0; return; }
    look(c, camera, allowed, 0x804E4348, false); line_of(c, camera, true); if (allowed & 4) ppc::wrf32(c, camera + 0x9C, 0); c.r[3] = 1;
}
void hle_Pz2Tilt(ppc::Ctx& c) {   // 8018C240(pitch*, roll*): the remote's tilt, asked when the viewfinder comes up: where the player looked last
    std::lock_guard g(lock); ppc::wrf32(c, c.r[3], float(-field_pitch)); ppc::wrf32(c, c.r[4], 0); c.r[3] = 1;
}

void hle_Pz2Motor(ppc::Ctx& c) {   // WPADControlMotor(channel, on)
    std::lock_guard g(lock); const Uint16 v = c.r[4] && !blocked ? Uint16(std::clamp(set.vibration, 0., 1.) * 0x9000) : 0; if (pad) SDL_RumbleGamepad(pad, v, Uint16(v * 2 / 3), v ? 4000 : 0); c.r[3] = 0;
}
