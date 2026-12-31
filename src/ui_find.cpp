// 09.11.2026 (S25, STUDIO_NOTES_1108 D9: "search across the whole game - do it"; critics\needed.txt: "where an item is given, which
// script shows a text, where the note with a code is - with a jump to the script's line"): Find in game - the header's field
// (Ctrl+F) and its window. Words in any order, all of them in a row; a room's name (ST10D) keeps the rows to that room. Groups: Rooms
// (under one - the lines of other rooms that name it: its doors), Items (under one - the lines that give, check or need it), Enemies,
// Flags (the lines that set or check it), Texts (the lines that show it), Program texts, Keypad codes, Script lines (the rest).
// A row opens its place: a room, the Items or Codes table at its row, All texts at the text, a line - the Script page with it
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <sstream>
#include <thread>

#include "i18n.h"
#include "imgui.h"
#include "placement.h"   // enemy_kind_name, room_code
#include "ui.h"

namespace dc {

namespace {

constexpr int kCapRows = 60;     // rows of a group
constexpr int kCapUnder = 40;    // lines under a row
constexpr int kCapLines = 300;   // Script lines
const char* const kGroupName[] = {"Rooms", "Items", "Enemies", "Flags", "Texts", "Program texts", "Keypad codes", "Script lines"};

// a text for one row: the game's codes {XXXX} out, new lines as spaces, "##" (ImGui's id mark) as "#", cut at max
std::string row_text(const std::string& s, size_t max) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '{' && i + 5 < s.size() && s[i + 5] == '}' && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2]) &&
            isxdigit((unsigned char)s[i + 3]) && isxdigit((unsigned char)s[i + 4])) {
            i += 5;
            if (!o.empty() && o.back() != ' ') o += ' ';
            continue;
        }
        const char c = s[i] == '\n' || s[i] == '\r' || s[i] == '\t' ? ' ' : s[i];
        if (c == ' ' && !o.empty() && o.back() == ' ') continue;
        if (c == '#' && !o.empty() && o.back() == '#') continue;
        o += c;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    if (o.size() > max) {
        size_t k = max;
        while (k > 0 && ((unsigned char)o[k] & 0xC0) == 0x80) k--;   // not inside a UTF-8 sign
        o = o.substr(0, k) + "...";
    }
    return o;
}

bool has(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

std::string jstr(const json& r, const char* k) { return r.is_object() && r.contains(k) && r[k].is_string() ? r[k].get<std::string>() : std::string(); }

}  // namespace

void App::find_stop() {
    if (!find_job_) return;
    find_cancel_ = true;
    if (find_job_->joinable()) find_job_->join();
    find_job_.reset();
    find_done_.reset();
    find_running_ = false;
    find_cancel_ = false;
}

// once a frame: the index taken from its thread; read when the search is used (again after a build, for another work folder); the
// hits of a query that settled
void App::find_tick() {
    if (find_job_ && !find_running_) {
        find_job_->join();
        find_job_.reset();
        if (find_done_) {
            find_ix_ = find_done_;
            find_reads_++;
            find_q_done_ = "\x01";   // the hits again, of this index
        }
        find_done_.reset();
    }
    if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)) find_focus_ = true;
    const bool want = show_find_ || find_q_[0] || (!find_probe_.empty() && find_probe_step_ < 100) || find_codes_want_ || map_kp_want_;
    find_codes_want_ = map_kp_want_ = false;   // 09.11.2026 (S27): the Keypad codes table, the room map - while they are drawn
    if (want && !find_job_ && disc_.is_open() && lib_.ready.load() && fdict_ready_.load()) {
        const fs::path w = work_root();   // where the room editors read script.txt and texts.json (room_mods_dir)
        if (!find_ix_ || find_stale_ || find_ix_->work != w) {
            find_stale_ = false;
            // the flags by name as the Script says them (flag_name reads the UI's state: here, not in the thread)
            std::map<int, std::string> names;
            const int keep = g_lang;
            g_lang = LANG_EN;
            for (auto& kv : fdict_) {
                std::string s = flag_name(kv.first);
                if (!s.empty()) names[kv.first] = s;
            }
            for (auto& kv : flag_names_) {
                std::string s = flag_name(kv.first);
                if (!s.empty()) names[kv.first] = s;
            }
            g_lang = keep;
            find_running_ = true;
            find_n_ = 0;
            find_total_ = 0;
            find_job_ = std::make_unique<std::thread>([this, w, names] {
                auto r = std::make_shared<FindIndex>();
                find_index_build(disc_, w, names, *r, &find_n_, &find_total_, &find_cancel_);
                if (!find_cancel_.load()) find_done_ = r;
                find_running_ = false;
            });
        }
    }
    if (find_ix_ && find_q_done_ != find_q_ && ImGui::GetTime() - find_q_t_ > 0.15) find_run();
}

