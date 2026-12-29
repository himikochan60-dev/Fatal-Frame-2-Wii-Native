#include "menu.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>
#include "album.h"
#include "clock.h"
#include "achievements.h"
#include "collection.h"
#include "language.h"
#include "brightness.h"
#include "guest_call.h"
#include "gx_textures.h"
#include "pad.h"
#include "ppc_rt.h"
#include "texture_replacement.h"
#include "nobk/account.hpp"
#include "nobk/host.hpp"
#include "nobk/sdk_compat.h"
namespace fs = std::filesystem;
namespace pz2::menu {
namespace {
using Texture = std::shared_ptr<const gx::TexturePixels>;
fs::path files, own; uint8_t* memory = nullptr;
// ---- the game's pictures: C8 with two palettes, the first gives red and green, the second blue and how much covers
std::vector<uint8_t> read(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
bool unpack(std::vector<uint8_t>& d) {   // LZ11
    if (d.size() < 8 || d[0] != 0x11) return false; const size_t n = d[1] | d[2] << 8 | d[3] << 16; std::vector<uint8_t> o; o.reserve(n); size_t p = 4; const auto g = [&](size_t i) { return p + i < d.size() ? uint32_t(d[p + i]) : 0u; };
    while (o.size() < n && p < d.size()) { const uint32_t f = g(0); ++p; for (int b = 7; b >= 0 && o.size() < n; --b) { if (!(f >> b & 1)) { o.push_back(uint8_t(g(0))); ++p; continue; }
        const uint32_t h = g(0) >> 4; size_t len, back; if (h == 0) len = ((g(0) & 15) << 4 | g(1) >> 4) + 0x11, back = ((g(1) & 15) << 8 | g(2)) + 1, p += 3; else if (h == 1) len = ((g(0) & 15) << 12 | g(1) << 4 | g(2) >> 4) + 0x111, back = ((g(2) & 15) << 8 | g(3)) + 1, p += 4; else len = h + 1, back = ((g(0) & 15) << 8 | g(1)) + 1, p += 2;
        if (back > o.size()) return false; for (size_t i = 0; i < len; ++i) o.push_back(o[o.size() - back]); } }
    d = std::move(o); return true;
}
gx::TextureCache* cache() { static gx::TextureCache c; return &c; }
uint64_t sum(std::span<const std::byte> b) { uint64_t h = 1469598103934665603ull; for (auto v : b) { h ^= uint8_t(v); h *= 1099511628211ull; } return h; }
struct Pic { Texture a, b; float w = 0, h = 0; };
struct Sheet {
    std::string name; std::vector<uint8_t> d; bool read_it = false; std::map<int, Pic> made; uint64_t generation = 0; uint32_t base;
    Sheet(std::string n, uint32_t b) : name(std::move(n)), base(b) {}
    uint32_t w32(size_t o) const { return o + 4 <= d.size() ? uint32_t(d[o]) << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3] : 0; }
    void load() { if (read_it) return; read_it = true; d = read(files / name); while (unpack(d)) {} if (w32(0) != 0x0020AF30) { std::fprintf(stderr, "[menu] %s not found\n", name.c_str()); d.clear(); } }
    int count() { load(); return int(w32(4)); }
    std::span<const std::byte> encoded(int i, uint32_t& w, uint32_t& h) { load(); w = h = 0; if (i < 0 || i >= count()) return {}; const uint32_t t = w32(8) + uint32_t(i) * 8, m = w32(t); h = w32(m) >> 16; w = w32(m) & 0xFFFF; if (w32(m + 4) != 9 || !w || !h) return {}; const size_t n = size_t((w + 7) / 8 * 8) * ((h + 3) / 4 * 4), at = w32(m + 8); if (at + n > d.size()) return {}; return {reinterpret_cast<const std::byte*>(d.data()) + at, n}; }
    const Pic& pic(int i) {
        const uint64_t now = gx::texture_replacements().generation(); if (now != generation) { made.clear(); generation = now; }
        auto [it, fresh] = made.try_emplace(i); Pic& p = it->second; if (!fresh) return p; uint32_t w, h; const auto px = encoded(i, w, h); if (px.empty()) return p; const uint32_t q = w32(w32(8) + uint32_t(i) * 8 + 4); const size_t colours = w32(q + 8); const bool two = (w32(q) >> 16) > 256 || (w32(q) & 255) == 1;
        const auto one = [&](size_t at) { std::vector<std::byte> c(512); for (size_t k = 0; k < 512 && at + k < d.size(); ++k) c[k] = std::byte(d[at + k]); return cache()->snapshot(base + uint32_t(i) * 0x40, {w, h, gx::TextureFormat::c8, 1}, px, {gx::PaletteFormat::ia8, c}); };
        try { p.a = one(colours); if (two) p.b = one(colours + 512); p.w = float(w); p.h = float(h); } catch (const std::exception& e) { std::fprintf(stderr, "[menu] %s %d: %s\n", name.c_str(), i, e.what()); } return p;
    }
};
Sheet tops[] = {{"lens2/2d/w/WiiMenu/layout_menu_top16.tpl", 0x81000000}, {"GE/lens2/2d/w/WiiMenu/layout_menu_top16.tpl", 0x81400000}, {"FR/lens2/2d/w/WiiMenu/layout_menu_top16.tpl", 0x81500000}, {"SP/lens2/2d/w/WiiMenu/layout_menu_top16.tpl", 0x81600000}, {"IT/lens2/2d/w/WiiMenu/layout_menu_top16.tpl", 0x81700000}}; Sheet& top = tops[0]; int tongue = 0;   // of the menu that is on the screen
Sheet titles[] = {{"lens2/2d/w/Title.tpl", 0x81300000}, {"GE/lens2/2d/w/Title.tpl", 0x81800000}, {"FR/lens2/2d/w/Title.tpl", 0x81800000}, {"SP/lens2/2d/w/Title.tpl", 0x81800000}, {"IT/lens2/2d/w/Title.tpl", 0x81800000}}; Sheet& words = titles[0];
Sheet papers{"lens2/2d/w/WiiMenu/file16_9.tpl", 0x81100000}, letters{"lens2/timw/font.tpl", 0x81200000};
Texture plain(uint32_t w, uint32_t h, std::vector<uint8_t> rgba) { auto t = std::make_shared<gx::TexturePixels>(); t->desc_width = w; t->desc_height = h; t->levels.push_back({w, h, std::move(rgba)}); return t; }
Texture drawn(const char* name) { static std::map<std::string, Texture> kept; auto [i, fresh] = kept.try_emplace(name); if (fresh) { const auto f = read(own / (std::string(name) + ".png")); int w = 0, h = 0; auto v = rex::ui::DecodeImageRGBA(f.data(), f.size(), w, h); if (!v.empty()) i->second = plain(uint32_t(w), uint32_t(h), std::move(v)); else std::fprintf(stderr, "[menu] %s.png not found\n", name); } return i->second; }
Texture white() { static const Texture t = plain(4, 4, std::vector<uint8_t>(64, 255)); return t; }

// ---- drawing: the first flat pieces the game shows are the pattern for ours
std::optional<gx::DrawPacket> pattern; bool pattern_pair = false;
void put(gx::DrawQueue& to, const Texture& a, const Texture& b, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float r, float g, float bl, float al, bool add) {
    if (!pattern || !a || al <= .002f) return; gx::DrawPacket d = *pattern; d.mesh.reset(); d.texture = a; for (auto& m : d.texture_maps) m.reset(); if (b) d.texture_maps[0] = b; d.texture_wrap.fill(0x30); d.blend.mode = 1; d.blend.source = 4; d.blend.destination = add ? 1 : 5;
    for (size_t i = 0; i < 4; ++i) { auto& v = d.vertices[i]; const bool right = i & 1, low = i & 2; v.position = {right ? x + w : x, low ? y + h : y, 0}; v.color[0] = {255, 255, 255, 255}; for (auto& t : v.texcoord) t = {right ? u1 : u0, low ? v1 : v0}; }
    gx::DrawUniform u = *d.uniforms; for (auto& k : u.registers) k = {0, 0, 0, 0}; u.konst[0] = {1, 1, 1, 1}; auto& m = d.material;
    if (b) { m.stages = 2; m.stage[0].color = 0x00F28F; m.stage[0].alpha = 0x08FFF8; m.stage[0].order = 0x3C0; m.stage[1].color = 0x18F480; m.stage[1].alpha = 0x18EA7C; m.stage[1].order = 0x3C1; u.registers[1] = {r / 2, g / 2, 0, 0}; u.registers[2] = {0, 0, bl / 2, al / 2}; }
    else { m.stages = 1; m.stage[0].color = 0x18FA8F; m.stage[0].alpha = 0x18F670; m.stage[0].order = 0x40; u.materials[0] = {r / 2, g / 2, bl / 2, al / 2}; }
    gx::Shared<gx::DrawUniform> s; d.uniforms = gx::share(s, u); to.push_back(std::move(d));
}
// A leaning piece of a picture: from l to r (measured at the height 18), t to b, put with its left edge at x; the cut follows the slant of the letters. turned: upside down, an n becomes a u.
void piece(gx::DrawQueue& to, const Pic& p, float ox, float oy, float x, float y, float l, float r, float t, float b, float wide, bool turned, float al) {
    if (!p.a || !pattern) return; constexpr float k = .17f; const size_t n = to.size(); put(to, p.a, p.b, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 1, al, false); if (to.size() == n) return; auto& d = to.back(); t = std::max(t, turned ? .4f : oy); b = std::min(b, turned ? 38.4f - oy : oy + p.h);
    for (size_t i = 0; i < 4; ++i) { const bool right = i & 1, low = i & 2; const float v = low ? b : t, w = turned ? 38.4f - v : v, m = turned ? (right ? l : r) : (right ? r : l); d.vertices[i].position = {x + (right ? (r - l) * wide : 0) + (18 - v) * k, y + v, 0}; for (auto& c : d.vertices[i].texcoord) c = {(m + (18 - w) * k - ox) / p.w, (w - oy) / p.h}; }
}
void art(gx::DrawQueue& to, const Pic& p, float x, float y, float w, float h, float a, bool add = false, float u0 = 0, float u1 = -1, float v1 = -1, float light = 1) {   // w, h: as many of the picture's own dots
    if (!p.a) return; if (u1 < 0) u1 = w / p.w; if (v1 < 0) v1 = h / p.h; put(to, p.a, p.b, x, y, w, h, u0, 0, u1, v1, light, light, light, a, add);
}
// ---- the game's letters: 21 of 24 x 24 dots in a row
constexpr uint8_t kEdge[210] = {0,9,7,8,9,8,7,9,10,6,6,8,7,12,10,9,8,11,9,7,9,9,10,13,9,9,9,5,7,5,7,5,6,7,7,5,4,7,5,10,7,7,6,7,5,5,5,7,7,9,6,6,6,7,5,7,5,8,6,6,7,6,6,7,5,7,5,8,6,6,7,6,6,18,18,18,18,6,6,4,6,4,6,4,4,9,12,5,4,4,0,6,10,13,13,13,13,13,14,13,14,14,12,14,14,13,13,14,14,9,10,5,9,9,9,9,9,8,8,8,8,7,7,7,7,10,10,10,10,10,10,10,10,8,7,13,14,9,5,5,5,5,5,5,5,5,5,4,5,5,7,7,7,7,7,7,7,7,11,18,6,4,5,12,3,17,7,11,9,16,6,5,9,17,11,5,13,7,9,9,5,5,10,6,6,5,5,8,4,4,8,6,7,13,11,5,9,9,9,9,14,15};
int code(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A' + 1; if (c >= 'a' && c <= 'z') return c - 'a' + 27; if (c >= '0' && c <= '9') return c - '0' + 53;
    switch (c) { case '(': return 77; case ')': return 78; case ',': return 79; case '?': return 80; case '!': return 81; case '/': return 82; case ':': return 84; case '*': return 85; case '~': return 86; case '-': return 87; case '\'': return 88; case '.': return 89; case '"': return 91; case '&': return 109; case ';': return 164; case '+': return 179; case '=': return 174; case '%': return 187; case '[': return 188; case ']': return 189; case '_': return 190; case '@': return 193; case '>': return 196; case '<': return 197; case '#': return 198; case '\1': return 167; default: return 0; }
}
std::string letters_of(const std::string& s) {   // UTF-8 to what the game can write
    std::string o; for (size_t i = 0; i < s.size(); ++i) { const uint8_t c = uint8_t(s[i]); if (c < 0x80) { o += char(c); continue; } uint32_t v = c < 0xE0 ? c & 31 : c < 0xF0 ? c & 15 : c & 7; for (int n = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3; n && i + 1 < s.size(); --n) v = v << 6 | (uint8_t(s[++i]) & 63);
        static const std::map<uint32_t, char> plain{{0xE7, 'c'}, {0xC7, 'C'}, {0x11F, 'g'}, {0x11E, 'G'}, {0x131, 'i'}, {0x130, 'I'}, {0xF6, 'o'}, {0xD6, 'O'}, {0x15F, 's'}, {0x15E, 'S'}, {0xFC, 'u'}, {0xDC, 'U'}, {0xE9, 'e'}, {0xE1, 'a'}, {0xE4, 'a'}, {0xF1, 'n'}}; const auto p = plain.find(v); o += p == plain.end() ? '?' : p->second; } return o;
}
std::atomic<float> bigger{1}; float wider() { return 1 + (bigger - 1) * .4f; }   // our own lines have less room to the side than above and below
float step_of(char c) { return std::max(6.f, float(kEdge[code(c)]) * 1.03f + .4f); }
}
float Pen::width(const std::string& s, float size) { float w = 0; for (char c : letters_of(s)) w += step_of(c) * size * wider(); return w; }
void Pen::text(float x, float y, const std::string& s, uint32_t rgb, float side, float size) {
    const Texture t = letters.pic(1).a; const float r = float(rgb >> 16 & 255) / 127.5f, g = float(rgb >> 8 & 255) / 127.5f, b = float(rgb & 255) / 127.5f; const std::string l = letters_of(s); x -= width(s, size) * side; const float k1 = size * wider(), k2 = size * bigger; y -= 14.5f * (k2 - size);
    for (char c : l) { const int k = code(c); const float w = float(std::max<int>(6, kEdge[k] + 1)); if (k) put(to, t, {}, x, y, w * k1, 24 * k2, float(k % 21 * 24) / 512, float(k / 21 * 24) / 256, (float(k % 21 * 24) + w) / 512, float(k / 21 * 24 + 24) / 256, r, g, b, alpha, false); x += step_of(c) * k1; }
}
void Pen::box(float x, float y, float w, float h, uint32_t rgb, float a) { put(to, white(), {}, x, y, w, h, 0, 0, 1, 1, float(rgb >> 16 & 255) / 255, float(rgb >> 8 & 255) / 255, float(rgb & 255) / 255, a * alpha, false); }
void Pen::bar(float x, float y, float w, bool lit) {
    for (int id = 29; id >= (lit ? 28 : 29); --id) { const Pic& p = papers.pic(id); if (!p.a) return; put(to, p.a, p.b, x, y, w / 2, 30, 0, 0, .99f, .938f, 1, 1, 1, alpha, id == 28); put(to, p.a, p.b, x + w / 2, y, w / 2, 30, .99f, 0, 0, .938f, 1, 1, 1, alpha, id == 28); }
    const Pic& p = papers.pic(6); for (int k = 0; k < 2; ++k) put(to, p.a, p.b, k ? x + w - 37.4f : x + 23.25f, y - 2, 14.2f, 34, k ? .891f : 0, 0, k ? 0 : .891f, .85f, 1, 1, 1, alpha, false);
}
void Pen::line(float x, float y, float w) { const Pic& p = papers.pic(1); if (p.a) put(to, p.a, p.b, x, y, w, 7, .1f, 0, .9f, .875f, 1, 1, 1, alpha, false); }
void (*over)(Pen&) = nullptr; bool (*title_offers)() = nullptr; void (*title_chosen)() = nullptr;
Glyph glyph(char c) { const int k = code(c); const float w = float(std::max<int>(6, kEdge[k] + 1)); return {float(k % 21 * 24) / 512, float(k / 21 * 24) / 256, (float(k % 21 * 24) + w) / 512, float(k / 21 * 24 + 24) / 256, k ? w : 0, step_of(c)}; }
std::string plain_letters(const std::string& s) { return letters_of(s); }
bool letters_rgba(std::vector<uint8_t>& o, int& w, int& h) {   // its own copy of the file: this is the window's thread
    static Sheet s{"lens2/timw/font.tpl", 0}; uint32_t W, H; const auto e = s.encoded(1, W, H); if (e.empty()) return false; const size_t q = s.w32(s.w32(8) + 8 + 4), at = s.w32(q + 8); if (at + 512 > s.d.size()) return false; w = int(W); h = int(H); o.assign(size_t(W) * H * 4, 0); const uint32_t across = (W + 7) / 8;
    for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) { const uint8_t i = uint8_t(e[(y / 4 * across + x / 8) * 32 + y % 4 * 8 + x % 8]); uint8_t* p = &o[(size_t(y) * W + x) * 4]; p[0] = p[1] = p[2] = s.d[at + i * 2u + 1]; p[3] = s.d[at + i * 2u]; } return true;
}
namespace {
// ---- larger letters: the game's own, line by line, in the room its boxes leave
void enlarge(gx::DrawQueue& q, bool shown) {
    const float k = bigger; if (k <= 1.001f) return; struct Line { std::vector<gx::Vertex*> v; float x0, x1, y; }; std::vector<Line> lines;
    for (auto& d : q) { if (d.mesh || d.material.stages != 1 || !d.texture || d.texture->desc_width != 512 || d.texture->desc_height != 256 || d.material.stage[0].order != 0x40 || d.transforms->projection[3][3] == 0 || d.vertices.size() % 4) continue;
        for (size_t i = 0; i + 4 <= d.vertices.size(); i += 4) { auto* v = &d.vertices[i]; float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; for (int j = 0; j < 4; ++j) { x0 = std::min(x0, v[j].position[0]); x1 = std::max(x1, v[j].position[0]); y0 = std::min(y0, v[j].position[1]); y1 = std::max(y1, v[j].position[1]); }
            if (y1 - y0 < 20 || y1 - y0 > 30) continue; if (lines.empty() || std::fabs(lines.back().y - y0) > .5f || x0 < lines.back().x1 - 3 || x0 > lines.back().x1 + 45) lines.push_back({{}, x0, x1, y0}); auto& l = lines.back(); l.x1 = std::max(l.x1, x1); for (int j = 0; j < 4; ++j) l.v.push_back(v + j); } }
    for (size_t a = 0; a < lines.size();) {   // lines that begin at the same place belong together and get the same width
        size_t b = a + 1; float right = lines[a].x1; while (b < lines.size() && std::fabs(lines[b].x0 - lines[a].x0) < 1 && std::fabs(lines[b].y - lines[b - 1].y) < 60) right = std::max(right, lines[b++].x1);
        for (size_t i = a; i < b; ++i) { auto& l = lines[i]; const bool middle = b - a == 1 && std::fabs((l.x0 + l.x1) / 2 - 320) < 8; const float from = middle ? (l.x0 + l.x1) / 2 : l.x0, room = middle ? 292 / std::max(1.f, (l.x1 - l.x0) / 2) : ((l.y >= 350 ? 585 : std::max(right, 640 - l.x0 + 6)) - l.x0) / std::max(1.f, right - l.x0), kx = std::clamp(room, 1.f, b - a == 1 && !middle && l.y < 350 ? std::min(k, 1.12f) : k);
            if (middle && l.y > 350 && !shown) for (auto& d : q) {   // the dark strip behind a film's words
                if (d.mesh || d.transforms->projection[3][3] == 0 || d.vertices.size() != 4 || !d.texture || d.texture->desc_width == 512) continue; float y0 = 1e9f, y1 = -1e9f, x0 = 1e9f, x1 = -1e9f; for (const auto& v : d.vertices) y0 = std::min(y0, v.position[1]), y1 = std::max(y1, v.position[1]), x0 = std::min(x0, v.position[0]), x1 = std::max(x1, v.position[0]);
                if (y1 - y0 > 40 || y0 > l.y + 14 || y1 < l.y + 14 || x1 - x0 > 600 || x1 < l.x0 - 60 || x0 > l.x1 + 60) continue; for (auto& v : d.vertices) v.position[0] = from + (v.position[0] - from) * kx, v.position[1] = l.y + 14.5f + (v.position[1] - l.y - 14.5f) * (1 + (k - 1) * .6f); }
            for (auto* v : l.v) { v->position[0] = from + (v->position[0] - from) * kx; v->position[1] = l.y + 14.5f + (v->position[1] - l.y - 14.5f) * k; } } a = b; }
}
// ---- what the game shows
enum Page { none, collect, online, month, yours, ghosts, awards }; constexpr float kSlots[8][2] = {{59.25f, 53}, {30, 90}, {27, 128}, {18.75f, 166}, {16.5f, 204}, {19.5f, 242}, {27, 280}, {42.75f, 319}};
struct Entry { int id = 0; bool lit = false; float alpha = 1; }; std::vector<Entry> seen, last; bool glow = false; float strength = 0;   // the entries of this picture and of the one before
int mine = 0, page = none, row = 0, at = 0, going = none; float turn = 0, change = 1, papers_up = 0, slide = 0; std::atomic<bool> to_yours{false}, up{false}; double open_since = 0;
std::unordered_map<uint64_t, int> known; std::unordered_map<const void*, std::pair<std::weak_ptr<const gx::TexturePixels>, int>> named;
int name(const gx::DrawPacket& d, const Pixels& p) {   // which picture of the menu this is; -1 none of them
    if (known.empty()) { known[0] = -1; for (int l = 0; l < 5; ++l) { Sheet &t = tops[l], &w = titles[l]; const auto add = [&](Sheet& from, int n, int as) { for (int i = 0; i < n; ++i) { uint32_t w, h; if (const auto e = from.encoded(i, w, h); !e.empty()) known.emplace(sum(e) ^ (uint64_t(w) << 40 | uint64_t(h) << 20), as + i + l * 10000); } }; add(t, t.count(), 0); if (w.count() > 9) add(w, 10, 1000); } }   // the words are pictures of their own in every language
    const void* key = d.texture.get(); const auto told = [](int id) { if (id < 0) return id; if (id % 10000 < 16) tongue = id / 10000; return id % 10000; }; if (auto i = named.find(key); i != named.end() && i->second.first.lock() == d.texture) return told(i->second.second); if (named.size() > 4000) named.clear();
    int id = -1; if (p.format == 9 && p.bytes.size() < 200000) if (const auto i = known.find(sum(p.bytes) ^ (uint64_t(p.width) << 40 | uint64_t(p.height) << 20)); i != known.end()) id = i->second; named[key] = {d.texture, id}; return told(id);
}
void fade(gx::DrawPacket& d, float k) { if (k >= 1) return; gx::DrawUniform u = *d.uniforms; if (d.material.stages == 2) u.registers[2][3] *= k; else u.materials[0][3] = std::min(.5f, u.materials[0][3]) * k; gx::Shared<gx::DrawUniform> s; d.uniforms = gx::share(s, u); }
void place(gx::DrawPacket& d, float x, float y, float w, float h) { for (size_t i = 0; i < 4; ++i) { d.vertices[i].position[0] = i & 1 ? x + w : x; d.vertices[i].position[1] = i & 2 ? y + h : y; } }
// Eight places as the game laid them out; with more entries they move closer along the same line.
std::array<float, 2> slot(int i, int all) { float t = float(i); if (all > 8) t = float(i) * 7 / float(all - 1); const int k = std::clamp(int(t), 0, 6); const float f = t - float(k); return {kSlots[k][0] + (kSlots[k + 1][0] - kSlots[k][0]) * f, kSlots[k][1] + (kSlots[k + 1][1] - kSlots[k][1]) * f}; }
// The title: New Game, Load Game, Options (pictures 3 to 9 of Title.tpl; 0 to 2 "Press"); with Continue before them all four stand in the middle again.
bool title_now = false, title_on = false, title_mine = false, title_fresh = true; float title_alpha = 0; double title_since = 0; constexpr float kTitleShift = 56.5f, kTitleLeft = 100.5f; constexpr uint32_t kTitleCursor = 0x529DC0;   // 0, 1, 2
void title_word(gx::DrawQueue& q, bool lit, float a) {
    const Pic &opt = words.pic(lit ? 8 : 9), &game = words.pic(lit ? 3 : 4); const float ox = lit ? 0.f : 4.f, oy = lit ? 0.f : 5.f; float x = kTitleLeft; const float y = 362; const auto one = [&](const Pic& p, float l, float r, float t = 0, float b = 40, float wide = 1, bool turned = false, float at = -1) { piece(q, p, ox, oy, at < 0 ? x : at, y, l, r, t, b, wide, turned, a); if (at < 0) x += r - l; };
    const float c = x; one(game, 47.2f, 62, 0, 16, 1, false, c); one(opt, 3.7f, 9.3f, 16, 21, 1, false, c); one(opt, 9.3f, 12.6f, 16, 21, 2.7f, false, c + 5.6f); one(opt, 3.7f, 18.2f, 21, 40, 1, false, c); x = c + 12.9f;   // C: the G above, the O below
    one(opt, 39.9f, 49); one(opt, 49, 57.7f); one(opt, 26.7f, 34.6f); one(opt, 34.6f, 39.9f); one(opt, 49.3f, 57.7f); one(opt, 49.5f, 57.9f, 0, 40, 1, true); x += .3f; one(game, 80.7f, 92.5f);
}
float out() { return std::clamp(1 - turn * 2, 0.f, 1.f); } float in() { return std::clamp(turn * 2 - 1, 0.f, 1.f); }   // the menu goes, then the page comes
bool viewer(int p) { return p == month || p == yours; }
}
std::vector<uint8_t> unpacked(const fs::path& f) { auto d = read(f); while (unpack(d)) {} return d; }
bool open() { return up; } bool showing() { return !seen.empty(); }
void photographs() { to_yours = true; }
bool draw(gx::DrawPacket& d, const Pixels& p) {
    if (d.vertices.size() != 4 || !d.state->viewport || (*d.state->viewport)[2] < 600 || d.state->descriptors[0] != gx::Mode::none) return true;
    const bool pair = d.material.stages == 2 && d.texture && d.texture_maps[0] && !d.texture->gpu_only && d.material.stage[0].order == 0x3C0, font = d.material.stages == 1 && d.texture && d.texture->desc_width == 512 && d.texture->desc_height == 256 && d.material.stage[0].order == 0x40;
    if (pair && !pattern) { pattern = d; pattern->mesh.reset(); }
    if (pair && last.empty() && title_offers) if (const int id = name(d, p); id >= 1000) {
        if (id < 1003) { title_fresh = true; return true; } if (!title_offers()) return true; title_now = true; const float a = std::min(1.f, d.uniforms->registers[2][3] * 2); const bool lit = id == 1003 || id == 1005 || id == 1006 || id == 1008; if (!lit) title_alpha = std::max(title_alpha, a);
        if (lit && title_mine) return false; for (size_t i = 0; i < 4; ++i) d.vertices[i].position[0] += kTitleShift; return true;
    }
    if (last.empty() && !pair) return true; const float y = d.vertices[0].position[1];
    if (font) { if (last.empty() || seen.empty() || y < 360) return true; if (mine || turn > 0) return false; return true; }
    if (!pair) return true; const int id = name(d, p);
    if (id < 0) { if (!last.empty() && !seen.empty() && papers_up > 0 && d.texture->desc_width == 128 && d.texture->desc_height == 64 && y >= 340) { fade(d, 1 - papers_up); return papers_up < 1; } return true; }
    if (id == 16) { if (mine) return false; fade(d, out()); if (!last.empty() && last.size() + 2 > 8) for (size_t i = 0; i < last.size(); ++i) if (last[i].lit) { const auto s = slot(int(i), int(last.size()) + 2); place(d, s[0] - 6, s[1] - 5, 179.1f, 44); } return turn < .5f; }
    if (id < 16) {
        const float a = std::min(1.f, d.uniforms->registers[2][3] * 2); const bool lit = id >= 8; seen.push_back({id & 7, lit, a}); strength = std::max(strength, a);
        // Which place it has: the game draws the chosen one first and the others from the bottom up, so the place comes from where it stands.
        int k = 0; float best = 1e9f; for (int i = 0; i < 8; ++i) if (const float o = std::fabs(d.vertices[0].position[1] + (lit ? 7.f : 0.f) - kSlots[i][1]); o < best) best = o, k = i; seen.back().id |= k << 8;
        const int all = int(last.size()) + 2; const auto s = slot(k, std::max(8, all));
        if (lit && mine) { const Pic& idle = tops[tongue].pic(id & 7); if (idle.a) { d.texture = idle.a; d.texture_maps[0] = idle.b; place(d, s[0], s[1], 145.4f, idle.h > 40 ? 41.f : idle.h); for (size_t i = 0; i < 4; ++i) for (auto& t : d.vertices[i].texcoord) t = {i & 1 ? 145.4f / idle.w : 0.f, i & 2 ? (idle.h > 40 ? 41.f : idle.h) / idle.h : 0.f}; } }
        else if (all > 8) { const float w = d.vertices[1].position[0] - d.vertices[0].position[0], h = d.vertices[2].position[1] - d.vertices[0].position[1]; place(d, s[0] - (lit ? 2.2f : 0), s[1] - (lit ? 7.f : 0), w, h); }
        fade(d, out()); return turn < .5f;
    }
    if (id <= 83) { fade(d, out()); return turn < .5f; }   // chapter, time, points, Mio
    return true;   // the round window behind
}
namespace {
// ---- pictures of photographs: read and unpacked beside the game
struct Photo { std::string key, player, when; int id = 0, likes = 0, room = 0; int64_t taken = 0; bool sent = false, liked = false; };
struct Got { int w = 0, h = 0; std::vector<uint8_t> rgba; }; std::mutex lock; std::map<std::string, Got> arrived; std::set<std::string> asked; std::map<std::string, std::pair<Texture, float>> pictures; std::vector<Photo> best; std::string best_state = ""; bool best_asked = false; double best_at = 0; std::atomic<int> loading{0};
void halve(Got& g) { Got s; s.w = g.w / 2; s.h = g.h / 2; s.rgba.resize(size_t(s.w) * s.h * 4); for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) for (int c = 0; c < 4; ++c) { const auto p = [&](int a, int b) { return int(g.rgba[(size_t(b) * g.w + a) * 4 + c]); }; s.rgba[(size_t(y) * s.w + x) * 4 + c] = uint8_t((p(x * 2, y * 2) + p(x * 2 + 1, y * 2) + p(x * 2, y * 2 + 1) + p(x * 2 + 1, y * 2 + 1) + 2) / 4); } g = std::move(s); }
void bring(std::string key, bool web) {
    ++loading; std::string bytes; if (web) { if (nobk::online::get("/api/zero2/img/" + key + ".jpg", &bytes) != 200) bytes.clear(); } else { const auto f = read(fs::u8path(album::file(key))); bytes.assign(f.begin(), f.end()); }
    Got g; if (!bytes.empty()) g.rgba = rex::ui::DecodeImageRGBA(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), g.w, g.h); while (g.w > 1500 && !g.rgba.empty()) halve(g);
    if (!g.rgba.empty()) {   // and a round one for the glass of the first page
        Got r; r.w = r.h = 256; r.rgba.resize(256 * 256 * 4); Got s = g; while (s.h > 512) halve(s); const float k = float(s.h) / 256; for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) { const int sx = std::clamp(int(float(s.w) / 2 + (float(x) - 127.5f) * k), 0, s.w - 1), sy = std::clamp(int((float(y) + .5f) * k), 0, s.h - 1); uint8_t* o = &r.rgba[(size_t(y) * 256 + x) * 4]; std::memcpy(o, &s.rgba[(size_t(sy) * s.w + sx) * 4], 3); o[3] = uint8_t(std::clamp(127.f - std::hypot(float(x) - 127.5f, float(y) - 127.5f), 0.f, 1.f) * 255); }
        std::lock_guard l(lock); arrived[key + "/round"] = std::move(r);
    }
    std::lock_guard l(lock); arrived[key] = std::move(g); --loading;
}
const std::pair<Texture, float>* picture(const std::string& key, bool web, bool round = false) {
    { std::lock_guard l(lock); for (auto& [k, g] : arrived) pictures[k] = g.rgba.empty() ? std::pair<Texture, float>{} : std::pair<Texture, float>{plain(uint32_t(g.w), uint32_t(g.h), std::move(g.rgba)), float(g.w) / float(g.h)}; arrived.clear(); }
    if (!asked.contains(key) && loading < 2) { asked.insert(key); std::thread(bring, key, web).detach(); } const auto i = pictures.find(round ? key + "/round" : key); return i == pictures.end() ? nullptr : &i->second;
}
std::string field(const std::string& o, const char* k) { const std::string n = "\"" + std::string(k) + "\""; size_t p = o.find(n); if (p == std::string::npos) return ""; p = o.find(':', p); if (p == std::string::npos) return ""; ++p; while (p < o.size() && o[p] == ' ') ++p; if (p < o.size() && o[p] == '"') { const size_t e = o.find('"', p + 1); return o.substr(p + 1, e - p - 1); } size_t e = p; while (e < o.size() && o[e] != ',' && o[e] != '}') ++e; return o.substr(p, e - p); }
int64_t month_began() { std::time_t t = std::time(nullptr) + 3 * 3600; std::tm g{};   // by the clock of Turkey, as the server counts
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    return int64_t(t) - 3 * 3600 - (g.tm_mday - 1) * 86400ll - g.tm_hour * 3600 - g.tm_min * 60 - g.tm_sec; }
constexpr const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
std::string this_month() { std::time_t t = std::time(nullptr); std::tm b{};
#ifdef _WIN32
    localtime_s(&b, &t);
#else
    localtime_r(&t, &b);
#endif
    return kMonths[b.tm_mon]; }
