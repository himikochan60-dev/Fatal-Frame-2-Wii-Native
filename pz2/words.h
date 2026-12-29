#pragma once
#include <cstdint>
namespace pz2 {
// The game speaks of the Wii Remote: its button pictures, fifteen tutorial cards and the notes in the menu. Here they tell the keys of what is in the player's hands:
// 0 keyboard and mouse, 1 a controller with letters, 2 a PlayStation controller. Nothing of the game's own files is changed; the pictures are redrawn when they are loaded.
void words_start(uint8_t* guest_memory);
void words_update(int hands, double now);   // every frame of the window's thread; cheap when nothing changed
}
