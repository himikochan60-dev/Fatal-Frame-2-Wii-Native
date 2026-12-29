// The player's disc: found, checked, unpacked. The formats are read by nodtool (encounter/nod, MIT / Apache-2.0), a program of its own in tools/.
#include "disc.h"
#include "first.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
namespace pz2::disc {
namespace {
constexpr uint64_t kProgram = 0x59910DBEDC468FE1ull; constexpr double kWhole = 4211773079.;   // sys/main.dol of SL2P01; how much is unpacked in all
std::error_code none;
std::string utf(const fs::path& p) { const auto s = p.u8string(); return {s.begin(), s.end()}; }
fs::path from_utf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::vector<uint8_t> slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
bool is_image(const fs::path& p) { const std::string e = lower(utf(p.extension())); for (const char* k : {".iso", ".gcm", ".rvz", ".wia", ".wbfs", ".ciso", ".gcz", ".nfs", ".tgc"}) if (e == k) return e != ".nfs" || lower(utf(p.filename())) == "hif_000000.nfs"; return false; }
bool is_archive(const fs::path& p) { const std::string e = lower(utf(p.extension())); return e == ".zip" || e == ".7z" || e == ".rar"; }
fs::path game_in(const fs::path& d) { for (const char* w : {"", "DATA", "game", "disc"}) { const fs::path r = *w ? d / w : d; if (fs::exists(r / "sys/main.dol", none) && fs::is_directory(r / "files", none)) return r; } return {}; }

// ---- another program, without a window of its own; what it says goes into a file
struct Child {
#ifdef _WIN32
    HANDLE process = nullptr, job = nullptr;
    bool start(const std::vector<std::wstring>& args, const fs::path& says) {
        stop(); std::wstring line; for (const auto& a : args) { if (!line.empty()) line += L' '; line += L'"' + a + L'"'; }
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE out = CreateFileW(says.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = out; PROCESS_INFORMATION pi{};
        const bool ok = CreateProcessW(args[0].find(L'\\') == std::wstring::npos ? nullptr : args[0].c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);
        if (out != INVALID_HANDLE_VALUE) CloseHandle(out); if (!ok) return false;
        job = CreateJobObjectW(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{}; l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;   // it ends with us
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l); AssignProcessToJobObject(job, pi.hProcess); ResumeThread(pi.hThread); CloseHandle(pi.hThread); process = pi.hProcess; return true;
    }
    bool done(int& code) { if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false; DWORD c = 1; GetExitCodeProcess(process, &c); code = int(c); stop(); return true; }
    void stop() { if (process) { if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) { TerminateProcess(process, 1); WaitForSingleObject(process, 5000); } CloseHandle(process); process = nullptr; } if (job) { CloseHandle(job); job = nullptr; } }
#else
    pid_t process = 0;
    bool start(const std::vector<std::string>& args, const fs::path& says) {
        stop(); process = fork(); if (process) return process > 0;
        const int f = open(says.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644); dup2(f, 1); dup2(f, 2); std::vector<char*> a; for (const auto& s : args) a.push_back(const_cast<char*>(s.c_str())); a.push_back(nullptr); execvp(a[0], a.data()); _exit(127);
    }
    bool done(int& code) { int s; if (waitpid(process, &s, WNOHANG) != process) return false; code = WIFEXITED(s) ? WEXITSTATUS(s) : 1; process = 0; return true; }
    void stop() { if (process > 0) { kill(process, SIGKILL); int s; waitpid(process, &s, 0); process = 0; } }
#endif
    ~Child() { stop(); }
};
auto arg(const fs::path& p) { return p.native(); }

std::mutex picked_lock; std::string picked; bool picked_new = false;
void SDLCALL on_pick(void*, const char* const* list, int) { if (list && *list) { std::lock_guard g(picked_lock); picked = *list; picked_new = true; } }
fs::path tool(const fs::path& home) {
#ifdef _WIN32
    for (const char* w : {"tools/nodtool.exe", "../../tools/nodtool-windows-x86_64.exe"})
#else
    for (const char* w : {"tools/nodtool", "../../tools/nodtool-linux-x86_64"})
#endif
        if (fs::exists(home / w, none)) return home / w;
    return {};
}
struct Size { std::thread t; std::atomic<bool> end{false}; std::atomic<double> bytes{0};   // how much is there already, counted beside the window
    void start(fs::path d) { stop(); end = false; bytes = 0; t = std::thread([this, d] { while (!end) { double n = 0; std::error_code e; for (fs::recursive_directory_iterator i(d, e), z; !e && i != z; i.increment(e)) { std::error_code f; if (i->is_regular_file(f)) n += double(i->file_size(f)); if (end) return; } bytes = n; for (int k = 0; k < 20 && !end; ++k) SDL_Delay(50); } }); }
    void stop() { end = true; if (t.joinable()) t.join(); } ~Size() { stop(); } };
}

std::string wrong(const fs::path& root) {
    const auto name = slurp(root / "sys/boot.bin"); const std::string id(name.begin(), name.begin() + std::min<size_t>(name.size(), 6)); uint64_t sum = 0xCBF29CE484222325ull; for (const auto b : slurp(root / "sys/main.dol")) sum = (sum ^ b) * 0x100000001B3ull;
    if (id == "SL2P01" && sum == kProgram) return {};
    std::fprintf(stderr, "[disc] refused: %s %016llX\n", id.c_str(), (unsigned long long)sum);
    return id != "SL2P01" ? "These files are from another game or another region (" + (id.empty() ? std::string("no name") : id) + "). The European disc of Project Zero 2 is needed (SL2P01)." : "The game's program (sys/main.dol) is changed or damaged. Please unpack your own European disc (SL2P01) again.";
}
fs::path find(const fs::path& home) {
    { std::ifstream in(home / "userdata/game_folder.txt"); std::string s; if (std::getline(in, s) && !s.empty()) if (const fs::path g = game_in(from_utf(s)); !g.empty()) return g; }
    for (const char* where : {"game", "disc", "../../disc", "../disc"}) if (fs::exists(home / where / "sys/main.dol", none)) return home / where;
    return {};
}

fs::path ask(first::Window& w, const fs::path& home, const fs::path& image, const fs::path& into, const fs::path& shots) {
    enum class At { choose, archive, check, unpack, done } at = At::choose; const fs::path target = into.empty() ? home / "game" : into, part = fs::path(target) += ".part", loose = fs::path(target) += ".archive", says = home / "userdata/disc_tool.txt";
    fs::create_directories(home / "userdata", none); std::vector<fs::path> found; std::string bad; fs::path now, result; Child child; Size size; int focus = 0; bool quit = false; uint64_t began = SDL_GetTicks(), ended = 0;
    const auto look = [&](const fs::path& d) { std::error_code e; for (fs::directory_iterator i(d, e), z; !e && i != z; i.increment(e)) if (i->is_regular_file(none) && is_image(i->path()) && found.size() < 3) found.push_back(fs::weakly_canonical(i->path(), none)); };
    look(home); look(home / ".."); if (found.empty()) look(home / "../.."); std::sort(found.begin(), found.end()); found.erase(std::unique(found.begin(), found.end()), found.end());
    const auto fail = [&](const std::string& why) { child.stop(); size.stop(); fs::remove_all(part, none); fs::remove_all(loose, none); bad = why; at = At::choose; focus = 0; std::fprintf(stderr, "[disc] %s\n", why.c_str()); };
    const auto run = [&](std::vector<fs::path> a) { std::vector<fs::path::string_type> args; for (const auto& p : a) args.push_back(arg(p)); return child.start(args, says); };
    const auto room = [&](double need) { fs::path d = target.parent_path(); const auto s = fs::space(d.empty() ? fs::path(".") : d, none); return double(s.available) > need; };
    const auto check = [&](const fs::path& p) { const fs::path t = tool(home); if (t.empty()) return fail("tools/nodtool is missing from this folder. Please install the game again."); now = p; at = At::check; if (!run({t, "info", p})) fail("tools/nodtool could not be started. An antivirus program may be holding it back."); };
    const auto take = [&](const fs::path& p) {
        bad.clear(); began = SDL_GetTicks(); std::fprintf(stderr, "[disc] taken: %s\n", utf(p).c_str());
        if (fs::is_directory(p, none)) {
            if (const fs::path g = game_in(p); !g.empty()) { if (const std::string no = wrong(g); !no.empty()) return fail(no); std::ofstream(home / "userdata/game_folder.txt") << utf(fs::absolute(g, none)); result = g; at = At::done; ended = SDL_GetTicks(); w.flash(); return; }
            for (fs::directory_iterator i(p, none), z; i != z; ++i) if (i->is_regular_file(none) && is_image(i->path())) return check(i->path());
            return fail("There is no disc image and no unpacked game in that folder.");
        }
        if (is_archive(p)) { if (!room(double(fs::file_size(p, none)) * 1.3 + kWhole + 4.7e9)) return fail("Not enough free space to open this archive here (about 10 GB). Unpack it yourself and choose the disc image."); fs::remove_all(loose, none); fs::create_directories(loose, none); now = p; at = At::archive; size.start(loose); if (!run({"tar", "-xf", p, "-C", loose})) fail("This archive could not be opened. Unpack it yourself and choose the disc image."); return; }
        const std::string e = lower(utf(p.extension())); if (e.size() == 5 && e.starts_with(".wbf") && e != ".wbfs") { fs::path first = p; first.replace_extension(".wbfs"); if (fs::exists(first, none)) return check(first); }
        check(p);
    };
    const auto pick = [&] { static const SDL_DialogFileFilter kinds[] = {{"Wii disc images", "iso;rvz;wbfs;wia;ciso;gcz;gcm;nfs;tgc;zip;7z;rar"}, {"All files", "*"}}; SDL_ShowOpenFileDialog(on_pick, nullptr, w.window, kinds, 2, utf(home).c_str(), false); };
    if (!image.empty()) take(image);
    while (!quit) {
        // what there is to press
        struct Button { std::string s; float y; }; std::vector<Button> b; if (at == At::choose) { float y = found.size() > 1 ? 640.f : 676.f; for (const auto& f : found) { b.push_back({w.fit(utf(f.filename()), 34, 900), y}); y += 60; } b.push_back({found.empty() ? "Choose the disc image" : "Choose another file", y}); }
        else if (at != At::done) b.push_back({"Cancel", 818});
        const auto press = [&](int i) { if (i < 0 || i >= int(b.size())) return; if (at == At::choose) { if (i < int(found.size())) take(fs::path(found[i])); else pick(); } else if (at != At::done) { fail(""); } };
        SDL_Event e; bool drew = false; while (SDL_PollEvent(&e)) {
            w.note(e); SDL_ConvertEventToRenderCoordinates(w.r, &e); const int n = std::max<int>(1, int(b.size()));
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
            else if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && at == At::choose) { take(from_utf(e.drop.data)); break; }
            else if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) { const float x = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.x : e.button.x, y = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.y : e.button.y; for (int i = 0; i < int(b.size()); ++i) if (x > first::kGlassX && x < first::kGlassX + first::kGlassW && y >= b[i].y && y < b[i].y + 58) { focus = i; if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) { press(i); drew = true; } } if (drew) break; }
            else { const bool key = e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat, but = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN; const auto k = key ? e.key.scancode : SDL_SCANCODE_UNKNOWN; const int g = but ? e.gbutton.button : -1;
                if (k == SDL_SCANCODE_DOWN || k == SDL_SCANCODE_S || g == SDL_GAMEPAD_BUTTON_DPAD_DOWN) focus = (focus + 1) % n; else if (k == SDL_SCANCODE_UP || k == SDL_SCANCODE_W || g == SDL_GAMEPAD_BUTTON_DPAD_UP) focus = (focus + n - 1) % n;
                else if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER || k == SDL_SCANCODE_E || k == SDL_SCANCODE_SPACE || g == SDL_GAMEPAD_BUTTON_SOUTH) { press(focus); break; } else if (k == SDL_SCANCODE_ESCAPE || g == SDL_GAMEPAD_BUTTON_EAST) { if (at == At::choose) quit = true; else if (at != At::done) { fail(""); break; } } }
        }
        { std::string p; { std::lock_guard g(picked_lock); if (picked_new) p = picked, picked_new = false; } if (!p.empty() && at == At::choose) take(from_utf(p)); }
        if (image.empty() && !shots.empty() && at == At::choose && bad.empty() && SDL_GetTicks() - began > 3000) { press(0); began = SDL_GetTicks(); }   // tests: the first line is pressed
        int code = 0;
        if (at == At::archive && child.done(code)) { size.stop(); fs::path in; if (!code) for (fs::recursive_directory_iterator i(loose, none), z; i != z; i.increment(none)) if (i->is_regular_file(none) && is_image(i->path())) { in = i->path(); break; } if (in.empty()) fail(code ? "This archive could not be opened. Unpack it yourself and choose the disc image." : "There is no Wii disc image in this archive."); else check(in); }
        else if (at == At::check && child.done(code)) {
            const auto t = slurp(says); const std::string s(t.begin(), t.end()); const size_t i = s.find("Game ID: "); const std::string id = i == std::string::npos ? "" : s.substr(i + 9, 6);
            if (code || id.empty()) fail("This file could not be read as a Wii disc. It may be damaged or not complete."); else if (id != "SL2P01") fail("This is another game or another region (" + id + "). The European disc is needed (SL2P01).");
            else if (fs::exists(target, none) && !into.empty()) fail("The folder for the test is there already."); else if (!room(kWhole + 2e8)) fail("Not enough free space here: the game needs about 4.4 GB.");
            else { fs::remove_all(part, none); fs::create_directories(part, none); if (!fs::is_directory(part, none)) fail("This folder cannot be written to. Move the game to a folder of your own, not Program Files."); else { at = At::unpack; size.start(part); if (!run({tool(home), "extract", "-q", now, part})) fail("tools/nodtool could not be started. An antivirus program may be holding it back."); } }
        }
        else if (at == At::unpack && child.done(code)) {
            size.stop(); const fs::path g = game_in(part);
            if (code || g.empty()) fail("Unpacking stopped before the end. The disc image may be damaged, or the drive is full."); else if (const std::string no = wrong(g); !no.empty()) fail(no);
            else { std::error_code no_move; if (fs::exists(target, none)) fs::rename(target, fs::path(target) += ".old" + std::to_string(SDL_GetTicks()), none); fs::rename(part, target, no_move); for (int k = 0; no_move && k < 20; ++k) { SDL_Delay(250); fs::rename(part, target, no_move); } fs::remove_all(loose, none); if (no_move) fail("The unpacked folder could not be given its name. Another program may be using it."); else { result = game_in(target); at = At::done; ended = SDL_GetTicks(); w.flash(); std::fprintf(stderr, "[disc] unpacked in %.1f s\n", (ended - began) / 1000.); } }
        }
        // ---- the picture
        const double done = at == At::done ? 1 : at == At::unpack ? std::min(.995, size.bytes / kWhole) : at == At::archive ? std::min(.99, size.bytes / 4.7e9) : 0; const bool turns = at != At::choose;
        w.begin(turns ? .66f : .82f, turns ? float(done) : -1, float(done), turns ? at == At::unpack ? "Unpacking" : at == At::done ? "Ready" : "One moment" : "The disc"); using namespace first;
        if (at == At::choose) {
            const SDL_Vertex shade[4] = {{{kGlassX, 440}, {0, 0, 0, 0}, {}}, {{kGlassX + kGlassW, 440}, {0, 0, 0, 0}, {}}, {{kGlassX + kGlassW, 600}, {.02f, .015f, .02f, .92f}, {}}, {{kGlassX, 600}, {.02f, .015f, .02f, .92f}, {}}}; const int n[6] = {0, 1, 2, 0, 2, 3}; SDL_RenderGeometry(w.r, nullptr, shade, 4, n, 6); w.box(kGlassX, 600, kGlassW, kGlassY + kGlassH - 600, {5, 4, 5, 235});
            const float up = found.size() > 1 ? -36.f : 0.f; w.text("Your own disc is needed once", 958, 562 + up, 48, kText, .5f); if (bad.empty()) w.text("ISO, RVZ, WBFS, WIA, CISO, GCZ, NFS or an unpacked folder. It can be dropped here too.", 958, 626 + up, 25, kDim, .5f); else w.lines(bad, 958, (found.size() > 1 ? 582.f : 620.f), 25, kRed, 960, .5f);
        } else {
            const SDL_Vertex shade[4] = {{{kGlassX, 700}, {0, 0, 0, 0}, {}}, {{kGlassX + kGlassW, 700}, {0, 0, 0, 0}, {}}, {{kGlassX + kGlassW, 888}, {.02f, .015f, .02f, .96f}, {}}, {{kGlassX, 888}, {.02f, .015f, .02f, .96f}, {}}}; const int n[6] = {0, 1, 2, 0, 2, 3}; SDL_RenderGeometry(w.r, nullptr, shade, 4, n, 6);
            const double gone = (SDL_GetTicks() - began) / 1000.; char line[96] = ""; const int left = at == At::unpack && done > .04 ? int(gone / done * (1 - done)) + 1 : 0; std::snprintf(line, sizeof line, "%d %%", int(done * 100)); if (at == At::unpack || at == At::archive || at == At::done) w.text(line, 958, 452, 92, kLit, .5f);
            if (left) { std::snprintf(line, sizeof line, left > 90 ? "about %d minutes" : "about %d seconds", left > 90 ? (left + 30) / 60 : left); w.text(line, 958, 552, 30, kGold, .5f); }
            w.text(at == At::archive ? "Opening the archive" : at == At::check ? "Looking at the disc" : at == At::unpack ? "Unpacking the game, only this once" : "Ready", 958, 772, 34, kText, .5f);
        }
        b.clear(); if (at == At::choose) { float y = found.size() > 1 ? 640.f : 676.f; for (const auto& f : found) { b.push_back({w.fit(utf(f.filename()), 34, 900), y}); y += 60; } b.push_back({found.empty() ? "Choose the disc image" : "Choose another file", y}); } else if (at != At::done) b.push_back({"Cancel", 818});
        focus = std::clamp(focus, 0, std::max(0, int(b.size()) - 1)); for (int i = 0; i < int(b.size()); ++i) { const bool on = i == focus; if (on) turns ? w.band(778, b[i].y, 360, 56, true) : w.band(kGlassX, b[i].y, kGlassW, 58, true); w.text(b[i].s, 958, b[i].y + 8, 34, on ? kLit : Colour{190, 173, 150}, .5f); }
        w.keep(shots); w.end(); if (at == At::done && SDL_GetTicks() - ended > 900) break; if (!image.empty() && at == At::choose) quit = true;   // a test ends with its first answer
    }
    child.stop(); size.stop(); if (at != At::done) { fs::remove_all(part, none); fs::remove_all(loose, none); result.clear(); } return result;
}
}
