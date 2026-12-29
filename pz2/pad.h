#pragma once
#include <atomic>
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
namespace ppc { struct Ctx; }
namespace pz2 {
enum Button : uint32_t { kLeft = 1, kRight = 2, kDown = 4, kUp = 8, kPlus = 0x10, kTwo = 0x100, kOne = 0x200, kB = 0x400, kA = 0x800, kMinus = 0x1000, kZ = 0x2000, kC = 0x4000, kHome = 0x8000 };
void pad_event(const SDL_Event& event);
void pad_window(float width, float height);
bool pad_script(const std::string& text);   // "3:A 5:A:0.5 8:UP": at 3 s press A (0.15 s when no length is given); STICKU/D/L/R push the stick
void pad_focus(bool on);
struct PadSettings { double mouse_speed = 1; bool mouse_invert = false; double stick_speed = 1; bool stick_invert = false; double deadzone = .12, vibration = 1; bool run_toggle = false, modern = true, finder_hold = true, free_move = true; };
void pad_settings(const PadSettings& settings);
int pad_hands();                            // what the player used last: 0 keyboard and mouse, 1 a controller, 2 a PlayStation controller
unsigned field_looks();                       // how often the game asked for the look while walking
bool look_wanted();                         // the game reads the look (walking or through the viewfinder): the mouse belongs to it
bool look_done(double* angles);              // the look the game has taken so far: yaw and pitch, radians; false while it reads none
bool look_axis(float* axis, float* pivot);   // the line the camera turns about, as the camera sees it: its direction, and the point it goes through
bool look_now(double* angles);               // with what the mouse and the stick have done since
void look_script(const std::string& text);   // tests: "230:10:0 232:0:5" = at 230 s turn 10 degrees, at 232 s 5 up
void pad_auto(double from, const std::string& route = "");                     // tests (--auto): from that second on it walks by itself, looks for the way, picks up and passes over what talks
void pad_starting(bool on);                    // the start: the button is pressed for the player until the title is there
void save_menu();                              // tests: the save menu has been opened
bool at_lantern();
extern std::atomic<double> test_clock; void tour(int stops); void ghosts_come(const std::string& list, bool fights); void tour_step(ppc::Ctx& c);   // tests: looks for the floor of the room the save stands in and stands her at places far from each other                              // tests: the walker has opened a save lantern
void play_script(); double play_time();      // tests (--play): goes to the first scene by itself; the times of keys, looks and shots count from there. -1 before it
void pad_blocked(bool on);                    // the panel is open: the game gets nothing
}
