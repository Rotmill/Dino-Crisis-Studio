// All texts (31.10.2026; player decision 10.10.2026: "translations in one file: all texts into a table (CSV) and back"): every
// text of the game on one page - of the rooms and of the game program - with a filter, the editor of the picked one, Export CSV
// and Import CSV (texts_csv.h). Save to mods writes texts.json of the rooms and of the program (the work folder), then Convert all.
#include <imgui.h>

#include <algorithm>

#include "i18n.h"
#include "ui.h"

namespace dc {

static int str_resize(ImGuiInputTextCallbackData* d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        std::string* s = (std::string*)d->UserData;
        s->resize((size_t)d->BufTextLen);
        d->Buf = (char*)s->c_str();
    }
    return 0;
}

static void center_text(const char* s) {
    ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (av.x - ts.x) * 0.5f, ImGui::GetCursorPosY() + av.y * 0.45f));
    ImGui::TextDisabled("%s", s);
}

static std::string lower_ascii(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

static const char* kFontHelp = "The game font has A-Z a-z 0-9 space . , ' \" : - ! ?  Other glyphs of the font: {#N}; a new line: Enter.";
static const char* kFontHelpRu = "В шрифте игры есть A-Z a-z 0-9 пробел . , ' \" : - ! ?  Другие знаки шрифта: {#N}; новая строка: Enter.";

void App::texts_start() {
    if (tx_job_ || tx_ready_.load() || !disc_.is_open()) return;
    const fs::path img = disc_.image_path;
    tx_done_ = 0;
    tx_total_ = 0;
    tx_job_ = std::make_unique<std::thread>([this, img] {
        Disc d;   // its own handle on the image: the UI keeps reading with disc_
        std::string err;
        std::vector<TextRow> rows;
        if (d.open(img, err)) texts_collect_rooms(d, rows, &tx_done_, &tx_total_);
        std::lock_guard<std::mutex> lk(tx_mu_);
        tx_job_rows_ = std::move(rows);
        tx_ready_ = true;
    });
}

void App::texts_reset() {
    if (tx_job_ && tx_job_->joinable()) tx_job_->join();
    tx_job_.reset();
    tx_ready_ = false;
    tx_loaded_ = false;
    tx_rows_.clear();
    tx_saved_.clear();
    tx_job_rows_.clear();
    tx_work_.clear();
    tx_pick_ = -1;
    tx_focus_ = -1;   // 02.11.2026 (4.2 rest, b2b fixes)
    tx_msg_.clear();
    tx_import_ = TextsImport();
    tx_hist_now_.clear();
    tx_undo_.clear();
    tx_redo_.clear();
    tx_hist_next_.clear();
}

bool App::texts_ready() {
    if (tx_loaded_) return true;
    if (!tx_ready_.load()) {
        texts_start();
        return false;
    }
    if (tx_job_ && tx_job_->joinable()) tx_job_->join();
    tx_job_.reset();
    {
        std::lock_guard<std::mutex> lk(tx_mu_);
        tx_rows_ = std::move(tx_job_rows_);
    }
    texts_collect_program(tx_rows_);   // the program image lives in the UI thread (load_exe)
    tx_loaded_ = true;
    texts_reload();
    return true;
}

void App::texts_reload() {
    const fs::path work = set_.mods.empty() ? fs::path() : work_root();
    tx_live_on_.clear();   // (S71) the rows are read again: a room that owns its texts gives them at the next look
    tx_live_n_ = 0;
    std::vector<std::string> broken;
    texts_read_mods(work, tx_rows_, &broken);
    tx_saved_.clear();
    for (auto& r : tx_rows_) tx_saved_.push_back(r.text);
    tx_work_ = work;
    if (!broken.empty())
        tx_msg_ = std::string(T("Does not read as JSON (left as it is): ", "Не читается как JSON (оставлен как есть): ")) + broken[0] +
                  (broken.size() > 1 ? strfmt(" +%d", (int)broken.size() - 1) : std::string());
    // 01.11.2026: the history of the page starts over when the texts read are not the ones it holds
    bool same = tx_hist_now_.size() == tx_rows_.size();
    for (size_t k = 0; same && k < tx_rows_.size(); k++) same = tx_rows_[k].text == tx_hist_now_[k];
    if (!same) {
        tx_hist_now_.clear();
        for (auto& r : tx_rows_) tx_hist_now_.push_back(r.text);
        tx_undo_.clear();
        tx_redo_.clear();
    }
}

// 01.11.2026 (player: "Ctrl+Z undoes every action in turn"): the page's change, once settled (no field typed in, the mouse let
// go), is a step of the one history (ui_history.cpp) - the rows it changed, their texts before and after; force - settled or not
// (Undo / Redo, the page left)
void App::texts_history(bool force) {
    if (!tx_loaded_) return;
    const bool page = !sel_.f && sel_folder_ == kPageTexts;
    const bool left = tx_hist_page_ && !page;
    tx_hist_page_ = page;
    if (left) texts_live_sync();   // (S71) a row of a room changed here and not looked at yet goes to its room
    if (left) tx_back_ = TxBack();   // 02.11.2026 (4.2 rest, b2b fixes): its "< Back to" is for the trip from the script only
    if (tx_hist_now_.size() != tx_rows_.size()) {   // read without texts_reload: the history starts here
        tx_hist_now_.clear();
        for (auto& r : tx_rows_) tx_hist_now_.push_back(r.text);
        tx_undo_.clear();
        tx_redo_.clear();
        return;
    }
    if (!force && !left && (!page || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left))) return;
    TextStep s;
    for (size_t k = 0; k < tx_rows_.size(); k++)
        if (tx_rows_[k].text != tx_hist_now_[k]) {
            s.rows.push_back((int)k);
            s.before.push_back(tx_hist_now_[k]);
            s.after.push_back(tx_rows_[k].text);
            tx_hist_now_[k] = tx_rows_[k].text;
        }
    if (s.rows.empty()) return;
    s.what = !tx_hist_next_.empty() ? tx_hist_next_
             : s.rows.size() == 1 ? T("Text ", "текст ") + tx_rows_[s.rows[0]].id
                                  : strfmt(T("%d texts", "тексты: %d"), (int)s.rows.size());
    tx_hist_next_.clear();
    const double t = ImGui::GetTime();
    if (tx_hist_t_ >= 0 && t - tx_hist_t_ < 0.4 && !tx_undo_.empty() && tx_undo_.back().serial == hist_serial_ && tx_undo_.back().rows == s.rows) {
        tx_undo_.back().after = s.after;   // the same texts again right after: that step
    } else {
        s.serial = ++hist_serial_;
        tx_undo_.push_back(std::move(s));
        if (tx_undo_.size() > 200) tx_undo_.erase(tx_undo_.begin());
    }
    tx_hist_t_ = t;
    hist_drop_redo();
}

