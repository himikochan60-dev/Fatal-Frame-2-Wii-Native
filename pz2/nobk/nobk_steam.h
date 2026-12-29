// NOBK "Add to Steam" (every NOBK PC port; port-kit/game/src/online): the F1 SETTINGS row that puts the game in
// the player's Steam library as a non-Steam game, with its library art. Handy on the Steam Deck.
//
// Windows: adds (or refreshes) an entry in <Steam>\userdata\<account>\config\shortcuts.vdf (binary VDF) and copies
// the art into ...\config\grid\. Steam rewrites shortcuts.vdf from memory when it exits, so a running Steam is
// closed first (steam.exe -shutdown) and started again afterwards.
// Proton / Wine (the Steam Deck): the game already runs from a Steam shortcut (SteamGameId), and the Linux Steam
// cannot be closed from inside Wine: only the art is copied for that shortcut (Steam shows it after a restart).
//
// The art, beside the exe in steam\ (package.ps1 copies it; ask the owner for each game's set):
//   cover.png 600x900, wide.png 920x430, hero.png 1920x620, logo.png (transparent), icon.ico
#pragma once
#include <filesystem>
#include <string>

namespace nobk::steam {

struct Config {
  std::string name;                  // the library name, e.g. "Mortal Kombat Komplete Edition"
  std::filesystem::path exe;         // the game's exe (full path)
  std::filesystem::path art_dir;     // the folder with cover.png, wide.png, hero.png, logo.png, icon.ico
  std::string launch_options;        // usually ""
  std::filesystem::path test_root;   // tests only
};

enum class Phase { NoSteam, Idle, Added, Working, Done, Failed };

struct Status {
  Phase phase = Phase::Idle;
  std::string message;  // Done / Failed: what happened, for the row's description
};

// Looks for Steam and for an existing entry of this exe (cheap; call once at start).
void Start(const Config& config);
Status Get();
// Adds the game (background). Closes and restarts Steam on Windows if it is running.
void Add();

}  // namespace nobk::steam
