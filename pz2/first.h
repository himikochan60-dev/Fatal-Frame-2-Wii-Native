#pragma once
// The window before the game (the owner's concept C, 29 Dec 2026): the frame of the Camera Obscura, everything happens in its glass. Pictures from data/first beside the
// program (made of the game's art, not in git); without them the same pages on a plain dark ground.
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace pz2::first {
struct Colour { uint8_t r, g, b, a = 255; };
inline constexpr Colour kText{236, 224, 204}, kDim{166, 150, 130}, kGold{214, 163, 90}, kRed{224, 84, 66}, kLit{255, 243, 223};
inline constexpr float kGlassX = 452, kGlassY = 198, kGlassW = 1012, kGlassH = 690;
struct Window {   // everything is measured on a page of 1920 x 1080
    SDL_Window* window = nullptr; SDL_Renderer* r = nullptr; SDL_Gamepad* pad = nullptr;
    bool open(const std::filesystem::path& home); void close();
    void music(const std::filesystem::path& game);             // the title's music from the player's own files, fading in; ends with the window
    void begin(float twins, float ring, float gauge, const std::string& plate);   // clears and draws frame, picture in the glass (0..1), ring (< 0: none), gauge at the right
    void end();                                                // butterflies, the flash; shows it
    float text(const std::string& s, float x, float y, int px, Colour c, float align = 0); float wide(const std::string& s, int px);
    float lines(const std::string& s, float x, float y, int px, Colour c, float most, float align = 0);   // breaks at spaces; the height
    std::string fit(std::string s, int px, float most);
    void box(float x, float y, float w, float h, Colour c, bool full = true); void band(float x, float y, float w, float h, bool centred);   // the chosen line
    void arrow(float x, float y, int to); bool picture(const std::string& path, float x, float y, float w, float h, uint8_t alpha = 255);
    void flash(); void keep(const std::filesystem::path& folder);   // tests: a picture of the window every second
    bool keys() const { return hands == 0; } void note(const SDL_Event& e);   // what the player's hands are on
    int hands = 0; bool quiet = false;
private:
    struct Pic { SDL_Texture* t = nullptr; float w = 0, h = 0; }; const Pic& pic(const std::string& path);
    struct Drawn { std::string s; int px; SDL_Texture* t; float w, h; }; const Drawn& make(const std::string& s, int px);
    struct Letters; std::shared_ptr<Letters> font; std::vector<Drawn> drawn; std::map<std::string, Pic> pics; float density = 0, gauge_now = 0, ring_now = 0; std::string art; uint64_t opened = 0, flashed = 0, kept = 0; int kept_n = 0; std::filesystem::path kept_in;
    SDL_AudioStream* sound = nullptr; struct Song; std::shared_ptr<Song> song;
};
// The first settings, in steps: language and picture, controls, NOBK.Online. False: the player closed the window.
bool setup(Window& w, const std::function<void()>& online, const std::filesystem::path& shots = {}, const std::string& press = {});
}