// 16.11.2026 (S71, the audit's B14): this page is the one editor of a room's texts. A room in memory whose texts are changed and
// not saved there (a message's form of its Script; a step of its history) owns them: its rows here are the room's own texts - a
// change of either side since the last look goes to the other (both changed: the room's stays), the room's history has the
// steps, this page's own history none. At the first look a row changed here and not saved goes into the room, unless the room
// changed that text itself. The room saved, or as saved again, or gone from memory: its rows are what the folder holds.
// Called before the page is drawn, when it is left and before its Save
void App::texts_live_sync() {
    if (!tx_loaded_) return;
    if (tx_live_on_.size() != tx_rows_.size()) {
        tx_live_on_.assign(tx_rows_.size(), 0);
        tx_live_last_.assign(tx_rows_.size(), std::string());
        tx_live_n_ = 0;
    }
    std::map<std::string, Loaded*> live, loaded;
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        if (!L.c.is_room || !L.c.file || !L.ed.loaded || !L.ed.hist_on) continue;
        loaded[L.c.file->stem] = &L;
        if (L.ed.dirty_texts) live[L.c.file->stem] = &L;
    }
    std::vector<Loaded*> changed;
    if (!live.empty() || tx_live_n_ > 0)
        for (size_t k = 0; k < tx_rows_.size(); k++) {
            TextRow& r = tx_rows_[k];
            if (r.room.empty()) continue;
            auto it = live.find(r.room);
            if (it == live.end()) {
                if (!tx_live_on_[k]) continue;
                tx_live_on_[k] = 0;   // its room does not own it any more: the row as the folder holds it
                tx_live_n_--;
                auto lt = loaded.find(r.room);
                if (lt != loaded.end() && r.index >= 0 && (size_t)r.index < lt->second->ed.texts.size()) {
                    r.text = lt->second->ed.texts[(size_t)r.index];   // saved, or as saved again
                    if (k < tx_saved_.size()) tx_saved_[k] = r.text;
                } else if (k < tx_saved_.size()) r.text = tx_saved_[k];
                if (k < tx_hist_now_.size()) tx_hist_now_[k] = r.text;
                continue;
            }
            RoomEdit& E = it->second->ed;
            const size_t i = (size_t)r.index;
            if (r.index < 0 || i >= E.texts.size()) continue;
            if (!tx_live_on_[k]) {   // the first look
                const bool page_own = k < tx_saved_.size() && r.text != tx_saved_[k];
                const bool room_own = !E.saved.texts || i >= E.saved.texts->size() || E.texts[i] != (*E.saved.texts)[i];
                if (page_own && !room_own) {
                    E.texts[i] = r.text;
                    changed.push_back(it->second);
                } else r.text = E.texts[i];
                tx_live_on_[k] = 1;
                tx_live_n_++;
            } else {
                const bool room_ch = E.texts[i] != tx_live_last_[k], page_ch = r.text != tx_live_last_[k];
                if (page_ch && !room_ch) {
                    E.texts[i] = r.text;
                    changed.push_back(it->second);
                } else if (room_ch) r.text = E.texts[i];
            }
            tx_live_last_[k] = E.texts[i];
            if (k < tx_hist_now_.size()) tx_hist_now_[k] = r.text;   // no step of this page's own: the room's history has it
        }
    for (Loaded* L : changed) {
        L->ed.dirty_texts = true;
        L->ed.scn_tkey.clear();   // a message's form of its Script reads the text again
        if (std::find(tx_live_flush_.begin(), tx_live_flush_.end(), L->c.file) == tx_live_flush_.end()) tx_live_flush_.push_back(L->c.file);
    }
    // what this page changed in a room is a step of the room's history, once settled (no field typed in, the mouse let go)
    if (!tx_live_flush_.empty() && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        for (const DiscFile* f : tx_live_flush_) {
            auto it = cache_.find(f);
            if (it == cache_.end() || !it->second->ed.loaded || !it->second->ed.hist_on) continue;
            const Kind was = it->second->ed.hist_k;
            it->second->ed.hist_k = K_TEXTS;   // Undo shows this page with the room's filter
            room_flush(*it->second);
            it->second->ed.hist_k = was;
        }
        tx_live_flush_.clear();
    }
}

