// Undo / redo of a room's edits, and nothing unsaved lost (01.11.2026, player: "the most user-friendly making of any mod, of
// every part of the game; in the 3D view move, create, add whatever you want"). Every frame the picked room's edits are held
// against the state recorded last; a change that has settled (no mouse button held, no field typed in, no handle dragged)
// is one step - changes of the same thing closer than 0.4 s are one step too (Q/E presses, the wheel). Undo / Redo bring a
// whole state back (texts, enemies, items, script, pieces). The header's Save (N) counts what differs from the work folder.
// 01.11.2026 (player: "Ctrl+Z undoes every action in turn, Ctrl+Shift+Z brings them back"): one history over the rooms and All
// texts - Undo takes the newest step wherever it was made (its room and editor shown), Redo the oldest undone.
// Quitting, another disc image, Convert all, Test in game, the cache of rooms and another package never drop a change that
// is not saved.
#include <imgui.h>

#include "pieces.h"
#include "placement.h"
#include "editmesh.h"   // 10.12.2026 (S118): em_canon
#include "ui.h"
#include "ui_names.h"

namespace dc {

json enemies_panel(const RoomEdit& E) {
    if (E.scn_mirror.empty()) return E.enemies;
    json out = E.enemies;
    for (json& e : out) {
        if (!e.count("offset") || !e["offset"].is_number()) continue;
        auto it = E.scn_mirror.find(e["offset"].get<int64_t>());
        if (it != E.scn_mirror.end())
            for (auto& kv : it->second.items()) e[kv.key()] = kv.value();
    }
    return out;
}

namespace {

// the state of the edits now; what has not changed since `like` shares its texts and script
EditSnap snap_of(const RoomEdit& E, const EditSnap* like) {
    EditSnap s;
    s.texts = like && like->texts && *like->texts == E.texts ? like->texts : std::make_shared<const std::vector<std::string>>(E.texts);
    s.script = like && like->script && *like->script == E.script ? like->script : std::make_shared<const std::string>(E.script);
    s.enemies = enemies_panel(E);
    s.items = E.items;
    s.pieces = E.pieces;
    s.cams = E.cams;
    s.coll = E.coll;   // 01.11.2026 (4.2.13)
    s.steps = E.steps;
    s.disp = E.disp;   // 06.11.2026 (ui_rooms.cpp)
    // 08.11.2026 (S22g): the camera collision, shared with `like` while it stays the same (a big mesh is not copied each step)
    s.ccam = like && like->ccam && *like->ccam == E.ccam ? like->ccam : std::make_shared<const CamMesh>(E.ccam);
    s.lights = E.lights;   // 09.11.2026 (S32)
    s.look = E.look;       // 12.11.2026 (S38h)
    s.polys = E.polys;     // 10.11.2026 (S37)
    return s;
}

bool same_as(const RoomEdit& E, const EditSnap& s) {
    if (!s.texts || !s.script || E.script != *s.script || E.texts != *s.texts || E.items != s.items || E.pieces != s.pieces || E.cams != s.cams ||
        E.coll != s.coll || E.steps != s.steps || E.disp != s.disp || !s.ccam || E.ccam != *s.ccam || E.lights != s.lights ||
        E.look != s.look || E.polys != s.polys)
        return false;
    return E.scn_mirror.empty() ? E.enemies == s.enemies : enemies_panel(E) == s.enemies;
}

// a part counted by the header's Save (N): it differs from what the work folder holds
void dirty_from_saved(RoomEdit& E) {
    const EditSnap& s = E.saved;
    E.dirty_texts = !s.texts || E.texts != *s.texts;
    E.dirty_enemies = enemies_panel(E) != s.enemies;
    E.dirty_items = E.items != s.items;
    E.dirty_script = !s.script || E.script != *s.script;
    E.dirty_pieces = E.pieces != s.pieces;
    E.dirty_cams = E.cams != s.cams;
    E.dirty_coll = E.coll != s.coll;   // 01.11.2026 (4.2.13)
    E.dirty_steps = E.steps != s.steps;
    E.dirty_ccam = !s.ccam || E.ccam != *s.ccam;   // 08.11.2026 (S22g)
    E.dirty_lights = E.lights != s.lights || E.look != s.look;   // 09.11.2026 (S32); (S38h) the room's look with them
    E.dirty_polys = E.polys != s.polys;            // 10.11.2026 (S37)
}

// what changed in a list of enemies or items, in words ("" - nothing); 01.11.2026 (review: the list said "Rick", the history
// "Human #0"): ta, tb - the titles of a and b as the list shows them (App::entry_titles)
// 02.11.2026 (b2 fixes, finding 17): in Russian a noun and a colon ("Сдвиг: Человек #1"), not a verb before a name it cannot
// decline ("сдвинуть Человек #1")
std::string list_change(const json& a, const json& b, const std::vector<std::string>& ta, const std::vector<std::string>& tb, bool items) {
    if (!a.is_array() || !b.is_array()) return a == b ? std::string() : std::string(items ? T("Items", "Предметы") : T("Actors", "Враги"));
    if (b.size() > a.size()) return T("Add ", "Добавление: ") + tb.back();
    if (b.size() < a.size()) {
        size_t i = 0;
        while (i < b.size() && a[i] == b[i]) i++;
        return T("Delete ", "Удаление: ") + ta[i];
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i] == b[i]) continue;
        const std::string& who = tb[i];
        if (a[i].value("removed", false) != b[i].value("removed", false))
            return (b[i].value("removed", false) ? T("Remove ", "Удаление из игры: ") : T("Restore ", "Возврат: ")) + who;
        bool place = true, turn = true;
        auto key = [&](const std::string& k) {
            place = place && (k == "x" || k == "y" || k == "z" || k == "zone" || k == "floor");
            turn = turn && (k == "rotation" || k == "rx" || k == "ry" || k == "rz");
        };
        if (a[i].is_object() && b[i].is_object()) {
            for (auto& kv : a[i].items()) if (!b[i].count(kv.key()) || b[i][kv.key()] != kv.value()) key(kv.key());
            for (auto& kv : b[i].items()) if (!a[i].count(kv.key())) key(kv.key());
        } else place = turn = false;
        return (place ? T("Move ", "Сдвиг: ") : turn ? T("Turn ", "Поворот: ") : T("Change ", "Правка: ")) + who;
    }
    return std::string();
}

// 02.11.2026 (b2 fixes, finding 17): a row of the History window starts with a capital (the older names of steps are lower case
// in Russian): the first letter, Latin or Cyrillic (UTF-8)
std::string cap_first(std::string s) {
    if (s.empty()) return s;
    const unsigned char c0 = (unsigned char)s[0];
    if (c0 >= 'a' && c0 <= 'z') s[0] = (char)(c0 - 32);
    else if (s.size() >= 2 && c0 == 0xD0 && (unsigned char)s[1] >= 0xB0 && (unsigned char)s[1] <= 0xBF) s[1] = (char)((unsigned char)s[1] - 0x20);   // а..п
    else if (s.size() >= 2 && c0 == 0xD1 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[1] <= 0x8F) { s[0] = (char)0xD0; s[1] = (char)((unsigned char)s[1] + 0x20); }   // р..я
    else if (s.size() >= 2 && c0 == 0xD1 && (unsigned char)s[1] == 0x91) { s[0] = (char)0xD0; s[1] = (char)0x81; }   // ё
    return s;
}

}  // namespace

