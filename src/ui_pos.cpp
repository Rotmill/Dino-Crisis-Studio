// 02.11.2026 (STUDIO_REVIEW_1101 4.2.22, F9 of impl_42\batch1_fixes): one position field for the whole studio - metres, up
// positive, as the enemies', items' and pieces' panels said it (the doors, the collision and the cameras said mm, up minus).
// The stored numbers stay the game's (mm, Y down): the field converts them, and only it. It shows them exact to the mm, so a
// number typed back gives the same stored integer; a drag goes by the step of the view's corner on its grid, as the drags in
// the view. Check: --units-probe (<shot>.units.txt)
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "i18n.h"
#include "script_edit.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

constexpr float kPx = 4.0f;   // a drag: one step of the view's corner every 4 px

// the colours of the axes, as the manipulator's in the view (X red, up green, Z blue)
ImU32 axis_col(char a) {
    return a == 'x' ? IM_COL32(235, 70, 70, 255) : a == 'y' ? IM_COL32(95, 215, 95, 255) : a == 'z' ? IM_COL32(80, 140, 255, 255) : 0;
}

uint64_t fnv64(const Bytes& b) {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t c : b) { h ^= c; h *= 1099511628211ull; }
    return h;
}

}  // namespace

double pos_m(int v, char axis) { return (axis == 'y' ? -v : v) / 1000.0; }

int pos_mm(double m, char axis, int lo, int hi) {
    double s = std::round(m * 1000.0);
    if (axis == 'y') s = -s;
    return (int)std::clamp(s, (double)lo, (double)hi);
}

std::string pos_num(int v, char axis) { return strfmt("%g", pos_m(v, axis)); }   // up to 6 digits: every mm of +-65.535 m

std::string pos_text(const int* v, const char* axes) {
    std::string s;
    for (int k = 0; axes[k]; k++) s += (k ? ", " : "") + pos_num(v[k], axes[k]);
    return s + T(" m", " м");
}

bool App::pos_field(const char* label, int* v, const char* axes, int lo, int hi, const char* tip) {
    ImGuiContext& g = *GImGui;
    const int n = (int)strlen(axes);
    const char* shown_end = ImGui::FindRenderedTextEnd(label);
    const std::string shown(label, shown_end);
    const bool probe = units_probe_ > 0 && units_probe_ < 100 && shown == units_probe_label_ && units_probe_rect_frame_ != frame_no;
    bool changed = false;
    ImGui::BeginGroup();
    ImGui::PushID(label);
    // its label and unit kept in sight in a narrow panel: the numbers give way (not under 36 px each)
    const std::string unit = shown + T(" (m)", " (м)");
    float w = ImGui::CalcItemWidth();
    if (label != shown_end) w = std::min(w, std::max(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit.c_str()).x - g.Style.ItemInnerSpacing.x, 36.0f * n));
    ImGui::PushMultiItemsWidths(n, w);
    for (int k = 0; k < n; k++) {
        ImGui::PushID(k);
        if (k) ImGui::SameLine(0, g.Style.ItemInnerSpacing.x);
        const char a = axes[k];
        if (axis_col(a)) ImGui::SetNextItemColorMarker(axis_col(a));
        const ImGuiID id = ImGui::GetID("##v");
        double m = pos_m(v[k], a);
        // the drag's own speed is 0: it only types (double click, Ctrl+click); the drag is below, by the view's step
        if (ImGui::DragScalar("##v", ImGuiDataType_Double, &m, 0.0f, nullptr, nullptr, "%g", ImGuiSliderFlags_NoRoundToFormat)) {
            const int t = pos_mm(m, a, lo, hi);
            if (t != v[k]) { v[k] = t; changed = true; }
        }
        if (ImGui::IsItemActivated()) { pos_drag_id_ = id; pos_drag_from_ = v[k]; }
        if (ImGui::IsItemActive() && pos_drag_id_ == id && !ImGui::TempInputIsActive(id) && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const int step = std::max(1, snap_move_);
            const int steps = (int)lroundf(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x / kPx);
            const int d0 = a == 'y' ? -pos_drag_from_ : pos_drag_from_;   // as shown: up positive
            const int d = steps ? (int)lroundf((float)(d0 + steps * step) / step) * step : d0;
            const int t = std::clamp(a == 'y' ? -d : d, lo, hi);
            if (t != v[k]) { v[k] = t; changed = true; }
        }
        if (probe && k < 4) {
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
            units_probe_rect_[k][0] = r0.x; units_probe_rect_[k][1] = r0.y; units_probe_rect_[k][2] = r1.x; units_probe_rect_[k][3] = r1.y;
        }
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
            const char* what = tip ? tip : a == 'x' ? "X" : a == 'z' ? "Z" : a == 'y' ? T("Height, up is plus", "Высота, вверх - плюс") : T("Size", "Размер");
            ImGui::SetTooltip("%s\n%s", what, strfmt(T("Drag: steps of %g m (the corner of the view). Double click: type", "Тянуть: шаг %g м (угол вида). Двойной щелчок: ввести"),
                                                     std::max(1, snap_move_) / 1000.0).c_str());
        }
        ImGui::PopID();
        ImGui::PopItemWidth();
    }
    ImGui::PopID();
    if (probe) { units_probe_rect_frame_ = frame_no; units_probe_n_ = std::min(n, 4); }
    if (label != shown_end) {
        ImGui::SameLine(0, g.Style.ItemInnerSpacing.x);
        ImGui::TextUnformatted(unit.c_str());
    }
    ImGui::EndGroup();
    return changed;
}

