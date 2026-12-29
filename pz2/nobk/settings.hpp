#pragma once
// The player's settings file ("<name> = <value>" lines) and the rows of the F1 panel. Each change applies while the game runs and is written at once.
#include <functional>
#include <string>
#include <vector>
namespace nobk::settings {
struct Value { std::string stored, shown; };
struct Row {
    std::string name;                  // in the settings file; "" for a button
    int tab = 0;                       // 0 SETTINGS, 1 CONTROLLER, 2 GRAPHICS
    std::string section, label, hint;
    std::vector<Value> values;
    std::string fallback;              // the stored value when the file has none
    std::function<void(const std::string&)> apply;
    std::function<bool()> shown;       // not given: always
    bool child = false;
    std::function<void()> press;       // a button instead of values: closes the panel and does this
    std::function<std::string()> text; // what the button shows
    std::function<std::string()> told; // the hint, when it changes
    bool stays = false;                // the panel stays open after press
};
void load(const std::string& file, std::vector<Row> rows);   // reads the file and applies every row
std::string get(const std::string& name);
double number(const std::string& name);
void set(const std::string& name, const std::string& value);   // stores and applies
struct Entry { std::string name, label, value, hint; int tab = 0, now = 0; std::vector<std::string> images, labels; };   // a row with values, as the player sees it
std::vector<Entry> entries();
void step(const std::string& name, int dir);   // the value before or after
void to_panel(const std::string& patch_notes = "");
}
