// The NOBK.Online sign-in inside the game's window, for every PS3 port (from the PS2 base): user name and password, in the panel's theme (the card, fields and
// on-screen keys of the SDK's keyboard dialog, [osk2]). Included by f1_panel.cpp after the panel, so it uses the panel's own parts.
// Keyboard: type, Tab / up / down between the lines, Enter. Controller: the first button shows the keys (A type, X delete, Y next line,
// L3 shift, Start sign in, B close). The game waits while it is open.

namespace {

std::atomic<bool> g_sign_in_open{false};

// The same window as the game's own keyboard dialog (cellOskDialog): one line, no account. done(true, text) or done(false, "").
struct TextEntry {
  std::string title, text;
  size_t limit = 0;   // letters
  std::function<void(bool, const std::string&)> done;
};
std::atomic<bool> g_entry_close{false};

class SignInDialog : public rex::ui::ImGuiDialog {
 public:
  explicit SignInDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {
    // an account is saved but was not reached at the start: try it again before asking for anything
    if (nobk::online::state() == nobk::online::State::failed && nobk::online::has_saved()) nobk::online::retry();
    was_signed_in_ = nobk::online::state() == nobk::online::State::signed_in;
  }
  SignInDialog(rex::ui::ImGuiDrawer* drawer, TextEntry entry) : rex::ui::ImGuiDialog(drawer), entry_(new TextEntry(std::move(entry))) {
    std::snprintf(line_text_, sizeof line_text_, "%s", entry_->text.c_str());
    g_entry_close = false;
  }
  ~SignInDialog() override {
    if (entry_) {
      ImGui::GetIO().ClearInputKeys();
      if (entry_->done) entry_->done(false, "");
      return;
    }
    ImGui::GetIO().ClearInputKeys();
    std::fill(std::begin(password_), std::end(password_), 0);
    g_sign_in_open = false;
  }