std::string date(int64_t at) { std::time_t t = std::time_t(at); std::tm b{};
#ifdef _WIN32
    localtime_s(&b, &t);
#else
    localtime_r(&t, &b);
#endif
    return std::to_string(b.tm_mday) + " " + kMonths[b.tm_mon] + " " + std::to_string(b.tm_year + 1900); }
void ask_best() {
    { std::lock_guard l(lock); if (best_asked || (best_at && double(SDL_GetTicks()) - best_at < 60000)) return; best_asked = true; if (best.empty()) best_state = "Asking NOBK.Online ..."; }
    std::thread([] {
        std::vector<Photo> v; bool good = true; const int64_t from = month_began();
        for (int p = 1; p <= 2 && good; ++p) { std::string a; good = nobk::online::get("/api/zero2/photos?sort=month&page=" + std::to_string(p), &a) == 200; const size_t l = a.find("\"list\""); if (!good || l == std::string::npos) break; size_t n = 0;
            for (size_t i = a.find('{', l); i != std::string::npos; i = a.find('{', i + 1)) { const size_t e = a.find('}', i); if (e == std::string::npos) break; const std::string o = a.substr(i, e - i + 1); ++n; Photo q; q.id = std::atoi(field(o, "id").c_str()); q.key = std::to_string(q.id); q.player = field(o, "player"); q.taken = std::atoll(field(o, "at").c_str()); q.likes = std::atoi(field(o, "likes").c_str()); q.room = std::atoi(field(o, "room").c_str()); if (q.id && q.taken >= from) v.push_back(q); i = e; } if (n < 24) break; }
        std::stable_sort(v.begin(), v.end(), [](const Photo& a, const Photo& b) { return a.likes > b.likes; }); if (v.size() > 20) v.resize(20);
        std::lock_guard l(lock); for (auto& q : v) for (const auto& o : best) if (o.id == q.id) q.liked = o.liked; if (good) { best = std::move(v); best_state = best.empty() ? "No photograph has been sent this month. Yours could be the first." : ""; } else if (best.empty()) best_state = "NOBK.Online cannot be reached."; best_at = double(SDL_GetTicks()); best_asked = false; }).detach();
}
std::vector<Photo> photos_of(int p) {
    if (p == month) { std::lock_guard l(lock); return best; } std::vector<Photo> v; for (const auto& a : album::photos()) { Photo q; q.key = a.name; q.room = int(a.room); q.sent = a.sent; int y = 0, m = 0, d = 0, h = 0, i = 0; if (std::sscanf(a.name.c_str(), "%d-%d-%d_%d-%d", &y, &m, &d, &h, &i) == 5 && m >= 1 && m <= 12) { char t[48]; std::snprintf(t, sizeof t, "%d %s %d %02d:%02d", d, kMonths[m - 1], y, h, i); q.when = t; } v.push_back(q); } return v;
}
std::string place_of(int room) {   // as autosave.cpp: from the name of the room's file
    const auto w = [](uint32_t a) { const uint8_t* p = memory + a; return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }; const uint32_t p = w(0x4702F0 + uint32_t(room & 255) * 24); if (p >> 24 != 0x80 || (p & 0xFFFFFF) + 64 > 0x1800000) return "Minakami Village"; const char* s = reinterpret_cast<const char*>(memory + (p & 0x1FFFFFF)); const std::string t(s, strnlen(s, 60)); const size_t c = t.rfind('/'); const std::string n = c == std::string::npos ? t : t.substr(c + 1);
    for (const auto& [k, v] : {std::pair{"ROS", "Osaka House"}, {"RTB", "Tachibana House"}, {"RRY", "Kiryu House"}, {"RKS", "Kurosawa House"}, {"RCH", "Tsuchihara House"}, {"RKH", "Kureha Shrine"}}) if (n.starts_with(k)) return v; return "Minakami Village";
}
std::string note; double note_at = 0; void tell(const std::string& t) { note = t; note_at = double(SDL_GetTicks()); }
void like(int id, bool on) { std::thread([id, on] { std::string a; const int s = nobk::online::post("/api/zero2/v1/like", "{\"id\": " + std::to_string(id) + ", \"on\": " + (on ? "true" : "false") + "}", "application/json", &a); std::lock_guard l(lock);
    if (s == 200) { for (auto& p : best) if (p.id == id) p.liked = on, p.likes = std::atoi(field(a, "likes").c_str()); note.clear(); } else tell(s == 400 ? "This photograph is your own." : s == 403 ? "Please sign in again (F1, Account)." : s == 429 ? "A little slower, please." : "NOBK.Online cannot be reached."); }).detach(); }

