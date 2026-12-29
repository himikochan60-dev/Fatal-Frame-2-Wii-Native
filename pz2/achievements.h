#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace ppc { struct Ctx; }
namespace pz2::achievements {
// The console game has none: these are the port's own. What is earned stands in <saves>/auto/achievements.txt, goes to nobkonline.com for a player who is signed in, and is shown in F1 (AWARDS),
// on a card at the top right and in the game's own menu (menu.cpp).
enum Id { photo = 1, photos, lantern, still, shared, ghost, ghosts_25, ghosts_100, ghosts_all, fight, lost, notes_50, journals, clippings, manuscripts, faces, maps, items, everything, chapter_1, chapter_7 = chapter_1 + 6, story, twice };
void start(const std::filesystem::path& saves, uint8_t* guest);
void step(ppc::Ctx& c);          // guest thread, once per step of walking
void opened(const char* path);   // guest thread, every file of the disc
void earn(int id);               // any thread
void frame();                    // window thread: album, server, the panel's list
void draw();                     // window thread, inside the panel's drawing: the card
struct Row { int id; const char* name; const char* how; int64_t at; }; std::vector<Row> rows();   // at 0: not yet
}