// (checks) DCME_PROBE_TEXTS_LIVE in a --shot run with --select <room> --item script and a mods folder of its own: the room's
// first text changed in the room (as a message's form does), All texts with the room's filter shows it, the row changed here -
// the room has it, Save - the room and the row saved, the folder's texts.json with it. <shot>.texts_live.txt
void App::texts_live_probe() {
    static int step = 0, at = 0, row = -1;
    static const DiscFile* f0 = nullptr;
    static std::string log, orig;
    if (step >= 100) return;
    auto say = [&](const std::string& t) {
        log += t + "\n";
        write_text(u8path(shot_path + ".texts_live.txt"), log);
    };
    const int f = frame_no - at;
    auto next = [&](int to) {
        step = to;
        at = frame_no;
    };
    auto fail = [&](const std::string& t) {
        say("RESULT FAIL: " + t);
        next(100);
    };
    if (frame_no > 6000) return fail("timed out at step " + std::to_string(step));
    auto room = [&]() -> Loaded* {
        auto it = f0 ? cache_.find(f0) : cache_.end();
        return it != cache_.end() && it->second->ed.loaded && it->second->ed.hist_on ? it->second.get() : nullptr;
    };
    if (step == 0 && frame_no >= 60 && sel_.f) {
        f0 = sel_.f;
        Loaded* L = room();
        if (!L || L->ed.texts.empty()) return;
        orig = L->ed.texts[0];
        L->ed.texts[0] = orig + "X";
        L->ed.dirty_texts = true;
        room_flush(*L);
        say(strfmt("%s: its text 0 changed in the room - unsaved %d, steps %d", f0->stem.c_str(), (int)L->ed.dirty_texts, (int)L->ed.undo.size()));
        next(1);
    } else if (step == 1 && f >= 5) {
        select(Sel{f0, K_TEXTS, -1, -1});   // as the Room tab's Texts
        say(strfmt("the room's Texts picked: %s, the room's filter \"%s\"", !sel_.f && sel_folder_ == kPageTexts ? "All texts" : "NOT All texts", tx_room_.c_str()));
        next(2);
    } else if (step == 2 && f >= 10 && tx_loaded_) {
        Loaded* L = room();
        if (!L) return fail("the room left the memory");
        for (size_t k = 0; k < tx_rows_.size() && row < 0; k++)
            if (tx_rows_[k].room == f0->stem && tx_rows_[k].index == 0) row = (int)k;
        if (row < 0) return fail("no row of the room's text 0");
        const bool ok = tx_rows_[(size_t)row].text == orig + "X";
        say(strfmt("%s the row shows the room's unsaved text (\"...%s\")", ok ? "OK  " : "FAIL",
                   tx_rows_[(size_t)row].text.size() > 6 ? tx_rows_[(size_t)row].text.substr(tx_rows_[(size_t)row].text.size() - 6).c_str() : tx_rows_[(size_t)row].text.c_str()));
        if (!ok) return fail("the row is not the room's");
        tx_rows_[(size_t)row].text += "Y";   // as the page's field does
        next(3);
    } else if (step == 3 && f >= 10) {
        Loaded* L = room();
        if (!L) return fail("the room left the memory");
        const bool ok = L->ed.texts[0] == orig + "XY" && L->ed.dirty_texts;
        say(strfmt("%s the row changed here: the room has it %d, unsaved %d, steps %d (\"%s\")", ok ? "OK  " : "FAIL", (int)(L->ed.texts[0] == orig + "XY"),
                   (int)L->ed.dirty_texts, (int)L->ed.undo.size(), L->ed.undo.empty() ? "" : L->ed.undo.back().what.c_str()));
        if (!ok) return fail("the room did not get the row");
        save_all(false);
        next(4);
    } else if (step == 4 && f >= 20 && !job_) {
        Loaded* L = room();
        if (!L) return fail("the room left the memory");
        std::string in_file;
        Bytes fb;
        const json j = read_file(room_mods_dir(*f0) / "texts.json", fb) ? json::parse(fb.begin(), fb.end(), nullptr, false) : json();
        if (j.is_object() && j.count("texts"))
            for (auto& t : j["texts"])
                if (t.value("index", -1) == 0 && t.count("text")) in_file = t["text"].get<std::string>();
        const std::string want = orig + "XY";
        const bool ok = !L->ed.dirty_texts && L->ed.texts[0] == want && tx_rows_[(size_t)row].text == want && tx_saved_[(size_t)row] == want && in_file == want &&
                        !texts_dirty();
        say(strfmt("%s after Save: the room unsaved %d, the room's text %d, the row %d, the row as saved %d, texts.json %d, All texts unsaved %d",
                   ok ? "OK  " : "FAIL", (int)L->ed.dirty_texts, (int)(L->ed.texts[0] == want), (int)(tx_rows_[(size_t)row].text == want),
                   (int)(tx_saved_[(size_t)row] == want), (int)(in_file == want), (int)texts_dirty()));
        say(ok ? "RESULT OK" : "RESULT FAIL");
        next(100);
    }
}