std::string App::change_name(Loaded& L, const EditSnap& a, const EditSnap& b) {
    std::string n;
    if (a.enemies != b.enemies &&
        !(n = list_change(a.enemies, b.enemies, entry_titles(L, a.enemies, 0), entry_titles(L, b.enemies, 0), false)).empty()) return n;
    if (a.items != b.items && !(n = list_change(a.items, b.items, entry_titles(L, a.items, 1), entry_titles(L, b.items, 1), true)).empty())
        return n;
    if (a.pieces != b.pieces && a.pieces.is_array() && b.pieces.is_array() && a.pieces.size() == b.pieces.size()) {
        const std::vector<std::string> tp = entry_titles(L, b.pieces, 2);   // a piece by its lead's title, as the list
        for (size_t i = 0; i < a.pieces.size(); i++) {
            const json &p = a.pieces[i], &q = b.pieces[i];
            if (p == q) continue;
            const bool moved = p.value("x", 0) != q.value("x", 0) || p.value("y", 0) != q.value("y", 0) || p.value("z", 0) != q.value("z", 0);
            const int lead = q.value("lead", (int)i);
            const std::string who = lead >= 0 && lead < (int)tp.size() && !tp[lead].empty() ? tp[lead] : strfmt(T("Group %d", "Группа %d"), q.value("gi", -1));
            return (moved ? T("Move ", "Сдвиг: ") : T("Turn ", "Поворот: ")) + who;
        }
    }
    // 01.11.2026 (4.2.12): a camera of the Cameras view - its eye, its target (the first record that changed)
    if (a.cams != b.cams && a.cams.size() == b.cams.size()) {
        auto differ = [&](size_t at, size_t n) {
            for (size_t k = at; k < at + n; k++)
                if (a.cams[k] != b.cams[k]) return true;
            return false;
        };
        for (size_t i = 0; i + 68 <= a.cams.size(); i += 68) {
            if (!differ(i, 68)) continue;
            const bool eye = differ(i + 52, 6), tgt = differ(i + 44, 6);
            // 02.11.2026 (b2b fixes): nouns in Russian, as the other steps
            return strfmt(eye == tgt ? T("Change camera %d", "Правка: Камера %d")
                          : eye      ? T("Move the eye of camera %d", "Сдвиг глаза: Камера %d")
                                     : T("Move the target of camera %d", "Сдвиг цели: Камера %d"),
                          b.cams[i + 2]);
        }
    }
    // 01.11.2026 (4.2.13): a floor, a wall or a footstep zone (ui_coll.cpp)
    if (a.coll != b.coll && !(n = coll_change_name(a.coll, b.coll)).empty()) return n;
    if (a.steps != b.steps && !(n = steps_change_name(a.steps, b.steps)).empty()) return n;
    if (a.ccam && b.ccam && *a.ccam != *b.ccam) return T("Camera collision", "Коллизия камеры");   // 08.11.2026 (S22g)
    if (a.lights != b.lights && !(n = lights_change_name(a.lights, b.lights)).empty()) return n;   // 09.11.2026 (S32)
    if (a.look != b.look) return "Room look";   // 12.11.2026 (S38h)
    if (a.polys != b.polys) return "Polygon texture";   // 10.11.2026 (S37)
    if (a.texts && b.texts && *a.texts != *b.texts) {
        int changed = 0, first = -1;
        for (size_t i = 0; i < a.texts->size() && i < b.texts->size(); i++)
            if ((*a.texts)[i] != (*b.texts)[i]) { changed++; if (first < 0) first = (int)i; }
        return changed == 1 ? strfmt(T("Text %d", "текст %d"), first) : strfmt(T("%d texts", "тексты: %d"), std::max(1, changed));
    }
    if (a.script && b.script && *a.script != *b.script) return T("Script", "скрипт");
    return T("Change", "правка");
}

// the room's settled change becomes a step numbered serial (the state before it goes onto the undo list); the same thing changed
// again closer than 0.4 s after the newest step of the history (newest) is that step - false then
static bool record_step(RoomEdit& E, std::string name, uint64_t newest, uint64_t serial) {
    EditSnap now = snap_of(E, &E.hist_now);
    const double t = ImGui::GetTime();
    const bool same_thing = E.hist_t >= 0 && t - E.hist_t < 0.4 && !E.undo.empty() && E.undo.back().what == name && E.undo.back().serial == newest;
    if (!same_thing) {
        E.hist_now.what = std::move(name);
        E.hist_now.serial = serial;
        E.hist_now.k = E.hist_k;
        E.undo.push_back(std::move(E.hist_now));
        if (E.undo.size() > 200) E.undo.erase(E.undo.begin());
    }
    E.hist_now = std::move(now);
    E.redo.clear();
    E.hist_t = t;
    dirty_from_saved(E);
    return !same_thing;
}

void App::hist_record(Loaded& L, std::string name) {
    if (record_step(L.ed, std::move(name), hist_serial_, hist_serial_ + 1)) hist_serial_++;
    hist_drop_redo();
}

bool App::room_flush(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!E.loaded || !E.hist_on) return false;
    if (E.pieces_src != E.script) { E.pieces = room_pieces(L.c, E.script); E.pieces_src = E.script; }   // the pieces of a new script
    // 02.11.2026 (4.2 rest, b2b fixes): settled as it was (a drag back to its start) - a name given for it goes, not to the next change
    if (same_as(E, E.hist_now)) { E.hist_next.clear(); return false; }
    std::string name = !E.hist_next.empty() ? E.hist_next : change_name(L, E.hist_now, snap_of(E, &E.hist_now));
    E.hist_next.clear();
    hist_record(L, std::move(name));
    return true;
}

void App::hist_drop_redo() {
    for (auto& kv : cache_) kv.second->ed.redo.clear();
    tx_redo_.clear();
    tab_redo_.clear();   // 02.11.2026 (4.2.18): the program's tables
}

void App::hist_flush() {
    for (const DiscFile* f : {sel_.f, hist_last_ != sel_.f ? hist_last_ : nullptr}) {
        auto it = f ? cache_.find(f) : cache_.end();
        if (it != cache_.end()) room_flush(*it->second);
    }
    texts_history(true);
    tables_history(true);   // 02.11.2026 (4.2.18)
}

bool App::hist_top(bool redo, Loaded*& room, bool& texts, std::string* what, uint64_t* serial) {
    room = nullptr;
    texts = false;
    uint64_t best = 0;
    for (auto& kv : cache_) {
        const RoomEdit& E = kv.second->ed;
        const std::vector<EditSnap>& st = redo ? E.redo : E.undo;
        if (!E.hist_on || st.empty()) continue;
        const uint64_t s = st.back().serial;
        if (!room || (redo ? s < best : s > best)) { best = s; room = kv.second.get(); }
    }
    const std::vector<TextStep>& ts = redo ? tx_redo_ : tx_undo_;
    if (!ts.empty() && (!room || (redo ? ts.back().serial < best : ts.back().serial > best))) { room = nullptr; texts = true; best = ts.back().serial; }
    // 02.11.2026 (4.2.18): a step of the program's tables (room null, texts false)
    const std::vector<TabStep>& tb = redo ? tab_redo_ : tab_undo_;
    const bool tab = !tb.empty() && ((!room && !texts) || (redo ? tb.back().serial < best : tb.back().serial > best));
    if (tab) { room = nullptr; texts = false; best = tb.back().serial; }
    if (serial) *serial = best;
    if (what && tab) *what = tb.back().what;
    else if (what && texts) *what = ts.back().what + "  (All texts)";
    else if (what && room) {
        *what = (redo ? room->ed.redo : room->ed.undo).back().what;
        if (room->c.file != sel_.f) *what += "  (" + room->c.file->stem + ")";
    }
    return room || texts || tab;
}

void App::hist_show(Loaded& L, Kind k) {
    // 08.11.2026 (S21): Display, Doors and Zones - their own page (Undo of their step showed Actors)
    if (k != K_TEXTS && k != K_SCRIPT && k != K_ENEMIES && k != K_ITEMS && k != K_PIECES && k != K_CAMS && k != K_COLL && k != K_TRIGS &&
        k != K_DISPLAY && k != K_DOORS && k != K_ZONES && k != K_CCOLL && k != K_LIGHTS)
        k = K_ENEMIES;
    if (sel_.f == L.c.file && sel_.k == k) return;
    auto view3d = [](Kind x) {
        return x == K_SCRIPT || x == K_ENEMIES || x == K_ITEMS || x == K_PIECES || x == K_CAMS || x == K_COLL || x == K_TRIGS || x == K_DOORS || x == K_ZONES ||
               x == K_CCOLL || x == K_LIGHTS;
    };
    keep_view_next_ = sel_.f == L.c.file && view3d(sel_.k) && view3d(k);
    select(Sel{L.c.file, k, -1, -1});
    open_req_ = L.c.file;
    hist_last_ = L.c.file;   // what it had not recorded is a step already (hist_flush)
}

void App::hist_undo() {
    hist_flush();
    Loaded* L = nullptr;
    bool texts = false;
    if (!hist_top(false, L, texts)) return;
    if (texts) { texts_step(true); return; }
    if (!L) { tables_step(true); return; }   // 02.11.2026 (4.2.18)
    hist_show(*L, L->ed.undo.back().k);
    edit_undo(*L);
}

