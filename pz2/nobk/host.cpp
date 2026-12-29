// The panel's place in a Wii port (from nobk/panel/panel_host.cpp of the PS3 base): SDL3 for keys, mouse and controllers, the renderer's ImGui overlay
// for the picture. The renderer owns the ImGui context, its backends and the frame; we add fonts, draw the dialogs and hand textures over.
#include "host.hpp"
#include <algorithm>
#include <cmath>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include "sdk_compat.h"
#include "game_renderer.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>
namespace rex::kernel::xam {
extern bool panel_has_friends, cvar_online_panel_quit, cvar_online_back_hold;
extern std::string cvar_online_panel_theme, cvar_online_ui_language;
extern double cvar_online_panel_scale;
void OnlineSignInOpen();
bool OnlineSignInShown();
bool OnlineTextEntryOpen(const std::string&, const std::string&, std::size_t, std::function<void(bool, const std::string&)>);
}
namespace {
rex::input::InputSystem g_input; rex::ui::ImGuiDrawer g_drawer; rex::ui::WindowedAppContext g_context; rex::Runtime g_runtime; rex::system::KernelState g_kernel;
nobk::panel::Config g_config; uc::GameRenderer* g_renderer = nullptr; SDL_Window* g_window = nullptr; std::atomic<bool> g_live{false}; bool g_drawing = false;
std::mutex g_text_mutex; std::string g_corner; std::string g_boot, g_boot_line; std::vector<nobk::panel::Achievement> g_achievements;
std::vector<SDL_Gamepad*> g_pads; void (*g_screen_draw)() = nullptr; bool (*g_screen_event)(const SDL_Event&) = nullptr; std::atomic<bool> g_screen_open{false};

// ---- pictures: ImGui's own dynamic textures. The panel's draw calls carry a pointer to one of these as the texture; frame_end() swaps it for the real one.
struct Texture;
std::unordered_map<const void*, Texture*> g_textures; std::vector<ImTextureData*> g_retired;
struct Texture final : rex::ui::ImmediateTexture {
    ImTextureData* data = nullptr;
    ~Texture() override { g_textures.erase(static_cast<rex::ui::ImmediateTexture*>(this)); if (data) { data->WantDestroyNextFrame = true; g_retired.push_back(data); } }
};
struct Drawer final : rex::ui::ImmediateDrawer {
    std::unique_ptr<rex::ui::ImmediateTexture> CreateTexture(std::uint32_t w, std::uint32_t h, rex::ui::ImmediateTextureFilter, bool, const std::uint8_t* rgba) override {
        auto t = std::make_unique<Texture>(); t->width = w; t->height = h; t->data = IM_NEW(ImTextureData)(); t->data->Create(ImTextureFormat_RGBA32, int(w), int(h));
        std::memcpy(t->data->GetPixels(), rgba, std::size_t(w) * h * 4); t->data->UseColors = true; t->data->RefCount = 1; ImGui::RegisterUserTexture(t->data);
        g_textures[static_cast<rex::ui::ImmediateTexture*>(t.get())] = t.get(); return t;
    }
} g_textures_drawer;
void swap_textures(ImDrawList* list) {
    if (!list) return;
    const auto swap = [](ImTextureRef& ref) {
        if (ref._TexData || !ref._TexID) return;
        if (auto i = g_textures.find(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(ref._TexID))); i != g_textures.end()) ref = i->second->data->GetTexRef();
    };
    for (auto& c : list->CmdBuffer) swap(c.TexRef);
}
void frame_end() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    for (ImGuiWindow* w : g.Windows) if (w->Active) swap_textures(w->DrawList);
    for (ImGuiViewportP* v : g.Viewports) for (ImDrawList* l : v->BgFgDrawLists) swap_textures(l);
    for (std::size_t i = 0; i < g_retired.size();) {   // the backend lets go of a picture a few frames after it was asked to
        ImTextureData* t = g_retired[i];
        if (t->Status == ImTextureStatus_OK) { t->SetStatus(ImTextureStatus_WantDestroy); ++i; continue; }
        if (t->Status == ImTextureStatus_WantDestroy) { ++i; continue; }
        if (t->Status == ImTextureStatus_WantCreate) t->SetStatus(ImTextureStatus_Destroyed);
        ImGui::UnregisterUserTexture(t); IM_DELETE(t); g_retired.erase(g_retired.begin() + std::ptrdiff_t(i));
    }
}
ImFont* load_font(const std::string& own, float px) {
    std::vector<std::string> tries; if (!own.empty()) tries.push_back(own);
#ifdef _WIN32
    tries.insert(tries.end(), {"C:\\Windows\\Fonts\\bahnschrift.ttf", "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf"});
#else
    tries.insert(tries.end(), {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"});
#endif
    std::error_code ec;
    for (const auto& f : tries) if (std::filesystem::exists(std::filesystem::u8path(f), ec)) if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(f.c_str(), px)) return font;
    return nullptr;
}
void setup() {   // once, the renderer's overlay context is current
    ImGuiIO& io = ImGui::GetIO(); io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    const std::string dir = g_config.fonts_dir.empty() ? std::string() : g_config.fonts_dir + "/";
    ImFont *body = load_font(dir.empty() ? "" : dir + "body.ttf", 32.f), *title = dir.empty() ? nullptr : load_font(dir + "title.ttf", 32.f);
    if (!body) body = io.Fonts->AddFontDefault();
    rex::kernel::xam::OnlineSocialSetFonts(body, title ? title : body);
}
void build() {
    g_context.ui_thread = std::this_thread::get_id(); g_drawing = true; g_context.RunQueued();
    std::string corner, boot, boot_line; { std::lock_guard l(g_text_mutex); corner = g_corner; boot = g_boot; boot_line = g_boot_line; }
    ImGuiIO& io = ImGui::GetIO();
    if (!boot.empty()) {
        ImDrawList* d = ImGui::GetBackgroundDrawList(); ImFont* f = ImGui::GetFont(); const float big = io.DisplaySize.y / 14.f, small = big * .36f, t = float(ImGui::GetTime());
        const ImVec2 a = f->CalcTextSizeA(big, FLT_MAX, 0.f, boot.c_str()), b = f->CalcTextSizeA(small, FLT_MAX, 0.f, boot_line.c_str()); const float cx = io.DisplaySize.x / 2, cy = io.DisplaySize.y / 2;
        d->AddText(f, big, {cx - a.x / 2, cy - a.y}, IM_COL32(214, 206, 196, 255), boot.c_str()); d->AddRectFilled({cx - big * 1.6f, cy + big * .28f}, {cx + big * 1.6f, cy + big * .31f}, IM_COL32(150, 24, 28, int(150 + 90 * std::sin(t * 3))));
        d->AddText(f, small, {cx - b.x / 2, cy + big * .6f}, IM_COL32(150, 140, 132, 255), boot_line.c_str());
    }
    if (!corner.empty()) {
        const float px = std::max(15.f, io.DisplaySize.y / 54.f); ImDrawList* d = ImGui::GetBackgroundDrawList();
        const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0.f, corner.c_str()); const float x = io.DisplaySize.x - size.x - px * 1.5f;
        d->AddRectFilled({x, px * .5f}, {x + size.x + px, px * .9f + size.y}, IM_COL32(0, 0, 0, 150), px * .3f);
        d->AddText(ImGui::GetFont(), px, {x + px * .5f, px * .7f}, IM_COL32(255, 255, 255, 255), corner.c_str());
    }
    if (g_screen_draw) g_screen_draw();
    if (g_drawer.HasDialogs()) g_drawer.DrawDialogs();
    frame_end();
}
void read_pads() {
    static const struct { SDL_GamepadButton sdl; std::uint16_t xbox; } map[] = {{SDL_GAMEPAD_BUTTON_DPAD_UP, rex::input::kUp}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, rex::input::kDown},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, rex::input::kLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, rex::input::kRight}, {SDL_GAMEPAD_BUTTON_START, rex::input::kStart}, {SDL_GAMEPAD_BUTTON_BACK, rex::input::kBack},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, rex::input::kLThumb}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, rex::input::kRThumb}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, rex::input::kLB}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, rex::input::kRB},
        {SDL_GAMEPAD_BUTTON_SOUTH, rex::input::kA}, {SDL_GAMEPAD_BUTTON_EAST, rex::input::kB}, {SDL_GAMEPAD_BUTTON_WEST, rex::input::kX}, {SDL_GAMEPAD_BUTTON_NORTH, rex::input::kY}};
    std::lock_guard l(g_input.pads_mutex);
    for (std::size_t port = 0; port < 4; ++port) {
        const bool there = port < g_pads.size() && g_pads[port] && SDL_GamepadConnected(g_pads[port]); g_input.connected[port] = there;
        auto& p = g_input.pads[port]; ++p.packet_number; p.gamepad = {}; if (!there) continue;
        for (const auto& b : map) if (SDL_GetGamepadButton(g_pads[port], b.sdl)) p.gamepad.buttons = std::uint16_t(p.gamepad.buttons | b.xbox);
        const auto axis = [&](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(g_pads[port], a); };
        const auto flip = [](std::int16_t v) { return std::int16_t(v == -32768 ? 32767 : -v); };
        p.gamepad.thumb_lx = axis(SDL_GAMEPAD_AXIS_LEFTX); p.gamepad.thumb_ly = flip(axis(SDL_GAMEPAD_AXIS_LEFTY)); p.gamepad.thumb_rx = axis(SDL_GAMEPAD_AXIS_RIGHTX); p.gamepad.thumb_ry = flip(axis(SDL_GAMEPAD_AXIS_RIGHTY));
        p.gamepad.left_trigger = std::uint8_t(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >> 7); p.gamepad.right_trigger = std::uint8_t(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >> 7);
    }
}
}
namespace rex { system::KernelState* compat_kernel_state() { return &g_kernel; } }
namespace rex::ui {
std::vector<std::uint8_t> DecodeImageRGBA(const std::uint8_t* data, std::size_t size, int& w, int& h) {
    int n = 0; stbi_uc* p = stbi_load_from_memory(data, int(size), &w, &h, &n, 4); if (!p) return {};
    std::vector<std::uint8_t> v(p, p + std::size_t(w) * h * 4); stbi_image_free(p); return v;
}
ImmediateTexture* AchievementIconCache::GetIcon(const rex::system::AchievementInfo& a) {
    for (auto& c : cache_) if (c.first == a.id) return c.second.get();
    std::unique_ptr<ImmediateTexture> t;
    if (!a.icon_path.empty()) if (std::size_t n = 0; void* bytes = SDL_LoadFile(a.icon_path.c_str(), &n)) {
        int w = 0, h = 0; const auto rgba = DecodeImageRGBA(static_cast<const std::uint8_t*>(bytes), n, w, h); SDL_free(bytes);
        if (!rgba.empty() && drawer_) t = drawer_->CreateTexture(std::uint32_t(w), std::uint32_t(h), ImmediateTextureFilter::kLinear, false, rgba.data());
    }
    cache_.emplace_back(a.id, std::move(t)); return cache_.back().second.get();
}
bool WindowedAppContext::CallInUIThreadSynchronous(std::function<void()> fn) {
    if (std::this_thread::get_id() == ui_thread) { fn(); return true; }
    rex::thread::Fence done; CallInUIThreadDeferred([&] { fn(); done.Signal(); }); done.Wait(); return true;
}
void WindowedAppContext::CallInUIThreadDeferred(std::function<void()> fn) { std::lock_guard l(m_); queue_.push_back(std::move(fn)); }
void WindowedAppContext::RunQueued() { std::vector<std::function<void()>> q; { std::lock_guard l(m_); q.swap(queue_); } for (auto& f : q) f(); }
}
namespace rex::input {
X_RESULT InputSystem::GetStateForUI(std::uint32_t user, X_INPUT_STATE* out) {
    if (user >= 4) return 0x48F;
    std::lock_guard l(pads_mutex); if (!connected[user]) return 0x48F;
    *out = pads[user]; return X_ERROR_SUCCESS;
}
void SetKeyboardPadMuted(bool) {}   // pad.cpp asks open()
}
namespace rex::system {
std::vector<AchievementInfo> AchievementStore::ListAchievements() const {
    std::lock_guard l(g_text_mutex); std::vector<AchievementInfo> out;
    for (const auto& a : g_achievements) { AchievementInfo i; i.id = a.id; i.label = a.name; i.description = a.description; i.unachieved_description = a.locked_description.empty() ? a.description : a.locked_description; i.icon_path = a.icon; out.push_back(i); }
    return out;
}
bool AchievementStore::IsUnlocked(std::uint32_t id) const { return GetUnlockTime(id) != 0; }
std::uint64_t AchievementStore::GetUnlockTime(std::uint32_t id) const {   // a FILETIME, as on the Xbox
    std::lock_guard l(g_text_mutex);
    for (const auto& a : g_achievements) if (a.id == id) return a.unlocked_at ? (a.unlocked_at + 11644473600ull) * 10000000ull : 0;
    return 0;
}
}
namespace nobk::panel {
namespace xam = rex::kernel::xam;
void start(const Config& config, uc::GameRenderer& renderer, SDL_Window* window) {
    g_config = config; g_renderer = &renderer; g_window = window;
    xam::cvar_online_panel_theme = config.theme; xam::cvar_online_panel_scale = config.scale; xam::cvar_online_ui_language = config.language;
    xam::panel_has_friends = config.friends; xam::cvar_online_panel_quit = config.quit_row; xam::cvar_online_back_hold = true;
    g_drawer.set_immediate_drawer(&g_textures_drawer); g_context.ui_thread = std::this_thread::get_id();
    g_runtime.input_ = &g_input; g_runtime.drawer_ = &g_drawer; g_runtime.context_ = &g_context; g_kernel.runtime_ = &g_runtime;
    renderer.set_menu(build, setup); g_live = true; xam::OnlineSocialStartPadWatch();
}
bool open() { return g_input.blockers.load() > 0 || g_screen_open; }
void set_screen(void (*draw)(), bool (*event)(const SDL_Event&)) { g_screen_draw = draw; g_screen_event = event; }
void set_screen_open(bool on) { g_screen_open = on; }
std::unique_ptr<rex::ui::ImmediateTexture> picture(std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba) { return g_textures_drawer.CreateTexture(w, h, rex::ui::ImmediateTextureFilter::kLinear, false, rgba); }
void show() { if (g_live) xam::OnlineSocialOpenGuide(); }
void open_tab(int tab) { if (g_live) xam::OnlineSocialOpenTab(tab); }
bool event(const SDL_Event& e) {
    if (!g_live) return false;
    if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) {
        std::lock_guard l(g_input.pads_mutex); g_pads.clear(); int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) { for (int i = 0; i < n && i < 4; ++i) g_pads.push_back(SDL_OpenGamepad(ids[i])); SDL_free(ids); }
        return false;
    }
    const bool shown = g_input.blockers.load() > 0;
    if (!shown && g_screen_open && g_screen_event && g_screen_event(e)) return true;
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.scancode == SDL_SCANCODE_F1 || e.key.scancode == SDL_SCANCODE_F7)) {
        if (e.key.scancode == SDL_SCANCODE_F1) xam::OnlineSocialOpenGuide(); else if (!shown) xam::OnlineSocialOpenAchievements();
        return true;
    }
    const bool release = e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_MOUSE_BUTTON_UP;
    if (!shown && !release) return false;
    if (g_drawing) g_renderer->menu_event(e);
    return shown && (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL);
}
void frame() {
    if (!g_live) return; read_pads();
    static bool typing = false; if (const bool wants = open() && xam::OnlineSignInShown(); wants != typing) { typing = wants; if (wants) SDL_StartTextInput(g_window); else SDL_StopTextInput(g_window); }   // here, not at the next key: that one would be lost
}
void set_corner(const std::string& text) { std::lock_guard l(g_text_mutex); g_corner = text; }
void set_boot(const std::string& title, const std::string& line) { std::lock_guard l(g_text_mutex); g_boot = title; g_boot_line = line; }
void open_sign_in() { if (g_live) xam::OnlineSignInOpen(); }
bool sign_in_shown() { return xam::OnlineSignInShown(); }
bool enter_text(const std::string& title, const std::string& text, std::size_t limit, std::function<void(bool, const std::string&)> done) { return g_live && xam::OnlineTextEntryOpen(title, text, limit, std::move(done)); }
void notice(const std::string& text) { static std::atomic<std::uint32_t> id{100}; if (g_live) xam::OnlineSocialNotice(++id, 0, text); }
void set_settings(const xam::SocialSettingsProvider& p) { xam::OnlineSocialSetSettings(p); }
void set_achievements(const std::vector<Achievement>& list) { std::lock_guard l(g_text_mutex); g_achievements = list; }
}
