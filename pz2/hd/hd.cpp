// pz2_hd: redraws the game's textures four times as large on this PC. Reads the unpacked disc, finds every texture, shows it to Real-ESRGAN (realesrgan-ncnn-vulkan, the graphics card does the work),
// puts light, colour, grain and alpha back and writes what the game reads: BC7 DDS under the texture's name. Can be stopped and started again: what is there stays.
//   pz2_hd --disc <files> --esrgan <folder with the exe and models> --out <textures_hd> --work <scratch folder> [--ui] [--only <part of a file name>] [--limit <pictures>] [--batch <million pixels>]
#include "gx_textures.h"
#include "texture_replacement.h"
#include "bc7.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define STBI_WINDOWS_UTF8
#include <windows.h>
#undef near
#undef far
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
namespace fs = std::filesystem; using Bytes = std::vector<std::byte>;
namespace {
uint32_t u32(const Bytes& b, size_t a) { return uint32_t(b[a]) << 24 | uint32_t(b[a + 1]) << 16 | uint32_t(b[a + 2]) << 8 | uint32_t(b[a + 3]); }
uint32_t u16(const Bytes& b, size_t a) { return uint32_t(b[a]) << 8 | uint32_t(b[a + 1]); }
// ---- LZ11, the disc's packing (sometimes twice)
bool unpack(const Bytes& in, Bytes& out) {
    const auto at = [&](size_t i) { return uint32_t(in[i]); }; if (in.size() < 8 || at(0) != 0x11) return false;
    size_t size = at(1) | at(2) << 8 | at(3) << 16, p = 4; if (!size) size = at(4) | at(5) << 8 | at(6) << 16 | size_t(at(7)) << 24, p = 8; if (size > 200'000'000 || size < in.size() / 2) return false;
    out.clear(); out.reserve(size);
    while (out.size() < size) {
        if (p >= in.size()) return false; const uint32_t flags = at(p++);
        for (int i = 7; i >= 0 && out.size() < size; --i) {
            if (!(flags >> i & 1)) { if (p >= in.size()) return false; out.push_back(in[p++]); continue; }
            if (p + 3 >= in.size() + 2) return false; const auto g = [&](size_t k) { return p + k < in.size() ? at(p + k) : 0; }; const uint32_t h = g(0) >> 4; size_t len, back;
            if (h == 0) len = ((g(0) & 15) << 4 | g(1) >> 4) + 0x11, back = ((g(1) & 15) << 8 | g(2)) + 1, p += 3; else if (h == 1) len = ((g(0) & 15) << 12 | g(1) << 4 | g(2) >> 4) + 0x111, back = ((g(2) & 15) << 8 | g(3)) + 1, p += 4; else len = h + 1, back = ((g(0) & 15) << 8 | g(1)) + 1, p += 2;
            if (back > out.size()) return false; while (len-- && out.size() < size) out.push_back(out[out.size() - back]);
        }
    }
    return true;
}
Bytes read(const fs::path& p) { std::ifstream f(p, std::ios::binary); Bytes b(size_t(fs::file_size(p))); f.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size())); for (Bytes o; unpack(b, o);) b = std::move(o); return b; }
// ---- pictures of floats, 0..255
struct Plane { int w = 0, h = 0, c = 0; std::vector<float> v; Plane() = default; Plane(int w_, int h_, int c_) : w(w_), h(h_), c(c_), v(size_t(w_) * h_ * c_) {} float* at(int x, int y) { return &v[(size_t(y) * w + x) * c]; } const float* at(int x, int y) const { return &v[(size_t(y) * w + x) * c]; } };
Plane blur(const Plane& a, float s) {
    const int r = int(std::ceil(s * 3)); std::vector<float> k(r + 1); float sum = 0; for (int i = 0; i <= r; ++i) k[i] = std::exp(-.5f * float(i * i) / (s * s)), sum += i ? 2 * k[i] : k[i]; for (auto& x : k) x /= sum;
    const auto in = [](int i, int n) { if (n == 1) return 0; while (i < 0 || i >= n) i = i < 0 ? -i : 2 * n - 2 - i; return i; }; Plane t(a.w, a.h, a.c), o(a.w, a.h, a.c);
    for (int y = 0; y < a.h; ++y) for (int x = 0; x < a.w; ++x) { float* q = t.at(x, y); for (int i = -r; i <= r; ++i) { const float f = k[std::abs(i)], *p = a.at(in(x + i, a.w), y); for (int c = 0; c < a.c; ++c) q[c] += p[c] * f; } }
    for (int y = 0; y < a.h; ++y) for (int i = -r; i <= r; ++i) { const float f = k[std::abs(i)]; const float* p = t.at(0, in(y + i, a.h)); float* q = o.at(0, y); for (int x = 0; x < a.w * a.c; ++x) q[x] += p[x] * f; }
    return o;
}
Plane smaller(const Plane& a, int n) { Plane o(a.w / n, a.h / n, a.c); const float f = 1.f / float(n * n); for (int y = 0; y < o.h * n; ++y) for (int x = 0; x < o.w * n; ++x) { const float* p = a.at(x, y); float* q = o.at(x / n, y / n); for (int c = 0; c < a.c; ++c) q[c] += p[c] * f; } return o; }
Plane larger(const Plane& a, int n) {   // bicubic
    const auto way = [n](int len, auto fn) { for (int i = 0; i < len * n; ++i) { const float u = (i + .5f) / n - .5f; const int k = int(std::floor(u)); const float t = u - k, q = -.5f; const auto near = [q](float x) { return (q + 2) * x * x * x - (q + 3) * x * x + 1; }; const auto far = [q](float x) { return q * x * x * x - 5 * q * x * x + 8 * q * x - 4 * q; };
        const float f[4] = {far(1 + t), near(t), near(1 - t), far(2 - t)}; for (int j = 0; j < 4; ++j) fn(i, std::clamp(k - 1 + j, 0, len - 1), f[j]); } };
    Plane t(a.w * n, a.h, a.c), o(a.w * n, a.h * n, a.c);
    for (int y = 0; y < a.h; ++y) way(a.w, [&](int x, int k, float f) { const float* p = a.at(k, y); float* q = t.at(x, y); for (int c = 0; c < a.c; ++c) q[c] += p[c] * f; });
    way(a.h, [&](int y, int k, float f) { const float* p = t.at(0, k); float* q = o.at(0, y); for (int x = 0; x < t.w * t.c; ++x) q[x] += p[x] * f; });
    return o;
}
// ---- one picture of the game
constexpr int B = 16;   // border, so the network sees what lies beyond the edge
enum class Alpha { none, cut, soft };
struct Picture { std::string key, second; Plane rgb, alpha, under; Alpha kind = Alpha::none; float gain = 1; bool wrap_x = false, wrap_y = false, drawing = false; int id = 0; };
Plane bordered(const Plane& a, bool wx, bool wy) { Plane o(a.w + 2 * B, a.h + 2 * B, a.c); const auto in = [](int i, int n, bool wrap) { return wrap ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); }; for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) std::copy_n(a.at(in(x - B, a.w, wx), in(y - B, a.h, wy)), a.c, o.at(x, y)); return o; }
bool make(Picture& p, const std::vector<uint8_t>& rgba, int w, int h, bool smooth) {
    p.rgb = Plane(w, h, 3); p.alpha = Plane(w, h, 1); int low = 255, top = 0; bool between = false;
    for (size_t i = 0; i < size_t(w) * h; ++i) { for (int c = 0; c < 3; ++c) p.rgb.v[i * 3 + c] = rgba[i * 4 + c]; const int a = rgba[i * 4 + 3]; p.alpha.v[i] = float(a); low = std::min(low, a); top = std::max(top, a); between |= a > 8 && a < 247; }
    if (!top) return false; p.kind = low >= 250 ? Alpha::none : smooth || between ? Alpha::soft : Alpha::cut;
    if (p.kind != Alpha::none) {   // colour under the holes: spread from what is seen, so no dark edge grows in
        p.under = p.rgb; std::vector<uint8_t> have(size_t(w) * h); const float seen = p.kind == Alpha::cut ? 127.f : 6.f; for (size_t i = 0; i < have.size(); ++i) have[i] = p.alpha.v[i] > seen;
        for (int n = 0; n < 24; ++n) { auto next = have; bool all = true; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const size_t i = size_t(y) * w + x; if (have[i]) continue; float s[3] = {}; int k = 0; for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) { const size_t j = size_t((y + dy + h) % h) * w + (x + dx + w) % w; if (have[j]) { ++k; for (int c = 0; c < 3; ++c) s[c] += p.rgb.v[j * 3 + c]; } } if (k) { for (int c = 0; c < 3; ++c) p.rgb.v[i * 3 + c] = s[c] / k; next[i] = 1; } else all = false; } have.swap(next); if (all) break; }
    }
    std::vector<float> light(size_t(w) * h); for (size_t i = 0; i < light.size(); ++i) light[i] = std::max({p.rgb.v[i * 3], p.rgb.v[i * 3 + 1], p.rgb.v[i * 3 + 2]}); const size_t at = std::min(light.size() - 1, size_t(double(light.size()) * .997)); std::nth_element(light.begin(), light.begin() + std::ptrdiff_t(at), light.end());
    p.gain = std::clamp(225 / std::max(1.f, light[at]), 1.f, 8.f); for (auto& v : p.rgb.v) v = std::min(255.f, v * p.gain);   // a dark picture is taken for noise: shown to the network in full light
    double inner = 0, ex = 0, ey = 0; for (int y = 0; y < h; ++y) for (int x = 0; x + 1 < w; ++x) for (int c = 0; c < 3; ++c) inner += std::abs(p.rgb.at(x, y)[c] - p.rgb.at(x + 1, y)[c]); inner = inner / (double(h) * (w - 1) * 3) + 1.5 * p.gain;
    for (int y = 0; y < h; ++y) for (int c = 0; c < 3; ++c) ex += std::abs(p.rgb.at(0, y)[c] - p.rgb.at(w - 1, y)[c]); for (int x = 0; x < w; ++x) for (int c = 0; c < 3; ++c) ey += std::abs(p.rgb.at(x, 0)[c] - p.rgb.at(x, h - 1)[c]); p.wrap_x = !p.drawing && ex / (h * 3) < inner * 2; p.wrap_y = !p.drawing && ey / (w * 3) < inner * 2; return true;
}
void png(const fs::path& path, const Plane& a) { std::vector<uint8_t> o(size_t(a.w) * a.h * 3); for (size_t i = 0; i < size_t(a.w) * a.h; ++i) for (int c = 0; c < 3; ++c) o[i * 3 + c] = uint8_t(std::clamp(a.v[i * a.c + (a.c == 3 ? c : 0)] + .5f, 0.f, 255.f)); if (!stbi_write_png(path.string().c_str(), a.w, a.h, 3, o.data(), a.w * 3)) throw std::runtime_error("cannot write " + path.string()); }
Plane png(const fs::path& path, int channels) { int w, h, n; std::unique_ptr<uint8_t, void (*)(void*)> d(stbi_load(path.string().c_str(), &w, &h, &n, 3), stbi_image_free); if (!d) return {}; Plane o(w, h, channels); for (size_t i = 0; i < size_t(w) * h; ++i) for (int c = 0; c < channels; ++c) o.v[i * channels + c] = d.get()[i * 3 + c]; return o; }
Plane inside(const Plane& a) { Plane o(a.w - 8 * B, a.h - 8 * B, a.c); for (int y = 0; y < o.h; ++y) std::copy_n(a.at(4 * B, y + 4 * B), size_t(o.w) * o.c, o.at(0, y)); return o; }
float deviation(const Plane& a) { double m = 0, s = 0; for (float v : a.v) m += v; m /= double(a.v.size()); for (float v : a.v) s += (v - m) * (v - m); return float(std::sqrt(s / double(a.v.size()))); }
Plane fine(const Plane& a, float s) { Plane g(a.w, a.h, 1); for (size_t i = 0; i < g.v.size(); ++i) { const auto q = [&](int c) { return std::clamp(a.v[i * 3 + c], 0.f, 255.f); }; g.v[i] = .299f * q(0) + .587f * q(1) + .114f * q(2); } const Plane b = blur(g, s); for (size_t i = 0; i < g.v.size(); ++i) g.v[i] -= b.v[i]; return g; }
std::vector<uint8_t> finish(const Picture& p, Plane b, Plane q, int& W, int& H) {
    const Plane a = bordered(p.rgb, p.wrap_x, p.wrap_y); const float kept = deviation(fine(smaller(b, 4), 1.5f)) / (deviation(fine(a, 1.5f)) + .5f), grain = p.drawing ? 0.f : std::clamp((.85f - kept) / .35f, 0.f, 1.f);   // 1: the network threw the picture's grain away
    for (const float k : {1.f, .6f}) {   // colour and light stay the game's; of its grain what the network lost, not the squares of the old compression
        Plane d = smaller(b, 4); for (size_t i = 0; i < d.v.size(); ++i) d.v[i] = a.v[i] - d.v[i]; const Plane soft = blur(d, 1.6f); const float part = (.12f + .43f * grain) * k; for (size_t i = 0; i < d.v.size(); ++i) d.v[i] = soft.v[i] + (d.v[i] - soft.v[i]) * part; const Plane up = larger(d, 4); for (size_t i = 0; i < b.v.size(); ++i) b.v[i] += up.v[i]; }
    if (grain > .05f) {   // one step finer: the picture's own grain at half and quarter size, as strong as the grain around it
        Plane det = blur(a, 2); for (size_t i = 0; i < det.v.size(); ++i) det.v[i] = a.v[i] - det.v[i]; Plane power(a.w, a.h, 1); for (size_t i = 0; i < power.v.size(); ++i) power.v[i] = (det.v[i * 3] * det.v[i * 3] + det.v[i * 3 + 1] * det.v[i * 3 + 1] + det.v[i * 3 + 2] * det.v[i * 3 + 2]) / 3; power = blur(power, 4); for (auto& v : power.v) v = std::sqrt(std::max(0.f, v)); const Plane amp = larger(power, 4); const float s = deviation(det) + .5f;
        const Plane half = larger(det, 2); const auto fold = [](int i, int n) { i %= 2 * n; return i < n ? i : 2 * n - 1 - i; };
        for (int y = 0; y < b.h; ++y) for (int x = 0; x < b.w; ++x) { const float *u = half.at(fold(x, half.w), fold(y, half.h)), *v = det.at(fold(x, det.w), fold(y, det.h)), f = amp.at(x, y)[0] / s * grain; for (int c = 0; c < 3; ++c) b.at(x, y)[c] += (u[c] * .42f + v[c] * .28f) * f; }
    }
    b = inside(b); W = b.w; H = b.h; if (p.kind != Alpha::none) { q = inside(q); if (p.kind == Alpha::cut) { q = blur(q, 1); for (auto& v : q.v) v = (v - 127.5f) * 1.6f + 127.5f; } else { const Plane d0 = smaller(q, 4); Plane d(d0.w, d0.h, 1); for (size_t i = 0; i < d.v.size(); ++i) d.v[i] = p.alpha.v[i] - d0.v[i]; const Plane up = larger(blur(d, 1.2f), 4); for (size_t i = 0; i < q.v.size(); ++i) q.v[i] += up.v[i]; } }
    if (p.kind != Alpha::none) {   // away from the edges the holes keep the game's own colour: some things are drawn without looking at the alpha
        const Plane near_by = blur(q, 3), old = larger(p.under, 4); for (size_t i = 0; i < q.v.size(); ++i) { const float k = std::clamp(near_by.v[i] / 24, 0.f, 1.f); for (int c = 0; c < 3; ++c) b.v[i * 3 + c] = b.v[i * 3 + c] * k + old.v[i * 3 + c] * p.gain * (1 - k); }
    }
    if (std::max(W, H) > 2048) { b = smaller(b, 2); if (p.kind != Alpha::none) q = smaller(q, 2); W = b.w; H = b.h; }
    std::vector<uint8_t> o(size_t(W) * H * 4); for (size_t i = 0; i < size_t(W) * H; ++i) { for (int c = 0; c < 3; ++c) o[i * 4 + c] = uint8_t(std::clamp(b.v[i * 3 + c] / p.gain + .5f, 0.f, 255.f)); o[i * 4 + 3] = p.kind == Alpha::none ? 255 : uint8_t(std::clamp(q.v[i] + .5f, 0.f, 255.f)); } return o;
}
void dds(const fs::path& path, std::vector<uint8_t> px, int w, int h, bool weighted) {
    std::vector<uint8_t> blocks; int mips = 0, tw = w, th = h;
    for (;; ++mips) {
        const int bw = (w + 3) / 4, bh = (h + 3) / 4; const size_t from = blocks.size(); blocks.resize(from + size_t(bw) * bh * 16); uint8_t block[64];
        for (int y = 0; y < bh; ++y) for (int x = 0; x < bw; ++x) { for (int i = 0; i < 16; ++i) std::memcpy(block + i * 4, &px[(size_t(std::min(y * 4 + i / 4, h - 1)) * w + std::min(x * 4 + i % 4, w - 1)) * 4], 4); uc::bc7_encode_block(block, &blocks[from + (size_t(y) * bw + x) * 16]); }
        if (w == 1 && h == 1) break; const int nw = std::max(1, w / 2), nh = std::max(1, h / 2); std::vector<uint8_t> n(size_t(nw) * nh * 4);
        for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) { uint32_t col[3] = {}, plain[3] = {}, al = 0; for (int k = 0; k < 4; ++k) { const uint8_t* p = &px[(size_t(std::min(2 * y + k / 2, h - 1)) * w + std::min(2 * x + k % 2, w - 1)) * 4]; for (int c = 0; c < 3; ++c) col[c] += p[c] * p[3], plain[c] += p[c]; al += p[3]; } uint8_t* o = &n[(size_t(y) * nw + x) * 4]; for (int c = 0; c < 3; ++c) o[c] = uint8_t(weighted && al ? (col[c] + al / 2) / al : (plain[c] + 2) / 4); o[3] = uint8_t((al + 2) / 4); }
        px.swap(n); w = nw; h = nh;
    }
    uint32_t head[37] = {}; head[0] = 0x20534444; head[1] = 124; head[2] = 0xA1007; head[3] = uint32_t(th); head[4] = uint32_t(tw); head[5] = uint32_t(((tw + 3) / 4) * ((th + 3) / 4) * 16); head[7] = uint32_t(mips + 1); head[19] = 32; head[20] = 4; head[21] = 0x30315844; head[27] = 0x401008; head[32] = 98; head[33] = 3; head[35] = 1;
    auto temp = path; temp += ".tmp"; { std::ofstream f(temp, std::ios::binary); f.write(reinterpret_cast<const char*>(head), sizeof head); f.write(reinterpret_cast<const char*>(blocks.data()), std::streamsize(blocks.size())); if (!f) throw std::runtime_error("the disk is full"); } fs::rename(temp, path);
}
template <class F> void all_cores(size_t n, unsigned cores, F fn) { std::atomic<size_t> next{0}; std::vector<std::thread> t; for (unsigned k = 0; k < std::min<size_t>(cores, n); ++k) t.emplace_back([&] { for (size_t i; (i = next++) < n;) fn(i); }); for (auto& x : t) x.join(); }
int run(const std::string& line) {
#ifdef _WIN32
    STARTUPINFOA s{}; s.cb = sizeof s; PROCESS_INFORMATION p{}; std::string l = line; if (!CreateProcessA(nullptr, l.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &s, &p)) return -1; WaitForSingleObject(p.hProcess, INFINITE); DWORD code = 1; GetExitCodeProcess(p.hProcess, &code); CloseHandle(p.hThread); CloseHandle(p.hProcess); return int(code);
#else
    return std::system((line + " >/dev/null 2>&1").c_str());
#endif
}
}
int main(int argc, char** argv) try {
    fs::path disc, esrgan, out, work; std::string only; size_t limit = SIZE_MAX; double batch = 14; bool ui = false, list = false; unsigned cores = std::max(2u, std::thread::hardware_concurrency()) - 1;
    for (int i = 1; i < argc; ++i) { const std::string a = argv[i]; const auto next = [&] { return i + 1 < argc ? argv[++i] : ""; }; if (a == "--disc") disc = next(); else if (a == "--esrgan") esrgan = next(); else if (a == "--out") out = next(); else if (a == "--work") work = next(); else if (a == "--only") only = next(); else if (a == "--limit") limit = size_t(std::atoll(next())); else if (a == "--batch") batch = std::atof(next()); else if (a == "--ui") ui = true; else if (a == "--list") list = true; else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; } }
    fs::create_directories(out); const fs::path in = work / "in", back = work / "back"; std::error_code ec; const auto clean = [&] { for (const auto& d : {in, back}) { fs::create_directories(d); for (const auto& f : fs::directory_iterator(d)) if (f.path().extension() == ".png") fs::remove(f.path(), ec); } }; if (!list) clean();
    std::vector<fs::path> files; for (const auto& f : fs::recursive_directory_iterator(disc)) {
        if (!f.is_regular_file()) continue; const auto e = f.path().extension().string(), n = f.path().generic_string(); if (!only.empty() && n.find(only) == std::string::npos) continue;
        const bool world = e == ".ppdb" || e == ".WCO" || e == ".arc", flat = e == ".tpl"; if (world || (ui && flat && n.find("/lens2/2d/n/") == std::string::npos)) files.push_back(f.path());   // 2d/n: the 4 : 3 pictures, never shown here
    }
    const auto rank = [](const fs::path& p) { const auto n = p.generic_string(); return (p.extension() == ".tpl" ? 4 : 0) + (n.find("/GE/") != n.npos || n.find("/FR/") != n.npos || n.find("/SP/") != n.npos || n.find("/IT/") != n.npos ? 2 : 0) + (n.find("ch000") == n.npos); };
    std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) { const int x = rank(a), y = rank(b); return x != y ? x < y : a < b; });
    std::set<std::string> known; for (const auto& f : fs::directory_iterator(out)) if (f.path().extension() == ".dds") known.insert(f.path().stem().string().substr(5));
    std::atomic<size_t> made{0}, lost{0}; size_t found = known.size(), looked = 0; const auto began = std::chrono::steady_clock::now(); std::future<void> finishing; int ids = 0; std::vector<Picture> now; double pixels = 0;
    const auto go = [&] {   // the card works on this batch while the processor finishes the last one
        if (now.empty()) return; auto set = std::make_shared<std::vector<Picture>>(std::move(now)); now.clear(); pixels = 0;
        all_cores(set->size(), cores, [&](size_t i) { const auto& p = (*set)[i]; const auto n = std::to_string(p.id); png(in / (n + ".png"), bordered(p.rgb, p.wrap_x, p.wrap_y)); if (p.kind != Alpha::none) png(in / (n + "a.png"), bordered(p.alpha, p.wrap_x, p.wrap_y)); });
#ifdef _WIN32
        const std::string exe = "realesrgan-ncnn-vulkan.exe";
#else
        const std::string exe = "realesrgan-ncnn-vulkan";
#endif
        const int code = run("\"" + (esrgan / exe).string() + "\" -i \"" + in.string() + "\" -o \"" + back.string() + "\" -n realesrgan-x4plus -s 4 -f png -m \"" + (esrgan / "models").string() + "\""); if (code) std::fprintf(stderr, "Real-ESRGAN ended with %d\n", code);
        for (const auto& f : fs::directory_iterator(in)) fs::remove(f.path(), ec); if (finishing.valid()) finishing.get();
        finishing = std::async(std::launch::async, [&, set] {
            all_cores(set->size(), cores, [&](size_t i) { auto& p = (*set)[i]; const auto n = std::to_string(p.id); const auto a = back / (n + ".png"), b = back / (n + "a.png"); try {
                Plane big = png(a, 3), al = p.kind != Alpha::none ? png(b, 1) : Plane{}; if (big.w != (p.rgb.w + 2 * B) * 4 || (p.kind != Alpha::none && al.w != big.w)) throw std::runtime_error("no answer from the network"); int w, h; auto px = finish(p, std::move(big), std::move(al), w, h);
                if (p.second.empty()) dds(out / ("tex1_" + p.key + ".dds"), std::move(px), w, h, true);
                else { auto q = px; for (size_t k = 0; k < px.size(); k += 4) { const uint8_t r = px[k], g = px[k + 1], bl = px[k + 2], x = px[k + 3]; px[k] = px[k + 1] = px[k + 2] = r; px[k + 3] = g; q[k] = q[k + 1] = q[k + 2] = bl; q[k + 3] = x; } dds(out / ("tex1_" + p.key + ".dds"), std::move(px), w, h, false); dds(out / ("tex1_" + p.second + ".dds"), std::move(q), w, h, false); }
                ++made; } catch (const std::exception& e) { ++lost; std::fprintf(stderr, "%s: %s\n", p.key.c_str(), e.what()); } fs::remove(a, ec); fs::remove(b, ec); });
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); std::printf("%zu made, %zu lost, file %zu of %zu, %.0f s\n", made.load(), lost.load(), looked, files.size(), s); std::fflush(stdout); });
    };
    for (const auto& file : files) {
        ++looked; if (size_t(ids) >= limit) break; Bytes b; try { b = read(file); } catch (const std::exception&) { continue; } const bool flat = file.extension() == ".tpl";
        for (size_t t = 0; t + 12 < b.size(); t += 4) {
            if (u32(b, t) != 0x0020AF30) continue; const size_t n = u32(b, t + 4), table = u32(b, t + 8); if (!n || n > 4096 || t + table + n * 8 > b.size()) continue;
            for (size_t k = 0; k < n && size_t(ids) < limit; ++k) {
                const size_t ih = t + u32(b, t + table + k * 8); size_t ph = u32(b, t + table + k * 8 + 4); if (ih == t || ih + 36 > b.size()) continue; const uint32_t h = u16(b, ih), w = u16(b, ih + 2), format = u32(b, ih + 4); const size_t data = t + u32(b, ih + 8); if (w < 32 || h < 32 || w > 1024 || h > 1024 || format > 14 || format == 7 || (format > 10 && format < 14) || format == 0 || format == 2 || format == 8 || format == 10) continue;
                const gx::TextureDesc d{w, h, gx::TextureFormat(format), 1}; const size_t size = gx::encoded_texture_size(d); if (data + size > b.size()) continue; const std::span<const std::byte> e{b.data() + data, size}; Picture p; std::vector<uint8_t> px;
                if (format == 9) {
                    if (!ph) continue; ph += t; if (ph + 12 > b.size()) continue; const size_t entries = u16(b, ph), at = t + u32(b, ph + 8); const auto pf = gx::PaletteFormat(std::min(u32(b, ph + 4), 2u)); const bool two_palettes = entries > 256 || b[ph + 3] == std::byte{1}; Bytes pal(1024); std::copy_n(b.begin() + std::ptrdiff_t(std::min(at, b.size())), std::min<size_t>(two_palettes ? 1024 : std::min<size_t>(1024, entries * 2), b.size() - std::min(at, b.size())), pal.begin());
                    const gx::PaletteView one{pf, {pal.data(), 512}}, two{pf, {pal.data() + 512, 512}}; p.key = gx::texture_key(d, e, one, false); if (p.key.empty()) continue; px = gx::decode_texture(d, e, one).levels[0].rgba;
                    if (two_palettes) { p.second = gx::texture_key(d, e, two, false); const auto q = gx::decode_texture(d, e, two).levels[0].rgba; for (size_t i = 0; i < px.size(); i += 4) { const uint8_t r = px[i], g = px[i + 3]; px[i] = r; px[i + 1] = g; px[i + 2] = q[i]; px[i + 3] = q[i + 3]; } }   // two palettes give one picture: red and green, then blue and alpha
                } else { p.key = gx::texture_key(d, e, {}, false); px = gx::decode_texture(d, e).levels[0].rgba; }
                if (p.key.find("_9cfaf57af5ac6e76") != std::string::npos || p.key.find("_01b20c30ac1d1754") != std::string::npos) continue;   // the film's grain is no picture
                if (!known.insert(p.key).second) continue; if (!p.second.empty()) known.insert(p.second); p.drawing = flat; if (!make(p, px, int(w), int(h), format != 14)) continue; p.id = ids++; ++found; if (list) { std::printf("%s %s %s\n", p.key.c_str(), p.second.empty() ? "-" : p.second.c_str(), file.filename().string().c_str()); continue; }
                pixels += double((w + 2 * B) * (h + 2 * B)) / 1e6 * (p.kind == Alpha::none ? 1 : 2); now.push_back(std::move(p)); if (pixels > batch) go();
            }
        }
    }
    if (!list) { go(); if (finishing.valid()) finishing.get(); clean(); } std::printf("done: %zu pictures, %zu made now, %zu lost\n", found, made.load(), lost.load()); return lost ? 1 : 0;
} catch (const std::exception& e) { std::fprintf(stderr, "pz2_hd: %s\n", e.what()); return 1; }
