// 02.11.2026 (STUDIO_REVIEW_1101 4.2.16): flags by name instead of two numbers. The dictionary: every use of each flag in the
// game - the items' taken flags, the enemies' death flags (rooms and stage rosters), the door locks, the flag lines of every
// room's script - read in the catalog's thread (never a frame); a flag is named by its first use, the rest in its tooltip.
// The modder's own names: flags.json of the work folder (read when the folder is met, written at once on a rename, no undo
// step; the build and the check of a mod leave it alone). The picker: a list with a search (name, room, "7/12"), free flags
// marked, a right click names one.
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <set>

#include "i18n.h"
#include "placement.h"
#include "scenario.h"
#include "scn_ops.h"
#include "script.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

// what a use is (FlagUse::how), the telling ones first: a flag is named by its first use
enum : uint8_t { FU_ITEM = 1, FU_ENEMY, FU_ROSTER, FU_DOOR, FU_ESTATE, FU_ZONE, FU_EXAMINE, FU_SWITCH, FU_SET, FU_CLEAR, FU_TEST, FU_WAIT, FU_CHEAT };

// the banks as the game uses them (scn_ops, room_states): 1 and 2 the program's own, 3 each room's own signals
const char* bank_name(int b) {
    switch (b) {
    case 0: return T("story", "сюжет");
    case 1: return T("control", "управление");
    case 2: return T("system", "система");
    case 3: return T("room signals", "сигналы комнаты");
    case 4: return T("enemy dead", "враг убит");
    case 5: return T("enemy state", "состояние врага");
    case 7: return T("item taken", "предмет взят");
    case 9: return T("door unlocked", "дверь отперта");
    case 11: return T("keys", "ключи");
    default: return "";
    }
}

const ImVec4 kFreeCol(0.45f, 0.85f, 0.5f, 1.0f);

// 02.11.2026 (b2 fixes, finding 4): a file's size and time in one number (0 - none): flags.json changed by someone else since
// it was read
uint64_t file_sig(const fs::path& p) {
    std::error_code ec;
    const uint64_t sz = (uint64_t)fs::file_size(p, ec);
    if (ec) return 0;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return 0;
    return (sz * 1000003ull) ^ (uint64_t)t.time_since_epoch().count();
}

}  // namespace

