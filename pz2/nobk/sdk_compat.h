#pragma once

// What the F1 panel copied from the Xbox SDK (sdk/xam_ui_panel.inc) needs from the SDK around it, made for the PS2 runner, here for the PS3 one (copied from ps2-native-recomp-nobk 2ae4590). Same names and
// the same behaviour as in rexglue-sdk-nobk, so the copied code compiles unchanged:
//   rex::ui::ImGuiDialog / ImGuiDrawer   a dialog draws once per frame until it closes itself (then it is deleted, waiters woken)
//   rex::ui::ImmediateDrawer / Texture   textures for avatars, previews and achievement icons (Direct3D 12, panel_d3d12.cpp)
//   rex::ui::WindowedAppContext          "run this on the UI thread": queued for the next frame the window thread draws
//   rex::input::InputSystem              the controllers for the panel (cellPad, panel_host.cpp) and the game's input block
//   REX_KERNEL_STATE(), cvars, logging   the few calls the panel makes; the Xbox notification calls do nothing here
// Nothing here knows the PS3: panel_host.cpp connects it to the runner.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#ifdef _WIN32
#define REX_PLATFORM_WIN32 1
#else
#define REX_PLATFORM_WIN32 0
#endif

using u32 = std::uint32_t;
using X_RESULT = std::uint32_t;
constexpr X_RESULT X_ERROR_SUCCESS = 0;
constexpr X_RESULT X_ERROR_IO_PENDING = 0x3E5;

// ---- cvars: plain variables here (the runner sets them, panel_host.h)
#define REXCVAR_DEFINE_BOOL(name, value, category, help) bool cvar_##name = value;
#define REXCVAR_DEFINE_STRING(name, value, category, help) std::string cvar_##name = value;
#define REXCVAR_DEFINE_DOUBLE(name, value, category, help) double cvar_##name = value;
#define REXCVAR_GET(name) cvar_##name

// ---- logging with the SDK's "{}" places
namespace rex::compat {
inline void format_into(std::string &out, const char *f) { out += f; }
template <typename T> std::string as_text(const T &v) {
    if constexpr (std::is_same_v<T, std::string>) return v;
    else if constexpr (std::is_convertible_v<T, const char *>) return std::string(v ? v : "");
    else if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
    else return std::to_string(v);
}
template <typename T, typename... R> void format_into(std::string &out, const char *f, const T &v, const R &...rest) {
    for (; *f; ++f) {
        if (f[0] == '{' && f[1] == '}') {
            out += as_text(v);
            return format_into(out, f + 2, rest...);
        }
        out += *f;
    }
}
template <typename... A> void log_line(const char *f, const A &...a) {
    std::string s;
    format_into(s, f, a...);
    std::fprintf(stderr, "%s\n", s.c_str());
}
}  // namespace rex::compat
#define REXKRNL_INFO(...) ::rex::compat::log_line(__VA_ARGS__)
#define REXKRNL_DEBUG(...) ((void)0)
#define REXLOG_INFO(...) ::rex::compat::log_line(__VA_ARGS__)
#define XLOG_INFO(...) ::rex::compat::log_line(__VA_ARGS__)
#define XKRNL_INFO(...) ::rex::compat::log_line(__VA_ARGS__)

namespace rex::thread {
class Fence {
public:
    void Signal() {
        std::lock_guard<std::mutex> l(m_);
        done_ = true;
        cv_.notify_all();
    }
    void Wait() {
        std::unique_lock<std::mutex> l(m_);
        cv_.wait(l, [this] { return done_; });
    }
private:
    std::mutex m_;
    std::condition_variable cv_;
    bool done_ = false;
};
template <typename D> void Sleep(D d) { std::this_thread::sleep_for(d); }
}  // namespace rex::thread

namespace rex::system {
struct AchievementInfo {
    std::uint32_t id = 0;
    std::string label, description, unachieved_description, icon_path;
    std::uint32_t image_id = 0, gamerscore = 0, flags = 0;
};
// The game's achievements as the panel lists them (AWARDS tab, achievement card). The runner fills it (panel_host.h).
class AchievementStore {
public:
    std::vector<AchievementInfo> ListAchievements() const;
    bool IsUnlocked(std::uint32_t id) const;
    std::uint64_t GetUnlockTime(std::uint32_t id) const;
};
}  // namespace rex::system

