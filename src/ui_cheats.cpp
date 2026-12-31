// The Cheats window (01.11.2026, item 21; player: "a separate section with cheats ... set up the cheats in the studio, all
// parameters, and the game applies them ... sliders, dropdown lists or toggles depending on what the option does; and set it
// apart somehow, in the studio"). Options - cheats_def.h; the file - cheats.cpp: dc_cheats.cfg next to the game's dc_user.cfg,
// written whole on every change (a slider being dragged at most 4 times a second, and once let go) - the running game reads it
// again within about a second. Player settings, not a mod: not in the undo history (a changed row has its reset, the window
// Reset all; 01.11.2026 review: and a Ctrl+Z of its own). The top bar's button and the window have a colour of their own, apart
// from the orange of the rest.
#include "ui.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "i18n.h"

namespace dc {

// the cheats' own colour: violet (the rest of the studio is orange)
static const ImVec4 kChText(0.76f, 0.63f, 1.00f, 1.0f), kChBtn(0.36f, 0.22f, 0.58f, 1.0f), kChBtnH(0.47f, 0.31f, 0.74f, 1.0f),
    kChBtnA(0.56f, 0.38f, 0.86f, 1.0f), kChRow(0.42f, 0.28f, 0.70f, 0.22f), kChTag(0.36f, 0.22f, 0.58f, 0.70f);
static const ImVec4 kChGrey(0.40f, 0.40f, 0.40f, 0.80f), kChGreyText(0.86f, 0.86f, 0.86f, 1.0f);   // 01.11.2026 (item 21 review): "not yet"

static const char* title_of(const CheatDef& d) { return T(d.title_en, d.title_ru); }
static const char* hint_of(const CheatDef& d) { return T(d.hint_en, d.hint_ru); }
static const char* tag_exp() { return T("beta", "бета"); }   // 01.11.2026 (item 21 review): was "exp." (read as experience)
static const char* tag_room() { return T("next room", "след. комната"); }
static const char* tag_notyet() { return T("not yet", "пока нет"); }

static float tag_w(const char* text) { return ImGui::CalcTextSize(text).x + 8 + 6; }

// a short tag after a label (beta, next room; grey - not yet); its tooltip says what it means
static void tag(const char* text, const char* tip, bool grey = false) {
    ImGui::SameLine(0, 6);
    const ImVec2 ts = ImGui::CalcTextSize(text), p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    ImGui::Dummy(ImVec2(ts.x + 8, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = p.y + (h - ts.y) * 0.5f;
    dl->AddRectFilled(ImVec2(p.x, y - 1), ImVec2(p.x + ts.x + 8, y + ts.y + 1), ImGui::GetColorU32(grey ? kChGrey : kChTag), 3);
    dl->AddText(ImVec2(p.x + 4, y), ImGui::GetColorU32(grey ? kChGreyText : kChText), text);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip);
}

// the label column: the label and its tags
static float label_w(const CheatDef& d, bool notyet) {
    float w = ImGui::CalcTextSize(title_of(d)).x;
    if (d.flags & CHEAT_EXPERIMENTAL) w += tag_w(tag_exp());
    if (d.flags & CHEAT_NEXT_ROOM) w += tag_w(tag_room());
    if (notyet) w += tag_w(tag_notyet());
    return w;
}

// 01.11.2026 (item 21 review): '%' doubled - a unit or a value put into a slider's format ("%/s")
static std::string esc_pct(const std::string& s) {
    std::string o;
    for (char ch : s) {
        o.push_back(ch);
        if (ch == '%') o.push_back('%');
    }
    return o;
}

// 01.11.2026 (item 21 review): why a row does nothing now (cheats_overrider); 14.12.2026 (S131): an overriding key that is an end of
// a row is named by that row and its end, as the game's menu shows it ("Dinosaur health": "One hit")
static std::string over_text(const CheatsFile& c, int i, int over, bool ru) {
    const int r = cheats_end_row(c, over);
    if (over == CHEAT_ONE_HIT && i != CHEAT_ENEMY_HP_RAPTOR && i != CHEAT_ENEMY_HP_PTERA &&
        i != CHEAT_ENEMY_HP_THERI && i != CHEAT_ENEMY_HP_COMPY)   // 06.12.2026 (S105, the review): their kinds die of one hit too
        return strfmt(T("%s at %s: this counts for the Tyrannosaurus only", "«%s» - «%s»: действует только на тиранозавра"),
                      title_of(g_cheat_defs[CHEAT_ENEMY_HP]), cheats_row_text(c, CHEAT_ENEMY_HP, ru).c_str());
    return strfmt(T("No effect while %s: %s", "Не действует, пока «%s»: %s"), title_of(g_cheat_defs[r >= 0 ? r : over]),
                  r >= 0 ? cheats_row_text(c, r, ru).c_str() : cheats_value_text(over, c.v[over], ru).c_str());
}

// 01.11.2026 (item 21 review): the top bar's label and its tooltip - the count only of the cheats the game says it does (its
// caps file); no caps file - no count; off - said so
static std::string button_label(const CheatsFile& c, std::string* tip) {
    const int all = cheats_on_count(c), live = cheats_live_count(c);
    std::string lbl = T("Cheats", "Читы"), t;
    if (c.mode) {   // 13.12.2026 (S124): set to the game mode worked in - its settings (mode.cfg)
        if (all) lbl = strfmt(T("Cheats: mode (%d)", "Читы: режим (%d)"), all);
        else lbl = T("Cheats: mode", "Читы: режим");
        t = strfmt(T("The game mode's settings (mode.cfg): %d set", "Настройки режима (mode.cfg): задано %d"), all);
    } else if (c.game.empty()) {
        t = T("Cheats for the game: no game next to the mods folder", "Читы для игры: рядом с папкой mods нет игры");
    } else if (!all) {
        t = T("Cheats for the game: none set", "Читы для игры: не заданы");
    } else if (c.v[CHEAT_ON] < 0.5f) {
        lbl = T("Cheats (off)", "Читы (выкл.)");
        t = strfmt(T("Cheats are off: %d set, kept", "Читы выключены: задано %d, значения остаются"), all);
    } else if (!c.have_caps) {
        t = strfmt(T("Waiting for a game version that reads cheats (%d set)", "Ждут версию игры, которая читает читы (задано %d)"), all);
    } else {
        if (live) lbl = strfmt(T("Cheats (%d)", "Читы (%d)"), live);
        t = strfmt(T("Cheats on in the game: %d", "Включено читов в игре: %d"), live);
        if (all > live) t += strfmt(T("\n%d more wait for a game version that has them", "\nЕщё %d ждут версию игры, где они есть"), all - live);
    }
    if (tip) *tip = t;
    return lbl + "###cheatsbtn";
}

// 01.11.2026 (item 21 review): a group's count of changed rows after its header's name - violet, grey while the cheats are off
static void header_count(const char* name, int n, bool off) {
    if (!n) return;
    const ImGuiStyle& st = ImGui::GetStyle();
    const ImVec2 p = ImGui::GetItemRectMin();
    const float x = p.x + ImGui::GetFontSize() + st.FramePadding.x * 3 + ImGui::CalcTextSize(name).x + ImGui::CalcTextSize("  ").x;
    ImGui::GetWindowDrawList()->AddText(ImVec2(x, p.y + st.FramePadding.y), off ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : ImGui::GetColorU32(kChText),
                                        strfmt("(%d)", n).c_str());
}

// a small round arrow: the row back to its default
static bool cheat_reset_button(const std::string& tip) {
    const float s = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton("##reset", ImVec2(s, s));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hov) dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), ImGui::GetColorU32(kChBtnH), 4);
    const ImU32 col = ImGui::GetColorU32(hov ? ImVec4(1, 1, 1, 1) : kChText);
    const ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
    const float r = s * 0.25f, a0 = -1.0f, a1 = 4.1f;   // from right of the top round to left of it; the head at a0, anticlockwise
    dl->PathArcTo(c, r, a0, a1, 20);
    dl->PathStroke(col, 0, 1.8f);
    const ImVec2 e(c.x + cosf(a0) * r, c.y + sinf(a0) * r), dir(sinf(a0), -cosf(a0)), rad(cosf(a0), sinf(a0));
    const float h = s * 0.18f;
    dl->AddTriangleFilled(ImVec2(e.x + dir.x * h, e.y + dir.y * h),
                          ImVec2(e.x - dir.x * h * 0.35f + rad.x * h * 0.85f, e.y - dir.y * h * 0.35f + rad.y * h * 0.85f),
                          ImVec2(e.x - dir.x * h * 0.35f - rad.x * h * 0.85f, e.y - dir.y * h * 0.35f - rad.y * h * 0.85f), col);
    if (hov) ImGui::SetTooltip("%s", tip.c_str());
    return hit;
}

fs::path App::cheats_candidate() const { return cheats_game_arg_.empty() ? mods_root().parent_path() : u8path(cheats_game_arg_); }

void App::cheats_sync(bool now) {
    const double t = ImGui::GetTime();
    if (!now && t < cheats_poll_at_) return;
    cheats_poll_at_ = t + (show_cheats_ ? 1.0 : 3.0);   // about once a second while the window is open (closed: its button's count)
    const fs::path game = cheats_game_dir(cheats_candidate());
    // 13.12.2026 (S124, MODES_SPEC 4, S3): set to the game mode worked in - its settings file (the block's "settings", else
    // mode.cfg) in the format of the game's file, the game's caps kept
    const fs::path mcfg = cheats_mode_ && mode_on() ? mode_dir_ / u8path(mode_.settings.empty() ? std::string("mode.cfg") : mode_.settings) : fs::path();
    if (!cheats_init_ || game != cheats_.game || cheats_.mode != !mcfg.empty() || (!mcfg.empty() && mcfg != cheats_.path)) {
        cheats_flush();   // a change not written yet goes where it was made
        cheats_open(cheats_, game);
        if (!mcfg.empty()) cheats_open_mode(cheats_, mcfg);
        cheats_undo_.clear();   // 01.11.2026 (item 21 review): its steps were of the other file
        cheats_init_ = true;
        cheats_err_.clear();
    } else {
        cheats_poll(cheats_);   // (item 21 review) the keys changed here and not written yet stay as they are (dirty)
    }
}

// 14.12.2026 (S131): a Ctrl+Z step of this row only - its own key and the key of its end (cheats_edge): a drag across the row's end
// stays one step
static bool step_of_row(const std::vector<std::pair<int, float>>& was, int row) {
    const CheatEdge* e = cheats_edge(row);
    for (const auto& kv : was)
        if (kv.first != row && !(e && kv.first == e->key)) return false;
    return !was.empty();
}

void App::cheats_set(int i, float v, bool snap) {
    v = cheats_clamp(i, v, snap);
    if (v == cheats_.v[i]) return;
    // 01.11.2026 (item 21 review): the window's own Ctrl+Z - the value before; a slider dragged is one step, Reset all one step
    if (!cheats_undoing_) {
        const double t = ImGui::GetTime();
        CheatStep* last = cheats_undo_.empty() ? nullptr : &cheats_undo_.back();
        if (cheats_batch_ && last) {
            last->was.push_back({i, cheats_.v[i]});
        } else if (last && g_cheat_defs[i].type == CHEAT_SLIDER && t - last->t < 0.3 && step_of_row(last->was, i)) {
            last->t = t;
        } else {
            cheats_undo_.push_back(CheatStep{{{i, cheats_.v[i]}}, t});
            if (cheats_undo_.size() > 200) cheats_undo_.erase(cheats_undo_.begin());
        }
    }
    cheats_.v[i] = v;
    cheats_.dirty[i] = true;   // (item 21 review) only the keys changed here go over the file's values when it is written
    cheats_pend_ = true;
}

// 14.12.2026 (S131): what a row's control does, as the game's row (main.cpp opt_chz_*): past its end's cut the end's key is set (the
// row's own value kept), before it the row's value is set and the end's key turned off - one Ctrl+Z step with the row's drag
void App::cheats_row_set(int i, float v, bool snap) {
    const std::vector<std::pair<int, float>> w = cheats_row_writes(cheats_, i, v);
    if (w.size() == 1 && w[0].first == i) {
        cheats_set(i, w[0].second, snap);
        return;
    }
    const bool batch = !cheats_batch_ && !cheats_undoing_;
    if (batch) {
        const double t = ImGui::GetTime();
        if (!cheats_undo_.empty() && g_cheat_defs[i].type == CHEAT_SLIDER && t - cheats_undo_.back().t < 0.3 && step_of_row(cheats_undo_.back().was, i))
            cheats_undo_.back().t = t;   // the drag's step goes on
        else
            cheats_undo_.push_back(CheatStep{{}, t});
        cheats_batch_ = true;
    }
    for (const auto& kv : w) cheats_set(kv.first, kv.second, snap && kv.first == i);
    if (batch) {
        cheats_batch_ = false;
        if (cheats_undo_.back().was.empty()) cheats_undo_.pop_back();
        if (cheats_undo_.size() > 200) cheats_undo_.erase(cheats_undo_.begin());
    }
}

void App::cheats_undo() {
    if (cheats_undo_.empty()) return;
    const CheatStep s = cheats_undo_.back();
    cheats_undo_.pop_back();
    cheats_undoing_ = true;
    for (auto it = s.was.rbegin(); it != s.was.rend(); ++it) cheats_set(it->first, it->second, false);
    cheats_undoing_ = false;
    cheats_flush();
}