// ---------------------------------------------------------------- the dictionary (the catalog's thread)
void App::fdict_build() {
    const auto t0 = std::chrono::steady_clock::now();
    std::map<int, std::vector<FlagUse>> d;
    const ExeImage& x = exe();
    for (int b = 0; b < 16; b++) {   // the program's table of the banks: bits of each (PlacementCtx reads bank 7 the same way)
        const uint32_t n = x.ok() ? x.u32(0x8009CB48u + (uint32_t)b * 8 + 4) : 0;
        fdict_bits_[b] = n >= 8 && n <= 4096 ? (int)n : 0;
    }
    auto add = [&](int key, const FlagUse& u) {
        if (key / 1000 >= 16 || !fdict_bits_[key / 1000]) return;   // not a bank of the table (255: the scripts' own marker)
        auto& v = d[key];
        for (auto& o : v) {   // one line per place as its words say it: two records of one room alike count once
            if (o.how != u.how || o.room != u.room) continue;
            const bool same = u.how == FU_ZONE                         ? o.zone == u.zone && (o.a != 0) == (u.a != 0)
                              : u.how == FU_EXAMINE || u.how == FU_SWITCH ? o.zone == u.zone
                              : u.how == FU_SET || u.how == FU_CLEAR      ? o.sub == u.sub
                              : u.how >= FU_TEST                          ? true
                                                                          : o.a == u.a;   // an item, an enemy, a roster dinosaur, a door
            if (same) return;
        }
        v.push_back(u);
    };
    for (auto& f : disc_.files) {
        if (f.cat != "rooms" || f.stream) continue;
        FileContent c;
        if (!analyze(disc_, f, c) || !c.is_room) continue;
        const Bytes& blk = c.blocks[c.room_block].data;
        const std::vector<ScriptOpAt> ops = script_walk(blk, c.room.script_off, c.room.script_size, c.room.script_dir);
        // how each subroutine starts, as the Script view names it: room start, a camera's, an event (forked), a routine (called)
        std::set<int> cam, forked, called;
        for (auto& cr : c.room.cameras) cam.insert(cr.raw[2]);
        for (auto& o : ops) {
            const uint8_t* p = &blk[c.room.script_off + o.pc];
            if (o.size >= 4 && o.op == 0x01) forked.insert((int16_t)le16(p + 2));
            if (o.size >= 4 && o.op == 0x0F) called.insert((int16_t)le16(p + 2));
        }
        auto sub_how = [&](int s) { return s == 0 ? 0 : cam.count(s) ? 1 : forked.count(s) ? 2 : called.count(s) ? 3 : 4; };
        for (auto& o : ops) {
            const uint8_t* p = &blk[c.room.script_off + o.pc];
            FlagUse u;
            u.room = f.stem;
            u.sub = (int16_t)o.sub;
            if (o.op == 0x28 && o.size >= 4) u.zone = p[1];
            if (o.op == 0x28 && o.size >= 44 && p[2] == 4) {                 // an item: its taken flag (bank 7, u16)
                u.how = FU_ITEM;
                u.a = le16(p + 28);
                add(7000 + le16(p + 32), u);
            } else if (o.op == 0x28 && o.size >= 48 && p[2] == 0 && p[40]) {  // a locked door: the flag that keeps it unlocked
                u.how = FU_DOOR;
                u.a = le16(p + 28);
                u.b = p[40];
                add(9000 + p[39], u);
            } else if (o.op == 0x28 && o.size >= 32 && p[2] == 2) {          // a flag zone
                u.how = FU_ZONE;
                u.a = p[30];
                add(p[28] * 1000 + p[29], u);
            } else if (o.op == 0x28 && o.size >= 46 && p[2] == 7) {
                u.how = FU_EXAMINE;
                add(p[44] * 1000 + p[45], u);
            } else if (o.op == 0x28 && o.size >= 32 && p[2] == 11) {
                u.how = FU_SWITCH;
                add(p[28] * 1000 + p[29], u);
            } else if (o.op == 0x20 && o.size >= 24 && p[4]) {               // an enemy: its death flag, its state (one number)
                u.how = FU_ENEMY;
                u.a = p[2];
                add(4000 + p[4], u);
                u.how = FU_ESTATE;
                add(5000 + p[4], u);
            } else if (o.op == 0x25 && o.size >= 4) {
                u.how = p[3] ? FU_SET : FU_CLEAR;
                u.a = p[3];
                u.b = sub_how(o.sub);
                add(p[1] * 1000 + p[2], u);
            } else if ((o.op == 0x26 || o.op == 0x14 || o.op == 0x18) && o.size >= 3) {
                u.how = o.op == 0x18 ? FU_WAIT : FU_TEST;
                u.b = sub_how(o.sub);
                add(p[1] * 1000 + p[2], u);
            }
        }
    }
    // the stage rosters (op 59 takes a dinosaur from there): their death flags
    for (auto& f : disc_.files) {
        if (f.stem.size() != 3 || f.stem[0] != 'S' || f.stem[1] != 'T' || f.stem[2] < '1' || f.stem[2] > '9' || f.name.find(".BIN") == std::string::npos)
            continue;
        Bytes ovl;
        if (!disc_.read_file(f, ovl)) continue;
        const int st = f.stem[2] - '0';
        for (uint32_t off : roster_offsets(ovl, st))
            for (int i = 0; i < 10; i++) {
                const uint8_t* b = &ovl[off + i * 24];
                if (!b[2] || !std::any_of(b + 1, b + 0x16, [](uint8_t v) { return v != 0; })) continue;
                FlagUse u;
                u.how = FU_ROSTER;
                u.room = room_code((st << 8) | b[1]);
                u.a = i;
                add(4000 + b[2], u);
            }
    }
    for (int b = 150; b <= 159; b++) {   // the enemy_count cheat's copies (PlacementCtx::ensure keeps them too)
        FlagUse u;
        u.how = FU_CHEAT;
        add(4000 + b, u);
        add(5000 + b, u);
    }
    for (auto& kv : d) std::stable_sort(kv.second.begin(), kv.second.end(), [](const FlagUse& p, const FlagUse& q) { return p.how < q.how; });
    fdict_ = std::move(d);
    fdict_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// ---------------------------------------------------------------- names
std::string App::flag_use_text(const FlagUse& u, bool name) {
    const char* r = u.room.c_str();
    auto where = [&]() {   // 02.11.2026 (b2 fixes, finding 25): a routine (called) and a subroutine - two words in Russian too
        const std::string s = u.b == 0   ? std::string(T("room start", "вход в комнату"))
                              : u.b == 1 ? strfmt(T("camera %d", "камера %d"), u.sub)
                              : u.b == 2 ? strfmt(T("event %d", "событие %d"), u.sub)
                              : u.b == 3 ? strfmt(T("routine %d", "процедура %d"), u.sub)
                                         : strfmt(T("subroutine %d", "подпрограмма %d"), u.sub);
        return u.room + ", " + s;
    };
    // 02.11.2026 (b2 fixes, finding 15): as a flag's name a script line's use is its place, a noun ('If flag "ST100, event 6" is
    // set'), a zone's "Zone 3, ST100"; the verbs ("Set in ...") stay for the list of uses in the tooltip
    if (name && u.how >= FU_SET && u.how <= FU_WAIT) return where();
    if (name && u.how == FU_ZONE) return strfmt(T("Zone %d, %s", "Зона %d, %s"), u.zone, r);
    switch (u.how) {
    case FU_ITEM:
        return strfmt(T("%s taken, %s", "%s взят, %s"), (u.a == 0xFF ? std::string(T("Random item", "Случайный предмет")) : item_title(u.a)).c_str(), r);
    case FU_ENEMY: return strfmt(T("%s dead, %s", "%s убит, %s"), actor_label(enemy_kind_name(u.a)).c_str(), r);
    case FU_ESTATE: return strfmt(T("%s state, %s", "%s, состояние, %s"), actor_label(enemy_kind_name(u.a)).c_str(), r);
    case FU_ROSTER: return strfmt(T("Stage dinosaur %d dead, %s", "Динозавр этапа %d убит, %s"), u.a, r);
    case FU_DOOR: return strfmt(T("Door %s -> %s unlocked", "Дверь %s -> %s отперта"), r, room_code(u.a).c_str());
    case FU_ZONE: return strfmt(u.a ? T("Set by zone %d, %s", "Ставит зона %d, %s") : T("Cleared by zone %d, %s", "Снимает зона %d, %s"), u.zone, r);
    case FU_EXAMINE: return strfmt(T("Examine zone %d, %s", "Зона осмотра %d, %s"), u.zone, r);
    case FU_SWITCH: return strfmt(T("Switch zone %d, %s", "Зона переключателя %d, %s"), u.zone, r);
    case FU_SET: return strfmt(T("Set in %s", "Ставится: %s"), where().c_str());
    case FU_CLEAR: return strfmt(T("Cleared in %s", "Снимается: %s"), where().c_str());
    case FU_TEST: return strfmt(T("Checked in %s", "Проверяется: %s"), where().c_str());
    case FU_WAIT: return strfmt(T("Awaited in %s", "Ожидается: %s"), where().c_str());
    case FU_CHEAT: return T("Copies of the enemy count cheat", "Копии чита числа врагов");
    default: return std::string();
    }
}

// 02.11.2026 (4.2 rest, b2b fixes): the item that holds a bit of bank 11 (the program's item table); items of one name that hold
// several bits (three "ID Card") with the room of the bit's first use, so that the lists and the pickers tell them apart
std::string App::key_flag_title(int bit) {
    if (key_flag_titles_.empty() && exe().ok() && fdict_ready_.load()) {
        std::map<int, int> id_of;          // bit -> the item that holds it
        std::map<std::string, int> bits;   // an item's name -> the bits items of that name hold
        for (int b = 1; b <= 255; b++) {
            const int id = key_item_of_bit(b);
            if (id < 0) continue;
            id_of[b] = id;
            bits[item_title(id)]++;
        }
        // a shared name: with the room of the bit's first use ("ID Card, ST10B"), with the item's number while that is shared too
        std::map<std::string, int> seen;
        for (const auto& [b, id] : id_of) {
            std::string n = item_title(id);
            if (bits[n] > 1) {
                auto u = fdict_.find(11000 + b);
                n += u != fdict_.end() && !u->second.empty() ? ", " + u->second[0].room : strfmt(" #%d", id);
            }
            key_flag_titles_[b] = n;
            seen[n]++;
        }
        for (auto& [b, n] : key_flag_titles_)
            if (seen[n] > 1) n += strfmt(" #%d", id_of[b]);
        key_flag_titles_[0] = std::string();   // read
    }
    auto it = key_flag_titles_.find(bit);
    return it == key_flag_titles_.end() ? std::string() : it->second;
}

std::string App::flag_name(int key) {
    auto nm = flag_names_.find(key);
    if (nm != flag_names_.end() && !nm->second.empty()) return nm->second;
    const int bank = key / 1000;
    if (!fdict_ready_.load() || (bank >= 1 && bank <= 3)) return std::string();   // the program's banks, the rooms' signals: the numbers say as much
    if (key % 1000 == 0 && (bank == 4 || bank == 5 || bank == 7)) return std::string();   // "no flag"
    // 02.11.2026 (4.2 rest, F16): a key item's flag by its item (the program's item table), not by the first place that uses it
    if (bank == 11) {
        const std::string t = key_flag_title(key % 1000);   // (b2b fixes) told apart where items share a name
        if (!t.empty()) return t;
    }
    auto it = fdict_.find(key);
    return it == fdict_.end() || it->second.empty() ? std::string() : flag_use_text(it->second[0], true);
}

// 02.11.2026 (b2 fixes, finding 16): the room signals the shown room uses - its lines as edited when the Script view keeps them in
// step (a block just added counts), else the game's uses in that room
const std::set<int>& App::flag_signals_here() {
    if (flag_sig_frame_ == frame_no) return flag_sig_here_;
    flag_sig_frame_ = frame_no;
    flag_sig_here_.clear();
    if (!sel_.f || sel_.f->cat != "rooms") return flag_sig_here_;
    auto it = cache_.find(sel_.f);
    const RoomEdit* E = it == cache_.end() ? nullptr : &it->second->ed;
    if (E && E->scn_from == E->script && !E->scn_atoms.empty()) {   // (S121) as the flag blocks and the enemy scenes count them
        flag_sig_here_ = room_signals_used(E->scn_atoms);           // (scn_scenes.cpp): the moves' done flags and the zones' too
    } else if (fdict_ready_.load()) {
        for (auto& kv : fdict_)
            if (kv.first / 1000 == 3)
                for (auto& u : kv.second)
                    if (u.room == sel_.f->stem) flag_sig_here_.insert(kv.first % 1000);
    }
    return flag_sig_here_;
}

std::string App::flag_title(int key, bool* is_free) {
    if (is_free) *is_free = false;
    const int bank = key / 1000, bit = key % 1000;
    auto nm = flag_names_.find(key);
    if (nm != flag_names_.end() && !nm->second.empty()) return nm->second;
    if (!fdict_ready_.load()) return strfmt(T("Flag %d/%d", "Флаг %d/%d"), bank, bit);
    auto it = fdict_.find(key);
    const int n = it == fdict_.end() ? 0 : (int)it->second.size();
    if (bank == 1) return strfmt(T("Control %d", "Управление %d"), bit);
    if (bank == 2) return strfmt(T("System %d", "Система %d"), bit);
    // 02.11.2026 (b2 fixes, finding 16): a room's signals are its own - used or free in the shown room (the other rooms' uses: the
    // tooltip)
    if (bank == 3) {
        if (flag_signals_here().count(bit)) return strfmt(T("Room signal %d", "Сигнал комнаты %d"), bit);
        if (is_free) *is_free = true;
        return T("free here", "свободен здесь");
    }
    if ((bank == 4 || bank == 5) && bit == 0) return T("No flag (always comes)", "Без флага (появляется всегда)");
    if (bank == 7 && bit == 0) return T("No flag (always there)", "Без флага (лежит всегда)");   // README: taken flag 0
    if (bank == 11) {   // 02.11.2026 (4.2 rest, F16): Regina's key item held by this bit, by its name (its uses: the tooltip)
        const std::string t = key_flag_title(bit);   // (b2b fixes) told apart where items share a name
        if (!t.empty()) return t;
    }
    if (n) return flag_use_text(it->second[0], true);   // 02.11.2026 (b2 fixes, finding 15): the other uses in its tooltip, no "(+2)"
    // no room of the game uses it: a mod may (counted as the new ones of the editors are)
    if (bank == 4 || bank == 5 || bank == 7) {
        const int w = bank == 7 ? 0 : 1;
        if (flag_mod_frame_[w] != frame_no) {
            flag_mod_frame_[w] = frame_no;
            flag_mod_used_[w] = flags_used(w == 1);
        }
        if (flag_mod_used_[w].count(bit)) return T("Used by a mod", "Занят модом");
    }
    if (is_free) *is_free = true;
    return T("free", "свободен");
}

std::string App::flag_tip(int key) {
    const int bank = key / 1000, bit = key % 1000;
    std::string t;
    auto nm = flag_names_.find(key);
    if (nm != flag_names_.end() && !nm->second.empty()) t += nm->second + "\n";
    if (bank == 11)   // 02.11.2026 (4.2 rest, F16): the item it holds, its number in the program's table
        if (const int id = key_item_of_bit(bit); id >= 0)
            t += strfmt(T("Regina has %s (item %d of the program's table)", "У Регины %s (предмет %d таблицы программы)"), item_title(id).c_str(), id) + "\n";
    if (fdict_ready_.load()) {
        auto it = fdict_.find(key);
        const int n = it == fdict_.end() ? 0 : (int)it->second.size();
        for (int i = 0; i < n && i < 12; i++) t += flag_use_text(it->second[i]) + "\n";
        if (n > 12) t += strfmt(T("... and %d more\n", "... и ещё %d\n"), n - 12);
        if (!n) t += std::string(T("No room of the game uses it", "Ни одна комната игры его не использует")) + "\n";
        if (bank == 1 || bank == 2) t += std::string(T("The program uses this bank too", "Этот банк использует и сама программа")) + "\n";
        if (bank == 3) t += std::string(T("Each room uses this bank its own way", "Каждая комната использует этот банк по-своему")) + "\n";
        if (bank == 3 && bit >= 0 && bit < 32)   // 10.12.2026 (S121): func_8004A554 zeroes them in every tick
            t += std::string(T("The game clears bits 0..31 every tick: a signal here lives one tick", "Биты 0..31 игра гасит каждый такт: сигнал здесь живёт один такт")) + "\n";
    } else {
        t += std::string(T("The game's flags are still being read...", "Флаги игры ещё читаются...")) + "\n";
    }
    const char* bn = bank >= 0 && bank < 16 ? bank_name(bank) : "";
    t += *bn ? strfmt(T("Flag %d/%d (bank %d: %s)", "Флаг %d/%d (банк %d: %s)"), bank, bit, bank, bn) : strfmt(T("Flag %d/%d", "Флаг %d/%d"), bank, bit);
    return t;
}

// ---------------------------------------------------------------- flags.json of the work folder
// 02.11.2026 (b2 fixes, finding 9): the work folder; none with no base and no mods folder (work_root() would be a relative "mods",
// next to wherever the Studio was started)
fs::path App::flag_names_dir() const {
    return set_.mods.empty() && set_.base.empty() ? fs::path() : work_root();
}

void App::flag_names_load(const fs::path& w) {
    flag_names_at_ = w;
    flag_names_.clear();
    flag_names_err_.clear();
    flag_names_doc_ = json::object();
    flag_hay_.clear();
    flag_names_sig_ = file_sig(w / "flags.json");
    Bytes b;
    if (!read_file(w / "flags.json", b)) return;   // none: names by use only
    try {
        json j = json::parse(b.begin(), b.end());
        const json& names = j.at("names");
        if (!names.is_object()) throw std::runtime_error("\"names\" is not an object");
        for (auto& kv : names.items()) {
            int bank = -1, bit = -1;
            if (sscanf(kv.key().c_str(), "%d/%d", &bank, &bit) == 2 && bank >= 0 && bank < 256 && bit >= 0 && bit < 1000 && kv.value().is_string())
                flag_names_[bank * 1000 + bit] = kv.value().get<std::string>();
        }
        flag_names_doc_ = std::move(j);   // all of it: the keys and values not read here stay in the file
    } catch (const std::exception& e) {
        flag_names_err_ = e.what();   // kept as it is: a rename would write over it
        flag_names_.clear();
    }
}

void App::flag_names_sync() {
    if (frame_no % 30 != 0 && !flag_names_at_.empty()) return;   // twice a second: another work folder - its names
    const fs::path w = flag_names_dir();
    if (w.empty()) return;   // no work folder yet: the names typed meanwhile wait in memory (flag_names_wait_)
    if (w == flag_names_at_ && file_sig(w / "flags.json") == flag_names_sig_) return;   // 02.11.2026: changed outside - read again
    flag_names_load(w);
    if (!flag_names_wait_.empty()) flag_names_save({});   // typed before there was a work folder: into this one
}

// 02.11.2026 (b2 fixes, findings 4 and 9): only the names changed go into the file as it is now (read again when someone else
// changed it since: a hand edit, a teammate's file, a second Studio), the rest of it kept; written through a temporary file. No
// work folder: asks for the mods folder as Save of a table does; none chosen - the names wait in memory
bool App::flag_names_save(const std::map<int, std::string>& ch) {
    for (auto& kv : ch) {
        flag_names_wait_[kv.first] = kv.second;
        if (kv.second.empty()) flag_names_.erase(kv.first);
        else flag_names_[kv.first] = kv.second;
        flag_hay_.erase(kv.first);
    }
    if (!flag_names_err_.empty()) return false;
    fs::path w = flag_names_dir();
    if (w.empty() && !ch.empty() && choose_mods()) w = flag_names_dir();
    if (w.empty()) return false;
    const fs::path f = w / "flags.json";
    if (w != flag_names_at_ || file_sig(f) != flag_names_sig_) {
        flag_names_load(w);
        if (!flag_names_err_.empty()) return false;
    }
    if (!flag_names_doc_.is_object()) flag_names_doc_ = json::object();
    json& names = flag_names_doc_["names"];
    if (!names.is_object()) names = json::object();
    for (auto& kv : flag_names_wait_) {
        const std::string k = strfmt("%d/%d", kv.first / 1000, kv.first % 1000);
        if (kv.second.empty()) {
            names.erase(k);
            flag_names_.erase(kv.first);
        } else {
            names[k] = kv.second;
            flag_names_[kv.first] = kv.second;
        }
        flag_hay_.erase(kv.first);
    }
    if (!flag_names_doc_.contains("format")) flag_names_doc_["format"] = "dc-flags-1";
    if (!flag_names_doc_.contains("about"))
        flag_names_doc_["about"] = "The modder's names of the game's flags (bank/bit) for the Studio; the game and the build do not read it.";
    std::error_code ec;
    fs::create_directories(w, ec);
    const fs::path tmp = w / "flags.json.tmp";
    if (!write_text(tmp, flag_names_doc_.dump(1) + "\n")) return false;
    fs::rename(tmp, f, ec);
    if (ec) {
        std::error_code e2;
        fs::remove(tmp, e2);
        return false;
    }
    flag_names_sig_ = file_sig(f);
    flag_names_wait_.clear();
    return true;
}

bool App::flag_name_box(int key) {
    ImGui::TextDisabled("%d/%d", key / 1000, key % 1000);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 16));
    if (flag_name_focus_) {
        ImGui::SetKeyboardFocusHere();
        flag_name_focus_ = false;
    }
    const bool bad = !flag_names_err_.empty();
    ImGui::BeginDisabled(bad);
    const bool enter = ImGui::InputTextWithHint("##fname", T("Its name; Enter saves, empty: by its use", "Имя; Enter сохраняет, пусто: по использованию"),
                                                flag_name_buf_, sizeof flag_name_buf_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", bad ? strfmt(T("flags.json of the work folder could not be read: %s", "flags.json рабочей папки не читается: %s"),
                                             flag_names_err_.c_str()).c_str()
                                : flag_names_dir().empty() ? T("No mods folder yet: Enter asks for it", "Папки mods ещё нет: Enter спросит её")
                                    : T("Kept in flags.json of the work folder (no undo step)", "Хранится в flags.json рабочей папки (без шага отмены)"));
    if (!enter || bad) return false;
    std::string s = flag_name_buf_;
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    while (!s.empty() && (s[0] == ' ' || s[0] == '\t')) s.erase(0, 1);
    const bool ok = flag_names_save({{key, s}});
    return ok || flag_names_dir().empty();   // written, or kept in memory with no folder chosen (02.11.2026)
}