namespace rex::ui {
enum class ImmediateTextureFilter { kNearest, kLinear };
// A texture ImGui can draw: ImTextureID is a pointer to one of these (panel_d3d12.cpp).
class ImmediateTexture {
public:
    virtual ~ImmediateTexture() = default;
    std::uint32_t width = 0, height = 0;
};
class ImmediateDrawer {
public:
    virtual ~ImmediateDrawer() = default;
    virtual std::unique_ptr<ImmediateTexture> CreateTexture(std::uint32_t width, std::uint32_t height, ImmediateTextureFilter filter, bool repeat,
                                                            const std::uint8_t *rgba) = 0;
};
std::vector<std::uint8_t> DecodeImageRGBA(const std::uint8_t *data, std::size_t size, int &out_width, int &out_height);

class ImGuiDialog;
class ImGuiDrawer {
public:
    ImGuiIO &GetIO() { return ImGui::GetIO(); }
    void AddDialog(ImGuiDialog *d);
    void RemoveDialog(ImGuiDialog *d);
    bool HasDialogs();
    ImmediateDrawer *immediate_drawer() const { return immediate_; }
    void set_immediate_drawer(ImmediateDrawer *d) { immediate_ = d; }
    void DrawDialogs();  // the window thread, between ImGui::NewFrame() and ImGui::Render()
private:
    std::recursive_mutex mutex_;
    std::vector<ImGuiDialog *> dialogs_;
    ImmediateDrawer *immediate_ = nullptr;
};
class ImGuiDialog {
public:
    virtual ~ImGuiDialog() {
        drawer_->RemoveDialog(this);
        for (auto *f : fences_) f->Signal();
    }
    void Then(rex::thread::Fence *f) { fences_.push_back(f); }
    void Draw() {
        OnDraw(GetIO());
        if (close_pending_) {
            OnClose();
            delete this;
        }
    }
protected:
    explicit ImGuiDialog(ImGuiDrawer *d) : drawer_(d) { drawer_->AddDialog(this); }
    ImGuiDrawer *imgui_drawer() const { return drawer_; }
    ImGuiIO &GetIO() { return drawer_->GetIO(); }
    void Close() { close_pending_ = true; }
    virtual void OnShow() {}
    virtual void OnClose() {}
    virtual void OnDraw(ImGuiIO &io) { (void)io; }
private:
    ImGuiDrawer *drawer_;
    bool close_pending_ = false;
    std::vector<rex::thread::Fence *> fences_;
};
inline void ImGuiDrawer::AddDialog(ImGuiDialog *d) {
    std::lock_guard<std::recursive_mutex> l(mutex_);
    dialogs_.push_back(d);
}
inline void ImGuiDrawer::RemoveDialog(ImGuiDialog *d) {
    std::lock_guard<std::recursive_mutex> l(mutex_);
    for (auto i = dialogs_.begin(); i != dialogs_.end(); ++i)
        if (*i == d) {
            *i = nullptr;  // DrawDialogs() drops the empty places after its loop
            break;
        }
}
inline bool ImGuiDrawer::HasDialogs() {
    std::lock_guard<std::recursive_mutex> l(mutex_);
    for (auto *d : dialogs_)
        if (d) return true;
    return false;
}
inline void ImGuiDrawer::DrawDialogs() {
    std::lock_guard<std::recursive_mutex> l(mutex_);
    for (std::size_t i = 0; i < dialogs_.size(); ++i)
        if (dialogs_[i]) dialogs_[i]->Draw();  // a dialog may close (and delete) itself, or make a new one: the list only grows here
    std::vector<ImGuiDialog *> kept;
    for (auto *d : dialogs_)
        if (d) kept.push_back(d);
    dialogs_.swap(kept);
}

// "Run on the UI thread": the window thread runs queued work at the start of its next panel frame.
class WindowedAppContext {
public:
    bool CallInUIThreadSynchronous(std::function<void()> fn);
    void CallInUIThreadDeferred(std::function<void()> fn);
    void RunQueued();  // the window thread
    std::thread::id ui_thread;
private:
    std::mutex m_;
    std::vector<std::function<void()>> queue_;
};
}  // namespace rex::ui

namespace rex::input {
struct X_INPUT_GAMEPAD {
    std::uint16_t buttons = 0;
    std::uint8_t left_trigger = 0, right_trigger = 0;
    std::int16_t thumb_lx = 0, thumb_ly = 0, thumb_rx = 0, thumb_ry = 0;
};
struct X_INPUT_STATE {
    std::uint32_t packet_number = 0;
    X_INPUT_GAMEPAD gamepad;
};
// Xbox button bits, as the panel reads them
enum : std::uint16_t {
    kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kLThumb = 0x0040, kRThumb = 0x0080,
    kLB = 0x0100, kRB = 0x0200, kGuide = 0x0400, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000
};
class InputSystem {
public:
    X_RESULT GetStateForUI(std::uint32_t user, X_INPUT_STATE *out);
    void AddUIInputBlocker() { blockers.fetch_add(1); }
    void RemoveUIInputBlocker() { blockers.fetch_sub(1); }
    std::atomic<int> blockers{0};  // > 0: the game waits (panel_host.cpp holds it)
    std::mutex pads_mutex;
    X_INPUT_STATE pads[4];
    bool connected[4] = {};
};
void SetKeyboardPadMuted(bool muted);
}  // namespace rex::input

namespace rex {
class Runtime {
public:
    rex::input::InputSystem *input_system() const { return input_; }
    rex::ui::ImGuiDrawer *imgui_drawer() const { return drawer_; }
    rex::ui::WindowedAppContext *app_context() const { return context_; }
    rex::input::InputSystem *input_ = nullptr;
    rex::ui::ImGuiDrawer *drawer_ = nullptr;
    rex::ui::WindowedAppContext *context_ = nullptr;
};
namespace system {
class KernelState {
public:
    Runtime *emulator() const { return runtime_; }
    AchievementStore &achievements() { return achievements_; }
    void BroadcastNotification(std::uint32_t, bool) {}  // XN_SYS_UI: no Xbox title to tell
    template <typename... A> void CompleteOverlappedDeferred(A &&...) {}  // never asked: the panel is always shown without an overlapped
    Runtime *runtime_ = nullptr;
    AchievementStore achievements_;
};
}  // namespace system
system::KernelState *compat_kernel_state();
}  // namespace rex
#define REX_KERNEL_STATE() (::rex::compat_kernel_state())

namespace rex::ui {
// Achievement icons: <game folder>/resources/achievements/<id>.png (or the icon_path the store gives), decoded once.
class AchievementIconCache {
public:
    AchievementIconCache(ImmediateDrawer *drawer, rex::Runtime *) : drawer_(drawer) {}
    ImmediateTexture *GetIcon(const rex::system::AchievementInfo &a);
private:
    ImmediateDrawer *drawer_;
    std::vector<std::pair<std::uint32_t, std::unique_ptr<ImmediateTexture>>> cache_;
};
}  // namespace rex::ui
