#include "first.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#include "nobk/account.hpp"
#include "nobk/settings.hpp"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "imstb_truetype.h"
#include "nobk/stb_image.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fs = std::filesystem;
namespace pz2::first {
namespace {
std::vector<uint8_t> slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
fs::path from_utf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string utf(const fs::path& p) { const auto s = p.u8string(); return {s.begin(), s.end()}; }
std::vector<int> letters_of(const std::string& s) { std::vector<int> o; for (size_t i = 0; i < s.size();) { const uint8_t c = uint8_t(s[i]); const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; int cp = n == 1 ? c : c & (0xFF >> (n + 1)); for (int j = 1; j < n && i + j < s.size(); ++j) cp = cp << 6 | (s[i + j] & 0x3F); i += n; o.push_back(cp); } return o; }
void cut_last(std::string& s) { if (s.empty()) return; s.pop_back(); while (!s.empty() && (uint8_t(s.back()) & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && uint8_t(s.back()) >= 0xC0) s.pop_back(); }
// a .brstm (DSP-ADPCM) as it is on the disc -> samples; empty when it is anything else
std::vector<int16_t> brstm(const fs::path& p, int& channels, int& rate) {
    const auto d = slurp(p); const auto u16 = [&](size_t o) { return o + 2 <= d.size() ? uint32_t(d[o]) << 8 | d[o + 1] : 0u; }; const auto u32 = [&](size_t o) { return u16(o) << 16 | u16(o + 2); };
    if (d.size() < 0x100 || std::memcmp(d.data(), "RSTM", 4)) return {}; const size_t b = u32(0x10) + 8, i = b + u32(b + 4), t = b + u32(b + 20); if (i + 52 > d.size() || d[i] != 2) return {};
    channels = d[i + 2]; rate = int(u16(i + 4)); const uint32_t total = u32(i + 12), data = u32(i + 16), blocks = u32(i + 20), size = u32(i + 24), each = u32(i + 28), last = u32(i + 40); if (channels < 1 || channels > 2 || !rate || total > 40000000 || !each) return {};
    std::vector<int16_t> out(size_t(total) * channels);
    for (int c = 0; c < channels; ++c) {
        const size_t info = b + u32(t + 4 + c * 8 + 4), co = b + u32(info + 4); int k[16]; for (int n = 0; n < 16; ++n) k[n] = int16_t(u16(co + n * 2)); int h1 = int16_t(u16(co + 36)), h2 = int16_t(u16(co + 38)); size_t at = 0;
        for (uint32_t n = 0; n < blocks; ++n) {
            const bool end = n + 1 == blocks; const size_t from = data + size_t(n) * size * channels + c * (end ? last : size); const uint32_t many = std::min<uint32_t>(each, total - uint32_t(at));
            for (uint32_t s = 0; s < many; ++s) { const size_t f = from + s / 14 * 8; if (f + 8 > d.size()) return {}; const int head = d[f], sc = head & 15, pr = head >> 4 & 7, by = d[f + 1 + s % 14 / 2]; int v = s & 1 ? by & 15 : by >> 4; if (v > 7) v -= 16;
                const int x = std::clamp(((v << sc << 11) + 1024 + k[pr * 2] * h1 + k[pr * 2 + 1] * h2) >> 11, -32768, 32767); h2 = h1; h1 = x; out[(at + s) * channels + c] = int16_t(x); }
            at += many;
        }
    }
    return out;
}
SDL_Vertex corner(float x, float y, Colour c, float a = 1) { SDL_Vertex v{}; v.position = {x, y}; v.color = {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f * a}; return v; }
void fade(SDL_Renderer* r, float x0, float y0, float x1, float y1, Colour a, Colour b, Colour c, Colour d) { const SDL_Vertex v[4] = {corner(x0, y0, a), corner(x1, y0, b), corner(x1, y1, c), corner(x0, y1, d)}; const int n[6] = {0, 1, 2, 0, 2, 3}; SDL_RenderGeometry(r, nullptr, v, 4, n, 6); }
void arc(SDL_Renderer* r, float cx, float cy, float in, float out, float part, Colour c, float soft) {   // a ring from the top, clockwise; soft edges
    const int n = std::max(2, int(220 * part)); std::vector<SDL_Vertex> v; std::vector<int> i; const float rad[4] = {in - soft, in, out, out + soft};
    for (int k = 0; k <= n; ++k) { const float a = float(k) / n * part * 6.2831853f - 1.5707963f, x = std::cos(a), y = std::sin(a); for (int q = 0; q < 4; ++q) v.push_back(corner(cx + x * rad[q], cy + y * rad[q], c, q == 0 || q == 3 ? 0.f : 1.f)); if (k) for (int q = 0; q < 3; ++q) { const int o = (k - 1) * 4 + q; for (int e : {o, o + 1, o + 5, o, o + 5, o + 4}) i.push_back(e); } }
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), i.data(), int(i.size()));
}
}
struct Window::Letters { std::vector<uint8_t> file; stbtt_fontinfo info{}; bool ok = false; };
struct Window::Song { std::atomic<bool> ready{false}, stop{false}; std::vector<int16_t> pcm; int channels = 2, rate = 32000; size_t at = 0; std::thread t; uint64_t from = 0; ~Song() { stop = true; if (t.joinable()) t.join(); } };

