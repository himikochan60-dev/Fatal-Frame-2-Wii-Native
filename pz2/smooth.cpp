#include "smooth.h"
#include "gx_sprites.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
namespace pz2 {
namespace {
using Rows = Smooth::Rows; using Clock = std::chrono::steady_clock;
constexpr float kFar = 600, kEyeJump = 1500, kTurnJump = .80f;   // a step longer than this is another place (Mio runs about 40 a step); cos of half the largest turn of one step
Rows rows_at(const gx::Transforms& t, size_t r) { return {t.position_rows[r], t.position_rows[r + 1], t.position_rows[r + 2]}; }
Rows times(const Rows& a, const Rows& b) { Rows o; for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) o[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (j == 3 ? a[i][3] : 0); return o; }
bool inverse(const Rows& m, Rows& o) {
    const float c0 = m[1][1] * m[2][2] - m[1][2] * m[2][1], c1 = m[1][2] * m[2][0] - m[1][0] * m[2][2], c2 = m[1][0] * m[2][1] - m[1][1] * m[2][0], det = m[0][0] * c0 + m[0][1] * c1 + m[0][2] * c2;
    if (!(std::abs(det) > 1e-18f)) return false; const float d = 1 / det;
    o[0] = {c0 * d, (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * d, (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * d, 0};
    o[1] = {c1 * d, (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * d, (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * d, 0};
    o[2] = {c2 * d, (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * d, (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * d, 0};
    for (auto& r : o) r[3] = -(r[0] * m[0][3] + r[1] * m[1][3] + r[2] * m[2][3]);
    return true;
}
bool turn_of(const Rows& m, float q[4]) {   // rotation -> quaternion; false when it is none
    for (int a = 0; a < 3; ++a) for (int b = a; b < 3; ++b) { const float d = m[0][a] * m[0][b] + m[1][a] * m[1][b] + m[2][a] * m[2][b]; if (std::abs(d - (a == b)) > .01f) return false; }
    const float tr = m[0][0] + m[1][1] + m[2][2]; int i = 0; if (m[1][1] > m[0][0]) i = 1; if (m[2][2] > m[i][i]) i = 2;
    if (tr > 0) { const float s = std::sqrt(tr + 1) * 2; q[3] = s / 4; q[0] = (m[2][1] - m[1][2]) / s; q[1] = (m[0][2] - m[2][0]) / s; q[2] = (m[1][0] - m[0][1]) / s; }
    else { const int j = (i + 1) % 3, k = (i + 2) % 3; const float s = std::sqrt(std::max(0.f, 1 + m[i][i] - m[j][j] - m[k][k])) * 2; if (s < 1e-6f) return false; q[i] = s / 4; q[3] = (m[k][j] - m[j][k]) / s; q[j] = (m[j][i] + m[i][j]) / s; q[k] = (m[k][i] + m[i][k]) / s; }
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]); for (int a = 0; a < 4; ++a) q[a] /= q[3] < 0 ? -n : n; return true;
}
// The picture's camera, from this step's camera space: all of the way back at t = 0, none at t = 1.
Rows camera_at(const Smooth::Frame& f, float t) {
    const float half = std::acos(std::min(1.f, f.turn[3])), s = std::sin(half); float w = 1, k = 0; if (s > 1e-6f) { w = std::cos(half * (1 - t)); k = std::sin(half * (1 - t)) / s; } else k = 1 - t;
    const float x = f.turn[0] * k, y = f.turn[1] * k, z = f.turn[2] * k; Rows m{{{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0}, {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0}}};
    for (auto& r : m) r[3] = -(r[0] * f.eye[0] + r[1] * f.eye[1] + r[2] * f.eye[2]) * (1 - t);
    return m;
}
float moved(const Rows& a, const Rows& b) { return std::hypot(a[0][3] - b[0][3], a[1][3] - b[1][3], a[2][3] - b[2][3]); }
bool flat(const gx::DrawPacket& d) { return d.transforms->projection[3][3] != 0; }
uint64_t mix(uint64_t h, uint64_t v) { h ^= v; h *= 0x9E3779B97F4A7C15ull; return h ^ (h >> 32); }
uint64_t name(const gx::DrawPacket& d) {   // what a draw is drawn with: the same from one step to the next while it is the same thing
    uint64_t h = mix(d.vertex_view().size() << 20 | d.primitive, d.index_view().size()); h = mix(h, uint64_t(d.blend.mode) | d.blend.source << 4 | d.blend.destination << 8 | flat(d) << 12);
    h = mix(h, d.material.stages); for (uint32_t i = 0; i < d.material.stages; ++i) { const auto& s = d.material.stage[i]; h = mix(h, uint64_t(s.color) << 32 | s.alpha); h = mix(h, s.order); }
    const auto picture = [&](const std::shared_ptr<const gx::TexturePixels>& p) { h = mix(h, !p ? 0 : p->gpu_only ? p->guest_address : uint64_t(reinterpret_cast<uintptr_t>(p.get()))); };
    picture(d.texture); for (const auto& p : d.texture_maps) if (p) picture(p); return h;
}
gx::Shared<gx::Transforms> between(const gx::Shared<gx::Transforms>& a, const gx::Shared<gx::Transforms>& b, const Smooth::Frame& f, const Rows& camera, float t) {
    gx::Transforms o = *b; const bool ortho = b->projection[3][3] != 0;
    for (size_t r = 0; r + 2 < 64; r += 3) {
        if (!b->loaded_rows[r] && r) continue;
        const Rows to = rows_at(*b, r), from = rows_at(*a, r); Rows m;
        if (ortho) { m = to; if (moved(from, to) < 60) for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) m[i][j] = from[i][j] + (to[i][j] - from[i][j]) * t; }
        else {
            const Rows still = times(camera, to); Rows whole = camera_at(f, 0), back; Rows was = to; if (inverse(whole, back)) was = times(back, from);   // where it stood, seen from this step's camera
            const float in_world = moved(was, to), on_screen = moved(from, to);
            if (std::min(in_world, on_screen) > kFar) m = still;
            else if (on_screen < in_world) for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) m[i][j] = from[i][j] + (to[i][j] - from[i][j]) * t;   // goes with the camera
            else { for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) was[i][j] += (to[i][j] - was[i][j]) * t; m = times(camera, was); }
        }
        for (int i = 0; i < 3; ++i) o.position_rows[r + i] = m[i];
    }
    for (size_t r = 0; r < 64; ++r) for (int k = 0; k < 3; ++k) o.normal_rows[r][k] = a->normal_rows[r][k] + (b->normal_rows[r][k] - a->normal_rows[r][k]) * t;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) if (std::abs(b->projection[i][j] - a->projection[i][j]) <= .2f * std::abs(b->projection[i][j])) o.projection[i][j] = a->projection[i][j] + (b->projection[i][j] - a->projection[i][j]) * t;
    return o;
}
gx::Shared<gx::Transforms> carried(const gx::Shared<gx::Transforms>& b, const Rows& camera) {   // not there before: stands still in the world
    gx::Transforms o = *b; for (size_t r = 0; r + 2 < 64; r += 3) { if (!b->loaded_rows[r] && r) continue; const Rows m = times(camera, rows_at(*b, r)); for (int i = 0; i < 3; ++i) o.position_rows[r + i] = m[i]; }
    for (auto& n : o.normal_rows) { const auto v = n; for (int i = 0; i < 3; ++i) n[i] = camera[i][0] * v[0] + camera[i][1] * v[1] + camera[i][2] * v[2]; }
    return o;
}
bool alike(const gx::DrawUniform& a, const gx::DrawUniform& b) { return !std::memcmp(&a.registers, &b.registers, sizeof a.registers) && !std::memcmp(&a.konst, &b.konst, sizeof a.konst) && !std::memcmp(&a.lights, &b.lights, sizeof a.lights) && !std::memcmp(&a.tex_rows, &b.tex_rows, sizeof a.tex_rows) && !std::memcmp(&a.materials, &b.materials, sizeof a.materials) && !std::memcmp(&a.ambient, &b.ambient, sizeof a.ambient); }
gx::Shared<gx::DrawUniform> between(const gx::DrawUniform& a, const gx::DrawUniform& b, float t) {
    gx::DrawUniform o = b;
    for (size_t i = 0; i < 8; ++i) for (int k = 0; k < 3; ++k) { const auto go = [&](const auto& x, const auto& y, auto& z, float limit) { const float d = y[k] - x[k]; if (std::abs(d) <= limit) z[k] = x[k] + d * t; };   // seen from the camera: near enough a straight line
        go(a.lights[i].color, b.lights[i].color, o.lights[i].color, 64); go(a.lights[i].position, b.lights[i].position, o.lights[i].position, 4000); go(a.lights[i].direction, b.lights[i].direction, o.lights[i].direction, 1.5f); go(a.lights[i].cosine, b.lights[i].cosine, o.lights[i].cosine, 1e6f); go(a.lights[i].distance, b.lights[i].distance, o.lights[i].distance, 1e6f); }
    for (int i = 0; i < 2; ++i) for (int k = 0; k < 4; ++k) { o.materials[i][k] = a.materials[i][k] + (b.materials[i][k] - a.materials[i][k]) * t; o.ambient[i][k] = a.ambient[i][k] + (b.ambient[i][k] - a.ambient[i][k]) * t; }
    for (int i = 0; i < 4; ++i) for (int k = 0; k < 4; ++k) { const float r = b.registers[i][k] - a.registers[i][k], q = b.konst[i][k] - a.konst[i][k]; if (std::abs(r) < .2f) o.registers[i][k] = a.registers[i][k] + r * t; if (std::abs(q) < .2f) o.konst[i][k] = a.konst[i][k] + q * t; }   // fades
    for (size_t g = 0; g < 8; ++g) { const bool projected = b.tex_gens[g] & 2; bool near = true;
        if (!projected) for (int r = 0; r < 2; ++r) for (int k = 0; k < 4; ++k) near &= std::abs(b.tex_rows[g * 3 + r][k] - a.tex_rows[g * 3 + r][k]) < .25f;
        if (near) for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) o.tex_rows[g * 3 + r][k] = a.tex_rows[g * 3 + r][k] + (b.tex_rows[g * 3 + r][k] - a.tex_rows[g * 3 + r][k]) * t; }
    return o;
}
}
Smooth::Smooth(gx::Packets& packets) : packets_(packets), thread_([this] { work(); }) {}
Smooth::~Smooth() { stop_ = true; thread_.join(); }
void Smooth::work() {
    auto next = std::make_shared<Frame>();
    while (!stop_) {
        if (!on_) { { std::lock_guard g(lock_); ready_.clear(); } last_.reset(); if (next->packets.empty()) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); continue; } }
        auto taken = packets_.try_take(); if (!taken) { packets_.wait_ready(std::chrono::milliseconds(2)); continue; }
        std::unique_ptr<gx::FramePacket> p(const_cast<gx::FramePacket*>(taken.release())); const bool end = p->present; const uint64_t serial = p->serial; const double when = p->when;
        next->photograph |= p->photograph; next->packets.push_back(std::move(p)); packets_.complete(serial);
        if (!end) continue;
        // The game shows a step every one, two or three pictures of the console; the moment it finishes drawing shakes, the picture must not.
        const double gap = when - when_; if (gap > 8 || gap < 0 || !last_) { when_ = when; } else { step_ += (gap - step_) * .1; const double want = when_ + std::max(1., std::round(step_)), off = when - want; when_ = std::abs(off) > 1.6 ? when : want + off * .08; }
        next->when = when_; const auto begin = Clock::now(); if (last_ && on_) link(*next, last_);
        stats.prepare_us = uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - begin).count()); ++stats.frames;
        if (last_) { const auto& q = *last_->packets.back(); next->yaw0 = last_->yaw1; next->yaw1 = q.look[0]; next->pitch0 = last_->pitch1; next->pitch1 = q.look[1]; next->looking = q.looking && next->packets.back()->looking; }
        if (log_look && last_) { const auto &p = *next->packets.back(), &q = *last_->packets.back(); const Rows m = camera_at(*next, 0); std::fprintf(stderr, "[look] step %+.2f %+.2f degrees, camera %+.2f %+.2f eye %+.0f %+.0f %+.0f%s\n", (p.look[0] - q.look[0]) * 57.29578, (p.look[1] - q.look[1]) * 57.29578, std::atan2(m[0][2], m[2][2]) * 57.29578, std::asin(-m[1][2]) * 57.29578, next->eye[0], next->eye[1], next->eye[2], next->cut ? " cut" : ""); }
        last_ = next; { std::lock_guard g(lock_); ready_.push_back(next); } next = std::make_shared<Frame>();
    }
}
void Smooth::link(Frame& now, const std::shared_ptr<Frame>& before) {
    std::vector<gx::DrawPacket*> a, b; for (auto& p : before->packets) for (auto& d : p->draws) a.push_back(&d); for (auto& p : now.packets) for (auto& d : p->draws) b.push_back(&d);
    std::vector<uint64_t> x(a.size()), y(b.size()); for (size_t i = 0; i < a.size(); ++i) x[i] = name(*a[i]); for (size_t i = 0; i < b.size(); ++i) y[i] = name(*b[i]);
    now.links.resize(b.size()); now.before = before; size_t i = 0, j = 0, found = 0, still = 0, moving = 0, jumped = 0;
    while (i < x.size() && j < y.size()) {   // both lists in their order; where they part, the shortest way back together
        if (x[i] == y[j]) { now.links[j++].before = a[i++]; ++found; continue; }
        size_t best_i = x.size(), best_j = y.size(), best = 160; for (size_t k = 0; k < 96 && k < best; ++k) for (size_t n = 0; n <= k; ++n) { const size_t di = n, dj = k - n; if (i + di < x.size() && j + dj < y.size() && x[i + di] == y[j + dj] && k < best) { best = k; best_i = i + di; best_j = j + dj; } }
        if (best == 160) { ++i; ++j; } else { i = best_i; j = best_j; }
    }
    for (size_t k = 0; k < b.size(); ++k) {
        auto& l = now.links[k]; auto& d = *b[k]; if (!l.before) continue; auto& w = *const_cast<gx::DrawPacket*>(l.before); const auto u = w.vertex_view(), v = d.vertex_view(); const auto p = w.index_view(), q = d.index_view();
        if (u.size() == v.size() && p.size() == q.size() && !std::memcmp(u.data(), v.data(), v.size_bytes()) && !std::memcmp(p.data(), q.data(), q.size_bytes())) {
            ++still; if (v.size() < 24) continue;
            if (!w.mesh) { ++stats.meshes; auto m = std::make_shared<gx::MeshBuffers>(); m->vertices = std::move(d.vertices); m->indices = std::move(d.indices); d.mesh = m; } else { d.mesh = w.mesh; }   // the card keeps what does not change
            d.vertices.clear(); d.indices.clear(); d.vertices.shrink_to_fit(); d.indices.shrink_to_fit(); continue;
        }
        l.vertices = p.size() == q.size() && !std::memcmp(p.data(), q.data(), q.size_bytes()) ? 1 : 2;
        if (l.vertices == 1 && flat(d) && d.texture && d.texture->desc_width == 512 && d.texture->desc_height == 256 && u.size() == v.size()) for (size_t n = 0; n < v.size(); ++n)   // writing: another letter, or the same one in another line, does not travel there
            if (std::abs(u[n].texcoord[0][0] - v[n].texcoord[0][0]) > .001f || std::abs(u[n].texcoord[0][1] - v[n].texcoord[0][1]) > .001f || std::abs(u[n].position[1] - v[n].position[1]) > 5 || std::abs(u[n].position[0] - v[n].position[0]) > 12) { l.vertices = 2; break; }
        if (l.vertices == 2 && flat(d)) continue;
    }
    // The camera: most of what is drawn stands still in the world, so most matrices changed by the camera's way alone.
    size_t widest = 0; for (const auto* d : b) if (!flat(*d) && d->state->viewport && (*d->state->viewport)[2] >= 600 && d->vertex_view().size() > widest) { widest = d->vertex_view().size(); now.lens = d->transforms->projection; }
    struct Vote { Rows m; size_t n = 0; }; std::vector<Vote> votes; float lens = 0;
    for (size_t k = 0; k < b.size(); ++k) {
        const auto& l = now.links[k]; const auto& d = *b[k]; if (!l.before || flat(d) || flat(*l.before) || d.state->descriptors[0] != gx::Mode::none) continue;
        const auto &ta = *l.before->transforms, &tb = *d.transforms; Rows inv; if (!inverse(rows_at(tb, tb.current), inv)) continue; const Rows m = times(rows_at(ta, ta.current), inv);
        lens = std::max(lens, std::abs(ta.projection[0][0] - tb.projection[0][0]) / std::max(1e-6f, std::abs(tb.projection[0][0])));
        const size_t weight = 1 + std::min<size_t>(d.vertex_view().size(), 2000) / 50; bool put = false;
        for (auto& o : votes) { float r = 0; for (int e = 0; e < 3; ++e) for (int c = 0; c < 3; ++c) r = std::max(r, std::abs(o.m[e][c] - m[e][c])); if (r < .002f && moved(o.m, m) < 4) { o.n += weight; put = true; break; } }
        if (!put && votes.size() < 48) votes.push_back({m, weight});
    }
    const auto top = std::max_element(votes.begin(), votes.end(), [](const Vote& p, const Vote& q) { return p.n < q.n; }); now.cut = false;
    if (top != votes.end()) {
        float t[4]; if (!turn_of(top->m, t)) now.cut = true;
        else { std::copy(t, t + 4, now.turn); for (int c = 0; c < 3; ++c) now.eye[c] = -(top->m[0][c] * top->m[0][3] + top->m[1][c] * top->m[1][3] + top->m[2][c] * top->m[2][3]); now.cut = t[3] < kTurnJump || std::hypot(now.eye[0], now.eye[1], now.eye[2]) > kEyeJump || lens > .2f; }
    }
    { static bool was = false; const bool wide = !now.packets.empty() && now.packets.back()->wide; if (wide != was) now.cut = true; was = wide; }   // another shape of the picture: nothing between the two
    if (now.cut) { ++stats.cuts; std::fill(now.turn, now.turn + 3, 0.f); now.turn[3] = 1; std::fill(now.eye, now.eye + 3, 0.f); }
    const Rows whole = camera_at(now, 0); Rows back{}; const bool has_back = inverse(whole, back);
    for (size_t k = 0; k < b.size(); ++k) {
        auto& l = now.links[k];
        if (l.vertices == 0 && l.before && !now.cut && !flat(*b[k]) && b[k]->vertex_view().size() <= 64) {   // a small thing further off than its own size is another one that looks the same (flames, sparks)
            const auto &ta = *l.before->transforms, &tb = *b[k]->transforms; const Rows to = rows_at(tb, tb.current), was = times(back, rows_at(ta, ta.current)); float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
            for (const auto& q : b[k]->vertex_view()) for (int c = 0; c < 3; ++c) { lo[c] = std::min(lo[c], q.position[c]); hi[c] = std::max(hi[c], q.position[c]); }
            const float size = std::hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]) * std::hypot(to[0][0], to[1][0], to[2][0]); if (has_back && moved(was, to) > size && moved(rows_at(ta, ta.current), to) > size) l.vertices = 2;
        }
        if (l.vertices != 1) { jumped += l.vertices == 2; continue; } const auto& d = *b[k]; if (now.cut) { l.vertices = 2; ++jumped; continue; }
        const auto u = l.before->vertex_view(), v = d.vertex_view(); float far = 0, slide = 0; float ca[3] = {}, cb[3] = {};
        for (size_t n = 0; n < v.size(); ++n) { for (int c = 0; c < 3; ++c) { ca[c] += u[n].position[c]; cb[c] += v[n].position[c]; } far = std::max(far, std::max({std::abs(u[n].position[0] - v[n].position[0]), std::abs(u[n].position[1] - v[n].position[1]), std::abs(u[n].position[2] - v[n].position[2])})); slide = std::max(slide, std::max(std::abs(u[n].texcoord[0][0] - v[n].texcoord[0][0]), std::abs(u[n].texcoord[0][1] - v[n].texcoord[0][1]))); }
        float size = kFar; if (!flat(d) && v.size() <= 64) { float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}; for (const auto& q : v) for (int c = 0; c < 3; ++c) { lo[c] = std::min(lo[c], q.position[c]); hi[c] = std::max(hi[c], q.position[c]); } size = std::min(kFar, .6f * std::hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2])); }
        if (!(far <= (flat(d) ? 48 : size)) || slide > (flat(d) ? .01f : .12f)) { l.vertices = 2; ++jumped; continue; }   // grain and sprites that take another place
        l.from.assign(u.begin(), u.end()); ++moving;
        if (!flat(d) && has_back && d.state->descriptors[0] == gx::Mode::none) {   // made in the world by the CPU, but goes with the camera (Mio while the mouse turns): straight on the screen, not through the world
            const auto &ta = *l.before->transforms, &tb = *d.transforms; Rows inv; const Rows ma = rows_at(ta, ta.current), mb = rows_at(tb, tb.current); if (!inverse(mb, inv)) continue;
            const auto put = [](const Rows& m, const float* p, float n) { return std::array<float, 3>{m[0][0] * p[0] / n + m[0][1] * p[1] / n + m[0][2] * p[2] / n + m[0][3], m[1][0] * p[0] / n + m[1][1] * p[1] / n + m[1][2] * p[2] / n + m[1][3], m[2][0] * p[0] / n + m[2][1] * p[1] / n + m[2][2] * p[2] / n + m[2][3]}; };
            const float n = float(v.size()); const auto ea = put(ma, ca, n), eb = put(mb, cb, n); const auto wa = put(back, ea.data(), 1);   // the middle of it: on the screen before, now; before as seen from now
            if (std::hypot(ea[0] - eb[0], ea[1] - eb[1], ea[2] - eb[2]) < std::hypot(wa[0] - eb[0], wa[1] - eb[1], wa[2] - eb[2])) { const Rows m = times(inv, ma); for (auto& q : l.from) q.position = put(m, q.position.data(), 1); l.vertices = 3; }
        }
    }
    stats.draws += b.size(); stats.found += found; stats.still += still; stats.moving += moving; stats.jumped += jumped;
}
Smooth::Now Smooth::peek(double clock) {
    std::lock_guard g(lock_); if (ready_.empty()) return {}; const double p = clock - std::max(1., std::round(step_)) - slack_;
    size_t i = 0; while (i + 2 < ready_.size() && ready_[i + 1]->when <= p) ++i; if (i) return {};   // steps to be dropped first: only at() does that
    if (ready_.size() == 1) return {ready_[0], 1, false};
    auto f = ready_[1]; const double a = ready_[0]->when, b = f->when; float t = b > a ? float(std::clamp((p - a) / (b - a), 0., 1.)) : 1.f; if (f->cut || f->photograph) t = 1; return {f, t, false};
}
Smooth::Now Smooth::at(double clock, std::vector<std::shared_ptr<Frame>>& missed) {
    std::lock_guard g(lock_); if (ready_.empty()) return {};
    const double p = clock - std::max(1., std::round(step_)) - slack_;
    while (ready_.size() > 2 && ready_[1]->when <= p) { if (!ready_[1]->drawn && missed.size() < 3) missed.push_back(ready_[1]); ready_.pop_front(); }
    ready_[0]->before.reset();   // the drawing thread is the only one that reads it
    if (ready_.size() == 1) { auto f = ready_[0]; return {f, 1, !f->drawn++}; }
    auto f = ready_[1]; const double a = ready_[0]->when, b = f->when; float t = b > a ? float(std::clamp((p - a) / (b - a), 0., 1.)) : 1.f; if (f->cut || f->photograph) t = 1;
    return {f, t, !f->drawn++};
}
int test_off = 0;
gx::FramePacket Smooth::make(const Frame& f, size_t index, float t, size_t k) {
    const gx::FramePacket& s = *f.packets[index]; gx::FramePacket o; o.serial = s.serial; o.present = s.present; o.clear_after_copy = s.clear_after_copy; o.clear_color = s.clear_color; o.clear_depth = s.clear_depth; o.xfb = s.xfb; o.texture_copy = s.texture_copy; o.display_source = s.display_source;
    o.prompts = s.prompts; o.black_output = s.black_output; o.aim_consumed = s.aim_consumed; o.photograph = s.photograph; o.clear_only = s.clear_only; o.when = s.when; o.wide = s.wide; o.shape = s.shape;
    const bool whole = t >= 1 || f.links.empty() || f.cut; const Rows camera = camera_at(f, t);
    const gx::Transforms *la = nullptr, *lb = nullptr; std::optional<gx::Shared<gx::Transforms>> lt; const gx::DrawUniform *ua = nullptr, *ub = nullptr; std::optional<gx::Shared<gx::DrawUniform>> ut;   // the same block as the draw before: the same answer
    for (const auto& d : s.draws) {
        const Link* l = k < f.links.size() ? &f.links[k] : nullptr; ++k; o.draws.push_back(d); if (whole || !l) continue; auto& n = o.draws.back(); const bool ortho = flat(d);
        if (test_off & 1 && gx::depth_sprite(d)) continue; if (test_off & 2 && d.blend.mode == 1 && !ortho) continue; if (test_off & 4 && ortho) continue;
        if (f.lens[0][0] != 0 && gx::depth_sprite(d)) { if (n.mesh) { n.vertices = n.mesh->vertices; n.indices = n.mesh->indices; n.mesh.reset(); } gx::carry_sprites(n.vertices, *d.transforms, f.lens, camera); continue; }
        if (!l->before) { if (!ortho) n.transforms = carried(d.transforms, camera); continue; }
        const auto& w = *l->before; if (flat(w) != ortho) continue;
        if (l->vertices == 2) { if (!ortho) n.transforms = carried(d.transforms, camera); }
        else if (l->vertices != 3 && &*w.transforms != &*d.transforms) { if (la != &*w.transforms || lb != &*d.transforms) { la = &*w.transforms; lb = &*d.transforms; lt = between(w.transforms, d.transforms, f, camera, t); } n.transforms = *lt; }
        if (l->vertices == 1 || l->vertices == 3) for (size_t i = 0; i < n.vertices.size() && i < l->from.size(); ++i) {
            const auto& a = l->from[i]; auto& v = n.vertices[i]; for (int c = 0; c < 3; ++c) v.position[c] = a.position[c] + (v.position[c] - a.position[c]) * t; for (int c = 0; c < 9; ++c) v.normal[c] = a.normal[c] + (v.normal[c] - a.normal[c]) * t;
            for (int c = 0; c < 4; ++c) v.color[0][c] = uint8_t(std::lround(a.color[0][c] + (v.color[0][c] - a.color[0][c]) * t)); for (int c = 0; c < 2; ++c) v.texcoord[0][c] = a.texcoord[0][c] + (v.texcoord[0][c] - a.texcoord[0][c]) * t; }
        if (l->vertices != 2 && &*w.uniforms != &*d.uniforms) { if (ua != &*w.uniforms || ub != &*d.uniforms) { ua = &*w.uniforms; ub = &*d.uniforms; if (alike(*ua, *ub)) ut = d.uniforms; else ut = between(*ua, *ub, t); } n.uniforms = *ut; }
    }
    return o;
}
Maker::Maker() : thread_([this] { work(); }) {}
Maker::~Maker() { stop_ = true; ++asked_; asked_.notify_all(); thread_.join(); }
void Maker::start(std::shared_ptr<Smooth::Frame> frame, float t) {
    for (uint64_t d; (d = done_) != asked_;) done_.wait(d);   // the last one is always finished by now
    ready_ = 0; frame_ = std::move(frame); t_ = t; ++asked_; asked_.notify_one();
}
const gx::FramePacket& Maker::get(size_t i) { for (size_t r; (r = ready_) <= i;) ready_.wait(r); return *made_[i]; }
void Maker::work() {
    for (uint64_t seen = 0;;) {
        asked_.wait(seen); if (stop_) return; seen = asked_; made_.clear(); made_.resize(frame_->packets.size()); size_t first = 0;
        for (size_t i = 0; i < made_.size(); ++i) { made_[i] = std::make_unique<gx::FramePacket>(Smooth::make(*frame_, i, t_, first)); first += made_[i]->draws.size(); ready_ = i + 1; ready_.notify_one(); }
        done_ = seen; done_.notify_one();
    }
}
}
