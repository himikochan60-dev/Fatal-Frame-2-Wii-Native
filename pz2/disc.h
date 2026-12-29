#pragma once
#include <filesystem>
#include <string>
namespace pz2::first { struct Window; }
namespace pz2::disc {
// Where the unpacked game is; empty when there is none yet.
std::filesystem::path find(const std::filesystem::path& home);
// The first start: a window that takes the player's own disc (ISO, RVZ, WIA, WBFS, CISO, GCZ, NFS, an archive of one of them, or a folder), unpacks it beside the program
// and says what is wrong when it cannot. Empty when the player closed it. `image` starts at once with that file; `shots` keeps pictures of the window (tests).
std::filesystem::path ask(first::Window& window, const std::filesystem::path& home, const std::filesystem::path& image = {}, const std::filesystem::path& into = {}, const std::filesystem::path& shots = {});
// Empty when these are the files this program was made from, else what to tell the player.
std::string wrong(const std::filesystem::path& root);
}
