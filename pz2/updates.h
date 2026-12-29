#pragma once
#include <string>
namespace pz2::updates {
// The signed updates of every NOBK port (nobk/nobk_update.h): looked for at the start, told once, downloaded while playing and installed from F1 > SETTINGS > Update.
void start(const std::string& test);      // test: another game's list, into a folder of its own, to see the row and the notice
void frame();                             // window thread: the notice
void press(); std::string text(); std::string told();   // the row
bool restarts();                          // installed: the game has to end, and end() starts the new one
void end();
}
