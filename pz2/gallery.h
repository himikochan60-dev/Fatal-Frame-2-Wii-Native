#pragma once
union SDL_Event;
namespace pz2::gallery {
// The player's photographs, over the game: P or D-pad up. Left and right choose, E / A sends the one in the middle to the Spirit Album.
void start();
void open();
bool event(const SDL_Event& e);   // while it is open: true = ours
}
