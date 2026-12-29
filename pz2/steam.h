#pragma once
#include <filesystem>
#include <string>
namespace pz2::steam {
// F1 > SETTINGS > Add to Steam: the game in the player's Steam library with the pictures of the folder steam\ beside the program. test: a made-up Steam folder.
void start(const std::filesystem::path& home, const std::string& test);
void press(); std::string text(); std::string told();
}