bool Window::open(const fs::path& home) {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return false;
    SDL_Rect area{0, 0, 1920, 1080}; SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area); const int tall = std::clamp(int(area.h * .74f), 540, 1080), broad = std::min(tall * 16 / 9, area.w);
    if (!SDL_CreateWindowAndRenderer("Project Zero 2 - PC Edition", broad, broad * 9 / 16, SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE, &window, &r)) return false;
    SDL_SetWindowMinimumSize(window, 960, 540); SDL_SetRenderVSync(r, 1); SDL_SetRenderLogicalPresentation(r, 1920, 1080, SDL_LOGICAL_PRESENTATION_LETTERBOX); SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    font = std::make_shared<Letters>(); font->file = slurp(home / "data/menu/Fondamento-Regular.ttf"); font->ok = font->file.size() > 1000 && stbtt_InitFont(&font->info, font->file.data(), 0); art = utf(home / "data/first") + "/"; opened = SDL_GetTicks(); return true;
}
void Window::close() {
    if (sound) SDL_DestroyAudioStream(sound); sound = nullptr; song.reset(); for (auto& d : drawn) SDL_DestroyTexture(d.t); drawn.clear(); for (auto& [k, p] : pics) if (p.t) SDL_DestroyTexture(p.t); pics.clear();
    if (pad) SDL_CloseGamepad(pad); pad = nullptr; if (r) SDL_DestroyRenderer(r); if (window) SDL_DestroyWindow(window); r = nullptr; window = nullptr;
}
void Window::music(const fs::path& game) {
    if (song || quiet) return; song = std::make_shared<Song>(); Song* s = song.get(); s->t = std::thread([s, game] { auto v = brstm(game / "files/data/ffx2bin/adpcm/BGM000_TITLE.brstm", s->channels, s->rate); if (!v.empty()) { s->pcm = std::move(v); s->ready = true; } });
}
const Window::Pic& Window::pic(const std::string& path) {
    const auto [at, fresh] = pics.try_emplace(path); if (!fresh) return at->second; const auto f = slurp(from_utf(path)); int w = 0, h = 0, n = 0; if (f.empty()) return at->second;
    if (uint8_t* p = stbi_load_from_memory(f.data(), int(f.size()), &w, &h, &n, 4)) { if (SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, p, w * 4)) { at->second = {SDL_CreateTextureFromSurface(r, s), float(w), float(h)}; SDL_SetTextureScaleMode(at->second.t, SDL_SCALEMODE_LINEAR); SDL_DestroySurface(s); } stbi_image_free(p); }
    return at->second;
}
bool Window::picture(const std::string& path, float x, float y, float w, float h, uint8_t alpha) { const Pic& p = pic(path); if (!p.t) return false; SDL_SetTextureAlphaMod(p.t, alpha); const SDL_FRect to{x, y, w, h}; SDL_RenderTexture(r, p.t, nullptr, &to); return true; }
const Window::Drawn& Window::make(const std::string& s, int px) {
    for (const auto& d : drawn) if (d.px == px && d.s == s) return d;
    if (drawn.size() > 160) { for (auto& d : drawn) SDL_DestroyTexture(d.t); drawn.clear(); }
    const stbtt_fontinfo* f = &font->info; const float k = stbtt_ScaleForPixelHeight(f, px * density); int asc, desc, gap; stbtt_GetFontVMetrics(f, &asc, &desc, &gap); const auto cps = letters_of(s); float at = 2; for (int c : cps) { int a, l; stbtt_GetCodepointHMetrics(f, c, &a, &l); at += a * k; }
    const int w = std::max(1, int(at) + 4), h = int((asc - desc) * k) + 4; SDL_Surface* o = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32); std::memset(o->pixels, 0, size_t(o->pitch) * h); at = 2;
    for (int c : cps) {
        int a, l, x0, y0, x1, y1; stbtt_GetCodepointHMetrics(f, c, &a, &l); const float fx = at - std::floor(at); stbtt_GetCodepointBitmapBoxSubpixel(f, c, k, k, fx, 0, &x0, &y0, &x1, &y1);
        if (x1 > x0 && y1 > y0) { std::vector<uint8_t> g(size_t(x1 - x0) * (y1 - y0)); stbtt_MakeCodepointBitmapSubpixel(f, g.data(), x1 - x0, y1 - y0, x1 - x0, k, k, fx, 0, c);
            for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const int X = int(at) + x, Y = int(asc * k) + y + 1; if (X < 0 || Y < 0 || X >= w || Y >= h) continue; uint8_t* p = static_cast<uint8_t*>(o->pixels) + Y * o->pitch + X * 4; const uint8_t v = std::max(p[3], g[size_t(y - y0) * (x1 - x0) + x - x0]); p[0] = p[1] = p[2] = 255; p[3] = v; } }
        at += a * k;
    }
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, o); SDL_DestroySurface(o); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); drawn.push_back({s, px, t, w / density, h / density}); return drawn.back();
}
float Window::wide(const std::string& s, int px) { if (!font->ok) return s.size() * 8.f; const float k = stbtt_ScaleForPixelHeight(&font->info, float(px)); float w = 0; for (int c : letters_of(s)) { int a, l; stbtt_GetCodepointHMetrics(&font->info, c, &a, &l); w += a * k; } return w; }
float Window::text(const std::string& s, float x, float y, int px, Colour c, float align) {
    if (s.empty()) return 0; if (!font->ok) { SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a); SDL_RenderDebugText(r, x - align * s.size() * 8, y + px / 3.f, s.c_str()); return s.size() * 8.f; }
    const Drawn& d = make(s, px); SDL_FRect to{x - d.w * align + 1.5f, y + 2, d.w, d.h}; SDL_SetTextureColorMod(d.t, 0, 0, 0); SDL_SetTextureAlphaMod(d.t, uint8_t(c.a * .8f)); SDL_RenderTexture(r, d.t, nullptr, &to); to.x -= 1.5f; to.y -= 2; SDL_SetTextureColorMod(d.t, c.r, c.g, c.b); SDL_SetTextureAlphaMod(d.t, c.a); SDL_RenderTexture(r, d.t, nullptr, &to); return d.w;
}
float Window::lines(const std::string& s, float x, float y, int px, Colour c, float most, float align) {
    float down = 0; std::string line; const auto out = [&] { if (!line.empty()) text(line, x, y + down, px, c, align); down += px * 1.2f; line.clear(); };
    for (size_t i = 0; i < s.size();) { size_t e = s.find(' ', i); if (e == std::string::npos) e = s.size(); const std::string word = s.substr(i, e - i); if (!line.empty() && wide(line + " " + word, px) > most) out(); line += (line.empty() ? "" : " ") + word; i = e + 1; } if (!line.empty()) out(); return down;
}
std::string Window::fit(std::string s, int px, float most) { if (wide(s, px) <= most) return s; const size_t dot = s.rfind('.'); const std::string end = "... " + (dot == std::string::npos || s.size() - dot > 6 ? "" : s.substr(dot)); while (s.size() > 4 && wide(s + end, px) > most) cut_last(s); return s + end; }
void Window::box(float x, float y, float w, float h, Colour c, bool full) { SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a); const SDL_FRect f{x, y, w, h}; if (full) { SDL_RenderFillRect(r, &f); return; } for (const SDL_FRect& e : {SDL_FRect{x, y, w, 2}, SDL_FRect{x, y + h - 2, w, 2}, SDL_FRect{x, y, 2, h}, SDL_FRect{x + w - 2, y, 2, h}}) SDL_RenderFillRect(r, &e); }
void Window::band(float x, float y, float w, float h, bool centred) {
    const float b = .82f + .12f * std::sin(SDL_GetTicks() / 420.f); const Colour on{uint8_t(150 * b), uint8_t(30 * b), uint8_t(22 * b), 225}, off{uint8_t(150 * b), uint8_t(30 * b), uint8_t(22 * b), 0}; const float in = w * (centred ? .28f : .1f);
    fade(r, x, y, x + in, y + h, off, on, on, off); fade(r, x + in, y, x + w - in, y + h, on, on, on, on); fade(r, x + w - in, y, x + w, y + h, on, off, off, on);
}
void Window::arrow(float x, float y, int to) { const SDL_Vertex v[3] = {corner(x + 8 * to, y, kGold), corner(x - 5 * to, y - 11, kGold), corner(x - 5 * to, y + 11, kGold)}; SDL_RenderGeometry(r, nullptr, v, 3, nullptr, 0); }
void Window::note(const SDL_Event& e) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which); else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) hands = 0;
    else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { const auto t = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_UNKNOWN; hands = t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5 ? 2 : 1; }
}
void Window::flash() { flashed = SDL_GetTicks(); }
void Window::begin(float twins, float ring, float gauge, const std::string& plate) {
    int pw = 1920, ph = 1080; SDL_GetWindowSizeInPixels(window, &pw, &ph); const float now = std::clamp(std::min(pw / 1920.f, ph / 1080.f), .4f, 3.f); if (std::fabs(now - density) > .01f) { density = now; for (auto& d : drawn) SDL_DestroyTexture(d.t); drawn.clear(); }
    if (song && song->ready) {   // the stream is fed from here, a second ahead
        if (!sound) { const SDL_AudioSpec spec{SDL_AUDIO_S16, song->channels, song->rate}; if (SDL_InitSubSystem(SDL_INIT_AUDIO)) sound = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr); if (sound) { SDL_SetAudioStreamGain(sound, 0); SDL_ResumeAudioStreamDevice(sound); song->from = SDL_GetTicks(); } else song->ready = false; }
        if (sound) { SDL_SetAudioStreamGain(sound, .55f * std::min(1.f, (SDL_GetTicks() - song->from) / 2500.f)); const size_t bytes = size_t(song->rate) * song->channels * 2; while (size_t(SDL_GetAudioStreamQueued(sound)) < bytes) { const size_t many = std::min(size_t(song->rate / 8) * song->channels, song->pcm.size() - song->at); SDL_PutAudioStreamData(sound, song->pcm.data() + song->at, int(many * 2)); song->at = (song->at + many) % song->pcm.size(); } }
    }
    const float t = (SDL_GetTicks() - opened) / 1000.f; SDL_SetRenderDrawColor(r, 5, 4, 5, 255); SDL_RenderClear(r);
    if (!picture(art + "frame.jpg", 0, 0, 1920, 1080)) { box(18, 18, 1884, 1044, {120, 84, 48, 130}, false); box(kGlassX - 8, kGlassY - 8, kGlassW + 16, kGlassH + 16, {120, 84, 48, 170}, false); }
    if (const Pic& p = pic(art + "twins.jpg"); p.t && twins > 0) { const float zoom = 1.04f + .025f * std::sin(t * .11f), w = 1024 / zoom, h = w * kGlassH / kGlassW; const SDL_FRect from{(1024 - w) * (.5f + .3f * std::sin(t * .07f)), (1024 - h) * (.16f + .05f * std::sin(t * .09f)), w, h}, to{kGlassX, kGlassY, kGlassW, kGlassH}; const uint8_t c = uint8_t(255 * twins); SDL_SetTextureColorMod(p.t, c, c, c); SDL_SetTextureAlphaMod(p.t, 255); SDL_RenderTexture(r, p.t, &from, &to); }
    gauge_now += (std::clamp(gauge, 0.f, 1.f) - gauge_now) * .12f; if (gauge_now > .004f) { const float h = 314 * gauge_now, y = 844 - h; const Colour a{128, 26, 18}, b{255, 116, 84}; fade(r, 1524, y, 1534, 844, a, b, b, a); fade(r, 1534, y, 1544, 844, b, a, a, b); }
    if (ring >= 0) {
        const float cx = 958, cy = 520; const Colour line{116, 80, 46}; arc(r, cx, cy, 235, 237, 1, line, 1.2f); arc(r, cx, cy, 211, 212, 1, line, 1.2f); ring_now += (ring - ring_now) * .1f; if (ring < ring_now - .2f) ring_now = ring;
        if (ring_now > .003f) { const float b = .5f + .5f * std::sin(t * 3.4f); arc(r, cx, cy, 214, 234, ring_now, {216, 64, 44, uint8_t(60 + 40 * b)}, 16); arc(r, cx, cy, 214.5f, 233.5f, ring_now, {222, 72, 50}, 1.5f); arc(r, cx, cy, 222, 226, ring_now, {255, 150, 108, 150}, 4); }
        for (int i = 0; i < 12; ++i) { const float a = i * .5235988f - 1.5707963f; const Colour c = i / 12.f < ring_now ? Colour{255, 215, 154} : line; const float x = std::cos(a), y = std::sin(a), nx = -y * 1.6f, ny = x * 1.6f; const SDL_Vertex v[4] = {corner(cx + x * 208 + nx, cy + y * 208 + ny, c), corner(cx + x * 240 + nx, cy + y * 240 + ny, c), corner(cx + x * 240 - nx, cy + y * 240 - ny, c), corner(cx + x * 208 - nx, cy + y * 208 - ny, c)}; const int n[6] = {0, 1, 2, 0, 2, 3}; SDL_RenderGeometry(r, nullptr, v, 4, n, 6); }
    } else ring_now = 0;
    if (const Pic& p = pic(art + "logo.png"); p.t) picture(art + "logo.png", 44, 34, 360, 360 * p.h / p.w); else text("Project Zero 2", 224, 60, 54, kText, .5f); text("PC Edition", 224, 196, 30, kGold, .5f); text(plate, 1339, 938, 30, {214, 192, 122}, .5f);
}
void Window::end() {
    const float t = (SDL_GetTicks() - opened) / 1000.f; struct Fly { int p; float x, y, w, s, a; }; static constexpr Fly flies[] = {{0, 1700, 215, 118, .31f, .92f}, {1, 1790, 800, 98, .23f, .86f}, {2, 160, 860, 78, .27f, .82f}, {3, 270, 650, 86, .19f, .5f}, {1, 1668, 520, 54, .37f, .45f}, {2, 96, 470, 46, .41f, .4f}};   // they stay beside the glass
    for (const Fly& f : flies) { const Pic& p = pic(art + "butterfly" + std::to_string(f.p) + ".png"); if (!p.t) break; const float q = t * f.s * 6.28f * .35f + f.x, beat = .72f + .28f * std::fabs(std::sin(t * (2.2f + f.s * 3) + f.y)); const SDL_FRect to{f.x - f.w / 2 * beat + 26 * std::sin(q), f.y - f.w / 2 + 20 * std::sin(q * 1.7f), f.w * beat, f.w * p.h / p.w}; SDL_SetTextureAlphaModFloat(p.t, f.a * (.85f + .15f * std::sin(q * 2.3f)) * std::min(1.f, t / 1.2f)); SDL_RenderTextureRotated(r, p.t, nullptr, &to, 9 * std::sin(q * .8f), nullptr, SDL_FLIP_NONE); }
    if (t < .5f) box(0, 0, 1920, 1080, {0, 0, 0, uint8_t(255 * (1 - t / .5f))}); if (flashed) { const float a = (SDL_GetTicks() - flashed) / 1000.f; if (a < .6f) box(0, 0, 1920, 1080, {255, 250, 244, uint8_t(255 * std::min(1.f, 1.15f * (1 - a / .6f)))}); }
    if (!kept_in.empty() && SDL_GetTicks() - kept > 1000) { kept = SDL_GetTicks(); if (SDL_Surface* s = SDL_RenderReadPixels(r, nullptr)) { char n[32]; std::snprintf(n, sizeof n, "first_%03d.bmp", kept_n++); std::error_code ec; fs::create_directories(kept_in, ec); SDL_SaveBMP(s, utf(kept_in / n).c_str()); SDL_DestroySurface(s); } }
    SDL_RenderPresent(r); SDL_Delay(2);
}
void Window::keep(const fs::path& folder) { kept_in = folder; }