void App::hist_redo() {
    hist_flush();   // a change not recorded yet is a new step: nothing to redo then
    Loaded* L = nullptr;
    bool texts = false;
    if (!hist_top(true, L, texts)) return;
    if (texts) { texts_step(false); return; }
    if (!L) { tables_step(false); return; }   // 02.11.2026 (4.2.18)
    hist_show(*L, L->ed.redo.back().k);
    edit_redo(*L);
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.19): every step of the one history (the rooms in memory and All texts) by its number
std::vector<App::HistRow> App::hist_rows() {
    std::vector<HistRow> v;
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        if (!L.ed.hist_on || !L.c.file) continue;
        for (int pass = 0; pass < 2; pass++)
            for (const EditSnap& s : pass ? L.ed.redo : L.ed.undo) {
                HistRow r;
                r.serial = s.serial;
                r.what = s.what;
                r.room = L.c.file->stem;
                r.done = pass == 0;
                r.L = &L;
                r.k = s.k;
                v.push_back(std::move(r));
            }
    }
    for (int pass = 0; pass < 2; pass++)
        for (const TextStep& s : pass ? tx_redo_ : tx_undo_) {
            HistRow r;
            r.serial = s.serial;
            r.what = s.what;
            r.done = pass == 0;
            r.k = K_TEXTS;
            v.push_back(std::move(r));
        }
    for (int pass = 0; pass < 2; pass++)   // 02.11.2026 (4.2.18): the program's tables
        for (const TabStep& s : pass ? tab_redo_ : tab_undo_) {
            HistRow r;
            r.serial = s.serial;
            r.what = s.what;
            r.room = tab_title(s.tab);
            r.tab = s.tab;
            r.row = s.rows.empty() ? -1 : s.rows[0];   // 02.11.2026 (4.2.18 rest): the row a click on it shows
            r.done = pass == 0;
            auto it = tabs_.find(s.tab);
            r.k = it != tabs_.end() ? it->second.k : K_FILE;
            v.push_back(std::move(r));
        }
    std::sort(v.begin(), v.end(), [](const HistRow& a, const HistRow& b) { return a.serial < b.serial; });
    return v;
}

// 02.11.2026 (4.2.19): Undo or Redo step by step (as Ctrl+Z) until the step numbered serial is the newest one done (0: before
// the first step); then that step's room and editor in sight
void App::hist_jump(uint64_t serial) {
    hist_flush();
    HistRow to;
    bool texts = false, found = !serial;
    for (const HistRow& r : hist_rows())
        if (serial && r.serial == serial) { to = r; texts = !r.L && r.tab.empty(); found = true; }
    // 02.11.2026 (b2 fixes, finding 2): a change not recorded yet became a step just now (a field still typed in, the mouse
    // held) and dropped the undone steps, the clicked one among them: that new step stays the current one, never undone here
    if (!found) {
        hist_win_note_ = T("A new edit dropped the undone steps", "Новая правка сбросила отменённые шаги");
        hist_win_note_at_ = hist_serial_;
        return;
    }
    hist_win_note_.clear();
    for (int guard = 0; guard < 1000; guard++) {
        Loaded* L = nullptr;
        bool tx = false;
        uint64_t at = 0;   // 02.11.2026 (4.2.18): the step's number from hist_top (a table's step has neither a room nor texts)
        if (hist_top(false, L, tx, nullptr, &at) && at > serial) {
            hist_undo();
            continue;
        }
        if (hist_top(true, L, tx, nullptr, &at) && at <= serial) {
            hist_redo();
            continue;
        }
        break;
    }
    if (to.L) hist_show(*to.L, to.k);
    else if (!to.tab.empty()) tables_show(to.tab, to.row);   // 02.11.2026 (4.2.18; rest, b2b_tables: at the step's row, marked)
    else if (texts && (sel_.f || sel_folder_ != kPageTexts)) pick_folder(kPageTexts);
}

// 02.11.2026 (4.2.19): Edit > History... (Ctrl+H) - the steps oldest at the top, the current one marked, the undone ones dim; a
// click undoes or redoes up to that step
void App::win_history() {
    if (!show_history_ || !disc_.is_open()) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 330, vp->WorkPos.y + std::max(70.0f, vp->WorkSize.y - 430)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(310, 380), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("History###history", "История###history"), &show_history_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    const std::vector<HistRow> rows = hist_rows();
    uint64_t cur = 0;
    for (const HistRow& r : rows)
        if (r.done) cur = std::max(cur, r.serial);
    uint64_t go = ~0ull;
    if (ImGui::Selectable(T("(start)###hst0", "(начало)###hst0"), cur == 0)) go = 0;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Before the first step: a click undoes them all", "До первого шага: щелчок отменяет все"));
    if (cur == 0 && hist_win_cur_ != cur) ImGui::SetScrollHereY(0.5f);
    std::string last_where;
    for (const HistRow& r : rows) {
        // 02.11.2026 (b2 fixes, finding 17): each row says where (the room, the table or All texts) dim on the right; a thin line
        // where that changes
        const std::string where_short = r.L || !r.tab.empty() ? r.room : std::string(T("All texts", "Все тексты"));
        if (!last_where.empty() && where_short != last_where) ImGui::Separator();
        last_where = where_short;
        const float x0 = ImGui::GetCursorPosX(), av = ImGui::GetContentRegionAvail().x;
        if (!r.done) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(strfmt("%s###hst%llu", cap_first(r.what).c_str(), (unsigned long long)r.serial).c_str(), r.serial == cur)) go = r.serial;
        if (!r.done) ImGui::PopStyleColor();
        const bool row_hov = ImGui::IsItemHovered();
        const ImVec2 rmin = ImGui::GetItemRectMin(), rmax = ImGui::GetItemRectMax();
        // 02.11.2026 (4.2.18 rest, b2b_tables): a step's text too long for both keeps the row to itself (the tooltip says where)
        const float ww = ImGui::CalcTextSize(where_short.c_str()).x;
        if (ImGui::CalcTextSize(cap_first(r.what).c_str()).x + ww + ImGui::GetStyle().ItemSpacing.x * 2 <= av) {
            ImGui::SameLine(x0 + av - ww);
            ImGui::TextDisabled("%s", where_short.c_str());
        }
        if (row_hov) {
            std::string where = T("All texts", "Все тексты");
            if (r.L) {
                const char* ed = r.k == K_TEXTS ? T("Texts", "Тексты") : r.k == K_SCRIPT ? T("Script", "Скрипт") : r.k == K_ITEMS ? T("Items", "Предметы")
                               : r.k == K_PIECES ? T("Placed pieces", "Поставленные куски") : r.k == K_CAMS ? T("Cameras", "Камеры")
                               : r.k == K_COLL ? T("Collision", "Коллизия") : r.k == K_TRIGS ? T("Footsteps", "Звук шагов")
                               : r.k == K_DOORS ? "Doors" : r.k == K_ZONES ? "Zones" : r.k == K_DISPLAY ? "Edit Mesh"
                               : r.k == K_CCOLL ? "Camera collision" : r.k == K_LIGHTS ? "Light sources" : T("Actors", "Враги");   // (S21), (S22g), (S32)
                const std::string hint = file_hint(*r.L->c.file);
                where = r.room + (hint.empty() ? "" : " (" + hint + ")") + ", " + ed;
            } else if (!r.tab.empty()) {   // 02.11.2026 (4.2.18): a table of the program
                auto it = tabs_.find(r.tab);
                where = r.room + (it != tabs_.end() ? " (" + it->second.file + ")" : std::string());
            }
            ImGui::SetTooltip("%s", where.c_str());
        }
        if (r.serial == cur && hist_win_cur_ != cur) ImGui::SetScrollHereY(0.5f);
        // checks (--history-probe): where the row of the probe's step 2 is on the screen (the left of the row: its text)
        if (history_probe_step_ == 5 && history_probe_serials_.size() >= 2 && r.serial == history_probe_serials_[1] && history_probe_xy_[0] < 0) {
            history_probe_xy_[0] = rmin.x + std::min(60.0f, (rmax.x - rmin.x) / 3);
            history_probe_xy_[1] = (rmin.y + rmax.y) / 2;
            history_probe_at_ = frame_no;
        }
    }
    if (rows.empty()) ImGui::TextDisabled("%s", T("No steps yet", "Шагов пока нет"));
    if (!hist_win_note_.empty() && hist_win_note_at_ == hist_serial_) {   // 02.11.2026 (b2 fixes): why the click did not go there
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", hist_win_note_.c_str());
    }
    hist_win_cur_ = cur;
    ImGui::End();
    if (go != ~0ull && go != cur) hist_jump(go);
}