// ---------------------------------------------------------------- --units-probe
// In the editor of --item (script: the first door line's Arrival; coll: the first floor's Heights; trigs: zone 0's Corner 1;
// cams: the first fixed camera's Eye) the field is typed into by ImGui's own input (units_probe_feed, a Ctrl+click and the
// text): first what it shows (the stored numbers must stay), then new values; saved (file A, its hash). Then the editor's data
// as at the start, the same numbers set the way the old mm field set them (the integers straight into the record) and saved
// (file B): A and B must be the same bytes. And every stored position of that editor through the field's text and back.
void App::units_probe_feed() {
    if (units_probe_ == 98) { ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); return; }   // done: the mouse away, the shot clean
    if (units_probe_ != 2 && units_probe_ != 4) return;
    if (units_probe_k_ >= units_probe_n_ || units_probe_k_ >= (int)units_probe_type_.size()) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - units_probe_at_;
    const float* r = units_probe_rect_[units_probe_k_];
    if (f >= 1 && f <= 6) io.AddMousePosEvent((r[0] + r[2]) * 0.5f, (r[1] + r[3]) * 0.5f);
    if (f == 2) { io.AddKeyEvent(ImGuiMod_Ctrl, true); io.AddMouseButtonEvent(ImGuiMouseButton_Left, true); }
    if (f == 3) { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); io.AddKeyEvent(ImGuiMod_Ctrl, false); }
    if (f == 4) io.AddInputCharactersUTF8(units_probe_type_[units_probe_k_].c_str());
    if (f == 5) io.AddKeyEvent(ImGuiKey_Enter, true);
    if (f == 6) io.AddKeyEvent(ImGuiKey_Enter, false);
}

