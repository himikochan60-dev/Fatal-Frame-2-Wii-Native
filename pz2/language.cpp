#include "language.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>
#include "clock.h"
#include "guest_call.h"
#include "menu.h"
#include "ppc_rt.h"
namespace pz2::language {
namespace {
constexpr uint32_t kNow = 0x80527BE8, kNew = 0x803966EC, kRoom = 0x50000;   // r13-6E38: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian, 5 not asked yet (801809E0). Every file of the disc is looked for in that language from then on; only the texts (msg.objb) stay in memory all the time
constexpr const char* kCodes[] = {"en", "ge", "fr", "sp", "it"}; std::atomic<int> wanted{0}; bool running = false; std::filesystem::path files; uint32_t ours = 0; uint8_t* memory = nullptr;
std::vector<uint8_t> texts(int l) { static constexpr const char* kFolders[] = {"", "GE", "FR", "SP", "IT"}; return menu::unpacked(files / kFolders[l] / "ffx2bin/msg/msg.objb"); }
uint32_t lies(const std::vector<uint8_t>& t) { for (const auto [from, size] : {std::pair<uint32_t, uint32_t>{0x90000000, 64u << 20}, {0x80000000, 24u << 20}}) for (uint32_t a = from; a + t.size() < from + size; a += 4) if (!std::memcmp(memory + (a & 0x3FFFFFFF), t.data(), 64)) return a; return 0; }
}
void choose(const std::string& code) { for (int i = 0; i < 5; ++i) if (code == kCodes[i]) wanted = i; }
void start(const std::filesystem::path& disc, uint8_t* m) { files = disc / "files" / "data"; memory = m; const uint32_t a = kNow & 0x3FFFFFFF; m[a] = m[a + 1] = m[a + 2] = 0; m[a + 3] = uint8_t(wanted.load()); running = true; }
void step(ppc::Ctx& c) {
    if (!running) return; const int to = wanted, was = int(ppc::rd32(c, kNow)); if (was == to) return; ppc::wr32(c, kNow, uint32_t(to)); if (was < 0 || was > 4) return;
    const auto old = texts(was), t = texts(to); if (old.size() < 64 || t.size() < 64 || t.size() > kRoom) { std::fprintf(stderr, "[language] no texts for %s\n", kCodes[to]); return; }
    const uint32_t from = lies(old); if (!from) { std::fprintf(stderr, "[language] %s from the next file on\n", kCodes[to]); return; }   // not read yet
    if (!ours) { ppc::Ctx saved = c; c.r[1] = (c.r[1] - 0x200) & ~31u; ours = uc::call_guest(c, kNew, {kRoom, 2}); c = saved; if (!ours) { std::fprintf(stderr, "[language] no room\n"); return; } }
    std::memcpy(memory + (ours & 0x3FFFFFFF), t.data(), t.size()); int n = 0;
    if (from != ours) { for (const auto [at, size] : {std::pair<uint32_t, uint32_t>{0x80000000, 24u << 20}, {0x90000000, 64u << 20}}) for (uint32_t a = at; a < at + size; a += 4) { uint8_t* p = memory + (a & 0x3FFFFFFF); if ((uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]) == from) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(ours >> (24 - 8 * i)); ++n; } } std::memset(memory + (from & 0x3FFFFFFF), 0, 16); }   // words.cpp must not take the old place for the living one
    std::fprintf(stderr, "[language] %s, texts from %08X to %08X, %d pointers\n", kCodes[to], from, ours, n);
}
std::string of_windows() {
    int n = 0; std::string r = "en"; if (SDL_Locale** l = SDL_GetPreferredLocales(&n)) { if (n > 0 && l[0]->language) { const std::string s = l[0]->language; r = s == "fr" ? "fr" : s == "de" ? "ge" : s == "it" ? "it" : s == "es" ? "sp" : "en"; } SDL_free(l); } return r;
}
}