// 02.11.2026 (4.2.19): --history-probe ROOM - two steps in the room picked (--select; its first enemy moved, then turned), two in
// ROOM, the History window open, a click on step 2 (probe_feed): <shot>.history.txt - the steps, the current one, the room and
// the editor shown
void App::history_probe_tick() {
    if (history_probe_room_.empty() || history_probe_step_ >= 100 || !disc_.is_open()) return;
    static std::string log;
    auto say = [&](const std::string& t) {
        log += t;
        write_text(u8path(shot_path + ".history.txt"), log);
    };
    const int s = history_probe_step_, f = frame_no - history_probe_at_;
    auto next = [&](int to) { history_probe_step_ = to; history_probe_at_ = frame_no; };
    if (frame_no > 3000) { say(strfmt("FAIL: timed out at step %d\n", s)); next(100); return; }
    auto shown = [&]() -> Loaded* {
        auto it = sel_.f ? cache_.find(sel_.f) : cache_.end();
        return it != cache_.end() && it->second->ed.loaded && it->second->ed.hist_on ? it->second.get() : nullptr;
    };
    // a step of the room shown: its first enemy with a place moved 500 mm along X (turn: a quarter turn), recorded at once
    auto step = [&](bool turn) {
        Loaded* L = shown();
        if (!L) return false;
        for (json& e : L->ed.enemies) {
            if (!e.is_object() || e.value("removed", false) || !e.count("x") || !e["x"].is_number()) continue;
            if (turn) e["rotation"] = (e.value("rotation", 0) + 1024) & 4095;
            else e["x"] = e["x"].get<int>() + 500;
            room_flush(*L);
            edit_view_refresh(*L);
            history_probe_serials_.push_back(hist_serial_);
            say(strfmt("step %d (serial %llu): %s, %s\n", (int)history_probe_serials_.size(), (unsigned long long)hist_serial_,
                       L->c.file->stem.c_str(), L->ed.undo.empty() ? "?" : L->ed.undo.back().what.c_str()));
            return true;
        }
        say(strfmt("FAIL: no enemy with a place in %s\n", L->c.file->stem.c_str()));
        next(100);
        return false;
    };
    if (s == 0 && frame_no >= 40 && shown() && sel_.k == K_ENEMIES) { if (step(false)) next(1); }
    else if (s == 1 && f >= 10) { if (step(true)) next(2); }
    else if (s == 2 && f >= 10) {
        const std::string& n = history_probe_room_;
        const DiscFile* to = disc_.find(n.find('.') == std::string::npos ? n + ".DAT" : n);
        if (!to) for (auto& x : disc_.files) if (x.stem == upper(n)) to = &x;
        Loaded* L = to ? load(to) : nullptr;
        if (!L || !L->c.is_room) { say("FAIL: no room " + n + "\n"); next(100); return; }
        select(Sel{to, K_ENEMIES, -1, -1});
        next(3);
    } else if (s == 3 && f >= 20 && shown()) { if (step(false)) next(4); }
    else if (s == 4 && f >= 10) {
        if (!step(true)) return;
        show_history_ = true;
        history_probe_xy_[0] = history_probe_xy_[1] = -1;
        next(5);
    } else if (s == 5 && f >= 200) {   // the click did not come (the row was not seen): the same jump straight
        say("the row of step 2 was not clicked: jumped without the mouse\n");
        hist_jump(history_probe_serials_.size() >= 2 ? history_probe_serials_[1] : 0);
        next(6);
    } else if (s == 6 && f >= 10) {
        uint64_t cur = 0;
        std::string t = "the window's rows (oldest at the top):\n";
        int k = 0, at = 0;
        for (const HistRow& r : hist_rows()) {
            k++;
            t += strfmt("  %d. %s  [%s]  %s\n", k, r.what.c_str(), r.L || !r.tab.empty() ? r.room.c_str() : "All texts", r.done ? "done" : "undone");
            if (r.done && r.serial >= cur) { cur = r.serial; at = k; }
        }
        const uint64_t want = history_probe_serials_.size() >= 2 ? history_probe_serials_[1] : 0;
        say(t + strfmt("clicked at %.0f,%.0f; current step: %d (serial %llu), expected step 2 (serial %llu): %s\n", history_probe_xy_[0],
                       history_probe_xy_[1], at, (unsigned long long)cur, (unsigned long long)want, cur == want ? "ok" : "MISMATCH") +
            strfmt("shown: room %s, editor %s\n", sel_.f ? sel_.f->stem.c_str() : "-",
                   sel_.k == K_ENEMIES ? "Enemies" : sel_.k == K_ITEMS ? "Items" : sel_.k == K_TEXTS ? "Texts" : "other"));
        next(100);
    }
}

void App::edit_saved(Loaded& L, int what) {
    RoomEdit& E = L.ed;
    if (what < 0 || !E.hist_on) {   // the whole room: just read - undo starts here
        E.saved = snap_of(E, nullptr);
        E.hist_now = E.saved;
        E.hist_on = true;
        E.undo.clear();
        E.redo.clear();
        E.hist_t = -1;
        dirty_from_saved(E);
        return;
    }
    if (what == 0) E.saved.texts = E.hist_now.texts && *E.hist_now.texts == E.texts ? E.hist_now.texts
                                                                                  : std::make_shared<const std::vector<std::string>>(E.texts);
    else if (what == 1) E.saved.enemies = enemies_panel(E);
    else if (what == 2) E.saved.items = E.items;
    else if (what == 4) E.saved.cams = E.cams;   // 01.11.2026 (4.2.12)
    else if (what == 5) E.saved.coll = E.coll;   // 01.11.2026 (4.2.13)
    else if (what == 6) E.saved.steps = E.steps;
    else if (what == 7) E.saved.ccam = E.hist_now.ccam && *E.hist_now.ccam == E.ccam ? E.hist_now.ccam : std::make_shared<const CamMesh>(E.ccam);   // (S22g)
    else if (what == 8) {   // 09.11.2026 (S32); 12.11.2026 (S38h): the room's look with them
        E.saved.lights = E.lights;
        E.saved.look = E.look;
    }
    else if (what == 9) E.saved.polys = E.polys;     // 10.11.2026 (S37)
    else {
        E.saved.script = E.hist_now.script && *E.hist_now.script == E.script ? E.hist_now.script : std::make_shared<const std::string>(E.script);
        E.saved.pieces = E.pieces;
    }
    E.hist_t = -1;   // the next change is a step of its own
    dirty_from_saved(E);
}

void App::edit_view_refresh(Loaded& L) {
    if (L.c.file != sel_.f || !L.c.is_room) return;
    RoomEdit& E = L.ed;
    manip_.reset();   // 02.11.2026 (item 23, S1.1): the room views' tool (gizmo_ and scn_gz_ until S1.1 / S1.2)
    scn_back_.clear();   // (S1.2) the Script line's bytes at a drag's start: the drag is over
    scn_back_at_ = -1;
    edit_drag_ = -1;
    if (edit_file_ == L.c.file) {
        const int n = (int)(edit_items_ == 1 ? E.items.size() : edit_items_ == 2 ? E.pieces.size() : E.enemies.size());
        if (edit_sel_ >= n) edit_sel_ = -1;
        group_check(n);   // 02.11.2026 (4.2.15): the picks that are gone after Undo drop out
    }
    switch (sel_.k) {
    case K_ENEMIES: placement_refresh(L, 0); break;
    case K_ITEMS: placement_refresh(L, 1); break;
    case K_PIECES:
        room_mesh(L, true);
        placement_refresh(L, 2);
        break;
    case K_SCRIPT:
        room_mesh(L, true);
        scenario_refresh(L);
        break;
    case K_DOORS:   // 08.11.2026 (S21): from the script's lines
    case K_ZONES: dz_refresh(L, sel_.k == K_DOORS, true); break;
    default: break;
    }
}

void App::edit_restore(Loaded& L, const EditSnap& s) {
    RoomEdit& E = L.ed;
    if (!s.texts || !s.script) return;
    const bool script_changed = E.script != *s.script;
    // 02.11.2026 (b2 fixes, finding 6): the picks are indices - a list of another length (a copy deleted or brought back) has
    // other records under them, so they end (else the next move, turn or Delete takes records that were not picked)
    const json& picked_list = edit_items_ == 1 ? E.items : edit_items_ == 2 ? E.pieces : E.enemies;
    const json& picked_from = edit_items_ == 1 ? s.items : edit_items_ == 2 ? s.pieces : s.enemies;
    if (edit_file_ == L.c.file && picked_list.size() != picked_from.size()) pick_set({}, -1);
    E.texts = *s.texts;
    E.script = *s.script;
    E.enemies = s.enemies;
    E.items = s.items;
    E.pieces = s.pieces;
    E.cams = s.cams;
    E.coll = s.coll;   // 01.11.2026 (4.2.13)
    E.steps = s.steps;
    E.disp = s.disp;   // 06.11.2026
    if (s.ccam) E.ccam = *s.ccam;   // 08.11.2026 (S22g)
    E.lights = s.lights;            // 09.11.2026 (S32)
    E.look = s.look;                // 12.11.2026 (S38h)
    E.polys = s.polys;              // 10.11.2026 (S37)
    E.pieces_src = E.script;
    E.scn_mirror.clear();
    E.scn_tkey.clear();   // the message being edited reads its text again
    if (E.scn_im_ok) {    // the scenario of the script, and the enemies it moves standing there again
        if (script_changed || E.scn_from != E.script) {
            E.scn_from.clear();
            scenario_sync(L);
        } else scenario_view_sync(L);
    }
    E.hist_now = s;
    E.hist_now.what.clear();
    E.hist_t = -1;
    dirty_from_saved(E);
    edit_view_refresh(L);
}