// ---- the pages, laid out as the game lays out Records and its papers
void header(gx::DrawQueue& q, float a, const char* lettering, int icon) {
    art(q, papers.pic(5), 39.75f, 25, 286.3f, 34, a); art(q, papers.pic(4), 45.75f, 20, 178.3f, 44, a, true); const Pic& i = top.pic(icon); const float cut = icon == 15 ? 50.f : 52.f; art(q, i, 51.75f, 17, cut, 49, a); for (int k = 0; k < 6; ++k) put(q, i.a, i.b, 51.75f + cut + float(k) * 3, 17, 3, 49, (cut + float(k) * 3) / i.w, 0, (cut + float(k) * 3 + 3) / i.w, 49 / i.h, 1, 1, 1, a * (1 - (float(k) + .5f) / 6), false);
    put(q, drawn(lettering), {}, 51.75f, 17, 184, 56, 0, 0, 1, 1, 1, 1, 1, a, false); art(q, papers.pic(2), 33.75f, 0, 27.6f, 108, a);
    for (int k = 0; k < 6; ++k) art(q, papers.pic(1), 61.5f + float(k) * 60, 59, 59.9f, 7, a); for (int k = 0; k < 3; ++k) art(q, papers.pic(1), 61.5f + float(k) * 60, 19, 59.9f, 7, a); art(q, papers.pic(0), 241.5f, 19, 57.7f, 7, a); art(q, papers.pic(0), 421.5f, 59, 57.7f, 7, a);
}
struct Line { std::string text, value; bool dim = false; };
void list(gx::DrawQueue& q, float a, const std::vector<Line>& lines, int chosen, float pitch, int from = 0, int all = 0) {
    for (int k = 0; k < 10; ++k) art(q, papers.pic(36), 72, 103 + float(k) * 25, 338.1f, 25, a, false, 0, .963f); art(q, papers.pic(35), 83.25f, 133, 9.7f, 191, a); { const int here = int(lines.size()); const float len = all > here ? std::max(28.f, 189.f * float(here) / float(all)) : 189.f, y = 135 + (all > here ? (189 - len) * float(from) / float(all - here) : 0); art(q, papers.pic(34), 84, y + len - 10, 7.4f, 10, a); art(q, papers.pic(33), 84, y + 5, 7.4f, len - 15, a, false, 0, .938f, .958f); art(q, papers.pic(32), 84, y, 7.4f, 5, a); } art(q, papers.pic(31), 82.5f, 325, 10.4f, 15, a); art(q, papers.pic(30), 82.5f, 117, 10.4f, 15, a);
    const float y0 = 125 - (pitch < 35 ? 14.f : 0); const auto bar = [&](int id, float y, float alpha, bool add) { const Pic& p = papers.pic(id); art(q, p, 105.75f, y, 142.4f, 30, alpha, add, 0, .99f, .938f); art(q, p, 248.15f, y, 142.4f, 30, alpha, add, .99f, 0, .938f); };
    Pen pen{q, a}; for (int i = 0; i < int(lines.size()); ++i) { const float y = y0 + float(i) * pitch; bar(29, y, a, false); if (i == chosen) bar(28, y, a, true); art(q, papers.pic(6), 129, y - 2, 14.2f, 34, a); art(q, papers.pic(6), 354, y - 2, 14.2f, 34, a, false, .891f, 0); const auto& line = lines[size_t(i)]; const uint32_t c = i == chosen ? 0xE6E6E6 : line.dim ? 0x6C6048 : 0xA08A5C; const float room = 190 - Pen::width(line.value); pen.text(149.25f, y + 3, line.text, c, 0, std::min(1.f, room / std::max(1.f, Pen::width(line.text)))); pen.text(347, y + 3, lines[size_t(i)].value, c, 1); }
}
void glass(gx::DrawQueue& q, float a, const Texture& inside, float big) {
    art(q, papers.pic(27), 410.25f, 123, 158.2f, 209, a, false, 0, .994f, .938f); if (inside) { const float w = 74 * big, h = 98.6f * big; put(q, inside, {}, 489 - w, 227.5f - h, w * 2, h * 2, 0, 0, 1, 1, 1, 1, 1, a, false); } art(q, papers.pic(26), 412.5f, 125, 152.9f, 204, a, true, 0, .956f, .981f);
}
void frame(gx::DrawQueue& q, float a) {
    art(q, papers.pic(25), 199.5f, 346, 180.6f, 11, a); art(q, papers.pic(25), 76.5f, 346, 180.6f, 11, a); art(q, papers.pic(24), 58.5f, 295, 65.9f, 73, a); art(q, papers.pic(23), 66.75f, 136, 8.1f, 119, a); art(q, papers.pic(23), 66.75f, 176, 8.1f, 119, a); art(q, papers.pic(22), 58.5f, 86, 65.9f, 50, a); art(q, papers.pic(21), 199.5f, 100, 180.6f, 9, a); art(q, papers.pic(21), 96, 100, 180.6f, 9, a); art(q, papers.pic(20), 380.25f, 322, 200.2f, 46, a); art(q, papers.pic(19), 380.25f, 86, 200.2f, 236, a);
}
void below(gx::DrawQueue& q, float a, const std::string& one, const std::string& two = "") { Pen p{q, a}; p.text(130.5f, 371, one); p.text(130.5f, 395, two); }
void show_collection(gx::DrawQueue& q, float a) {
    const auto all = collection::rows(); std::vector<Line> l; int f = 0, n = 0; for (const auto& r : all) { l.push_back({r.name, std::to_string(r.found) + " / " + std::to_string(r.all)}); f += r.found; n += r.all; } int have = 0; const auto won = achievements::rows(); for (const auto& r : won) have += r.at != 0; l.push_back({"Achievements", std::to_string(have) + " / " + std::to_string(won.size())}); list(q, a, l, row, 27.5f); glass(q, a, {}, 1); frame(q, a); header(q, a, "collectibles_lit", 15);
    if (row == int(all.size())) { Pen p{q, a}; p.text(489, 190, std::to_string(have), 0xC8B484, .5f, 2.4f); p.text(489, 238, "of " + std::to_string(won.size()), 0x94906E, .5f); p.text(566, 395, std::string(pad_hands() == 0 ? "E" : pad_hands() == 2 ? "Cross" : "A") + "  See them", 0x7A6C48, 1); below(q, a, "What you have achieved in the village."); }
    if (row < int(all.size())) { const auto& r = all[size_t(row)]; if (row == 6 && r.found < r.all) { Pen{q, a}.text(566, 395, std::string(pad_hands() == 0 ? "E" : pad_hands() == 2 ? "Cross" : "A") + "  See what is missing", 0x7A6C48, 1); } const std::string big = std::to_string(collection::percent(r.found, r.all)) + "%"; Pen p{q, a}; p.text(489, 186, big, 0xC8B484, .5f, 2.4f); p.text(489, 238, r.name, 0x94906E, .5f); p.text(489, 262, "Overall " + std::to_string(collection::percent(f, n)) + "%", 0x7A6C48, .5f);
        static constexpr const char* what[] = {"Journals and diaries", "Clippings and notes", "Old manuscripts", "Photographs left behind in the village", "Maps", "Items that open the way", "Spirits photographed for the Ghost List"}; below(q, a, row < 7 ? what[row] : r.name, r.found >= r.all ? "All of them have been found." : std::to_string(r.found) + " of " + std::to_string(r.all) + " found."); }
}
// ---- the Ghost List with what is still missing: names, places and stories stand in the player's own msg.objb, 237 times {name, place, story} from 22611 on
struct Ghost { int id = 0, number = 0; bool taken = false; std::string name, place, house; };
const std::vector<Ghost>& ghost_book() {
    static std::vector<Ghost> book; static bool looked = false; if (looked) return book; looked = true; auto d = read(files / "ffx2bin/msg/msg.objb"); while (unpack(d)) {} if (d.size() != 293716) { std::fprintf(stderr, "[menu] msg.objb is another one\n"); return book; }
    std::array<char, 256> back{}; for (int c = 32; c < 127; ++c) if (const int k = code(char(c))) back[size_t(k)] = char(c); const auto text = [&](size_t n) { const size_t p = 0x22611 + n * 4; uint32_t o = uint32_t(d[p]) << 24 | d[p + 1] << 16 | d[p + 2] << 8 | d[p + 3]; std::string s; for (; o < d.size() && d[o] != 0xFF; ++o) s += back[d[o]] ? back[d[o]] : ' '; return s; };
    for (int i = 0; i < 237; ++i) {
        Ghost g; g.id = i; g.name = text(size_t(i) * 3); g.place = text(size_t(i) * 3 + 1); const std::string story = text(size_t(i) * 3 + 2); if (g.name.find_first_not_of(' ') == std::string::npos) { book.push_back(g); continue; }
        const auto in = [&](std::initializer_list<const char*> l) { for (const char* w : l) if (g.place.find(w) != std::string::npos) return true; return false; };
        if (in({"Misono", "Bridge", "Cemetery", "Decayed", "Junction", "Storehouse", "Shrine", "Weeds", "Passage", "House - "})) g.house = "Minakami Village"; else if (in({"Osaka", "Study", "Sunken", "Dirt", "Large Tatami", "Back Room", "Servant", "Dressing"})) g.house = "Osaka House"; else if (in({"Kiryu", "Hanging Doll", "Forbidden"})) g.house = "Kiryu House"; else if (in({"Tachibana"})) g.house = "Tachibana House"; else if (in({"Abyss", "Sacrificial", "Deep Path"})) g.house = "Underground";
        else if (in({"Clock", "Corridor of Contrasts", "Projector", "Storeroom with Window"}) || g.place == "Tatami Room") g.house = story.find("Kiryu") != std::string::npos ? "Kiryu House" : story.find("Chitose") != std::string::npos ? "Tachibana House" : "Kiryu or Tachibana House"; else g.house = "Kurosawa House"; book.push_back(g);
    } return book;
}
bool ghosts_all = false; int ghost_at = 0;
std::vector<Ghost> ghosts_now(int* taken = nullptr, int* all = nullptr) {
    std::vector<Ghost> v; int t = 0, n = 0; for (auto g : ghost_book()) { const uint8_t* m = memory + 0x5E4950 + g.id * 8; if (m[1] == 0xFF) continue; ++n; g.number = m[1] + 1; g.taken = m[0] != 0; t += g.taken; if (ghosts_all || !g.taken) v.push_back(std::move(g)); }
    std::sort(v.begin(), v.end(), [](const Ghost& a, const Ghost& b) { return a.number < b.number; }); if (taken) *taken = t; if (all) *all = n; return v;
}
const Pic& ghost_picture(int id) {   // the small photograph of the game's own list
    static std::map<int, std::unique_ptr<Sheet>> kept; auto& s = kept[id]; if (!s) { char n[64]; if (id < 178) std::snprintf(n, sizeof n, "ffx2bin/tim/ghost_list/rei_pht_%03d.tpl", id); else std::snprintf(n, sizeof n, "lens2/2d/story/ghost_list/rei_pht_%03d.tpl", id + 17); s = std::make_unique<Sheet>(n, 0x82000000u + uint32_t(id) * 0x1000); } return s->pic(0);
}
void show_ghosts(gx::DrawQueue& q, float a) {
    int taken = 0, all = 0; const auto v = ghosts_now(&taken, &all); ghost_at = std::clamp(ghost_at, 0, std::max(0, int(v.size()) - 1)); const int here = std::min(7, int(v.size())), from = std::clamp(ghost_at - 3, 0, std::max(0, int(v.size()) - 7));
    std::vector<Line> l; for (int i = from; i < from + here; ++i) { const auto& g = v[size_t(i)]; l.push_back({g.taken ? g.name : g.place, std::to_string(g.number), !g.taken && ghosts_all}); } list(q, a, l, ghost_at - from, 31.5f, from, int(v.size())); glass(q, a, {}, 1); Pen p{q, a}; const std::string ok = pad_hands() == 0 ? "E" : pad_hands() == 2 ? "Cross" : "A";
    if (v.empty()) { p.text(489, 206, all ? "Complete" : "Not yet", 0xC8B484, .5f, 1.3f); frame(q, a); header(q, a, "collectibles_lit", 15); below(q, a, all ? "Every spirit of the Ghost List has been photographed." : "The Ghost List cannot be read.", ok + "  Show all of them"); return; }
    const auto& g = v[size_t(ghost_at)]; static const Pic none_yet; const Pic& t = g.taken ? ghost_picture(g.id) : none_yet; if (t.a) { const float w = 87, h = 77; put(q, t.a, t.b, 489 - w / 2, 176, w, h, 0, 0, 1, 1, 1, 1, 1, a, false); } else p.text(489, 176, "?", 0xC8B484, .5f, 3); p.text(489, 262, std::to_string(taken) + " / " + std::to_string(all), 0x94906E, .5f); frame(q, a); header(q, a, "collectibles_lit", 15);
    const std::string where = g.place == g.house || g.house.empty() ? g.place : g.place + ", " + g.house; below(q, a, g.taken ? g.name : where, g.taken ? where : "Not photographed yet."); p.text(566, 395, ok + (ghosts_all ? "  Only the missing" : "  Show all"), 0x7A6C48, 1);
}
// ---- the port's achievements, as another page of the list
int award_at = 0;
void show_awards(gx::DrawQueue& q, float a) {
    const auto v = achievements::rows(); int have = 0; for (const auto& r : v) have += r.at != 0; award_at = std::clamp(award_at, 0, std::max(0, int(v.size()) - 1)); const int here = std::min(7, int(v.size())), from = std::clamp(award_at - 3, 0, std::max(0, int(v.size()) - 7));
    std::vector<Line> l; for (int i = from; i < from + here; ++i) l.push_back({v[size_t(i)].name, "", !v[size_t(i)].at}); list(q, a, l, award_at - from, 31.5f, from, int(v.size())); glass(q, a, {}, 1); Pen p{q, a}; const auto& r = v[size_t(award_at)];
    p.text(489, 190, std::to_string(have), 0xC8B484, .5f, 2.4f); p.text(489, 238, "of " + std::to_string(v.size()), 0x94906E, .5f); frame(q, a); header(q, a, "collectibles_lit", 15); below(q, a, r.how, r.at ? date(r.at) : "Not yet.");
}
void show_online(gx::DrawQueue& q, float a) {
    ask_best(); std::vector<Photo> b; std::string state; { std::lock_guard l(lock); b = best; state = best_state; } const auto y = photos_of(yours); list(q, a, {{"Photographs of the Month", b.empty() ? "" : std::to_string(b.size())}, {"Your Photographs", y.empty() ? "" : std::to_string(y.size())}}, row, 35);
    Texture t; if (row == 0 && !b.empty()) { if (const auto* p = picture(b[0].key, true, true)) t = p->first; } else if (row == 1 && !y.empty()) if (const auto* p = picture(y[0].key, false, true)) t = p->first; glass(q, a, t, 1); if (!t) { Pen p{q, a}; p.text(489, 215, "NOBK.Online", 0x7A6C48, .5f); } frame(q, a); header(q, a, "nobk_lit", 10);
    const bool in_there = nobk::online::state() == nobk::online::State::signed_in; if (row == 0) below(q, a, "The most liked photographs of " + this_month() + ".", b.empty() ? state : "First: " + b[0].player + ", " + std::to_string(b[0].likes) + (b[0].likes == 1 ? " like" : " likes")); else below(q, a, "Send your photographs to the Spirit Album.", in_there ? "Signed in as " + nobk::online::session().name + "." : "You will be asked to sign in to NOBK.Online.");
}
void show_photos(gx::DrawQueue& q, float a) {
    const auto v = photos_of(page); at = std::clamp(at, 0, std::max(0, int(v.size()) - 1)); art(q, papers.pic(62), 92.25f, 130, 452.9f, 265, a, false, 0, .976f, .978f); Pen p{q, a}; p.box(95, 133, 447, 258, 0x000000, .35f);
    if (!v.empty()) {
        const Photo& f = v[size_t(at)]; const float w = 264, h = 240, x = 106, y = 142; p.box(x - 2.2f, y - 3, w + 4.4f, h + 6, 0xB9AC8C); p.box(x, y, w, h, 0x0A0808); const auto* t = picture(f.key, page == month); for (int k : {1, -1}) if (at + k >= 0 && at + k < int(v.size())) picture(v[size_t(at + k)].key, page == month);
        if (t && t->first) { const float r = t->second * .75f / (w / h); const float ww = r > 1 ? w : w * r, hh = r > 1 ? h / r : h; put(q, t->first, {}, x + (w - ww) / 2, y + (h - hh) / 2, ww, hh, 0, 0, 1, 1, 1, 1, 1, a * (1 - std::min(1.f, std::fabs(slide))), false); } else p.text(x + w / 2, y + h / 2 - 12, t ? "The photograph cannot be shown." : "Loading ...", 0x7A6C48, .5f);
        const float c = 384; float line = 140; const auto say = [&](const std::string& s, uint32_t rgb) { std::string word, l; for (size_t i = 0; i <= s.size(); ++i) { if (i < s.size() && s[i] != ' ') { word += s[i]; continue; } if (!l.empty() && Pen::width(l + " " + word) > 152) { p.text(c, line, l, rgb); line += 22; l.clear(); } l += (l.empty() ? "" : " ") + word; word.clear(); } if (!l.empty()) { p.text(c, line, l, rgb); line += 22; } };
        if (page == month) { say(f.player, 0xD8C898); say(place_of(f.room), 0x94906E); say(date(f.taken), 0x7A6C48); line += 12; say(std::to_string(f.likes) + (f.likes == 1 ? " like" : " likes"), 0xC8B484); line += 12; say(f.liked ? "You like this photograph." : "Confirm to like it.", f.liked ? 0xC8B484 : 0x94906E); }
        else { say(place_of(f.room), 0xD8C898); if (f.key.find("_free") != std::string::npos) say("Free camera", 0x94906E); say(f.when.substr(0, f.when.rfind(' ')), 0x7A6C48); say(f.when.substr(f.when.rfind(' ') + 1), 0x7A6C48); line += 12; say(f.sent ? "It is in the Spirit Album on nobkonline.com" : album::sending(f.key) ? "It is on its way ..." : "Confirm to send it to the Spirit Album.", f.sent ? 0xC8B484 : 0x94906E); }
        if (!note.empty() && double(SDL_GetTicks()) - note_at < 4000) { line = 346; say(note, 0xD88860); }
    } else { std::string s; { std::lock_guard l(lock); s = best_state; } p.text(319, 240, page == month ? s : "No photographs yet. Raise the Camera Obscura and take one.", 0x94906E, .5f); }
    art(q, papers.pic(61), 318.75f, 64, 255.6f, 71, a); art(q, papers.pic(60), 64.5f, 64, 254.9f, 71, a); art(q, papers.pic(59), 71.25f, 135, 26.2f, 128, a); art(q, papers.pic(58), 71.25f, 262, 26.2f, 128, a); art(q, papers.pic(57), 64.5f, 389, 224.9f, 44, a); art(q, papers.pic(56), 288.75f, 392, 61.4f, 41, a); art(q, papers.pic(55), 349.5f, 389, 224.9f, 44, a); art(q, papers.pic(54), 541.5f, 262, 26.2f, 127, a); art(q, papers.pic(53), 541.5f, 135, 26.2f, 127, a);
    const std::string title = page == month ? "Photographs of " + this_month() : "Your Photographs"; p.text(320.5f, 81, title, 0x241E10, .5f); p.text(319.8f, 80, title, 0xAAA07A, .5f); if (!v.empty()) p.text(319.5f, 400, std::to_string(at + 1) + " / " + std::to_string(v.size()), 0x94906E, .5f);
    const float beat = .55f + .45f * float(std::sin(double(SDL_GetTicks()) / 260)); if (at + 1 < int(v.size())) { art(q, papers.pic(38), 576, 262, 21.7f, 22, a); art(q, papers.pic(37), 572.25f, 258, 28.5f, 30, a * beat, true); } if (at > 0) { art(q, papers.pic(38), 41.5f, 262, 21.7f, 22, a, false, .906f, 0); art(q, papers.pic(52), 38, 258, 28.5f, 30, a * beat, true); } header(q, a, "nobk_lit", 10);
}
void entry(gx::DrawQueue& q, int i, int all, bool lit, float a) {   // 0 Collectibles, 1 NOBK.Online
    const auto s = slot(int(last.size()) + i, std::max(8, all)); const int icon = i ? 2 : 7;
    if (lit) { art(q, top.pic(16), s[0] - 6, s[1] - 5, 179.1f, 44, a, true); const Pic& p = top.pic(icon + 8); const float cut = i ? 52.f : 50.f; art(q, p, s[0] - 2.2f, s[1] - 7, cut, 49, a); for (int k = 0; k < 6; ++k) put(q, p.a, p.b, s[0] - 2.2f + cut + float(k) * 3, s[1] - 7, 3, 49, (cut + float(k) * 3) / p.w, 0, (cut + float(k) * 3 + 3) / p.w, 49 / p.h, 1, 1, 1, a * (1 - (float(k) + .5f) / 6), false); put(q, drawn(i ? "nobk_lit" : "collectibles_lit"), {}, s[0] - 2.2f, s[1] - 7, 184, 56, 0, 0, 1, 1, 1, 1, 1, a, false); return; }
    const Pic& p = top.pic(icon); const float y = s[1] - (i ? 0.f : 4.f), h = i ? 40.f : 41.f, cut = 48; art(q, p, s[0], y, cut, h, a); for (int k = 0; k < 6; ++k) put(q, p.a, p.b, s[0] + cut + float(k) * 3, y, 3, h, (cut + float(k) * 3) / p.w, 0, (cut + float(k) * 3 + 3) / p.w, h / p.h, 1, 1, 1, a * (1 - (float(k) + .5f) / 6), false); put(q, drawn(i ? "nobk_idle" : "collectibles_idle"), {}, s[0], s[1], 160, 48, 0, 0, 1, 1, 1, 1, 1, a, false);
}
}
void writing(gx::DrawQueue& q) { enlarge(q, !last.empty()); }
void finish(gx::DrawQueue& q) {
    std::sort(seen.begin(), seen.end(), [](const Entry& a, const Entry& b) { return a.id >> 8 != b.id >> 8 ? a.id >> 8 < b.id >> 8 : a.lit != b.lit ? a.lit : a.alpha > b.alpha; });
    seen.erase(std::unique(seen.begin(), seen.end(), [](const Entry& a, const Entry& b) { return a.id >> 8 == b.id >> 8; }), seen.end());   // while the choice moves on, the old and the new picture of a place are both there
    if (seen.empty()) { if (!last.empty()) { mine = 0; page = going = none; turn = papers_up = 0; change = 1; open_since = 0; named.clear(); } up = false; }
    else {
        if (last.empty()) open_since = double(uc::now_ticks()); const int all = int(seen.size()) + 2; last = seen;
        if (page != none && going == -1) { turn = std::max(0.f, turn - .08f); if (turn <= 0) page = going = none; } else if (page != none) { turn = std::min(1.f, turn + .06f); if (going != none) { change = std::max(0.f, change - .14f); if (change <= 0) page = going, going = none; } else change = std::min(1.f, change + .12f); }
        { const float to = page != none && viewer(going > 0 ? going : page) && going != -1 ? 1.f : 0.f; papers_up += std::clamp(to - papers_up, -.12f, .12f); }
        slide *= .72f; const float a = strength * out(); if (a > 0) { for (int i = 1; i >= 0; --i) entry(q, i, all, mine == i + 1, a); if (mine) below(q, a, mine == 1 ? "See how much of the story you have found." : "The photographs of the month, and yours."); }
        if (page != none && turn > .5f) { const float k = in() * change; if (page == collect) show_collection(q, k); else if (page == ghosts) show_ghosts(q, k); else if (page == awards) show_awards(q, k); else if (page == online) show_online(q, k); else show_photos(q, k); } up = page != none;
    }
    if (title_now) {
        const double t = double(SDL_GetTicks()); if (!title_on) { title_since = t; if (title_fresh) title_mine = true; title_fresh = false; }
        title_word(q, false, title_alpha); if (title_mine) title_word(q, true, title_alpha * float(.78 + .22 * std::sin(t / 330)));
    }
    title_on = title_now; title_now = false; title_alpha = 0;
    last = seen; seen.clear(); strength = 0; if (over) { Pen p{q}; over(p); }
}
namespace {
int sound_wanted = -1; void sound(int n) { sound_wanted = n; }
void enter(int p) { page = p; going = none; change = 1; turn = std::min(turn, .5f); row = 0; at = 0; slide = 0; }
void go(int p) { going = p == none ? -1 : p; }   // the page fades, then the next
}
void input(ppc::Ctx& c, uint32_t& held, float& sx, float& sy) {
    language::step(c); brightness::step(c);
    static uint32_t before = 0, swallowed = 0; static uint64_t next = 0; const uint64_t t = uc::now_ticks(); uint32_t now = held & (kA | kB | kOne | kUp | kDown | kLeft | kRight); if (sy > .6f) now |= kUp; if (sy < -.6f) now |= kDown; if (sx > .6f) now |= kRight; if (sx < -.6f) now |= kLeft;
    uint32_t press = now & ~before; const uint32_t ways = now & (kUp | kDown | kLeft | kRight); if (press) next = t + uc::ms_to_ticks(420); else if (ways && t >= next && page != none) { press = ways; next = t + uc::ms_to_ticks(110); } before = now; swallowed &= now;
    if (to_yours) { static uint64_t since = 0; if (!since) since = t; if (last.empty()) { if (t - since < uc::ms_to_ticks(120)) held |= kMinus; else if (t - since > uc::ms_to_ticks(4000)) to_yours = false, since = 0; } else { to_yours = false; since = 0; mine = 2; enter(yours); } }
    if (title_on) {
        const int cursor = memory[kTitleCursor]; if (double(SDL_GetTicks()) - title_since < 300) { swallowed |= now; goto out; }
        if (title_mine) { if (press & (kLeft | kRight)) { title_mine = false; memory[kTitleCursor] = press & kRight ? 0 : 2; sound(0); } else if (press & kA) { sound(3); title_chosen(); } swallowed |= now; }
        else if ((press & kLeft && cursor == 0) || (press & kRight && cursor == 2)) { title_mine = true; sound(0); swallowed |= now; }
        goto out;
    }
    {
    const bool ready = !last.empty() && open_since && t - uint64_t(open_since) > uc::ms_to_ticks(250); int lit = -1; for (size_t i = 0; i < last.size(); ++i) if (last[i].lit) lit = int(i); const int end = int(last.size()) - 1;
    if (page != none) {
        if (going == none && turn > .35f && change > .5f) {
            const bool ok = press & kA, back = press & (kB | kOne); const int v = (press & kDown ? 1 : 0) - (press & kUp ? 1 : 0), h = (press & kRight ? 1 : 0) - (press & kLeft ? 1 : 0);
            if (back) { sound(1); go(viewer(page) ? online : page == ghosts || page == awards ? collect : none); }
            else if (page == awards) { const int n = int(achievements::rows().size()), by = v ? v : h * 7; if (by && n) { award_at = v ? (award_at + v + n) % n : std::clamp(award_at + by, 0, n - 1); sound(0); } }
            else if (page == ghosts) { const int n = int(ghosts_now().size()), by = v ? v : h * 7; if (by && n) { ghost_at = v ? (ghost_at + v + n) % n : std::clamp(ghost_at + by, 0, n - 1); sound(0); } if (ok) { ghosts_all = !ghosts_all; ghost_at = 0; sound(3); } }
            else if (!viewer(page)) { const int n = page == collect ? 8 : 2; if (v) { row = (row + v + n) % n; sound(0); } if (ok && page == online) { sound(3); going = row ? yours : month; } if (ok && page == collect && row == 6) { sound(3); ghost_at = 0; going = ghosts; } if (ok && page == collect && row == 7) { sound(3); award_at = 0; going = awards; } }
            else { const auto ph = photos_of(page); if (h || v) if (const int to = at + (h ? h : v); to >= 0 && to < int(ph.size())) { at = to; slide = 1; note.clear(); sound(0); }
                if (ok && at < int(ph.size())) { const Photo& f = ph[size_t(at)]; if (page == yours) { if (!f.sent && !album::sending(f.key)) { sound(3); album::send(f.key); } } else if (nobk::online::state() != nobk::online::State::signed_in) { tell("Sign in first (F1, Account)."); sound(3); } else { sound(3); like(f.id, !f.liked); } } }
        }
        swallowed = now; held = 0; sx = sy = 0;
    } else if (ready && mine) {
        if (press & kDown) { if (mine == 1) { mine = 2; sound(0); } else { mine = 0; if (lit == end) { swallowed &= ~kDown; held |= kDown; sx = 0; before = now; goto out; } sound(0); } }
        else if (press & kUp) { if (mine == 2) { mine = 1; sound(0); } else { mine = 0; if (lit == 0 && end > 0) { swallowed &= ~kUp; held |= kUp; goto out; } sound(0); } }
        else if (press & kA) { sound(3); enter(mine == 1 ? collect : online); }
        if (now & (kB | kOne) && !(swallowed & (kB | kOne))) goto out;   // closing is the game's own
        swallowed |= now & ~(kB | kOne); held &= ~(kA | kUp | kDown | kLeft | kRight); sy = sx = 0;
    } else if (ready && lit >= 0) {
        if (press & kDown && lit == end) { mine = 1; sound(0); swallowed |= kDown; } else if (press & kUp && lit == 0) { mine = 2; sound(0); swallowed |= kUp; }
    }
    }
out:
    if (swallowed) { held &= ~swallowed; if (swallowed & (kUp | kDown)) sy = 0; if (swallowed & (kLeft | kRight)) sx = 0; }
    if (sound_wanted >= 0) { const int n = sound_wanted; sound_wanted = -1; ppc::Ctx saved = c; c.r[1] = (c.r[1] - 0x200) & ~31u; uc::call_guest(c, 0x8016D12C, {uint32_t(n), 1, 0, 0, 0, 0x3200, 0x1000, 1}); c = saved; }
}
void ghosts_send() {   // for the Ghost List on the site: the numbers the player has photographed; names and places only when the server says it has none yet and this is an admin's account
    static std::atomic<bool> busy{false}, need{false}; static std::atomic<int> sent{-1}; static Uint64 again = 0;
    if (busy || SDL_GetTicks() < again || nobk::online::state() != nobk::online::State::signed_in) return;
    std::set<int> numbers; std::string list, got; int taken = 0; const auto at = std::to_string(std::time(nullptr));
    for (const auto& g : ghost_book()) { const uint8_t* m = memory + 0x5E4950 + g.id * 8; if (m[1] == 0xFF) continue; const int n = m[1] + 1; if (!numbers.insert(n).second) return;   // no game is loaded yet
        const auto word = [](const std::string& w) { std::string o; for (char c : w) { if (c == '"' || c == '\\') o += '\\'; o += c; } return "\"" + o + "\""; };
        list += (list.empty() ? "[" : ", [") + std::to_string(n) + ", " + word(g.name) + ", " + word(g.place) + "]"; if (m[0]) { ++taken; got += (got.empty() ? "[" : ", [") + std::to_string(n) + ", " + at + "]"; } }
    if (numbers.size() != 190 || (sent == taken && !need)) return;
    busy = true; again = SDL_GetTicks() + 10000;
    std::thread([body = need ? "{\"list\": [" + list + "]}" : "{\"got\": [" + got + "]}", names = need.load(), taken] {
        std::string a; const int s = nobk::online::post("/api/zero2/v1/ghosts", body, "application/json", &a); std::fprintf(stderr, "[ghosts] %s sent, %d\n", names ? "names" : std::to_string(taken).c_str(), s);
        if (s == 200) { if (names) need = false; else { sent = taken; need = a.find("\"need\":true") != std::string::npos; } } busy = false; }).detach();
}
void text_size(float times) { bigger = std::clamp(times, 1.f, 1.5f); }
void start(const fs::path& disc, const fs::path& data, uint8_t* guest) { files = disc / "files" / "data"; own = data; memory = guest; }
}
