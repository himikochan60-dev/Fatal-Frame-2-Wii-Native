#include "album.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <functional>
#include <mutex>
#include <thread>
#include <SDL3/SDL.h>
#include "nobk/account.hpp"
#include "nobk/host.hpp"
namespace fs = std::filesystem;
namespace pz2::album {
namespace {
std::string folder; std::atomic<unsigned> shots{0}; std::atomic<bool> busy{false}, want{false}; bool told = false;
std::mutex lock; std::vector<Photo> list; std::string wanted, state_line;   // newest first; album.txt keeps where each was taken and whether it was sent
fs::path notes() { return fs::u8path(folder) / "album.txt"; }
void save_notes() { std::ofstream out(notes(), std::ios::trunc); for (const auto& p : list) out << p.name << ' ' << p.room << ' ' << (p.sent ? 1 : 0) << '\n'; }   // lock held
// what the viewfinder shows, in the game's 640 x 480 units; the picture is 4 : 3 units squeezed from 16 : 9
constexpr double kLeft = 152, kRight = 488, kTop = 82, kBottom = 372, kWide = (16. / 9) / (640. / 456);
std::string add(const uc::RenderPixels& out, unsigned room, std::time_t at, const char* end);
void keep(uc::RenderPixels in, unsigned room, std::time_t at) {
    const double sx = in.width / 640., sy = in.height / 480., wide = kWide * sy / sx; uc::RenderPixels out; out.height = uint32_t((kBottom - kTop) * sy); out.width = uint32_t((kRight - kLeft) * sx * wide);
    if (!out.width || !out.height) return; out.rgba.resize(size_t(out.width) * out.height * 4);
    for (uint32_t y = 0; y < out.height; ++y) {
        const uint8_t* row = in.rgba.data() + size_t(std::min<uint32_t>(uint32_t(kTop * sy) + y, in.height - 1)) * in.width * 4;
        for (uint32_t x = 0; x < out.width; ++x) {
            const double u = std::max(0., kLeft * sx + (x + .5) / wide - .5); const uint32_t a = std::min(uint32_t(u), in.width - 2); const double t = u - a; uint8_t* o = &out.rgba[(size_t(y) * out.width + x) * 4];
            for (int c = 0; c < 3; ++c) o[c] = uint8_t(std::lround(row[a * 4 + c] * (1 - t) + row[(a + 1) * 4 + c] * t)); o[3] = 255;
        }
    }
    try { add(out, room, at, ""); ++shots; } catch (const std::exception& e) { std::fprintf(stderr, "[album] %s\n", e.what()); }
}
void post(std::string file, unsigned room) {
    std::ifstream in(fs::u8path(folder) / file, std::ios::binary); const std::string body{std::istreambuf_iterator<char>(in), {}}; std::string answer;
    const int status = nobk::online::post("/api/zero2/v1/photo?room=" + std::to_string(room), body, "image/png", &answer); std::fprintf(stderr, "[album] NOBK.Online: %d %.200s\n", status, answer.c_str());
    if (status == 200) { std::lock_guard g(lock); for (auto& p : list) if (p.name == file) p.sent = true; save_notes(); }
    if (status != 200) nobk::panel::notice(status == 429 ? "That is enough photographs for today. Tomorrow again!" : status == 403 ? "Please sign in again (F1, Account)." : "The Spirit Album did not answer. Your photograph is safe on this PC.");
    busy = false;
}
std::string add(const uc::RenderPixels& out, unsigned room, std::time_t at, const char* end) {
    fs::create_directories(fs::u8path(folder)); std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &at);
#else
    localtime_r(&at, &t);
#endif
    char name[64]; std::snprintf(name, sizeof name, "%04d-%02d-%02d_%02d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    fs::path path = fs::u8path(folder) / (std::string(name) + end + ".png"); for (int n = 2; fs::exists(path); ++n) path = fs::u8path(folder) / (std::string(name) + end + "_" + std::to_string(n) + ".png");
    uc::save_png(out, path); std::fprintf(stderr, "[album] %s %ux%u room %u\n", path.filename().string().c_str(), out.width, out.height, room);
    std::lock_guard g(lock); list.insert(list.begin(), {path.filename().string(), room, false}); save_notes(); return path.filename().string();
}
void open(const std::string& what) { SDL_OpenURL(what.c_str()); }
}
void start(const std::string& f) {
    folder = f; std::error_code ec; std::map<std::string, Photo, std::greater<>> found;   // the names are dates: newest first
    for (fs::directory_iterator i(fs::u8path(folder), ec), end; !ec && i != end; i.increment(ec)) if (i->path().extension() == ".png") { const auto n = i->path().filename().string(); found[n] = {n, 0, false}; }
    std::ifstream in(notes()); std::string n; unsigned room; int sent; while (in >> n >> room >> sent) if (auto k = found.find(n); k != found.end()) k->second.room = room, k->second.sent = sent != 0;
    std::lock_guard g(lock); for (auto& [name, p] : found) list.push_back(p);
}
void taken(uc::RenderPixels picture, unsigned room) { std::fprintf(stderr, "[album] picture %ux%u\n", unsigned(picture.width), unsigned(picture.height)); std::thread(keep, std::move(picture), room, std::time(nullptr)).detach(); }
std::string free_shot(uc::RenderPixels in, unsigned room) {
    try {
        uc::RenderPixels out; out.width = std::min(1920u, in.width); out.height = uint32_t(std::lround(double(in.height) * out.width / std::max(1u, in.width))); if (out.width == in.width) return add(in, room, std::time(nullptr), "_free");
        if (!out.height) return {}; out.rgba.resize(size_t(out.width) * out.height * 4); const double k = double(in.width) / out.width;   // every dot is the mean of what it covers
        for (uint32_t y = 0; y < out.height; ++y) for (uint32_t x = 0; x < out.width; ++x) {
            const double x0 = x * k, x1 = std::min<double>(in.width, x0 + k), y0 = y * k, y1 = std::min<double>(in.height, y0 + k); double s[3] = {}, w = 0;
            for (uint32_t v = uint32_t(y0); v < in.height && v < y1; ++v) for (uint32_t u = uint32_t(x0); u < in.width && u < x1; ++u) { const double a = (std::min(x1, u + 1.) - std::max(x0, double(u))) * (std::min(y1, v + 1.) - std::max(y0, double(v))); const uint8_t* p = &in.rgba[(size_t(v) * in.width + u) * 4]; for (int c = 0; c < 3; ++c) s[c] += p[c] * a; w += a; }
            uint8_t* o = &out.rgba[(size_t(y) * out.width + x) * 4]; for (int c = 0; c < 3; ++c) o[c] = uint8_t(std::lround(w > 0 ? s[c] / w : 0)); o[3] = 255;
        }
        return add(out, room, std::time(nullptr), "_free");
    } catch (const std::exception& e) { std::fprintf(stderr, "[album] %s\n", e.what()); return {}; }
}
bool is_sent(const std::string& name) { std::lock_guard g(lock); for (const auto& p : list) if (p.name == name) return p.sent; return false; }
std::vector<Photo> photos() { std::lock_guard g(lock); return list; }
std::string file(const std::string& name) { return folder + "/" + name; }
bool sending(const std::string& name) { std::lock_guard g(lock); return (want || busy) && wanted == name; }
void send(const std::string& name) { std::lock_guard g(lock); if (busy) return; wanted = name; want = true; }
void frame() {
    if (shots && !told) { told = true; nobk::panel::notice("Photograph kept. P (D-pad up) opens your photographs: share the one you like on NOBK.Online."); }
    if (!want || busy) return;
    Photo p; bool found = false; { std::lock_guard g(lock); for (const auto& q : list) if (q.name == wanted) p = q, found = true; }
    if (!found || p.sent) { want = false; return; }
    static bool asked = false;
    if (nobk::online::state() != nobk::online::State::signed_in) {   // sign in, then go on by itself; closing the window forgets it
        if (!asked) { asked = true; nobk::panel::open_sign_in(); return; }
        if (!nobk::panel::sign_in_shown() && nobk::online::state() != nobk::online::State::working) want = asked = false; return;
    }
    asked = want = false; busy = true; std::thread(post, p.name, p.room).detach();
}
void open_folder() { std::error_code ec; fs::create_directories(fs::u8path(folder), ec); open("file:///" + folder); }
void open_page() { open("https://nobkonline.com/projectzero2wii-pcport/"); }
unsigned count() { return shots; }
}