// 16.11.2026 (S70, the audit's B13): To last save of the header's Revert - one part of the room as the work folder holds it
// (E.saved): its changes not saved yet go, nothing leaves mods, nothing is built; a step of the history (Undo brings them back).
// what - as save_edit's and revert_edit's: 0 texts, 1 actors, 2 items, 3 the script and its pieces, 4 cameras, 5 collision,
// 6 footsteps, 7 camera collision, 8 lights and the look, 9 polygon textures
void App::edit_to_saved(Loaded& L, int what) {
    RoomEdit& E = L.ed;
    if (!E.loaded || !E.hist_on || what < 0 || what > 9) return;
    room_flush(L);   // a change not recorded yet is a step of its own
    const EditSnap& s = E.saved;
    static const char* const names[10] = {"Texts", "Actors", "Items", "Script", "Cameras", "Collision", "Footsteps", "Camera collision",
                                          "Light sources", "Polygon textures"};
    // the picks are indices: a list of another length has other records under them (as edit_restore)
    const json& now_l = edit_items_ == 1 ? E.items : edit_items_ == 2 ? E.pieces : E.enemies;
    const json& saved_l = edit_items_ == 1 ? s.items : edit_items_ == 2 ? s.pieces : s.enemies;
    const bool its_list = (edit_items_ == 1 && what == 2) || (edit_items_ == 2 && what == 3) || (edit_items_ == 0 && what == 1);
    if (edit_file_ == L.c.file && its_list && now_l.size() != saved_l.size()) pick_set({}, -1);
    const bool script_changed = what == 3 && s.script && E.script != *s.script;
    if (what == 0) {
        if (s.texts) E.texts = *s.texts;
        E.scn_tkey.clear();   // the message being edited reads its text again
    } else if (what == 1) {
        E.enemies = s.enemies;
        E.scn_mirror.clear();
    } else if (what == 2) E.items = s.items;
    else if (what == 3) {
        if (s.script) E.script = *s.script;
        E.pieces = s.pieces;
        E.pieces_src = E.script;
    } else if (what == 4) E.cams = s.cams;
    else if (what == 5) E.coll = s.coll;
    else if (what == 6) E.steps = s.steps;
    else if (what == 7) {
        if (s.ccam) E.ccam = *s.ccam;
    } else if (what == 8) {
        E.lights = s.lights;
        E.look = s.look;
    } else E.polys = s.polys;
    if (E.scn_im_ok) {   // the scenario of the script, and the actors it moves standing there again
        if (script_changed || E.scn_from != E.script) {
            E.scn_from.clear();
            scenario_sync(L);
        } else if (what == 1) scenario_view_sync(L);
    }
    E.hist_next = std::string(names[what]) + ": back to the last save";
    dirty_from_saved(E);
    edit_view_refresh(L);
    E.msg = "As saved last (Undo brings the changes back)";
}

// (checks) DCME_PROBE_TO_SAVED in a --shot run with --select <room> --item enemies: an actor moved (a step), the header's To last
// save pressed by the code, the actors as saved and nothing to save, Undo - the move is back, Undo again - the room as it was.
// <shot>.to_saved.txt
void App::to_saved_probe() {
    static int step = 0, at = 0;
    static std::string log;
    if (step >= 100) return;
    auto it = sel_.f ? cache_.find(sel_.f) : cache_.end();
    Loaded* L = it != cache_.end() && it->second->ed.loaded && it->second->ed.hist_on ? it->second.get() : nullptr;
    auto say = [&](const std::string& t) {
        log += t + "\n";
        write_text(u8path(shot_path + ".to_saved.txt"), log);
    };
    const int f = frame_no - at;
    auto next = [&](int to) {
        step = to;
        at = frame_no;
    };
    if (frame_no > 2500) {
        say("FAIL: timed out at step " + std::to_string(step));
        next(100);
        return;
    }
    if (!L || sel_.k != K_ENEMIES) return;
    RoomEdit& E = L->ed;
    if (step == 0 && frame_no >= 60) {
        json* e = nullptr;
        for (json& x : E.enemies)
            if (!e && x.is_object() && !x.value("removed", false) && x.count("x") && x["x"].is_number()) e = &x;
        if (!e) {
            say("FAIL: no actor with a place");
            next(100);
            return;
        }
        (*e)["x"] = (*e)["x"].get<int>() + 500;
        room_flush(*L);
        edit_view_refresh(*L);
        say(strfmt("an actor moved: unsaved %d, steps %d", (int)E.dirty_enemies, (int)E.undo.size()));
        next(1);
    } else if (step == 1 && f >= 10) {
        const bool can = rv_.saved_on && rv_.saved_fn;
        say(strfmt("the header: To last save %s, To the game %s", can ? "on" : "OFF", rv_.on ? "on" : "off"));
        if (!can) {
            say("RESULT FAIL: To last save is not offered");
            next(100);
            return;
        }
        rv_.saved_fn();
        next(2);
    } else if (step == 2 && f >= 10) {
        room_flush(*L);
        const bool same = enemies_panel(E) == E.saved.enemies, ok = same && !E.dirty_enemies && E.undo.size() == 2;
        say(strfmt("%s after To last save: the actors as saved %d, unsaved %d, steps %d, the last one \"%s\"", ok ? "OK  " : "FAIL", (int)same,
                   (int)E.dirty_enemies, (int)E.undo.size(), E.undo.empty() ? "" : E.undo.back().what.c_str()));
        if (!ok) say("RESULT FAIL");
        hist_undo();
        next(ok ? 3 : 100);
    } else if (step == 3 && f >= 10) {
        const bool ok = E.dirty_enemies && E.undo.size() == 1;
        say(strfmt("%s after Undo: the move is back - unsaved %d, steps %d", ok ? "OK  " : "FAIL", (int)E.dirty_enemies, (int)E.undo.size()));
        hist_undo();   // the room as it was
        say(ok ? "RESULT OK" : "RESULT FAIL");
        next(100);
    }
}

void App::edit_undo(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!E.hist_on) return;
    room_flush(L);   // not recorded yet: a step now
    if (E.undo.empty()) return;
    EditSnap prev = std::move(E.undo.back());
    E.undo.pop_back();
    E.hist_now.what = prev.what;   // Redo: the change from prev to the state now
    E.hist_now.serial = prev.serial;
    E.hist_now.k = prev.k;
    E.redo.push_back(std::move(E.hist_now));
    edit_restore(L, prev);
    E.msg = T("Undone: ", "Отменено: ") + E.redo.back().what;
}

void App::edit_redo(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!E.hist_on || room_flush(L)) return;   // a new change: no redo
    if (E.redo.empty()) return;
    EditSnap next = std::move(E.redo.back());
    E.redo.pop_back();
    E.hist_now.what = next.what;
    E.hist_now.serial = next.serial;
    E.hist_now.k = next.k;
    E.undo.push_back(std::move(E.hist_now));
    edit_restore(L, next);
    E.msg = T("Redone: ", "Повторено: ") + E.undo.back().what;
}

void App::undo_buttons() {
    if (map_level_keys()) {   // 09.11.2026 (S35): the Room map's 3D level - the buttons undo and redo the rooms' places, as Ctrl+Z does
        const bool u = !map_lv_undo_.empty(), r = !map_lv_redo_.empty();
        ImGui::BeginDisabled(!u);
        if (ImGui::Button(T("Undo###undo", "Отменить###undo"))) map_level_undo(false);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", u ? "Undo: the rooms moved or turned   (Ctrl+Z)" : T("Nothing to undo", "Нечего отменять"));
        ImGui::SameLine();
        ImGui::BeginDisabled(!r);
        if (ImGui::Button(T("Redo###redo", "Повторить###redo"))) map_level_undo(true);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", r ? "Redo: the rooms moved or turned   (Ctrl+Y)" : T("Nothing to redo", "Нечего повторять"));
        return;
    }
    Loaded* L = nullptr;
    bool tx = false;
    std::string wu, wr;
    const bool can_u = hist_top(false, L, tx, &wu), can_r = hist_top(true, L, tx, &wr);
    ImGui::BeginDisabled(!can_u);
    if (ImGui::Button(T("Undo###undo", "Отменить###undo"))) hist_undo();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", can_u ? (T("Undo: ", "Отменить: ") + wu + "   (Ctrl+Z)").c_str() : T("Nothing to undo", "Нечего отменять"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_r);
    if (ImGui::Button(T("Redo###redo", "Повторить###redo"))) hist_redo();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", can_r ? (T("Redo: ", "Повторить: ") + wr + "   (Ctrl+Shift+Z)").c_str() : T("Nothing to redo", "Нечего повторять"));
}

