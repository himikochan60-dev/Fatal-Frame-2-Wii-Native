#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "gx_packets.h"
namespace ppc { struct Ctx; }
namespace pz2::menu {
// Two entries of our own in the menu the game opens while walking (Map, Items, Records, Notes ...): Collectibles and NOBK.Online. They are drawn into the game's own picture with its pictures, frames,
// letters and colours, read from the player's disc; the cursor goes on into them from the last entry, and their pages are built like the game's Records and its papers.
// All of it runs on the game's thread.
struct Pixels { uint32_t width = 0, height = 0, format = 0; std::span<const std::byte> bytes; };   // the encoded picture of the first texture
void start(const std::filesystem::path& disc, const std::filesystem::path& data, uint8_t* guest);
bool draw(gx::DrawPacket& d, const Pixels& p);      // a flat piece of the game's picture: false = leave it out
void writing(gx::DrawQueue& draws);                 // before every copy of the picture: the game's letters larger, when the player wants them so
void finish(gx::DrawQueue& draws);                  // the picture is complete: ours on top
void input(ppc::Ctx& c, uint32_t& held, float& sx, float& sy);   // the buttons on their way to the game
void ghosts_send();                                 // now and then: what the player has photographed goes to the site's Ghost List
void photographs();                                 // P while walking: straight to "Your Photographs"
std::vector<uint8_t> unpacked(const std::filesystem::path& file);   // a file of the disc without its LZ11
bool showing();                                     // the game's menu is in this picture
bool open();                                        // one of our pages is up
// For the other screens of the port (Continue): the same letters and frames.
struct Pen {
    gx::DrawQueue& to; float alpha = 1;
    void text(float x, float y, const std::string& s, uint32_t rgb = 0x94906E, float side = 0, float size = 1);
    static float width(const std::string& s, float size = 1);
    void box(float x, float y, float w, float h, uint32_t rgb, float a = 1);
    void bar(float x, float y, float w, bool lit); void line(float x, float y, float w);   // a row of the game's lists; its thin golden line
};
// "Continue" as the first word of the title's menu, put together from the letters of the game's own words there.
void text_size(float times);                        // the game's letters and ours: 1 as made
extern bool (*title_offers)(); extern void (*title_chosen)();   // game's thread
bool letters_rgba(std::vector<uint8_t>& rgba, int& w, int& h);   // the game's letters for screens outside its picture (photo.cpp)
struct Glyph { float u0, v0, u1, v1, width, step; }; Glyph glyph(char c); std::string plain_letters(const std::string& s);
extern void (*over)(Pen&);                          // drawn last on every picture (autosave.cpp)
}
