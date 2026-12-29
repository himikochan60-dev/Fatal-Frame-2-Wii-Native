#pragma once
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
// Which key, mouse button or controller button does what. The game's side always asks for the keys of the first layout ("own" codes); here they are led to the
// player's. A swap, never a loss: whoever takes a key that did something else gives his old one for it.
namespace pz2::keys {
constexpr int kMouse = 1000;                      // + SDL_BUTTON_LEFT ...
constexpr int kLeftTrigger = 100, kRightTrigger = 101;   // beside SDL_GamepadButton
int own(int code);                                // keyboard scancode or kMouse + button, as pressed -> the first layout's
int own(const SDL_Event& e);                      // the same for a key or mouse button event; -1 for everything else
int real(int code);                               // the first layout's -> the player's
int real_pad(int code);
bool held(SDL_Gamepad* pad, int code);            // code of the first layout
std::string name(int code, bool in_a_text = false);   // of the player's key for the first layout's `code`: "E", "Shift"; in a text "the left mouse button"
std::string pad_name(int button, bool playstation);   // of the button itself
unsigned version();                               // goes up with every change: the prompts are written again
void start();                                     // reads the settings
void open();                                      // the screen, from F1
void draw(); bool event(const SDL_Event& e);
}
