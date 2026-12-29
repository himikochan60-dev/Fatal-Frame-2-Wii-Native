#include <vector>
#include <sstream>
#include <optional>
// Project Zero 2 for PC: start-up and main loop. The guest runs on its own thread; this thread owns the window and the renderer.
#include "clock.h"
#include "dispatch.h"
#include "dol.h"
#include "dvdfs.h"
#include "fatal.h"
#include "game_renderer.h"
#include "guest_mem.h"
#include "gx_stream.h"
#include "smooth.h"
#include "profile.h"
#include "ax_audio.h"
#include "audio_output.h"
#include "rows.h"
#include "nobk/host.hpp"
#include "nobk/account.hpp"
#include "hle/os.h"
#include "hle/save.h"
#include "lowmem.h"
#include "mmio.h"
#include "pad.h"
#include "words.h"
#include "album.h"
#include "gallery.h"
#include "autosave.h"
#include "achievements.h"
#include "collection.h"
#include "language.h"
#include "updates.h"
#include "steam.h"
#include "crash.h"
#include "disc.h"
#include "first.h"
#include "photo.h"
#include "menu.h"
#include "keys.h"
#include "nobk/settings.hpp"
#include "render_pixels.h"
#include "trace.h"
#include "vi.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <cstring>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
extern const uc::FnEntry uc_functions[]; extern const size_t uc_function_count; extern const uint32_t uc_text_begin, uc_text_end;
namespace uc { void mmio_set_gx_fifo(MmioDevice*); }
namespace fs = std::filesystem;
static std::vector<uint8_t> slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
int main(int argc, char** argv) {
    fs::path root, shots, disc_image, disc_into, disc_shots; std::string steam_test, first_keys; bool first_test = false; bool steam_press = false; double late_yaw = 0, late_pitch = 0, profile_at = 0, between_at = 0; int between_n = 6; int slow = 1, hide = 0; bool free_run = false, log_look = false; bool quick = true, at_lantern = false; double crash_at = 0; bool log_end = false; std::string update_test, events, save_dir, album_dir, texture_dir; std::vector<std::pair<double, int>> speeds; double from = 0, seconds = 0, scale = 0, every = 0, dump_at = 0; int width = 1280, height = 720; std::vector<uint32_t> peeks; bool play = false; int hands = -1; struct Set { double at; std::string name, value; }; std::vector<Set> sets; struct Poke { double at; uint32_t address, value; }; std::vector<Poke> pokes; std::string api = "", script; bool validation = false, blind = false, mute = false, sized = false; std::vector<std::pair<double, int>> panels;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; const auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--disc") root = next(); else if (a == "--first") { first_test = true; first_keys = next(); } else if (a == "--steam-test") { steam_test = next(); steam_press = true; } else if (a == "--image") disc_image = next(); else if (a == "--into") disc_into = next(); else if (a == "--image-shots") disc_shots = next(); else if (a == "--seconds") seconds = std::atof(next()); else if (a == "--scale") scale = std::atof(next()); else if (a == "--shots") { shots = next(); every = std::atof(next()); }
        else if (a == "--api") api = next(); else if (a == "--keys") script = next(); else if (a == "--between") { between_at = std::atof(next()); between_n = std::atoi(next()); } else if (a == "--log-look") log_look = true; else if (a == "--late-yaw") late_yaw = std::atof(next()) / 57.29578; else if (a == "--late-pitch") late_pitch = std::atof(next()) / 57.29578; else if (a == "--free") free_run = true; else if (a == "--off") pz2::test_off = std::atoi(next()); else if (a == "--hide") hide = std::atoi(next()); else if (a == "--dump-textures") texture_dir = next(); else if (a == "--album") album_dir = next(); else if (a == "--slow") slow = std::atoi(next()); else if (a == "--profile") profile_at = std::atof(next()); else if (a == "--at-lantern") at_lantern = true; else if (a == "--dump-at") dump_at = std::atof(next()); else if (a == "--validation") validation = true; else if (a == "--blind") blind = true; else if (a == "--mute") mute = true; else if (a == "--peek") { std::string v = next(); for (size_t i = 0; i < v.size(); i += 9) peeks.push_back(uint32_t(std::stoul(v.substr(i, 8), nullptr, 16))); } else if (a == "--poke") { std::istringstream in(next()); std::string w; while (in >> w) { double t = 0; unsigned q = 0, v = 0; if (std::sscanf(w.c_str(), "%lf:%x:%x", &t, &q, &v) == 3) pokes.push_back({t, q, v}); } } else if (a == "--set") { std::istringstream in(next()); std::string w; while (in >> w) { const auto c = w.find(':'), d = w.find(':', c + 1); sets.push_back({std::atof(w.c_str()), w.substr(c + 1, d - c - 1), w.substr(d + 1)}); } } else if (a == "--events") events = next(); else if (a == "--route") pz2::pad_auto(-1, next()); else if (a == "--auto") pz2::pad_auto(std::atof(next())); else if (a == "--update-test") update_test = next(); else if (a == "--log-copies") { pz2::GxStream::log_copies = true; uc::log_frames = true; } else if (a == "--log-end") log_end = true; else if (a == "--crash-test") crash_at = std::atof(next()); else if (a == "--ghosts") pz2::ghosts_come(next(), true); else if (a == "--ghosts-win") pz2::ghosts_come(next(), false); else if (a == "--tour") pz2::tour(std::atoi(next())); else if (a == "--saves") save_dir = next(); else if (a == "--slow-start") quick = false; else if (a == "--hands") hands = std::atoi(next()); else if (a == "--play") { play = true; pz2::play_script(); } else if (a == "--look") pz2::look_script(next()); else if (a == "--from") from = std::atof(next()); else if (a == "--speed") { std::istringstream in(next()); std::string w; while (in >> w) speeds.push_back({std::atof(w.c_str()), std::atoi(w.c_str() + w.find(':') + 1)}); }
        else if (a == "--panel") { std::istringstream in(next()); std::string w; while (in >> w) panels.push_back({std::atof(w.c_str()), std::atoi(w.c_str() + w.find(':') + 1)}); } else if (a == "--size") { sized = true; width = std::atoi(next()); height = std::atoi(next()); } else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
    }
    const fs::path home = fs::path(SDL_GetBasePath() ? SDL_GetBasePath() : "."); std::error_code none; fs::create_directories(home / "userdata", none);
