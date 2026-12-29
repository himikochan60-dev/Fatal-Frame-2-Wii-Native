// The F1 panel's rows of Project Zero 2, and what each does to the running game.
#include "rows.h"
#include "keys.h"
#include "autosave.h"
#include "photo.h"
#include "texture_replacement.h"
#include <fstream>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include "nobk/account.hpp"
#include "nobk/host.hpp"
#include "nobk/settings.hpp"
#include "pad.h"
#include "album.h"
#include "gallery.h"
#include "language.h"
#include "updates.h"
#include "steam.h"
#include "brightness.h"
#include "menu.h"

namespace pz2 {
namespace {
uc::GameRenderer* renderer; SDL_Window* window; bool ready = false; std::atomic<bool> fps_shown{false};
using nobk::settings::Row; using nobk::settings::Value; using nobk::settings::get; using nobk::settings::number;
bool beside(const char* name) { std::error_code ec; return std::filesystem::exists(std::filesystem::u8path(std::string(SDL_GetBasePath()) + name), ec); }
template <class F> void guarded(const char* what, F fn) {   // a card or driver that cannot do it says so and the game goes on
    try { fn(); } catch (const std::exception& e) { std::fprintf(stderr, "[pz2] %s: %s\n", what, e.what()); if (ready) nobk::panel::notice(std::string(what) + ": not on this PC"); }
}
// No upscaling: the scene costs the card so little that DLSS and FSR took pictures away (4K, RTX 3070: 134 a second without, 112 / 86 with DLSS quality / performance, 128 with FSR quality).
void smoothing(const std::string& = {}) {
    if (!renderer) return; const auto kind = get("antialiasing") == "smaa" ? uc::UpscalerKind::smaa : uc::UpscalerKind::off;
    guarded("Anti-aliasing", [&] { if (ready) renderer->set_upscaling(kind, uc::UpscaleMode::native, false, .01, false, 2); else renderer->configure_upscaling(kind, uc::UpscaleMode::native, false, .01, false, 2); });
}
void effects(const std::string& = {}) {
    if (!renderer) return;
    uc::GraphicsEffects e; e.anisotropy = uint32_t(number("anisotropic"));
   
    guarded("Effects", [&] { renderer->set_effects(e); });
}
void resolution(const std::string& v) { if (renderer && ready) guarded("Resolution", [&] { renderer->set_render_scale(std::atof(v.c_str())); }); }
void hdr(const std::string& v) { if (renderer) guarded("HDR", [&] { uc::HdrSettings h; h.enabled = v == "on"; renderer->set_hdr(h); }); }
void neural(const std::string& = {}) {
    if (!renderer) return;
    guarded("DLSS 5", [&] { uc::Dlss5Settings d; const auto v = get("neural"); d.hook = v == "off" || !beside("nvngx_dlssnr.dll") ? uc::Dlss5Hook::off : uc::Dlss5Hook::present; d.intensity = number("neural_strength"); renderer->set_dlss5(d); });
}
void screen(const std::string& v) { if (window) SDL_SetWindowFullscreen(window, v != "window"); }
void size(const std::string& v) { int w = 0, h = 0; if (window && std::sscanf(v.c_str(), "%dx%d", &w, &h) == 2) { SDL_SetWindowSize(window, w, h); SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED); } }
size_t hd_count = 0;
void textures(const std::string& v) {   // a download of its own (11 GB): the folder textures_hd beside the game, or the folder named in userdata/hd_folder.txt; BC7 pictures under the names of the game's own
    auto& t = gx::texture_replacements(); std::error_code ec; const auto home = std::filesystem::u8path(std::string(SDL_GetBasePath())); auto dir = home / "textures_hd"; if (!std::filesystem::is_directory(dir, ec)) { std::ifstream in(home / "userdata" / "hd_folder.txt"); std::string line; if (std::getline(in, line)) { while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back(); if (!line.empty()) dir = std::filesystem::u8path(line); } } t.clear(); if (!std::filesystem::is_directory(dir, ec)) { hd_count = 0; return; }
    hd_count = t.load_index(dir); if (v != "on") t.clear();
}
std::atomic<int> rate_now{120}; std::atomic<int> layers_off{0}; void layers(int bit, bool shown) { if (shown) layers_off &= ~bit; else layers_off |= bit; }
std::atomic<bool> soft_now{true}, wide_now{true};
std::string screen_rate() {   // the first time: as many as the screen shows
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay()); const float hz = m ? m->refresh_rate : 60; std::string best = "60"; for (const char* r : {"60", "120", "144", "165", "180", "240"}) if (std::atoi(r) <= hz + 1) best = r; return best;
}
}
extern float sight_now;
namespace {
std::vector<Row> make() {
    const std::vector<Value> onoff = {{"off", "Off"}, {"on", "On"}};
    const auto pad = [](const std::string&) { pad_settings({number("mouse_speed"), get("mouse_invert") == "on", number("stick_speed"), get("stick_invert") == "on", number("stick_deadzone"), number("vibration") / 100, get("run") == "toggle", get("move") == "steps", get("finder") == "hold", get("move") == "free"}); };
    return {
        {"", 0, "VERSION", "Update", "", {}, "", {}, {}, false, updates::press, updates::text, updates::told, true},
        {"", 0, "STEAM", "Add to Steam", "", {}, "", {}, {}, false, steam::press, steam::text, steam::told, true},
        {"screen", 0, "DISPLAY", "Screen", "A window, or the whole screen.", {{"window", "Window"}, {"full", "Full screen"}}, "full", screen},
        {"window", 0, "", "Window size", "The size of the window.", {{"1280x720", "1280 x 720"}, {"1600x900", "1600 x 900"}, {"1920x1080", "1920 x 1080"}, {"2560x1440", "2560 x 1440"}, {"2560x1080", "2560 x 1080 (21 : 9)"}}, "1280x720", size, [] { return get("screen") == "window"; }, true},
        {"wide", 0, "", "Wide screens", "On a screen wider than 16 : 9 the game shows more at the sides while you walk. Films, menus and the Camera Obscura stay as they were made.", {{"fill", "Fill the screen"}, {"made", "16 : 9"}}, "fill", [](const std::string& v) { wide_now = v == "fill"; }},
        {"autosave", 0, "", "Autosave", "Saves by itself when you walk into another room. The last three are kept beside your own saves, never over them: Continue in the title's menu, or after the game has ended.", {{"on", "On"}, {"off", "Off"}}, "on", [](const std::string& v) { autosave::enable(v == "on"); }},
        {"", 0, "", "Free camera", "The game stands still and the camera goes where you like; the picture is kept without anything written on it. F10, or both sticks pressed.", {}, "", {}, {}, false, [] { SDL_Event e{}; e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = SDL_SCANCODE_F1; e.key.key = SDLK_F1; e.key.down = true; e.key.windowID = window ? SDL_GetWindowID(window) : 0; SDL_PushEvent(&e); photo::soon(); }, [] { return std::string("Open"); }},
        {"vsync", 0, "", "V-Sync", "Waits for the screen: no torn picture. Off gives the quickest answer.", {{"on", "On"}, {"off", "Off"}}, "on", [](const std::string& v) { uc::present_interval = v == "on"; }},
        {"rate", 0, "", "Frame rate", "Pictures a second. The game itself always counts 30 (60 in its menus), so nothing runs faster: the pictures between are drawn, not guessed. 30 is the original.", {{"30", "30"}, {"60", "60"}, {"120", "120"}, {"144", "144"}, {"165", "165"}, {"180", "180"}, {"240", "240"}}, screen_rate(), [](const std::string& v) { rate_now = std::atoi(v.c_str()); }},
        {"hdr", 0, "", "HDR", "For an HDR screen with HDR switched on in Windows.", onoff, "off", hdr},
        {"fps", 0, "", "Show FPS", "The frame rate in the corner of the picture.", onoff, "off", [](const std::string& v) { fps_shown = v == "on"; if (v != "on") nobk::panel::set_corner(""); }},
        {"", 0, "NOBK.ONLINE", "Account", "Your spirit photographs are kept under this name.", {}, "", {}, {}, false, [] { nobk::panel::open_sign_in(); }, [] { const auto s = nobk::online::session(); return nobk::online::state() == nobk::online::State::signed_in && !s.name.empty() ? s.name : std::string("Sign in"); }},
        {"", 0, "", "Spirit Album", "Your photographs: choose one and send it to the album at nobkonline.com, under your name. P or D-pad up in the game.", {}, "", {}, {}, false, [] { SDL_Event e{}; e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = SDL_SCANCODE_F1; e.key.key = SDLK_F1; e.key.down = true; e.key.windowID = window ? SDL_GetWindowID(window) : 0; SDL_PushEvent(&e); if (look_wanted()) menu::photographs(); else gallery::open(); }, [] { return std::string("Choose"); }},
        {"", 0, "", "See the album", "Everyone's photographs, in your browser.", {}, "", {}, {}, false, [] { album::open_page(); }, [] { return std::string("Open"); }},
        {"", 0, "", "Photographs", "Every photograph is kept here as well, as sharp as the game is drawn.", {}, "", {}, {}, false, [] { album::open_folder(); }, [] { return std::string("Open folder"); }},

        {"mouse_speed", 1, "MOUSE", "Mouse speed", "How fast the light and the camera follow the mouse.", {{"0.4", "Very slow"}, {"0.7", "Slow"}, {"1", "Normal"}, {"1.5", "Fast"}, {"2.2", "Very fast"}}, "1", pad},
        {"mouse_invert", 1, "", "Mouse up / down", "Turns the mouse's up and down round.", {{"off", "Normal"}, {"on", "Inverted"}}, "off", pad},
        {"run", 1, "KEYBOARD", "Running", "Hold Shift to run, or press it once.", {{"hold", "Hold"}, {"toggle", "Press once"}}, "hold", pad},
        {"move", 1, "", "Movement", "Free: she goes where the keys or the left stick point, seen from the camera; the mouse turns the camera alone. As made: left and right turn her. Steps: left and right step to the side.", {{"free", "Free"}, {"made", "Turn (as made)"}, {"steps", "Step to the side"}}, "free", pad},
        {"finder", 1, "", "Camera Obscura", "Look through the camera while the right button (LT) is held, or press it once to raise and once to lower it.", {{"hold", "Hold"}, {"toggle", "Press once"}}, "hold", pad},
        {"", 1, "KEYS", "Keys and buttons", "Every key, mouse button and controller button can be another. The game's own hints change with them.", {}, "", {}, {}, false, [] { SDL_Event e{}; e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = SDL_SCANCODE_F1; e.key.key = SDLK_F1; e.key.down = true; e.key.windowID = window ? SDL_GetWindowID(window) : 0; SDL_PushEvent(&e); keys::open(); }, [] { return std::string("Change"); }},
        {"stick_speed", 1, "CONTROLLER", "Right stick speed", "How fast the light and the camera follow the right stick.", {{"0.5", "Slow"}, {"1", "Normal"}, {"1.5", "Fast"}, {"2", "Very fast"}}, "1", pad},
        {"stick_invert", 1, "", "Right stick up / down", "Turns the right stick's up and down round.", {{"off", "Normal"}, {"on", "Inverted"}}, "off", pad},
        {"stick_deadzone", 1, "", "Dead zone", "How far a stick moves before the game notices. Larger for a worn stick that drifts.", {{"0.05", "Very small"}, {"0.12", "Normal"}, {"0.2", "Large"}, {"0.3", "Very large"}}, "0.12", pad},
        {"vibration", 1, "", "Vibration", "How strong the controller shakes.", {{"0", "Off"}, {"50", "Light"}, {"100", "As made"}}, "100", pad},

        {"resolution", 2, "PICTURE", "Resolution", "What the game is drawn at before it goes to the screen. The original was 480 lines.", {{"0.5", "480p (original)"}, {"0.79", "720p"}, {"1.185", "1080p"}, {"1.58", "1440p"}, {"2.37", "2160p (4K)"}}, "1.185", resolution},
        {"brightness", 2, "", "Brightness", "Lifts the dark parts; black stays black, white stays white and the colours stay the same. For a dark screen or a bright room.", {{"1", "As made"}, {"1.2", "Brighter"}, {"1.4", "Bright"}, {"1.7", "Very bright"}}, "1", [](const std::string& v) { brightness::chosen = std::max(1.f, float(std::atof(v.c_str()))); brightness::apply(); }},
        {"antialiasing", 2, "", "Anti-aliasing", "Smooths jagged edges.", {{"off", "Off"}, {"smaa", "SMAA"}}, "smaa", smoothing},
        {"anisotropic", 2, "", "Texture filter", "Keeps the ground sharp into the distance.", {{"1", "Off"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}}, "16", effects},
        {"hd_textures", 2, "", "HD textures", "Walls, clothes and faces four times as sharp. A pack of its own: put its folder textures_hd beside the game.", {{"on", "On"}, {"off", "As made"}}, "on", textures, {}, false, {}, [] { return hd_count ? std::string(get("hd_textures") == "on" ? "On" : "As made") : std::string("Not installed"); }},
        {"grain", 2, "", "Film grain", "The game lays a film's noise over everything. Off takes the noise away and leaves the picture as dark as it was made.", {{"on", "As made"}, {"off", "Off"}}, "on", [](const std::string& v) { layers(1, v == "on"); }},
        {"marks", 2, "", "Map and marks", "What the game writes over the picture while you walk. Hidden, it comes back by itself in the camera, in talks and in menus.", {{"on", "As made"}, {"off", "Hidden"}}, "on", [](const std::string& v) { layers(16, v == "on"); }},
        {"language", 0, "GAME", "Language", "Subtitles, notes and menus: the five languages of the disc. The voices stay the same in all of them.", {{"en", "English"}, {"fr", "Fran\u00e7ais"}, {"ge", "Deutsch"}, {"it", "Italiano"}, {"sp", "Espa\u00f1ol"}}, language::of_windows(), [](const std::string& v) { language::choose(v); }},
        {"text_size", 0, "", "Text size", "Subtitles, messages, notes and menus. For those who sit far from the screen.", {{"1", "As made"}, {"1.2", "Large"}, {"1.32", "Very large"}}, "1", [](const std::string& v) { menu::text_size(float(std::atof(v.c_str()))); }},
        {"sight", 2, "", "Field of view", "How much you see at once while you walk. Films, talks and the Camera Obscura stay as they were made.", {{"1", "As made"}, {"1.12", "Wide"}, {"1.25", "Wider"}}, "1", [](const std::string& v) { sight_now = float(std::atof(v.c_str())); }},
        {"glow", 2, "", "Glow", "The soft light round lanterns, fires and spirits.", {{"on", "As made"}, {"off", "Off"}}, "on", [](const std::string& v) { layers(2, v == "on"); }},
        {"neural", 2, "DLSS 5", "Neural Rendering", "NVIDIA DLSS 5. Works with an RTX card and the file nvngx_dlssnr.dll beside the game. Very heavy: an RTX 3070 draws about 26 pictures a second at 1080p. Set Resolution lower first.", onoff, "off", neural, {}, false, {}, [] { return beside("nvngx_dlssnr.dll") ? std::string(get("neural") == "on" ? "On" : "Off") : std::string("File not found"); }},
        {"neural_strength", 2, "", "Strength", "How much it changes the picture.", {{"0.25", "25"}, {"0.5", "50"}, {"0.75", "75"}, {"1", "100"}}, "1", neural, [] { return get("neural") == "on" && beside("nvngx_dlssnr.dll"); }, true},
    };
}
}
void rows_before(uc::GameRenderer& r, const std::string& file) { renderer = &r; r.allow_dlss5(beside("nvngx_dlssnr.dll")); nobk::settings::load(file, make()); }
void rows_alone(const std::string& file) { nobk::settings::load(file, make()); }
int frame_rate() { return rate_now; }
float sight_now = 1; float sight_wanted() { return sight_now; }
int hidden_layers() { return layers_off; }
bool wide_wanted() { return wide_now; }
bool softened() { return soft_now; }
double render_scale() { return number("resolution"); }
void rows_ready(SDL_Window* w, bool leave_window) { window = w; ready = true; if (!leave_window) { size(get("window")); screen(get("screen")); } nobk::settings::to_panel(); }
bool show_fps() { return fps_shown; }
}