std::string App::find_line_label(int line, bool room) {
    if (!find_ix_ || line < 0 || line >= (int)find_ix_->lines.size()) return std::string();
    const FindLine& l = find_ix_->lines[line];
    return row_text((room ? l.room + ", " : std::string()) + l.sub + ": " + l.phrase, 200);
}

void App::find_run() {
    find_q_done_ = find_q_;
    find_hits_.clear();
    for (int& m : find_more_) m = 0;
    find_msg_.clear();
    if (!find_ix_) return;
    const FindIndex& X = *find_ix_;
    std::vector<std::string> words;
    std::set<std::string> rooms;   // the words that are a room's name: the rows of that room
    {
        std::istringstream ss(find_lower(find_q_));
        std::string w;
        while (ss >> w) {
            const std::string u = upper(w);
            if (std::binary_search(X.rooms.begin(), X.rooms.end(), u)) rooms.insert(u);
            else words.push_back(w);
        }
    }
    if (words.empty() && rooms.empty()) return;
    auto all = [&](const std::string& hay) {
        for (const std::string& w : words)
            if (hay.find(w) == std::string::npos) return false;
        return true;
    };
    auto in_rooms = [&](const std::string& r) { return rooms.empty() || rooms.count(r) > 0; };
    std::vector<char> under(X.lines.size(), 0);   // the lines under a row (not again in Script lines)
    int n[kFindKinds] = {};
    auto add = [&](FindHit&& h) {
        if (n[h.kind] >= (h.kind == kFindLine ? kCapLines : kCapRows)) {
            find_more_[h.kind]++;
            return;
        }
        n[h.kind]++;
        for (int li : h.lines) under[li] = 1;
        find_hits_.push_back(std::move(h));
    };
    auto naming = [&](const std::map<int, std::vector<int>>& by, int key) {   // the lines that name a thing, in the rooms asked for
        std::vector<int> v;
        auto it = by.find(key);
        if (it != by.end())
            for (int i : it->second)
                if (in_rooms(X.lines[i].room)) v.push_back(i);
        return v;
    };
    // rooms: under one - the lines of other rooms that name it (its doors, a music of it)
    for (int ri = 0; ri < (int)X.rooms.size(); ri++) {
        const std::string& r = X.rooms[ri];
        const std::string lab = room_label(r);
        const std::string hay = find_lower(r + " " + lab);
        if (rooms.empty() ? !all(hay) : !(rooms.count(r) && all(hay))) continue;
        FindHit h;
        h.kind = kFindRoom;
        h.id = ri;
        const int code = (int)strtol(r.c_str() + 2, nullptr, 16);
        auto by = X.by_room.find(code);
        if (by != X.by_room.end())
            for (int i : by->second)
                if (X.lines[i].room != r) h.lines.push_back(i);
        h.label = lab + (h.lines.empty()       ? std::string()
                         : h.lines.size() == 1 ? std::string("   named in 1 line of another room")
                                               : strfmt("   named in %d lines of other rooms", (int)h.lines.size()));
        add(std::move(h));
    }
    if (!words.empty()) {
        for (int id = 1; id < 0x70; id++) {   // items: the lines that give, check or need it
            const std::string nm = item_title(id);
            if (nm.empty() || !all(find_lower(nm + strfmt(" item %d", id)))) continue;
            FindHit h;
            h.kind = kFindItem;
            h.id = id;
            h.label = nm;
            h.lines = naming(X.by_item, id);
            add(std::move(h));
        }
        for (int k : X.kinds) {   // enemies: the lines that put or change one
            const std::string nm = enemy_kind_name(k);
            if (nm.empty() || !all(find_lower(nm + " enemy"))) continue;
            FindHit h;
            h.kind = kFindEnemy;
            h.id = k;
            h.label = nm;
            h.lines = naming(X.by_kind, k);
            if (!h.lines.empty()) add(std::move(h));
        }
        for (int key : X.flag_keys) {   // flags: the lines that set or check it
            const std::string t = flag_title(key);
            const std::string num = strfmt("%d/%d", key / 1000, key % 1000);
            if (!all(find_lower(t + " flag " + num))) continue;
            FindHit h;
            h.kind = kFindFlag;
            h.id = key;
            h.label = row_text(t, 120) + "   (" + num + ")";
            h.lines = naming(X.by_flag, key);
            if (!h.lines.empty()) add(std::move(h));
        }
    }
    for (int i = 0; i < (int)X.texts.size(); i++) {   // texts: the lines that show one
        const TextRow& t = X.texts[i];
        FindHit h;
        h.id = i;
        h.label = t.id + ": " + row_text(font_signs(t.text), 140);
        if (t.room.empty()) {   // the program's: no room
            if (words.empty() || !rooms.empty() || !all(X.text_hay[i])) continue;
            h.kind = kFindProgram;
        } else {
            if (!in_rooms(t.room) || !all(X.text_hay[i])) continue;
            h.kind = kFindText;
            auto it = X.text_lines.find(t.id);
            if (it != X.text_lines.end()) h.lines = it->second;
        }
        add(std::move(h));
    }
    // keypad codes: their table's rows as it is now (a room's name: the codes of its keypads); under one - the lines that show a
    // note with its digits (where the note is read), the notes named on the row
    if (TabState* t = tab_get("codes"))
        for (int i = 0; i < (int)t->now.size(); i++) {
            const json& r = t->now[i];
            const std::string d = jstr(r, "digits"), g = i < (int)t->game.size() ? jstr(t->game[i], "digits") : d;
            const std::string where = jstr(r, "where");
            // 09.11.2026 (S27): the keypads that take it (their rooms; a room's name - the codes of its keypads), the lines first
            std::vector<const FindKeypad*> kps;
            std::string kp_rooms;
            for (const FindKeypad& k : X.keypads)
                if (k.row == i) {
                    kps.push_back(&k);
                    if (kp_rooms.find(k.room) == std::string::npos) kp_rooms += (kp_rooms.empty() ? "" : ", ") + k.room;
                }
            bool here = rooms.empty();   // "where": the stages that hold it ("ST5, ST8"); a room - of its stage (ST508: ST5)
            if (!kps.empty()) {
                for (const FindKeypad* k : kps)
                    for (const std::string& rm : rooms) here |= rm == k->room;
            } else {
                std::istringstream ws(where);
                std::string st;
                while (std::getline(ws, st, ',')) {
                    st.erase(0, st.find_first_not_of(' '));
                    for (const std::string& rm : rooms) here |= !st.empty() && rm.compare(0, st.size(), st) == 0 && rm.size() == st.size() + 2;
                }
            }
            if (!here || !all(find_lower("code keypad " + d + " " + g + " " + where + " " + kp_rooms))) continue;
            FindHit h;
            h.kind = kFindCode;
            h.id = i;
            for (const FindKeypad* k : kps)
                if (!has(h.lines, k->line)) h.lines.push_back(k->line);
            std::string notes;
            int nn = 0;
            for (int ti = 0; ti < (int)X.texts.size() && g.size() >= 3; ti++) {
                if (X.text_hay[ti].find(g) == std::string::npos && (d == g || d.size() < 3 || X.text_hay[ti].find(d) == std::string::npos)) continue;
                if (++nn <= 3) notes += (notes.empty() ? "" : ", ") + X.texts[ti].id;
                auto it = X.text_lines.find(X.texts[ti].id);
                if (it != X.text_lines.end())
                    for (int li : it->second)
                        if (!has(h.lines, li)) h.lines.push_back(li);
            }
            h.label = d + (g != d ? " (the game's " + g + ")" : std::string()) + (kps.empty() ? "   stages " + where : "   keypads " + kp_rooms) +
                      (nn ? "   note: " + notes + (nn > 3 ? strfmt(" and %d more", nn - 3) : std::string()) : std::string("   no note"));
            add(std::move(h));
        }
    for (int i = 0; i < (int)X.lines.size(); i++) {   // the rest of the lines
        if (under[i] || !in_rooms(X.lines[i].room) || !all(X.lines[i].hay)) continue;
        FindHit h;
        h.kind = kFindLine;
        h.id = i;
        add(std::move(h));
    }
}