void App::cheats_write_tick(double now, bool held) {
    if (!cheats_pend_ || (held && now - cheats_write_at_ < 0.25)) return;
    cheats_write_at_ = now;
    cheats_pend_ = false;
    std::string err;
    if (cheats_save(cheats_, err)) {
        cheats_writes_++;
        cheats_err_.clear();
        if (cheats_.mode && mode_on() && mode_.settings.empty()) {   // 13.12.2026 (S124): the mode's block names its settings file
            mode_.settings = path_u8(cheats_.path.filename());
            std::string e2;
            if (!mode_write(mode_dir_, mode_, e2)) cheats_err_ = e2;
        }
    } else {
        cheats_err_ = err;   // the value stays in the window; the next change tries again
    }
}

void App::cheats_flush() { cheats_write_tick(cheats_write_at_, false); }

void App::cheats_reset_all() {
    cheats_undo_.push_back(CheatStep{{}, ImGui::GetTime()});   // 01.11.2026 (item 21 review): one step for Ctrl+Z
    cheats_batch_ = true;
    for (int i = 0; i < CHEAT_COUNT; i++) cheats_set(i, g_cheat_defs[i].def, false);
    cheats_batch_ = false;
    if (cheats_undo_.back().was.empty()) cheats_undo_.pop_back();
    cheats_flush();
}

void App::cheats_button(bool same_line) {
    cheats_sync(false);
    if (same_line) ImGui::SameLine();
    std::string tip;
    const std::string lbl = button_label(cheats_, &tip);
    ImGui::PushStyleColor(ImGuiCol_Button, show_cheats_ ? kChBtnA : kChBtn);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kChBtnH);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kChBtnA);
    if (ImGui::Button(lbl.c_str())) {
        show_cheats_ = !show_cheats_;
        if (show_cheats_) cheats_sync(true);
        else cheats_flush();
    }
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.c_str());
}