void App::edit_history() {
    ImGuiIO& io = ImGui::GetIO();
    // Ctrl+S: every changed room (and All texts) into the work folder, then one build
    if (disc_.is_open() && !job_ && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && (unsaved_rooms() || texts_dirty() || tables_dirty()) &&
        !mod_ask(MOD_SAVE))   // 08.11.2026 (S20, D1): no mod of one's own - its name first
        save_all(true);
    // 01.11.2026: the room left - its change not recorded yet is a step now (the one history keeps the order things were done in)
    if (hist_last_ != sel_.f) {
        auto it = hist_last_ ? cache_.find(hist_last_) : cache_.end();
        if (it != cache_.end()) room_flush(*it->second);
        hist_last_ = sel_.f;
    }
    texts_history(false);
    tables_history(false);   // 02.11.2026 (4.2.18): the program's tables
    auto it = sel_.f ? cache_.find(sel_.f) : cache_.end();
    if (it != cache_.end() && it->second->ed.loaded && it->second->ed.hist_on) {
        Loaded& L = *it->second;
        RoomEdit& E = L.ed;
        if (sel_.k == K_TEXTS || sel_.k == K_SCRIPT || sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES || sel_.k == K_CAMS ||
            sel_.k == K_COLL || sel_.k == K_TRIGS || sel_.k == K_DISPLAY || sel_.k == K_DOORS || sel_.k == K_ZONES ||   // (S21) Doors, Zones
            sel_.k == K_CCOLL || sel_.k == K_LIGHTS)   // (S22g) the camera collision, (S32) the light sources
            E.hist_k = sel_.k;
        // a change is a step once it has settled: the mouse let go, no field typed in, no handle held
        if (sel_.k != K_ENEMIES && sel_.k != K_ITEMS) copy_follow_ = -1;   // 01.11.2026: Ctrl+D's copy following the mouse - not settled
        const bool settled = !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                             !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !manip_.busy() && copy_follow_ < 0;
        if (settled && !room_flush(L) && E.unsaved()) dirty_from_saved(E);   // typed back as it was: no * (a few small compares)
    }
    // Ctrl+Z / Ctrl+Y (Ctrl+Shift+Z) in any view: the newest step of the rooms and All texts (its room and editor shown); a field
    // being typed in has its own undo; not through a menu or a box
    if (io.WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) return;
    if (!editor_keys()) return;   // 01.11.2026 (item 21): the Cheats window - not in the history, not a room behind it (its own Ctrl+Z)
    if (disc_.is_open() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_H)) show_history_ = !show_history_;   // 02.11.2026 (4.2.19)
    if (map_level_keys()) return;   // 09.11.2026 (S35): the Room map's 3D level - its own Ctrl+Z / Ctrl+Y (the rooms' places)
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) hist_undo();
    else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) hist_redo();
}

// 01.11.2026 (player: "Ctrl+C, Ctrl+V, Ctrl+Z ... the standard commands of any editor"): the Edit menu of the top bar - what it
// can do in the editor shown (its keys do the same there)
App::EditCan App::edit_can() {
    EditCan c;
    const json& cj = clip_get();
    const std::string held = cj.is_object() ? cj.value("title", std::string()) : std::string();
    c.paste_note = cj.is_object() ? T("Can't paste here: ", "Сюда не вставить: ") + clip_kind(cj) : std::string(T("Nothing copied yet", "Ещё ничего не скопировано"));
    if (!sel_.f && sel_folder_ == kPageTexts) {   // All texts: the picked text
        const bool picked = tx_pick_ >= 0 && tx_pick_ < (int)tx_rows_.size();
        const char* p = ImGui::GetClipboardText();
        const std::string s = p ? p : "";
        c.copy = picked;
        c.paste = picked && !s.empty() && s.find("\"dcme_clipboard\"") == std::string::npos;
        if (!c.paste) c.paste_note = picked ? T("The clipboard holds no text", "В буфере нет текста") : T("Pick a text first", "Сначала выбери текст");
        return c;
    }
    auto it = sel_.f ? cache_.find(sel_.f) : cache_.end();
    if (it == cache_.end() || !it->second || !it->second->ed.loaded) return c;
    Loaded& L = *it->second;
    RoomEdit& E = L.ed;
    if (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES) {
        const int what = sel_.k == K_ITEMS ? 1 : sel_.k == K_PIECES ? 2 : 0;
        const json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
        const bool picked = edit_file_ == L.c.file && edit_items_ == what && edit_sel_ >= 0 && edit_sel_ < (int)arr.size();
        c.none = picked;
        if (picked && edit_group_.size() >= 2) c.arrange = what;   // 02.11.2026 (b2 fixes, finding 18): Arrange in the Edit menu too
        if (what == 2) {   // 10.11.2026 (S36): Duplicate and Delete of the picked pieces (the view does them, as their keys)
            if (picked) {
                const std::vector<int> g = picks((int)arr.size());
                c.dup_note = piece_why(L, g, 'D');
                c.del_note = piece_why(L, g, 'X');
                c.dup = c.dup_note.empty();
                c.del = c.del_note.empty();
            }
            return c;
        }
        c.copy = c.cut = c.del = picked;
        c.all = std::any_of(arr.begin(), arr.end(), [](const json& e) { return !e.value("removed", false); });   // 02.11.2026 (b2 fixes)
        if (picked) c.del_name = del_word(arr, {edit_sel_});   // the game's: it stays, Restore (02.11.2026: one word for both menus)
        if (picked && arr[edit_sel_].value("removed", false)) {   // (review) away already
            c.cut = c.del = false;
            c.del_note = T("Removed already: Restore in the list", "Уже убрано: «Вернуть» в списке");
        }
        const std::string why = add_why(L, what);
        c.dup = picked && why.empty();
        if (picked) c.dup_note = why;
        const bool kind = cj.is_object() && cj.value("what", std::string()) == (what == 1 ? "item" : "enemy");
        c.paste = kind && why.empty();
        if (kind) {
            c.paste_title = held;
            if (!why.empty()) c.paste_note = why;
        }
        // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): two or more picked, a group on the clipboard - the limits for all of them
        const int n = picked ? (int)edit_group_.size() : 0;
        if (n >= 2) {
            c.del_name = del_word(arr, edit_group_);
            c.cut = c.del = true;
            c.del_note.clear();
            std::string brief;
            const int fit = add_fit(L, what, n, &brief);
            c.dup = fit >= n;
            c.dup_note = c.dup ? std::string() : strfmt(T("Only %d of %d fit: %s", "Помещается %d из %d: %s"), fit, n, brief.c_str());
        }
        const int cn = kind && cj.count("group") && cj["group"].is_array() ? (int)cj["group"].size() : 0;
        if (cn >= 2) {
            std::string brief;
            const int fit = add_fit(L, what, cn, &brief);
            c.paste = fit >= cn;
            if (!c.paste) c.paste_note = strfmt(T("Only %d of %d fit: %s", "Помещается %d из %d: %s"), fit, cn, brief.c_str());
        }
        return c;
    }
    if (sel_.k == K_COLL || sel_.k == K_TRIGS) {   // 01.11.2026 (4.2.13): the picked floor, wall or footstep zone (ui_coll.cpp)
        const bool picked = coll_pick_f_ == L.c.file && coll_pick_[0] >= 0 && (coll_pick_[0] == 2) == (sel_.k == K_TRIGS);
        c.none = picked;
        c.del_note = picked ? coll_del_why(L) : std::string(T("Pick one in the view first", "Сначала выбери в виде"));
        c.del = picked && c.del_note.empty();
        coll_can(L, c);   // 02.11.2026 (4.2 batch1 F10): Cut, Copy, Paste, Duplicate as the enemies' (ui_coll.cpp)
        return c;
    }
    if (sel_.k == K_CCOLL) {   // 08.11.2026 (S22g): the picked faces of the camera collision (ui_camcoll.cpp)
        const bool picked = ccam_pick_f_ == L.c.file && !ccam_pick_.empty();
        const char* first = "Pick faces in the view first";
        c.none = picked;
        c.del = c.dup = picked;
        c.all = !E.ccam.empty();
        if (picked) c.del_name = strfmt("Delete %d face%s", (int)ccam_pick_.size(), ccam_pick_.size() == 1 ? "" : "s");
        else c.del_note = c.dup_note = first;
        c.copy_note = c.paste_note = "Not yet for the camera collision: Duplicate (Ctrl+D)";
        return c;
    }
    if (sel_.k == K_LIGHTS) {   // 09.11.2026 (S32): the picked light source (ui_lights.cpp)
        const bool picked = lights_room_f_ == L.c.file && lights_sel_ >= 0 && lights_sel_ < (int)E.lights.size();
        const int np = picked ? (int)lights_picked((int)E.lights.size()).size() : 0;   // 10.11.2026 (S37c): several picked
        c.none = c.del = c.dup = picked;
        c.all = !E.lights.empty();
        if (picked) c.del_name = np > 1 ? strfmt("Delete %d lights", np) : "Delete " + lights_title(L, lights_sel_);
        else c.del_note = c.dup_note = "Pick a light in the view or the list first";
        c.copy_note = c.paste_note = "Not for light sources: Duplicate (Ctrl+D)";
        return c;
    }
    if (sel_.k == K_DISPLAY) {   // 11.11.2026 (S38b): the picked polygons of Display (ui_rooms.cpp) - Delete hides them
        const int np = (int)disp_sel_.size();
        c.none = c.del = c.dup = np > 0;   // 11.11.2026 (S38d): Duplicate - a piece of them beside them
        if (np) c.del_name = strfmt("Delete %d polygon%s (Hide)", np, np == 1 ? "" : "s");
        else c.del_note = c.dup_note = "Pick polygons in the view first (Alt+click: the whole object)";
        c.copy_note = c.paste_note = "Not for polygons: Duplicate (Ctrl+D)";
        return c;
    }
    if (sel_.k == K_CAMS) {   // 01.11.2026 (batch1, review: no Pick none for a picked camera): the game's cameras are moved, not copied
        c.none = cams_sel_ >= 0;
        c.copy_note = c.paste_note = T("Not for cameras: drag an eye or a target in the view", "Не для камер: тяни глаз или цель в виде");
        c.del_note = T("The game's cameras are not deleted", "Камеры игры не удаляются");
        return c;
    }
    if (sel_.k == K_SCRIPT && !E.scn_text) {
        const bool ev = E.scn_ev >= 0 && E.scn_ev < (int)E.scn.regions.size();
        c.none = !E.scn_sel.empty();
        const bool els = E.scn_sel.rfind("else:", 0) == 0;
        c.copy = c.dup = ev && c.none && !els;
        if (els) c.copy_note = T("Else is copied with its IF line", "Else копируется вместе со строкой IF");
        const bool last = ev && c.none && scn_is_final_end(E.scn.regions[E.scn_ev], E.scn_atoms, E.scn_sel);
        c.del = ev && c.none && !last;
        if (last) c.del_note = T("Cannot delete the event's last End", "Не удаляется: последний End события");
        c.cut = c.copy && c.del;
        if (cj.is_object() && cj.value("what", std::string()) == "lines") {
            const std::string room = cj.value("room", std::string());
            c.paste = ev && room == L.c.file->stem && cj.value("disc", std::string()) == path_u8(disc_.image_path.filename());
            if (c.paste) c.paste_title = held;
            else c.paste_note = strfmt(T("These lines paste only into %s", "Эти строки вставляются только в %s"), room.c_str());
        }
    }
    return c;
}

