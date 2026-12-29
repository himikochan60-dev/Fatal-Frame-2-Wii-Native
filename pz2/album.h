#pragma once
#include <string>
#include <vector>
#include "render_pixels.h"
namespace pz2::album {
// The Spirit Album: every photograph is kept on this PC as sharp as the game was drawn (userdata/album); the ones the player picks (gallery.h) go to nobkonline.com.
struct Photo { std::string name; unsigned room = 0; bool sent = false; };
void start(const std::string& folder);
void taken(uc::RenderPixels picture, unsigned room);   // window's thread; the work is done on another one
std::string free_shot(uc::RenderPixels picture, unsigned room);   // a picture of the free camera, at most 1920 wide; its name, empty when it could not be kept (any thread)
std::vector<Photo> photos();                           // newest first
std::string file(const std::string& name);
void send(const std::string& name);                    // this one; signs in first when needed
bool sending(const std::string& name); bool is_sent(const std::string& name);
void frame();                                          // window's thread
void open_folder(); void open_page();
unsigned count();                                      // photographs taken since the start
}
