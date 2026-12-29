#pragma once
#include <atomic>
#include <cmath>
#include "ppc_rt.h"
#include "native_renderer.h"
namespace pz2::brightness {
// Two settings, one curve: F1 > GRAPHICS > Brightness, and the game's own Options > Brightness, which only sets the gamma of the console's video output
// (VISetGamma 802B1880 keeps it at r13-43DC in tenths; 80018718 sends it from the slider at 80620BC0, never outside 1 to 20). Nothing here had read it, so that slider did nothing.
inline std::atomic<float> chosen{1.f}, made{1.f};
inline void apply() { uc::present_lift = 1 / (chosen * made); }
inline void step(ppc::Ctx& c) { const uint32_t g = ppc::rd32(c, 0x8052EA20u - 0x43DCu); const float v = g >= 1 && g <= 30 ? g / 10.f : 1.f; if (v != made) { made = v; apply(); } }   // guest thread, at the buttons
}
