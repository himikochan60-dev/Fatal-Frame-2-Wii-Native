#include <set>
#include <filesystem>
#include "texture_replacement.h"
#include "render_pixels.h"
#include <type_traits>
#include <cstddef>
#include "gx_stream.h"
#include "menu.h"
#include "gx_sprites.h"
#include <fstream>
#include "profile.h"
#include "vi.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace pz2 {
namespace {
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
float f(uint32_t v) { return std::bit_cast<float>(v); }
constexpr uint32_t kOne = 0x3F800000;
}
GxStream::GxStream(uint8_t* mem, gx::Packets* packets) : mem_(mem), packets_(packets),
    memory_{{reinterpret_cast<const std::byte*>(mem), 24u << 20}, {reinterpret_cast<const std::byte*>(mem + 0x10000000), 64u << 20}, {reinterpret_cast<const std::byte*>(mem + 0x20000000), 0x4000}},
    pi_(*this), cp_(*this), tlut_(0x100000) {
    for (int i = 0; i < 3; ++i) { xfmem_[i * 5] = kOne; xfmem_[60 * 4 + i * 5] = kOne; xfmem_[0x500 + 61 * 4 + i * 5] = kOne; xfmem_[0x400 + i * 4] = kOne; }
    bp_[0xF3] = 0x3F0000; bp_[0x41] = 0x18; bp_[0x4F] = 0; bp_[0x51] = 0xFFFFFF;
    for (int i = 0; i < 8; ++i) { xfreg_[0x40 + i] = uint32_t(5 + i) << 7; xfreg_[0x50 + i] = 61; }
    transforms_.loaded_rows.set(); transforms_.loaded_normal_rows.set();
}
const uint8_t* GxStream::phys(uint32_t a, size_t n) const {
    a &= 0x3FFFFFFF;
    if (a + n <= (24u << 20) || (a >= 0x10000000 && a - 0x10000000 + n <= (64u << 20))) return mem_ + a;
    return nullptr;
}
uint64_t GxStream::hash(uint32_t a, size_t n) const {
    const uint8_t* p = phys(a, n); if (!p) return 0;
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t v; std::memcpy(&v, p + i, 8); h = (h ^ v) * 1099511628211ull; h ^= h >> 29; }
    return h;
}
void GxStream::complain(const char* what, uint32_t a, uint32_t b) {
    ++stats.errors;
    if (said_[what]++ < 6) std::fprintf(stderr, "[gx-stream] %s %08X %08X\n", what, a, b);
}
void GxStream::Pi::write(uint32_t off, int size, uint32_t v) { RegFile::write(off, size, v); if (off >= 0xC && off < 0x18) s.relink(); }
void GxStream::Cp::write(uint32_t off, int size, uint32_t v) { RegFile::write(off, size, v); if (off >= 0x20 && off < 0x24) s.relink(); }
uint32_t GxStream::Cp::read(uint32_t off, int size) { return off == 0 && size == 2 ? 0x000C : RegFile::read(off, size); }   // the GPU has read everything and is idle
// The pipe feeds the GPU while both ends name the same buffer. GXBeginDisplayList points the CPU's end elsewhere: the bytes then go to memory.
void GxStream::relink() {
    const uint32_t cpu = pi_.RegFile::read(0xC, 4) & 0x3FFFFFE0, gpu = ((cp_.RegFile::read(0x22, 2) << 16) | cp_.RegFile::read(0x20, 2)) & 0x3FFFFFE0;
    linked_ = !cpu || !gpu || cpu == gpu; gathered_ = 0;
}
void GxStream::write(uint32_t, int size, uint32_t v) {
    stats.bytes += uint64_t(size);
    uint8_t b[4]; for (int i = 0; i < size; ++i) b[i] = uint8_t(v >> ((size - 1 - i) * 8));
    if (!linked_) {
        for (int i = 0; i < size; ++i) {
            gather_[gathered_++] = b[i];
            if (gathered_ < 32) continue;
            gathered_ = 0;
            uint32_t at = pi_.RegFile::read(0x14, 4), end = pi_.RegFile::read(0x10, 4) & 0x3FFFFFE0, to = at & 0x3FFFFFE0;
            if (phys(to, 32)) { std::memcpy(mem_ + to, gather_.data(), 32); gx::note_write_range(to | 0x80000000, 32); }
            if (to >= end) at = (pi_.RegFile::read(0xC, 4) & 0x3FFFFFE0) | 0x20000000; else at += 32;   // wrapped: the list did not fit
            pi_.RegFile::write(0x14, 4, at);
        }
        return;
    }
    { const size_t n = buffer_.size(); if (n + 4 > buffer_.capacity()) buffer_.reserve(std::max<size_t>(1u << 18, n * 2)); buffer_.resize(n + size_t(size)); uint8_t* const to = buffer_.data() + n; for (int i = 0; i < size; ++i) to[i] = b[i]; }
    if (buffer_.size() - head_ < need_) return;
    head_ += parse(buffer_.data() + head_, buffer_.size() - head_, 0);
    if (head_ == buffer_.size()) { buffer_.clear(); head_ = 0; }
    else if (head_ > 1u << 16) { buffer_.erase(buffer_.begin(), buffer_.begin() + ptrdiff_t(head_)); head_ = 0; }
}
size_t GxStream::parse(const uint8_t* p, size_t n, int depth) {
    size_t at = 0;
    const auto wants = [&](size_t bytes) { if (n - at >= bytes) return false; if (!depth) need_ = bytes; return true; };
    if (!depth) need_ = 1;
    while (at < n) {
        const uint8_t op = p[at];
        if (op == 0 || op == 0x48 || op == 0x44) { ++at; continue; }
        if (op == 0x08) { if (wants(6)) return at; cp_reg(p[at + 1], be32(p + at + 2)); at += 6; continue; }
        if (op == 0x61) { if (wants(5)) return at; bp(be32(p + at + 1)); at += 5; continue; }
        if (op == 0x10) {
            if (wants(5)) return at;
            const uint32_t h = be32(p + at + 1), count = ((h >> 16) & 15) + 1;
            if (wants(5 + count * 4)) return at;
            for (uint32_t i = 0; i < count; ++i) xf((h & 0xFFFF) + i, be32(p + at + 5 + i * 4));
            at += 5 + count * 4; continue;
        }
        if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
            if (wants(5)) return at;
            const uint32_t w = be32(p + at + 1), count = ((w >> 12) & 15) + 1; const auto& array = state_.arrays[12 + (op - 0x20) / 8];
            const uint8_t* s = phys(array.address + (w >> 16) * array.stride, count * 4);
            if (s) for (uint32_t i = 0; i < count; ++i) xf((w & 0xFFF) + i, be32(s + i * 4)); else complain("indexed load outside memory", array.address, w);
            at += 5; continue;
        }
        if (op == 0x40) {
            if (wants(9)) return at;
            const uint32_t a = be32(p + at + 1), size = be32(p + at + 5); at += 9; ++stats.lists;
            if (depth > 1) { complain("nested display list", a, size); continue; }
            const uint8_t* list = phys(a, size);
            if (!list) { complain("display list outside memory", a, size); continue; }
            const size_t used = parse(list, size, depth + 1);
            if (used != size) complain("display list ends inside a command", a, uint32_t(size - used));
            continue;
        }
        if (op >= 0x80 && op < 0xC0) {
            if (wants(3)) return at;
            const uint16_t count = uint16_t(p[at + 1] << 8 | p[at + 2]);
            const size_t size = count ? draw_size(op, count) : 0;
            if (wants(3 + size)) return at;
            if (count) draw(op, count, p + at + 3, size);
            at += 3 + size; continue;
        }
        complain("unknown command", op, uint32_t(at)); ++at;
    }
    return at;
}
void GxStream::cp_reg(uint8_t reg, uint32_t v) {
    uint32_t* at; bool state = true;
    if (reg >= 0xA0 && reg < 0xB0) { v &= 0x3FFFFFFF; at = &state_.arrays[reg - 0xA0].address; }
    else if (reg >= 0xB0 && reg < 0xC0) { auto& stride = state_.arrays[reg - 0xB0].stride; if (stride == uint8_t(v)) return; stride = uint8_t(v); state_dirty_ = true; return; }
    else if (reg == 0x30) { at = &matidx_[0]; state = false; }
    else if (reg == 0x40) { at = &matidx_[1]; state = false; }
    else if (reg == 0x50) at = &vcd_[0];
    else if (reg == 0x60) at = &vcd_[1];
    else if (reg >= 0x70 && reg < 0x78) at = &vat_[reg & 7][0];
    else if (reg >= 0x80 && reg < 0x88) at = &vat_[reg & 7][1];
    else if (reg >= 0x90 && reg < 0x98) at = &vat_[reg & 7][2];
    else return;
    if (*at == v) return;
    *at = v; if (state) state_dirty_ = true; else uniform_dirty_ = xf_dirty_ = true;
}
void GxStream::xf(uint32_t reg, uint32_t v) {
    if (reg < 0x680) { if (xfmem_[reg] != v) { xfmem_[reg] = v; xf_dirty_ = true; uniform_dirty_ = true; } }
    else if (reg >= 0x1000 && reg < 0x1060) {
        const uint32_t i = reg - 0x1000; if (xfreg_[i] == v) return;
        xfreg_[i] = v; uniform_dirty_ = true;
        if (i >= 0x1A && i < 0x20) state_dirty_ = true;
        if (i >= 0x20 && i < 0x27) xf_dirty_ = true;
        if (i == 0x18) { matidx_[0] = v; xf_dirty_ = true; }
        if (i == 0x19) matidx_[1] = v;
    }
}
void GxStream::bp(uint32_t word) {
    const uint32_t reg = word >> 24;
    if (reg == 0xFE) { bp_mask_ = word & 0xFFFFFF; return; }
    const uint32_t old = bp_[reg], v = (old & ~bp_mask_) | (word & bp_mask_ & 0xFFFFFF); bp_mask_ = 0xFFFFFF;
    if (reg >= 0xE0 && reg <= 0xE7) {   // the same address holds the colour registers and the constants
        const uint32_t id = (reg - 0xE0) / 2; const bool konst = v & 0x800000;
        const auto part = [&](unsigned shift) { const uint32_t raw = (v >> shift) & 0x7FF; return (konst ? float(raw & 255) : float(int32_t(raw << 21) >> 21)) / 255.f; };
        auto& target = konst ? uniforms_.konst[id] : uniforms_.registers[id];
        const auto before = target;
        if (reg & 1) { target[2] = part(0); target[1] = part(12); } else { target[0] = part(0); target[3] = part(12); }
        if (target != before) uniform_dirty_ = true;
        return;
    }
    bp_[reg] = v;
    switch (reg) {
    case 0x52: copy(v); return;
    case 0x64: return;
    case 0x65: {
        const uint32_t from = (bp_[0x64] & 0xFFFFFF) << 5, to = (v & 0x3FF) << 9, size = (v & 0x1FFC00) >> 5;
        if (const uint8_t* s = phys(from, size); s && to + size <= tlut_.size()) std::memcpy(tlut_.data() + to, s, size); else complain("palette outside memory", from, size);
        texture_dirty_ = true; return;
    }
    case 0x66: texture_dirty_ = true; return;   // texture cache invalidated: the guest changed texels
    case 0x45: case 0x47: case 0x48: return;     // draw done and tokens (src/stubs.cpp answers the SDK calls)
    }
    if (old == v) return;
    if (reg >= 0x80 && reg < 0xC0) texture_dirty_ = true;
    else if (reg == 0x00) state_dirty_ = uniform_dirty_ = true;
    else if (reg == 0x20 || reg == 0x21 || reg == 0x59) state_dirty_ = true;
    else uniform_dirty_ = true;
}
void GxStream::refresh_state() {
    state_dirty_ = false; auto& r = state_;
    r.cull = uint8_t((bp_[0] >> 14) & 3);
    const float sx = f(xfreg_[0x1A]), sy = f(xfreg_[0x1B]), sz = f(xfreg_[0x1C]), ox = f(xfreg_[0x1D]), oy = f(xfreg_[0x1E]), oz = f(xfreg_[0x1F]);
    const float w = sx * 2, h = -sy * 2;
    if (std::isfinite(w) && std::isfinite(h) && w > 0 && h > 0) {
        const float farz = std::clamp(oz / 16777215.f, 0.f, 1.f), nearz = std::clamp((oz - sz) / 16777215.f, 0.f, 1.f);
        r.viewport = std::array<float, 6>{ox - 342 - sx, oy - 342 + sy, w, h, nearz, farz};
    }
    if (bp_[0x20] || bp_[0x21]) {
        const int left = int((bp_[0x20] >> 12) & 2047) - 342, top = int(bp_[0x20] & 2047) - 342, right = int((bp_[0x21] >> 12) & 2047) - 342, bottom = int(bp_[0x21] & 2047) - 342;
        r.scissor = right >= left && bottom >= top ? std::array<int32_t, 4>{left, top, right - left + 1, bottom - top + 1} : std::array<int32_t, 4>{0, 0, 0, 0};
    }
    const uint32_t low = vcd_[0], high = vcd_[1];
    for (size_t i = 0; i < 9; ++i) r.descriptors[i] = low & (1u << i) ? gx::Mode::direct : gx::Mode::none;
    for (size_t i = 0; i < 4; ++i) r.descriptors[9 + i] = gx::Mode((low >> (9 + i * 2)) & 3);
    for (size_t i = 0; i < 8; ++i) r.descriptors[13 + i] = gx::Mode((high >> (i * 2)) & 3);
    for (size_t vat = 0; vat < 8; ++vat) {
        const uint32_t a = vat_[vat][0], b = vat_[vat][1], c = vat_[vat][2]; auto& formats = r.formats[vat];
        formats[9] = {gx::Type((a >> 1) & 7), uint8_t(2 + (a & 1)), uint8_t((a >> 4) & 31)};
        formats[10] = {gx::Type((a >> 10) & 7), uint8_t((a & 512) ? 9 : 3), 0, gx::Color::rgba8, bool(a >> 31)};
        formats[11].color = gx::Color((a >> 14) & 7); formats[12].color = gx::Color((a >> 18) & 7);
        const auto tex = [&](size_t attr, uint32_t word, unsigned bit, uint32_t frac) { formats[attr] = {gx::Type((word >> (bit + 1)) & 7), uint8_t(1 + ((word >> bit) & 1)), uint8_t(frac & 31)}; };
        tex(13, a, 21, a >> 25); tex(14, b, 0, b >> 4); tex(15, b, 9, b >> 13); tex(16, b, 18, b >> 22); tex(17, b, 27, c); tex(18, c, 5, c >> 9); tex(19, c, 14, c >> 18); tex(20, c, 23, c >> 27);
    }
}
void GxStream::refresh_uniforms() {
    uniform_dirty_ = false; auto& u = uniforms_; auto& m = material_;
    const uint32_t gen = bp_[0];
    m.stages = ((gen >> 10) & 15) + 1;
    u.pixel = {bp_[0xF3], bp_[0x40] & 31, bp_[0x42] & 511, xfreg_[0x09] & 3};
    const auto rgba = [](uint32_t v) { return std::array<float, 4>{float(v >> 24) / 255.f, float((v >> 16) & 255) / 255.f, float((v >> 8) & 255) / 255.f, float(v & 255) / 255.f}; };
    for (int i = 0; i < 2; ++i) { u.ambient[i] = rgba(xfreg_[0x0A + i]); u.materials[i] = rgba(xfreg_[0x0C + i]); }
    for (int i = 0; i < 4; ++i) u.channels[i] = xfreg_[0x0E + i];
    for (int i = 0; i < 4; ++i) m.swaps[i] = uint8_t((bp_[0xF6 + i * 2] & 15) | ((bp_[0xF7 + i * 2] & 15) << 4));
    const bool indirect = (gen >> 16) & 7;
    for (uint32_t i = 0; i < 16; ++i) {
        auto& s = m.stage[i];
        if (i >= m.stages) { s = {}; u.ind_cmd[i] = 0; continue; }
        s.color = bp_[0xC0 + i * 2]; s.alpha = bp_[0xC1 + i * 2];
        s.order = (bp_[0x28 + i / 2] >> ((i % 2) * 12)) & 0xFFF; s.konst = (bp_[0xF6 + i / 2] >> (4 + (i % 2) * 10)) & 1023;
        s.indirect = u.ind_cmd[i] = indirect ? bp_[0x10 + i] : 0;
    }
    for (int i = 0; i < 9; ++i) u.indirect[i] = bp_[0x06 + i];
    u.indirect[9] = bp_[0x27]; u.indirect[10] = bp_[0x25]; u.indirect[11] = bp_[0x26];
    for (int i = 0; i < 5; ++i) u.fog[i] = bp_[0xEE + i];
    const auto row = [&](uint32_t base) { std::array<float, 4> v; for (int k = 0; k < 4; ++k) v[k] = f(xfmem_[base + k]); return v; };
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t g = xfreg_[0x40 + i], sel = (matidx_[i < 4 ? 0 : 1] >> (i < 4 ? 6 + i * 6 : (i - 4) * 6)) & 63, post = xfreg_[0x50 + i] & 63;
        u.tex_gens[i] = g; u.tex_posts[i] = xfreg_[0x50 + i];
        const bool dual = xfreg_[0x12] & 1;
        for (uint32_t k = 0; k < 3; ++k) {
            u.tex_rows[i * 3 + k] = k == 2 && !(g & 2) ? std::array<float, 4>{0, 0, 1, 0} : row(std::min(sel + k, 63u) * 4);
            u.post_rows[i * 3 + k] = dual ? row(0x500 + std::min(post + k, 63u) * 4) : std::array<float, 4>{float(k == 0), float(k == 1), float(k == 2), 0};
        }
        if (!dual) u.tex_posts[i] = 61;
    }
    for (int i = 0; i < 8; ++i) {
        const uint32_t* l = &xfmem_[0x600 + i * 16]; auto& t = u.lights[i];
        for (int k = 0; k < 4; ++k) t.color[k] = float((l[3] >> (24 - k * 8)) & 255);
        const auto vec = [&](int at) { return std::array<float, 4>{f(l[at]), f(l[at + 1]), f(l[at + 2]), 0}; };
        t.cosine = vec(4); t.distance = vec(7); t.position = vec(10); t.direction = vec(13);
    }
    const uint32_t w = bp_[0x41];
    blend_ = {uint8_t(w & 0x800 ? 3 : w & 1 ? 1 : w & 2 ? 2 : 0), uint8_t((w >> 8) & 7), uint8_t((w >> 5) & 7), uint8_t((w >> 12) & 15), bool(w & 8), bool(w & 16) && (bp_[0x43] & 7) != 0};   // an RGB8 frame buffer has no alpha: it reads as 1
}
std::shared_ptr<const gx::TexturePixels> GxStream::texture(unsigned map) {
    const uint32_t bank = map < 4 ? 0x80 + map : 0xA0 + map - 4;
    const uint32_t mode0 = bp_[bank], mode1 = bp_[bank + 4], image0 = bp_[bank + 8], address = (bp_[bank + 0x14] & 0xFFFFFF) << 5, tlut = bp_[bank + 0x18];
    const uint32_t w = (image0 & 1023) + 1, h = ((image0 >> 10) & 1023) + 1, format = (image0 >> 20) & 15;
    if (!address) return {};
    if (auto found = copies_.find(address); found != copies_.end()) {
        if (hash(address, found->second.size) == found->second.hash) return found->second.pixels;
        copies_.erase(found);   // the CPU has written a texture of its own there since
    }
    gx::TextureDesc desc{w, h, gx::TextureFormat(format), 1};
    if (format == 7 || (format > 10 && format != 14)) { complain("texture format", format, address); return {}; }
    if ((mode0 >> 5) & 3) desc.levels = uint8_t(std::min<uint32_t>(((mode1 >> 8) & 255) / 16 + 1, uint32_t(std::bit_width(std::max(w, h)))));
    const size_t size = gx::encoded_texture_size(desc); const uint8_t* s = phys(address, size);
    if (!s) { complain("texture outside memory", address, uint32_t(size)); return {}; }
    gx::PaletteView palette;
    if (format >= 8 && format <= 10) {
        const size_t at = (tlut & 0x3FF) << 9, bytes = format == 8 ? 32 : format == 9 ? 512 : 32768;
        palette = {gx::PaletteFormat(std::min((tlut >> 10) & 3, 2u)), {reinterpret_cast<const std::byte*>(tlut_.data() + at), std::min(bytes, tlut_.size() - at)}};
    }
    auto pixels = cache_.snapshot(address | 0x80000000, desc, {reinterpret_cast<const std::byte*>(s), size}, palette);
    if (!dump_textures.empty() && w >= 32 && h >= 32) {   // the HD set is made from these, on the player's own PC
        static std::set<std::string> done; auto base = desc; base.levels = 1; const std::string key = gx::texture_key(base, {reinterpret_cast<const std::byte*>(s), gx::encoded_texture_size(base)}, palette, false);
        if (done.insert(key).second) { pixels->wait(); if (!pixels->bc7 && !pixels->levels.empty() && !pixels->levels[0].rgba.empty()) { std::filesystem::create_directories(dump_textures); const uint32_t head[2] = {pixels->levels[0].width, pixels->levels[0].height}; std::ofstream o(std::filesystem::path(dump_textures) / ("tex1_" + key + ".rgba"), std::ios::binary); o.write(reinterpret_cast<const char*>(head), 8); o.write(reinterpret_cast<const char*>(pixels->levels[0].rgba.data()), std::streamsize(pixels->levels[0].rgba.size())); } }
    }
    return pixels;
}
const GxStream::Plan& GxStream::plan(uint8_t vat) {
    Plan& plan = plans_[vat]; if (plan.made) return plan;
    plan = {}; plan.made = true; plan.good = true; const auto& formats = state_.formats[vat];
    static constexpr uint8_t kScalar[] = {1, 1, 2, 2, 4}, kColor[] = {2, 3, 4, 2, 3, 4};
    for (size_t a = 0; a < 21; ++a) {
        const auto mode = state_.descriptors[a]; if (mode == gx::Mode::none) continue;
        const auto& f = formats[a]; Field d{}; d.mode = uint8_t(mode);
        if (f.normal_index3 || (a < 9 && mode != gx::Mode::direct) || f.fraction > 31) { plan.good = false; return plan; }
        if (a < 9) { d.kind = 16; d.components = d.bytes = 1; d.offset = uint16_t(a ? offsetof(gx::Vertex, texture_matrix) + a - 1 : offsetof(gx::Vertex, position_matrix)); }
        else if (a == 11 || a == 12) { d.kind = uint8_t(8 + unsigned(f.color)); d.components = 1; d.bytes = kColor[unsigned(f.color)]; d.offset = uint16_t(offsetof(gx::Vertex, color) + (a - 11) * 4); }
        else {
            d.kind = uint8_t(f.type); d.components = f.components; d.bytes = uint8_t(kScalar[unsigned(f.type)] * f.components);
            d.scale = std::ldexp(1.f, -int(a == 10 ? (f.type == gx::Type::s8 ? 6 : f.type == gx::Type::s16 ? 14 : 0) : f.fraction));
            d.offset = uint16_t(a == 9 ? offsetof(gx::Vertex, position) : a == 10 ? offsetof(gx::Vertex, normal) : offsetof(gx::Vertex, texcoord) + (a - 13) * 8);
            if (a == 9 ? d.components > 3 : a == 10 ? d.components > 9 : d.components > 2) { plan.good = false; return plan; }
        }
        if (mode == gx::Mode::direct) plan.vertex += d.bytes;
        else {
            const auto& array = state_.arrays[a - 9]; plan.vertex += mode == gx::Mode::index8 ? 1 : 2;
            const uint32_t at = array.address & 0x3FFFFFFF, end = at < 0x10000000 ? 0x01800000u : 0x14000000u;
            if (!array.address || !array.stride || at + d.bytes > end || !phys(at, d.bytes)) { plan.good = false; return plan; }
            d.base = phys(at, d.bytes); d.stride = array.stride; d.count = (end - at - d.bytes) / array.stride + 1;
        }
        plan.fields[plan.used++] = d;
    }
    return plan;
}
namespace {
uint8_t widen(uint32_t v, unsigned bits) { return uint8_t((v << (8 - bits)) | (v >> (2 * bits - 8))); }
template <int Kind> inline float number(const uint8_t* p) {
    if constexpr (Kind == 0) return float(p[0]); else if constexpr (Kind == 1) return float(int8_t(p[0]));
    else if constexpr (Kind == 2) return float(uint16_t(p[0] << 8 | p[1])); else if constexpr (Kind == 3) return float(int16_t(uint16_t(p[0] << 8 | p[1])));
    else return std::bit_cast<float>(uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]);
}
}
// The strip's vertices and triangles appended to the last draw. False (nothing changed) when the slow path has to answer.
bool GxStream::join(uint8_t op, uint16_t count, const uint8_t* data) {
    const Plan& plan = this->plan(op & 7); if (!plan.good) return false;
    size_t at = 0;
    for (size_t k = 0; k < plan.used; ++k) {   // every index first: an address outside memory is the slow path's error
        const Field& d = plan.fields[k];
        if (d.mode == 2) { for (uint32_t i = 0; i < count; ++i) if (data[i * plan.vertex + at] >= d.count) return false; at += 1; }
        else if (d.mode == 3) { for (uint32_t i = 0; i < count; ++i) { const uint8_t* p = data + i * plan.vertex + at; if (uint32_t(p[0] << 8 | p[1]) >= d.count) return false; } at += 2; }
        else at += d.bytes;
    }
    auto& last = draws_.back(); const uint32_t base = uint32_t(last.vertices.size());
    if (last.vertices.capacity() < size_t(base) + count) {   // room for as many corners as the draw at this place had in the last pictures: growing copies them all again
        const size_t at_draw = draw_count_ - 1, seen = at_draw < sizes_.size() ? sizes_[at_draw] : 0, want = std::max<size_t>({size_t(base) + count, std::min<size_t>(seen + 64, 66000), size_t(base) * 2, 64});
        last.vertices.reserve(want); last.indices.reserve(want * 3);
    }
    last.vertices.resize(size_t(base) + count); gx::Vertex* const out = last.vertices.data() + base; at = 0;
    for (size_t k = 0; k < plan.used; ++k) {
        const Field& d = plan.fields[k]; const uint8_t* in = data + at; uint8_t* to = reinterpret_cast<uint8_t*>(out) + d.offset; at += d.mode == 1 ? d.bytes : d.mode == 2 ? 1 : 2;
        const auto source = [&](const uint8_t* p) { return d.mode == 1 ? p : d.mode == 2 ? d.base + size_t(p[0]) * d.stride : d.base + size_t(p[0] << 8 | p[1]) * d.stride; };
        const auto each = [&](auto fn) { for (uint32_t i = 0; i < count; ++i, in += plan.vertex, to += sizeof(gx::Vertex)) fn(source(in), to); };
        const auto numbers = [&](auto kind) {
            constexpr int K = decltype(kind)::value; constexpr int size = K < 2 ? 1 : K < 4 ? 2 : 4; const int n = d.components; const float scale = d.scale;
            each([n, scale](const uint8_t* s, uint8_t* t) { auto* f = reinterpret_cast<float*>(t); for (int c = 0; c < n; ++c) f[c] = number<K>(s + c * size) * scale; });
        };
        switch (d.kind) {
        case 0: numbers(std::integral_constant<int, 0>{}); break; case 1: numbers(std::integral_constant<int, 1>{}); break; case 2: numbers(std::integral_constant<int, 2>{}); break;
        case 3: numbers(std::integral_constant<int, 3>{}); break; case 4: numbers(std::integral_constant<int, 4>{}); break;
        case 8: each([](const uint8_t* s, uint8_t* t) { const uint32_t v = s[0] << 8 | s[1]; t[0] = widen((v >> 11) & 31, 5); t[1] = widen((v >> 5) & 63, 6); t[2] = widen(v & 31, 5); t[3] = 255; }); break;
        case 9: case 10: each([](const uint8_t* s, uint8_t* t) { t[0] = s[0]; t[1] = s[1]; t[2] = s[2]; t[3] = 255; }); break;
        case 11: each([](const uint8_t* s, uint8_t* t) { t[0] = uint8_t((s[0] >> 4) * 17); t[1] = uint8_t((s[0] & 15) * 17); t[2] = uint8_t((s[1] >> 4) * 17); t[3] = uint8_t((s[1] & 15) * 17); }); break;
        case 12: each([](const uint8_t* s, uint8_t* t) { const uint32_t v = s[0] << 16 | s[1] << 8 | s[2]; t[0] = widen((v >> 18) & 63, 6); t[1] = widen((v >> 12) & 63, 6); t[2] = widen((v >> 6) & 63, 6); t[3] = widen(v & 63, 6); }); break;
        case 13: each([](const uint8_t* s, uint8_t* t) { std::memcpy(t, s, 4); }); break;
        default: each([](const uint8_t* s, uint8_t* t) { *t = *s; }); break;
        }
    }
    auto& ix = last.indices; const size_t from = ix.size(); const uint8_t kind = op & 0xF8;
    ix.resize(from + (kind == 0x80 ? count / 4 * 6u : kind == 0x90 ? count : (count - 2) * 3u)); uint32_t* t = ix.data() + from;
    if (kind == 0x80) for (uint32_t i = 0; i < count; i += 4) { *t++ = base + i; *t++ = base + i + 1; *t++ = base + i + 2; *t++ = base + i; *t++ = base + i + 2; *t++ = base + i + 3; }
    else if (kind == 0x90) for (uint32_t i = 0; i < count; ++i) *t++ = base + i;
    else if (kind == 0x98) for (uint32_t i = 2; i < count; ++i) { *t++ = base + i - (i & 1 ? 1 : 2); *t++ = base + i - (i & 1 ? 2 : 1); *t++ = base + i; }
    else for (uint32_t i = 2; i < count; ++i) { *t++ = base; *t++ = base + i - 1; *t++ = base + i; }
    return true;
}
// Lines and points as triangles of the width the game asked for (sixths of a console pixel): D3D12 has no points, and its lines are one pixel thin at any resolution.
void GxStream::thicken(gx::DrawPacket& d) const {
    const bool points = d.primitive == 0xB8; const auto& view = *state_.viewport; const float size = float(bp_[0x22] >> (points ? 8 : 0) & 255) / 12.f;   // half the width
    const float p0 = f(xfreg_[0x20]), p1 = f(xfreg_[0x21]), p2 = f(xfreg_[0x22]), p3 = f(xfreg_[0x23]); const bool flat = xfreg_[0x26] != 0, indexed = d.state->descriptors[0] != gx::Mode::none;
    std::vector<gx::Vertex> in, out; in.swap(d.vertices); std::vector<uint32_t> pairs, ix; pairs.swap(d.indices);
    const auto& rows = d.transforms->position_rows; static constexpr float kOffset[8] = {0, 1 / 16.f, 1 / 8.f, 1 / 4.f, 1 / 2.f, 1, 1, 1}; const float shift = kOffset[bp_[0x22] >> 19 & 7];
    struct Seen { float x, y, w; };
    const auto see = [&](const gx::Vertex& v) { const size_t r = std::min<size_t>(indexed ? v.position_matrix : d.transforms->current, 61); float q[3]; for (int k = 0; k < 3; ++k) q[k] = rows[r + k][0] * v.position[0] + rows[r + k][1] * v.position[1] + rows[r + k][2] * v.position[2] + rows[r + k][3];
        const float w = flat ? 1 : -q[2]; return Seen{(p0 * q[0] + p1 * (flat ? 1 : q[2])) / w * view[2] / 2, (p2 * q[1] + p3 * (flat ? 1 : q[2])) / w * view[3] / 2, w}; };
    const auto moved = [&](gx::Vertex v, const Seen& at, float px, float py) {   // the corner px, py console pixels away, back in the model's own space
        const size_t r = std::min<size_t>(indexed ? v.position_matrix : d.transforms->current, 61); const auto &a = rows[r], &b = rows[r + 1], &c = rows[r + 2]; const float x = px * 2 / view[2] * at.w / p0, y = py * 2 / view[3] * at.w / p2;
        const float det = a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]); if (std::abs(det) < 1e-20f) return v;
        v.position[0] += ((b[1] * c[2] - b[2] * c[1]) * x + (a[2] * c[1] - a[1] * c[2]) * y) / det; v.position[1] += ((b[2] * c[0] - b[0] * c[2]) * x + (a[0] * c[2] - a[2] * c[0]) * y) / det; v.position[2] += ((b[0] * c[1] - b[1] * c[0]) * x + (a[1] * c[0] - a[0] * c[1]) * y) / det; return v; };
    const auto quad = [&] { const uint32_t n = uint32_t(out.size()) - 4; ix.insert(ix.end(), {n, n + 1, n + 2, n, n + 2, n + 3}); };
    if (points) for (const auto& v : in) { const Seen at = see(v); if (!(at.w > 0)) continue;
        for (int k = 0; k < 4; ++k) { const float cx = k == 1 || k == 2 ? 1.f : -1.f, cy = k < 2 ? 1.f : -1.f; auto q = moved(v, at, cx * size, cy * size); for (int t = 0; t < 8; ++t) if (bp_[0x30 + t * 2] >> 19 & 1) { q.texcoord[t][0] += cx > 0 ? shift : 0; q.texcoord[t][1] += cy < 0 ? shift : 0; } out.push_back(q); }
        quad(); }
    else for (size_t k = 0; k + 1 < pairs.size(); k += 2) { const auto &u = in[pairs[k]], &v = in[pairs[k + 1]]; const Seen a = see(u), b = see(v); if (!(a.w > 0) || !(b.w > 0)) continue;
        float dx = b.x - a.x, dy = b.y - a.y; const float n = std::hypot(dx, dy); if (n > 1e-6f) { dx *= size / n; dy *= size / n; } else { dx = size; dy = 0; }
        out.push_back(moved(u, a, -dy, dx)); out.push_back(moved(v, b, -dy, dx)); out.push_back(moved(v, b, dy, -dx)); out.push_back(moved(u, a, dy, -dx)); quad(); }
    d.vertices.swap(out); d.indices.swap(ix); d.primitive = 0x90; d.state.edit().cull = 0;
}
size_t GxStream::draw_size(uint8_t op, uint16_t count) {
    if (state_dirty_) { refresh_state(); state_changed_ = true; for (auto& p : plans_) p.made = false; }
    const uint8_t kind = op & 0xF8;
    if (const Plan& p = plan(op & 7); p.good && (kind == 0x98 || kind == 0xA0 ? count >= 3 : kind == 0x80 ? count % 4 == 0 : kind == 0x90 && count % 3 == 0)) return p.vertex * count;
    return gx::encoded_draw_size(state_, kind, op & 7, count, 0);
}
void GxStream::draw(uint8_t op, uint16_t count, const uint8_t* data, size_t size) {
    ++stats.draws; stats.vertices += count;
    if (!packets_) return;
    try {
        // Nothing changed since the last draw: its triangles join that draw (the game sends a model as thousands of short strips).
        const bool triangles = (op & 0xF8) < 0xA8, joins = triangles && merge_ && !state_changed_ && !uniform_dirty_ && !xf_dirty_ && !texture_dirty_ && (op & 7) == merge_vat_ && !draws_.empty() && !frame_dump && !(xfreg_[0x26] && (narrow_ < 1 || sight_made_ != 1)) && draws_.back().vertices.size() < 60000;
        state_changed_ = false;
        if (joins && join(op, count, data)) { ++stats.joined; return; }
        if (frame_dump && ((state_.scissor && (*state_.scissor)[2] <= 0) || (bp_[0] >> 14 & 3) == 3)) std::fprintf(stderr, "[tex skipped] op %02X n %u scissor %d gen %06X\n", op, count, state_.scissor ? int((*state_.scissor)[2]) : -1, bp_[0]);
        if (state_.scissor && (*state_.scissor)[2] <= 0) return;
        if ((bp_[0] >> 14 & 3) == 3 && (op & 0xF8) < 0xA8) return;   // both sides culled
        if (uniform_dirty_) refresh_uniforms();
        if (xf_dirty_) {
            xf_dirty_ = false; auto& t = transforms_;
            for (int r = 0; r < 64; ++r) for (int k = 0; k < 4; ++k) t.position_rows[r][k] = f(xfmem_[r * 4 + k]);
            for (int r = 0; r < 32; ++r) for (int k = 0; k < 3; ++k) t.normal_rows[r][k] = t.normal_rows[r + 32][k] = f(xfmem_[0x400 + r * 3 + k]);
            t.current = matidx_[0] & 63;
            std::array<float, 6> p; for (int i = 0; i < 6; ++i) p[i] = f(xfreg_[0x20 + i]);
            t.projection = gx::make_projection(p, xfreg_[0x26]);
        }
        gx::Vertices vertices(memory_);
        vertices.begin(gx::share(shared_state_, state_), op & 0xF8, op & 7, count, 0, 0);
        vertices.write_attribute(0, {reinterpret_cast<const std::byte*>(data), size});
        auto packet = vertices.take_draw();
        if (joins) {
            auto& last = draws_.back(); const uint32_t base = uint32_t(last.vertices.size());
            last.vertices.insert(last.vertices.end(), packet.vertices.begin(), packet.vertices.end());
            const size_t from = last.indices.size(); last.indices.insert(last.indices.end(), packet.indices.begin(), packet.indices.end());
            for (size_t i = from; i < last.indices.size(); ++i) last.indices[i] += base;
            ++stats.joined; return;
        }
        merge_ = triangles; merge_vat_ = op & 7;
        packet.transforms = gx::share(shared_transforms_, transforms_); packet.uniforms = gx::share(shared_uniforms_, uniforms_);
        packet.material = material_; packet.blend = blend_;
        if (!triangles) { static bool told[8] = {}; if (!told[op >> 3 & 7]) { told[op >> 3 & 7] = true; std::fprintf(stderr, "[gx] first %s, %u of them, width %u / 6\n", (op & 0xF8) == 0xB8 ? "points" : "lines", count, bp_[0x22] >> ((op & 0xF8) == 0xB8 ? 8 : 0) & 255); } if (state_.viewport) thicken(packet); if (packet.indices.empty()) return; }
        if (gx::has_texture_matrix_index(state_)) {
            auto bank = std::make_shared<gx::TextureBank>();
            for (size_t id = 0; id < 62; ++id) for (size_t k = 0; k < 3; ++k) for (size_t j = 0; j < 4; ++j) bank->rows[id * 3 + k][j] = f(xfmem_[(id + k) * 4 + j]);
            packet.texture_bank = bank;
        }
        uint32_t used = 0;
        for (uint32_t i = 0; i < material_.stages; ++i) {
            const auto& s = material_.stage[i];
            if (s.order & 64) used |= 1u << (s.order & 7);
            if (uniforms_.ind_cmd[i]) used |= 1u << ((uniforms_.indirect[9] >> ((uniforms_.ind_cmd[i] & 3) * 6)) & 7);
        }
        if (texture_dirty_) { bound_ = {}; texture_dirty_ = false; }
        for (unsigned map = 0; map < 8; ++map) if (used & (1u << map)) {
            if (!bound_[map]) bound_[map] = texture(map);
            if (map) packet.texture_maps[map - 1] = bound_[map]; else packet.texture = bound_[0];
            const uint32_t mode = bp_[map < 4 ? 0x80 + map : 0xA0 + map - 4]; packet.texture_wrap[map] = uint8_t(mode);
            if ((mode & 3) == 3 || (mode >> 2 & 3) == 3) packet.texture_wrap[map] &= 0xF0;
        }
        if (bp_[0xF5] & 12 && used && bound_[std::countr_zero(used)]->gpu_only && bound_[std::countr_zero(used)]->channels >= gx::TextureChannels::depth8) packet.depth_texture = {bp_[0xF4] & 0xFFFFFF, bp_[0xF5] & 15};   // depth from a texture: the renderer lays it down after the quad
        // The game works out its glow in the corner of the picture and leaves the nearest depth there; the backdrop of a photograph then fails in that corner and a small square of the scene stays visible. Its first scratch square goes to the back instead.
        if (xfreg_[0x26] && packet.vertices.size() == 4 && (bp_[0x40] & 31) == 0x1F && blend_.mode == 0 && used && bound_[std::countr_zero(used)]->gpu_only &&
            std::all_of(packet.vertices.begin(), packet.vertices.end(), [](const gx::Vertex& q) { return q.position[2] == 0 && q.position[0] <= 128 && q.position[1] <= 128; }))
            for (auto& q : packet.vertices) q.position[2] = -32767;
        if (frame_dump) {
            const auto& v = packet.vertices.empty() ? gx::Vertex{} : packet.vertices[0]; const auto& t = bound_[used & 1 ? 0 : used ? std::countr_zero(used) : 0];
            std::fprintf(stderr, "[draw] op %02X n %u stages %u tex %02X %ux%u%s blend %u %u %u z %02X alpha %06X vp %.0f %.0f %.0f %.0f pos %.1f %.1f %.1f col %02X%02X%02X%02X proj %u gen %06X tev %06X %06X vtx %08X %08X ch %u amb %08X mat %08X ctl %04X %04X mtx %u\n", op, count, material_.stages, used,
                t ? (t->gpu_only ? t->levels[0].width : t->desc_width) : 0, t ? (t->gpu_only ? t->levels[0].height : t->desc_height) : 0, t && t->gpu_only ? " EFB" : "", blend_.mode, blend_.source, blend_.destination, bp_[0x40], bp_[0xF3],
                (*state_.viewport)[0], (*state_.viewport)[1], (*state_.viewport)[2], (*state_.viewport)[3], v.position[0], v.position[1], v.position[2], v.color[0][0], v.color[0][1], v.color[0][2], v.color[0][3], xfreg_[0x26], bp_[0], bp_[0xC0], bp_[0xC1], vcd_[0], vcd_[1], xfreg_[9], xfreg_[0xA], xfreg_[0xC], xfreg_[0xE], xfreg_[0x10], matidx_[0] & 63);
            { float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}; double sum = 0; int top = 0; for (const auto& q : packet.vertices) { for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], q.position[k]), hi[k] = std::max(hi[k], q.position[k]); const int m = std::max({q.color[0][0], q.color[0][1], q.color[0][2]}); sum += m; top = std::max(top, m); }
              std::fprintf(stderr, "[more] colours at %08X stride %u mean %.1f top %d box %.0f %.0f %.0f .. %.0f %.0f %.0f texture %08X\n", state_.arrays[2].address, state_.arrays[2].stride, packet.vertices.empty() ? 0 : sum / double(packet.vertices.size()), top, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], t ? t->guest_address : 0); }
            if (count == 4 && xfreg_[0x26] && used & 1) { const uint32_t image = bp_[0x88], where = (bp_[0x94] & 0xFFFFFF) << 5; gx::TextureDesc e{(image & 1023) + 1, (image >> 10 & 1023) + 1, gx::TextureFormat(image >> 20 & 15), 1}; if (!t || !t->gpu_only) { const size_t n = gx::encoded_texture_size(e); uint32_t sum = 0; if (const uint8_t* b = phys(where, n)) for (size_t k = 0; k < n; ++k) sum = sum * 31 + b[k]; std::fprintf(stderr, "[sum] %08X\n", sum); } }
            if (count == 4 && xfreg_[0x26]) { for (uint32_t m = 0; m < material_.stages; ++m) { const auto& g = material_.stage[m]; std::fprintf(stderr, "[tev] %u color %06X alpha %06X order %X konst %X\n", m, g.color, g.alpha, g.order, g.konst); }
                for (int m = 0; m < 4; ++m) std::fprintf(stderr, "[reg] %d  %.2f %.2f %.2f %.2f | k %.2f %.2f %.2f %.2f\n", m, uniforms_.registers[m][0], uniforms_.registers[m][1], uniforms_.registers[m][2], uniforms_.registers[m][3], uniforms_.konst[m][0], uniforms_.konst[m][1], uniforms_.konst[m][2], uniforms_.konst[m][3]); }
            if (!xfreg_[0x26]) { static uint32_t was[8]; const uint32_t is[8] = {xfreg_[0x20], xfreg_[0x22], xfreg_[0x24], xfreg_[0x25], bp_[0xEE], bp_[0xEF], bp_[0xF0], bp_[0xF1]}; if (std::memcmp(was, is, sizeof was)) { std::memcpy(was, is, sizeof was); const float a = f(xfreg_[0x24]), b = f(xfreg_[0x25]); std::fprintf(stderr, "[lens] near %.2f far %.1f shape %.3f %.3f fog %06X %06X %06X %06X colour %06X\n", b / (a - 1), b / a, f(xfreg_[0x20]), f(xfreg_[0x22]), bp_[0xEE], bp_[0xEF], bp_[0xF0], bp_[0xF1], bp_[0xF2]); } }
            if (count == 4 && xfreg_[0x26]) { const auto& t = *packet.transforms; const auto r = std::min<uint32_t>(t.current, 61); std::fprintf(stderr, "[flat] depth texture %06X %X colour %d x %.3f %.3f z %.4f %.4f %.4f %.4f proj %.6f %.6f\n", bp_[0xF4], bp_[0xF5], int(blend_.color_write), t.position_rows[r][0], t.position_rows[r][3], t.position_rows[r + 2][0], t.position_rows[r + 2][1], t.position_rows[r + 2][2], t.position_rows[r + 2][3], t.projection[2][2], t.projection[2][3]); }
            if (count == 4 && xfreg_[0x26]) for (const auto& q : packet.vertices) std::fprintf(stderr, "[quad] %.1f %.1f %.1f uv %.5f %.5f mat %.3f %.3f %.3f %.3f\n", q.position[0], q.position[1], q.position[2], q.texcoord[0][0], q.texcoord[0][1], uniforms_.materials[0][0], uniforms_.materials[0][1], uniforms_.materials[0][2], uniforms_.materials[0][3]);
        }
        if (xfreg_[0x26] == 0 && blend_.mode == 0 && (xfreg_[0xE] & 3) == 1 && used) baked_.push_back(uint32_t(draws_.size()));
        if (const int off = hide; off && xfreg_[0x26] && used) if (const int which = layer(packet, bound_[std::countr_zero(used)].get()) & off) {
            if (which != 1) { merge_ = false; return; }
            for (int map = 0; map < 8; ++map) if (used & 1u << map) if (auto& t = map ? packet.texture_maps[map - 1] : packet.texture; t && !t->gpu_only) t = evened(t);   // the noise darkens the picture as well: its mean does that without the grain
        }
        if (xfreg_[0x26] && packet.vertices.size() == 4 && used) {
            menu::Pixels p; if (used & 1 && packet.texture && !packet.texture->gpu_only) { const uint32_t image = bp_[0x88]; p.width = (image & 1023) + 1; p.height = (image >> 10 & 1023) + 1; p.format = image >> 20 & 15; if (p.format == 9) { const size_t n = gx::encoded_texture_size({p.width, p.height, gx::TextureFormat::c8, 1}); if (const uint8_t* b = phys((bp_[0x94] & 0xFFFFFF) << 5, n)) p.bytes = {reinterpret_cast<const std::byte*>(b), n}; } }
            if (!menu::draw(packet, p)) { merge_ = false; return; }
        }
        if (hide & 16 && walking_ && xfreg_[0x26] && mark(packet, used && bound_[std::countr_zero(used)]->gpu_only)) { merge_ = false; return; }
        if (narrow_ < 1 && xfreg_[0x26]) flat_place(packet, used && bound_[std::countr_zero(used)]->gpu_only);
        if (sight_made_ != 1 && xfreg_[0x26] && gx::depth_sprite(packet)) {   // flames and sparks: the game puts them on the screen by itself, for the lens it was made with
            const float half = .3843f, k = std::tan(half) / std::tan(half * sight_made_); for (auto& v : packet.vertices) { v.position[0] = 320 + (v.position[0] - 320) * k; v.position[1] = 228 + (v.position[1] - 228) * k; }
        }
        note_size(); draws_.push_back(std::move(packet)); ++draw_count_;
    } catch (const gx::Error& e) {
        if (e.code == gx::ErrorCode::canceled) throw;
        complain(e.what(), op, count);
    } catch (const std::exception& e) { complain(e.what(), op, count); }
}
// Wider than 16 : 9 the game's own camera is given the shape of the screen (80531F70, asked by every camera through 8039C72C: what stands at the sides is drawn and not left out).
// What it draws flat is laid out for 16 : 9 and goes to the middle; what fills the whole width (darkness, glow) still does.
// The pictures the game lays over a finished scene. 1: noise (128 x 128, taken away from the picture), 2: the glow (its 128 x 128 sum, added), 4: a small pattern over everything, 8: the picture before, added.
int GxStream::layer(const gx::DrawPacket& d, const gx::TexturePixels* t) const {
    if (!t || d.vertices.size() != 4 || !d.state->viewport || (*d.state->viewport)[2] < 600) return 0; float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f}; for (const auto& v : d.vertices) for (int i = 0; i < 2; ++i) lo[i] = std::min(lo[i], v.position[i]), hi[i] = std::max(hi[i], v.position[i]);
    if (lo[0] > 1 || lo[1] > 1 || hi[0] < 639 || hi[1] < 455) return 0;
    if (t->gpu_only) return blend_.mode == 1 && blend_.destination == 1 ? (t->levels[0].width == 128 ? 2 : t->levels[0].width >= 600 ? 8 : 0) : 0;
    return blend_.mode == 3 ? 1 : blend_.mode == 1 && t->desc_width == 64 && t->desc_height == 64 ? 4 : 0;
}
std::shared_ptr<const gx::TexturePixels> GxStream::evened(const std::shared_ptr<const gx::TexturePixels>& t) {
    if (auto i = evened_.find(t.get()); i != evened_.end() && i->second.first.lock() == t) return i->second.second;
    t->wait(); if (t->bc7 || t->levels.empty() || t->levels[0].rgba.size() < 4) return t; uint64_t sum[4] = {}; const auto& px = t->levels[0].rgba; for (size_t i = 0; i < px.size(); ++i) sum[i & 3] += px[i];
    auto o = std::make_shared<gx::TexturePixels>(); o->desc_width = o->desc_height = 4; o->levels.push_back({4, 4, std::vector<uint8_t>(64)}); for (size_t i = 0; i < 64; ++i) o->levels[0].rgba[i] = uint8_t((sum[i & 3] + px.size() / 8) / (px.size() / 4));
    if (evened_.size() > 32) evened_.clear(); evened_[t.get()] = {t, o}; return o;
}
// The game's own marks over the walk: map, life, names. Not what stands at a place in the scene (flames), nor what fills the picture (darkness, glow, the grain).
bool GxStream::mark(const gx::DrawPacket& d, bool copy) const {
    if (copy || !d.state->viewport || (*d.state->viewport)[2] < 600 || d.state->descriptors[0] != gx::Mode::none || gx::depth_sprite(d)) return false; float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    const auto& t = *d.transforms; const uint32_t r = std::min<uint32_t>(t.current, 61); for (const auto& v : d.vertices) for (int i = 0; i < 2; ++i) { const auto& row = t.position_rows[r + uint32_t(i)]; const float x = t.projection[i][i] * (row[0] * v.position[0] + row[1] * v.position[1] + row[2] * v.position[2] + row[3]) + t.projection[i][3]; lo[i] = std::min(lo[i], x); hi[i] = std::max(hi[i], x); }
    return !(lo[0] < -.97f && hi[0] > .97f) && !(d.vertices.size() == 4 && std::all_of(d.vertices.begin(), d.vertices.end(), [](const gx::Vertex& v) { return v.position[0] <= 128 && v.position[1] <= 128; }));
}
void GxStream::flat_place(gx::DrawPacket& d, bool copy) {
    if (copy || !d.state->viewport || (*d.state->viewport)[2] < 600 || d.state->descriptors[0] != gx::Mode::none) return;
    if (gx::depth_sprite(d)) {   // flames and light spots stand in the right place, only their width is that of the wide picture
        if (d.vertices.size() % 4 == 0) for (size_t i = 0; i < d.vertices.size(); i += 4) { float m = 0; for (int k = 0; k < 4; ++k) m += d.vertices[i + k].position[0] / 4; for (int k = 0; k < 4; ++k) { float& x = d.vertices[i + k].position[0]; x = m + (x - m) * narrow_; } } return;
    }
    const auto& t = *d.transforms; const auto& row = t.position_rows[std::min<uint32_t>(t.current, 61)]; float lo = 1e9f, hi = -1e9f;
    for (const auto& v : d.vertices) { const float x = t.projection[0][0] * (row[0] * v.position[0] + row[1] * v.position[1] + row[2] * v.position[2] + row[3]) + t.projection[0][3]; lo = std::min(lo, x); hi = std::max(hi, x); }
    if (lo < -.97f && (hi > .97f || (d.vertices.size() == 4 && std::all_of(d.vertices.begin(), d.vertices.end(), [](const gx::Vertex& v) { return v.position[0] <= 128 && v.position[1] <= 128; })))) return;   // the second: the corner where the glow is worked out
    if (const auto& s = d.state->scissor; s && ((*s)[0] > 4 || (*s)[0] + (*s)[2] < 636)) { const float a = 320 + ((*s)[0] - 320) * narrow_, b = 320 + ((*s)[0] + (*s)[2] - 320) * narrow_; auto n = *d.state; n.scissor = std::array<int32_t, 4>{int(std::floor(a)), (*s)[1], int(std::ceil(b)) - int(std::floor(a)), (*s)[3]}; d.state = gx::share(shared_cut_, n); }
    gx::Transforms n = t; for (float& x : n.projection[0]) x *= narrow_; d.transforms = gx::share(shared_narrow_, n);
}
void GxStream::next_shape() {   // the picture is finished: what the next one is drawn for
    const unsigned now = looks ? looks() : 0; const bool roams = now != looks_seen_;
    {   // half the angle: the .5 at 80531E80 belongs to the one function that makes a lens (8038E968)
        uint8_t* h = mem_ + 0x531E80; static uint32_t ours = 0x3F000000; const uint32_t there = be32(h); sight_made_ = roams ? sight.load() : 1.f; const float v = .5f * sight_made_; if (there == 0x3F000000 || there == ours) { ours = std::bit_cast<uint32_t>(v); if (ours != there) for (int i = 0; i < 4; ++i) h[i] = uint8_t(ours >> (24 - i * 8)); }
    }
    const float want = shape; walking_ = now != looks_seen_; wide_ = walking_ && want > 16.f / 9 * 1.01f; looks_seen_ = now; narrow_ = wide_ ? 16.f / 9 / want : 1; made_for_ = want;
    uint8_t* at = mem_ + 0x531F70; const uint32_t made = 0x3FE38E39, there = be32(at); static uint32_t mine = made; if (there != made && there != mine) return;   // another version of the game
    float v = wide_ ? want : 0; std::memcpy(&mine, &v, 4); if (!wide_) mine = made; if (mine != there) { for (int i = 0; i < 4; ++i) at[i] = uint8_t(mine >> (24 - i * 8)); }
}
void GxStream::note_size() { if (!draw_count_ || draws_.empty()) return; if (sizes_.size() < draw_count_) sizes_.resize(draw_count_); auto& n = sizes_[draw_count_ - 1]; const auto now = uint32_t(draws_.back().vertices.size()); n = std::max(now, n - n / 8); }
void GxStream::lift() {
    static const auto table = [] { std::array<float, 256> t{}; for (int i = 1; i < 256; ++i) t[i] = float(std::sqrt(i * i + 14. * 14.) / i); return t; }();
    if (soften) for (const uint32_t i : baked_) if (i < draws_.size()) for (auto& v : draws_[i].vertices) { auto& c = v.color[0]; const uint8_t m = std::max({c[0], c[1], c[2]}); if (m && m < 60) { const float k = table[m]; for (int j = 0; j < 3; ++j) c[j] = uint8_t(std::min(255.f, c[j] * k + .5f)); } }
    baked_.clear();
}
void GxStream::copy(uint32_t v) {
    texture_dirty_ = true;
    const uint32_t x = bp_[0x49] & 1023, y = (bp_[0x49] >> 10) & 1023; uint32_t w = (bp_[0x4A] & 1023) + 1, h = ((bp_[0x4A] >> 10) & 1023) + 1; const uint32_t address = (bp_[0x4B] & 0xFFFFFF) << 5;
    const bool clear = v & 0x800;
    struct Next { GxStream& s; bool display; ~Next() { if (display) s.frame_dump = s.dump_next.exchange(false); } } next{*this, bool(v & 0x4000)};
    if (frame_dump) std::fprintf(stderr, "[copy] %s %u,%u %ux%u to %08X control %06X clear %u pixel %06X z %06X mask %02X blend %06X\n", v & 0x4000 ? "display" : "texture", x, y, w, h, address, v, clear, bp_[0x43], bp_[0x51], bp_[0x40], bp_[0x41]);
    if (frame_dump && !(v & 0x4000)) for (int i = 0; i < 8; ++i) { const uint32_t* l = &xfmem_[0x600 + i * 16]; std::fprintf(stderr, "[light%d] col %08X cos %.3f %.3f %.3f dist %.4f %.6f %.8f pos %.1f %.1f %.1f dir %.2f %.2f %.2f\n", i, l[3], f(l[4]), f(l[5]), f(l[6]), f(l[7]), f(l[8]), f(l[9]), f(l[10]), f(l[11]), f(l[12]), f(l[13]), f(l[14]), f(l[15])); }
    if (log_copies) { static std::string made, before; char t[96]; std::snprintf(t, sizeof t, "%c%u,%u %ux%u @%06X%s ", v & 0x4000 ? 'D' : (bp_[0x43] & 7) == 3 ? 'z' : 't', x, y, w, h, address & 0xFFFFFF, v >> 9 & 1 ? " half" : ""); made += t; if (v & 0x4000) { std::snprintf(t, sizeof t, "scale %u", bp_[0x4E]); made += t; if (made != before) std::fprintf(stderr, "[copies] %.2f %s\n", log_clock.load(), made.c_str()); before = made; made.clear(); } }
    if (!packets_) { ++(v & 0x4000 ? stats.display_copies : stats.texture_copies); return; }
    menu::writing(draws_);
    if ((w == 640 && h == 456 && !(v >> 9 & 1) && !menued_ && !(v & 0x4000) && (bp_[0x43] & 7) != 3) || (v & 0x4000 && !menued_)) { if (v & 0x4000 || menu::showing()) { menu::finish(draws_); menued_ = true; merge_ = false; } } if (v & 0x4000) menued_ = false;
    note_size(); if (v & 0x4000) draw_count_ = 0;
    lift();
    if (!(v & 0x4000) && (bp_[0x43] & 7) != 3 && !draws_.empty()) for (const auto& d : draws_) if (d.transforms->projection[3][3] == 0 && (!d.state->viewport || (*d.state->viewport)[2] >= 600)) {   // the scene by itself, so the renderer can finish it (upscaling, shading) before the copy
        gx::FramePacket scene; scene.draws = std::move(draws_); draws_ = gx::DrawQueue{}; scene.clear_after_copy = false; scene.present = false;   /* true by itself: half a picture was shown wherever the game copies the picture in the middle of a scene */ packets_->seal_batch(std::move(scene)); break;
    }
    gx::FramePacket frame; frame.draws = std::move(draws_); draws_ = gx::DrawQueue{}; merge_ = false;
    frame.clear_after_copy = clear;
    frame.clear_color = {uint8_t(bp_[0x4F]), uint8_t(bp_[0x50] >> 8), uint8_t(bp_[0x50]), uint8_t(bp_[0x4F] >> 8)}; frame.clear_depth = bp_[0x51]; if ((bp_[0x43] & 7) != 1) frame.clear_color[3] = 255;
    w = std::min(w, 640 - std::min(x, 639u)); h = std::min(h, 480 - std::min(y, 479u));
    const std::array<uint32_t, 4> source{x, y, w, h};
    if (v & 0x4000) {
        if (profile_next.exchange(false)) pz2::profile(6);   // tests: the game's own thread
        ++stats.display_copies; frame.present = true; frame.wide = wide_; frame.shape = wide_ ? made_for_ : 16.f / 9; next_shape(); if (looked) frame.looking = looked(frame.look); frame.when = double(uc::now_ticks()) / double(uc::kViPeriodNtsc); { static uint64_t last = 0; const uint64_t n = uc::vi_stats().retraces; ++stats.steps[std::min<uint64_t>(n - last, 5)]; last = n; } frame.xfb = address; frame.display_source = source; frame.black_output = uc::vi_stats().black || dark;
    } else {
        ++stats.texture_copies; frame.present = false;
        if (picture_kept && w == 640 && h == 456 && !(v >> 9 & 1)) frame.photograph = picture_kept();
        const uint32_t format = ((v >> 4) & 7) | (v & 8), half = (v >> 9) & 1; const bool intensity = v & 0x8000, depth = (bp_[0x43] & 7) == 3;
        const uint32_t tw = std::max(1u, w >> half), th = std::max(1u, h >> half);
        const gx::TextureFormat stored = depth ? (format == 6 ? gx::TextureFormat::rgba8 : format == 3 || format == 11 ? gx::TextureFormat::ia8 : gx::TextureFormat::i8)
            : format == 6 ? gx::TextureFormat::rgba8 : format == 0 ? gx::TextureFormat::i4 : format == 1 || format == 2 || format >= 7 && format <= 10 ? gx::TextureFormat::i8 : format == 4 ? gx::TextureFormat::rgb565 : format == 5 ? gx::TextureFormat::rgb5a3 : gx::TextureFormat::ia8;
        using C = gx::TextureChannels; C channels = C::rgba;
        if (depth) switch (format) { case 6: channels = C::depth24; break; case 3: case 11: channels = C::depth16; break; case 9: channels = C::depth8_middle; break; case 10: channels = C::depth8_low; break; default: channels = C::depth8; }
        else if (intensity) channels = format == 2 || format == 3 ? C::luma_alpha : C::luma;
        else switch (format) { case 0: case 1: case 8: channels = C::red; break; case 2: case 3: channels = C::red_alpha; break; case 4: channels = C::rgb565; break; case 7: channels = C::alpha_intensity; break; case 9: channels = C::green; break; case 10: channels = C::blue; break; case 11: case 12: complain("two-channel copy shown as colour", format, address); break; default: break; }
        if (depth && depth_copies_seen_++ == 0) std::fprintf(stderr, "[gx-stream] depth copies in use, format %u at %08X\n", format, address);
        auto target = std::make_shared<gx::TexturePixels>(); target->gpu_only = true; target->guest_address = address;
        target->channels = channels;
        for (uint32_t a = tw, b = th;; a = std::max(1u, a / 2), b = std::max(1u, b / 2)) { target->levels.push_back({a, b, {}}); if (a == 1 && b == 1) break; }
        frame.texture_copy = gx::TextureCopy{source, target};
        const size_t size = gx::encoded_texture_size({tw, th, stored, 1});
        copies_[address] = {target, hash(address, size), size};
    }
    packets_->seal_batch(std::move(frame));
}
std::string GxStream::summary() const {
    char t[200]; std::snprintf(t, sizeof t, "gx %llu KB draws %llu (-%llu) verts %llu lists %llu show %llu copies %llu errors %llu", (unsigned long long)stats.bytes / 1024, (unsigned long long)stats.draws, (unsigned long long)stats.joined, (unsigned long long)stats.vertices,
        (unsigned long long)stats.lists, (unsigned long long)stats.display_copies, (unsigned long long)stats.texture_copies, (unsigned long long)stats.errors);
    return t;
}
}