  void OnDraw(ImGuiIO& io) override {
    using nobk::online::State;
    const State state = nobk::online::state();
    bool has_pad = false;
    const uint16_t pad = OskPadButtons(&has_pad);
    if (!pad_init_) pad_init_ = true, prev_pad_ = pad;   // the button that opened it does not count
    const uint16_t down = uint16_t(pad & ~prev_pad_);
    prev_pad_ = pad;
    const uint16_t dirs = pad & 0x000F;
    uint16_t moved = down & 0x000F;
    const auto now = std::chrono::steady_clock::now();
    if (dirs && dirs == repeat_dirs_ && now >= repeat_next_) moved |= dirs, repeat_next_ = now + std::chrono::milliseconds(110);
    else if (dirs != repeat_dirs_) repeat_next_ = now + std::chrono::milliseconds(380);
    repeat_dirs_ = dirs;

    if (!entry_ && state == State::signed_in && !was_signed_in_) {   // done: back to the game
      OnlineSocialNotice(1, 0, "Signed in as " + nobk::online::session().name + ".");
      Close();
      return;
    }

    const OskLook look = OskTheme();
    const float s = std::clamp(io.DisplaySize.y / 1080.0f, 0.5f, 2.0f);
    ImDrawList* back = ImGui::GetBackgroundDrawList();
    back->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 165));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(io.DisplaySize.x * 0.92f, 720.0f * s), 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32.0f * s, 28.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16.0f * s, 11.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 10.0f * s));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, look.card);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, look.field);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, look.field);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, look.field);
    ImGui::PushStyleColor(ImGuiCol_Text, look.text);
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, (look.accent & 0x00FFFFFF) | 0x80000000);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, (look.accent & 0x00FFFFFF) | 0xB0000000);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, look.accent);
    if (look.font) ImGui::PushFont(look.font, 20.0f * s);
    ImGui::Begin("##nobk_sign_in", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                                ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    dl->AddRectFilled(wp, ImVec2(wp.x + ImGui::GetWindowWidth(), wp.y + 5.0f * s), look.accent, 14.0f * s, ImDrawFlags_RoundCornersTop);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    DrawSiteLogo(dl, at, 40.0f * s, 1.0f, false);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 56.0f * s);
    Text(look, 32.0f * s, look.text, entry_ ? entry_->title.c_str() : was_signed_in_ ? "Your NOBK.Online account" : "Sign in to NOBK.Online");

    bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (down & 0x2000);
    if (entry_) close |= Entry(look, s, io, down, moved, pad) || g_entry_close;
    else if (was_signed_in_) close |= Account(look, s, down);
    else if (state == State::working) Working(look, s);
    else close |= Form(look, s, io, down, moved, pad);
    ImGui::End();
    if (look.font) ImGui::PopFont();
    ImGui::PopStyleColor(8);
    ImGui::PopStyleVar(6);
    if (close && (entry_ || state != State::working)) Close();
  }

 private:
  static void Text(const OskLook& look, float size, ImU32 colour, const char* t) {
    if (look.font) ImGui::PushFont(look.font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (look.font) ImGui::PopFont();
  }
  static bool Button(const OskLook& look, const char* label, ImVec2 size, bool main) {
    ImGui::PushStyleColor(ImGuiCol_Button, main ? look.accent : look.key);
    ImGui::PushStyleColor(ImGuiCol_Text, main ? look.accent_text : look.key_text);
    const bool click = ImGui::Button(label, size);
    ImGui::PopStyleColor(2);
    return click;
  }

  void Working(const OskLook& look, float s) {
    static const char* const kDots[] = {"Connecting", "Connecting.", "Connecting..", "Connecting..."};
    ImGui::Dummy(ImVec2(0, 24.0f * s));
    Text(look, 26.0f * s, look.text, kDots[int(ImGui::GetTime() * 3.0) & 3]);
    ImGui::Dummy(ImVec2(0, 24.0f * s));
  }

  // Signed in already (the sign-in button of the game or of F1): who, and another account
  bool Account(const OskLook& look, float s, uint16_t down) {
    ImGui::Dummy(ImVec2(0, 8.0f * s));
    const std::string line = "Signed in as " + nobk::online::session().name + ".";
    Text(look, 26.0f * s, look.text, line.c_str());
    ImGui::Dummy(ImVec2(0, 8.0f * s));
    const ImVec2 size(230.0f * s, 46.0f * s);
    if (Button(look, "OTHER ACCOUNT", size, false) || (down & 0x8000)) {
      nobk::online::sign_out();
      was_signed_in_ = false;
      return false;
    }
    ImGui::SameLine();
    const bool ok = Button(look, "OK", ImVec2(150.0f * s, 46.0f * s), true) || (down & 0x1000) || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    Text(look, 16.0f * s, look.muted, "ENTER ok      Controller: A ok    Y other account");
    return ok;
  }

  bool Form(const OskLook& look, float s, ImGuiIO& io, uint16_t down, uint16_t moved, uint16_t pad) {
    bool send = false;
    uint16_t act = down;
    if (down && !pad_mode_) {   // the first press only shows the keys
      pad_mode_ = true;
      act = moved = 0;
      if (down & 0x2000) return true;
    }
    if (submitted_) {           // a try failed: say why, the password is typed again
      submitted_ = false;
      ++tries_;
      std::fill(std::begin(password_), std::end(password_), 0);
      line_ = user_[0] ? 1 : 0;
      focus_ = true;
    }
    const std::string error = nobk::online::state() == nobk::online::State::failed ? nobk::online::error() : std::string();
    Text(look, 20.0f * s, look.muted, "With your NOBK.Online user name and password. No account yet? nobkonline.com");
    if (!error.empty()) Text(look, 22.0f * s, IM_COL32(255, 96, 96, 255), error.c_str());

    char* const text[2] = {user_, password_};
    const size_t room[2] = {sizeof user_, sizeof password_};
    static const char* const kLabel[2] = {"User name", "Password"};
    if (!pad_mode_) {
      if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) || ImGui::IsKeyPressed(ImGuiKey_DownArrow, false) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, false))
        line_ ^= 1, focus_ = true;
    }
    for (int i = 0; i < 2; ++i) {
      Text(look, 18.0f * s, i == line_ ? look.text : look.muted, kLabel[i]);
      if (look.font) ImGui::PushFont(look.font, 28.0f * s);
      if (!pad_mode_) {
        if (focus_ && i == line_) ImGui::SetKeyboardFocusHere();
        ImGui::PushID(tries_);  // a new box after each try: ImGui's own copy of the old password is not used again
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool enter = ImGui::InputText(i ? "##password" : "##user", text[i], room[i],
                                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_NoUndoRedo |
                                                (i ? ImGuiInputTextFlags_Password : ImGuiInputTextFlags_CharsNoBlank));
        ImGui::PopID();
        if (ImGui::IsItemActive() && i == line_) focus_ = false;
        if (ImGui::IsItemActivated()) line_ = i;
        if (enter) {
          if (i == 0) line_ = 1, focus_ = true;
          else send = true;
        }
      } else {                  // drawn by hand: the keys and the keyboard write into the same line
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + ImGui::GetContentRegionAvail().x, a.y + ImGui::GetFrameHeight());
        ImGui::Dummy(ImVec2(b.x - a.x, b.y - a.y));
        if (ImGui::IsItemClicked()) line_ = i;
        dl_field(look, a, b, s);
        const std::string shown = i ? std::string(std::strlen(text[i]), '*') : std::string(text[i]);
        const ImVec2 in = ImGui::GetStyle().FramePadding;
        ImGui::GetWindowDrawList()->AddText(ImVec2(a.x + in.x, a.y + in.y), look.text, shown.c_str());
        if (i == line_ && std::fmod(ImGui::GetTime(), 1.0) < 0.55) {
          const float x = a.x + in.x + ImGui::CalcTextSize(shown.c_str()).x + 2.0f * s;
          ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, a.y + in.y), ImVec2(x + 2.0f * s, b.y - in.y), look.accent);
        }
      }
      if (look.font) ImGui::PopFont();
      if (i == line_) {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), look.accent, 8.0f * s, 0, 2.0f * s);
      }
    }
    if (pad_mode_) send |= Keys(look, s, io, act, moved, pad, text[line_], room[line_]);

    ImGui::Dummy(ImVec2(0, 2.0f * s));
    Text(look, 16.0f * s, look.muted, pad_mode_ ? "A type    X delete    Y other line    L3 shift    START sign in    B play offline"
                                                : "ENTER sign in    TAB other line    ESC play offline    Controller: press any button");
    const float bw = 190.0f * s, bh = 46.0f * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - bw * 2 - 8.0f * s);
    const bool offline = Button(look, "PLAY OFFLINE", ImVec2(bw, bh), false);
    ImGui::SameLine(0.0f, 8.0f * s);
    send |= Button(look, "SIGN IN", ImVec2(bw, bh), true);
    if (send) {
      if (!user_[0]) line_ = 0, focus_ = true;
      else if (!password_[0]) line_ = 1, focus_ = true;
      else submitted_ = true, nobk::online::sign_in(user_, password_);
    }
    return offline;
  }
  static int Count(const char* t) {
    int n = 0;
    for (; *t; ++t) n += (*t & 0xC0) != 0x80;
    return n;
  }
  bool Entry(const OskLook& look, float s, ImGuiIO& io, uint16_t down, uint16_t moved, uint16_t pad) {
    bool send = false;
    uint16_t act = down;
    if (down && !pad_mode_) {   // the first press only shows the keys
      pad_mode_ = true;
      act = moved = 0;
      if (down & 0x2000) return true;
    }
    const size_t room = std::min(sizeof line_text_, entry_->limit * (pad_mode_ ? 1 : 3) + 1);
    if (look.font) ImGui::PushFont(look.font, 28.0f * s);
    if (!pad_mode_) {
      if (focus_) ImGui::SetKeyboardFocusHere();
      ImGui::SetNextItemWidth(-FLT_MIN);
      send = ImGui::InputText("##line", line_text_, room, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_NoUndoRedo);
      if (ImGui::IsItemActive()) focus_ = false;
    } else {
      const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + ImGui::GetContentRegionAvail().x, a.y + ImGui::GetFrameHeight());
      ImGui::Dummy(ImVec2(b.x - a.x, b.y - a.y));
      dl_field(look, a, b, s);
      const ImVec2 in = ImGui::GetStyle().FramePadding;
      const float wide = ImGui::CalcTextSize(line_text_).x, left = std::min(0.0f, b.x - a.x - in.x * 2 - wide - 4.0f * s);   // the end stays in sight
      ImGui::PushClipRect(a, b, true);
      ImGui::GetWindowDrawList()->AddText(ImVec2(a.x + in.x + left, a.y + in.y), look.text, line_text_);
      if (std::fmod(ImGui::GetTime(), 1.0) < 0.55) {
        const float x = a.x + in.x + left + wide + 2.0f * s;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, a.y + in.y), ImVec2(x + 2.0f * s, b.y - in.y), look.accent);
      }
      ImGui::PopClipRect();
    }
    if (look.font) ImGui::PopFont();
    while (Count(line_text_) > int(entry_->limit)) {   // three bytes for a letter were let in
      size_t n = std::strlen(line_text_) - 1;
      while (n && (line_text_[n] & 0xC0) == 0x80) --n;
      line_text_[n] = 0;
    }
    if (pad_mode_) send |= Keys(look, s, io, act, moved, pad, line_text_, room);
    char hint[160];
    std::snprintf(hint, sizeof hint, "%s        %d / %d", pad_mode_ ? "A type    X delete    Y space    L3 shift    START done    B cancel" : "ENTER done    ESC cancel    Controller: press any button",
                  Count(line_text_), int(entry_->limit));
    Text(look, 16.0f * s, look.muted, hint);
    const float bw = 190.0f * s, bh = 46.0f * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - bw * 2 - 8.0f * s);
    const bool cancel = Button(look, "CANCEL", ImVec2(bw, bh), false);
    ImGui::SameLine(0.0f, 8.0f * s);
    send |= Button(look, "DONE", ImVec2(bw, bh), true);
    if (send && entry_->done) std::exchange(entry_->done, nullptr)(true, line_text_);
    return send || cancel;
  }
  static void dl_field(const OskLook& look, ImVec2 a, ImVec2 b, float s) {
    ImGui::GetWindowDrawList()->AddRectFilled(a, b, look.field, 8.0f * s);
  }

  bool Keys(const OskLook& look, float s, ImGuiIO& io, uint16_t act, uint16_t moved, uint16_t pad, char* t, size_t room) {
    static const char* const kRows[2][4] = {{"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm,._"},
                                            {"!@#$%&*()?", "QWERTYUIOP", "ASDFGHJKL:", "ZXCVBNM;'/"}};
    bool done = false;
    size_t len = std::strlen(t);
    auto type = [&](char c) { if (len + 1 < room) t[len++] = c, t[len] = 0; };
    auto backspace = [&] { if (len) t[--len] = 0; };
    for (ImWchar c : io.InputQueueCharacters)
      if (c >= (entry_ ? 32 : 33) && c < 127) type(char(c));
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) backspace();
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) line_ ^= 1;   // no use in a TextEntry
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) done = true;
    const int shift = (shift_ ^ ((pad & 0x0040) != 0)) ? 1 : 0;
    if (moved & 0x0001) row_ = (row_ + 4) % 5;
    if (moved & 0x0002) row_ = (row_ + 1) % 5;
    const int cols = row_ == 4 ? 4 : 10;
    col_ = std::min(col_, cols - 1);
    if (moved & 0x0004) col_ = (col_ + cols - 1) % cols;
    if (moved & 0x0008) col_ = (col_ + 1) % cols;
    const float gap = ImGui::GetStyle().ItemSpacing.x, key = (ImGui::GetContentRegionAvail().x - gap * 9) / 10.0f;
    const float key_h = std::min(key, 46.0f * s), wide = (key * 10 + gap * 6) / 4;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * s, 4.0f * s));
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 10; ++c) {
        const char ch = kRows[shift][r][c];
        const bool sel = row_ == r && col_ == c;
        if (c) ImGui::SameLine();
        char label[16];
        std::snprintf(label, sizeof label, "%c##k%d%d", ch, r, c);
        if (Button(look, label, ImVec2(key, key_h), sel) || (sel && (act & 0x1000))) type(ch);
      }
    const char* const kSpecial[4] = {"SHIFT", entry_ ? "SPACE" : "OTHER LINE", "DELETE", entry_ ? "DONE" : "SIGN IN"};
    auto second = [&] { if (entry_) type(' '); else line_ ^= 1; };
    for (int c = 0; c < 4; ++c) {
      const bool sel = row_ == 4 && col_ == c;
      if (c) ImGui::SameLine();
      if (Button(look, kSpecial[c], ImVec2(wide, key_h), sel || (c == 0 && shift)) || (sel && (act & 0x1000))) {
        if (c == 0) shift_ = !shift_;
        else if (c == 1) second();
        else if (c == 2) backspace();
        else done = true;
      }
    }
    ImGui::PopStyleVar();
    if (act & 0x4000) backspace();   // X
    if (act & 0x8000) second();      // Y
    return done || (act & 0x0010);   // Start
  }

  ScopedGuestInputBlock hold_;       // the game waits
  bool was_signed_in_ = false, submitted_ = false, focus_ = true, pad_mode_ = false, pad_init_ = false, shift_ = false;
  int tries_ = 0, line_ = 0, row_ = 1, col_ = 0;
  uint16_t prev_pad_ = 0, repeat_dirs_ = 0;
  std::chrono::steady_clock::time_point repeat_next_{};
  char user_[64] = {}, password_[128] = {}, line_text_[1600] = {};
  std::unique_ptr<TextEntry> entry_;
};

}  // namespace

