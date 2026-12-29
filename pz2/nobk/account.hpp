#pragma once

// NOBK.Online sign-in for every PS3 port (from the PS2 base's nobk/online), inside the game's own window (no launcher, no site page, no code): the NOBK username + password
// go once to /api/account/launcher, which gives a launcher token. Only the token is kept, sealed for this Windows user (DPAPI); the
// password is never kept, logged or shown. The game's own server then trades the token for what the game needs
// (POST /api/<game>/v1/signin -> user, key, name). The Xbox ports' port-kit/game/src/online/nobk_account.* does the same.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nobk::online {

struct Config {
    std::string game;    // "afrika": the path of the game's API
    std::string file;    // where the sealed token lives (UTF-8)
};

enum class State { signed_out, working, signed_in, failed };

struct Session {
    std::string name;        // the NOBK username, for the panel
    std::string country;
    std::string user, key;   // this game's server account
};

// Reads the saved sign-in and checks it in the background; the game starts meanwhile. Call once.
void start(const Config &config);
State state();
Session session();                    // filled while signed_in
std::string error();                  // why the last try failed, ready to show
bool has_saved();                     // a token is saved (maybe not checked: no internet at the start)
void sign_in(const std::string &username, std::string password);   // returns at once; watch state()
void retry();                         // the saved token once more (after "no internet")
void sign_out();
void on_change(std::function<void()> f);   // called on any thread after every change of state(). Before start().
// To the game's server as the signed-in account (X-NOBK-User / X-NOBK-Key). Waits; the HTTP status, 0 = not reached.
int get(const std::string &path, std::string *answer);   // without an account; up to 6 MB
int post(const std::string &path, const std::string &body, const char *type, std::string *answer = nullptr);
// The game's achievements for the F1 panel's AWARDS (GET /api/<game>/achievements?name=...), asked again after every sign-in and every
// two minutes at most when wanted. The list changes only when the server answered: revision() then goes up.
struct Achievement {
    std::string id, name, text;
    std::uint64_t at = 0;    // unix time, 0 = locked
};
void refresh_achievements();
std::vector<Achievement> achievements();
unsigned revision();
void stop();                          // at the end of the program: waits for the running request

}  // namespace nobk::online