bool setup(Window& w, const std::function<void()>& start_online, const fs::path& shots, const std::string& press) {
    namespace set = nobk::settings; namespace net = nobk::online; int page = 0, focus = 0, top = 0; std::string user, word; bool asked = false, empty = false, done = false; uint64_t turned = SDL_GetTicks(), out_at = 0; static const char* kSteps[] = {"Language & picture", "Controls", "NOBK.Online"}; size_t script = 0; uint64_t script_at = SDL_GetTicks();
    const auto list = [&] { std::vector<set::Entry> o; for (auto& e : set::entries()) if (page == 0 ? e.tab != 1 : e.tab == 1) o.push_back(std::move(e)); if (page == 0) std::stable_sort(o.begin(), o.end(), [](const set::Entry& a, const set::Entry& b) { const auto n = [](const set::Entry& e) { return e.name == "language" ? 0 : e.name == "screen" || e.name == "window" ? 1 : e.name == "resolution" ? 2 : e.name == "rate" ? 3 : e.name == "brightness" ? 4 : 5; }; return n(a) < n(b); }); return o; };
    const auto go = [&](int to) { page = to; focus = top = 0; turned = SDL_GetTicks(); if (page == 2) { start_online(); SDL_StartTextInput(w.window); } else SDL_StopTextInput(w.window); };
    const auto play = [&] { if (!out_at) { out_at = SDL_GetTicks(); w.flash(); SDL_StopTextInput(w.window); } };
    while (!done) {
        auto rows = page < 2 ? list() : std::vector<set::Entry>{}; const bool in = page == 2 && net::state() == net::State::signed_in, busy = page == 2 && net::state() == net::State::working; const int fields = page == 2 ? (in ? 0 : 2) : 0;
        const int count = page < 2 ? int(rows.size()) : fields; const int buttons = page < 2 || in ? 2 : 3;   // back/skip, next/play; the sign-in between them
        const auto sign = [&] { if (busy) return; empty = user.empty() || word.empty(); if (empty) { focus = user.empty() ? 0 : 1; return; } asked = true; net::sign_in(user, word); word.clear(); };
        const auto button = [&](int b) { if (page < 2) { if (b == 0) play(); else go(page + 1); } else if (in) { if (b == 0) go(1); else play(); } else if (b == 0) go(1); else if (b == 1) sign(); else play(); };
        const auto change = [&](int dir) { if (page < 2 && focus < count) set::step(rows[size_t(focus)].name, dir); };
        const auto where = [&](int b) { return page < 2 || in ? SDL_FRect{b ? 1020.f : 470.f, 816, b ? 430.f : 430.f, 56} : SDL_FRect{470.f + b * 332.f, 816, 316, 56}; }; const auto row_y = [&](int i) { return page < 2 ? 276.f + (i - top) * 68 : 420.f + i * 112; };
        SDL_Event e; bool fresh = false; while (!fresh && SDL_PollEvent(&e)) {
            w.note(e); SDL_ConvertEventToRenderCoordinates(w.r, &e); if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) { std::fill(word.begin(), word.end(), 0); return false; } if (out_at) continue;
            if (e.type == SDL_EVENT_TEXT_INPUT && fields && focus < 2) { std::string& s = focus ? word : user; if (s.size() < 60) s += e.text.text; }
            else if (e.type == SDL_EVENT_MOUSE_WHEEL && page < 2) focus = std::clamp(focus - (e.wheel.y > 0 ? 1 : -1), 0, count - 1);
            else if (e.type == SDL_EVENT_MOUSE_MOTION || (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT)) {
                const bool click = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN; const float x = click ? e.button.x : e.motion.x, y = click ? e.button.y : e.motion.y;
                for (int b = 0; b < buttons; ++b) { const SDL_FRect f = where(b); if (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h) { focus = count + b; if (click) { button(b); fresh = true; } } }
                if (!fresh) for (int i = page < 2 ? top : 0; i < (page < 2 ? std::min(count, top + 5) : count); ++i) { const float h = page < 2 ? 68 : 60, wide = page < 2 ? 566 : 700, left = page < 2 ? 464 : 608; if (x >= left && x < left + wide && y >= row_y(i) && y < row_y(i) + h) { focus = i; if (click && page < 2) { const float value = w.wide(rows[size_t(i)].value, 34); change(x < left + wide - 28 - 40 - value * .5f && x > left + wide - 28 - 90 - value ? -1 : 1); fresh = true; } } }
            } else {
                const auto k = e.type == SDL_EVENT_KEY_DOWN ? e.key.scancode : SDL_SCANCODE_UNKNOWN; const int g = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? e.gbutton.button : -1; const bool typing = fields > 0;
                if (k == SDL_SCANCODE_DOWN || (!typing && k == SDL_SCANCODE_S) || (typing && k == SDL_SCANCODE_TAB) || g == SDL_GAMEPAD_BUTTON_DPAD_DOWN) { if (focus < count) ++focus; if (focus == count && count) focus = count + buttons - (page == 2 && !in ? 2 : 1); }
                else if (k == SDL_SCANCODE_UP || (!typing && k == SDL_SCANCODE_W) || g == SDL_GAMEPAD_BUTTON_DPAD_UP) { if (focus >= count && count) focus = count - 1; else if (focus > 0) --focus; }
                else if (k == SDL_SCANCODE_LEFT || (!typing && k == SDL_SCANCODE_A) || g == SDL_GAMEPAD_BUTTON_DPAD_LEFT) { if (focus < count) change(-1); else if (focus > count) --focus; }
                else if (k == SDL_SCANCODE_RIGHT || (!typing && k == SDL_SCANCODE_D) || g == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) { if (focus < count) change(1); else if (focus < count + buttons - 1) ++focus; }
                else if ((k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER || (!typing && (k == SDL_SCANCODE_E || k == SDL_SCANCODE_SPACE)) || g == SDL_GAMEPAD_BUTTON_SOUTH) && !e.key.repeat) { if (page == 2 && focus < count) { if (focus == 0) focus = 1; else sign(); } else button(focus < count ? buttons - 1 : focus - count); fresh = true; }
                else if (k == SDL_SCANCODE_BACKSPACE && typing && focus < 2) cut_last(focus ? word : user);
                else if (k == SDL_SCANCODE_ESCAPE || g == SDL_GAMEPAD_BUTTON_EAST) { if (page) { go(page - 1); fresh = true; } }
                else if (g == SDL_GAMEPAD_BUTTON_START) { play(); fresh = true; }
            }
        }
        if (!press.empty() && script < press.size() && SDL_GetTicks() - script_at > 700) { script_at = SDL_GetTicks(); SDL_Event x{}; x.type = SDL_EVENT_KEY_DOWN; const char c = press[script++]; x.key.scancode = c == 'd' ? SDL_SCANCODE_DOWN : c == 'u' ? SDL_SCANCODE_UP : c == 'l' ? SDL_SCANCODE_LEFT : c == 'r' ? SDL_SCANCODE_RIGHT : c == 'b' ? SDL_SCANCODE_ESCAPE : c == 'n' ? SDL_SCANCODE_RETURN : SDL_SCANCODE_UNKNOWN; if (c == 't') { x.type = SDL_EVENT_TEXT_INPUT; x.text.text = "test"; } SDL_PushEvent(&x); }   // tests
        if (fresh) continue; focus = std::clamp(focus, 0, std::max(0, count + buttons - 1)); if (page < 2 && focus < count) top = std::clamp(top, focus - 4, focus); top = std::clamp(top, 0, std::max(0, count - 5));
        // ---- the page
        w.begin(page < 2 ? .15f : .2f, -1, (page + 1) / 3.f, std::to_string(page + 1) + " of 3"); const float a = std::min(1.f, (SDL_GetTicks() - turned) / 260.f); const auto dim = [&](Colour c) { c.a = uint8_t(c.a * a); return c; };
        { float x = 486; for (int i = 0; i < 3; ++i) x += w.text(std::to_string(i + 1) + "  " + kSteps[i], x, 216, 28, i == page ? Colour{246, 214, 160} : Colour{132, 116, 100}) + 34; }
        if (page < 2) {
            for (int i = top; i < std::min(count, top + 5); ++i) { const auto& q = rows[size_t(i)]; const float y = row_y(i); const bool on = i == focus; if (on) w.band(464, y, 566, 64, false); w.text(q.label, 492, y + 10, 36, dim(on ? kLit : Colour{190, 173, 150})); if (on) { const float v = w.wide(q.value, 34); w.arrow(1002 - v - 56, y + 32, -1); w.text(q.value, 1002 - 32 - v, y + 11, 34, kLit); w.arrow(1000, y + 32, 1); } else w.text(q.value, 1002, y + 11, 34, dim({190, 173, 150}), 1); }
            { std::string s; if (top) s = std::to_string(top) + " more above"; if (count > top + 5) s += (s.empty() ? "" : "     ") + std::to_string(count - top - 5) + " more below"; w.text(s, 747, 620, 23, {132, 116, 100}, .5f); }
            if (focus < count) { const auto& q = rows[size_t(focus)]; w.lines(q.hint, 492, 662, 26, dim(kDim), 530); const int n = int(q.images.size());
                const auto show = [&](int k, float x, float y, float iw, bool now, bool named) { const float ih = iw * 9 / 16; w.box(x - 3, y - 3, iw + 6, ih + 6, now ? Colour{232, 164, 92} : Colour{96, 70, 44}); w.picture(q.images[size_t(k)], x, y, iw, ih); if (named) { w.box(x, y + ih - 40, iw, 40, {0, 0, 0, 130}); w.text(q.labels[size_t(k)], x + 14, y + ih - 38, 28, now ? kLit : kDim); } };
                if (n > 0 && n <= 2) for (int i = 0; i < n; ++i) show(i, 1050, 284 + i * 238.f, 394, i == q.now, true);   // both, one under the other
                else if (n) { show(q.now, 1050, 284, 394, true, true); const float iw = (394.f - (n - 1) * 8) / n; for (int i = 0; i < n; ++i) show(i, 1050 + i * (iw + 8), 526, iw, i == q.now, false); } }
        } else {
            w.text("Your spirit photographs, under your own name", 958, 288, 40, dim(kText), .5f); w.text("Optional. The game itself needs no account.", 958, 340, 27, dim(kDim), .5f);
            if (in) { w.text("Signed in as", 958, 450, 32, dim(kDim), .5f); w.text(net::session().name, 958, 492, 60, dim(kGold), .5f); }
            else { for (int i = 0; i < 2; ++i) { const float y = row_y(i); w.text(i ? "Password" : "User name", 608, y - 36, 26, dim(kDim)); w.box(608, y, 700, 60, {0, 0, 0, 150}); w.box(608, y, 700, 60, focus == i ? Colour{232, 164, 92} : Colour{110, 80, 50}, false); std::string s = i ? std::string() : user; if (i) for (size_t n = 0; n < letters_of(word).size(); ++n) s += "*"; const float x = 626 + w.text(w.fit(s, 34, 650), 626, y + 9, 34, kText); if (focus == i && SDL_GetTicks() / 500 % 2) w.box(x + 2, y + 12, 3, 36, kGold); }
                const bool bad = asked && net::state() == net::State::failed; w.lines(busy ? "Signing in ..." : bad ? net::error() : empty ? "Type your user name and your password first." : "No account yet? Make one at nobkonline.com and sign in later with F1.", 958, 640, 27, bad ? kRed : kDim, 860, .5f); }
        }
        for (int b = 0; b < buttons; ++b) { const SDL_FRect f = where(b); const bool on = focus == count + b, main = b == buttons - 1; if (on) w.band(f.x, f.y, f.w, f.h, true); const std::string s = page < 2 ? (b ? std::string("Next: ") + kSteps[page + 1] : "Skip and play") : b == buttons - 1 ? (in ? "Play" : "Play without account") : b == 0 ? "Back" : "Sign in"; w.text(s, f.x + f.w / 2, f.y + 8, 32, on ? kLit : main ? kGold : kDim, .5f); }
        const bool ps = w.hands == 2; const std::string yes = w.hands == 0 ? "Enter" : ps ? "Cross" : "A", no = w.hands == 0 ? "Esc" : ps ? "Circle" : "B"; w.text(page < 2 ? yes + "  next" : page == 2 && !in ? no + "  back" : yes + "  play", 576, 940, 26, kDim, .5f);
        if (out_at) { const float q = (SDL_GetTicks() - out_at) / 1000.f; if (q > .15f) w.box(0, 0, 1920, 1080, {0, 0, 0, uint8_t(255 * std::min(1.f, (q - .15f) / .5f))}); if (q > .75f) done = true; } w.keep(shots); w.end();
    }
    std::fill(word.begin(), word.end(), 0); set::set("language", set::get("language")); return true;   // the settings file is there from now on: these pages come once
}
}