void App::win_cheats() {
    cheats_sync(false);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    win_keep("cheats", ImVec2(680, std::min(820.0f, vp->WorkSize.y - 60)));   // 30.11.2026 (S94): the size the player dragged it to
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.20f, 0.13f, 0.32f, 1));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.32f, 0.20f, 0.52f, 1));
    const bool vis = ImGui::Begin(T("Cheats###cheats", "Читы###cheats"), &show_cheats_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor(2);
    cheats_focus_ = vis && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);   // its Ctrl+Z: no room's undo
    if (!vis) {
        ImGui::End();
        return;
    }
    win_esc(show_cheats_);
    win_kept("cheats");
    // 01.11.2026 (item 21 review): its own Ctrl+Z - the last cheat change back (the editors' keys wait meanwhile: editor_keys())
    if (cheats_focus_ && !ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) cheats_undo();
    // the window in the cheats' colour
    const ImVec4 cols[][2] = {{ImVec4(), kChBtn}, {ImVec4(), kChBtnH}, {ImVec4(), kChBtnA}, {ImVec4(), ImVec4(0.36f, 0.22f, 0.58f, 0.55f)},
                              {ImVec4(), ImVec4(0.47f, 0.31f, 0.74f, 0.75f)}, {ImVec4(), kChBtnA}, {ImVec4(), kChText}, {ImVec4(), kChBtnH}, {ImVec4(), kChBtnA}};
    const ImGuiCol ids[] = {ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_Header, ImGuiCol_HeaderHovered,
                            ImGuiCol_HeaderActive, ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive};
    for (int k = 0; k < IM_ARRAYSIZE(ids); k++) ImGui::PushStyleColor(ids[k], cols[k][1]);
    const bool ru = g_lang == LANG_RU;
    const bool have = !cheats_.game.empty() || cheats_.mode, newer = cheats_.version > 1, can = have && !newer;   // (S124) a mode's file needs no game
    const ImVec4 warn(0.95f, 0.62f, 0.30f, 1);
    const float fh = ImGui::GetFrameHeight();
    for (int& d : cheats_drawn_) d = 0;
    bool held = false;   // a slider held this frame: written at most 4 times a second
    // 14.12.2026 (S131, the game's tab has it): Expand all / Collapse all - every group and its finer rows; the label as they were
    // drawn last frame
    static int expand_set = -1;   // this frame: 1 open them all, 0 close them all
    static bool all_open_seen = false;
    bool all_open = true;
    // 13.12.2026 (S124, MODES_SPEC 4, S3): working in a game mode - the window writes the player's game (dc_cheats.cfg) or the
    // mode's settings (mode.cfg: the same keys; they work whatever the player's Cheats on is). S126: no adding up - in the mode the
    // game puts over them what the player changes in that mode (when the mode lets him); his own game's cheats never
    if (mode_on()) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(T("Write into", "Куда писать"));
        ImGui::SameLine();
        if (ImGui::RadioButton(T("My game", "Моя игра"), !cheats_mode_)) {
            cheats_mode_ = false;
            cheats_sync(true);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The player's cheats: dc_cheats.cfg of the game", "Читы игрока: dc_cheats.cfg игры"));
        ImGui::SameLine();
        if (ImGui::RadioButton((T("This mode: ", "Этот режим: ") + mode_.title + "###chmode").c_str(), cheats_mode_)) {
            cheats_mode_ = true;
            cheats_sync(true);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The mode's settings: mode.cfg in the mode's folder, the same keys.\nThey work whatever the player's Cheats on is.\n"
                                      "In the mode the game puts over them what the player changes there - kept for that mode\n"
                                      "(The player may change the cheats, Game modes); his own game's cheats never come in.",
                                      "Настройки режима: mode.cfg в папке режима, те же ключи.\nДействуют при любом Cheats on игрока.\n"
                                      "В режиме игра кладёт поверх них то, что игрок меняет в нём, - для этого режима\n"
                                      "(The player may change the cheats, Game modes); читы его обычной игры туда не идут."));
    }
    // the top row: Cheats on, the file's folder (01.11.2026 review: its path in the button's tooltip only), Reset all
    if (cheats_.mode) {   // (S124) no Cheats on in a mode's file
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kChText, "%s", T("The mode's settings (mode.cfg)", "Настройки режима (mode.cfg)"));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("On in the mode whatever the player's Cheats on is", "Действуют в режиме при любом Cheats on игрока"));
    } else {
        const CheatDef& d = g_cheat_defs[CHEAT_ON];
        cheats_drawn_[CHEAT_ON] = 1 | (cheats_.have_caps && !cheats_.caps[CHEAT_ON] ? 2 : 0);
        ImGui::BeginDisabled(!can);
        bool on = cheats_.v[CHEAT_ON] >= 0.5f;
        if (checkbox(title_of(d), &on)) cheats_set(CHEAT_ON, on ? 1.0f : 0.0f, false);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", hint_of(d));
    }
    if (have) {
        ImGui::SameLine(0, 18);
        if (ImGui::Button(T("Open folder", "Открыть папку"))) open_in_explorer(cheats_.path.parent_path());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s%s", path_u8(cheats_.path).c_str(),
                              cheats_.exists ? "" : T("\nNot there yet: written at the first change", "\nФайла пока нет: запишется при первом изменении"));
    }
    ImGui::SameLine(0, 18);
    if (ImGui::Button(all_open_seen ? T("Collapse all###chexp", "Свернуть все###chexp") : T("Expand all###chexp", "Раскрыть все###chexp")))
        expand_set = all_open_seen ? 0 : 1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Opens or closes every section of this window", "Раскрывает или сворачивает все разделы окна"));
    {
        int nch = 0;
        for (int i = 0; i < CHEAT_COUNT; i++) nch += cheats_changed(cheats_, i) && !(g_cheat_defs[i].flags & CHEAT_HIDDEN) ? 1 : 0;
        const char* rl = T("Reset all", "Сбросить всё");
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(rl).x -
                                                                  ImGui::GetStyle().FramePadding.x * 2));
        ImGui::BeginDisabled(!can || nch == 0);
        if (ImGui::Button(rl)) ImGui::OpenPopup("##cheatsreset");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", !can ? T("No file to write", "Некуда записать")
                                    : nch ? T("Every cheat back to its default (Ctrl+Z brings them back)", "Все читы - к значениям по умолчанию (Ctrl+Z вернёт)")
                                          : T("Everything is at its default", "Всё и так по умолчанию"));
        if (ImGui::BeginPopup("##cheatsreset")) {
            ImGui::TextUnformatted(T("Every cheat back to its default?", "Все читы - к значениям по умолчанию?"));
            if (ImGui::Button(T("Reset", "Сбросить"))) {
                cheats_reset_all();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    presets_row();   // 12.11.2026 (S41): the presets - the list, Load..., Save..., Delete..., Folder (S126: in This mode - the mode's mode.cfg)
    // one line when something is not as it should be (01.11.2026 review: in orange, what to do)
    ImGui::PushTextWrapPos(0);
    if (!have) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(warn, "%s", T("No game next to the mods folder", "Рядом с папкой mods нет игры"));
        ImGui::SameLine();
        if (ImGui::Button(T("Choose...", "Выбрать...")) && choose_mods()) cheats_sync(true);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The game's mods folder: DinoCrisisME.exe must be next to it", "Папка mods игры: рядом с ней должен быть DinoCrisisME.exe"));
    } else if (newer) {
        ImGui::TextColored(warn, "%s", T("dc_cheats.cfg is from a newer game version: update the studio to change it",
                                         "dc_cheats.cfg от более новой версии игры: обнови студию, чтобы менять"));
    } else if (!cheats_.have_caps && !cheats_.mode) {
        ImGui::TextColored(warn, "%s", T("The game has not reported cheats yet: start it once (older versions ignore them)",
                                         "Игра ещё не сообщила о читах: запусти её один раз (старые версии их не читают)"));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The game writes dc_cheats_caps.cfg next to the file when it starts. There is none: an older version, "
                                      "or the game was not started since its update.",
                                      "Игра при запуске пишет рядом dc_cheats_caps.cfg. Его нет: версия игры старая или игру после "
                                      "обновления не запускали."));
    }
    if (!cheats_err_.empty()) ImGui::TextColored(ImVec4(1, 0.42f, 0.36f, 1), "%s", (T("Not written: ", "Не записано: ") + cheats_err_).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Separator();

    // the groups: one width of the label column for all of them, so the controls line up
    ImGui::BeginChild("##cheatrows", ImVec2(0, 0));
    const float ind = ImGui::GetStyle().IndentSpacing;
    float lw = 0;
    for (int i = 1; i < CHEAT_COUNT; i++) {
        const CheatDef& d = g_cheat_defs[i];
        if (!(d.flags & (CHEAT_HIDDEN | CHEAT_EDGE)))
            lw = std::max(lw, label_w(d, cheats_.have_caps && !cheats_.caps[cheats_row_key(cheats_, i)]) + ((d.flags & CHEAT_MORE) ? ind : 0));
    }
    for (int g = 0; g < CHEAT_GROUPS; g++)
        if (g_cheat_groups[g].more_en)
            lw = std::max(lw, ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(T(g_cheat_groups[g].more_en, g_cheat_groups[g].more_ru)).x +
                                  ImGui::CalcTextSize("  (00)").x);
    lw += 14;
    // parent: the row a finer one multiplies (its total shown), -1 none
    auto row = [&](int i, int parent) {
        const CheatDef& d = g_cheat_defs[i];
        // 14.12.2026 (S131): a row at its end (No damage, Always full, Infinite, One hit, Frozen) is changed, the end's key is its key
        const bool ch = cheats_row_changed(cheats_, i), notyet = cheats_.have_caps && !cheats_.caps[cheats_row_key(cheats_, i)];
        const int over = cheats_row_overrider(cheats_, i);   // 01.11.2026 (item 21 review): another row makes it do nothing now
        cheats_drawn_[i] = 1 | (notyet ? 2 : 0) | (over >= 0 ? 4 : 0);
        ImGui::PushID(i);
        ImGui::TableNextRow();
        if (ch) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(kChRow));
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ch ? kChText : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", title_of(d));
        bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
        if (d.flags & CHEAT_EXPERIMENTAL) tag(tag_exp(), T("Experimental: may not work everywhere", "Экспериментально: может работать не везде"));
        if (d.flags & CHEAT_NEXT_ROOM) tag(tag_room(), T("Takes effect from the next room", "Действует со следующей комнаты"));
        // (item 21 review) not in this game version: a grey chip, the control at full strength (it is set and kept)
        if (notyet) tag(tag_notyet(), T("Not in this game version yet: kept for a later one", "В этой версии игры пока нет: сохранится для следующей"), true);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (over >= 0) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);   // still set, no effect now
        const float v = cheats_.v[i];
        if (d.type == CHEAT_TOGGLE) {
            bool b = v >= 0.5f;
            if (checkbox("##v", &b)) cheats_set(i, b ? 1.0f : 0.0f, false);
            hov = hov || ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
        } else if (d.type == CHEAT_LIST) {
            const char** chs = ru ? d.choices_ru : d.choices_en;
            const int cur = cheats_choice(i, v);   // 06.12.2026 (S107): Fire speed's value is its factor (1 of an older file - x5)
            int nch = 0;
            while (chs[nch]) nch++;
            // (S107) x1..x10: every choice in sight, no scrolling
            const bool open = ImGui::BeginCombo("##v", cheats_value_text(i, v, ru).c_str(), nch > 8 ? ImGuiComboFlags_HeightLarge : 0);
            hov = hov || (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !open);
            if (open) {
                for (int k = 0; chs[k]; k++) {
                    if (ImGui::Selectable(chs[k], k == cur)) cheats_set(i, cheats_choice_value(i, k), false);
                    if (k == cur) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        } else {
            // 14.12.2026 (S131, the game's rows): the multipliers shown "x1.5" (pct -0.01), a row's end by its name (No damage, Always
            // full, Infinite, One hit, Frozen) at the slider's end; the text is cheats_row_text, a number only while typed in
            const CheatEdge* e = cheats_edge(i);
            const float k = d.pct < 0 ? -d.pct : d.pct > 0 ? d.pct : 1.0f;
            const float lo = e && !e->hi ? e->at : d.lo, hi = e && e->hi ? e->at : d.hi;
            // (item 21 review) the wide multipliers logarithmic: 100 % near the middle, not at the left end; (S131) whichever puts the
            // default nearer the middle. A range from 0: the log scale starts at half a step, its first quarter-step is the end (0)
            const float first = lo > 0 ? lo : d.step, m = lo > 0 ? lo : first * 0.5f;
            const bool lg = d.def > 0 && hi > m &&
                            std::fabs(std::log(d.def / m) / std::log(hi / m) - 0.5f) < std::fabs((d.def - lo) / (hi - lo) - 0.5f);
            const float smin = lg && lo <= 0 ? m : lo;
            const float num = cheats_row_value(cheats_, i);
            float x = std::max(num, smin) * k;
            const ImVec2 cp = ImGui::GetCursorScreenPos();
            const bool typing = ImGui::TempInputIsActive(ImGui::GetID("##v")) ||
                                (ImGui::GetIO().KeyCtrl && ImGui::IsMouseHoveringRect(cp, ImVec2(cp.x + ImGui::CalcItemWidth(), cp.y + ImGui::GetFrameHeight())));
            std::string fmt;
            if (typing) {
                fmt = d.pct < 0 ? "x%.6g" : d.pct > 0 ? "%.6g%%" : "%.6g";   // the text box takes the number of the format (none - "%f")
            } else {
                std::string t = cheats_row_text(cheats_, i, ru);
                // (item 21 review) a row that multiplies another: what both make together
                if (parent >= 0 && cheats_changed(cheats_, parent) && !cheats_at_end(cheats_, parent) && !cheats_at_end(cheats_, i))
                    t += strfmt(T("  (total %s)", "  (итого %s)"), cheats_value_text(i, num * cheats_.v[parent] / 100.0f, ru).c_str());
                fmt = esc_pct(t);   // its '%' is no format
            }
            const ImGuiSliderFlags fl = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat | (lg ? ImGuiSliderFlags_Logarithmic : 0);
            if (ImGui::SliderFloat("##v", &x, smin * k, hi * k, fmt.c_str(), fl)) {
                float p = x / k;
                if (lg && lo <= 0 && p < first * 0.75f) p = lo;   // the log scale's first quarter-step: the end
                cheats_row_set(i, p, !ImGui::TempInputIsActive(ImGui::GetItemID()));   // typed in: as typed
            }
            if (ImGui::IsItemActive()) held = true;
            hov = hov || (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ImGui::IsItemActive());
        }
        if (over >= 0) ImGui::PopStyleVar();
        ImGui::TableSetColumnIndex(2);
        if (ch && cheat_reset_button(std::string(T("Back to default: ", "К умолчанию: ")) + cheats_value_text(i, d.def, ru)))
            cheats_row_set(i, d.def, false);   // (S131) its end's key off too
        if (hov) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
            if (over >= 0) ImGui::TextColored(warn, "%s", over_text(cheats_, i, over, ru).c_str());
            ImGui::TextUnformatted(hint_of(d));
            if (d.type == CHEAT_SLIDER) ImGui::TextDisabled("%s", T("Ctrl+click: type a value", "Ctrl+щелчок: ввести число"));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    };
    auto table = [&](int g) {
        if (!ImGui::BeginTable("##rows", 3, ImGuiTableFlags_SizingFixedFit)) return;
        ImGui::TableSetupColumn("##l", ImGuiTableColumnFlags_WidthFixed, lw);
        ImGui::TableSetupColumn("##c", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##r", ImGuiTableColumnFlags_WidthFixed, fh);
        ImGui::BeginDisabled(!can);   // no game, or a file of a newer version: the groups open, the values to see
        // 01.11.2026 (item 21 review): in g_cheat_order; the rows that multiply a row under it, behind a node of their own (was
        // a "More" of the group after all its rows), closed at first
        for (int n = 0; n < CHEAT_COUNT; n++) {
            const int i = g_cheat_order[n];
            const CheatDef& d = g_cheat_defs[i];
            if (d.group != g || (d.flags & (CHEAT_MORE | CHEAT_HIDDEN | CHEAT_EDGE))) continue;   // (S131) an end of a row: no row
            row(i, -1);
            int nk = 0, nch = 0;
            while (n + 1 + nk < CHEAT_COUNT && (g_cheat_defs[g_cheat_order[n + 1 + nk]].flags & CHEAT_MORE)) {
                nch += cheats_changed(cheats_, g_cheat_order[n + 1 + nk]) ? 1 : 0;
                nk++;
            }
            if (!nk) continue;
            const CheatGroupDef& gd = g_cheat_groups[g];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            const std::string ml = std::string(gd.more_en ? T(gd.more_en, gd.more_ru) : T("More", "Ещё")) + (nch ? strfmt("  (%d)", nch) : std::string()) + "###more";
            if (cheats_open_mask_ >= 0) ImGui::SetNextItemOpen(((cheats_open_mask_ >> 5) & 1) != 0, ImGuiCond_Always);
            else if (expand_set >= 0) ImGui::SetNextItemOpen(expand_set != 0, ImGuiCond_Always);   // (S131) Expand all / Collapse all
            // (S131) open at first when one of them is not at its default, as the game's tab: no value at work out of sight
            const bool mo = ImGui::TreeNodeEx(ml.c_str(), nch ? ImGuiTreeNodeFlags_DefaultOpen : 0);
            all_open = all_open && mo;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", strfmt(T("Each multiplies %s", "Каждый умножает «%s»"), title_of(d)).c_str());
            if (mo) {
                for (int m = 1; m <= nk; m++) row(g_cheat_order[n + m], i);
                ImGui::TreePop();
            }
            ImGui::PopID();
            n += nk;
        }
        ImGui::EndDisabled();
        ImGui::EndTable();
    };
    const bool off = cheats_.v[CHEAT_ON] < 0.5f;
    if (off) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.65f);   // cheats off: the rows dimmer, still set
    for (int g = 0; g < CHEAT_GROUPS; g++) {
        int n = 0;
        for (int i = 1; i < CHEAT_COUNT; i++)
            if (g_cheat_defs[i].group == g && !(g_cheat_defs[i].flags & (CHEAT_HIDDEN | CHEAT_EDGE)) && cheats_row_changed(cheats_, i)) n++;
        const char* gname = T(g_cheat_groups[g].name_en, g_cheat_groups[g].name_ru);
        ImGui::PushID(g);
        if (cheats_open_mask_ >= 0) ImGui::SetNextItemOpen(((cheats_open_mask_ >> g) & 1) != 0, ImGuiCond_Always);
        else if (expand_set >= 0) ImGui::SetNextItemOpen(expand_set != 0, ImGuiCond_Always);   // (S131) Expand all / Collapse all
        // (item 21 review) Regina and Weapons open at first (infinite ammo in view); 14.12.2026 (S131): Items too - infinite ammo is
        // the left end of Ammo per pickup now
        const bool open = ImGui::CollapsingHeader((std::string(gname) + "###grp").c_str(), g <= CHEAT_G_ITEMS ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        all_open = all_open && open;
        header_count(gname, n, off);
        if (open) table(g);
        ImGui::PopID();
    }
    all_open_seen = all_open;   // (S131) the button's label next frame
    expand_set = -1;
    if (off) ImGui::PopStyleVar();
    ImGui::EndChild();
    cheats_write_tick(ImGui::GetTime(), held);
    ImGui::PopStyleColor(IM_ARRAYSIZE(ids));
    ImGui::End();
    if (!show_cheats_) cheats_flush();   // closed: a change held back goes now
}

// ---------------------------------------------------------------- checks without a person
// --cheats-probe (with --cheats-game <a test game folder>; never the player's game): the seeded file read; the rows as the window
// drew them (01.11.2026 review: all but the hidden one, "not yet" by the caps file, the ones another row overrides; the order of
// the table; the top bar's label); Reset all and its Ctrl+Z; options set through the window's own path (cheats_set and the write
// tick; a slider held for a second on a clock of its own), the file read back (the version line, 4 decimals, CRLF, the lines not
// the studio's kept in their order, no .tmp left); a fresh read written again byte for byte; changes made outside (as the game's
// menu will) seen by the window's own poll, one of them of the same size with the file's date put back; a write of the game's
// menu between a change here and its save kept; Ctrl+Z of one change. 06.12.2026 (S107): the lists of how many times as the game's
// file has them (seed cheat.rapid_fire=1 and cheat.enemy_count=9): the window holds those numbers, shown x5 and x10, a preset of
// the window's cheats takes them (S106 held 2 for 9: shown x3, taken by a preset, put back by Ctrl+Z), kept by a write of another
// key, every choice of both through the combo's path (cheats_choice_value, cheats_set, the write) written as the game reads it and
// shown back as that choice, then put back. 14.12.2026 (S131, the game's CHEATS tab): the keys that are ends of rows (health,
// inf_ammo, one_hit, freeze) not drawn, the seed's ends shown by their rows; every end set and left through the row's own path
// (cheats_row_set) as the game's rows do, the multipliers' "x", a drag out of an end one Ctrl+Z step, All weapons in the game's
// order. Report: <shot>.cheats.txt
void App::cheats_probe_tick() {
    if (cheats_probe_ != 1) return;
    static int base = -1, pass = 0, fail = 0, stage = 0;
    static std::vector<std::string> foreign;   // the seeded lines that are not the studio's
    static double out_at = 0;
    const std::string rep = shot_path + ".cheats.txt";
    auto out = [&](const std::string& s) {
        Bytes was;
        read_file(u8path(rep), was);
        write_text(u8path(rep), std::string(was.begin(), was.end()) + s);
    };
    auto check = [&](bool ok, const std::string& what) {
        (ok ? pass : fail)++;
        out(std::string(ok ? "PASS " : "FAIL ") + what + "\n");
    };
    if (shot_path.empty() || cheats_game_arg_.empty()) {   // only in a test folder of its own
        if (!shot_path.empty()) write_text(u8path(rep), "needs --cheats-game <a test game folder>\n");
        cheats_probe_ = 2;
        return;
    }
    if (base < 0) {
        if (frame_no < std::max(30, shot_after - 200)) return;
        base = frame_no;
    }
    const int f = frame_no - base;
    auto file_text = [&]() {
        Bytes b;
        read_file(cheats_.path, b);
        return std::string(b.begin(), b.end());
    };
    auto lines_of = [](const std::string& t) {
        std::vector<std::string> v;
        for (size_t a = 0; a < t.size();) {
            const size_t e = t.find("\r\n", a);
            v.push_back(t.substr(a, e == std::string::npos ? std::string::npos : e - a));
            if (e == std::string::npos) break;
            a = e + 2;
        }
        return v;
    };
    auto value_in = [](const std::vector<std::string>& ls, int i) {
        const std::string k = std::string(g_cheat_defs[i].key) + "=";
        for (const std::string& l : ls)
            if (l.rfind(k, 0) == 0) return l.substr(k.size());
        return std::string("-");
    };
    auto foreign_kept = [&](const std::vector<std::string>& ls) {   // all there, in their order, and no others
        size_t k = 0;
        int n = 0;
        for (const std::string& l : ls) {
            if (cheats_line_index(l) == -1) n++;
            if (k < foreign.size() && l == foreign[k]) k++;
        }
        return k == foreign.size() && n == (int)foreign.size();
    };
    auto no_id = [](const std::string& l) { return l.substr(0, l.find("###")); };
    if (f == 0) {
        write_text(u8path(rep), "");
        pass = fail = 0;
        foreign.clear();
        for (const std::string& l : cheats_.lines)
            if (cheats_line_index(l) == -1) foreign.push_back(l);
        int ncaps = 0;
        for (bool b : cheats_.caps) ncaps += b ? 1 : 0;
        out("game " + path_u8(cheats_.game) + "\nfile " + path_u8(cheats_.path) + (cheats_.exists ? "" : " (none)") + "\n" +
            (cheats_.have_caps ? strfmt("caps %d of %d keys\n", ncaps, CHEAT_COUNT) : std::string("caps none\n")));
        std::string ld;
        for (int i = 0; i < CHEAT_COUNT; i++)
            if (cheats_changed(cheats_, i)) ld += strfmt(" %s=%s", g_cheat_defs[i].key, cheats_num(cheats_.v[i]).c_str());
        out("read, not at default:" + (ld.empty() ? std::string(" -") : ld) + "\n");
        check(cheats_.exists && !foreign.empty(), strfmt("the seeded file read: %d lines, %d not the studio's (comments, unknown keys, blank)",
                                                         (int)cheats_.lines.size(), (int)foreign.size()));
        if (cheats_open_mask_ < 0) cheats_open_mask_ = 63;   // every row drawn for the next check
        return;
    }
    if (f == 1) {   // 06.12.2026 (S107): Fire speed and Dinosaur count, as the game's file has them
        const float rf0 = cheats_.v[CHEAT_RAPID_FIRE], ec0 = cheats_.v[CHEAT_ENEMY_COUNT], sp0 = cheats_.v[CHEAT_SPEED];
        const std::string rft = cheats_value_text(CHEAT_RAPID_FIRE, rf0, false), ect = cheats_value_text(CHEAT_ENEMY_COUNT, ec0, false);
        CheatPreset pr;
        std::string perr;
        float prf = -1, pec = -1;
        if (preset_take(cheats_, PRESET_CHEATS, pr, perr))
            for (const auto& kv : pr.cheats) {
                if (kv.first == g_cheat_defs[CHEAT_RAPID_FIRE].key) prf = kv.second;
                if (kv.first == g_cheat_defs[CHEAT_ENEMY_COUNT].key) pec = kv.second;
            }
        check(prf == 1 && pec == 9, strfmt("a preset of the window's cheats takes rapid_fire %s and enemy_count %s, the file's numbers%s",
                                           cheats_num(prf).c_str(), cheats_num(pec).c_str(), perr.empty() ? "" : (" - " + perr).c_str()));
        cheats_set(CHEAT_SPEED, sp0 + 10, true);   // another key written: the file read again, the others kept as they are
        cheats_flush();
        auto ls = lines_of(file_text());
        check(rf0 == 1 && rft == "x5" && ec0 == 9 && ect == "x10" && value_in(ls, CHEAT_RAPID_FIRE) == "1.0000" &&
                  value_in(ls, CHEAT_ENEMY_COUNT) == "9.0000" && value_in(ls, CHEAT_SPEED) == strfmt("%.4f", sp0 + 10),
              strfmt("seeded Fire speed %s shown \"%s\", Dinosaur count %s shown \"%s\"; cheat.speed %s written: the file keeps rapid_fire %s, "
                     "enemy_count %s", cheats_num(rf0).c_str(), rft.c_str(), cheats_num(ec0).c_str(), ect.c_str(), value_in(ls, CHEAT_SPEED).c_str(),
                     value_in(ls, CHEAT_RAPID_FIRE).c_str(), value_in(ls, CHEAT_ENEMY_COUNT).c_str()));
        static const int kTimes[] = {CHEAT_RAPID_FIRE, CHEAT_ENEMY_COUNT};
        int n = 0, ok = 0;
        std::string got;
        for (const int i : kTimes) {
            got += std::string(" ") + (g_cheat_defs[i].key + 6) + ":";
            for (int k = 0; g_cheat_defs[i].choices_en[k]; k++, n++) {
                const float want = i == CHEAT_RAPID_FIRE ? (k ? k + 1.0f : 0.0f) : (float)k;   // the game's: 0, 2..10 / 0..9
                cheats_set(i, cheats_choice_value(i, k), false);   // what the combo's choice k does
                cheats_flush();
                ls = lines_of(file_text());
                const std::string in = value_in(ls, i), shown = cheats_value_text(i, cheats_.v[i], false);
                got += " " + cheats_num((float)atof(in.c_str()));
                if (in == strfmt("%.4f", want) && cheats_choice(i, cheats_.v[i]) == k && shown == g_cheat_defs[i].choices_en[k]) ok++;
                else got += "(" + shown + "?)";
            }
        }
        check(ok == n, strfmt("every choice of both through the combo's path: %d of %d written as the game reads them and shown back as that "
                              "choice;%s", ok, n, got.c_str()));
        cheats_set(CHEAT_RAPID_FIRE, rf0, false);
        cheats_set(CHEAT_ENEMY_COUNT, ec0, false);
        cheats_set(CHEAT_SPEED, sp0, true);
        cheats_flush();
        ls = lines_of(file_text());
        check(value_in(ls, CHEAT_RAPID_FIRE) == "1.0000" && value_in(ls, CHEAT_ENEMY_COUNT) == "9.0000" && cheats_.v[CHEAT_SPEED] == sp0,
              "... then as seeded: rapid_fire " + value_in(ls, CHEAT_RAPID_FIRE) + ", enemy_count " + value_in(ls, CHEAT_ENEMY_COUNT) +
                  ", speed " + value_in(ls, CHEAT_SPEED));
        return;
    }
    if (f == 2) {
        int visible = 0, drawn = 0, notyet = 0, wrong = 0, over = 0, wrong_over = 0;
        std::string ny, ov;
        for (int i = 0; i < CHEAT_COUNT; i++) {
            const int b = cheats_drawn_[i];
            if (g_cheat_defs[i].flags & (CHEAT_HIDDEN | CHEAT_EDGE)) {   // (S131) an end of a row: no row of its own
                wrong += b ? 1 : 0;   // never drawn
                continue;
            }
            visible++;
            drawn += (b & 1) ? 1 : 0;
            const bool want = cheats_.have_caps && !cheats_.caps[cheats_row_key(cheats_, i)];
            if (b & 2) {
                notyet++;
                ny += std::string(" ") + (g_cheat_defs[i].key + 6);
            }
            wrong += ((b & 2) != 0) != want ? 1 : 0;
            if (b & 4) {
                over++;
                ov += std::string(" ") + (g_cheat_defs[i].key + 6);
            }
            wrong_over += ((b & 4) != 0) != (cheats_row_overrider(cheats_, i) >= 0) ? 1 : 0;
        }
        check(drawn == visible && wrong == 0, strfmt("rows drawn %d of %d (cheat.save_any hidden; health, inf_ammo, one_hit, freeze ends of rows), "
                                                     "\"not yet\" chips %d as the caps file says, wrong %d; not yet:%s", drawn, visible, notyet, wrong, ny.c_str()));
        // 14.12.2026 (S131): the seed's health 1 and one_hit 1 are the ends Always full of Regeneration and One hit of Dinosaur health
        // (not dimmed); Damage taken dimmed by that end, its reason names Regeneration
        const std::string why = over_text(cheats_, CHEAT_DMG_TAKEN, cheats_row_overrider(cheats_, CHEAT_DMG_TAKEN), g_lang == LANG_RU);
        check(over > 0 && wrong_over == 0 && (cheats_drawn_[CHEAT_DMG_TAKEN] & 4) && !(cheats_drawn_[CHEAT_REGEN] & 4) &&
                  !(cheats_drawn_[CHEAT_ENEMY_HP] & 4) && cheats_row_text(cheats_, CHEAT_REGEN, false) == "Always full" &&
                  cheats_row_text(cheats_, CHEAT_ENEMY_HP, false) == "One hit" && why.find(title_of(g_cheat_defs[CHEAT_REGEN])) != std::string::npos,
              strfmt("rows another one overrides (dimmed, the reason in the tooltip) %d, wrong %d:%s; Regeneration \"%s\", Dinosaur health \"%s\"; "
                     "Damage taken: \"%s\"", over, wrong_over, ov.c_str(), cheats_row_text(cheats_, CHEAT_REGEN, false).c_str(),
                     cheats_row_text(cheats_, CHEAT_ENEMY_HP, false).c_str(), why.c_str()));
        int seen[CHEAT_COUNT] = {}, bad_more = 0;
        bool perm = true;
        for (int n = 0; n < CHEAT_COUNT; n++) {
            const int i = g_cheat_order[n];
            if (i < 0 || i >= CHEAT_COUNT || seen[i]++) {
                perm = false;
                continue;
            }
            if (!(g_cheat_defs[i].flags & CHEAT_MORE)) continue;
            int p = n - 1;
            while (p >= 0 && (g_cheat_defs[g_cheat_order[p]].flags & CHEAT_MORE)) p--;
            if (p < 0 || g_cheat_defs[g_cheat_order[p]].group != g_cheat_defs[i].group) bad_more++;
        }
        check(perm && bad_more == 0, strfmt("the order: each of the %d keys once: %s; finer rows not under a row of their group: %d", CHEAT_COUNT,
                                            perm ? "yes" : "no", bad_more));
        std::string t1, t2, t3;
        CheatsFile nc = cheats_, of = cheats_;
        nc.have_caps = false;
        for (bool& b : nc.caps) b = false;
        of.v[CHEAT_ON] = 0;
        const std::string l1 = button_label(cheats_, &t1), l2 = button_label(nc, &t2), l3 = button_label(of, &t3);
        const int all = cheats_on_count(cheats_), live = cheats_live_count(cheats_);
        check(live < all && l1 == strfmt(T("Cheats (%d)###cheatsbtn", "Читы (%d)###cheatsbtn"), live) && l2 == T("Cheats###cheatsbtn", "Читы###cheatsbtn") &&
                  l3 == T("Cheats (off)###cheatsbtn", "Читы (выкл.)###cheatsbtn"),
              strfmt("the top bar: %d set, %d of them in the caps file - \"%s\"; no caps file - \"%s\" (%s); cheat.on off - \"%s\"", all, live,
                     no_id(l1).c_str(), no_id(l2).c_str(), t2.c_str(), no_id(l3).c_str()));
        float before[CHEAT_COUNT];
        memcpy(before, cheats_.v, sizeof before);
        const int w0 = cheats_writes_;
        cheats_reset_all();   // what the confirm of Reset all does
        const auto ls = lines_of(file_text());
        int at_def = 0;
        for (int i = 0; i < CHEAT_COUNT; i++) {
            const std::string s = value_in(ls, i);
            at_def += s != "-" && fabsf((float)atof(s.c_str()) - g_cheat_defs[i].def) < 1e-4f ? 1 : 0;
        }
        check(cheats_writes_ == w0 + 1 && at_def == CHEAT_COUNT,
              strfmt("Reset all: %d write, %d of %d keys at their default in the file", cheats_writes_ - w0, at_def, CHEAT_COUNT));
        check(foreign_kept(ls), strfmt("Reset all: the %d lines not the studio's kept, in their order", (int)foreign.size()));
        const int w1 = cheats_writes_;
        cheats_undo();   // Ctrl+Z in the window
        const auto lu = lines_of(file_text());
        int back = 0, nb = 0, back_file = 0;
        for (int i = 0; i < CHEAT_COUNT; i++) {
            back += cheats_.v[i] == before[i] ? 1 : 0;
            if (fabsf(before[i] - g_cheat_defs[i].def) < 1e-4f) continue;
            nb++;
            back_file += fabsf((float)atof(value_in(lu, i).c_str()) - before[i]) < 1e-4f ? 1 : 0;
        }
        check(cheats_writes_ == w1 + 1 && back == CHEAT_COUNT && back_file == nb,
              strfmt("Ctrl+Z after Reset all: %d write, %d of %d values back, %d of %d changed ones back in the file", cheats_writes_ - w1, back,
                     CHEAT_COUNT, back_file, nb));
        cheats_reset_all();   // the next checks start from the defaults
        return;
    }
    if (f == 3) {
        struct Set {
            int i;
            float v;
            bool snap;
            const char* want;
        };
        // 01.11.2026 (item 21 review): the ranges after the review (Damage taken 10-300 by 10, Regeneration 0-10 %/s by 0.5,
        // Damage dealt to 500 %) and three of the new keys
        static const Set sets[] = {{CHEAT_INF_AMMO, 1, false, "1.0000"},        {CHEAT_HEALTH, 2, false, "2.0000"},
                                   {CHEAT_DMG_TAKEN, 37, true, "40.0000"},      {CHEAT_SPAWN, 42, true, "40.0000"},
                                   {CHEAT_PICKUP_SG, 250, true, "250.0000"},    {CHEAT_PLAY_AS, 3, false, "3.0000"},
                                   {CHEAT_REGEN, 3.3f, true, "3.5000"},         {CHEAT_DMG_DEALT, 5000, true, "500.0000"},
                                   {CHEAT_HEAL, 137.5f, false, "137.5000"},     {CHEAT_FOLLOW, 9, false, "2.0000"},
                                   {CHEAT_ENEMY_HP_TREX, 250, true, "250.0000"}, {CHEAT_ALL_WEAPONS, 2, false, "2.0000"},
                                   {CHEAT_GAME_SPEED, 180, true, "175.0000"},   {CHEAT_ON, 1, false, "1.0000"}};
        const int w0 = cheats_writes_;
        for (const Set& s : sets) {
            cheats_set(s.i, s.v, s.snap);
            cheats_write_tick(ImGui::GetTime(), false);   // the end of the window's frame: a toggle, a list, a slider let go
        }
        const int wset = cheats_writes_ - w0;
        // a slider held for a second at 60 frames, on a clock of its own: at most 4 writes a second, and one once let go
        const double t0 = cheats_write_at_ + 1000;
        const int wh0 = cheats_writes_;
        for (int k = 0; k <= 60; k++) {
            cheats_set(CHEAT_SPEED, 100.0f + k, true);
            cheats_write_tick(t0 + k / 60.0, true);
        }
        const int whold = cheats_writes_ - wh0;
        cheats_write_tick(t0 + 61 / 60.0, false);
        const int wrel = cheats_writes_ - wh0 - whold;
        cheats_write_at_ = ImGui::GetTime();
        const std::string t = file_text();
        const auto ls = lines_of(t);
        int okv = 0;
        std::string bad;
        for (const Set& s : sets) {
            if (value_in(ls, s.i) == s.want) okv++;
            else bad += strfmt(" %s=%s (wanted %s)", g_cheat_defs[s.i].key, value_in(ls, s.i).c_str(), s.want);
        }
        const int nset = IM_ARRAYSIZE(sets);
        check(wset == nset - 1 && okv == nset, strfmt("set through the window's path: %d writes for %d changes (cheat.on was on already), %d of %d "
                                                      "values in the file as wanted (snapped, clamped, typed)%s", wset, nset - 1, okv, nset, bad.c_str()));
        check(whold >= 3 && whold <= 5 && wrel == 1 && value_in(ls, CHEAT_SPEED) == "160.0000",
              strfmt("a slider held 1 s at 60 frames: %d writes while held, %d once let go, the file has %s", whold, wrel, value_in(ls, CHEAT_SPEED).c_str()));
        bool crlf = true, four = true;
        int nkeys = 0;
        for (size_t k = 0; k < t.size(); k++)
            if (t[k] == '\n' && (k == 0 || t[k - 1] != '\r')) crlf = false;
        for (const std::string& l : ls) {
            if (cheats_line_index(l) < 0) continue;
            nkeys++;
            const std::string v = l.substr(l.find('=') + 1);
            const size_t dot = v.find('.');
            if (dot == std::string::npos || v.size() - dot - 1 != 4) four = false;
        }
        check(!ls.empty() && ls[0] == "version=1" && crlf && four && nkeys == CHEAT_COUNT,
              strfmt("the format of dc_user.cfg: first line \"%s\", CRLF %s, 4 decimals %s, keys %d of %d", ls.empty() ? "" : ls[0].c_str(),
                     crlf ? "yes" : "no", four ? "yes" : "no", nkeys, CHEAT_COUNT));
        check(foreign_kept(ls), strfmt("the %d lines not the studio's kept, in their order", (int)foreign.size()));
        std::error_code ec;
        check(!fs::exists(fs::path(cheats_.path.wstring() + L".tmp"), ec), "no dc_cheats.cfg.tmp left (written in place in one step)");
        CheatsFile fresh;
        cheats_open(fresh, cheats_.game);
        int same = 0;
        for (int i = 0; i < CHEAT_COUNT; i++) same += fresh.v[i] == cheats_.v[i] ? 1 : 0;
        check(same == CHEAT_COUNT && cheats_text(fresh) == t,
              strfmt("round trip: a fresh read has %d of %d values, written again it is the file byte for byte: %s", same, CHEAT_COUNT,
                     cheats_text(fresh) == t ? "yes" : "no"));
        // 14.12.2026 (S131, the game's CHEATS tab): the ends of rows through the row's own path (cheats_row_set, as its slider and
        // its reset do) - the end's key set, the row's own value kept, the row shown as the game's menu shows it; a drag out of an
        // end and on one Ctrl+Z step; typed as shown; All weapons in the game's order. Then every value back (f == 4 starts there)
        float was[CHEAT_COUNT];
        memcpy(was, cheats_.v, sizeof was);
        struct RowEnd {
            int row;
            float v;
            int key;
            float key_want;
            int row_key;   // the row's own value checked too (-1: not)
            float row_want;
            const char* text;
        };
        static const RowEnd ends[] = {
            {CHEAT_DMG_TAKEN, 50, CHEAT_HEALTH, 0, CHEAT_DMG_TAKEN, 50, "x0.5"},
            {CHEAT_DMG_TAKEN, 2, CHEAT_HEALTH, 2, CHEAT_DMG_TAKEN, 50, "No damage"},
            {CHEAT_REGEN, 10.5f, CHEAT_HEALTH, 1, CHEAT_REGEN, 3.5f, "Always full"},
            {CHEAT_REGEN, 3, CHEAT_HEALTH, 0, CHEAT_REGEN, 3, "3%"},
            {CHEAT_PICKUP, 150, CHEAT_INF_AMMO, 0, CHEAT_PICKUP, 150, "x1.5"},
            {CHEAT_PICKUP, 0, CHEAT_INF_AMMO, 1, CHEAT_PICKUP, 150, "Infinite"},
            {CHEAT_ENEMY_HP, 0, CHEAT_ONE_HIT, 1, -1, 0, "One hit"},
            {CHEAT_ENEMY_HP, 200, CHEAT_ONE_HIT, 0, CHEAT_ENEMY_HP, 200, "x2"},
            {CHEAT_ENEMY_SPEED, 0, CHEAT_FREEZE, 1, -1, 0, "Frozen"},
            {CHEAT_ENEMY_SPEED, 50, CHEAT_FREEZE, 0, CHEAT_ENEMY_SPEED, 50, "x0.5"},
            {CHEAT_DMG_TAKEN_RAPTOR, 0, CHEAT_DMG_TAKEN_RAPTOR, 0, -1, 0, "No damage"},
            {CHEAT_PICKUP_HG, 0, CHEAT_PICKUP_HG, 0, -1, 0, "Infinite"},
            {CHEAT_ENEMY_HP_RAPTOR, 0, CHEAT_ENEMY_HP_RAPTOR, 0, -1, 0, "One hit"},
            {CHEAT_ENEMY_HP_TREX, 0, CHEAT_ENEMY_HP_TREX, 10, -1, 0, "x0.1"},
            {CHEAT_DMG_HG, 150, CHEAT_DMG_HG, 150, -1, 0, "x1.5"},
            {CHEAT_SPAWN, 42, CHEAT_SPAWN, 40, -1, 0, "40%"},
            {CHEAT_ALL_WEAPONS, 2, CHEAT_ALL_WEAPONS, 2, -1, 0, "Best only"},
        };
        int eok = 0;
        std::string ebad;
        for (const RowEnd& e : ends) {
            cheats_row_set(e.row, e.v, true);   // a slider let go there (on its step)
            cheats_flush();
            const auto le = lines_of(file_text());
            const std::string txt = cheats_row_text(cheats_, e.row, false);
            if (value_in(le, e.key) == strfmt("%.4f", e.key_want) && (e.row_key < 0 || value_in(le, e.row_key) == strfmt("%.4f", e.row_want)) &&
                txt == e.text)
                eok++;
            else
                ebad += strfmt(" %s<-%s: %s=%s \"%s\";", g_cheat_defs[e.row].key + 6, cheats_num(e.v).c_str(), g_cheat_defs[e.key].key + 6,
                               value_in(le, e.key).c_str(), txt.c_str());
        }
        const int nends = IM_ARRAYSIZE(ends);
        check(eok == nends, strfmt("the ends of rows as the game's rows set them (No damage, Always full, Infinite, One hit, Frozen; a finer row's 0; "
                                   "the multipliers' x): %d of %d in the file and shown as wanted%s", eok, nends, ebad.c_str()));
        cheats_row_set(CHEAT_ENEMY_SPEED, 0, true);   // Frozen
        cheats_flush();
        if (!cheats_undo_.empty()) cheats_undo_.back().t -= 1.0;   // set a second ago
        const size_t n0 = cheats_undo_.size();
        cheats_row_set(CHEAT_ENEMY_SPEED, 20, true);    // the drag: out of the end
        cheats_row_set(CHEAT_ENEMY_SPEED, 120, true);   // ... and on
        const size_t n1 = cheats_undo_.size();
        cheats_undo();   // Ctrl+Z in the window
        const auto lz = lines_of(file_text());
        check(n1 == n0 + 1 && value_in(lz, CHEAT_FREEZE) == "1.0000" && value_in(lz, CHEAT_ENEMY_SPEED) == "50.0000" &&
                  cheats_row_text(cheats_, CHEAT_ENEMY_SPEED, false) == "Frozen",
              strfmt("a drag out of Frozen and on: %d Ctrl+Z step; undone - the file freeze %s, enemy_speed %s, the row \"%s\"", (int)(n1 - n0),
                     value_in(lz, CHEAT_FREEZE).c_str(), value_in(lz, CHEAT_ENEMY_SPEED).c_str(), cheats_row_text(cheats_, CHEAT_ENEMY_SPEED, false).c_str()));
        float px = -1, pn = -1;
        const bool pok = cheats_parse(CHEAT_DMG_HG, "x1.5", px) && std::fabs(px - 150) < 1e-3f && cheats_parse(CHEAT_DMG_TAKEN_RAPTOR, "No damage", pn) &&
                         pn == 0 && cheats_value_text(CHEAT_HEAL, 137.5f, false) == "x1.375";
        const bool wok = cheats_choice(CHEAT_ALL_WEAPONS, 2) == 1 && cheats_choice(CHEAT_ALL_WEAPONS, 1) == 2 &&
                         cheats_choice_value(CHEAT_ALL_WEAPONS, 1) == 2 && cheats_choice_value(CHEAT_ALL_WEAPONS, 2) == 1 &&
                         !strcmp(g_cheat_defs[CHEAT_ALL_WEAPONS].choices_en[1], "Best only");
        check(pok && wok, strfmt("typed as shown: \"x1.5\" for Handgun damage is %s, \"No damage\" for Damage from raptors %s, a typed 137.5 of "
                                 "Healing power shown \"%s\"; All weapons in the game's order (Off, Best only, All) with its numbers (2 Best only, "
                                 "1 All): %s", cheats_num(px).c_str(), cheats_num(pn).c_str(), cheats_value_text(CHEAT_HEAL, 137.5f, false).c_str(),
                                 wok ? "yes" : "no"));
        for (int i = 0; i < CHEAT_COUNT; i++) cheats_set(i, was[i], false);   // every value back: the next checks start from them
        cheats_flush();
        return;
    }
    if (f == 4) {   // a change made outside, as the game's menu or an editor would
        std::string t = file_text();
        const size_t at = t.find("cheat.freeze=0.0000");
        if (at != std::string::npos) t.replace(at, strlen("cheat.freeze=0.0000"), "cheat.freeze=1.0000");
        t += "cheat.outside=7.0000\r\n";
        write_text(cheats_.path, t);
        out_at = ImGui::GetTime();
        check(at != std::string::npos, "outside: cheat.freeze 0 -> 1 and a new line cheat.outside=7.0000 written into the file");
        return;
    }
    if (f < 4) return;
    const double waited = ImGui::GetTime() - out_at;
    if (stage == 0) {
        const bool seen = cheats_.v[CHEAT_FREEZE] >= 0.5f;
        if (!seen && waited < 4) return;
        bool kept = false;
        for (const std::string& l : cheats_.lines) kept = kept || l == "cheat.outside=7.0000";
        check(seen && waited <= 1.6, strfmt("the window's poll saw it after %.0f ms", waited * 1000));
        check(kept, "its new line is in what the window holds (written back with the next change)");
        // 01.11.2026 (item 21 review): the same size and the file's date put back (a toggle within one tick of a FAT32 date)
        std::error_code ec;
        const fs::file_time_type d0 = fs::last_write_time(cheats_.path, ec);
        std::string t = file_text();
        const size_t at = t.find("cheat.freeze=1.0000");
        if (at != std::string::npos) t.replace(at, strlen("cheat.freeze=1.0000"), "cheat.freeze=0.0000");
        write_text(cheats_.path, t);
        fs::last_write_time(cheats_.path, d0, ec);
        out_at = ImGui::GetTime();
        stage = 1;
        return;
    }
    if (stage != 1) return;
    const bool seen = cheats_.v[CHEAT_FREEZE] < 0.5f;
    if (!seen && waited < 4) return;
    stage = 2;
    check(seen && waited <= 1.6, strfmt("outside again, the same size, the file's date put back: cheat.freeze 1 -> 0 seen after %.0f ms", waited * 1000));
    // a write of the game's menu between a change here and its save: both kept
    cheats_set(CHEAT_SPEED, 150, true);   // here, not written yet
    std::string t = file_text();
    const size_t at = t.find("cheat.inf_items=0.0000");
    if (at != std::string::npos) t.replace(at, strlen("cheat.inf_items=0.0000"), "cheat.inf_items=1.0000");
    write_text(cheats_.path, t);   // the game's menu, meanwhile
    cheats_flush();
    auto ls = lines_of(file_text());
    check(at != std::string::npos && value_in(ls, CHEAT_INF_ITEMS) == "1.0000" && value_in(ls, CHEAT_SPEED) == "150.0000" && cheats_.v[CHEAT_INF_ITEMS] >= 0.5f,
          strfmt("the game's menu wrote cheat.inf_items=1 between a change here (cheat.speed 150) and its save: the file has inf_items %s and speed %s, "
                 "the window inf_items %s", value_in(ls, CHEAT_INF_ITEMS).c_str(), value_in(ls, CHEAT_SPEED).c_str(), cheats_num(cheats_.v[CHEAT_INF_ITEMS]).c_str()));
    // Ctrl+Z of one change; the editors' keys wait while the window has the focus
    const float h0 = cheats_.v[CHEAT_HEAL];
    cheats_set(CHEAT_HEAL, 200, true);
    cheats_flush();
    const int wu = cheats_writes_;
    cheats_undo();
    ls = lines_of(file_text());
    const bool focus0 = cheats_focus_;
    cheats_focus_ = true;
    const bool keys_off = !editor_keys();
    cheats_focus_ = focus0;
    check(cheats_.v[CHEAT_HEAL] == h0 && value_in(ls, CHEAT_HEAL) == strfmt("%.4f", h0) && cheats_writes_ == wu + 1 && keys_off,
          strfmt("Ctrl+Z of one change: cheat.heal 200 -> %s, the file %s, %d write; the editors' keys off while the window has the focus: %s",
                 cheats_num(cheats_.v[CHEAT_HEAL]).c_str(), value_in(ls, CHEAT_HEAL).c_str(), cheats_writes_ - wu, keys_off ? "yes" : "no"));
    out(strfmt("\nPASS %d, FAIL %d\n--- dc_cheats.cfg now ---\n", pass, fail) + file_text());
    cheats_probe_ = 2;
}

// ---------------------------------------------------------------- presets (12.11.2026, S41)
// the player: "a preset of settings, cheats - for the game ... if not, do it". The row under the top one: the presets
// (%APPDATA%\DinoCrisisME_Studio\presets\<name>.cfg, cheats.h CheatPreset), Load... (the cheats at once - the game reads its file
// about once a second; the settings and controls into dc_user.cfg while the game is closed, taken at its next start), Save... (what
// goes in: Cheats, Settings, Controls), Delete... (to the Recycle Bin), Folder (a preset is one file: given to another player as it
// is). A load keeps what it replaces as the preset "Before the last load" (Load it to go back); its cheats are one Ctrl+Z step.
// 13.12.2026 (S126): in Cheats' This mode the row works on the mode's mode.cfg - a preset's cheats and settings go in (not the
// settings all modes share, preset_common_key; never the controls), Save takes the mode's
static const ImVec4 kPrOk(0.55f, 0.86f, 0.55f, 1.0f), kPrWarn(0.95f, 0.62f, 0.30f, 1.0f);

static bool preset_name_ok(const std::string& name, std::string* why) {
    auto no = [&](const char* en, const char* ru) {
        if (why) *why = T(en, ru);
        return false;
    };
    if (name.find_first_not_of(' ') == std::string::npos) return no("Type a name", "Введи имя");
    if (name.size() > 60) return no("The name is too long", "Имя слишком длинное");
    if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) return no("No \\ / : * ? \" < > | in a name", "В имени нельзя \\ / : * ? \" < > |");
    for (unsigned char ch : name)
        if (ch < 32) return no("No control characters in a name", "В имени нельзя управляющие знаки");
    if (name.front() == ' ' || name.back() == ' ' || name.back() == '.') return no("No space or dot at its ends", "Без пробела и точки по краям");
    std::string u = name.substr(0, name.find('.'));
    for (char& ch : u) ch = (char)toupper((unsigned char)ch);
    static const char* const kRes[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
                                       "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    for (const char* r : kRes)
        if (u == r) return no("Windows keeps that name for itself", "Это имя Windows держит за собой");
    if (_stricmp(name.c_str(), kPresetBefore) == 0)
        return no("The studio keeps that name for what a load replaced", "Это имя студии: что было до загрузки");
    return true;
}

static std::string parts_text(int parts) {
    std::string s;
    auto add = [&](const char* en, const char* ru) {
        if (!s.empty()) s += ", ";
        s += T(en, ru);
    };
    if (parts & PRESET_CHEATS) add("cheats", "читы");
    if (parts & PRESET_SETTINGS) add("settings", "настройки");
    if (parts & PRESET_CONTROLS) add("controls", "управление");
    return s.empty() ? std::string(T("nothing", "ничего")) : s;
}

fs::path App::presets_dir() const {
    if (!presets_at_.empty()) return presets_at_;   // (S126) --modes-probe's own
    return pr_probe_.empty() ? settings_dir_ / L"presets" : u8path(pr_probe_) / L"presets";
}

void App::presets_refresh() {
    presets_ = presets_list(presets_dir());
    presets_read_ = true;
    if (!preset_sel_.empty() && std::find(presets_.begin(), presets_.end(), preset_sel_) == presets_.end()) preset_sel_.clear();
}

bool App::preset_save(const std::string& name, int parts, std::string& msg) {
    std::string why, err;
    if (!preset_name_ok(name, &why)) {
        msg = why;
        return false;
    }
    if (cheats_.mode) parts &= ~PRESET_CONTROLS;   // (S126) This mode: the mode's cheats and settings - a mode has no controls
    if (!(parts & (PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS))) {
        msg = T("Tick what goes in", "Отметь, что сохранить");
        return false;
    }
    cheats_flush();   // a change not written yet: the preset takes the window's values
    CheatPreset p;
    if (!preset_take(cheats_, parts, p, err) || !preset_write(presets_dir() / u8path(name + ".cfg"), p, err)) {
        msg = T("Not saved: ", "Не сохранено: ") + err;
        return false;
    }
    presets_refresh();
    preset_sel_ = name;
    msg = strfmt(T("Saved \"%s\": %s", "Сохранено «%s»: %s"), name.c_str(), parts_text(p.parts).c_str());
    if ((parts & ~p.parts) & (PRESET_SETTINGS | PRESET_CONTROLS))
        msg += cheats_.mode ? T(" (no settings: the mode has none of its own yet)", " (без настроек: у режима пока нет своих)")
                            : T(" (no settings: the game has no dc_user.cfg yet - start it once)", " (без настроек: у игры ещё нет dc_user.cfg - запусти её один раз)");
    return true;
}

bool App::preset_load(const std::string& name, int parts, std::string& msg) {
    CheatPreset p, was;
    std::string err;
    if (!preset_read(presets_dir() / u8path(name + ".cfg"), p, err)) {
        msg = T("Not loaded: ", "Не загружено: ") + err;
        return false;
    }
    parts &= p.parts;
    // 13.12.2026 (S126, MODES_SPEC 4): This mode - the mode's mode.cfg: its cheats and settings, never the controls (the player's)
    const bool mode = cheats_.mode, ctl_left = mode && (parts & PRESET_CONTROLS);
    if (mode) parts &= ~PRESET_CONTROLS;
    if (!parts) {
        msg = ctl_left ? T("Nothing to load: a mode has no controls (they stay the player's)", "Нечего загружать: у режима нет управления (оно остаётся игрока)")
                       : T("Nothing to load: the preset has none of that", "Нечего загружать: в наборе этого нет");
        return false;
    }
    cheats_flush();
    const int cfgp = parts & (PRESET_SETTINGS | PRESET_CONTROLS);
    // what the load replaces, as a preset of its own (Load it to go back); this one was read first, so loading that one works too
    if (preset_take(cheats_, PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS, was, err))
        preset_write(presets_dir() / u8path(std::string(kPresetBefore) + ".cfg"), was, err);
    std::vector<std::string> done, notdone;
    if (parts & PRESET_CHEATS) {
        cheats_undo_.push_back(CheatStep{{}, ImGui::GetTime()});   // one step for Ctrl+Z
        cheats_batch_ = true;
        for (int i = 0; i < CHEAT_COUNT; i++) {
            float v = g_cheat_defs[i].def;   // a key the preset has not (saved by an older studio): its default
            for (auto& kv : p.cheats)
                if (kv.first == g_cheat_defs[i].key) v = kv.second;
            cheats_set(i, v, false);
        }
        cheats_batch_ = false;
        if (cheats_undo_.back().was.empty()) cheats_undo_.pop_back();
        cheats_flush();
        if (cheats_err_.empty()) done.push_back(T("the cheats (the game takes them at once)", "читы (игра берёт их сразу)"));
        else notdone.push_back(T("the cheats: ", "читы: ") + cheats_err_);
    }
    if (cfgp && mode) {   // (S126) the settings but the ones all modes share into mode.cfg (the game reads it when the mode is turned on)
        int changed = 0, skipped = 0;
        if (preset_apply_mode(cheats_.path, p, changed, skipped, err)) {
            std::string s = changed ? strfmt(T("the settings - %d line(s) of mode.cfg (the game takes them when the mode is turned on)",
                                               "настройки - строк mode.cfg: %d (игра возьмёт их при включении режима)"),
                                             changed)
                                    : std::string(T("the settings - as they were", "настройки - и так такие"));
            if (skipped) s += strfmt(T(", %d common to all modes left out", ", общих для всех режимов не взято: %d"), skipped);
            done.push_back(s);
            if (changed && mode_on() && mode_.settings.empty()) {   // the mode's block names its settings file (as a write of its cheats)
                mode_.settings = path_u8(cheats_.path.filename());
                std::string e2;
                if (!mode_write(mode_dir_, mode_, e2)) notdone.push_back(e2);
            }
        } else {
            notdone.push_back(T("the settings - ", "настройки - ") + err);
        }
    } else if (cfgp && game_running_in(cheats_.game)) {
        notdone.push_back(parts_text(cfgp) + T(" - the game is running: close it and Load again", " - игра запущена: закрой её и загрузи снова"));
    } else if (cfgp) {
        int changed = 0;
        if (preset_apply_cfg(cheats_user_cfg(cheats_), p, cfgp, changed, err))
            done.push_back(changed ? strfmt(T("%s - %d line(s) of dc_user.cfg (the game takes them at its next start)",
                                              "%s - строк dc_user.cfg: %d (игра возьмёт их при следующем запуске)"),
                                            parts_text(cfgp).c_str(), changed)
                                   : parts_text(cfgp) + T(" - as they were", " - и так такие"));
        else
            notdone.push_back(parts_text(cfgp) + " - " + err);
    }
    if (ctl_left) done.push_back(T("not the controls (a mode has none: they stay the player's)", "без управления (у режима его нет: оно остаётся игрока)"));
    msg.clear();
    if (!done.empty()) {
        msg = strfmt(T("Loaded \"%s\": ", "Загружено «%s»: "), name.c_str());
        for (size_t k = 0; k < done.size(); k++) msg += (k ? "; " : "") + done[k];
        msg += ". ";
    }
    if (!notdone.empty()) {
        msg += done.empty() ? strfmt(T("Not loaded \"%s\": ", "Не загружено «%s»: "), name.c_str()) : std::string(T("Not loaded: ", "Не загружено: "));
        for (size_t k = 0; k < notdone.size(); k++) msg += (k ? "; " : "") + notdone[k];
        msg += ". ";
    }
    msg += strfmt(T("What was there: the preset \"%s\"", "Что было: набор «%s»"), kPresetBefore);
    presets_refresh();
    return notdone.empty();
}

bool App::preset_delete(const std::string& name, std::string& msg) {
    if (!to_recycle_bin(presets_dir() / u8path(name + ".cfg"))) {
        msg = T("Not deleted: the file is busy", "Не удалено: файл занят");
        return false;
    }
    presets_refresh();
    msg = strfmt(T("\"%s\" is in the Recycle Bin", "«%s» - в Корзине"), name.c_str());
    return true;
}

void App::presets_row() {
    if (!presets_read_) presets_refresh();
    const bool mode = cheats_.mode, can = (!cheats_.game.empty() || mode) && cheats_.version <= 1;   // (S126) This mode: the mode's file needs no game
    const std::string dir = path_u8(presets_dir());
    auto has_name = [&](const std::string& n) {
        for (const std::string& x : presets_)
            if (_stricmp(x.c_str(), n.c_str()) == 0) return true;
        return false;
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T("Preset", "Набор"));
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(mode ? T("Presets: the cheats, the game's settings and its controls under a name.\nIn This mode Load puts a preset's cheats and settings "
                                   "into the mode's mode.cfg -\nnot the controls (the player's own), nor the settings all modes share (the language, the screen\n"
                                   "mode and size, the RetroAchievements notices, auto low graphics, the cheats preset); Save takes the mode's.\nKept in %s",
                                   "Наборы: читы, настройки и управление игры под именем.\nВ This mode Загрузить кладёт читы и настройки набора в mode.cfg режима -\n"
                                   "без управления (оно игрока) и без настроек, общих для всех режимов (язык, режим и размер экрана,\n"
                                   "уведомления RetroAchievements, авто-снижение графики, набор читов); Сохранить берёт режима.\nЛежат в %s")
                               : T("Presets: the cheats, the game's settings and its controls under a name, loaded back in one step.\nKept in %s",
                                   "Наборы: читы, настройки и управление игры под именем, загружаются одним шагом.\nЛежат в %s"),
                          dir.c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(240);
    const char* shown = !preset_sel_.empty() ? preset_sel_.c_str() : presets_.empty() ? T("(none yet)", "(пока нет)") : T("(pick one)", "(выбери)");
    if (ImGui::BeginCombo("##preset", shown, ImGuiComboFlags_HeightLargest)) {
        if (ImGui::IsWindowAppearing()) presets_refresh();
        for (const std::string& n : presets_)
            if (ImGui::Selectable(n.c_str(), n == preset_sel_)) preset_sel_ = n;
        if (presets_.empty()) ImGui::TextDisabled("%s", T("No presets yet: Save... makes one", "Наборов пока нет: Сохранить... делает набор"));
        ImGui::EndCombo();
    }
    auto open_load = [&] {
        std::string err;
        preset_peek_ok_ = preset_read(presets_dir() / u8path(preset_sel_ + ".cfg"), preset_peek_, err);
        preset_peek_err_ = err;
        for (int k = 0; k < 3; k++) preset_load_parts_[k] = ((preset_peek_.parts >> k) & 1) != 0;
        preset_run_at_ = -1;
        ImGui::OpenPopup("##presetload");
    };
    auto open_save = [&] {
        const std::string def = preset_sel_.empty() || preset_sel_ == kPresetBefore ? std::string(T("My preset", "Мой набор")) : preset_sel_;
        snprintf(preset_name_, sizeof preset_name_, "%s", def.c_str());
        ImGui::OpenPopup("##presetsave");
    };
    ImGui::SameLine();
    ImGui::BeginDisabled(!can || preset_sel_.empty());
    if (ImGui::Button(T("Load...", "Загрузить..."))) open_load();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !can ? T("No game to load into", "Некуда загружать: нет игры")
                                : preset_sel_.empty() ? T("Pick a preset first", "Сначала выбери набор")
                                : mode ? T("The picked preset into the mode (mode.cfg): its cheats and settings - the game takes them when the mode is turned on",
                                           "Выбранный набор - в режим (mode.cfg): читы и настройки - игра возьмёт их при включении режима")
                                       : T("The picked preset into the game: the cheats at once, the settings and controls at its next start",
                                           "Выбранный набор - в игру: читы сразу, настройки и управление - при следующем запуске"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(T("Save...", "Сохранить..."))) open_save();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !can  ? T("No game to take them from", "Неоткуда брать: нет игры")
                                : mode ? T("The mode's cheats and settings as they are now - a preset", "Читы и настройки режима, как сейчас, - набором")
                                       : T("The cheats and the game's settings as they are now - a preset", "Читы и настройки игры, как сейчас, - набором"));
    ImGui::SameLine();
    ImGui::BeginDisabled(preset_sel_.empty());
    if (ImGui::Button(T("Delete...", "Удалить..."))) ImGui::OpenPopup("##presetdel");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Folder", "Папка"))) {
        std::error_code ec;
        fs::create_directories(presets_dir(), ec);
        open_in_explorer(presets_dir());
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", (dir + T("\nA preset is one file: give it to another player as it is", "\nНабор - один файл: его можно отдать другому игроку как есть")).c_str());
    // checks: the windows opened as their buttons open them
    if (preset_popup_ == 1 && can) open_save();
    else if (preset_popup_ == 2 && can && !preset_sel_.empty()) open_load();
    else if (preset_popup_ == 3 && !preset_sel_.empty()) ImGui::OpenPopup("##presetdel");
    if (preset_popup_ >= 1 && preset_popup_ <= 3) preset_popup_ = 0;

    if (ImGui::BeginPopup("##presetsave")) {
        if (preset_popup_ == 9) ImGui::CloseCurrentPopup();
        ImGui::TextUnformatted(mode ? T("Save the mode's cheats and settings as a preset", "Сохранить читы и настройки режима набором")
                                    : T("Save the cheats and the game's settings as a preset", "Сохранить читы и настройки игры набором"));
        ImGui::SetNextItemWidth(280);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText(T("Name", "Имя"), preset_name_, sizeof preset_name_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Checkbox(T("Cheats", "Читы"), &preset_save_parts_[0]);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Every cheat of this window as it is now", "Все читы этого окна, как сейчас"));
        ImGui::SameLine();
        ImGui::Checkbox(T("Settings", "Настройки"), &preset_save_parts_[1]);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", mode ? T("The mode's settings (its lines of mode.cfg)", "Настройки режима (его строки mode.cfg)")
                                         : T("The game's options (dc_user.cfg): screen, graphics, camera, aim, game.\nNot the gamepad of this PC",
                                             "Параметры игры (dc_user.cfg): экран, графика, камера, прицел, игра.\nБез геймпада этого ПК"));
        ImGui::SameLine();
        ImGui::BeginDisabled(mode);   // (S126) a mode has no controls
        ImGui::Checkbox(T("Controls", "Управление"), &preset_save_parts_[2]);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", mode ? T("A mode has no controls: they stay the player's", "У режима нет управления: оно остаётся игрока")
                                         : T("Keys and buttons, layouts, the control scheme", "Клавиши и кнопки, раскладки, схема управления"));
        const std::string nm = preset_name_;
        std::string why;
        const bool ok = preset_name_ok(nm, &why);
        const bool exists = ok && has_name(nm);
        const int parts = (preset_save_parts_[0] ? PRESET_CHEATS : 0) | (preset_save_parts_[1] ? PRESET_SETTINGS : 0) |
                          (preset_save_parts_[2] && !mode ? PRESET_CONTROLS : 0);
        if (!ok) ImGui::TextColored(kPrWarn, "%s", why.c_str());
        else if (exists) ImGui::TextColored(kPrWarn, T("Replaces the preset \"%s\"", "Заменит набор «%s»"), nm.c_str());
        else if (!parts) ImGui::TextColored(kPrWarn, "%s", T("Tick what goes in", "Отметь, что сохранить"));
        ImGui::BeginDisabled(!ok || !parts);
        if (ImGui::Button(exists ? T("Replace", "Заменить") : T("Save", "Сохранить")) || (enter && ok && parts)) {
            preset_msg_bad_ = !preset_save(nm, parts, preset_msg_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##presetload")) {
        if (preset_popup_ == 9) ImGui::CloseCurrentPopup();
        ImGui::Text(T("Load the preset \"%s\"?", "Загрузить набор «%s»?"), preset_sel_.c_str());
        if (!preset_peek_ok_) {
            ImGui::TextColored(kPrWarn, "%s", preset_peek_err_.c_str());
        } else {
            // 14.12.2026 (S131): counted as the window's rows (cheats_on_count): an end of a row counts as its row
            CheatsFile pf;
            for (int i = 0; i < CHEAT_COUNT; i++) pf.v[i] = g_cheat_defs[i].def;
            for (const auto& kv : preset_peek_.cheats) {
                const int i = cheats_find(kv.first);
                if (i >= 0) pf.v[i] = cheats_clamp(i, kv.second, false);
            }
            const int nch = cheats_on_count(pf);
            static const char* const kNames[3][2] = {{"Cheats", "Читы"}, {"Settings", "Настройки"}, {"Controls", "Управление"}};
            int common = 0;   // (S126) This mode: the preset's settings all modes share are left out
            for (const auto& kv : preset_peek_.settings) common += preset_common_key(kv.first) ? 1 : 0;
            for (int k = 0; k < 3; k++) {
                const bool has = ((preset_peek_.parts >> k) & 1) != 0, off = mode && k == 2;   // (S126) a mode has no controls
                std::string lbl = T(kNames[k][0], kNames[k][1]);
                if (off) lbl += T(" - a mode has none (the player's own)", " - у режима его нет (оно игрока)");
                else if (!has) lbl += T(" - not in the preset", " - нет в наборе");
                else if (k == 0) lbl += strfmt(T(" - %d not at default", " - не по умолчанию: %d"), nch);
                else if (k == 1 && mode)
                    lbl += strfmt(T(" - %d line(s) into the mode, %d common to all modes left out", " - строк в режим: %d, общих для всех режимов не взято: %d"),
                                  (int)preset_peek_.settings.size() - common, common);
                else lbl += strfmt(T(" - %d line(s)", " - строк: %d"), (int)(k == 1 ? preset_peek_.settings.size() : preset_peek_.controls.size()));
                lbl += "##pl" + std::to_string(k);
                bool no = false;
                ImGui::BeginDisabled(!has || off);
                ImGui::Checkbox(lbl.c_str(), off ? &no : &preset_load_parts_[k]);
                ImGui::EndDisabled();
            }
            int parts = 0;
            for (int k = 0; k < 3; k++)
                if (preset_load_parts_[k]) parts |= 1 << k;
            parts &= preset_peek_.parts;
            if (mode) parts &= ~PRESET_CONTROLS;
            if (ImGui::GetTime() >= preset_run_at_) {
                preset_running_ = game_running_in(cheats_.game);
                preset_run_at_ = ImGui::GetTime() + 0.5;
            }
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 460);
            if ((parts & (PRESET_SETTINGS | PRESET_CONTROLS)) && preset_running_ && !mode)
                ImGui::TextColored(kPrWarn, "%s", T("The game is running: its settings and controls can't be loaded now - close it and Load again (the cheats load now)",
                                                    "Игра запущена: настройки и управление сейчас не загрузить - закрой её и загрузи набор ещё раз (читы загрузятся сразу)"));
            ImGui::TextDisabled("%s", mode ? T("Into the mode's mode.cfg: the game reads it when the mode is turned on.",
                                               "В mode.cfg режима: игра читает его при включении режима.")
                                           : T("The cheats go at once; the settings and controls - at the game's next start.",
                                               "Читы - сразу; настройки и управление - при следующем запуске игры."));
            ImGui::TextDisabled(T("What is there now is kept as the preset \"%s\".", "Что сейчас - сохранится набором «%s»."), kPresetBefore);
            ImGui::PopTextWrapPos();
            ImGui::BeginDisabled(!parts);
            if (ImGui::Button(T("Load", "Загрузить"))) {
                preset_msg_bad_ = !preset_load(preset_sel_, parts, preset_msg_);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##presetdel")) {
        if (preset_popup_ == 9) ImGui::CloseCurrentPopup();
        ImGui::Text(T("Delete the preset \"%s\"? It goes to the Recycle Bin", "Удалить набор «%s»? Он уйдёт в Корзину"), preset_sel_.c_str());
        if (ImGui::Button(T("Delete", "Удалить"))) {
            preset_msg_bad_ = !preset_delete(preset_sel_, preset_msg_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (preset_popup_ == 9) preset_popup_ = 0;
    if (!preset_msg_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(preset_msg_bad_ ? kPrWarn : kPrOk, "%s", preset_msg_.c_str());
        ImGui::PopTextWrapPos();
    }
}

// --presets-probe <dir> (12.11.2026, S41; with --cheats-game <dir>\game - a test game folder, never the player's game; presets in
// <dir>\presets): the name rule; Save - every cheat key, dc_user.cfg's settings and controls apart (never the version, boot.*,
// pad.device), read back, Replace; Load - the cheats at once (one Ctrl+Z step), dc_user.cfg's lines of the preset changed in place
// and every other line as it was (byte for byte), what it replaced as "Before the last load", and that one loaded back; a running
// game (a copy of ping.exe as its DinoCrisisME.exe) - its settings left alone, the cheats loaded; closed - loaded; Delete; a newer
// and a broken preset refused. Pictures 1_row, 2_save, 3_load_running, 4_end. Report <dir>\presets_probe.txt
void App::presets_probe() {
    if (pr_probe_.empty() || pr_probe_step_ >= 100) return;
    if (pr_probe_wait_ > 0) {
        pr_probe_wait_--;
        return;
    }
    const fs::path dir = u8path(pr_probe_), pdir = presets_dir();
    auto log = [&](const std::string& s) { pr_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) pr_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", pr_probe_fail_ ? "RESULT FAIL" : "RESULT OK", pr_probe_fail_));
        write_text(dir / "presets_probe.txt", pr_log_);
        pr_probe_step_ = 100;
    };
    auto text_of = [](const fs::path& p) {
        Bytes b;
        read_file(p, b);
        return std::string(b.begin(), b.end());
    };
    auto lines = [](const std::string& t) {
        std::vector<std::string> v;
        for (size_t a = 0; a < t.size();) {
            const size_t e = t.find('\n', a);
            std::string l = t.substr(a, e == std::string::npos ? std::string::npos : e - a);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            v.push_back(l);
            if (e == std::string::npos) break;
            a = e + 1;
        }
        return v;
    };
    auto cv = [](const CheatPreset& q, int i) {
        for (auto& kv : q.cheats)
            if (kv.first == g_cheat_defs[i].key) return kv.second;
        return -999.0f;
    };
    auto sv = [](const std::vector<std::pair<std::string, std::string>>& v, const std::string& k) {
        for (auto& kv : v)
            if (kv.first == k) return kv.second;
        return std::string("(none)");
    };
    auto in_file = [&](int i, const char* val) {   // dc_cheats.cfg has that line
        return ("\n" + text_of(cheats_.path)).find(std::string("\n") + g_cheat_defs[i].key + "=" + val) != std::string::npos;
    };
    static std::string cfg0, mid, key_s, val_s;   // the seeded dc_user.cfg; it with one setting changed; that setting, its value
    static void* run = nullptr;                   // the stand-in game of steps 7-10
    const fs::path cfg = cheats_user_cfg(cheats_);
    const fs::path game = cheats_.game;
    const fs::path stand_in = game / L"DinoCrisisME.exe";
    std::string msg, err;
    switch (pr_probe_step_) {
    case 0: {
        if (!cheats_init_ || frame_no < 40) {
            if (frame_no > 3000) {
                check(false, "the Cheats window up within 3000 frames");
                finish();
            }
            return;
        }
        log("game " + path_u8(game) + "\ncheats " + path_u8(cheats_.path) + "\nsettings " + path_u8(cfg) + "\npresets " + path_u8(pdir));
        std::error_code ec;
        const bool own = !cheats_game_arg_.empty() && !game.empty() && fs::equivalent(game, u8path(cheats_game_arg_), ec);
        check(own, "--cheats-game given and taken: a game folder of the probe's own (never the player's)");
        check(!shot_path.empty(), "a --shot run: settings.json is not written");
        check(pdir == dir / L"presets", "the probe's presets folder (not the studio's)");
        if (!own || shot_path.empty()) {
            finish();
            return;
        }
        cfg0 = text_of(cfg);
        check(!cfg0.empty() && cheats_.have_caps, strfmt("the seeded dc_user.cfg (%d bytes) and dc_cheats_caps.cfg", (int)cfg0.size()));
        presets_refresh();
        check(presets_.empty(), "no presets yet");
        check(!game_running_in(game), "the game of that folder is not running");
        struct { std::string n; bool ok; } names[] = {
            {"Easy", true}, {"Лёгкий режим", true}, {"a.b", true}, {"", false}, {"   ", false}, {"a/b", false}, {"a:b", false},
            {"con", false}, {"Com1.txt", false}, {"x.", false}, {" x", false}, {"Before the last load", false},
            {"before the LAST load", false}, {std::string(61, 'x'), false}, {std::string(60, 'x'), true}};
        for (auto& t : names) {
            std::string why;
            const bool ok = preset_name_ok(t.n, &why);
            check(ok == t.ok, strfmt("the name \"%s\": %s", t.n.size() > 40 ? strfmt("%d x", (int)t.n.size()).c_str() : t.n.c_str(),
                                     ok ? "taken" : ("refused - " + why).c_str()));
        }
        pr_probe_step_ = 1;
        break;
    }
    case 1: {   // Save: the cheats and the settings; the controls apart; read back; Replace; refused ones
        cheats_reset_all();
        cheats_set(CHEAT_INF_AMMO, 1.0f, false);
        cheats_set(CHEAT_DMG_DEALT, g_cheat_defs[CHEAT_DMG_DEALT].hi, false);
        cheats_flush();
        const float dmg = cheats_.v[CHEAT_DMG_DEALT];
        bool ok = preset_save("Easy", PRESET_CHEATS | PRESET_SETTINGS, msg);   // a call first: the order of a call's arguments is not fixed
        check(ok, "Save \"Easy\" (cheats, settings): " + msg);
        CheatPreset p;
        ok = preset_read(pdir / L"Easy.cfg", p, err);
        check(ok && p.parts == (PRESET_CHEATS | PRESET_SETTINGS), strfmt("read back: parts %d %s", p.parts, err.c_str()));
        check((int)p.cheats.size() == CHEAT_COUNT, strfmt("every cheat key: %d of %d", (int)p.cheats.size(), CHEAT_COUNT));
        check(cv(p, CHEAT_INF_AMMO) == 1.0f && fabsf(cv(p, CHEAT_DMG_DEALT) - dmg) < 1e-3f && dmg != g_cheat_defs[CHEAT_DMG_DEALT].def,
              "... with the values set: inf_ammo 1, dmg_dealt " + cheats_num(dmg));
        std::map<std::string, std::string> s, c;   // the seeded file as the game reads it: the last line of a key wins
        for (const std::string& l : lines(cfg0)) {
            const size_t e = l.find('=');
            if (e == std::string::npos) continue;
            const std::string k = l.substr(0, e);
            const int part = preset_part(k);
            if (part == PRESET_SETTINGS) s[k] = l.substr(e + 1);
            if (part == PRESET_CONTROLS) c[k] = l.substr(e + 1);
        }
        bool same = p.settings.size() == s.size() && !s.empty();
        for (auto& kv : p.settings) same = same && s.count(kv.first) && s[kv.first] == kv.second;
        check(same, strfmt("the settings: %d lines of dc_user.cfg, each value's text as written", (int)p.settings.size()));
        bool never = true;
        for (auto& kv : p.settings)
            never = never && kv.first != "version" && kv.first != "pad.device" && kv.first.rfind("boot.", 0) != 0 && kv.first.rfind("bind.", 0) != 0 &&
                    kv.first.rfind("inp.", 0) != 0;
        check(never && p.controls.empty(), "no version, pad.device, boot.*; the controls (bind.*, inp.*) not in it");
        const std::string ft = text_of(pdir / L"Easy.cfg");
        size_t lf = 0, crlf = 0;
        for (size_t k = 0; k < ft.size(); k++)
            if (ft[k] == '\n') (k && ft[k - 1] == '\r' ? crlf : lf)++;
        check(ft.rfind("version=1\r\n[cheats]\r\ncheat.on=", 0) == 0 && ft.find("\r\n[settings]\r\n") != std::string::npos &&
                  ft.find("[controls]") == std::string::npos && lf == 0,
              strfmt("the file: version=1, [cheats], [settings], %d lines CRLF", (int)crlf));
        ok = preset_save("Pad", PRESET_CONTROLS, msg);
        check(ok, "Save \"Pad\" (controls): " + msg);
        CheatPreset q;
        ok = preset_read(pdir / L"Pad.cfg", q, err);
        check(ok && q.parts == PRESET_CONTROLS && q.controls.size() == c.size() && !c.empty() && q.cheats.empty() && q.settings.empty(),
              strfmt("... read back: %d lines of controls (bind.*, inp.*), nothing else", (int)q.controls.size()));
        check(preset_save("Easy", PRESET_CHEATS | PRESET_SETTINGS, msg) && text_of(pdir / L"Easy.cfg") == ft, "Save \"Easy\" again: replaced, the same text");
        ok = preset_save("a/b", PRESET_CHEATS, msg);
        check(!ok, "a bad name refused: " + msg);
        ok = preset_save("Empty", 0, msg);
        check(!ok, "nothing ticked refused: " + msg);
        presets_refresh();
        int files = 0;
        std::error_code ec;
        for (fs::directory_iterator it(pdir, ec), end; !ec && it != end; it.increment(ec)) files++;
        check(presets_.size() == 2 && presets_[0] == "Easy" && presets_[1] == "Pad" && files == 2, strfmt("the list: Easy, Pad; %d files, no .tmp", files));
        key_s = p.settings.empty() ? std::string() : p.settings[0].first;
        val_s = p.settings.empty() ? std::string() : p.settings[0].second;
        if (val_s == "7.0000" && p.settings.size() > 1) {
            key_s = p.settings[1].first;
            val_s = p.settings[1].second;
        }
        log("  the setting the probe changes as the game's menu would: " + key_s + "=" + val_s + " -> 7.0000");
        preset_sel_ = "Easy";
        preset_msg_bad_ = false;
        preset_msg_ = "Saved \"Easy\": cheats, settings";
        pr_probe_step_ = 2;
        pr_probe_wait_ = 3;
        break;
    }
    case 2:
        snap_path = path_u8(dir / L"1_row.png");
        pr_probe_step_ = 3;
        pr_probe_wait_ = 3;
        break;
    case 3:
        preset_popup_ = 1;
        pr_probe_step_ = 4;
        pr_probe_wait_ = 4;
        break;
    case 4:
        snap_path = path_u8(dir / L"2_save.png");
        pr_probe_step_ = 5;
        pr_probe_wait_ = 3;
        break;
    case 5: {   // Load: the cheats back at once, dc_user.cfg's changed line back and every other line as it was
        preset_popup_ = 9;
        cheats_reset_all();
        std::string t;
        for (const std::string& l : lines(cfg0)) t += (l == key_s + "=" + val_s ? key_s + "=7.0000" : l) + "\r\n";
        check(cfg0.find("\r\n") != std::string::npos && write_text(cfg, t) && text_of(cfg) != cfg0, "dc_user.cfg changed as the game's menu would: " + key_s + "=7.0000");
        mid = text_of(cfg);
        const bool ok = preset_load("Easy", PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS, msg);
        check(ok, "Load \"Easy\": " + msg);
        check(cheats_.v[CHEAT_INF_AMMO] == 1.0f && in_file(CHEAT_INF_AMMO, "1.0000") && cheats_.v[CHEAT_DMG_DEALT] == g_cheat_defs[CHEAT_DMG_DEALT].hi,
              "the cheats back at once: the window and dc_cheats.cfg");
        check(text_of(cfg) == cfg0, "dc_user.cfg: that setting back, every other line as it was - the seeded file byte for byte");
        CheatPreset b;
        check(preset_read(pdir / u8path(std::string(kPresetBefore) + ".cfg"), b, err) && b.parts == 7 &&
                  cv(b, CHEAT_INF_AMMO) == g_cheat_defs[CHEAT_INF_AMMO].def && sv(b.settings, key_s) == "7.0000",
              "what it replaced kept as \"Before the last load\": the cheats reset, " + key_s + "=7.0000, the controls");
        std::error_code ec;
        check(!fs::exists(cfg.wstring() + L".tmp", ec), "no dc_user.cfg.tmp left");
        pr_probe_step_ = 6;
        break;
    }
    case 6: {   // that one loaded back - and a load's cheats are one Ctrl+Z step
        const bool ok = preset_load(kPresetBefore, 7, msg);
        check(ok, "Load \"Before the last load\": " + msg);
        check(cheats_.v[CHEAT_INF_AMMO] == g_cheat_defs[CHEAT_INF_AMMO].def && text_of(cfg) == mid, "... back as before the load: the cheats reset, " + key_s + "=7.0000");
        CheatPreset b;
        check(preset_read(pdir / u8path(std::string(kPresetBefore) + ".cfg"), b, err) && cv(b, CHEAT_INF_AMMO) == 1.0f && sv(b.settings, key_s) == val_s,
              "... and it now holds what this load replaced (Easy's): back and forth works");
        cheats_undo();
        check(cheats_.v[CHEAT_INF_AMMO] == 1.0f && cheats_.v[CHEAT_DMG_DEALT] == g_cheat_defs[CHEAT_DMG_DEALT].hi && in_file(CHEAT_INF_AMMO, "1.0000"),
              "Ctrl+Z: the load's cheats back in one step");
        run = cheats_probe_start(stand_in, L"-n 30 127.0.0.1");
        check(run != nullptr, "the stand-in game started (a copy of ping.exe as DinoCrisisME.exe)");
        pr_probe_step_ = 7;
        pr_probe_wait_ = 60;
        break;
    }
    case 7: {   // the game running: its settings left alone, the cheats loaded
        check(game_running_in(game), "the game of that folder is running");
        cheats_reset_all();
        const std::string t0 = text_of(cfg);
        const bool ok = preset_load("Easy", 7, msg);
        check(!ok && msg.find("running") != std::string::npos, "Load \"Easy\" with the game running - the settings refused: " + msg);
        check(text_of(cfg) == t0 && t0 == mid, "dc_user.cfg not touched while the game runs");
        check(cheats_.v[CHEAT_INF_AMMO] == 1.0f && in_file(CHEAT_INF_AMMO, "1.0000"), "the cheats loaded all the same");
        preset_msg_bad_ = true;
        preset_msg_ = msg;
        preset_sel_ = "Easy";
        preset_popup_ = 2;
        pr_probe_step_ = 8;
        pr_probe_wait_ = 4;
        break;
    }
    case 8:
        snap_path = path_u8(dir / L"3_load_running.png");
        pr_probe_step_ = 9;
        pr_probe_wait_ = 3;
        break;
    case 9:
        preset_popup_ = 9;
        cheats_probe_stop(run);
        run = nullptr;
        pr_probe_step_ = 10;
        pr_probe_wait_ = 20;
        break;
    case 10: {   // closed: loaded; Delete; a newer and a broken preset refused
        check(!game_running_in(game), "the stand-in game stopped");
        bool ok = preset_load("Easy", 7, msg);
        check(ok && text_of(cfg) == cfg0, "the game closed - Load \"Easy\": the settings loaded: " + msg);
        preset_msg_bad_ = false;
        preset_msg_ = msg;
        ok = preset_delete("Pad", msg);
        check(ok && !fs::exists(pdir / L"Pad.cfg"), "Delete \"Pad\": " + msg);
        check(presets_.size() == 2 && presets_[0] == kPresetBefore && presets_[1] == "Easy", "the list: Before the last load, Easy");
        write_text(pdir / L"Future.cfg", "version=2\r\n[cheats]\r\ncheat.inf_ammo=1.0000\r\n");
        ok = preset_load("Future", 7, msg);
        check(!ok && msg.find("newer") != std::string::npos, "a preset of a newer studio refused: " + msg);
        write_text(pdir / L"Broken.cfg", std::string("\x00\x01junk\xFF", 7));
        ok = preset_load("Broken", 7, msg);
        check(!ok && msg.find("not a preset") != std::string::npos, "a broken preset refused: " + msg);
        check(text_of(cfg) == cfg0, "dc_user.cfg as the last good load left it");
        std::error_code ec;
        fs::remove(pdir / L"Future.cfg", ec);
        fs::remove(pdir / L"Broken.cfg", ec);
        presets_refresh();
        preset_sel_ = "Easy";
        pr_probe_step_ = 11;
        pr_probe_wait_ = 3;
        break;
    }
    case 11:
        snap_path = path_u8(dir / L"4_end.png");
        pr_probe_step_ = 12;
        pr_probe_wait_ = 3;
        break;
    default:
        finish();
    }
}

}  // namespace dc
