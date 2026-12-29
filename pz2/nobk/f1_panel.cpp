// The F1 panel of every NOBK port, compiled for the PS3 runner: the Xbox SDK's own panel code (sdk/, copied by sync_from_sdk.py, never
// edited here) on top of sdk_compat.h. panel_host.cpp connects it to the window, the controllers and the game.

#include "sdk_compat.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <thread>

#if REX_PLATFORM_WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#undef min
#undef max
#endif

#include "sdk/online_social.h"
#include "account.hpp"

namespace rex {
namespace kernel {
namespace xam {
using namespace rex::system;

std::atomic<int> xam_dialogs_shown_{0};

bool panel_has_friends = true;  // panel_host.cpp, Config::friends
static bool PanelHasFriends() { return panel_has_friends; }
#include "sdk/xam_ui_cvars.inc"
#include "sdk/xam_ui_panel.inc"
#include "themes.inc"
#include "sign_in.inc"

}  // namespace xam
}  // namespace kernel
}  // namespace rex
