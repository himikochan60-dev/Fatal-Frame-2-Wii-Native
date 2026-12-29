// The F1 panel's colours for Wii games (layout as MK9's, only colours, fonts and accents change). A name not found here is one of the SDK's own themes.
namespace {
const PanelTheme* HostTheme() {
  // Project Zero 2: its menus. Black lacquer, the crimson of the butterflies for the selected bar, old paper text, tarnished gold lines.
  static const PanelTheme crimson{true, "ONLINE", {238, 226, 196}, {200, 28, 30}, {238, 226, 196}, {170, 152, 122},
                                  {190, 152, 92},                                    // ring
                                  {134, 20, 24}, {250, 238, 212}, {206, 170, 104},   // tab_on, tab_on_text, tab_line
                                  {22, 16, 14}, {170, 152, 122},                     // tab_off, tab_off_text
                                  {190, 152, 92}, {58, 42, 32},                      // tab_edge_on, tab_edge_off
                                  {34, 24, 21}, {15, 11, 10}, {168, 128, 74},        // bar_top, bar_bottom, bar_line
                                  {236, 214, 164}, {186, 152, 96},                   // sel_top, sel_bottom (the selected row has dark text)
                                  {150, 20, 24}, {86, 10, 14},                       // inv_top, inv_bottom
                                  {206, 170, 104}, {40, 18, 12}, {232, 218, 186}};   // chip, chip_text, key_label
  return REXCVAR_GET(online_panel_theme) == "crimson" ? &crimson : nullptr;
}
}  // namespace