void App::texts_step(bool undo) {
    std::vector<TextStep>& from = undo ? tx_undo_ : tx_redo_;
    if (from.empty()) return;
    TextStep s = std::move(from.back());
    from.pop_back();
    const std::vector<std::string>& v = undo ? s.before : s.after;
    for (size_t i = 0; i < s.rows.size(); i++)
        if (s.rows[i] < (int)tx_rows_.size() && s.rows[i] < (int)tx_hist_now_.size()) tx_rows_[s.rows[i]].text = tx_hist_now_[s.rows[i]] = v[i];
    if (sel_.f || sel_folder_ != kPageTexts) pick_folder(kPageTexts);   // the page in sight, the (first) row picked
    if (!s.rows.empty()) {
        tx_pick_ = s.rows[0];
        tx_scroll_ = true;
    }
    tx_msg_ = (undo ? T("Undone: ", "Отменено: ") : T("Redone: ", "Повторено: ")) + s.what;
    tx_hist_t_ = -1;
    (undo ? tx_redo_ : tx_undo_).push_back(std::move(s));
}

bool App::texts_dirty() const {
    for (size_t k = 0; k < tx_rows_.size() && k < tx_saved_.size(); k++)
        if (tx_rows_[k].text != tx_saved_[k]) return true;
    return false;
}

bool App::texts_save(bool build) {
    if (set_.mods.empty() && !choose_mods()) return false;   // the game's mods folder
    texts_live_sync();   // (S71) the rows of the rooms that own their texts: as the rooms have them now (no older text is written)
    for (size_t k = 0; k < tx_rows_.size(); k++) {
        const TextRow& r = tx_rows_[k];
        if (r.text == r.game || (k < tx_saved_.size() && r.text == tx_saved_[k])) continue;
        std::vector<uint16_t> codes;
        std::string e;
        if (!encode_text(r.text, codes, e)) {
            tx_msg_ = strfmt(T("Not saved: %s: %s", "Не сохранено: %s: %s"), r.id.c_str(), e.c_str());
            tx_pick_ = (int)k;
            tx_scroll_ = true;
            return false;
        }
    }
    const fs::path work = work_root();
    std::vector<std::string> lines;
    std::string err;
    if (!texts_write_mods(work, tx_rows_, lines, err)) {
        tx_msg_ = std::string(T("Not saved: ", "Не сохранено: ")) + err;
        return false;
    }
    // what the folder holds now (a file that does not read keeps its rows unsaved)
    std::vector<TextRow> now = tx_rows_;
    texts_read_mods(work, now);
    for (size_t k = 0; k < now.size() && k < tx_saved_.size(); k++) tx_saved_[k] = now[k].text;
    tx_work_ = work;
    // the room editors in memory: their texts from the files again (texts changed there and not saved stay)
    for (auto& kv : cache_) {
        Loaded& L = *kv.second;
        if (L.ed.loaded && !L.ed.dirty_texts && L.c.is_room) reload_room_texts(L);
    }
    if (lines.empty()) {
        tx_msg_ = T("Nothing to save: the mods folder has these texts", "Сохранять нечего: в папке mods эти тексты");
        return true;
    }
    tx_msg_ = build ? strfmt(T("Saved: %d file(s), building...", "Сохранено файлов: %d, сборка..."), (int)lines.size())
                    : strfmt(T("Saved: %d file(s)", "Сохранено файлов: %d"), (int)lines.size());
    for (auto& l : lines)
        if (l.find("does not read") != std::string::npos) tx_msg_ += "  " + l;
    if (build) start_convert();
    return true;
}