// ---------------------------------------------------------------- the picker
bool App::flag_pick(const char* label, int& key, int bank_lo, int bank_hi, int bits, float w) {
    bool changed = false;
    if (flag_probe_ == 2 && flag_probe_open_ == ++flag_pick_n_) {   // --flag-open N: this list open for the shot
        const ImGuiID pid = ImHashStr("##ComboPopup", 0, ImGui::GetID(label));
        if (!ImGui::IsPopupOpen(pid, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(pid);
    }
    ImGui::SetNextItemWidth(w);
    if (ImGui::BeginCombo(label, "", ImGuiComboFlags_CustomPreview | ImGuiComboFlags_HeightLargest)) {
        const bool first = ImGui::IsWindowAppearing();
        if (first) {
            flag_find_[0] = 0;
            flag_name_key_ = -1;
            flag_bank_ = bank_lo == bank_hi || key < 0 ? -1 : key / 1000;
            flag_hay_.clear();
            ImGui::SetKeyboardFocusHere();
        }
        const bool banks = bank_lo != bank_hi;
        // 02.11.2026 (item 16): fdict_bits_ is written by the catalog's thread; until fdict_ready_ only the field's own bank is listed
        const bool rd = fdict_ready_.load();
        auto bank_bits = [&](int b) { return b < 0 || b >= 16 ? 0 : rd ? fdict_bits_[b] : (b == key / 1000 || bank_lo == bank_hi) ? 256 : 0; };
        ImGui::SetNextItemWidth(banks ? -ImGui::GetFontSize() * 9 : -1);
        ImGui::InputTextWithHint("##ffind", T("Search: name, room, 7/12", "Поиск: имя, комната, 7/12"), flag_find_, sizeof flag_find_);
        if (banks) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            // 02.11.2026 (b2 fixes, finding 15): what the bank is, as its row says it ("0: story")
            const char* fbn = flag_bank_ >= 0 && flag_bank_ < 16 ? bank_name(flag_bank_) : "";
            const std::string bl = flag_bank_ < 0 ? std::string(T("All banks", "Все банки"))
                                 : *fbn       ? strfmt("%d: %s", flag_bank_, fbn)
                                              : strfmt(T("Bank %d", "Банк %d"), flag_bank_);
            if (ImGui::BeginCombo("##fbank", bl.c_str(), ImGuiComboFlags_HeightLargest)) {
                if (ImGui::Selectable(T("All banks", "Все банки"), flag_bank_ < 0)) flag_bank_ = -1;
                for (int b = bank_lo; b <= bank_hi && b < 16; b++) {
                    if (!bank_bits(b)) continue;
                    const char* bn = bank_name(b);
                    if (ImGui::Selectable((*bn ? strfmt("%d: %s", b, bn) : strfmt("%d", b)).c_str(), flag_bank_ == b)) flag_bank_ = b;
                }
                ImGui::EndCombo();
            }
        }
        if (flag_name_key_ >= 0 && flag_name_box(flag_name_key_)) flag_name_key_ = -1;   // a right click on a row opened it
        // the rows: every bit of the banks (one byte when the field is one: bits 0 - the bank's own, at most 256)
        const std::string q = upper(flag_find_);
        std::vector<int> rows;
        int cur_row = -1;
        for (int b = bank_lo; b <= bank_hi; b++) {
            if (flag_bank_ >= 0 && b != flag_bank_) continue;
            const int nb = bits > 0 ? bits : std::min(bank_bits(b) ? bank_bits(b) : (b == bank_lo && b == bank_hi ? 256 : 0), 256);
            for (int i = 0; i < nb; i++) {
                const int k = b * 1000 + i;
                if (!q.empty()) {
                    auto h = flag_hay_.find(k);
                    std::string hay;
                    if (h != flag_hay_.end()) hay = h->second;
                    else {
                        hay = flag_title(k) + "|" + strfmt("%d/%d", b, i);
                        if (fdict_ready_.load()) {
                            auto it = fdict_.find(k);
                            if (it != fdict_.end())
                                for (auto& u : it->second) hay += "|" + flag_use_text(u);
                            hay = upper(hay);
                            flag_hay_[k] = hay;
                        } else {
                            hay = upper(hay);
                        }
                    }
                    if (hay.find(q) == std::string::npos) continue;
                }
                if (k == key) cur_row = (int)rows.size();
                rows.push_back(k);
            }
        }
        if (rows.empty()) ImGui::TextDisabled("%s", T("Nothing found", "Ничего не найдено"));
        const float bw = ImGui::CalcTextSize("000/000").x;
        ImGuiListClipper clip;
        clip.Begin((int)rows.size());
        if (first && cur_row >= 0) clip.IncludeItemByIndex(cur_row);
        while (clip.Step())
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                const int k = rows[r];
                bool fr = false;
                const std::string t = flag_title(k, &fr);
                ImGui::PushID(k);
                const float x0 = ImGui::GetCursorPosX(), av = ImGui::GetContentRegionAvail().x;
                if (fr) ImGui::PushStyleColor(ImGuiCol_Text, kFreeCol);
                if (ImGui::Selectable(t.c_str(), k == key) && k != key) {
                    key = k;
                    changed = true;
                }
                if (fr) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", flag_tip(k).c_str(), T("Right click: name it", "Правая кнопка: дать имя"));
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                    flag_name_key_ = k;
                    auto nm = flag_names_.find(k);
                    snprintf(flag_name_buf_, sizeof flag_name_buf_, "%s", nm == flag_names_.end() ? "" : nm->second.c_str());
                    flag_name_focus_ = true;
                }
                if (k == key && first) ImGui::SetScrollHereY();
                ImGui::SameLine(x0 + av - bw);
                ImGui::TextDisabled("%d/%d", k / 1000, k % 1000);
                ImGui::PopID();
            }
        ImGui::EndCombo();
    }
    // the closed list: the name, then the numbers dim; the tooltip - every use; a right click - its name
    const bool hov = ImGui::IsItemHovered();
    const bool rclick = hov && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    if (ImGui::BeginComboPreview()) {
        if (key < 0) {   // 10.12.2026 (S121): none yet (a flag block in a room with every lasting signal taken)
            ImGui::TextDisabled("%s", T("Pick a flag", "Выбери флаг"));
        } else {
            bool fr = false;
            const std::string t = flag_title(key, &fr);
            if (fr) ImGui::TextColored(kFreeCol, "%s", t.c_str());
            else ImGui::TextUnformatted(t.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%d/%d", key / 1000, key % 1000);
        }
        ImGui::EndComboPreview();
    }
    if (hov && key >= 0 && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
        ImGui::SetTooltip("%s\n%s", flag_tip(key).c_str(), T("Right click: name it", "Правая кнопка: дать имя"));
    const std::string pop = std::string("##fnamepop") + label;
    if (rclick && key >= 0) {
        auto nm = flag_names_.find(key);
        snprintf(flag_name_buf_, sizeof flag_name_buf_, "%s", nm == flag_names_.end() ? "" : nm->second.c_str());
        flag_name_focus_ = true;
        ImGui::OpenPopup(pop.c_str());
    }
    if (ImGui::BeginPopup(pop.c_str())) {
        if (flag_name_box(key)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return changed;
}

// ---------------------------------------------------------------- addresses of script lines
std::string App::scn_ptr_name(const FileContent& c, const ScriptAtom& a, const ScnField& f, uint32_t v) {
    if (!c.is_room || a.b.empty() || c.room_block < 0) return std::string();
    const int op = a.b[0];
    if (op == 0x23 && !strcmp(f.name, "group")) {   // Room piece: a mesh group of the room
        const uint32_t base = c.blocks[c.room_block].dest;
        for (size_t i = 0; i < c.room.groups.size(); i++)
            if (base + c.room.groups[i].hdr == v) return strfmt(T("group %d", "группа %d"), (int)i);
        return std::string();
    }
    // 02.11.2026 (4.2 rest, F16): an item zone's model - a mesh of the catalog by its name (the common item box of CORE at
    // 80180000), else the room's own mesh group, named as a piece's (pieces.cpp room_item_models draws the same two)
    if (op == 0x28 && a.b.size() >= 44 && a.b[2] == 4 && !strcmp(f.name, "model")) {
        if (lib_.ready.load())
            for (const LibMesh& m : lib_.meshes) {
                auto at = [&](const LibPlace& pl) {
                    return pl.f && (pl.f == c.file || pl.f->stem.rfind("CORE", 0) == 0) && pl.dest + pl.hdr == v;
                };
                bool here = at(m.at);
                for (size_t k = 0; k < m.also.size() && !here; k++) here = at(m.also[k]);
                if (here) return mesh_title(m);
            }
        const uint32_t base = c.blocks[c.room_block].dest;
        for (size_t i = 0; i < c.room.groups.size(); i++)
            if (base + c.room.groups[i].hdr == v) return strfmt(T("group %d", "группа %d"), (int)i);
        return std::string();
    }
    if (op == 0x24 && !strcmp(f.name, "motion")) {   // Play motion: a motion of the room's sets
        for (size_t s = 0; s < c.motion_sets.size(); s++) {
            const MotionSet& ms = c.motion_sets[s];
            for (size_t m = 0; m < ms.motions.size(); m++) {
                if (ms.block_dest + ms.motions[m].hdr != v) continue;
                const int lm = lib_.ready.load() ? lib_.motion_at(c.file, (int)s, (int)m) : -1;
                return lm >= 0 && lm < (int)lib_.motions.size() ? lib_.motions[lm].name : strfmt("%s_%02d", ms.name.c_str(), (int)m);
            }
        }
        return std::string();
    }
    if ((op == 0x20 || op == 0x59 || op == 0x5B) && !strcmp(f.name, "model")) {   // an enemy's or a person's model: who
        for (const ActorPart& ap : c.actors) {
            if (ap.block < 0 || ap.block >= (int)c.blocks.size() || c.blocks[ap.block].dest + ap.model.hdr != v) continue;
            if (lib_.ready.load()) {
                const uint64_t k = actor_key_blk(c.blocks[ap.block].data, c.blocks[ap.block].dest, ap.model.hdr);
                for (const LibActor& la : lib_.actors) {
                    if (la.key != k) continue;
                    if (la.chr >= 0 && la.chr < (int)lib_.chars.size() && !lib_.chars[la.chr].en.empty()) {
                        std::string n = T(lib_.chars[la.chr].en.c_str(), lib_.chars[la.chr].ru.c_str());
                        if (!la.var_en.empty()) n += ", " + (g_lang == LANG_RU ? la.var_ru : la.var_en);
                        return n;
                    }
                    return actor_title(la);
                }
            }
            return actor_label(ap.kind);
        }
    }
    return std::string();
}

// ---------------------------------------------------------------- --flagnames-probe
void App::flag_probe_tick() {
    if (flag_probe_ != 1 || frame_no < 30 || !fdict_ready_.load()) return;
    std::string rep = strfmt("dictionary: %d flags with uses, built in %.0f ms in the catalog's thread\n", (int)fdict_.size(), fdict_ms_);
    std::map<int, std::pair<int, int>> per;   // bank -> (flags, uses)
    for (auto& kv : fdict_) {
        per[kv.first / 1000].first++;
        per[kv.first / 1000].second += (int)kv.second.size();
    }
    for (auto& kv : per)
        rep += strfmt("  bank %d (%d bits): %d flags, %d uses\n", kv.first, kv.first < 16 ? fdict_bits_[kv.first] : 0, kv.second.first, kv.second.second);
    // 30 flags: a few of each kind of use, then free ones
    std::vector<int> pick;
    auto take = [&](int bank, int n, int how) {
        for (auto& kv : fdict_) {
            if (n <= 0) break;
            if (kv.first / 1000 != bank || kv.second.empty() || (how && kv.second[0].how != how)) continue;
            if (std::find(pick.begin(), pick.end(), kv.first) != pick.end()) continue;
            pick.push_back(kv.first);
            n--;
        }
    };
    take(7, 5, FU_ITEM);
    take(4, 4, FU_ENEMY);
    take(4, 2, FU_ROSTER);
    take(9, 4, FU_DOOR);
    take(0, 3, FU_SET);
    take(0, 2, FU_ZONE);
    take(0, 1, FU_SWITCH);
    take(0, 1, FU_EXAMINE);
    take(3, 1, 0);
    take(1, 1, 0);
    take(2, 1, 0);
    for (int b : {7, 4, 0, 9, 3}) {   // the first free one of each bank, from the top (where a new flag is taken)
        const int nb = b == 7 ? flags_bits7_ : std::min(fdict_bits_[b] ? fdict_bits_[b] : 256, 256);
        for (int i = nb - 1; i >= 1; i--) {
            bool fr = false;
            flag_title(b * 1000 + i, &fr);
            if (fr) { pick.push_back(b * 1000 + i); break; }
        }
    }
    int nfree = 0;
    for (int k : pick) {
        bool fr = false;
        const std::string t = flag_title(k, &fr);
        nfree += fr;
        rep += strfmt("%2d/%-3d  %s%s\n", k / 1000, k % 1000, t.c_str(), fr ? "   [free]" : "");
        auto it = fdict_.find(k);
        if (it != fdict_.end())
            for (size_t i = 0; i < it->second.size() && i < 4; i++) rep += "          - " + flag_use_text(it->second[i]) + "\n";
        if (it != fdict_.end() && it->second.size() > 4) rep += strfmt("          ... %d more\n", (int)it->second.size() - 4);
    }
    rep += strfmt("%d flags listed, %d of them free\n", (int)pick.size(), nfree);
    // the phrases of the Script view: the flag lines of the picked room with their names (--scn-sel takes the key)
    if (sel_.f && sel_.f->cat == "rooms") {
        Loaded* L = load(sel_.f);
        if (L && L->c.is_room) {
            ensure_edit(*L);
            int n = 0;
            if (scenario_sync(*L))
                for (auto& a : L->ed.scn_atoms) {
                    if (a.kind != ScriptAtom::OP || a.b.size() < 4 || (a.b[0] != 0x25 && a.b[0] != 0x26 && a.b[0] != 0x18)) continue;
                    const int k = a.b[1] * 1000 + a.b[2];
                    rep += strfmt("line %s of %s: flag %d/%d -> \"%s\"\n", scn_key(a).c_str(), sel_.f->stem.c_str(), a.b[1], a.b[2], flag_name(k).c_str());
                    if (++n >= 6) break;
                }
        }
    }
    // flags.json: a name written, read back from the work folder (the probe's --mods), kept for the shot. 02.11.2026 (b2 fixes,
    // finding 4): first an edit from outside after the read (a hand edit, a second Studio): the rename keeps it
    if (!pick.empty() && !flag_names_dir().empty()) {
        const int k = pick[0];
        write_text(flag_names_dir() / "flags.json", "{\"names\": {\"4/30\": \"Probe: outside\", \"x\": 1}, \"notes\": {\"a\": 1}}\n");
        const bool saved = flag_names_save({{k, "Probe: the first item flag"}});
        flag_names_.clear();
        flag_names_at_.clear();
        flag_names_sync();
        auto it = flag_names_.find(k);
        const bool back = it != flag_names_.end() && it->second == "Probe: the first item flag";
        auto o = flag_names_.find(4030);
        const bool kept = o != flag_names_.end() && o->second == "Probe: outside" && flag_names_doc_.contains("notes") &&
                          flag_names_doc_["names"].contains("x");
        rep += strfmt("flags.json round trip (%s): saved %s, read back %s, outside edit kept %s, title now \"%s\"\n",
                      path_u8(flag_names_at_ / "flags.json").c_str(), saved ? "yes" : "NO", back ? "OK" : "FAIL", kept ? "yes" : "NO",
                      flag_title(k).c_str());
    }
    if (!shot_path.empty()) write_text(u8path(shot_path + ".flagnames.txt"), rep);
    flag_probe_ = 2;
}

}  // namespace dc
