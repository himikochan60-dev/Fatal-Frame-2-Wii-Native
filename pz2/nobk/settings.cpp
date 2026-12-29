#include "settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <SDL3/SDL.h>
#include "host.hpp"
namespace nobk::settings {
namespace {
std::mutex lock; std::string path, notes; std::map<std::string, std::string> stored; std::vector<Row> list;
const Row* row_of(const std::string& name) { for (const auto& r : list) if (r.name == name) return &r; return nullptr; }
void save() {
    if (path.empty()) return;
    std::error_code ec; std::filesystem::create_directories(std::filesystem::u8path(path).parent_path(), ec);
    std::ofstream f(std::filesystem::u8path(path), std::ios::trunc); f << "# NOBK Online: F1 changes these while you play.\n"; for (const auto& [k, v] : stored) f << k << " = " << v << "\n";
}
int index_of(const Row& r) { const std::string now = get(r.name); for (std::size_t i = 0; i < r.values.size(); ++i) if (r.values[i].stored == now) return int(i); return 0; }
std::vector<const Row*> visible() { std::vector<const Row*> v; for (const auto& r : list) if (!r.shown || r.shown()) v.push_back(&r); return v; }
// previews/<row>/<value>.jpg beside the exe: what a value does, in this game.
const std::string& preview(const std::string& row, const std::string& value) {
    static std::map<std::string, std::string> known; const auto [at, fresh] = known.try_emplace(row + "/" + value);
    if (fresh) { const std::string f = std::string(SDL_GetBasePath()) + "previews/" + row + "/" + value + ".jpg"; std::error_code ec; if (std::filesystem::exists(std::filesystem::u8path(f), ec)) at->second = f; }
    return at->second;
}
std::vector<rex::kernel::xam::SocialSettingRow> rows() {
    std::vector<rex::kernel::xam::SocialSettingRow> out;
    for (const Row* r : visible()) {
        rex::kernel::xam::SocialSettingRow x; x.label = r->label; x.hint = r->told ? r->told() : r->hint; x.section = r->section; x.tab = r->tab; x.child = r->child; x.edit = !r->press;
        if (!r->values.empty()) { const auto& now = r->values[std::size_t(index_of(*r))]; x.value = now.shown; x.image = preview(r->name, now.stored); }
        if (r->text) x.value = r->text();
        if (!x.image.empty() && r->values.size() <= 4) for (const auto& v : r->values) { x.images.push_back(preview(r->name, v.stored)); x.image_labels.push_back(v.shown); }
        out.push_back(std::move(x));
    }
    return out;
}
bool activate(int row, int dir) {
    const auto v = visible(); if (row < 0 || row >= int(v.size())) return false; const Row& r = *v[std::size_t(row)];
    if (r.press) { if (dir != 1) return false; r.press(); return !r.stays; }
    if (dir == 1 || r.values.empty()) return false;   // 1 = Enter: the panel's own edit frame
    const int n = int(r.values.size()); set(r.name, r.values[std::size_t((index_of(r) + (dir > 0 ? 1 : n - 1)) % n)].stored); return false;
}
}
std::vector<Entry> entries() {
    std::vector<Entry> out; for (const Row* r : visible()) { if (r->name.empty() || r->values.empty()) continue; Entry e; e.name = r->name; e.label = r->label; e.hint = r->told ? r->told() : r->hint; e.tab = r->tab; e.now = index_of(*r); e.value = r->text ? r->text() : r->values[std::size_t(e.now)].shown;
        bool all = true; for (const auto& v : r->values) all &= !preview(r->name, v.stored).empty(); if (all) for (const auto& v : r->values) e.images.push_back(preview(r->name, v.stored)), e.labels.push_back(v.shown); out.push_back(std::move(e)); }
    return out;
}
void step(const std::string& name, int dir) { const Row* r = row_of(name); if (!r || r->values.empty()) return; const int n = int(r->values.size()); set(name, r->values[std::size_t((index_of(*r) + (dir > 0 ? 1 : n - 1)) % n)].stored); }
std::string get(const std::string& name) { std::lock_guard l(lock); if (auto i = stored.find(name); i != stored.end()) return i->second; const Row* r = row_of(name); return r ? r->fallback : ""; }
double number(const std::string& name) { return std::atof(get(name).c_str()); }
void set(const std::string& name, const std::string& value) {
    const Row* r; { std::lock_guard l(lock); stored[name] = value; save(); r = row_of(name); }
    std::fprintf(stderr, "[settings] %s = %s\n", name.c_str(), value.c_str()); if (r && r->apply) r->apply(value);
}
void load(const std::string& file, std::vector<Row> rows) {
    {
        std::lock_guard l(lock); path = file; list = std::move(rows); std::ifstream f(std::filesystem::u8path(file));
        const auto trim = [](std::string s) { const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r"); return a == std::string::npos ? std::string() : s.substr(a, b - a + 1); };
        for (std::string line; std::getline(f, line);) if (const auto at = line.find('='); !line.empty() && line[0] != '#' && at != std::string::npos) stored[trim(line.substr(0, at))] = trim(line.substr(at + 1));
    }
    for (const auto& r : list) {   // a value the rows do not know (another version, a slip of the hand) counts as the fallback
        if (r.values.empty()) continue;
        const std::string now = get(r.name); bool known = false; for (const auto& v : r.values) known |= v.stored == now;
        if (!known) { std::lock_guard l(lock); stored.erase(r.name); }
        if (r.apply) r.apply(get(r.name));
    }
}
void to_panel(const std::string& patch_notes) {
    notes = patch_notes; rex::kernel::xam::SocialSettingsProvider p; p.rows = rows; p.activate = activate; if (!notes.empty()) p.patch_notes = [] { return notes; };
    nobk::panel::set_settings(p);
}
}
