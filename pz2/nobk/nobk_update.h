// NOBK in-game updates (every NOBK PC port; port-kit/game/src/online).
//
// The game's folder holds nobk_version.txt, the manifest of the installed release (written by package.ps1). At
// start a background check reads https://nobkonline.com/<game>/update/latest.txt: the newest release's manifest,
// signed with the owner's ECDSA P-256 key (tools/windows/make_update.ps1; the public key is compiled in). When its
// version differs, the files whose SHA-256 differs from the installed ones are offered: a notice after the game
// is up, and the F1 SETTINGS row "Update". Downloads go to userdata\update\<version>\ and are checked against the
// manifest; applying renames the files in use to *.nobk-old (Windows and Wine allow renaming a running exe or a
// loaded DLL), moves the new ones in and restarts the game, which deletes the *.nobk-old files.
// Never touched: Game\, userdata\, the settings file. Manifest format: see make_update.ps1.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nobk::update {

struct Config {
  std::string game;                    // "mk9": checked against the manifest's "game" line
  std::wstring host = L"nobkonline.com";
  std::wstring path;                   // L"/mk9/update/latest.txt"
  std::string public_key_hex;          // X||Y of P-256 keys, 128 hex digits each, one or more ("" = updates off)
  std::filesystem::path install_dir;   // the exe's folder
  std::filesystem::path staging_dir;   // <user data>\update
  // Optional (FL27, 5 Dec): when not empty, every file of a manifest must lie under one of these folders or be one
  // of these files (lower case, "/" separators, e.g. "dinput8.dll", "sideraddons/nobk/"): a mod inside somebody
  // else's game folder never touches the game's own files. Empty = only SafePath's rules, as before.
  std::vector<std::string> only_under;
  // Optional (FL27, 6 Dec): the version file is not the only proof. When it names the newest release, the installed
  // files are still compared with the manifest, and a release whose files differ is offered again (a player copied
  // an old zip over an updated game: old DLL, "up to date", refused by the server). Off = as before.
  bool verify_installed = false;
};

enum class Phase { Off, Checking, UpToDate, Available, Downloading, Ready, Failed };

struct Status {
  Phase phase = Phase::Off;
  std::string current;   // installed version ("" = no nobk_version.txt: a development build)
  std::string latest;    // newest on the server
  std::string notes;     // its one-line release notes ("notes en ..." / "notes tr ...")
  std::string error;     // Failed: why
  uint64_t total = 0, done = 0;  // bytes to download / downloaded
  int files = 0;                 // files that change
};

// Deletes *.nobk-old left by the last update, then checks in the background. Call once at start (after the
// previous process has exited).
void Start(const Config& config);
Status Get();
void Check();     // again (background)
void Download();  // the files of the Available release (background); Ready when done
// Ready: moves the new files in. True = done, restart the game now; false = nothing changed (Status::error).
bool Apply();
// The newest release's notice, once, when the game has been on screen for a while (call every frame).
// Returns true the one time it should be shown, with the text.
bool TakeNotice(std::string* text);

}  // namespace nobk::update