void App::edit_menu() {
    ImGui::SameLine();
    if (ImGui::Button(T("Edit###editbtn", "Правка###editbtn"))) ImGui::OpenPopup("editmenu");
    if (edit_menu_req_ && frame_no >= shot_after - 4) { edit_menu_req_ = false; ImGui::OpenPopup("editmenu"); }   // checks
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2), ImGuiCond_Appearing);   // under its button
    if (!ImGui::BeginPopup("editmenu")) return;
    Loaded* L = nullptr;
    bool tx = false;
    std::string wu, wr;
    const bool can_u = hist_top(false, L, tx, &wu), can_r = hist_top(true, L, tx, &wr);
    if (map_level_keys()) {   // 09.11.2026 (S35): the Room map's 3D level - the rooms' places
        const bool u = !map_lv_undo_.empty(), r = !map_lv_redo_.empty();
        if (ImGui::MenuItem(u ? "Undo: the rooms moved or turned" : T("Undo", "Отменить"), "Ctrl+Z", false, u)) map_level_undo(false);
        if (ImGui::MenuItem(r ? "Redo: the rooms moved or turned" : T("Redo", "Повторить"), "Ctrl+Y", false, r)) map_level_undo(true);
    } else {
        if (ImGui::MenuItem(can_u ? (T("Undo: ", "Отменить: ") + wu).c_str() : T("Undo", "Отменить"), "Ctrl+Z", false, can_u)) hist_undo();
        if (ImGui::MenuItem(can_r ? (T("Redo: ", "Повторить: ") + wr).c_str() : T("Redo", "Повторить"), "Ctrl+Shift+Z", false, can_r)) hist_redo();
    }
    if (ImGui::MenuItem(T("History...", "История..."), "Ctrl+H", show_history_)) show_history_ = !show_history_;   // 02.11.2026 (4.2.19)
    ImGui::Separator();
    const EditCan c = edit_can();
    auto why_off = [](bool on, const std::string& s) {   // (review) an item that is off says why
        if (!on && !s.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", s.c_str());
    };
    if (ImGui::MenuItem(T("Cut", "Вырезать"), "Ctrl+X", false, c.cut)) act_ask('U');
    why_off(c.cut, c.copy_note.empty() ? c.del_note : c.copy_note);
    if (ImGui::MenuItem(T("Copy", "Копировать"), "Ctrl+C", false, c.copy)) act_ask('C');
    why_off(c.copy, c.copy_note);
    const std::string pl = c.paste && !c.paste_title.empty() ? T("Paste: ", "Вставить: ") + c.paste_title : std::string(T("Paste", "Вставить"));
    if (ImGui::MenuItem((pl + "###editpaste").c_str(), "Ctrl+V", false, c.paste)) act_ask('V');
    why_off(c.paste, c.paste_note);
    if (ImGui::MenuItem(T("Duplicate", "Дублировать"), "Ctrl+D", false, c.dup)) act_ask('D');
    why_off(c.dup, c.dup_note.empty() ? c.copy_note : c.dup_note);
    if (ImGui::MenuItem(c.del_name.empty() ? T("Delete", "Удалить") : c.del_name.c_str(), "Del", false, c.del)) act_ask('X');
    why_off(c.del, c.del_note);
    ImGui::Separator();
    // 02.11.2026 (b2 fixes, finding 18): the picks as the view's keys - all, none, and Arrange for a group
    if (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES || sel_.k == K_CCOLL) {   // (S22g) the camera collision's faces
        if (ImGui::MenuItem(T("Pick all", "Выбрать все"), "Ctrl+A", false, c.all)) act_ask('A');
        why_off(c.all, T("Nothing to pick in this room", "В этой комнате нечего выбрать"));
    }
    if (ImGui::MenuItem(T("Pick none", "Снять выбор"), "Esc", false, c.none)) act_ask('N');
    if (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES) {
        if (ImGui::BeginMenu(T("Arrange", "Выровнять"), c.arrange >= 0)) {
            arrange_items(c.arrange, true);
            ImGui::EndMenu();
        }
        why_off(c.arrange >= 0, T("Pick two or more first", "Сначала выбери два или больше"));
    }
    ImGui::EndPopup();
}

int App::unsaved_rooms(std::string* names) {
    int n = 0;
    for (auto& kv : cache_) {
        const Loaded& L = *kv.second;
        const bool disp = L.ed.disp_on && L.ed.disp != L.ed.disp_saved;   // 06.11.2026: the display of the room (ui_rooms.cpp)
        if ((!L.ed.unsaved() && !disp) || !L.c.file) continue;
        n++;
        if (names) *names += (names->empty() ? "" : ", ") + L.c.file->stem + (disp && !L.ed.unsaved() ? " (Edit Mesh)" : "");
    }
    return n;
}

bool App::save_room(Loaded& L) {
    RoomEdit& E = L.ed;
    bool ok = true;
    if (E.dirty_texts) ok = save_edit(L, 0, false) && ok;
    if (E.dirty_enemies) ok = save_edit(L, 1, false) && ok;
    if (E.dirty_items) ok = save_edit(L, 2, false) && ok;
    if (E.dirty_script || E.dirty_pieces) ok = save_edit(L, 3, false) && ok;
    if (E.dirty_cams) ok = save_edit(L, 4, false) && ok;   // 01.11.2026 (4.2.12)
    if (E.dirty_coll) ok = save_edit(L, 5, false) && ok;   // 01.11.2026 (4.2.13)
    if (E.dirty_steps) ok = save_edit(L, 6, false) && ok;
    if (E.dirty_ccam) ok = save_edit(L, 7, false) && ok;   // 08.11.2026 (S22g): the camera collision
    if (E.dirty_lights) ok = save_edit(L, 8, false) && ok;   // 09.11.2026 (S32): the light sources
    if (E.dirty_polys) ok = save_edit(L, 9, false) && ok;    // 10.11.2026 (S37): the polygons' textures
    lim_gen_++;   // 01.11.2026: what flags_used reads from disk changed
    return ok;
}

