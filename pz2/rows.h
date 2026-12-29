#pragma once
#include <string>
#include "game_renderer.h"
struct SDL_Window;
namespace pz2 {
void rows_before(uc::GameRenderer& renderer, const std::string& settings_file);   // before the renderer's initialize()
void rows_alone(const std::string& settings_file);   // the same rows with no game yet (the window before it)
int frame_rate();
bool softened(); bool wide_wanted(); int hidden_layers(); float sight_wanted();
double render_scale();
void rows_ready(SDL_Window* window, bool leave_window);                             // after it
bool show_fps();
}
