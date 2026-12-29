#include "collection.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>
namespace pz2::collection {
namespace {
constexpr uint32_t kNotes = 0x5E4610, kItems = 0x5E46CC, kGhosts = 0x5E4950, kLife = 0x61F788;   // one byte a note, 0 = not found; {kind, how many} a thing; {taken, place in the list or FF, ..} a ghost of 8 bytes
struct Kind { const char* name; int from, count; }; constexpr Kind kKinds[] = {{"Journals", 0, 42}, {"Clippings", 42, 72}, {"Manuscripts", 114, 40}, {"Photographs", 154, 21}, {"Maps", 175, 3}};
constexpr int kThings[] = {10, 11, 50, 24, 12, 13, 21, 19, 20, 33, 22, 25, 26, 27, 28, 29, 30, 31, 23, 32, 60, 42, 43, 44, 45, 54, 53, 41, 55, 46, 47, 48, 49, 56, 34, 35, 36, 37, 38, 39, 40, 57};   // the Items page without films and medicine
uint8_t* memory = nullptr; std::filesystem::path file; std::atomic<uint64_t> had{0};
uint32_t word(uint32_t a) { const uint8_t* p = memory + a; return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
}
void start(const std::filesystem::path& saves, uint8_t* guest) { memory = guest; file = saves / "auto" / "things.txt"; unsigned long long v = 0; if (std::ifstream in(file); in >> std::hex >> v) had = v; }
void step() {
    static int wait = 0; if (++wait < 30) return; wait = 0; uint64_t now = 0; for (int t : kThings) if (int32_t(word(kItems + uint32_t(t) * 8)) > 0) now |= 1ull << t;
    bool fresh = !now; if (fresh) { int n = 0; for (uint32_t i = 0; i < 178; ++i) n += memory[kNotes + i] != 0; for (uint32_t i = 0; i < 237; ++i) n += memory[kGhosts + i * 8] != 0; fresh = n <= 2; }   // a new story: the first step has two notes and nothing else
    const uint64_t was = had, next = fresh ? 0 : was | now; if (next == was) return; had = next; std::error_code ec; std::filesystem::create_directories(file.parent_path(), ec); std::ofstream(file) << std::hex << (unsigned long long)next << '\n';
}
std::vector<Row> rows() {
    std::vector<Row> o; if (!memory) return o; for (const auto& k : kKinds) { int n = 0; for (int i = 0; i < k.count; ++i) n += memory[kNotes + uint32_t(k.from + i)] != 0; o.push_back({k.name, n, k.count}); }
    int n = 0; const uint64_t h = had; for (int t : kThings) n += (h >> t & 1) || int32_t(word(kItems + uint32_t(t) * 8)) > 0; o.push_back({"Items", n, int(std::size(kThings))});
    int taken = 0, all = 0; for (uint32_t i = 0; i < 237; ++i) if (memory[kGhosts + i * 8 + 1] != 0xFF) { ++all; taken += memory[kGhosts + i * 8] != 0; } o.push_back({"Ghost List", taken, all}); return o;
}
int percent(int a, int b) { return b ? a >= b ? 100 : std::min(99, a ? std::max(1, a * 100 / b) : 0) : 0; }
}