// Any thread. Opens with the window's next picture; until then OnlineSignInOpen() already answers true.
void OnlineSignInOpen() {
  Runtime* runtime = REX_KERNEL_STATE() ? REX_KERNEL_STATE()->emulator() : nullptr;
  if (!runtime || !runtime->imgui_drawer() || !runtime->app_context()) return;
  if (g_sign_in_open.exchange(true)) return;
  ui::ImGuiDrawer* drawer = runtime->imgui_drawer();
  runtime->app_context()->CallInUIThreadDeferred([drawer] { new SignInDialog(drawer); });
}
bool OnlineSignInShown() { return g_sign_in_open.load(); }

bool OnlineTextEntryOpen(const std::string& title, const std::string& text, size_t limit, std::function<void(bool, const std::string&)> done) {
  Runtime* runtime = REX_KERNEL_STATE() ? REX_KERNEL_STATE()->emulator() : nullptr;
  if (!runtime || !runtime->imgui_drawer() || !runtime->app_context()) return false;
  ui::ImGuiDrawer* drawer = runtime->imgui_drawer();
  runtime->app_context()->CallInUIThreadDeferred([=] { new SignInDialog(drawer, TextEntry{title, text, limit, done}); });
  return true;
}
void OnlineTextEntryClose() { g_entry_close = true; }