void App::texts_import(const std::string& path) {
    Bytes b;
    if (!read_file(u8path(path), b)) {
        tx_msg_ = std::string(T("Cannot read ", "Не читается ")) + path;
        return;
    }
    std::string err;
    if (!texts_from_csv(std::string(b.begin(), b.end()), tx_rows_, tx_import_, err)) {
        tx_msg_ = std::string(T("Not read: ", "Не прочитано: ")) + err;
        return;
    }
    const TextsImport& r = tx_import_;
    tx_msg_ = strfmt(T("%s: changed %d, as before %d, empty %d, not taken %d, no such id %d",
                       "%s: изменено %d, как было %d, пустых %d, не взято %d, нет такого id %d"),
                     path_u8(u8path(path).filename()).c_str(), r.changed, r.same, r.empty, r.bad, r.unknown);
    if (r.changed) {
        tx_msg_ += T(". Look them over and Save", ". Просмотри и нажми Save");
        tx_changed_only_ = true;
        tx_hist_next_ = T("Import ", "Загрузка: ") + path_u8(u8path(path).filename());   // one step (Ctrl+Z takes it all back)
    }
}

// 02.11.2026 (4.2 rest, b2b_wording, finding 24): Edit in All texts of the Script view - the page read again from the work folder
// unless it holds edits of its own (as the tree's leaf), the row picked (its editor). 02.11.2026 (b2b fixes): the filter and
// Changed only stay as the modder set them; the row is in view under them until one changes (tx_focus_)
void App::texts_jump(const std::string& id) {
    pick_folder(kPageTexts);
    if (tx_loaded_ && !texts_dirty()) texts_reload();   // a room editor may have saved texts since
    tx_pick_req_ = id;
    if (!tx_room_.empty()) {   // 08.11.2026 (S22e): one room shown - the row's room (a text of the program: every text)
        const size_t s = id.find('/');
        const std::string rm = s == std::string::npos ? std::string() : id.substr(0, s);
        tx_room_ = rm == "main" || rm == "system" ? std::string() : rm;
    }
}

// 08.11.2026 (audit): All texts with a filter set - the Codes sheet's Note (the texts that tell a code); Changed only off
void App::texts_find(const std::string& s) {
    pick_folder(kPageTexts);
    if (tx_loaded_ && !texts_dirty()) texts_reload();   // a room editor may have saved texts since
    snprintf(tx_flt_, sizeof tx_flt_, "%s", s.c_str());
    tx_changed_only_ = false;
    tx_focus_ = -1;
    tx_room_.clear();
}

// 08.11.2026 (S22e, D8: "the room's texts = All texts with a filter"): All texts with this room's texts only (the Room tab's Texts);
// the bar's "Room ST..." takes the room off. The page read again unless it holds edits of its own; the filter and Changed only off
void App::texts_room(const DiscFile* f) {
    if (!f) return;
    pick_folder(kPageTexts);
    if (tx_loaded_ && !texts_dirty()) texts_reload();   // a room editor may have saved texts since
    tx_room_ = f->stem;
    tx_flt_[0] = 0;
    tx_changed_only_ = false;
    tx_focus_ = -1;
    room_tab_ = true;
    room_tab_f_ = f;
}

// the texts that hold s, the game's or as edited (-1: the texts are still read); counted again at most once a second
int App::texts_with(const std::string& s) {
    static std::map<std::string, std::pair<double, int>> seen;
    if (s.empty() || !texts_ready()) return -1;
    const double now = ImGui::GetTime();
    auto it = seen.find(s);
    if (it != seen.end() && now - it->second.first < 1.0) return it->second.second;
    int n = 0;
    for (const TextRow& r : tx_rows_) n += r.game.find(s) != std::string::npos || r.text.find(s) != std::string::npos;
    seen[s] = {now, n};
    return n;
}

