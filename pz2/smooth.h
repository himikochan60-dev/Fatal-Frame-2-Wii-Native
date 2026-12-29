// More pictures than the game counts. The game goes on in its own steps (30 a second in the story, 60 in the menus); between two steps the picture is drawn again with the camera,
// everything that moves, the lights and the projection part of the way from the one to the other. The way of the other GameCube / Wii ports (Dusklight, Nebula), here on the
// decoded GX draws because there is no source to ask who is who: a draw finds itself in the step before by what it is drawn with and by its place in the order.
#pragma once
#include "gx_packets.h"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
namespace pz2 {
extern int test_off;   // --off n
class Smooth {
public:
    using Rows = std::array<std::array<float, 4>, 3>;
    struct Link { const gx::DrawPacket* before = nullptr; uint8_t vertices = 0; std::vector<gx::Vertex> from; };   // vertices: 0 the same, 1 on their way (from: where they come from), 2 jumped
    struct Frame {
        double when = 0; std::vector<std::unique_ptr<gx::FramePacket>> packets; std::vector<Link> links; std::shared_ptr<Frame> before;   // before: kept only while the links point into it
        bool cut = true, photograph = false; float turn[4] = {0, 0, 0, 1}, eye[3] = {}; unsigned drawn = 0; double yaw0 = 0, yaw1 = 0, pitch0 = 0, pitch1 = 0; bool looking = false; gx::Projection lens{};   // yaw0, yaw1: the look the camera has at t = 0 and 1 (the picture is a step behind the look)
          // the camera of the step before, seen from this one
    };
    struct Stats { std::atomic<uint64_t> frames{0}, draws{0}, found{0}, still{0}, moving{0}, jumped{0}, cuts{0}, meshes{0}; std::atomic<uint32_t> prepare_us{0}, draw_us{0}; } stats;
    bool log_look = false;   // tests
    explicit Smooth(gx::Packets& packets);
    ~Smooth();
    void on(bool v) { on_ = v; }
    bool on() const { return on_; }
    // The picture for this moment (in 1/59.94 s, the clock of FramePacket::when): the step to draw and how far it is (1 = as the game drew it). Steps that no picture fell on come out in `missed`.
    struct Now { std::shared_ptr<Frame> frame; float t = 1; bool fresh = false; };
    Now peek(double clock);   // the same without taking it
    Now at(double clock, std::vector<std::shared_ptr<Frame>>& missed);
    std::shared_ptr<Frame> after(const Frame* f) { std::lock_guard g(lock_); for (size_t i = 0; i < ready_.size(); ++i) if (!f ? i + 1 == ready_.size() : ready_[i].get() == f) return !f ? ready_[i] : i + 1 < ready_.size() ? ready_[i + 1] : nullptr; return nullptr; }   // tests: step by step
    static gx::FramePacket make(const Frame& frame, size_t packet, float t, size_t first);   // first: draws in the packets before it
private:
    void work();
    void link(Frame& now, const std::shared_ptr<Frame>& before);
    gx::Packets& packets_; std::atomic<bool> on_{false}, stop_{false}; std::mutex lock_; std::deque<std::shared_ptr<Frame>> ready_; std::shared_ptr<Frame> last_;
    double when_ = 0, step_ = 2, slack_ = .2; std::thread thread_;
};
// Prepares the packets of a picture on a core of its own while the first of them are drawn already.
class Maker {
public:
    Maker(); ~Maker();
    void start(std::shared_ptr<Smooth::Frame> frame, float t);
    const gx::FramePacket& get(size_t i);
private:
    void work();
    std::shared_ptr<Smooth::Frame> frame_; float t_ = 1; std::vector<std::unique_ptr<gx::FramePacket>> made_; std::atomic<size_t> ready_{0}; std::atomic<uint64_t> asked_{0}, done_{0}; std::atomic<bool> stop_{false}; std::thread thread_;
};
}