void App::find_go(const FindHit& h) {
    find_msg_.clear();
    if (!find_ix_) return;
    const FindIndex& X = *find_ix_;
    switch (h.kind) {
    case kFindRoom:
        if (h.id >= 0 && h.id < (int)X.rooms.size()) room_open(disc_.find(X.rooms[h.id] + ".DAT"));
        break;
    case kFindItem:
    case kFindCode: {
        const char* key = h.kind == kFindItem ? "items" : "codes";
        room_tab_ = false;
        if (tab_get(key)) tables_show(key, h.id);
        break;
    }
    case kFindText:
    case kFindProgram:
        if (h.id >= 0 && h.id < (int)X.texts.size()) texts_jump(X.texts[h.id].id);
        break;
    default: break;
    }
}

bool App::find_go_line(int line) {
    find_msg_.clear();
    if (!find_ix_ || line < 0 || line >= (int)find_ix_->lines.size()) return false;
    const std::string room = find_ix_->lines[line].room, key = find_ix_->lines[line].key;
    const DiscFile* f = disc_.find(room + ".DAT");
    Loaded* L = f ? load(f) : nullptr;
    if (!L || !L->c.is_room) {
        find_msg_ = room + ": not a room of this disc";
        return false;
    }
    ensure_edit(*L);   // the room's script as its editor holds it (the work folder's, or the game's)
    room_tab_ = true;
    room_tab_f_ = f;
    const bool there = scn_show_line(*L, key);
    room_pick_line(*L, key);
    if (!there) find_msg_ = room + ": this line is not in the room's script now (Read again)";
    return there;
}