int App::save_all(bool build) {
    int saved = 0;
    std::string bad;
    int builds = 0;   // 08.11.2026 (S22g): what the build makes the game's of (the camera collision the game reads as it is)
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        if (!L.ed.unsaved() || !L.c.file) continue;
        const RoomEdit& E = L.ed;
        const bool rebuild = E.dirty_texts || E.dirty_enemies || E.dirty_items || E.dirty_script || E.dirty_pieces || E.dirty_cams ||
                             E.dirty_coll || E.dirty_steps || E.dirty_lights || E.dirty_polys;
        if (save_room(L)) {
            saved++;
            builds += rebuild ? 1 : 0;
        } else bad += (bad.empty() ? "" : ", ") + L.c.file->stem;
    }
    // 05.12.2026 (S104): the displays after the rooms - the copies of placed pieces their Save puts marks on are built of
    // the room's files as saved (piece_copies_of)
    // 06.11.2026: the displays of rooms (no build for them). 10.12.2026 (S116): his studio's into RoomBake\display (the mod's own
    // data), a public one's (no RoomBake) into its mod - it is not asked for a RoomBake folder (one would make it his). (S118) a
    // public one's: what differs from the game's room, into the package's rooms\STxxx\edit_mesh.json
    int disp_n = 0;
    const bool in_mod = bakes_in_mod();
    bool asked_mods = false;   // (S116) a public studio with no mods folder yet - asked once (the room's edits go into the mod)
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        if (!L.c.file || !L.ed.disp_on || L.ed.disp == L.ed.disp_saved) continue;
        if (in_mod && !asked_mods && mod_rooms_dir().empty()) {
            asked_mods = true;
            if (shot_path.empty()) choose_mods();   // a checking run asks nothing
        }
        std::string err, what;
        const bool shown = L.c.file == sel_.f;
        if (disp_save_room(L, err, fs::path(), &what)) {
            disp_n++;
            yours_dirty_ = true;   // (S37c) the room's mark "baked" at once
            if (shown) disp_msg_ = what;
        } else {
            bad += (bad.empty() ? "" : ", ") + L.c.file->stem + " Edit Mesh";
            if (shown) disp_msg_ = "Not saved: " + err;
        }
    }
    if (texts_dirty()) {
        if (texts_save(false)) saved++, builds++;
        else bad += (bad.empty() ? "" : ", ") + std::string("All texts");
    }
    for (auto& kv : tabs_) {   // 02.11.2026 (4.2.18): the program's tables
        if (kv.second.now == kv.second.saved) continue;
        if (table_save(kv.second, kv.first)) saved++, builds++;
        else bad += (bad.empty() ? "" : ", ") + tab_title(kv.first);
    }
    if (builds && build) start_convert();
    if (!bad.empty()) status_ = "Not saved: " + bad + " (its editor says why)";
    else if (saved) status_ = strfmt("Saved to %s: %d%s", work_label().c_str(), saved, builds && build ? ", building..." : "");
    else if (disp_n)
        status_ = in_mod ? strfmt("Saved Edit Mesh of %d room(s) into the bake of %s", disp_n, work_label().c_str())   // (S116) a public studio
                         : strfmt("Saved Edit Mesh of %d room(s) into RoomBake", disp_n);
    return bad.empty() ? saved + disp_n : -1;
}

void App::request_quit() {
    if (quit_after_save_ == 2) { quit = true; return; }   // the close button again while it builds: quit now
    if (quit_after_save_) return;
    if (!unsaved_rooms() && !texts_dirty() && !tables_dirty()) { quit = true; return; }
    ask_image_.clear();
    quit_ask_ = true;
}

void App::unsaved_popup() {
    const char* id = "Changes not saved##unsaved";
    if (quit_ask_) { ImGui::OpenPopup(id); quit_ask_ = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const bool image = !ask_image_.empty();
    std::string names;
    unsaved_rooms(&names);
    if (texts_dirty()) names += (names.empty() ? "" : ", ") + std::string("All texts");
    tables_unsaved(&names);   // 02.11.2026 (4.2.18)
    ImGui::Text("Not saved to %s:", work_label().c_str());
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
    ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", names.empty() ? "-" : names.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (ImGui::Button(image ? "Save and open" : "Save and quit")) {
        if (image) {
            const std::string p = ask_image_;
            ask_image_.clear();
            if (mod_ask(MOD_IMAGE)) mod_image_ = p;   // 08.11.2026 (S20, D1): no mod of one's own - its name first, then this
            else if (save_all(false) >= 0) { image_asked_ = true; open_image(p); }
        } else if (!mod_ask(MOD_QUIT)) quit_after_save_ = 1;
        ImGui::CloseCurrentPopup();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", image ? "Saves them into the work folder, then opens the other image"
                                      : "Saves them into the work folder, builds them for the game, then quits");
    ImGui::SameLine();
    if (ImGui::Button(image ? "Open without saving" : "Quit without saving")) {
        if (image) {
            const std::string p = ask_image_;
            ask_image_.clear();
            image_asked_ = true;   // dropped on purpose
            open_image(p);
        } else quit = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ask_image_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// another package to work in: what a room shows is what that package holds - the parts not changed are read from it again,
// a part changed and not saved stays (Save writes it into the new package; Undo shows the package's own)
void App::work_changed() {
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        RoomEdit& E = L.ed;
        if (!E.loaded) continue;
        const bool keep[10] = {E.dirty_texts, E.dirty_enemies, E.dirty_items, E.dirty_script || E.dirty_pieces, E.dirty_cams, E.dirty_coll, E.dirty_steps,
                              E.dirty_ccam, E.dirty_lights, E.dirty_polys};
        // 09.12.2026 (S116): Edit Mesh's changes not saved yet go on in the package worked in now when the same bake is under them
        // (a new mod made at the first Save; a package with no edits of the room, as the one before): its Save writes them there. A
        // package with edits of its own keeps them as saved (the player: "every time I open it, it must not change what I have
        // already fixed") - the changes are left, and Edit Mesh says so. 10.12.2026: his studio's bakes are RoomBake's in every
        // package - the changes go on (unless RoomBake's file of the room changed meanwhile). (S118) the bake as the game lays it
        // (room_bake_doc: a public studio's - the game's room with the package's edits), compared with no regard to the order of
        // its lists (em_canon: the edits laid over the base put a changed record after the base's)
        const bool keep_disp = E.disp_on && E.disp != E.disp_saved && L.c.file;
        RoomEdit old = std::move(E);
        E = RoomEdit();
        ensure_edit(L);
        bool kept_disp = false;
        if (keep_disp) {
            json f;
            std::string err;
            bool own = false;   // the package's own edits of the room (another under the changes: mods itself's)
            const json now_saved = room_bake_doc(room_st(L.c.file->stem), f, &err, &own) && f.is_object() ? bake_doc_of_file(f) : bake_doc_new();
            if (em_canon(now_saved) == em_canon(old.disp_saved)) {
                E.disp_on = true;
                E.disp_saved = now_saved;
                E.hist_now.disp = now_saved;   // as the first read fills them (ui_rooms.cpp)
                E.saved.disp = now_saved;
                E.disp = old.disp;
                kept_disp = true;
            } else if (L.c.file == sel_.f)
                disp_msg_ = !bakes_in_mod() ? std::string("Edit Mesh: the changes not saved are left - RoomBake's bake of the room changed meanwhile")
                            : "Edit Mesh: the changes not saved are left - " + work_label() +
                                  (own ? " has edits of its own of the room" : " opens the room as the game has it");
        }
        if (!keep[0] && !keep[1] && !keep[2] && !keep[3] && !keep[4] && !keep[5] && !keep[6] && !keep[7] && !keep[8] && !keep[9] && !kept_disp) continue;
        if (keep[0]) E.texts = old.texts;
        if (keep[1]) E.enemies = enemies_panel(old);
        if (keep[2]) E.items = old.items;
        if (keep[3]) { E.script = old.script; E.pieces = old.pieces; E.pieces_src = old.pieces_src; }
        if (keep[4]) E.cams = old.cams;
        if (keep[5]) E.coll = old.coll;   // 01.11.2026 (4.2.13)
        if (keep[6]) E.steps = old.steps;
        if (keep[7]) E.ccam = old.ccam;   // 08.11.2026 (S22g)
        if (keep[8]) {   // 09.11.2026 (S32); 12.11.2026 (S38h): the room's look with them
            E.lights = old.lights;
            E.look = old.look;
        }
        if (keep[9]) E.polys = old.polys;     // 10.11.2026 (S37)
        E.hist_next = T("Unsaved changes kept from the other package", "Несохранённые правки из другого пакета");
        dirty_from_saved(E);
    }
    tables_work_changed();   // 02.11.2026 (4.2.18)
    built_ = Sel();   // the view again
    // 09.12.2026 (S116): a public studio's bakes are the package's - Edit Mesh reads the room's again now (that package's, else
    // RoomBake's), the lights' bake and the tree's marks too (his studio: RoomBake's again, the same)
    disp_t_ = -1;
    lb_file_.clear();
    yours_dirty_ = true;
}

}  // namespace dc
