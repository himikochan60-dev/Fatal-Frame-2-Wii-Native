#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace pz2::collection {
// How much of the story the player has found, from the game's own lists: the five kinds of notes, the things of the Items page, the ghosts of the Ghost List. Numbers only, no names: nothing is given away.
void start(const std::filesystem::path& saves, uint8_t* guest);
void step();              // guest thread, once per step of walking: remembers things that are used up later
struct Row { std::string name; int found, all; }; std::vector<Row> rows();   // shown by menu.cpp
int percent(int found, int all);   // 100 only when nothing is missing
}
