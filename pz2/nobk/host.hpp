#pragma once
// The NOBK F1 panel in a Wii port: the Xbox ports' panel (the same layout and themes), drawn by the renderer's own ImGui overlay. The game goes on
// while the panel is open, without controllers or keys. Everything here runs on the window's thread unless said otherwise.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "sdk/online_social.h"
struct SDL_Window;
union SDL_Event;
namespace uc { class GameRenderer; }
namespace rex::ui { class ImmediateTexture; }
namespace nobk::panel {
struct Config {
    std::string theme, language, fonts_dir;   // fonts_dir: body.ttf and title.ttf of the game's look; missing: the system's font
    double scale = 1.0;
    bool friends = true;                      // FRIENDS and ONLINE tabs; false: no server for them yet
    bool quit_row = false;
};
void start(const Config&, uc::GameRenderer&, SDL_Window*);   // after the renderer's initialize()
bool event(const SDL_Event&);                                // true: the panel's, the game must not see it
bool open();                                                 // any thread
void frame();                                                // once per turn of the window loop: pads, queued work

void set_settings(const rex::kernel::xam::SocialSettingsProvider&);
void set_player(const std::string& name, const std::string& country);
void notice(const std::string& text);                        // any thread
void set_boot(const std::string& title, const std::string& line);   // any thread; in the middle of the dark start, "" = gone
void set_corner(const std::string& text);                    // any thread; "60 FPS" at the top right, "" = none
// A screen of the game's own over the picture (under the panel and the sign-in): draws every picture, gets the events while it is open; the game waits without keys.
void set_screen(void (*draw)(), bool (*event)(const SDL_Event&)); void set_screen_open(bool on);
std::unique_ptr<rex::ui::ImmediateTexture> picture(std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba);   // inside draw() only; its address is the ImTextureID
void open_sign_in();
bool sign_in_shown();
void show();                                                 // as F1
void open_tab(int tab);
bool enter_text(const std::string& title, const std::string& text, std::size_t limit, std::function<void(bool, const std::string&)> done);
struct Achievement { std::uint32_t id = 0; std::string name, description, locked_description, icon; std::uint64_t unlocked_at = 0; };
void set_achievements(const std::vector<Achievement>&);
}