// the header's field, up to `limit` (the Export and Test in game at the right); no room for it - a button
void App::find_field(float limit) {
    ImGui::SameLine();
    const float w = std::min(240.0f, limit - ImGui::GetCursorPosX());
    find_bar_ = w >= 110;
    const char* tip = "Find in game (Ctrl+F): rooms, items, enemies, flags, texts, keypad codes and script lines; a row opens its place";
    if (w >= 110) {
        if (find_focus_) {
            ImGui::SetKeyboardFocusHere();
            find_focus_ = false;
        }
        ImGui::SetNextItemWidth(w);
        if (ImGui::InputTextWithHint("##gfbar", "Find in game", find_q_, sizeof find_q_)) {
            find_q_t_ = ImGui::GetTime();
            if (find_q_[0]) show_find_ = true;
        }
        if (ImGui::IsItemActivated() && find_q_[0]) show_find_ = true;
        find_bar_at_[0] = ImGui::GetItemRectMin().x;
        find_bar_at_[1] = ImGui::GetItemRectMax().y;
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip);
        return;
    }
    if (w >= ImGui::CalcTextSize("Find").x + ImGui::GetStyle().FramePadding.x * 2) {
        if (ImGui::Button("Find###gfbtn")) find_focus_ = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    }
    if (find_focus_) {   // the window's field takes it
        show_find_ = true;
        find_focus_win_ = true;
        find_focus_ = false;
    }
}

