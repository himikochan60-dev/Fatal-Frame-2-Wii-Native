#include "words.h"
#include "keys.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "gx_textures.h"
#include "texture_replacement.h"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "imstb_truetype.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace pz2 {
namespace {
std::atomic<int> hands{0};
// ---- names of the keys
std::string spoken(const std::string& n) {   // with the names of the player's own keys
    const int h = hands; const bool ps = h == 2; const auto one = [&](int key, int button) { return h ? keys::pad_name(keys::real_pad(button), ps) : keys::name(key, true); }; const auto key = [](int k) { return keys::name(k, true); };
    const auto pressed = [&](int button) { const int b = keys::real_pad(button); return b == SDL_GAMEPAD_BUTTON_RIGHT_STICK ? std::string("Press in the right stick") : b == SDL_GAMEPAD_BUTTON_LEFT_STICK ? std::string("Press in the left stick") : "Press " + keys::pad_name(b, ps); };
    if (n == "act") return one(SDL_SCANCODE_E, SDL_GAMEPAD_BUTTON_SOUTH); if (n == "run" || n == "lock") return one(SDL_SCANCODE_LSHIFT, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER); if (n == "lens") return one(SDL_SCANCODE_Q, SDL_GAMEPAD_BUTTON_WEST); if (n == "menu") return one(SDL_SCANCODE_TAB, SDL_GAMEPAD_BUTTON_NORTH); if (n == "map") return one(SDL_SCANCODE_M, SDL_GAMEPAD_BUTTON_BACK);
    if (n == "aim") return one(keys::kMouse + SDL_BUTTON_RIGHT, keys::kLeftTrigger); if (n == "shot") return one(keys::kMouse + SDL_BUTTON_LEFT, keys::kRightTrigger);
    if (n == "turn") return h ? pressed(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : "Press " + key(SDL_SCANCODE_R) + (keys::real(SDL_SCANCODE_R) == SDL_SCANCODE_R && keys::real(SDL_SCANCODE_SPACE) == SDL_SCANCODE_SPACE ? " or Space" : "");
    if (n == "film") return h ? "pressing left or right on the D-pad" : "turning the mouse wheel";
    if (n == "walk") return h ? "Walk with the left stick. The right stick turns you." : "Walk with " + key(SDL_SCANCODE_W) + " and " + key(SDL_SCANCODE_S) + ", step to the side with " + key(SDL_SCANCODE_A) + " and " + key(SDL_SCANCODE_D) + ". The mouse turns you.";
    if (n == "side") return h ? "Push the left stick to the side" : "Press " + key(SDL_SCANCODE_A) + " or " + key(SDL_SCANCODE_D); if (n == "light") return h ? "Push the right stick" : "Move the mouse"; return "";
}
std::string told(const char* text) {
    std::string o;
    for (const char* p = text; *p; ++p) {
        if (*p != '{') { o += *p; continue; }
        const char* e = std::strchr(p, '}'); const std::string n(p + 1, e); o += spoken(n); p = e;
    }
    return o;
}
std::vector<std::string> split(const std::string& s, char at) { std::vector<std::string> o(1); for (char c : s) if (c == at) o.emplace_back(); else o.back() += c; return o; }

// ---- letters
struct Face {
    std::vector<uint8_t> file; stbtt_fontinfo info{}; bool ok = false;
    explicit Face(std::initializer_list<const char*> tries) {
        for (const char* t : tries) {
            std::ifstream in(t, std::ios::binary); if (!in) continue; file.assign(std::istreambuf_iterator<char>(in), {}); if (file.size() < 1000) continue;
            if (stbtt_InitFont(&info, file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0))) { ok = true; return; }
        }
    }
    float width(const std::string& s, float px, float squeeze) const {
        if (!ok) return 0; const float k = stbtt_ScaleForPixelHeight(&info, px); float w = 0;
        for (size_t i = 0; i < s.size(); ++i) { int a, b; stbtt_GetCodepointHMetrics(&info, uint8_t(s[i]), &a, &b); w += a * k * squeeze; if (i + 1 < s.size()) w += stbtt_GetCodepointKernAdvance(&info, uint8_t(s[i]), uint8_t(s[i + 1])) * k * squeeze; }
        return w;
    }
};
#ifdef _WIN32
const Face& caps() { static const Face f{"C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf", "C:\\Windows\\Fonts\\segoeui.ttf"}; return f; }
const Face& book() { static const Face f{"C:\\Windows\\Fonts\\GARA.TTF", "C:\\Windows\\Fonts\\pala.ttf", "C:\\Windows\\Fonts\\constan.ttf", "C:\\Windows\\Fonts\\times.ttf"}; return f; }
const Face& hand() { static const Face f{"C:\\Windows\\Fonts\\palai.ttf", "C:\\Windows\\Fonts\\constani.ttf", "C:\\Windows\\Fonts\\timesi.ttf", "C:\\Windows\\Fonts\\segoeui.ttf"}; return f; }
#else
const Face& caps() { static const Face f{"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}; return f; }
const Face& book() { static const Face f{"/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf"}; return f; }
const Face& hand() { static const Face f{"/usr/share/fonts/truetype/liberation/LiberationSerif-Italic.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}; return f; }
#endif

// ---- a picture four times the size of the game's
constexpr int S = 4;
struct Picture {
    int w, h; std::vector<uint8_t> v;   // two bytes a pixel: what this palette gives (see kArt)
    std::vector<float> cover;           // our drawing, 0..1
    std::vector<uint8_t> ours;          // 1 = the game's own drawing is taken away here
    Picture(int w_, int h_) : w(w_), h(h_), v(size_t(w_) * h_ * 2), cover(size_t(w_) * h_), ours(size_t(w_) * h_) {}
    void clear(float x0, float y0, float x1, float y1) { each(x0, y0, x1, y1, [&](size_t i, float, float) { ours[i] = 1; }); }
    template <class F> void each(float x0, float y0, float x1, float y1, F fn) {
        const int a = std::max(0, int(std::floor(x0 * S))), b = std::max(0, int(std::floor(y0 * S))), c = std::min(w, int(std::ceil(x1 * S))), d = std::min(h, int(std::ceil(y1 * S)));
        for (int y = b; y < d; ++y) for (int x = a; x < c; ++x) fn(size_t(y) * w + x, (x + .5f) / S, (y + .5f) / S);
    }
    // rounded box; `narrow`: the game's screen pictures are three quarters as wide as they are shown
    void box(float x0, float y0, float x1, float y1, float r, float narrow, float value = 1, float hollow = 0) {
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 / narrow, hy = (y1 - y0) / 2;
        each(x0 - 1, y0 - 1, x1 + 1, y1 + 1, [&](size_t i, float x, float y) {
            const float qx = std::fabs(x - cx) / narrow - hx + r, qy = std::fabs(y - cy) - hy + r; float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
            if (hollow > 0) d = std::fabs(d + hollow / 2) - hollow / 2;
            const float k = std::clamp(.5f - d * S, 0.f, 1.f); cover[i] = cover[i] * (1 - k) + value * k;
        });
    }
    void line(float x0, float y0, float x1, float y1, float half, float narrow, float value) {
        each(std::min(x0, x1) - half - 1, std::min(y0, y1) - half - 1, std::max(x0, x1) + half + 1, std::max(y0, y1) + half + 1, [&](size_t i, float x, float y) {
            const float px = (x - x0) / narrow, py = y - y0, dx = (x1 - x0) / narrow, dy = y1 - y0, t = std::clamp((px * dx + py * dy) / std::max(1e-6f, dx * dx + dy * dy), 0.f, 1.f), d = std::hypot(px - t * dx, py - t * dy) - half;
            const float k = std::clamp(.5f - d * S, 0.f, 1.f); cover[i] = cover[i] * (1 - k) + value * k;
        });
    }
    void text(const Face& f, const std::string& s, float x, float base, float px, float squeeze, float value) {
        if (!f.ok) return; const float ky = stbtt_ScaleForPixelHeight(&f.info, px) * S, kx = ky * squeeze; float at = x * S;
        for (size_t n = 0; n < s.size(); ++n) {
            int adv, lsb, a, b, c, d; const int cp = uint8_t(s[n]); stbtt_GetCodepointHMetrics(&f.info, cp, &adv, &lsb); const float fx = at - std::floor(at);
            stbtt_GetCodepointBitmapBoxSubpixel(&f.info, cp, kx, ky, fx, 0, &a, &b, &c, &d); const int gw = c - a, gh = d - b;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> g(size_t(gw) * gh); stbtt_MakeCodepointBitmapSubpixel(&f.info, g.data(), gw, gh, gw, kx, ky, fx, 0, cp);
                for (int y = 0; y < gh; ++y) for (int q = 0; q < gw; ++q) { const int X = int(std::floor(at)) + a + q, Y = int(std::lround(base * S)) + b + y; if (X < 0 || Y < 0 || X >= w || Y >= h) continue; const float k = g[size_t(y) * gw + q] / 255.f; auto& o = cover[size_t(Y) * w + X]; o = o * (1 - k) + value * k; }
            }
            at += adv * kx; if (n + 1 < s.size()) at += stbtt_GetCodepointKernAdvance(&f.info, cp, uint8_t(s[n + 1])) * kx;
        }
    }
    void middle(const std::string& s, float cx, float cy, float room, float px, float narrow, float value) {   // capitals centred, narrower when they do not fit
        const float full = caps().width(s, px, narrow), q = full > room ? narrow * room / full : narrow; text(caps(), s, cx - caps().width(s, px, q) / 2, cy + px * .265f, px, q, value);
    }
};
enum class Sign { act, back, run, side, pause, menu, map, stick, two };
void pad_sign(Picture& p, int b, bool stick, float x0, float y0, float x1, float y1, float narrow) {
    const int h = hands; const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, height = y1 - y0;
    if (b > SDL_GAMEPAD_BUTTON_NORTH) { const std::string s = stick && h == 2 ? "L" : keys::pad_name(b, h == 2); p.box(x0, y0 + height * .1f, x1, y1 - height * .1f, height * .3f, narrow); p.middle(s, cx, cy, (x1 - x0) * .84f, height * .7f, narrow, 0); return; }
    const float r = std::min(height / 2, (x1 - x0) / 2 / narrow); p.box(cx - r * narrow, cy - r, cx + r * narrow, cy + r, r, narrow);
    if (h == 1) { p.middle(keys::pad_name(b, false), cx, cy, r * 1.5f * narrow, r * 1.75f, narrow, 0); return; }
    const float q = r * .42f, t = r * .1f;
    if (b == SDL_GAMEPAD_BUTTON_SOUTH) { p.line(cx - q * narrow, cy - q, cx + q * narrow, cy + q, t, narrow, 0); p.line(cx + q * narrow, cy - q, cx - q * narrow, cy + q, t, narrow, 0); }
    else if (b == SDL_GAMEPAD_BUTTON_EAST) p.box(cx - r * .55f * narrow, cy - r * .55f, cx + r * .55f * narrow, cy + r * .55f, r * .55f, narrow, 0, t * 2);
    else if (b == SDL_GAMEPAD_BUTTON_WEST) p.box(cx - r * .45f * narrow, cy - r * .45f, cx + r * .45f * narrow, cy + r * .45f, t, narrow, 0, t * 2);
    else { const float a = r * .55f; p.line(cx, cy - a, cx + a * narrow, cy + a * .62f, t, narrow, 0); p.line(cx + a * narrow, cy + a * .62f, cx - a * narrow, cy + a * .62f, t, narrow, 0); p.line(cx - a * narrow, cy + a * .62f, cx, cy - a, t, narrow, 0); }
}
void sign(Picture& p, Sign what, float x0, float y0, float x1, float y1, float narrow) {   // a key cap or a controller's button with its letter cut out
    const int h = hands; const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, height = y1 - y0;
    if (h == 0) {
        static constexpr int key[] = {SDL_SCANCODE_E, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_C, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_TAB, SDL_SCANCODE_M, 0, SDL_SCANCODE_2}; std::string s = what == Sign::stick ? "" : keys::name(key[int(what)]);
        if (what == Sign::stick) for (int k : {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D}) { const auto n = keys::name(k); if (n.size() > 1) { s = "Keys"; break; } s += n; }
        p.box(x0, y0, x1, y1, height * .2f, narrow); p.middle(s, cx, cy, (x1 - x0) * .84f, s.size() == 1 ? height * .92f : height * .74f, narrow, 0); return;
    }
    static constexpr int button[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_LEFT_STICK};
    pad_sign(p, what == Sign::stick || what == Sign::two ? button[int(what)] : keys::real_pad(button[int(what)]), what == Sign::stick, x0, y0, x1, y1, narrow);
}
void mouse(Picture& p, float x0, float y0, float x1, float y1, float narrow, bool right) {
    const float r = (x1 - x0) / 2 / narrow, t = (y1 - y0) * .06f, cx = (x0 + x1) / 2, my = y0 + (y1 - y0) * .42f;
    p.box(x0, y0, x1, y1, r, narrow); p.box(x0 + t * narrow, y0 + t, x1 - t * narrow, y1 - t, r - t, narrow, .25f);
    Picture q(p.w / 1, p.h / 1); q.box(x0, y0, x1, y1, r, narrow);
    p.each(right ? cx : x0, y0, right ? x1 : cx, my, [&](size_t i, float, float) { p.cover[i] = std::max(p.cover[i], q.cover[i]); });
    p.line(x0 + t * narrow, my, x1 - t * narrow, my, t / 2, narrow, 1); p.line(cx, y0 + t, cx, my, t / 2, narrow, 1);
}
// ---- which pictures. Two palettes give one picture: the first its green and red, the second its alpha and blue (a palette entry's high byte comes out as alpha, its low byte as the colour).
enum class Kind { icons, act, camera, font, press, card, logo, shake };
struct Art { uint64_t pixels, first; Kind kind; const char* title; const char* text; bool two = false; };
constexpr Art kArt[] = {
    {0x3c898b64a12104e1, 0x1fcbd7baf03087d3, Kind::icons, "", ""}, {0xd4010122d1f46370, 0, Kind::icons, "", ""}, {0x6dcc4e546e55944c, 0, Kind::icons, "", ""}, {0xac241c0da676f04d, 0, Kind::icons, "", ""}, {0xc5d32270c831fdb8, 0, Kind::icons, "", ""},
    {0x8dfe471f5806f56e, 0xddade74774da6395, Kind::act, "", ""}, {0x3e11efabeaf21105, 0x6371301665eca337, Kind::camera, "", ""}, {0x898bbdc92340da82, 0xc461d9545090995f, Kind::font, "", ""},
    {0x7d47a3ff9865f629, 0x36b182ad8f157140, Kind::press, "", ""}, {0x1e01f3d564a34cc5, 0x6e67b9b6b5fab761, Kind::press, "", ""}, {0xeaa63aa46adeba38, 0xfc07726cc043cd52, Kind::press, "dim", ""},   // the title's "Press"
    // "shake the Wii Remote" while a spirit holds her: a button that goes down and up. Each picture's number is how far down
    {0x1ac5d344cae43b48, 0xa3ce2fac91ddda71, Kind::shake, "0", ""}, {0x296bf4eb5d76a4a2, 0x6e5b1ea24e8172d, Kind::shake, "1", ""}, {0x6743b4dfe600ee9, 0x7823c070f3a35447, Kind::shake, "2", ""}, {0xc9e0a24afa0a77fc, 0xca6a6b857babfbad, Kind::shake, "3", ""}, {0xa7da08ed64c20ca0, 0x229278799a5093cc, Kind::shake, "4", ""}, {0x5690c8a7c8ab73d6, 0x24b4b8d874525841, Kind::shake, "5", ""}, {0xa3909f90127acc4f, 0x1d368cf0f8497a8b, Kind::shake, "6", ""}, {0x7c47553dd00267e9, 0xecafb0e90cb6d00d, Kind::shake, "7", ""}, {0x73b3a61ad869f090, 0x923e202e94fbb3df, Kind::shake, "8", ""}, {0x140914810fe9dc1e, 0xaae63616502cb479, Kind::shake, "9", ""}, {0x1c059ab01a5fc09e, 0xa3ce2fac91ddda71, Kind::shake, "0", ""}, {0x46be8a7ae37fca97, 0x6e5b1ea24e8172d, Kind::shake, "1", ""}, {0xb83b3535d6782bff, 0x7823c070f3a35447, Kind::shake, "2", ""}, {0xd8defdef9fdfbed3, 0xca6a6b857babfbad, Kind::shake, "3", ""}, {0x240554717e9f311d, 0x229278799a5093cc, Kind::shake, "4", ""}, {0x379dddffa33e02a1, 0x24b4b8d874525841, Kind::shake, "5", ""}, {0x8d19391e239668c6, 0x553b738e54d85a20, Kind::shake, "6", ""}, {0x5360c395d1dc3eaf, 0xe4e39f6ab970d0a7, Kind::shake, "7", ""}, {0xf3719ba2f3bda0d4, 0xcbcd8e3565d6819, Kind::shake, "8", ""}, {0x5b92a308d74a945d, 0x473e0dd3fb5a83d, Kind::shake, "9", ""},
    {0x41415f87bbc084b7, 0x5e5a5686ec9d832d, Kind::logo, "", ""},   // the title's "Wii Edition": PC Edition (owner, 28 Dec)
    {0x5ce3c08285094d68, 0x23fc5ddc924f6af2, Kind::card, "<Movement>", "{walk}\n\nHold {run} to run.", true},
    {0xd1e8c2ca076f31d2, 0x250536a0b89620a3, Kind::card, "<Turning Around>", "{turn} to perform a 180 degree turn.", true},
    {0x9313fe9493878658, 0x317a13ad3907d743, Kind::card, "<Lateral Movement>", "{side} to move around without changing the direction you are facing.", true},
    {0xa18b35795a5bff4c, 0xfc55d2f131a9dad1, Kind::card, "<Saving During Play>", "Press {act} near a red lantern to save your game."},
    {0xfed9fee313ae4012, 0x3d21361a8a122274, Kind::card, "<How to Open the Menu>", "Press {menu} to open the Menu."},
    {0x1092647c84075b78, 0x6fa2d2cc84003313, Kind::card, "<The Map>", "Press {map} during play to go directly to the map."},
    {0xcaf9adbe478c0ce5, 0x2d129d7edfe78c4b, Kind::card, "<Torch Controls>", "{light} up to point the torch up, and down to shine the light at your feet.", true},
    {0xef69996501ba352a, 0xdd111d8ea61593e7, Kind::card, "<Things to Investigate>", "The {act} icon will be displayed at the bottom right of the screen whenever you approach something that can be investigated."},
    {0xd609b234f836b857, 0x556e907acfc028ce, Kind::card, "<Touching>", "The 'Touch' icon will be displayed whenever you are able to reach out your hand and touch an item. Holding down {act} will extend your hand towards the item."},
    {0xdba610e1f136dfe7, 0x4c19429529df4a53, Kind::card, "<Reaching Out Your Hand>", "Hold down {act} until your hand reaches an item and you will pick it up. Release {act} before reaching the item to withdraw your hand."},
    {0x74ec37873c9cb595, 0xb70ff222d64ec685, Kind::card, "<Using the Camera Obscura>", "Hold {aim} to look through the Camera Obscura. Press {shot} while looking through the camera to take a photograph."},
    {0xb149559e99894a48, 0x76ca62d6b8ec663f, Kind::card, "<How to Lock On>", "You can lock on to the ghost that's in your Capture Circle by holding down {lock}."},
    {0xc15a73a73d94b869, 0x90a0bd8f20349c5f, Kind::card, "<Changing the Film>", "You can also change the film type by {film} while looking through the Camera Obscura."},
    {0x43a43f3368babf4c, 0x43dd5dc24d892b3e, Kind::card, "<Activating Lens Effects>", "When you have accumulated enough Spirit Points, press {lens} to activate the Lens Effect of the lens you have equipped."},
    {0xbc1bfe7924899bb4, 0x1adf70fc6106fbce, Kind::card, "<What is the Ghost Hand?>", "When you reach out to touch an item, a spirit known as the 'Ghost Hand' may attempt to seize your arm. Release {act} just before the Ghost Hand grabs you to evade it."},
};
uint64_t fnv(std::span<const std::byte> b) { uint64_t h = 0xcbf29ce484222325; for (auto x : b) h = (h ^ uint8_t(x)) * 0x100000001b3; return h; }
void card(Picture& p, const Art& a) {
    constexpr float narrow = .72f, left = 9, size = 20.5f, step = 24.5f; const float bottom = a.two ? 258.f : 136.f;
    p.clear(0, 60, 146, bottom); if (!a.two) p.clear(0, 136, 300, 258);
    const auto put = [&](const std::string& s, float x, float base, float px, float room) { float q = narrow; const float w = hand().width(s, px, q); if (w > room) q *= room / w; p.text(hand(), s, x, base, px, q, 1); };
    put(a.title, left - 2, 77, size, 137); float base = 106;
    for (const auto& part : split(told(a.text), '\n')) {
        std::string line; const auto room = [&] { return !a.two && base > 142 ? 280.f : 134.f; };
        for (const auto& word : split(part, ' ')) { const std::string more = line.empty() ? word : line + " " + word; if (!line.empty() && hand().width(more, size, narrow) > room()) { put(line, left, base, size, room()); base += step; line = word; } else line = more; }
        put(line, left, base, size, room()); base += part.empty() ? step * .5f : step;
    }
}
// The logo's small line. The two letters take their colours and their glow from the edge of the big E beside them, whatever the palette gives.
void logo(Picture& p, const gx::TextureLevel& in) {
    if (!book().ok) return; constexpr int x0 = 281, y0 = 163, x1 = 319, y1 = 192; const auto was = p.v; const auto at = [&](int x, int y, int c) -> float { return was[(size_t(y) * p.w + x) * 2 + c]; };
    p.each(x0, y0, x1, y1, [&](size_t i, float x, float) { const int y = int(i / p.w); const float k = std::clamp((x - x0) / float(x1 - x0), 0.f, 1.f); for (int c = 0; c < 2; ++c) { float a = 0, b = 0; for (int n = 0; n < 4; ++n) { a += at(x0 * S - 1 - n * 2, y, c) / 4; b += at(x1 * S + n, y, c) / 4; } p.v[i * 2 + c] = uint8_t(a + (b - a) * k * k * (3 - 2 * k)); } });
    int a, b, c, d; stbtt_GetCodepointBox(&book().info, 'E', &a, &b, &c, &d); const float px = 19.6f / (stbtt_ScaleForPixelHeight(&book().info, 1) * float(d)); constexpr float narrow = .74f;   // as tall as the E of "Edition"
    const float wide = book().width("C", px, narrow); p.text(book(), "C", 316 - wide, 187.4f, px, narrow, 1); p.text(book(), "P", 314.4f - wide - book().width("P", px, narrow), 187.4f, px, narrow, 1);
    float edge[6][2]; for (int n = 0; n < 6; ++n) for (int q = 0; q < 2; ++q) edge[n][q] = in.rgba[(size_t(176) * in.width + (n == 0 ? 327 : 327 - n)) * 4 + (q ? 3 : 0)];   // 0 inside, then one pixel further out each
    constexpr int R = 4 * S; p.each(x0 - 2, y0, x1, y1, [&](size_t i, float, float) {
        const int x = int(i % p.w), y = int(i / p.w); float far = R; for (int v = -R; v <= R; ++v) for (int u = -R; u <= R; ++u) { const int X = x + u, Y = y + v; if (X < 0 || Y < 0 || X >= p.w || Y >= p.h) continue; const float k = p.cover[size_t(Y) * p.w + X]; if (k > .35f) far = std::min(far, std::hypot(float(u), float(v)) + (1 - k)); }
        const float out = std::min(far < 1 ? far : 1 + far / S * 1.3f, 4.99f); const int n = int(out); const float t = out - n; for (int q = 0; q < 2; ++q) { const float glow = edge[n][q] + (edge[std::min(n + 1, 5)][q] - edge[n][q]) * t; if (far < R) p.v[i * 2 + q] = uint8_t(std::max(float(p.v[i * 2 + q]), glow)); }
    });
}
float cubic(float a, float b, float c, float d, float t) { return b + .5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); }
bool art(const gx::TextureDesc& desc, std::span<const std::byte> pixels, gx::PaletteView palette, gx::TexturePixels& out) {
    if (desc.format != gx::TextureFormat::c8 || desc.levels != 1 || palette.bytes.size() < 512) return false;
    const bool sized = (desc.width == 300 && desc.height == 282) || (desc.width == 192 && desc.height >= 548 && desc.height <= 556) || ((desc.width == 96 || desc.width == 104) && desc.height == 48) || (desc.width == 48 && desc.height == 56) || (desc.width == 32 && desc.height == 48) || (desc.width == 512 && desc.height == 256) || (desc.width == 440 && desc.height == 240) || (desc.height == 132 && (desc.width == 158 || desc.width == 119)) || (desc.height == 128 && (desc.width == 128 || desc.width == 96));
    if (!sized || !caps().ok || !hand().ok) return false;
    const uint64_t id = fnv(pixels.first(gx::encoded_texture_size(desc))); const Art* a = nullptr; for (const auto& k : kArt) if (k.pixels == id) a = &k; if (!a) return false;
    auto small = gx::decode_texture(desc, pixels, palette); const auto& in = small.levels[0]; const int w = int(in.width), h = int(in.height);
    // red+green or blue+alpha? For the icon sheets of the other languages the palette's hash is not listed: ask the colours
    // red and green are nearly the same there, blue and alpha are not.
    double apart = 0, dots = 0; if (!a->first) for (size_t i = 0; i + 3 < in.rgba.size(); i += 4) if (in.rgba[i] > 16 || in.rgba[i + 3] > 16) { apart += std::abs(int(in.rgba[i]) - int(in.rgba[i + 3])); ++dots; }
    const bool first = a->first ? fnv(palette.bytes.first(512)) == a->first : dots > 0 && apart / dots < 40;
    Picture p(w * S, h * S);
    // bicubic, rows then columns; letters get a firmer edge
    std::vector<float> rows(size_t(w) * S * h * 2);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w * S; ++x) { const float u = (x + .5f) / S - .5f; const int i = int(std::floor(u)); const float t = u - i; for (int c = 0; c < 2; ++c) { const auto at = [&](int k) { return float(in.rgba[(size_t(y) * w + std::clamp(k, 0, w - 1)) * 4 + (c ? 3 : 0)]); }; rows[(size_t(y) * w * S + x) * 2 + c] = cubic(at(i - 1), at(i), at(i + 1), at(i + 2), t); } }
    for (int y = 0; y < h * S; ++y) { const float u = (y + .5f) / S - .5f; const int i = int(std::floor(u)); const float t = u - i; for (int x = 0; x < w * S; ++x) for (int c = 0; c < 2; ++c) { const auto at = [&](int k) { return rows[(size_t(std::clamp(k, 0, h - 1)) * w * S + x) * 2 + c]; }; float v = cubic(at(i - 1), at(i), at(i + 1), at(i + 2), t); if (a->kind == Kind::font && c) v = (v - 128) * 1.7f + 128; p.v[(size_t(y) * p.w + x) * 2 + c] = uint8_t(std::clamp(v, 0.f, 255.f)); } }
    float strong = 1; int red = 134, green = 128, blue = 125; constexpr float narrow = .75f;
    switch (a->kind) {
    case Kind::icons: {
        struct Place { float y0, y1; Sign s; }; constexpr Place at[] = {{9, 31, Sign::act}, {37, 59, Sign::back}, {189, 207, Sign::stick}, {214, 232, Sign::run}, {240, 258, Sign::side}, {266, 288, Sign::pause}, {296, 318, Sign::two}, {326, 348, Sign::menu}, {357, 379, Sign::map}};
        for (const auto& k : at) { p.clear(9, k.y0 - 2, 32, k.y1 + 2); const bool wide = hands == 0; sign(p, k.s, wide ? 10.f : 11.5f, k.y0 + .5f, 29.3f, k.y1 - .5f, narrow); }
        break; }
    case Kind::act: red = 214; green = 210; blue = 203; p.clear(0, 0, 48, 56); if (hands == 0) sign(p, Sign::act, 8, 11, 40, 47, .9f); else sign(p, Sign::act, 6, 8, 42, 50, .9f); break;
    case Kind::camera: red = 214; green = 210; blue = 203; p.clear(0, 0, 32, 48); {
        const int key = keys::real(keys::kMouse + SDL_BUTTON_RIGHT);
        if (hands) pad_sign(p, keys::real_pad(keys::kLeftTrigger), false, 2, 9, 30, 39, .9f); else if (key == keys::kMouse + SDL_BUTTON_RIGHT || key == keys::kMouse + SDL_BUTTON_LEFT) mouse(p, 4, 7, 28, 43, .9f, key == keys::kMouse + SDL_BUTTON_RIGHT);
        else { p.box(2, 10, 30, 38, 6, .9f); p.middle(key > keys::kMouse ? "M" + std::to_string(key - keys::kMouse) : keys::name(keys::kMouse + SDL_BUTTON_RIGHT), 16, 24, 22, 22, .9f, 0); } } break;
    case Kind::font: {
        red = green = blue = 128; constexpr Sign s[] = {Sign::map, Sign::act, Sign::back, Sign::menu};
        for (int k = 0; k < 4; ++k) { const float x = 241.f + 24 * k; p.clear(x - 2, 72, x + 19, 95); sign(p, s[k], x - .5f, 74.5f, x + 16.5f, 92, narrow); }
        break; }
    case Kind::press: { const bool dim = *a->title; red = dim ? 104 : 226; green = dim ? 100 : 205; blue = dim ? 96 : 176; const float x = dim ? 2.f : 0.f; p.clear(62 + x, 0, 96 + x * 4, 48); if (hands == 0) sign(p, Sign::act, 66 + x, 15, 87 + x, 41, narrow); else sign(p, Sign::act, 65 + x, 12, 89 + x, 44, narrow); break; }
    case Kind::card: red = green = blue = 18; card(p, *a); break;
    case Kind::logo: logo(p, in); break;
    case Kind::shake: {
        const int n = std::atoi(a->title); const float down = n < 6 ? float(n) / 5 : float(n - 6) / 3, squeeze = h == 132 ? w / 158.f : w / 128.f, cx = w / 2.f, cap = 34, drop = down * 13, low = h * .5f + 14; red = 226; green = 221; blue = 214; p.clear(0, 0, float(w), float(h));
        p.box(cx - (cap + 7) * squeeze, low + cap - 2, cx + (cap + 7) * squeeze, low + cap + 6, 4, squeeze, .55f);   // what it is pressed against
        sign(p, Sign::act, cx - cap * squeeze, low - cap - 15 + drop, cx + cap * squeeze, low + cap - 15 + drop, squeeze);
        for (int k = -1; k <= 1; ++k) { const float x = cx + float(k) * 24 * squeeze, y = low - cap - 26 + drop; if (down < .5f) p.line(x, y - 14, x, y - 4, 2.2f, squeeze, .8f); }   // on the way down again
        break; }
    }
    const bool single = a->kind == Kind::font; const uint8_t rgb = uint8_t(first || single ? red : blue);
    gx::TextureLevel big{uint32_t(p.w), uint32_t(p.h), std::vector<uint8_t>(size_t(p.w) * p.h * 4)};
    for (size_t i = 0; i < size_t(p.w) * p.h; ++i) {
        uint8_t c = p.v[i * 2], al = p.v[i * 2 + 1];
        if (p.ours[i]) { const uint8_t k = uint8_t(std::lround(std::clamp(p.cover[i], 0.f, 1.f) * 255 * strong)); c = rgb; al = first && !single ? uint8_t(green) : k; }
        big.rgba[i * 4] = big.rgba[i * 4 + 1] = big.rgba[i * 4 + 2] = c; big.rgba[i * 4 + 3] = al;
    }
    out = std::move(small); out.levels.clear(); out.levels.push_back(std::move(big)); out.guest_width = desc.width; out.guest_height = desc.height; return true;
}

// ---- the texts of msg.objb, in the memory of the running game
uint8_t* memory; constexpr uint32_t kTexts = 293716; constexpr uint8_t kHead[16] = {0, 0, 2, 0x0f, 0, 0, 7, 0xe3, 0, 0, 0x0e, 0xec, 0, 4, 0x65, 0xd8};
uint8_t code(char c) {
    if (c >= 'A' && c <= 'Z') return uint8_t(c - 64); if (c >= 'a' && c <= 'z') return uint8_t(c - 70); if (c >= '0' && c <= '9') return uint8_t(0x3F + c - '0');
    switch (c) { case '.': return 0x59; case ',': return 0x4F; case '\'': return 0x58; case '?': return 0x50; case '(': return 0x4D; case ')': return 0x4E; case '-': return 0x57; case ':': return 0x54; case '\n': return 0xFE; case '|': return 0xFB; default: return 0; }
}
std::vector<uint8_t> encode(const std::string& s) { std::vector<uint8_t> o; for (char c : s) o.push_back(code(c)); return o; }
// '\n' a new line, '|' the end of a page. Lines are broken here at 50 letters.
struct Note { uint32_t at; uint8_t head; const char* text; };
constexpr Note kNotes[] = {
    {0x1CDEF, 13, "Movement\n\n{walk}\n\nHold down {run} to run.|Turning Around\n\n{turn} to perform a 180 degree turn.|Lateral Movement\n\n{side} to move around without changing the direction you are facing.|"},
    {0x1CF9B, 19, "Saving During Play\n\nPress {act} near a red lantern to save your game.\n\nSaving at the End of a Chapter\n\nYou can save your game at the end of each chapter.|"},
    {0x1D12A, 20, "The Menu\n\nFrom the Menu, the items you have picked up can be viewed and used. You can also check your location on the map.|How to Open the Menu\n\nPress {menu} to open the Menu.\n\nThe Map\n\nPress {map} during play to go directly to the map.|"},
    {0x1D265, 1, "About the Torch\n\nUse the torch to illuminate dark places.\n\nTorch Controls\n\n{light} up to point the torch up, and down to shine the light at your feet.|Discovering Items\n\nHidden items light up when the torch is shone upon them.|"},
    {0x1D3C1, 20, "Things to Investigate\n\nThe {act} icon will be displayed at the bottom right of the screen whenever you approach something that can be investigated.|Touching\n\nThe 'Touch' icon will be displayed whenever you are able to reach out your hand and touch an item. Holding down {act} will extend your hand towards the item.|Reaching Out Your Hand\n\nHold down {act} until your hand reaches an item and you will pick it up. Release {act} before reaching the item to withdraw your hand.|"},
    {0x1D708, 21, "Using the Camera Obscura\n\nHold {aim} to look through the camera.\n\nPress {shot} to take a photograph.|Capturing Ghosts\n\nThe Capture Circle is displayed in the centre of the screen when you look through the Camera Obscura.|Charging Your Spirit Power\n\nYour Spirit Power will increase whenever you have a ghost in your Capture Circle. The more Spirit Power you have accumulated, the more damage you will do to the ghost you photograph.|"},
    {0x1D92A, 8, "How to Lock On\n\nYou can lock on to the ghost that's in your capture circle by holding down {lock}.|"},
    {0x1E0AA, 20, "Types of Film\n\nThe type of film used affects the amount of damage caused to ghosts, the reload time, and more.|Changing the Film Type\n\nOpen the Menu and select Camera Obscura, then Equipment to change the type of film you are using.\n\nYou can also change film by {film} while looking through the camera.|"},
    {0x1E254, 23, "What are Lenses?\n\nDifferent lenses will cause your camera to have a variety of effects on the ghosts it photographs.|Changing Lens types\n\nThere are three types of lens: red, blue, and green. Only one of each lens type can be equipped at a time. Lenses can be changed by opening the Menu and selecting Camera Obscura, then Equipment.|Activating Lens Effects\n\nWhen you have accumulated enough Spirit Points, press {lens} to activate the Lens Effect of the upgraded lens you have equipped.|Upgrading the Camera\n\nOpen the Menu and select Camera Obscura and then Upgrade to spend points on upgrading your camera's basic capabilities.|"},
    {0x1E77C, 23, "What is the Ghost Hand?\n\nWhen you reach out to touch an item, a spirit known as the 'Ghost Hand' may attempt to seize your arm. Release {act} just before the Ghost Hand grabs you to evade it.|"},
    {0x1F6A0, 20, "The Evade Enhancement\n\nEffect: Allows You to Evade Ghosts\nSpirit Points Used: None\nWhen Upgraded: None\n\nThis enhancement allows you to evade attacking ghosts. {turn} at the right moment.|"},
};
// said in many places; never longer than the original, the rest of the text moves up
constexpr const char* kPhrases[][2] = {
    {"Please do not touch the POWER Button.", "Please do not close the game."}, {"Checking the Wii System Memory.", "Checking your saved games."}, {"on the Wii System Memory", "on this PC"}, {"in the Wii\nSystem Memory", "on\nthis PC"}, {"viewfinder (B Button)", "viewfinder"},
};
uint32_t found = 0; double next_look = 0; int written = -1; std::vector<uint8_t> original, now_there;
uint8_t* guest(uint32_t a) { return memory + (a & 0x3FFFFFFF); }
std::string wrap(const std::string& s) {
    std::string o; size_t line = 0;
    for (const auto& para : split(s, '\n')) { if (line++) o += '\n'; size_t n = 0; for (const auto& word : split(para, ' ')) { const size_t bar = word.find('|'); if (n && n + 1 + std::min(bar, word.size()) > 50) { o += '\n'; n = 0; } else if (n) { o += ' '; ++n; } o += word; n = bar == std::string::npos ? n + word.size() : word.size() - bar - 1; } }
    return o;
}
void rewrite() {
    std::vector<uint8_t> v = original;
    const auto end_of = [&](size_t a) { while (a < v.size() && v[a] != 0xFF) ++a; return a; };
    for (const auto& n : kNotes) {
        if (v[n.at - 1] != 0xFF || v[n.at] != n.head) { std::fprintf(stderr, "[pz2] words: note %05X is not where it was\n", n.at); continue; }
        const auto t = encode(wrap(told(n.text))); const size_t room = end_of(n.at) - n.at; if (t.size() > room) { std::fprintf(stderr, "[pz2] words: note %05X needs %zu of %zu\n", n.at, t.size(), room); continue; }
        std::copy(t.begin(), t.end(), v.begin() + n.at); std::fill(v.begin() + n.at + t.size(), v.begin() + n.at + room, uint8_t(0xFF));
    }
    for (const auto& ph : kPhrases) {
        const auto a = encode(ph[0]), b = encode(ph[1]);
        for (auto it = std::search(v.begin(), v.end(), a.begin(), a.end()); it != v.end(); it = std::search(it + 1, v.end(), a.begin(), a.end())) { const size_t p = size_t(it - v.begin()), e = end_of(p), cut = a.size() - b.size(); std::copy(b.begin(), b.end(), it); std::copy(v.begin() + p + a.size(), v.begin() + e, v.begin() + p + b.size()); std::fill(v.begin() + e - cut, v.begin() + e, uint8_t(0xFF)); }
    }
    std::memcpy(guest(found), v.data(), v.size()); now_there = std::move(v); written = hands;
}
}
void words_start(uint8_t* m) { memory = m; gx::texture_art = art; }
void words_update(int h, double now) {
    static unsigned seen = 0; if (h != hands || seen != keys::version()) { seen = keys::version(); hands = h; gx::texture_replacements().touch(); if (found) rewrite(); }
    if (now < next_look && now > next_look - 5) return; next_look = now + .5;
    if (found && !std::memcmp(guest(found), kHead, sizeof kHead) && !std::memcmp(guest(found + 0x1CDEF), now_there.data() + 0x1CDEF, 64)) return;
    found = 0;
    for (const auto [from, size] : {std::pair<uint32_t, uint32_t>{0x80000000, 24u << 20}, {0x90000000, 64u << 20}})
        for (uint32_t a = from; a + kTexts < from + size; a += 4) if (!std::memcmp(guest(a), kHead, sizeof kHead)) {
            const uint8_t* t = guest(a); if (t[0x1CDEF] != 13 || t[0x1CDEE] != 0xFF || t[kTexts - 1] != 0xFF) continue;   // still being unpacked, or another language
            found = a; original.assign(t, t + kTexts); std::fprintf(stderr, "[pz2] words: texts at %08X\n", a); rewrite(); return;
        }
}
}