void App::units_probe_tick() {
    if (units_probe_ <= 0 || units_probe_ >= 100) return;
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    const Kind k = sel_.k;
    const bool door = k == K_SCRIPT, coll = k == K_COLL, trig = k == K_TRIGS, cam = k == K_CAMS;
    auto say = [&](const std::string& s) { units_probe_log_ += s; };
    auto finish = [&]() {
        write_text(u8path(shot_path + ".units.txt"), units_probe_log_);
        units_probe_ = 98;   // the mouse away (units_probe_feed), then the shot
        units_probe_at_ = frame_no;
    };
    if (units_probe_ == 98) {
        if (frame_no - units_probe_at_ >= 3) units_probe_ = 100;
        return;
    }
    if (!L || !L->c.is_room || !(door || coll || trig || cam)) {
        if (frame_no > shot_after) { say("not a room's Script, Collision, Footsteps or Cameras view\n"); finish(); }
        return;
    }
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    // the values of the field now (stored) and their axes
    static std::string key;     // the door line
    static int pk[3] = {-1, -1, -1};
    static int cam_first = -1;
    static Bytes orig;          // the editor's data at the start
    static std::vector<int> start;
    const char* axes = door || cam ? "xyz" : coll ? "yyyy" : "xz";
    auto values = [&]() {
        std::vector<int> v;
        if (door) {
            for (const ScriptAtom& a : E.scn_atoms)
                if (door_line(a) && scn_key(a) == key)
                    for (int i = 0; i < 3; i++) v.push_back(s16(&a.b[30 + i * 2]));
        } else if (coll) {
            Collision c;
            if (E.coll.size() >= 272 && parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), c) && pk[1] >= 0 && pk[2] < (int)c.floors[pk[1]].size())
                for (int i = 0; i < 4; i++) v.push_back(c.floors[pk[1]][pk[2]].h[i]);
        } else if (trig) {
            if (E.steps.size() >= 20) { v.push_back(s16(&E.steps[0])); v.push_back(s16(&E.steps[2])); }
        } else if (cam_first >= 0 && (size_t)cam_first * 68 + 68 <= E.cams.size()) {
            for (int i = 0; i < 3; i++) v.push_back(s16(&E.cams[(size_t)cam_first * 68 + 52 + i * 2]));
        }
        return v;
    };
    auto ints = [](const std::vector<int>& v) {
        std::string s;
        for (int x : v) s += strfmt(s.empty() ? "%d" : " %d", x);
        return s;
    };
    const int what = door ? 3 : cam ? 4 : coll ? 5 : 6;
    const fs::path file = room_mods_dir(*L->c.file) / (door ? "script.txt" : cam ? "cameras.json" : coll ? "collision.json" : "footsteps.json");
    if (units_probe_ == 1 && units_probe_at_ == 0) {
        if (frame_no < std::max(60, shot_after - 400)) return;
        units_probe_log_ = strfmt("%s %s: the position field (metres, up positive), typed by ImGui's input\n", L->c.file->stem.c_str(),
                                  door ? "Script (door arrival)" : cam ? "Cameras (eye)" : coll ? "Collision (floor heights)" : "Footsteps (zone corner 1)");
        // every stored position of this editor through the field's text and back (and through the old panels' "%.2f")
        std::vector<std::pair<int, char>> all;
        if (door && scenario_sync(*L)) {
            for (const ScriptAtom& a : E.scn_atoms)
                if (door_line(a)) for (int i = 0; i < 3; i++) all.push_back({s16(&a.b[30 + i * 2]), "xyz"[i]});
        } else if (coll || trig) {
            Collision c;
            if (E.coll.size() >= 272 && parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), c))
                for (int r = 0; r < 17; r++) {
                    for (const FloorRec& fr : c.floors[r]) {
                        all.push_back({fr.x, 'x'}); all.push_back({fr.z, 'z'}); all.push_back({fr.sx, 's'}); all.push_back({fr.sz, 's'});
                        for (int i = 0; i < 4; i++) all.push_back({fr.h[i], 'y'});
                    }
                    for (const WallRec& w : c.walls[r]) { all.push_back({w.x, 'x'}); all.push_back({w.z, 'z'}); all.push_back({w.sx, 's'}); all.push_back({w.sz, 's'}); }
                }
            for (size_t i = 0; i + 20 <= E.steps.size(); i += 20)
                for (int c4 = 0; c4 < 4; c4++) { all.push_back({s16(&E.steps[i + c4 * 4]), 'x'}); all.push_back({s16(&E.steps[i + c4 * 4 + 2]), 'z'}); }
        } else if (cam) {
            for (size_t i = 0; i + 68 <= E.cams.size(); i += 68)
                for (int o : {44, 52}) for (int c3 = 0; c3 < 3; c3++) all.push_back({s16(&E.cams[i + o + c3 * 2]), "xyz"[c3]});
        }
        int bad = 0, old_bad = 0;
        for (auto& p : all) {
            double m = 0;
            sscanf(pos_num(p.first, p.second).c_str(), "%lf", &m);   // as ImGui reads a typed double
            if (pos_mm(m, p.second, -65536, 65536) != p.first) bad++;
            double o = 0;
            sscanf(strfmt("%.2f", pos_m(p.first, p.second)).c_str(), "%lf", &o);
            if (pos_mm(o, p.second, -65536, 65536) != p.first) old_bad++;
        }
        say(strfmt("round trip of every stored value: %d values, %d not the same after shown and typed back (with %%.2f: %d)\n", (int)all.size(), bad, old_bad));
        // the record to type into, picked as a click would
        if (door) {
            for (const ScriptAtom& a : E.scn_atoms)
                if (key.empty() && door_line(a)) key = scn_key(a);
            if (key.empty()) { say("no door line\n"); finish(); return; }
            scn_show_line(*L, key);
            orig.assign(E.script.begin(), E.script.end());
        } else if (coll) {
            Collision c;
            if (E.coll.size() >= 272 && parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), c))
                for (int r = 0; r < 17 && pk[0] < 0; r++)
                    if (!c.floors[r].empty()) { pk[0] = 0; pk[1] = r; pk[2] = 0; }
            if (pk[0] < 0) { say("no floor\n"); finish(); return; }
            memcpy(coll_pick_, pk, sizeof pk);
            coll_pick_f_ = L->c.file;
            orig = E.coll;
        } else if (trig) {
            if (E.steps.size() < 20) { say("no zone\n"); finish(); return; }
            pk[0] = 2; pk[1] = 0; pk[2] = 0;
            memcpy(coll_pick_, pk, sizeof pk);
            coll_pick_f_ = L->c.file;
            orig = E.steps;
        } else {
            for (size_t i = 0; i + 68 <= E.cams.size() && cam_first < 0; i += 68) {
                const uint8_t* p = &E.cams[i];
                if (p[0] == 1 && memcmp(p + 44, p + 52, 6) != 0) cam_first = (int)(i / 68);
            }
            if (cam_first < 0) { say("no fixed camera\n"); finish(); return; }
            cams_sel_ = cam_first;
            orig = E.cams;
        }
        units_probe_label_ = door ? T("Arrival", "Прибытие") : cam ? T("Eye", "Глаз") : coll ? T("Heights", "Высоты") : T("Corner 1", "Угол 1");
        units_probe_at_ = frame_no;
        return;
    }
    if (units_probe_ == 1) {   // the field drawn: what it shows, typed back first
        if (units_probe_rect_frame_ < frame_no - 2) {
            if (frame_no - units_probe_at_ > 90) { say("the field \"" + units_probe_label_ + "\" was not drawn\n"); finish(); }
            return;
        }
        start = values();
        units_probe_type_.clear();
        for (int i = 0; i < (int)start.size() && i < units_probe_n_; i++) units_probe_type_.push_back(pos_num(start[i], axes[i]));
        std::string shown;
        for (auto& s : units_probe_type_) shown += " \"" + s + "\"";
        say(strfmt("field \"%s\": stored %s; shown%s (m)\n", units_probe_label_.c_str(), ints(start).c_str(), shown.c_str()));
        units_probe_ = 2;
        units_probe_k_ = 0;
        units_probe_at_ = frame_no;
        return;
    }
    if (units_probe_ == 2 || units_probe_ == 4) {   // a value typed (units_probe_feed): its stored number after
        if (frame_no - units_probe_at_ < 9) return;
        const std::vector<int> now = values();
        const int i = units_probe_k_;
        say(strfmt("  typed \"%s\" into value %d -> stored %s\n", units_probe_type_[i].c_str(), i + 1, ints(now).c_str()));
        units_probe_at_ = frame_no;
        if (++units_probe_k_ < units_probe_n_ && units_probe_k_ < (int)units_probe_type_.size()) return;
        units_probe_k_ = 0;
        if (units_probe_ == 2) {
            say(strfmt("typed back what it showed: stored %s, the same as before: %s\n", ints(now).c_str(), now == start ? "yes" : "NO"));
            // new values: each 0.123 m more as shown (up: higher)
            units_probe_type_.clear();
            for (int j = 0; j < (int)start.size() && j < units_probe_n_; j++) units_probe_type_.push_back(strfmt("%g", pos_m(start[j], axes[j]) + 0.123));
            units_probe_ = 4;
        } else units_probe_ = 5;
        return;
    }
    if (units_probe_ == 5) {   // saved (A); the start again, the same integers the old way, saved (B)
        if (frame_no - units_probe_at_ < 6) return;
        const std::vector<int> got = values();
        std::vector<int> want;
        for (int j = 0; j < (int)units_probe_type_.size(); j++) want.push_back(pos_mm(atof(units_probe_type_[j].c_str()), axes[j], -32768, 32767));
        say(strfmt("new values: stored %s, expected from the text %s: %s\n", ints(got).c_str(), ints(want).c_str(), got == want ? "same" : "DIFFERENT"));
        Bytes a, b;
        const bool sa = save_edit(*L, what, false) && read_file(file, a);
        write_text(u8path(shot_path + ".units_A" + file.extension().u8string()), std::string(a.begin(), a.end()));
        // the start again (the data as before the typing), then the integers straight into the record, as the mm field did
        bool set_ok = false;
        if (door) {
            E.script.assign(orig.begin(), orig.end());   // scenario_sync reads it again
            std::string why;
            int at[4] = {want[0], want[1], want[2], 0};
            if (scenario_sync(*L))
                for (const ScriptAtom& x : E.scn_atoms)
                    if (door_line(x) && scn_key(x) == key) { at[3] = le16(&x.b[36]) & 4095; set_ok = door_set(L->c.file, key, le16(&x.b[28]), at, why); break; }
            if (!set_ok) say("old way: " + why + "\n");
        } else if (coll) {
            Collision c;
            if (parse_collision(orig, 0, 0, (uint32_t)orig.size(), c)) {
                for (int j = 0; j < 4; j++) c.floors[pk[1]][pk[2]].h[j] = (int16_t)std::clamp(want[j], -32768, 32767);
                E.coll = build_collision(c);
                set_ok = true;
            }
        } else if (trig) {
            E.steps = orig;
            put16(&E.steps[0], (uint16_t)(int16_t)want[0]);
            put16(&E.steps[2], (uint16_t)(int16_t)want[1]);
            set_ok = true;
        } else {
            E.cams = orig;
            for (size_t i = 0; i + 68 <= E.cams.size(); i += 68)
                if (E.cams[i] == 1 && memcmp(&E.cams[i + 44], &orig[(size_t)cam_first * 68 + 44], 14) == 0 && E.cams[i + 2] == orig[(size_t)cam_first * 68 + 2])
                    for (int j = 0; j < 3; j++) put16(&E.cams[i + 52 + j * 2], (uint16_t)(int16_t)want[j]);   // every record of that view (set3)
            set_ok = true;
        }
        const bool sb = set_ok && save_edit(*L, what, false) && read_file(file, b);
        write_text(u8path(shot_path + ".units_B" + file.extension().u8string()), std::string(b.begin(), b.end()));
        say(strfmt("file %s: typed in the field (A) %s, %d bytes, hash %016llx; the integers set straight (B) %s, %d bytes, hash %016llx; A and B the same: %s\n",
                   file.filename().u8string().c_str(), sa ? "saved" : "NOT saved", (int)a.size(), (unsigned long long)fnv64(a), sb ? "saved" : "NOT saved",
                   (int)b.size(), (unsigned long long)fnv64(b), sa && sb && a == b ? "yes" : "NO"));
        finish();
    }
}

}  // namespace dc