void App::win_find() {
    if (!show_find_) return;
    ImGui::SetNextWindowSize(ImVec2(640, 560), ImGuiCond_FirstUseEver);
    if (find_bar_) ImGui::SetNextWindowPos(ImVec2(find_bar_at_[0], find_bar_at_[1] + 4), ImGuiCond_FirstUseEver);   // (S187) under the field
    if (!ImGui::Begin("Find in game###gfind", &show_find_, ImGuiWindowFlags_NoFocusOnAppearing)) {
        ImGui::End();
        return;
    }
    win_esc(show_find_);
    if (!find_bar_) {   // 22.12.2026 (S187, the audit: "two fields with one text"): its own only while the bar has no room for one
        if (find_focus_win_) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##gfq", "Words: an item, a flag, a text, a code, a room (ST10D)...", find_q_, sizeof find_q_))
            find_q_t_ = ImGui::GetTime();
    }
    find_focus_win_ = false;
    if (find_running_.load()) {
        ImGui::TextDisabled("Reading the game: %d / %d rooms", find_n_.load(), find_total_.load());
    } else if (!find_ix_) {
        ImGui::TextDisabled("%s", lib_.ready.load() && fdict_ready_.load() ? "Reading the game..." : "Waiting for the catalog...");
    } else {
        const FindIndex& X = *find_ix_;
        ImGui::TextDisabled("%d rooms, %d script lines, %d texts", (int)X.rooms.size(), (int)X.lines.size(), (int)X.texts.size());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The saved scripts and texts of the rooms (the work folder's over the game's). A row opens its place: "
                                    "a line - the Script page with it, a text - All texts, an item or a code - its table");
        ImGui::SameLine();
        if (ImGui::SmallButton("Read again")) find_stale_ = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Read every room again (after a change saved in a room)");
        if (X.failed || !X.broken.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.25f, 1), "%d not read", X.failed + (int)X.broken.size());
            if (ImGui::IsItemHovered()) {
                std::string t = X.failed ? strfmt("%d rooms of the disc whose script did not read", X.failed) : std::string();
                for (const std::string& b : X.broken) t += (t.empty() ? "" : "\n") + b + " (the game's lines searched there)";
                ImGui::SetTooltip("%s", t.c_str());
            }
        }
    }
    if (!find_msg_.empty()) ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.25f, 1), "%s", find_msg_.c_str());
    ImGui::Separator();
    ImGui::BeginChild("##gfres", ImVec2(0, 0), false);
    if (find_ix_ && find_q_[0] && find_q_done_ == find_q_) {
        if (find_hits_.empty()) ImGui::TextDisabled("%s", "Nothing found");
        int rows = 0;   // few rows with lines: each one open with them
        for (const FindHit& h : find_hits_) rows += h.kind != kFindLine && !h.lines.empty();
        for (int g = 0; g < kFindKinds; g++) {
            int cnt = 0;
            for (const FindHit& h : find_hits_) cnt += h.kind == g;
            if (!cnt && !find_more_[g]) continue;
            if (!ImGui::CollapsingHeader(strfmt("%s (%d)###gfg%d", kGroupName[g], cnt + find_more_[g], g).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
                continue;
            for (int hi = 0; hi < (int)find_hits_.size(); hi++) {
                const FindHit& h = find_hits_[hi];
                if (h.kind != g) continue;
                ImGui::PushID(g * 1000000 + h.id);
                if (g == kFindLine) {
                    if (ImGui::Selectable(find_line_label(h.id, true).c_str())) find_go_line(h.id);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Open the line in the room's Script");
                    ImGui::PopID();
                    continue;
                }
                const bool page = g != kFindEnemy && g != kFindFlag;   // a page of its own (the others: their lines)
                ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_SpanAvailWidth;
                if (page) fl |= ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
                if (h.lines.empty()) fl |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
                if (rows <= 6) fl |= ImGuiTreeNodeFlags_DefaultOpen;
                const bool open = ImGui::TreeNodeEx("##row", fl, "%s", row_text(h.label, 220).c_str());
                if (page && ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) find_go(h);
                if (page && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", g == kFindRoom ? "Open the room" : g == kFindItem ? "Open the Items table at it"
                                            : g == kFindCode ? "Open the Keypad codes table at it" : "Open the text in All texts");
                if (open && !h.lines.empty()) {
                    const int m = std::min((int)h.lines.size(), kCapUnder);
                    for (int k = 0; k < m; k++) {
                        ImGui::PushID(k);
                        if (ImGui::Selectable(find_line_label(h.lines[k], true).c_str())) find_go_line(h.lines[k]);
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Open the line in the room's Script");
                        ImGui::PopID();
                    }
                    if ((int)h.lines.size() > m) ImGui::TextDisabled("%d more lines: add a word or a room (ST10D)", (int)h.lines.size() - m);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (find_more_[g]) ImGui::TextDisabled("%d more: add a word or a room (ST10D)", find_more_[g]);
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

// ---------------------------------------------------------------- --find-probe <dir> (checks)
// With a temporary --base and --mods: the index read (rooms, lines, texts, the texts' lines), then a query of each kind - an item
// with lines, a room's text with the room's name, a room other rooms lead into, a named flag, a keypad code - and a jump from each
// (a line: the Script page with it picked; a text: All texts; a room: its Room tab; a code: its table). find_probe.txt and shots in <dir>
void App::find_probe() {
    if (find_probe_step_ >= 100) return;
    if (find_probe_wait_ > 0) {
        find_probe_wait_--;
        return;
    }
    const fs::path dir = u8path(find_probe_);
    auto log = [&](const std::string& s) { find_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) find_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", find_probe_fail_ ? "RESULT FAIL" : "RESULT OK", find_probe_fail_));
        write_text(dir / "find_probe.txt", find_log_);
        find_probe_step_ = 100;
    };
    auto query = [&](const std::string& q) {   // the hits of q now, and how long they took
        snprintf(find_q_, sizeof find_q_, "%s", q.c_str());
        const auto t0 = std::chrono::steady_clock::now();
        find_run();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        int cnt[kFindKinds] = {};
        for (const FindHit& h : find_hits_) cnt[h.kind]++;
        std::string s;
        for (int g = 0; g < kFindKinds; g++)
            if (cnt[g] || find_more_[g]) s += strfmt("%s%s %d", s.empty() ? "" : ", ", kGroupName[g], cnt[g] + find_more_[g]);
        log(strfmt("query \"%s\": %.1f ms; %s", q.c_str(), ms, s.empty() ? "nothing" : s.c_str()));
        return ms;
    };
    auto hit = [&](int kind, int id) -> const FindHit* {
        for (const FindHit& h : find_hits_)
            if (h.kind == kind && h.id == id) return &h;
        return nullptr;
    };
    show_find_ = true;
    switch (find_probe_step_) {
    case 0: {   // the index
        if (!find_ix_ || find_job_) {
            // 09.11.2026 (S27): by the clock - a hidden window's frames are as fast as they go (4000 of them: 3 s, the catalog
            // and the flags not read yet; the S26 build the same)
            static const auto t0 = std::chrono::steady_clock::now();
            if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(60)) {
                check(false, "the index read within 60 s");
                finish();
            }
            return;
        }
        const FindIndex& X = *find_ix_;
        int with_text = 0, bad_key = 0, linked = 0, named_items = 0;
        for (const FindLine& l : X.lines) {
            with_text += !l.texts.empty();
            named_items += !l.items.empty();
            bad_key += l.key.empty() || (l.key[0] != '@' && l.key[0] != '#') || l.room.empty() || l.sub.empty() || l.phrase.empty();
        }
        for (auto& kv : X.text_lines) linked += !kv.second.empty();
        log(strfmt("index: %d rooms, %d lines, %d texts (%d of the rooms shown by lines), %d flags, %d enemy kinds; %.0f ms; not read %d, broken %d",
                   (int)X.rooms.size(), (int)X.lines.size(), (int)X.texts.size(), linked, (int)X.flag_keys.size(), (int)X.kinds.size(), X.ms,
                   X.failed, (int)X.broken.size()));
        check(X.rooms.size() >= 100 && X.lines.size() >= 5000 && X.texts.size() >= 500, "every room's lines and texts read");
        check(X.failed == 0 && X.broken.empty(), "no room left unread");
        check(bad_key == 0, strfmt("each line has its room, key, event and words (%d without)", bad_key));
        check(with_text >= 100 && linked >= 100, strfmt("lines show the rooms' texts: %d lines, %d texts", with_text, linked));
        check(named_items >= 50 && X.flag_keys.size() >= 100 && !X.kinds.empty(), strfmt("lines name items (%d), flags, enemies", named_items));
        // an item whose name has two words or more, given or checked by lines
        std::string item;
        int item_id = -1;
        for (int id = 1; id < 0x70 && item_id < 0; id++) {
            const std::string nm = item_title(id);
            if (nm.find(' ') == std::string::npos) continue;
            for (const FindLine& l : X.lines)
                if (has(l.items, id)) {
                    item = nm;
                    item_id = id;
                    break;
                }
        }
        if (item_id < 0) {
            check(false, "an item with lines");
            finish();
            return;
        }
        const double wide = query("e");   // a letter of almost every row: the slowest query
        check(wide < 150, strfmt("a one-letter query in %.0f ms", wide));
        const double ms = query(find_lower(item));
        check(ms < 250, strfmt("the hits in %.0f ms", ms));
        const FindHit* h = hit(kFindItem, item_id);
        check(h && !h->lines.empty(), strfmt("Items: %s (%d) with its lines (%d)", item.c_str(), item_id, h ? (int)h->lines.size() : 0));
        bool all_name = h != nullptr;
        if (h)
            for (int li : h->lines) all_name &= has(X.lines[li].items, item_id);
        check(all_name, "each line under it names it");
        if (h) {
            find_probe_line_ = h->lines.empty() ? -1 : h->lines[0];
            if (find_probe_line_ >= 0) log("  its first line: " + find_line_label(find_probe_line_, true));
        }
        find_q_done_ = find_q_;
        snap_path = path_u8(dir / "1_item.png");
        find_probe_step_ = 1;
        find_probe_wait_ = 3;
        break;
    }
    case 1:   // the jump to its first line
        check(find_probe_line_ >= 0 && find_go_line(find_probe_line_), "the line is in its room's script (the Script page picks it)");
        find_probe_step_ = 2;
        find_probe_wait_ = 6;
        break;
    case 2: {
        const FindLine& l = find_ix_->lines[find_probe_line_];
        Loaded* L = sel_.f ? load(sel_.f) : nullptr;
        check(sel_.k == K_SCRIPT && sel_.f && sel_.f->stem == l.room && room_tab_,
              strfmt("Script of %s open in the Room tab (now: %s, page %d)", l.room.c_str(), sel_.f ? sel_.f->stem.c_str() : "-", (int)sel_.k));
        check(L && L->ed.scn_sel == l.key, strfmt("its line %s picked (%s)", l.key.c_str(), L ? L->ed.scn_sel.c_str() : "-"));
        snap_path = path_u8(dir / "2_line.png");
        // a room's text shown by a line, with a long word, searched with the room's name
        const FindIndex& X = *find_ix_;
        int ti = -1;
        std::string word;
        for (int i = 0; i < (int)X.texts.size() && ti < 0; i++) {
            const TextRow& t = X.texts[i];
            auto it = X.text_lines.find(t.id);
            if (t.room.empty() || it == X.text_lines.end() || it->second.empty()) continue;
            std::istringstream ss(find_lower(row_text(font_signs(t.text), 400)));
            std::string w;
            while (ss >> w) {
                if (w.size() < 7 || !std::all_of(w.begin(), w.end(), [](char c) { return c >= 'a' && c <= 'z'; })) continue;
                ti = i;
                word = w;
                break;
            }
        }
        if (ti < 0) {
            check(false, "a room's text with a word of 7 letters, shown by a line");
            finish();
            return;
        }
        const std::string room = X.texts[ti].room;
        query(word + " " + room);
        const FindHit* h = hit(kFindText, ti);
        check(h && !h->lines.empty(), strfmt("Texts: %s with its lines (%d)", X.texts[ti].id.c_str(), h ? (int)h->lines.size() : 0));
        bool here = true;
        for (const FindHit& x : find_hits_) {
            if (x.kind == kFindText) here &= X.texts[x.id].room == room;
            if (x.kind == kFindLine) here &= X.lines[x.id].room == room;
            for (int li : x.lines) here &= X.lines[li].room == room;
        }
        check(here, "the room's name keeps the texts and lines to it");
        find_probe_text_ = X.texts[ti].id;
        if (h) find_go(*h);
        find_probe_step_ = 3;
        find_probe_wait_ = 6;
        break;
    }
    case 3: {
        if ((!tx_loaded_ || !tx_pick_req_.empty()) && find_probe_reads_++ < 3000) return;   // All texts still reading the rooms
        find_probe_reads_ = 0;
        check(sel_folder_ == kPageTexts && tx_pick_ >= 0 && tx_pick_ < (int)tx_rows_.size() && tx_rows_[tx_pick_].id == find_probe_text_,
              strfmt("All texts open with %s picked (%s)", find_probe_text_.c_str(),
                     tx_pick_ >= 0 && tx_pick_ < (int)tx_rows_.size() ? tx_rows_[tx_pick_].id.c_str() : "-"));
        snap_path = path_u8(dir / "3_text.png");
        // a room other rooms lead into
        const FindIndex& X = *find_ix_;
        int ri = -1;
        for (int i = 0; i < (int)X.rooms.size() && ri < 0; i++) {
            const int code = (int)strtol(X.rooms[i].c_str() + 2, nullptr, 16);
            for (const FindLine& l : X.lines)
                if (l.room != X.rooms[i] && has(l.rooms, code)) {
                    ri = i;
                    break;
                }
        }
        if (ri < 0) {
            check(false, "a room named by lines of other rooms");
            finish();
            return;
        }
        query(X.rooms[ri]);
        const FindHit* h = hit(kFindRoom, ri);
        const int code = (int)strtol(X.rooms[ri].c_str() + 2, nullptr, 16);
        bool doors = h && !h->lines.empty();
        if (h)
            for (int li : h->lines) doors &= X.lines[li].room != X.rooms[ri] && has(X.lines[li].rooms, code);
        check(doors, strfmt("Rooms: %s with the lines of other rooms that name it (%d)", X.rooms[ri].c_str(), h ? (int)h->lines.size() : 0));
        if (h) log("  one of them: " + find_line_label(h->lines[0], true));
        find_probe_text_ = X.rooms[ri];
        if (h) find_go(*h);
        find_probe_step_ = 4;
        find_probe_wait_ = 6;
        break;
    }
    case 4: {
        check(room_tab_ && sel_.f && sel_.f->stem == find_probe_text_, strfmt("the room %s open in the Room tab", find_probe_text_.c_str()));
        snap_path = path_u8(dir / "4_room.png");
        // a flag by its name
        const FindIndex& X = *find_ix_;
        int key = -1;
        std::string t;
        for (int k : X.flag_keys) {
            t = flag_title(k);
            if (t.size() >= 8 && t.find(' ') != std::string::npos && t.find('"') == std::string::npos) {
                key = k;
                break;
            }
        }
        if (key < 0) {
            check(false, "a flag with a name");
        } else {
            query(find_lower(row_text(t, 200)));
            const FindHit* h = hit(kFindFlag, key);
            bool lines_ok = h && !h->lines.empty();
            if (h)
                for (int li : h->lines) lines_ok &= has(X.lines[li].flags, key);
            check(lines_ok, strfmt("Flags: \"%s\" (%d/%d) with the lines that set or check it (%d)", t.c_str(), key / 1000, key % 1000,
                                   h ? (int)h->lines.size() : 0));
            query(strfmt("flag %d/%d", key / 1000, key % 1000));
            check(hit(kFindFlag, key) != nullptr, "the same flag by its numbers");
        }
        // a keypad code: the first one a text of the game tells (its note), its note on the row and the lines that show it
        TabState* tc = tab_get("codes");
        if (!tc || tc->now.empty()) {
            check(false, "the Keypad codes table read");
            finish();
            return;
        }
        int ci = -1, with_note = 0;
        for (int i = 0; i < (int)tc->now.size(); i++) {
            const std::string g = i < (int)tc->game.size() ? jstr(tc->game[i], "digits") : std::string();
            bool note = false;
            for (int ti = 0; ti < (int)X.texts.size() && g.size() >= 3 && !note; ti++) note = X.text_hay[ti].find(g) != std::string::npos;
            with_note += note;
            if (note && ci < 0) ci = i;
        }
        log(strfmt("codes: %d, a note in the texts for %d", (int)tc->now.size(), with_note));
        // 09.11.2026 (S27): the keypads (which keypad takes which code) - every one, the first code's room shows it with its line first
        {
            std::string all_kp;
            int zones = 0;
            for (const FindKeypad& k : X.keypads) {
                all_kp += strfmt("%s%s:%d", all_kp.empty() ? "" : " ", k.room.c_str(), k.row);
                zones += k.zone;
            }
            log(strfmt("keypads: %d (%d with a zone): %s", (int)X.keypads.size(), zones, all_kp.c_str()));
            const FindKeypad* k103 = nullptr;
            for (const FindKeypad& k : X.keypads)
                if (k.room == "ST103" && !k103) k103 = &k;
            const bool usa = tc->now.size() == 13;
            if (usa) {
                check(X.keypads.size() >= 9, strfmt("the keypads of the rooms found (%d, 9 wanted)", (int)X.keypads.size()));
                check(k103 && k103->row == 6 && k103->zone && k103->zone_index == 14, "ST103's keypad takes the first code (0426), zone 14");
                query("ST103");
                const FindHit* hk = hit(kFindCode, 6);
                check(hk && k103 && !hk->lines.empty() && hk->lines[0] == k103->line && hk->label.find("keypads ST103") != std::string::npos,
                      "the room ST103 shows its keypad's code with the keypad's line first");
                if (hk) log("  " + row_text(hk->label, 200));
                query("ST101");
                check(hit(kFindCode, 6) == nullptr, "a room of stage 1 without a keypad does not show the keypad codes");
            }
        }
        if (ci < 0) ci = 0;
        const std::string d = jstr(tc->now[ci], "digits");
        bool ci_kp = false;
        for (const FindKeypad& k : X.keypads) ci_kp |= k.row == ci;
        if (!ci_kp) {   // a room of its stage shows it (a keypad's code: its rooms, checked above)
            std::string st = jstr(tc->now[ci], "where"), rm;
            st = st.substr(0, st.find(','));
            for (const std::string& r : X.rooms)
                if (r.size() == st.size() + 2 && r.compare(0, st.size(), st) == 0) {
                    rm = r;
                    break;
                }
            if (!rm.empty()) {
                query(rm);
                check(hit(kFindCode, ci) != nullptr, strfmt("the room %s shows the codes of its stage (%s)", rm.c_str(), d.c_str()));
            }
        }
        query(d);
        const FindHit* h = hit(kFindCode, ci);
        check(h != nullptr, strfmt("Keypad codes: %s", d.c_str()));
        if (h) log(strfmt("  %s; %d lines show the note", row_text(h->label, 200).c_str(), (int)h->lines.size()));
        if (with_note) check(h && h->label.find("note: ") != std::string::npos, "the code's row names its note");
        if (h) find_go(*h);
        find_probe_text_ = d;
        find_probe_step_ = 5;
        find_probe_wait_ = 6;
        break;
    }
    case 5: {
        check(sel_.k == K_CODES, "the Keypad codes table open");
        snap_path = path_u8(dir / "5_code.png");
        // the code again for the last shot (its row with its note and the lines that show it)
        snprintf(find_q_, sizeof find_q_, "%s", find_probe_text_.c_str());
        find_q_t_ = 0;
        find_q_done_ = "\x01";
        finish();
        break;
    }
    default: break;
    }
}

}  // namespace dc
