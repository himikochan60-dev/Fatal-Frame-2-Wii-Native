#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
union SDL_Event;
namespace ppc { struct Ctx; }
namespace pz2::autosave {
// The game's own save, taken without its menu: when the player has walked into another room. Three are kept in <saves>/auto, the oldest goes; the game's five are never touched.
// Loading goes through the game as well: at the title its first save is read from the file chosen here, and the buttons are pressed for the player behind a dark screen.
void start(const std::filesystem::path& saves, uint8_t* guest);
void step(ppc::Ctx& c);                 // guest thread, once per step of walking about
void opened(const char* path);          // guest thread, every file of the disc: tells the title and the end of a game
void frame(double game_seconds);        // window thread
bool continuing();                      // the screen stays dark and the button is pressed
int asks_first();                       // after a game over the game's questions stand on No: 1 before its list of saves, 2 at the list, 0 when it was the title
bool event(const SDL_Event& e);
void enable(bool on);
void now();                             // tests
}