void App::view_all_texts() {
    if (!texts_ready()) {
        center_text(strfmt(T("Reading the texts of the rooms... %d / %d", "Читаю тексты комнат... %d / %d"), tx_done_.load(), tx_total_.load()).c_str());
        return;
    }
    const fs::path work = set_.mods.empty() ? fs::path() : work_root();
    if (work != tx_work_ && !texts_dirty()) texts_reload();   // another mods folder or package
    texts_live_sync();   // 16.11.2026 (S71): the rows of the rooms that own their texts (not saved there) - the rooms' own
    if (!tx_import_req_.empty()) {   // --texts-import (checks)
        texts_import(tx_import_req_);
        tx_import_req_.clear();
    }
    if (!tx_pick_req_.empty()) {   // --texts-pick (checks)
        for (size_t k = 0; k < tx_rows_.size(); k++)
            if (tx_rows_[k].id == tx_pick_req_) { tx_pick_ = tx_focus_ = (int)k; tx_scroll_ = true; }
        tx_pick_req_.clear();
    }
    const ImGuiStyle& st = ImGui::GetStyle();
    // ---- the bar: filter, Changed only; Export CSV, Import CSV (08.11.2026, S17: Save, Undo and Redo - the header's)
    // 02.11.2026 (4.2 rest, b2b fixes): Edit in All texts came from a script line - back to it, its event and the view as they
    // were (Alt+Left, the mouse's back button), as Texture here's Back
    if (tx_back_.to.f) {
        const bool key = !ImGui::GetIO().WantTextInput && (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_LeftArrow) || ImGui::IsMouseClicked(3));
        if (ImGui::Button(strfmt(T("< Back to %s###txback", "< Назад в %s###txback"), tx_back_.to.f->stem.c_str()).c_str()) || key) {
            const TxBack b = tx_back_;
            tx_back_ = TxBack();
            keep_view_next_ = true;
            select(b.to);
            if (Loaded* L = load(b.to.f)) {
                L->ed.scn_ev = b.ev;
                L->ed.scn_sel = b.line;
            }
            scn_scroll_ = true;
            return;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The script line it came from (Alt+Left)", "Строка скрипта, с которой перешли (Alt+Влево)"));
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(280);
    if (ImGui::InputTextWithHint("##txf", T("Filter: room, text, id", "Фильтр: комната, текст, id"), tx_flt_, sizeof tx_flt_)) tx_focus_ = -1;
    if (!tx_room_.empty()) {   // 08.11.2026 (S22e, D8): one room's texts (the Room tab's Texts); a click - every text
        ImGui::SameLine();
        if (ImGui::Button(strfmt("Room %s  x###txroom", tx_room_.c_str()).c_str())) {
            tx_room_.clear();
            tx_focus_ = -1;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Only the texts of this room. A click: every text of the game");
    }
    ImGui::SameLine();
    if (checkbox(T("Changed only", "Только изменённые"), &tx_changed_only_)) tx_focus_ = -1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Texts unlike the game's", "Тексты, которые не как в игре"));
    {   // 08.11.2026 (S18, D11): the texts of codes only (voiced lines: the voice speaks, the box shows nothing) behind a tick
        int ncodes = 0;
        for (const TextRow& r : tx_rows_) ncodes += (tx_room_.empty() || r.room == tx_room_) && text_codes_only(r.game);
        ImGui::SameLine();
        if (checkbox(strfmt("Code-only rows (%d)###txcodes", ncodes).c_str(), &tx_codes_)) tx_focus_ = -1;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Texts of the game's codes and spaces only (voiced lines, pauses): shown with this tick, under a filter or when changed");
    }
    const char* bx = T("Export CSV...", "Выгрузить CSV...");
    const char* bi = T("Import CSV...", "Загрузить CSV...");
    auto bw = [&](const char* s) { return ImGui::CalcTextSize(s, nullptr, true).x + st.FramePadding.x * 2; };
    const float right = ImGui::GetWindowContentRegionMax().x;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right - bw(bx) - bw(bi) - st.ItemSpacing.x));
    if (ImGui::Button(bx)) {
        const std::string start = !set_.texts_csv.empty() ? set_.texts_csv : set_.mods.empty() ? std::string() : path_u8(work_root());
        const std::string p = pick_csv_dialog(win_, true, start);
        if (!p.empty()) {
            if (write_text(u8path(p), texts_to_csv(tx_rows_))) {
                set_.texts_csv = p;
                save_settings();
                tx_msg_ = strfmt(T("%d texts in %s", "Текстов: %d, в %s"), (int)tx_rows_.size(), path_u8(u8path(p).filename()).c_str());
            } else {
                tx_msg_ = std::string(T("Cannot write ", "Не пишется ")) + p;
            }
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Every text into a table (UTF-8): id, game, text. Change the text column in Excel, LibreOffice or Google "
                                  "Sheets, then Import CSV.",
                                  "Все тексты в таблицу (UTF-8): id, game, text. Меняй колонку text в Excel, LibreOffice или Google "
                                  "Sheets, потом Import CSV."));
    ImGui::SameLine();
    if (ImGui::Button(bi)) {
        const std::string start = !set_.texts_csv.empty() ? set_.texts_csv : set_.mods.empty() ? std::string() : path_u8(work_root());
        const std::string p = pick_csv_dialog(win_, false, start);
        if (!p.empty()) {
            set_.texts_csv = p;
            save_settings();
            texts_import(p);
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The text column of a table onto the texts, by id. An empty cell leaves the text as it is. The texts "
                                  "change here; Save writes them.",
                                  "Колонка text таблицы на тексты, по id. Пустая ячейка оставляет текст как есть. Тексты меняются "
                                  "здесь; Save записывает их."));
    if (!tx_msg_.empty()) ImGui::TextDisabled("%s", tx_msg_.c_str());
    if (!tx_import_.notes.empty()) {
        if (ImGui::TreeNode("##notes", "%s", strfmt(T("Rows not taken: %d", "Не взятые строки: %d"), tx_import_.bad + tx_import_.unknown).c_str())) {
            // 30.11.2026 (S94, the player: "windows with lists must stretch... so the whole list shows"): its bottom edge drags the
            // rows not taken taller or lower (at first as before, at most 6 rows)
            const float nr = ImGui::GetTextLineHeightWithSpacing();
            const float nh = list_h("txnotes", nr * ((float)tx_import_.notes.size() + 0.5f), nr * 6);
            const ImVec2 n0 = ImGui::GetCursorScreenPos();
            const float nw = ImGui::GetContentRegionAvail().x;
            ImGui::BeginChild("notes", ImVec2(0, nh));
            for (auto& n : tx_import_.notes) ImGui::TextUnformatted(n.c_str());
            ImGui::EndChild();
            list_grip("txnotes", n0.x, n0.y + nh, nw, nh);
            ImGui::TreePop();
        }
    }
    // ---- rows under the filter
    const std::string flt = lower_ascii(tx_flt_);
    std::vector<int> vis;
    vis.reserve(tx_rows_.size());
    for (size_t k = 0; k < tx_rows_.size(); k++) {
        const TextRow& r = tx_rows_[k];
        if ((int)k == tx_focus_) {   // 02.11.2026 (4.2 rest, b2b fixes): the row Edit in All texts went to
            vis.push_back((int)k);
            continue;
        }
        if (!tx_room_.empty() && r.room != tx_room_) continue;   // 08.11.2026 (S22e): one room's texts
        if (tx_changed_only_ && r.text == r.game && (k >= tx_saved_.size() || r.text == tx_saved_[k])) continue;
        if (!tx_codes_ && flt.empty() && r.text == r.game && text_codes_only(r.game)) continue;   // 08.11.2026 (S18, D11)
        if (!flt.empty() && lower_ascii(r.id).find(flt) == std::string::npos && lower_ascii(r.game).find(flt) == std::string::npos &&
            lower_ascii(r.text).find(flt) == std::string::npos)
            continue;
        vis.push_back((int)k);
    }
    tx_vis_n_ = (int)vis.size();
    const bool picked = tx_pick_ >= 0 && tx_pick_ < (int)tx_rows_.size();
    const float ed_h = picked ? ImGui::GetTextLineHeightWithSpacing() * 9 + ImGui::GetFrameHeightWithSpacing() : 0;
    float tab_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - ed_h);
    // 30.11.2026 (S94, the player: "windows with lists must stretch... as I like"): a text picked - the edge between the table and
    // the editor under it drags the table taller or lower (the editor takes the rest, a few lines at least), a double click: its own
    const ImVec2 tt0 = ImGui::GetCursorScreenPos();
    const float ttw = ImGui::GetContentRegionAvail().x;
    if (picked) {
        tab_h = std::clamp(list_h("alltexts", tab_h, tab_h), 80.0f,
                           std::max(80.0f, ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing() * 3 - ImGui::GetFrameHeightWithSpacing() * 2));
        list_last_["alltexts"] = tab_h;   // its height as drawn (--grow-probe)
    }
    if (vis.empty()) {
        ImGui::BeginChild("txempty", ImVec2(0, tab_h));
        center_text(T("Nothing under the filter", "Под фильтром ничего"));
        ImGui::EndChild();
    } else if (ImGui::BeginTable("alltexts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV, ImVec2(0, tab_h))) {
        ImGui::TableSetupColumn(T("Where", "Где"), ImGuiTableColumnFlags_WidthFixed, 70);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 44);
        ImGui::TableSetupColumn(T("Game", "Игра"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(T("Text", "Текст"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        int pick_pos = -1;
        if (picked && tx_scroll_)
            for (size_t i = 0; i < vis.size(); i++) if (vis[i] == tx_pick_) pick_pos = (int)i;
        ImGuiListClipper clip;
        clip.Begin((int)vis.size());
        if (pick_pos >= 0) clip.IncludeItemByIndex(pick_pos);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                const int k = vis[i];
                const TextRow& r = tx_rows_[k];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(k);
                const std::string where = r.room.empty() ? r.pool : r.room;
                if (ImGui::Selectable(where.c_str(), k == tx_pick_, ImGuiSelectableFlags_SpanAllColumns)) tx_pick_ = k;
                if (i == pick_pos) {
                    ImGui::SetScrollHereY(0.5f);
                    tx_scroll_ = false;
                }
                ImGui::PopID();
                ImGui::TableNextColumn();
                const bool unsaved = k < (int)tx_saved_.size() && r.text != tx_saved_[k];
                if (unsaved) ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "%d*", r.index);
                else ImGui::TextDisabled("%d", r.index);
                // 02.11.2026 (4.2 rest, b2b fixes): the font's codes as their signs, as the script's lines show them (the editor
                // under the table keeps the codes)
                // 08.11.2026 (S18, D11): one look of a text - the codes as boxes (the mouse on one says what it does), a new line as
                // a pilcrow; the game's dim, the text bright (it was the other way round), orange - changed
                ImGui::TableNextColumn();
                text_rich(r.game, ImGui::GetColorU32(ImGuiCol_TextDisabled), true);
                ImGui::TableNextColumn();
                text_rich(r.text, r.text != r.game ? ImGui::GetColorU32(ImVec4(1, 0.7f, 0.3f, 1)) : ImGui::GetColorU32(ImGuiCol_Text), true);
            }
        ImGui::EndTable();
    }
    if (!picked) return;
    list_grip("alltexts", tt0.x, tt0.y + tab_h, ttw, tab_h);
    // ---- the picked text: the game's (to copy) and the editor
    TextRow& r = tx_rows_[tx_pick_];
    // 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): the picked text onto the clipboard and back
    // (in the field the keys are the field's own)
    {
        char want = 0;
        if (act_req_ == 'C' || act_req_ == 'V') { want = act_req_; act_req_ = 0; }
        else if (!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) &&
                 editor_keys()) {   // 01.11.2026 (item 21 review): not behind the Cheats window
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) want = 'C';
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) want = 'V';
        }
        if (want == 'C') {
            ImGui::SetClipboardText(r.text.c_str());
            clip_frame_ = -1;   // the Studio's clipboard is read again
            tx_msg_ = strfmt(T("Copied: text %s", "Скопирован текст %s"), r.id.c_str());
        } else if (want == 'V') {
            const char* p = ImGui::GetClipboardText();
            std::string s = p ? p : "";
            s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
            if (s.empty() || s.find("\"dcme_clipboard\"") != std::string::npos) tx_msg_ = T("The clipboard holds no text", "В буфере нет текста");
            else if (s != r.text) {
                r.text = s;
                tx_hist_next_ = T("Paste into ", "Вставка: ") + r.id;   // 02.11.2026 (b2b fixes): nouns in Russian
                tx_msg_ = strfmt(T("Pasted into text %s", "Вставлено в текст %s"), r.id.c_str());
            }
        }
    }
    ImGui::TextUnformatted(r.id.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", r.room.empty() ? (r.pool == "main" ? T("the game program, main texts", "программа игры, основные тексты")
                                                                 : T("the game program, system texts", "программа игры, системные тексты"))
                                             : T("room text", "текст комнаты"));
    ImGui::SameLine();
    ImGui::BeginDisabled(r.text == r.game);
    if (ImGui::SmallButton(T("Revert to game", "Как в игре"))) r.text = r.game;   // 08.11.2026 (S17, D3): one word for it everywhere
    ImGui::EndDisabled();
    if (!r.room.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Open the room", "Открыть комнату"))) {
            if (const DiscFile* f = disc_.find(r.room + ".DAT")) {   // 16.11.2026 (S71): the room itself - its texts are this page
                room_open(f);
                return;
            }
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The room, on the page it was opened last");
    }
    ImGui::SameLine();
    {
        std::vector<uint16_t> codes;
        std::string e;
        if (!encode_text(r.text, codes, e)) ImGui::TextColored(ImVec4(1, 0.4f, 0.35f, 1), "%s", e.c_str());
        else ImGui::TextDisabled(T("length %d", "кодов: %d"), (int)codes.size());
        if (ImGui::IsItemHovered()) {   // 02.11.2026 (4.2 rest, b2b fixes): and the signs of the codes these texts hold
            const std::string lg = font_sign_legend(r.game + r.text);
            ImGui::SetTooltip("%s%s%s", T(kFontHelp, kFontHelpRu), lg.empty() ? "" : "\n", lg.c_str());
        }
        if (const std::string cs = text_codes_of(r.game + r.text); !cs.empty()) {   // 08.11.2026 (S18, D11): its codes as boxes
            ImGui::SameLine();
            text_rich(cs, ImGui::GetColorU32(ImGuiCol_Text), true);
        }
    }
    const float hw = (ImGui::GetContentRegionAvail().x - st.ItemSpacing.x) * 0.5f;
    const float eh = std::max(40.0f, ImGui::GetContentRegionAvail().y);
    ImGui::PushID(tx_pick_);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));   // 08.11.2026 (S18, D11): the game's dim
    ImGui::InputTextMultiline("##game", (char*)r.game.c_str(), r.game.size() + 1, ImVec2(hw, eh), ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())   // 02.11.2026 (4.2 rest, b2b fixes): its codes' signs, as the table shows them
        if (const std::string lg = font_sign_legend(r.game); !lg.empty()) ImGui::SetTooltip("%s", lg.c_str());
    ImGui::SameLine();
    ImGui::InputTextMultiline("##text", (char*)r.text.c_str(), r.text.capacity() + 1, ImVec2(hw, eh), ImGuiInputTextFlags_CallbackResize,
                              str_resize, &r.text);
    ImGui::PopID();
}

}  // namespace dc
