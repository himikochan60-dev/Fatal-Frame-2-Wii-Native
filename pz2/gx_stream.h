#pragma once
// The GPU's view of the game: decodes the raw command stream (CC008000) into the renderer's packets.
// No SDK function or address is needed, so the same file serves every Wii game.
#include "gx_packets.h"
#include "mmio.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
namespace pz2 {
struct StreamStats { std::atomic<uint64_t> bytes{0}, joined = 0, draws{0}, vertices{0}, lists{0}, display_copies{0}, texture_copies{0}, errors{0}; std::array<std::atomic<uint32_t>, 6> steps{};   /* pictures by the screen beats they took */ };
class GxStream : public uc::MmioDevice {
public:
    GxStream(uint8_t* mem, gx::Packets* packets);
    uint32_t read(uint32_t, int) override { return 0; }
    void write(uint32_t offset, int size, uint32_t value) override;
    uc::MmioDevice* pi() { return &pi_; }   // CC003000: the CPU's end of the pipe (display lists are recorded by pointing it at memory)
    uc::MmioDevice* cp() { return &cp_; }   // CC000000: the GPU's end
    std::string dump_textures;          // --dump-textures: a folder for every texture seen, as PNG
    std::atomic<bool> soften{true};     // what the makers left without any light (3 of 255) is lifted a little: on a sharp screen it is a black cut-out
    std::atomic<bool> dark{false};      // everything is worked out but the screen stays black (the start)
    std::function<bool(double*)> looked;   // the look the picture is drawn with (yaw, pitch); false when the player has none
    bool (*picture_kept)() = nullptr;   // the game keeps a full picture in a texture (guest thread): true = it is the photograph the player took
    std::atomic<float> shape{16.f / 9};   // of the picture while the player walks: the screen's, up to 32 : 9. Films, menus and the viewfinder stay 16 : 9 as they were made
    std::atomic<float> sight{1};   // how much wider than made the walking camera looks
    float sight_made_ = 1;
    unsigned (*looks)() = nullptr;        // goes up each time the game asks for the look while walking (guest thread)
    std::atomic<int> hide{0};             // layers of the game's own over the whole picture that are left out: 1 film grain, 2 glow, 4 and 8 see layer(), 16 the marks while the player walks
    StreamStats stats;
    std::string summary() const;
    std::vector<uint32_t> baked_; void lift(); std::vector<uint32_t> sizes_; size_t draw_count_ = 0; void note_size();   // the draws of this packet coloured by the makers' own light, no lamp on them
    bool mark(const gx::DrawPacket& d, bool copy) const; bool walking_ = false, menued_ = false; float made_for_ = 16.f / 9;
    static inline std::atomic<bool> log_copies{false}; static inline std::atomic<double> log_clock{0};   // tests: every change in what is copied in a picture
    bool frame_dump = false; std::atomic<bool> dump_next{false}; std::atomic<bool> profile_next{false};   // the next whole frame                // log every draw of the next frame
private:
    struct Pi : uc::RegFile { GxStream& s; explicit Pi(GxStream& o) : RegFile(0x1000), s(o) {} void write(uint32_t off, int size, uint32_t v) override; };
    struct Cp : uc::RegFile { GxStream& s; explicit Cp(GxStream& o) : RegFile(0x1000), s(o) {} void write(uint32_t off, int size, uint32_t v) override; uint32_t read(uint32_t off, int size) override; };
    void relink();
    size_t parse(const uint8_t* p, size_t n, int depth);    // bytes consumed (whole commands only)
    size_t need_ = 1;
    void bp(uint32_t word);
    void cp_reg(uint8_t reg, uint32_t v);
    void xf(uint32_t reg, uint32_t v);
    void draw(uint8_t op, uint16_t count, const uint8_t* data, size_t size);
    void thicken(gx::DrawPacket& d) const; size_t draw_size(uint8_t op, uint16_t count);
    void refresh_state(); std::shared_ptr<const gx::TexturePixels> evened(const std::shared_ptr<const gx::TexturePixels>& t); std::unordered_map<const void*, std::pair<std::weak_ptr<const gx::TexturePixels>, std::shared_ptr<const gx::TexturePixels>>> evened_; int layer(const gx::DrawPacket& d, const gx::TexturePixels* t) const; void flat_place(gx::DrawPacket& d, bool copy); void next_shape(); float narrow_ = 1; bool wide_ = false; unsigned looks_seen_ = 0; gx::Shared<gx::Transforms> shared_narrow_; gx::Shared<gx::State> shared_cut_;
    void refresh_uniforms();
    void copy(uint32_t control);
    std::shared_ptr<const gx::TexturePixels> texture(unsigned map);
    void complain(const char* what, uint32_t a, uint32_t b);
    const uint8_t* phys(uint32_t address, size_t size) const;
    uint64_t hash(uint32_t address, size_t size) const;

    uint8_t* mem_;
    gx::Packets* packets_;
    gx::Memory memory_;
    Pi pi_; Cp cp_;
    bool linked_ = true;
    std::array<uint8_t, 32> gather_{}; size_t gathered_ = 0;
    std::vector<uint8_t> buffer_; size_t head_ = 0;
uint32_t depth_copies_seen_ = 0;     std::array<uint32_t, 256> bp_{};
    uint32_t bp_mask_ = 0xFFFFFF;
    std::array<uint32_t, 0x680> xfmem_{};
    std::array<uint32_t, 0x60> xfreg_{};   // 0x1000..0x105F
    std::array<uint32_t, 2> vcd_{}; std::array<std::array<uint32_t, 3>, 8> vat_{}; std::array<uint32_t, 2> matidx_{};
    gx::State state_; gx::Transforms transforms_; gx::DrawUniform uniforms_; gx::TevMaterial material_; gx::BlendState blend_;
    gx::Shared<gx::State> shared_state_; gx::Shared<gx::Transforms> shared_transforms_; gx::Shared<gx::DrawUniform> shared_uniforms_;
    bool state_dirty_ = true, xf_dirty_ = true, uniform_dirty_ = true, texture_dirty_ = true;
    // The layout of one vertex format, worked out once per state: joined strips are decoded straight into the draw they join.
    struct Field { const uint8_t* base; uint32_t stride, count; uint16_t offset; uint8_t mode, kind, components, bytes, fraction; float scale; };   // count: entries of the array inside memory
    struct Plan { std::array<Field, 21> fields; size_t used = 0, vertex = 0; bool made = false, good = false; };
    std::array<Plan, 8> plans_;
    const Plan& plan(uint8_t vat);
    bool join(uint8_t op, uint16_t count, const uint8_t* data);
    bool state_changed_ = true, merge_ = false; uint8_t merge_vat_ = 0;
    std::vector<uint8_t> tlut_;
    gx::TextureCache cache_;
    struct Copy { std::shared_ptr<const gx::TexturePixels> pixels; uint64_t hash; size_t size; };
    std::unordered_map<uint32_t, Copy> copies_;
    std::array<std::shared_ptr<const gx::TexturePixels>, 8> bound_;
    gx::DrawQueue draws_;
    std::unordered_map<std::string, uint32_t> said_;
};
}
