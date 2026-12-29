#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
namespace ppc { struct Ctx; }
namespace pz2::language {
// The European disc holds five languages; the console's own setting chose one. Here it is a row in F1.
void choose(const std::string& code);     // "en", "fr", "ge", "it", "sp"; any thread
void start(const std::filesystem::path& disc, uint8_t* guest);   // before the game runs: the first language
void step(ppc::Ctx& c);                   // guest thread, at the buttons: a change while the game runs
std::string of_windows();                 // the player's own, when the disc has it
}