#ifdef _WIN32
    if (const HANDLE h = GetStdHandle(STD_ERROR_HANDLE); !h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN) { fs::rename(home / "userdata/log.txt", home / "userdata/log_before.txt", none); std::freopen((home / "userdata/log.txt").string().c_str(), "w", stderr); }   // started with a double click
#endif
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    const std::string set_file = (home / "userdata" / (sets.empty() && !play ? "settings.ini" : "settings_test.ini")).string(); static bool online_on = false; const auto go_online = [&] {
        if (online_on) return; online_on = true; nobk::online::on_change([] { const auto s = nobk::online::session(); nobk::panel::set_player(nobk::online::state() == nobk::online::State::signed_in ? s.name : "", s.country); });
        nobk::online::start({"zero2", (home / "userdata" / (sets.empty() && !play && !std::getenv("NOBK_API_ACCOUNT") ? "account.bin" : "account_test.bin")).string()}); };   // a test never touches the player's own sign-in
    if (root.empty() && disc_image.empty()) root = pz2::disc::find(home);
    if (const bool no_disc = !disc_image.empty() || !fs::exists(root / "sys/main.dol", none), new_player = disc_image.empty() && (first_test || (sets.empty() && !play && !fs::exists(set_file, none))); no_disc || new_player) {   // the window before the game
        pz2::first::Window w; w.quiet = mute; if (!w.open(home)) { if (no_disc) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Project Zero 2", "The game's files were not found. They belong in the folder \"game\" beside this program.", nullptr); return 1; } }
        else {
            if (no_disc) { root = pz2::disc::ask(w, home, disc_image, disc_into, disc_shots); if (root.empty() || !disc_image.empty()) { w.close(); return root.empty(); } }
            if (new_player) { w.music(root); pz2::rows_alone(set_file); if (!pz2::first::setup(w, go_online, disc_shots, first_keys)) { w.close(); return 0; } }
            w.close();
        }
    }
    if (!pz2::pad_script(script)) { std::fprintf(stderr, "bad --keys\n"); return 2; }
#ifdef _WIN32
    uc::RendererBackend backend = api == "vulkan" ? uc::RendererBackend::vulkan : uc::RendererBackend::directx12;
#else
    uc::RendererBackend backend = uc::RendererBackend::vulkan;
#endif
    auto file = slurp(root / "sys/main.dol");
    if (const std::string no = pz2::disc::wrong(root); !no.empty()) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Project Zero 2", no.c_str(), nullptr); return 1; }   // made from one disc: any other would only crash
    auto dol = uc::parse_dol(file);
    if (!dol.ok) uc::fatal("main.dol: %s", dol.error.c_str());
    uc::guest_mem_init();
    ppc::Ctx boot{}; boot.mem = uc::guest_mem_base();
    for (const auto& s : dol.image.sections) std::memcpy(boot.mem + (s.address & 0x3FFFFFFFu), file.data() + s.file_offset, s.size);
    uint8_t hdr[32]{}; auto bb = slurp(root / "sys/boot.bin"); if (bb.size() < 32) uc::fatal("sys/boot.bin is missing"); std::memcpy(hdr, bb.data(), 32);
    uc::LowMemInfo info; info.arena_lo = uc::arena_lo_after_bss(dol.image.bss_address, dol.image.bss_size);
    uc::init_lowmem(boot, hdr, info);
    gx::Packets packets; pz2::GxStream stream(boot.mem, &packets);
    static uc::RegFile pe(0x1000), rest(0x4000), b(0x8000), h(0x1000);
    auto& bus = uc::mmio_bus();
    bus.map(0xCC000000, 0x1000, stream.cp(), "cp"); bus.map(0xCC001000, 0x1000, &pe, "pe"); bus.map(0xCC002000, 0x1000, new uc::RegFile(0x1000), "vi"); bus.map(0xCC003000, 0x1000, stream.pi(), "pi"); bus.map(0xCC004000, 0x4000, &rest, "hw");
    bus.map(0xCC008000, 0x100, &stream, "fifo"); bus.map(0xCD000000, 0x8000, &b, "hw"); bus.map(0xCD800000, 0x1000, &h, "hw"); uc::mmio_set_gx_fifo(&stream);
    uc::dispatch_init(uc_functions, uc_function_count, uc_text_begin, uc_text_end);
    uc::DvdFs dvd; if (!dvd.open_root(root / "files")) uc::fatal("no files in the disc folder");
    uc::Sched sched(boot.mem); uc::SaveFs saves(save_dir.empty() ? (home / "saves").string() : save_dir); uc::save_hle_init(saves); uc::DvdSession session(dvd); uc::dvd_log(true, false);
    uc::os_hle_init(sched, boot.mem, 0x817F0000); sched.irq_ctx().r[1] = 0x817EFF00; uc::vi_hle_init(sched, uc::kViPeriodNtsc, {});
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) uc::fatal("SDL: %s", SDL_GetError());
    SDL_Window* window = SDL_CreateWindow("Project Zero 2", width, height, SDL_WINDOW_RESIZABLE | (backend == uc::RendererBackend::vulkan ? SDL_WINDOW_VULKAN : 0));
    if (!window) uc::fatal("window: %s", SDL_GetError());
    uc::GameRenderer renderer(backend);
    if (!sets.empty() || play) { fs::remove(home / "userdata/settings_test.ini", none); std::ofstream t(home / "userdata/settings_test.ini"); for (const auto& x : sets) if (x.at <= 0) t << x.name << " = " << x.value << '\n'; }
    pz2::rows_before(renderer, (fs::path(SDL_GetBasePath()) / "userdata" / (sets.empty() && !play ? "settings.ini" : "settings_test.ini")).string());
    try { renderer.initialize(window, validation, fs::path(SDL_GetBasePath()) / "data" / "shaders", scale > 0 ? scale : pz2::render_scale(), 16. / 9, false); }
    catch (const std::exception& e) { uc::fatal("renderer: %s", e.what()); }
    { const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)); std::fprintf(stderr, "[pz2] renderer ready, screen %d x %d at %.0f Hz\n", m ? m->w : 0, m ? m->h : 0, m ? m->refresh_rate : 0.f); }
    go_online();
    { nobk::panel::Config c; c.theme = "crimson"; c.friends = false; c.quit_row = true; c.fonts_dir = std::string(SDL_GetBasePath()) + "font"; nobk::panel::start(c, renderer, window); if (nobk::online::state() == nobk::online::State::signed_in) { const auto s = nobk::online::session(); nobk::panel::set_player(s.name, s.country); } }
    pz2::steam::start(home, steam_test); if (steam_press) pz2::steam::press();
    pz2::keys::start(); if (!save_dir.empty()) pz2::photo::folder(fs::path(save_dir) / "pictures"); pz2::menu::start(root, fs::path(SDL_GetBasePath()) / "data" / "menu", boot.mem); pz2::collection::start(save_dir.empty() ? home / "saves" : fs::path(save_dir), boot.mem); pz2::autosave::start(save_dir.empty() ? home / "saves" : fs::path(save_dir), boot.mem); pz2::updates::start(update_test); pz2::crash::start(home / "userdata" / "crashes", [&] { char t[200]; std::snprintf(t, sizeof t, "room %u, place %.0f %.0f %.0f, chapter %u", boot.mem[0x61F7B0], ppc::rdf32(boot, 0x8061F6E0), ppc::rdf32(boot, 0x8061F6E4), ppc::rdf32(boot, 0x8061F6E8), boot.mem[0x620A20]); return std::string(t) + "\n" + stream.summary(); }); pz2::language::start(root, boot.mem); pz2::achievements::start(save_dir.empty() ? home / "saves" : fs::path(save_dir), boot.mem); pz2::gallery::start(); pz2::rows_ready(window, sized);
    std::optional<uc::AudioOutput> audio; if (!blind) try { audio.emplace(mute); } catch (const std::exception& e) { std::fprintf(stderr, "[pz2] no sound: %s\n", e.what()); }
    uc::audio_hle_init(sched, [&audio](std::span<const int16_t> pcm) { if (audio && uc::clock_speed() == 1) audio->write(pcm); });
    pz2::pad_window(float(width), float(height)); pz2::words_start(boot.mem); pz2::album::start(album_dir.empty() ? (fs::path(SDL_GetBasePath()) / "userdata" / "album").generic_string() : album_dir);
    static uint8_t* const memory = boot.mem;   // the shot sets a counter of the player (8061F9B4) to 10; the first full picture kept after that is the photograph, still without the viewfinder
    stream.dump_textures = texture_dir; stream.looks = pz2::field_looks; stream.looked = [](double* o) { return pz2::look_done(o); };
    stream.picture_kept = [] { static bool was = false; const bool shot = memory[0x61F9B4] == 0 && memory[0x61F9B5] == 10, now = shot && !was; was = shot; if (now) std::fprintf(stderr, "[album] shot\n"); return now; };
    static std::atomic<bool> title{false}; uc::dvd_opened = [](const char* path) { pz2::autosave::opened(path); pz2::achievements::opened(path); if (std::strstr(path, "BGM000_TITLE")) title = true; else if (std::strstr(path, "savepoint_bg")) pz2::save_menu(); };
    if (quick) { pz2::pad_starting(true); stream.dark = true; uc::set_clock_speed(6); nobk::panel::set_boot("PROJECT ZERO 2", "NOBK.Online"); }   // strap picture, notices and save check go by unseen
    const uint32_t entry = dol.image.entry;
    uc::Thread* mt = sched.create(0x80663F18, 16, [entry](ppc::Ctx& c) { c.r[1] = 0x817D0000; uc::call_indirect(c, entry); }, &boot);
    std::atomic<bool> done{false};
    std::thread guest([&] { try { sched.run(mt); } catch (const std::exception& e) { std::fprintf(stderr, "[pz2] guest stopped: %s\n", e.what()); } done = true; });
    const uint64_t start = uc::now_ticks(); double report = 1, shot = std::max(every, from); uint64_t shot_serial = 0, presents = 0, last_presents = 0; int shot_index = 0;
    pz2::Smooth smooth(packets); smooth.log_look = log_look; uint64_t submission = 0, shown_at = 0; std::map<uint64_t, uint64_t> owner; pz2::Maker makers[2]; int turn = 0; pz2::Smooth::Now ahead; uint64_t took = 5000000; const pz2::Smooth::Frame* shown = nullptr; float shown_t = -1; uint64_t work_ns = 0, work_n = 0, make_ns = 0, wait_ns = 0, packet_n = 0, gpu_seen = 0; double submit_ms = 0, present_ms = 0;   // more pictures than the game counts
    std::unique_ptr<const gx::FramePacket> pending; bool quit = false; uint64_t drawn = 0;
    struct Typed { double at; std::string what; float a, b; bool sent = false, over = false; }; std::vector<Typed> typed;
    { std::istringstream in(events); std::string w; while (in >> w) { const auto c = w.find(':'), d = w.find(':', c + 1); float a = .1f, b = 0; if (d != std::string::npos) std::sscanf(w.c_str() + d + 1, "%f,%f", &a, &b); typed.push_back({std::atof(w.c_str()), w.substr(c + 1, d == std::string::npos ? d : d - c - 1), a, b}); } }
    while (!quit && !done) {
        SDL_Event e;
        for (auto& v : typed) {   // tests: real window events. "25:W:2" key held 2 s, "26:LMB:1" "26:RMB:1", "27:MOVE:120,-30" the mouse moves, "28:WHEEL:1"
            const double t = (play ? pz2::play_time() : double(uc::now_ticks() - start) / uc::kTimebaseHz) + pz2::photo::waited(); SDL_Event x{};
            if (v.what == "SHAKE" || v.what == "TAPS") {   // "20:SHAKE:30" the mouse goes back and forth, "20:TAPS:30" E again and again, both for 30 s
                if (t >= v.at && t < v.at + v.a) { static int was = -1; const int n = int(t / .07); if (n != was) { was = n; if (v.what == "SHAKE") { x.type = SDL_EVENT_MOUSE_MOTION; x.motion.xrel = n & 1 ? 90.f : -90.f; x.motion.x = x.motion.y = 100; } else { x.type = n & 1 ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP; x.key.scancode = SDL_SCANCODE_E; x.key.key = SDLK_E; x.key.down = n & 1; x.key.windowID = SDL_GetWindowID(window); } SDL_PushEvent(&x); } }
                continue;
            }
            if (!v.sent && t >= v.at) { v.sent = true; if (v.what == "PURGE") { renderer.purge(); v.over = true; continue; } if (v.what == "MIN") { SDL_MinimizeWindow(window); v.over = true; continue; } if (v.what == "BACK") { SDL_RestoreWindow(window); v.over = true; continue; } if (v.what == "FULL" || v.what == "WINDOW") { SDL_SetWindowFullscreen(window, v.what == "FULL"); v.over = true; continue; }
                if (v.what == "MOVE") { x.type = SDL_EVENT_MOUSE_MOTION; x.motion.xrel = v.a; x.motion.yrel = v.b; x.motion.x = 100; x.motion.y = 100; } else if (v.what == "WHEEL") { x.type = SDL_EVENT_MOUSE_WHEEL; x.wheel.y = v.a; } else if (v.what.starts_with("TYPE=")) { x.type = SDL_EVENT_TEXT_INPUT; x.text.text = v.what.c_str() + 5; }
                else if (v.what == "LMB" || v.what == "RMB") { x.type = SDL_EVENT_MOUSE_BUTTON_DOWN; x.button.button = v.what == "LMB" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT; } else { x.type = SDL_EVENT_KEY_DOWN; x.key.scancode = v.what == "SHIFT" ? SDL_SCANCODE_LSHIFT : SDL_GetScancodeFromName(v.what.c_str()); x.key.key = SDL_GetKeyFromScancode(x.key.scancode, SDL_KMOD_NONE, false); }
                if (x.type == SDL_EVENT_KEY_DOWN || x.type == SDL_EVENT_KEY_UP) x.key.windowID = SDL_GetWindowID(window), x.key.down = x.type == SDL_EVENT_KEY_DOWN; else if (x.type == SDL_EVENT_TEXT_INPUT) x.text.windowID = SDL_GetWindowID(window); SDL_PushEvent(&x); }
            if (v.sent && !v.over && t >= v.at + v.a && v.what != "MOVE" && v.what != "WHEEL" && !v.what.starts_with("TYPE=")) { v.over = true; const bool m = v.what == "LMB" || v.what == "RMB"; x.type = m ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_KEY_UP; if (m) x.button.button = v.what == "LMB" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT; else { x.key.scancode = v.what == "SHIFT" ? SDL_SCANCODE_LSHIFT : SDL_GetScancodeFromName(v.what.c_str()); x.key.key = SDL_GetKeyFromScancode(x.key.scancode, SDL_KMOD_NONE, false); } if (x.type == SDL_EVENT_KEY_DOWN || x.type == SDL_EVENT_KEY_UP) x.key.windowID = SDL_GetWindowID(window), x.key.down = x.type == SDL_EVENT_KEY_DOWN; else if (x.type == SDL_EVENT_TEXT_INPUT) x.text.windowID = SDL_GetWindowID(window); SDL_PushEvent(&x); }
        }
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) quit = true;
            else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) { if (e.window.data1 > 0 && e.window.data2 > 0) renderer.resize(uint32_t(e.window.data1), uint32_t(e.window.data2)); }   // minimized: the picture keeps its size, nothing is shown
            else if (e.type == SDL_EVENT_WINDOW_RESIZED) pz2::pad_window(float(e.window.data1), float(e.window.data2));
            else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) pz2::pad_focus(false); else if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) pz2::pad_focus(true);
            if (pz2::photo::event(e)) continue; const bool panel = nobk::panel::event(e); if (panel != false) continue; if (pz2::autosave::event(e)) continue;
            if ((((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) && pz2::keys::own(e) == SDL_SCANCODE_P) || (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP && pz2::look_wanted())) { if (pz2::look_wanted()) pz2::menu::photographs(); else if (!pz2::menu::open()) pz2::gallery::open(); }
            pz2::pad_event(e);
        }
        const double now = double(uc::now_ticks() - start) / uc::kTimebaseHz;   // game time: --speed moves it faster for tests
        const double at_play = (play ? pz2::play_time() : now) + pz2::photo::waited();   // the clock of the tests
        static bool arrived = false; if (play && at_play >= 0 && !arrived) { arrived = true; uc::set_clock_speed(1); if (slow > 1) uc::set_clock_slow(uint32_t(slow)); for (auto& [at, factor] : speeds) if (at >= 1000) at += now - 1000; }   // 1000 and up: seconds of play
        if (at_lantern && pz2::at_lantern()) { at_lantern = false; from = shot = at_play; uc::set_clock_speed(1); for (auto& [at, factor] : speeds) factor = 0; std::fprintf(stderr, "[pz2] lantern at %.1f\n", at_play); }
        for (auto& [at, factor] : speeds) if (factor && now >= at) { uc::set_clock_speed(uint32_t(factor)); std::fprintf(stderr, "[pz2] %.0fs speed x%d\n", now, factor); factor = 0; }
        pz2::autosave::frame(now); pz2::achievements::frame(); pz2::updates::frame(); { static bool was = false; if (const bool on = pz2::autosave::continuing(); on != was) { was = on; pz2::pad_starting(on); uc::set_clock_speed(on ? 6 : 1); stream.dark = on; nobk::panel::set_boot(on ? "PROJECT ZERO 2" : "", on ? "Continue" : ""); } }
        if (quick && (title || now > 90)) { quick = false; std::fprintf(stderr, "[pz2] title after %.1f s of the game\n", now); pz2::pad_starting(false); uc::set_clock_speed(1); stream.dark = false; nobk::panel::set_boot("", ""); }
        if (seconds && at_play > seconds) quit = true;
        pz2::words_update(hands < 0 ? pz2::pad_hands() : hands, now); nobk::panel::frame(); pz2::photo::frame(); pz2::album::frame(); pz2::pad_blocked(nobk::panel::open());
        if (const bool grab = !blind && ((pz2::photo::active() && !nobk::panel::sign_in_shown()) || (pz2::look_wanted() && !nobk::panel::open())) && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS); grab != SDL_GetWindowRelativeMouseMode(window)) SDL_SetWindowRelativeMouseMode(window, grab);
        for (auto& [at, tab] : panels) if (tab >= -1 && at_play >= at) { if (tab == 9) pz2::keys::open(); else if (tab == 7) pz2::photo::toggle(); else if (tab == 6) pz2::menu::photographs(); else if (tab == 8) pz2::autosave::now(); else if (tab < 0) nobk::panel::show(); else nobk::panel::open_tab(tab >= 10 ? tab - 10 : tab); tab = -2; }
        pz2::test_clock = at_play; if (crash_at && at_play > crash_at) pz2::crash::test(); pz2::GxStream::log_clock = at_play; for (auto& c : pokes) if (c.at >= 0 && at_play >= c.at) { c.at = -1; ppc::wr32(boot, c.address, c.value); }
        for (auto& c : sets) if (c.at >= 0 && at_play >= c.at) { c.at = -1; std::fprintf(stderr, "[pz2] set %s %s\n", c.name.c_str(), c.value.c_str()); nobk::settings::set(c.name, c.value); }
        if (profile_at && at_play > profile_at) { if (profile_at > 1000) { profile_at = 0; pz2::profile(8); } else { profile_at = 0; stream.profile_next = true; } }
        if (dump_at && at_play > dump_at) { stream.dump_next = true; dump_at = 0; }
        try {
            if (!pending && !smooth.on()) pending = packets.try_take();   // the smoothing takes them itself; one taken from it while a test picture waits leaves a black piece
            static double aspect = 16. / 9; static bool for_player = false; const bool still = pz2::photo::frozen(), roams = pz2::photo::active(); { int w = 0, h = 0; SDL_GetWindowSizeInPixels(window, &w, &h); if (w > 100 && h > 100) { const double s = double(w) / h, a = pz2::wide_wanted() && s > 16. / 9 * 1.012 ? std::min(s, 32. / 9) : 16. / 9; stream.shape = pz2::photo::active() ? pz2::photo::kShape : float(a); aspect = a; renderer.set_aspect(a); } }
            stream.hide = hide | pz2::hidden_layers() | (pz2::photo::active() ? 16 : 0);
            stream.soften = pz2::softened(); stream.sight = pz2::sight_wanted(); const int rate = roams ? std::max(60, pz2::frame_rate()) : pz2::frame_rate(); const bool smoothing = rate > 30 && !blind && !quick && uc::clock_speed() == 1 && !stream.dark && !(every && at_play < from - .3 && !roams); if (!pending) smooth.on(smoothing); renderer.set_batching(smoothing && !pending);
            const auto finished = [&](uint64_t serial) { if (const auto o = owner.find(serial); o != owner.end()) { if (o->second) packets.complete(o->second); owner.erase(o); }
                if (serial == shot_serial && for_player) { shot_serial = 0; for_player = false; const auto q = renderer.capture(serial); pz2::photo::kept({q.width, q.height, q.rgba.data(), memory[0x61F7B0]}); } else if (serial == shot_serial) { fs::create_directories(shots); if (every < .05) { static std::ofstream film(shots / "film.rgba", std::ios::binary); const auto q = renderer.capture(serial); film.write(reinterpret_cast<const char*>(q.rgba.data()), std::streamsize(size_t(q.width) * q.height * 4)); ++shot_index; } else { char n[32]; std::snprintf(n, sizeof n, "%03d_%05.1fs.png", shot_index++, at_play); uc::save_png(renderer.capture(serial), shots / n); } shot_serial = 0; } };
            const bool away = SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED;   // minimized: every step is still drawn once, unseen, so that nothing piles up and nothing is missing afterwards
            if (smoothing && !pending && !shot_serial) {
                const uint64_t tick = SDL_GetTicksNS(), gap = 1000000000ull / uint64_t(rate); if (tick + 200000 < shown_at + gap) { SDL_DelayPrecise(std::min<uint64_t>(shown_at + gap - tick, 3000000)); continue; }
                shown_at = std::max(shown_at + gap, tick > gap ? tick - gap : 0); std::vector<std::shared_ptr<pz2::Smooth::Frame>> missed; auto picture = smooth.at(double(uc::now_ticks()) / double(uc::kViPeriodNtsc), missed);
                if (ahead.frame && ahead.frame == picture.frame && std::abs(ahead.t - picture.t) < .09f && missed.empty()) picture.t = ahead.t;   // prepared while the last one was drawn, for about this moment
                const auto prepare = [&] {   // while this picture is drawn the next one is made ready on a core of its own
                    const uint64_t due = std::max(shown_at + gap, tick + took) - std::min(SDL_GetTicksNS(), std::max(shown_at + gap, tick + took)); const auto n = smooth.peek((double(uc::now_ticks()) + double(due) * 1e-9 * uc::kTimebaseHz) / double(uc::kViPeriodNtsc)); if (n.frame) { makers[turn ^ 1].start(n.frame, n.t); ahead = n; } };
                const auto put = [&](const std::shared_ptr<pz2::Smooth::Frame>& step, float t, bool display) { const auto& f = *step; turn ^= 1; auto& maker = makers[turn]; if (ahead.frame != step || ahead.t != t) maker.start(step, t); ahead = {}; if (display || free_run) prepare();
                    {   // the last word on where the player looks: what the mouse has done since the game took its step
                        double now_at[2]; float axis[3], pivot[3]; double yaw = 0, pitch = 0; const double k = f.cut ? 1 : t;
                        if (pz2::look_axis(axis, pivot) && pz2::look_now(now_at) && f.looking && display) { yaw = std::clamp(now_at[0] - (f.yaw0 + (f.yaw1 - f.yaw0) * k), -.35, .35); pitch = std::clamp(now_at[1] - (f.pitch0 + (f.pitch1 - f.pitch0) * k), -.25, .25); }
                        std::array<std::array<float, 4>, 3> from; float lens = 1; const float stretch = f.packets.back()->wide ? float(f.packets.back()->shape / aspect) : 1; if (still && pz2::photo::view(from, lens)) renderer.set_late_view(&from, stretch * lens, lens); else {
                        if (late_yaw != 0) yaw = late_yaw; if (late_pitch != 0) pitch = late_pitch;
                        if (std::abs(yaw) + std::abs(pitch) > 1e-5) {
                            using View = std::array<std::array<float, 4>, 3>; const auto about = [](const float* a, const float* o, double by) { const float n = std::hypot(a[0], a[1], a[2]), x = a[0] / n, y = a[1] / n, z = a[2] / n, s = float(std::sin(by)), c = float(std::cos(by)), q = 1 - c;
                                View m{{{c + x * x * q, x * y * q - z * s, x * z * q + y * s, 0}, {y * x * q + z * s, c + y * y * q, y * z * q - x * s, 0}, {z * x * q - y * s, z * y * q + x * s, c + z * z * q, 0}}}; for (int i = 0; i < 3; ++i) m[i][3] = o[i] - (m[i][0] * o[0] + m[i][1] * o[1] + m[i][2] * o[2]); return m; };
                            const float across[3] = {1, 0, 0}, close[3] = {0, 0, pivot[2] * .84f}; const View u = about(across, close, -pitch), v = about(axis, pivot, yaw); View m; for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) m[i][j] = u[i][0] * v[0][j] + u[i][1] * v[1][j] + u[i][2] * v[2][j] + (j == 3 ? u[i][3] : 0);
                            renderer.set_late_view(&m, stretch); } else if (std::abs(stretch - 1) > .01f) { from = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}; renderer.set_late_view(&from, stretch); } else renderer.set_late_view(nullptr); } }
                    const uint64_t began = SDL_GetTicksNS();
                    for (size_t i = 0; i < f.packets.size(); ++i) { const uint64_t m0 = SDL_GetTicksNS(); const gx::FramePacket& p = maker.get(i); ++submission; make_ns += SDL_GetTicksNS() - m0; ++packet_n; int tries = 0;
                        while (!renderer.render(p, display, submission)) { for (uint64_t s : renderer.poll_completions()) finished(s); if (away && ++tries > 400) return; const uint64_t w0 = SDL_GetTicksNS(); renderer.wait_for_pending(2000000); wait_ns += SDL_GetTicksNS() - w0; }
                        submit_ms += renderer.last_timings().submit_ms; if (p.present && display) present_ms += renderer.last_timings().present_ms;
                        if (p.photograph && f.drawn <= 1) try { pz2::album::taken(renderer.capture(submission, true), memory[0x61F7B0]); } catch (const std::exception& e) { std::fprintf(stderr, "[album] %s\n", e.what()); } }
                    work_ns += SDL_GetTicksNS() - began; ++work_n; };
                if (between_at && at_play > between_at) {   // tests: a few steps of the game, each in five parts, as pictures
                    between_at = 0; std::vector<std::pair<std::string, uc::RenderPixels>> kept; std::shared_ptr<pz2::Smooth::Frame> f; for (int w = 0; w < 4000 && !(f = smooth.after(nullptr)); ++w) SDL_Delay(2);
                    for (int n = 0; f && n < between_n; ++n) { std::shared_ptr<pz2::Smooth::Frame> g; for (int w = 0; w < 4000 && !(g = smooth.after(f.get())); ++w) SDL_Delay(2); if (!(f = g)) break;
                        for (int k = 1; k <= 5; ++k) { put(f, k / 5.f, true); char name[48]; std::snprintf(name, sizeof name, "b%02d_%d%s.png", n, k, f->cut ? "_cut" : ""); kept.push_back({name, renderer.capture(submission)}); } }
                    fs::create_directories(shots); for (auto& [name, pixels] : kept) uc::save_png(pixels, shots / name); std::fprintf(stderr, "[pz2] between: %zu pictures\n", kept.size()); continue;
                }
                for (const auto& f : missed) put(f, 1, false);
                if (picture.frame && (picture.fresh || picture.t != shown_t || picture.frame.get() != shown || nobk::panel::open() || still) && (!away || picture.fresh)) { put(picture.frame, away ? 1.f : picture.t, !free_run && !away); shown = picture.frame.get(); shown_t = picture.t; ++presents; drawn = SDL_GetTicks(); if (every && at_play >= shot) { { size_t nd = 0; int blk = 0, big = 0; for (const auto& q : picture.frame->packets) nd += q->draws.size(), blk += q->black_output, big += q->draws.size() > 50; std::fprintf(stderr, "[shot] %d at %.2f packets %zu draws %zu black %d t %.2f cut %d missed %zu yaw %.3f\n", shot_index, at_play, picture.frame->packets.size(), nd, blk, picture.t, picture.frame->cut, missed.size(), picture.frame->yaw1); } shot_serial = submission; shot = at_play + every; } }
                if (picture.frame && pz2::photo::active() && !still && picture.frame->packets.back()->shape > 3.5f) pz2::photo::stand();
                if (still && picture.frame && !shot_serial && pz2::photo::take()) { shot_serial = submission; for_player = true; }
                if (picture.frame) took = (took * 7 + std::min<uint64_t>(SDL_GetTicksNS() - tick, 30000000)) / 8;
                for (uint64_t s : renderer.poll_completions()) finished(s);
                if (now < report) continue; } else {
            const bool tiny = SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED;   // nothing to draw on: the game goes on without pictures
            if (blind || (tiny && !shot_serial) || (((uc::clock_speed() > 1 && !(quick && pending && pending->present && SDL_GetTicks() - drawn > 60)) || (every && at_play < from - .3)) && !shot_serial)) { if (pending) { presents += pending->present; packets.complete(pending->serial); pending.reset(); } else packets.wait_ready(std::chrono::milliseconds(2)); }
            else {
            bool moved = false;
            if (pending && !shot_serial && [&] { owner[submission + 1] = pending->serial; const bool ok = renderer.render(*pending, true, submission + 1); if (ok) ++submission; else owner.erase(submission + 1); return ok; }()) {
                if (pending->present) { ++presents; if (every && at_play >= shot) { shot_serial = submission; shot = at_play + every; } }
                drawn = SDL_GetTicks(); if (pending->photograph) try { pz2::album::taken(renderer.capture(submission, true), memory[0x61F7B0]); } catch (const std::exception& e) { std::fprintf(stderr, "[album] %s\n", e.what()); }
                pending.reset(); moved = true;
            }
            for (uint64_t serial : renderer.poll_completions()) { finished(serial); moved = true; }
            if (!moved && !pending) packets.wait_ready(std::chrono::milliseconds(2)); else if (!moved) renderer.wait_for_pending(2000000); } }
        } catch (const std::exception& error) { static int told_faults = 0; if (++told_faults <= 200) std::fprintf(stderr, "[pz2] renderer: %s\n", error.what()); if (std::strstr(error.what(), "2147942414")) { static uint64_t purged = 0; if (!purged || SDL_GetTicks() - purged > 1500) { purged = SDL_GetTicks(); try { renderer.purge(); } catch (const std::exception& e) { std::fprintf(stderr, "[pz2] purge: %s\n", e.what()); } } } static int upscaler_faults = 0; if (std::strstr(error.what(), "DLSS") || std::strstr(error.what(), "FSR")) if (++upscaler_faults == 6) { upscaler_faults = 0; nobk::settings::set("upscaling", "off"); nobk::panel::notice("Upscaling did not work on this graphics card and is off now."); } if (pending) packets.complete(pending->serial); pending.reset(); shot_serial = 0; }
        static uint64_t seen = 0, seen_at = 0; static bool told = false; if (presents != seen || !seen_at) { seen = presents; seen_at = SDL_GetTicks(); told = false; }
        else if (!told && SDL_GetTicks() - seen_at > 5000) { told = true; std::fprintf(stderr, "[pz2] no picture for 5 s: packet %s, shot %llu, window %llx\n%s", pending ? "waiting" : "none", (unsigned long long)shot_serial, (unsigned long long)SDL_GetWindowFlags(window), sched.dump_threads().c_str()); }
        if (now >= report) { report += 1; if (!peeks.empty()) { std::fprintf(stderr, "STEPS %.1f by beats", at_play); for (auto& n : stream.stats.steps) std::fprintf(stderr, " %u", n.exchange(0));  std::fprintf(stderr, " spare %.0f ms\n", uc::vi_waited_ms()); } if (!peeks.empty()) { std::fprintf(stderr, "PEEK %.1f", at_play); for (uint32_t a : peeks) { const uint32_t v = ppc::rd32(boot, a); float f; std::memcpy(&f, &v, 4); std::fprintf(stderr, " %08X(%.3f)", v, f); } std::fprintf(stderr, "\n"); } auto d = uc::dvd_stats(); std::fprintf(stderr, "[pz2] %4.0fs fps %llu retrace %llu opens %llu read %llu KB | sound %llu/%llu | %s\n", now, (unsigned long long)(presents - last_presents), (unsigned long long)uc::vi_stats().retraces,
            (unsigned long long)d.opens, (unsigned long long)d.bytes / 1024, (unsigned long long)uc::audio_stats().frames, (unsigned long long)uc::audio_stats().nonzero_samples, stream.summary().c_str()); if (smooth.on() && work_n) std::fprintf(stderr, "[smooth] pictures %llu, %.2f ms each: made %.2f submit %.2f present %.2f waited %.2f card %.2f, %.0f packets | prepare %.2f ms | draws %llu found %llu still %llu moving %llu jumped %llu cuts %llu meshes %llu\n", (unsigned long long)work_n, work_ns / 1e6 / work_n, make_ns / 1e6 / work_n, submit_ms / work_n, present_ms / work_n, wait_ns / 1e6 / work_n, (renderer.gpu_busy_ns() - gpu_seen) / 1e6 / work_n, double(packet_n) / work_n, smooth.stats.prepare_us / 1e3, (unsigned long long)smooth.stats.draws.exchange(0), (unsigned long long)smooth.stats.found.exchange(0), (unsigned long long)smooth.stats.still.exchange(0), (unsigned long long)smooth.stats.moving.exchange(0), (unsigned long long)smooth.stats.jumped.exchange(0), (unsigned long long)smooth.stats.cuts.exchange(0), (unsigned long long)smooth.stats.meshes.load()); work_n = work_ns = make_ns = wait_ns = packet_n = 0; submit_ms = present_ms = 0; gpu_seen = renderer.gpu_busy_ns(); if (pz2::show_fps()) nobk::panel::set_corner(std::to_string(presents - last_presents) + " FPS"); last_presents = presents; }
    }
    if (!done && log_end) { uc::trace_dump_all(stderr, 400); std::fprintf(stderr, "%s", sched.dump_threads().c_str()); }
    pz2::updates::end(); std::fflush(nullptr); std::_Exit(0);   // the guest thread has no clean stop yet
}
