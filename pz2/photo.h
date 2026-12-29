#pragma once
#include <array>
#include <filesystem>
union SDL_Event;
namespace pz2::photo {
// The free camera: the game stands still and the picture it has just drawn is drawn again from wherever the player goes; a picture without anything written on it goes to his Pictures folder.
void soon();                            // from F1: as soon as the panel is gone
void toggle();                          // window thread; F10, F1 or a click of both sticks
bool active();                          // from the first moment: the game's own marks go, the picture is made wider than the screen
bool frozen();                          // a few steps later: the game stands still
bool event(const SDL_Event& e);         // true: the camera's
void frame();                           // window thread, every turn
bool view(std::array<std::array<float, 4>, 3>& m, float& lens);   // the camera, as set_late_view takes it, and how much longer its lens is
void stand();                           // the wide picture is on the screen: from now on the game stands still
bool take();                            // true once: this picture is to be kept
bool bare();                            // nothing of ours over the picture
struct Kept { unsigned width = 0, height = 0; const void* rgba = nullptr; unsigned room = 0; };
void kept(const Kept& picture);
void folder(const std::filesystem::path& p);   // tests: not the player's Pictures
double waited();                        // tests: seconds the game has stood still
void draw();
constexpr float kShape = 32.f / 9;      // what the game draws for it: what stands beside the picture is there when the camera turns
}
