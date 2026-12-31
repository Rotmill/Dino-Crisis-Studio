// 13.12.2026 (S124, game modes - WORKS\WORK_2026-12-13_MODES\MODES_SPEC.md, sections 1, 2 and 11; the player 13.12: "create a
// separate mode, set its name, then set up every room for this mode"; "so that through the studio I could use all of the studio's
// functions to make a new mode"): Mod > Game modes... - the modes (his: DevMod\modes\<id>\ beside his mods, the installer puts them
// into data\modes; a public studio's: packages of mods with a "mode" block in mod.json), a new one, its menu line and the rest of its
// block, and the one the studio works in. That one is the work folder (work_root): every editor writes into it, its bakes go into it
// (bakes_in_mod), the views show the game as the mode has it (packs.cpp mods_layers: the game's own, the packages it uses, the mode
// on top). A room's file the mode has not got is read from the layers under it (room_file) and is the room "as in the game" for
// its editors (room_under_file); its DAT of a room is built of both (convert.cpp convert_under_set). The game's side (the menu, the
// layers in the game, the saves) - the main session's
#include "ui.h"

#include <imgui.h>

#include <algorithm>
#include <cstring>

#include "cheatpacks.h"
#include "convert.h"
#include "editmesh.h"
#include "i18n.h"

namespace dc {

namespace {

bool same_dir(const fs::path& a, const fs::path& b) {
    return !_wcsicmp(a.lexically_normal().c_str(), b.lexically_normal().c_str());
}

// the text of an input kept to what the menu line takes (MODES_SPEC 2: A-Z a-z 0-9 space - ! ? .)
int title_filter(ImGuiInputTextCallbackData* d) {
    const ImWchar c = d->EventChar;
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '!' || c == '?' ||
            c == '.') ? 0 : 1;
}

int ascii_filter(ImGuiInputTextCallbackData* d) { return d->EventChar >= 32 && d->EventChar < 127 ? 0 : 1; }

bool input_line(const char* id, std::string& s, size_t most, ImGuiInputTextCallback filter) {
    char buf[96] = {};
    strncpy(buf, s.c_str(), std::min(most, sizeof buf - 1));
    if (!ImGui::InputText(id, buf, most + 1, ImGuiInputTextFlags_CallbackCharFilter, filter)) return false;
    s = buf;
    return true;
}

std::string join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : ", ") + x;
    return s;
}

std::vector<std::string> split_ids(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s + ",") {
        if (c == ',' || c == ' ') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') cur += c;
        else if (c >= 'A' && c <= 'Z') cur += (char)(c - 'A' + 'a');
    }
    return out;
}

// 14.12.2026 (S131) Delete...: who reads the mode's folder, what deleting it does not touch (the button's tip and the question)
std::string del_note(bool pub, const std::string& id) {
    const std::string saves = "saves\\" + id;
    if (pub)
        return strfmt(T("The game reads its mods folder: the mode leaves the game's menu.\nNot touched: the mode's saves in the game (%s).",
                        "Игра читает свою папку mods: режим уйдёт из её меню.\nНе трогаются: сейвы режима в игре (%s)."),
                      saves.c_str());
    return strfmt(T("The game of Test in game reads its modes from this folder: the mode leaves its menu.\n"
                    "Not touched: a copy in an installed game (data\\modes, if the installer put one there)\n"
                    "and the mode's saves in the game (%s).",
                    "Игра для проверки читает режимы из этой папки: режим уйдёт из её меню.\n"
                    "Не трогаются: копия в установленной игре (data\\modes, если её туда положил установщик)\n"
                    "и сейвы режима в игре (%s)."),
                  saves.c_str());
}

}  // namespace

fs::path App::modes_root() {
    const fs::path m = mods_root();
    if (set_.mods.empty() && set_.base.empty()) return fs::path();
    if (m.empty() || m.is_relative()) return fs::path();
    if (pb_public_ || bake_dir().empty()) return m;   // a public studio: a mode is a package of mods
    return m.parent_path() / "modes";               // his: DevMod\modes beside DevMod\mods (MODES_SPEC 1)
}

void App::mode_apply() {
    mode_dir_.clear();
    mode_ = ModeInfo();
    mode_under_rooms_.clear();
    mode_view_clear();
    convert_under_set(fs::path(), {});
    tl_at_ = 0;            // the views' folders again (tex_layers)
    cheats_poll_at_ = -1;  // the Cheats window: the game's file or the mode's again (cheats_sync)
    if (set_.mode.empty()) return;
    const fs::path d = u8path(set_.mode);
    ModeInfo m;
    const fs::path mods = mods_root();
    std::error_code ec;
    if (!mode_read(d, m) || mods.empty() || !fs::is_directory(mods, ec)) return;   // the folder gone or no block: the game
    mode_dir_ = d;
    mode_ = m;
    ModeView v;
    v.mods = mods;
    v.dir = d;
    v.label = "mode: " + (m.title.empty() ? m.id : m.title);
    v.packs = true;   // 13.12.2026 (S126, MODES_SPEC 0.5): the player's mods that are on stay under the mode, as in the game - both studios
    // the packages it uses: by their name (mod.json) or folder, a game mode never
    for (const std::string& u : m.uses)
        for (const auto& po : pack_order(mods)) {
            ModeInfo other;
            const fs::path pd = mods / u8path(po.first);
            if (mode_read(pd, other)) continue;
            std::string name = po.first;
            Bytes b;
            if (read_file(pd / "mod.json", b)) {
                const json j = json::parse(b.begin(), b.end(), nullptr, false);
                if (j.is_object() && j.contains("name") && j["name"].is_string()) name = j["name"].get<std::string>();
            }
            if (!_stricmp(name.c_str(), u.c_str()) || !_stricmp(po.first.c_str(), u.c_str())) {
                v.uses.push_back({pd, "mods\\" + po.first});
                break;
            }
        }
    mode_view_set(v);
    std::vector<fs::path> under;
    const auto ls = mods_layers(mods);
    for (size_t i = ls.size(); i-- > 0;) {
        if (same_dir(ls[i].first, d)) continue;
        under.push_back(ls[i].first);
        mode_under_rooms_.push_back(ls[i].first / "rooms");
    }
    convert_under_set(d, under);
}

void App::mode_set(const fs::path& dir) {
    if (job_) {
        modes_msg_ = "A job is running: choose the mode again when it ends";
        return;
    }
    set_.mode = dir.empty() ? std::string() : path_u8(dir);
    mode_apply();
    if (!dir.empty() && !mode_on()) {
        modes_msg_ = "Not a game mode (no \"mode\" block in its mod.json): " + path_u8(dir);
        set_.mode.clear();
        mode_apply();
    }
    save_settings();
    door_in_stale();   // the rooms the game reads are others
    work_changed();    // the rooms show what the mode has (a change not saved stays: Save writes it into the mode)
    if (packs_.mods == mods_root()) packs_rescan();
    // the mode's rooms built over the game as it is now: its DAT of a room takes the place of his mod's, so his changes since come in
    if (mode_on()) start_convert();
}

fs::path App::room_under_file(const DiscFile& f, const char* name) const {
    if (mode_dir_.empty()) return fs::path();
    std::error_code ec;
    for (const fs::path& r : mode_under_rooms_) {
        const fs::path p = r / u8path(f.stem) / u8path(name);
        if (fs::is_regular_file(p, ec)) return p;
    }
    return fs::path();
}

fs::path App::room_file(const DiscFile& f, const char* name) const {
    const fs::path own = room_mods_dir(f) / u8path(name);
    std::error_code ec;
    if (mode_dir_.empty() || fs::is_regular_file(own, ec)) return own;
    const fs::path u = room_under_file(f, name);
    return u.empty() ? own : u;
}

std::vector<fs::path> App::room_dirs(const DiscFile& f) const {
    std::vector<fs::path> v = {room_mods_dir(f)};
    for (const fs::path& r : mode_under_rooms_) v.push_back(r / u8path(f.stem));
    return v;
}

void App::room_patch_copy(const DiscFile& f, const fs::path& to) const {
    const std::vector<fs::path> dirs = room_dirs(f);
    std::error_code ec;
    for (size_t i = dirs.size(); i-- > 0;) {   // the lowest layer first: a higher one's file over its
        if (!fs::is_directory(dirs[i], ec)) continue;
        for (const fs::directory_entry& e : fs::directory_iterator(dirs[i], ec)) {
            const std::string x = path_u8(e.path().extension());
            if (e.is_regular_file(ec) && (x == ".json" || x == ".txt"))
                fs::copy_file(e.path(), to / e.path().filename(), fs::copy_options::overwrite_existing, ec);
        }
    }
}

void App::modes_scan() {
    modes_list_.clear();
    const fs::path r = modes_root();
    std::error_code ec;
    if (r.empty() || !fs::is_directory(r, ec)) return;
    for (auto it = fs::directory_iterator(r, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        ModeInfo m;
        if (mode_read(it->path(), m)) modes_list_.push_back({it->path(), m});
    }
    std::sort(modes_list_.begin(), modes_list_.end(), [](const auto& a, const auto& b) {
        if (a.second.order != b.second.order) return a.second.order < b.second.order;
        return _stricmp(a.second.title.c_str(), b.second.title.c_str()) < 0;
    });
}

// (S124, MODES_SPEC 3, S2) the mode's start: start.json in its folder (the block's "start", else that name) - the room, where in it
// (S126: always, with the door's scene; an old file without it - the game does not go into the room), and of Test in game state
// what is set (the bag, the weapons, the flags; off - NEW GAME's own)
bool App::mode_start_get(std::string& room, int* at, bool& has_at, int* scene) {
    room.clear();
    has_at = false;
    if (scene) *scene = 0;   // (S126) none: 0, as the game takes it
    if (!mode_on() || mode_.start.empty()) return false;
    Bytes b;
    if (!read_file(mode_dir_ / u8path(mode_.start), b)) return false;
    const json j = json::parse(b.begin(), b.end(), nullptr, false);
    if (!j.is_object() || !j.contains("room") || !j["room"].is_string()) return false;
    room = j["room"].get<std::string>();
    if (j.contains("at") && j["at"].is_array() && j["at"].size() >= 3) {
        has_at = true;
        for (size_t k = 0; k < 4; k++) at[k] = k < j["at"].size() && j["at"][k].is_number_integer() ? j["at"][k].get<int>() : 0;
    }
    if (scene && j.contains("scene") && j["scene"].is_number_integer()) *scene = j["scene"].get<int>();
    return true;
}

bool App::mode_start_write(const std::string& room, const int* at, int scene, std::string& msg) {
    if (!mode_on() || room.empty()) {
        msg = "Work in a game mode first (Mods > Game modes...)";
        return false;
    }
    if (!at) {   // (S126, MODES_SPEC 3) the game goes into the room only with its place
        msg = "No place in " + room_label(room) + " for the mode's start";
        return false;
    }
    ts_load();
    json j = json::object();
    j["version"] = 1;
    j["room"] = room;
    j["at"] = json::array({at[0], at[1], at[2], at[3]});
    j["scene"] = scene;   // (S126) the door's scene (0x800B7897, as DC_TEST_SCENE); 0 - a place clicked
    if (ts_.bag_on) {
        json bag = json::array();
        for (const auto& c : ts_.bag) bag.push_back(json::array({c.first, c.second}));
        j["bag"] = bag;
    }
    if (ts_.weap_on) {
        json w = json::array();
        for (int i = 1; i <= 10; i++)
            if ((ts_.weap >> i) & 1) w.push_back(i);
        j["weapons"] = w;
    }
    if (!ts_.flags.empty()) {
        json fl = json::array();
        for (const auto& kv : ts_.flags) fl.push_back(json::array({kv.first / 1000, kv.first % 1000, kv.second ? 1 : 0}));
        j["flags"] = fl;
    }
    const std::string name = mode_.start.empty() ? std::string("start.json") : mode_.start;
    const fs::path file = mode_dir_ / u8path(name);
    if (!write_text(file, j.dump(2) + "\n", WF_DISK)) {
        msg = "Cannot write " + path_u8(file);
        return false;
    }
    if (mode_.start != name) {
        mode_.start = name;
        std::string err;
        if (!mode_write(mode_dir_, mode_, err)) {
            msg = err;
            return false;
        }
    }
    msg = "The mode starts in " + mode_start_note();
    return true;
}

void App::mode_start_clear() {
    if (!mode_on() || mode_.start.empty()) return;
    std::error_code ec;
    fs::remove(mode_dir_ / u8path(mode_.start), ec);
    mode_.start.clear();
    std::string err;
    if (!mode_write(mode_dir_, mode_, err)) modes_msg_ = err;
}

// 13.12.2026 (S126, MODES_SPEC 3: the game goes into the room only with "at") Test in game state's Write into the mode's start: a
// start with its place keeps its room, place and door scene; one without (no start yet: the room open; or an old file) enters its
// room through a door that leads into it, as Test in game does - its place, facing and scene; no door - false, why in msg. write
// false: msg - what a click would do (the button's tip)
bool App::mode_start_from_state(const DiscFile* open, std::string& msg, bool write) {
    std::string room, from;
    int at[4] = {0, 0, 0, 0}, scene = 0;
    bool has_at = false;
    if (!mode_start_get(room, at, has_at, &scene)) {
        if (!open) {
            msg = "Open a room first, or right click on a room's floor - The mode starts here";
            return false;
        }
        room = open->stem;
    }
    if (!has_at) {
        if (!door_in_ready_.load()) {
            msg = "The doors of the rooms are being read: a moment";
            return false;
        }
        std::lock_guard<std::mutex> lk(door_in_mu_);
        auto it = door_in_.find(room);
        if (it == door_in_.end()) {
            msg = "No door leads into " + room_label(room) + ": right click on its floor - The mode starts here";
            return false;
        }
        const DoorIn& d = it->second;
        at[0] = d.x;
        at[1] = d.y;
        at[2] = d.z;
        at[3] = d.rot;
        scene = d.scene;
        from = d.from;
    }
    if (!write) {
        msg = has_at ? std::string("The bag, the weapons and the flags set here into the mode's start; its room, place and door scene stay")
                     : "The mode's NEW GAME starts in " + room_label(room) + ", entered through the door from " + room_label(from) +
                           " (its place and scene),\nwith the bag, the weapons and the flags set here. A place of its own: right click on the room's floor -\n"
                           "The mode starts here";
        return true;
    }
    return mode_start_write(room, at, scene, msg);
}

std::string App::mode_start_note() {
    std::string room;
    int at[4] = {0, 0, 0, 0}, scene = 0;
    bool has_at = false;
    if (!mode_start_get(room, at, has_at, &scene)) return mode_on() && !mode_.start.empty() ? mode_.start + " (not read)" : std::string();
    // (S126, MODES_SPEC 3) an old start without its place: the game keeps NEW GAME's own start and does not go into its room
    std::string s = room_label(room) + (!has_at ? std::string(" - no place: the game does not go there (write the start again)")
                                                : strfmt(" at (%d, %d, %d)", at[0], at[1], at[2]) + (scene ? strfmt(", door scene %d", scene) : std::string()));
    Bytes b;
    read_file(mode_dir_ / u8path(mode_.start), b);
    const json j = json::parse(b.begin(), b.end(), nullptr, false);
    auto n = [&](const char* k) { return j.is_object() && j.contains(k) && j[k].is_array() ? (int)j[k].size() : -1; };
    if (n("bag") >= 0) s += strfmt(", bag %d", n("bag"));
    if (n("weapons") >= 0) s += strfmt(", weapons %d", n("weapons"));
    if (n("flags") >= 0) s += strfmt(", flags %d", n("flags"));
    return s;
}

// (S124, MODES_SPEC 9, S4) the mode's NEW GAME in the test's game: saved and built first, as every test (test_ask)
void App::mode_new_game() {
    if (!mode_on()) return;
    TestReq r;
    r.newgame = true;
    test_ask(r);
}

// a new mode's id and folder, both free: his modes' folder is the id (MODES_SPEC 2); a public one's - a package's folder of the title
void App::mode_new_place(const std::string& title, std::string& id, fs::path& dir) {
    const fs::path root = modes_root();
    const bool pub = pb_public_ || bake_dir().empty();
    id = mode_id_of(title);
    std::error_code ec;
    std::vector<std::string> taken;
    for (const auto& x : modes_list_) taken.push_back(x.second.id);
    for (int k = 2; std::find(taken.begin(), taken.end(), id) != taken.end() || (!pub && fs::exists(root / u8path(id), ec)); k++) {
        std::string base = mode_id_of(title);
        const std::string tail = "_" + std::to_string(k);
        if (base.size() + tail.size() > 24) base.resize(24 - tail.size());
        id = base + tail;
    }
    dir = pub ? root / u8path(pack_dir_name(root, title.empty() ? id : title)) : root / u8path(id);
}

// New mode's Make it and work in it: its block written (mod.json), the list read again, the studio works in it
bool App::mode_make(const std::string& title, bool normal, std::string& msg) {
    if (!mode_title_ok(title)) {
        msg = "The menu line: 1-16 of A-Z, 0-9, space, - ! ? .";
        return false;
    }
    modes_scan();
    std::string id;
    fs::path dir;
    mode_new_place(title, id, dir);
    ModeInfo m;
    m.id = id;
    m.title = title;
    m.base = normal ? "normal" : "easy";
    m.order = 10 * ((int)modes_list_.size() + 1);
    std::string err;
    if (!mode_write(dir, m, err)) {
        msg = err;
        return false;
    }
    msg = "Made: " + path_u8(dir);
    modes_scan();
    for (int i = 0; i < (int)modes_list_.size(); i++)
        if (same_dir(modes_list_[(size_t)i].first, dir)) {
            modes_sel_ = i;
            modes_edit_ = modes_list_[(size_t)i].second;
        }
    mode_set(dir);
    return mode_on();
}

// (S128) a file of the disc in the mode's folder: one the game reads (a file in a folder of the mode: rooms\ST10D.DAT,
// other\SLUS_009.22...) named as a file of the disc - built of the disc the studio reads
std::string App::mode_disc_file(const fs::path& dir) {
    if (dir.empty() || !disc_.is_open()) return std::string();
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        for (auto jt = fs::directory_iterator(it->path(), e2); !e2 && jt != fs::directory_iterator(); jt.increment(e2)) {
            std::error_code e3;
            if (jt->is_regular_file(e3) && disc_.find(path_u8(jt->path().filename())))
                return path_u8(it->path().filename()) + "\\" + path_u8(jt->path().filename());
        }
    }
    return std::string();
}

// (S128) usa11 into m.disc when the mode has a file of the disc and the studio's disc is USA v1.1 (cheatpacks_disc_ok: its program as
// USA v1.1's); the versions written by hand stay. Another disc and no version in m.disc: note says it (the game shows the mode on
// every version)
bool App::mode_disc_set(const fs::path& dir, ModeInfo& m, std::string& note) {
    note.clear();
    const std::string f = mode_disc_file(dir);
    if (f.empty() || std::find(m.disc.begin(), m.disc.end(), "usa11") != m.disc.end()) return false;
    std::string why;
    if (!cheatpacks_disc_ok(disc_, why)) {
        if (m.disc.empty())
            note = "the mode has " + f + " of a disc that is not USA v1.1 (" + why + "): set its Disc versions in Game modes, "
                   "the game shows it on every version now";
        return false;
    }
    m.disc.push_back("usa11");
    note = "the mode is for usa11 now: its " + f + " is of USA v1.1 (the game shows it on that version only)";
    return true;
}

std::string App::mode_disc_after_build() {
    ModeInfo now;   // the block as the file has it (the start and the settings written meanwhile stay): only disc changes
    if (!mode_on() || !mode_read(mode_dir_, now)) return std::string();
    std::string note, err;
    if (!mode_disc_set(mode_dir_, now, note)) return note.empty() ? std::string() : "Game mode: " + note;
    if (!mode_write(mode_dir_, now, err)) return "Game mode: " + err;
    mode_.disc = now.disc;
    for (auto& x : modes_list_)
        if (same_dir(x.first, mode_dir_)) x.second.disc = now.disc;
    if (modes_sel_ >= 0 && modes_sel_ < (int)modes_list_.size() && same_dir(modes_list_[(size_t)modes_sel_].first, mode_dir_)) modes_edit_.disc = now.disc;
    return "Game mode: " + note;
}

bool App::modes_save(fs::path dir, ModeInfo& e, std::string& msg) {
    std::string err;
    ModeInfo now;   // the start and the settings as written meanwhile (Cheats, Test in game state) stay
    if (mode_read(dir, now)) {
        e.start = now.start;
        e.settings = now.settings;
    }
    if (!mode_title_ok(e.title)) {
        msg = "The menu line: 1-16 of A-Z, 0-9, space, - ! ? .";
        return false;
    }
    std::string dn;
    mode_disc_set(dir, e, dn);   // (S128) a mode with files of the disc: its version, even when the field was cleared
    if (!mode_write(dir, e, err)) {
        msg = err;
        return false;
    }
    const bool cur = mode_on() && same_dir(dir, mode_dir_);
    const bool uses_changed = cur && e.uses != mode_.uses;
    msg = "Saved: " + path_u8(dir / "mod.json") + (dn.empty() ? std::string() : " (" + dn + ")");
    modes_scan();
    for (int i = 0; i < (int)modes_list_.size(); i++)
        if (same_dir(modes_list_[(size_t)i].first, dir)) modes_sel_ = i;
    if (uses_changed) mode_set(dir);   // the layers under it are others: the rooms read and built again
    else if (cur) mode_apply();
    return true;
}

// 14.12.2026 (S131, the player: "can a game mode be deleted? such a function is needed") Game modes' Delete: the mode's folder into
// the Recycle Bin, whole (his: modes\<id>; a public studio's: its package in mods, the game reads it there); the studio working in it
// goes back to the game first (as Back to the game). Only a mode of the list (its block in mod.json, in the modes' folder), never
// while a job runs. Not touched: a copy in an installed game and the mode's saves in the game. The list read again, nothing picked
bool App::modes_delete(const fs::path& dir, std::string& msg) {
    ModeInfo m;
    const fs::path root = modes_root();
    if (dir.empty() || root.empty() || !same_dir(dir.parent_path(), root) || !mode_read(dir, m)) {
        msg = T("Not a game mode of the list, nothing deleted: ", "Это не режим из списка, ничего не удалено: ") + path_u8(dir);
        return false;
    }
    if (job_) {
        msg = T("A job is running: delete the mode when it ends", "Идёт задача: удалите режим, когда она закончится");
        return false;
    }
    if (mode_on() && same_dir(dir, mode_dir_)) {   // back to the game first
        if (switch_stop(work_pack())) {   // (S182) his package has its own of a part changed and not saved
            msg = modes_msg_;
            return false;
        }
        mode_set(fs::path());
    }
    if ((mode_on() && same_dir(dir, mode_dir_)) || same_dir(work_root(), dir)) {
        msg = T("The studio works in it, nothing deleted: ", "Студия работает в нём, ничего не удалено: ") + path_u8(dir);
        return false;
    }
    const bool gone = to_recycle_bin(dir, true);
    modes_scan();
    modes_sel_ = -1;
    modes_edit_ = ModeInfo();
    for (int i = 0; !gone && i < (int)modes_list_.size(); i++)   // not deleted: still picked
        if (same_dir(modes_list_[(size_t)i].first, dir)) {
            modes_sel_ = i;
            modes_edit_ = modes_list_[(size_t)i].second;
        }
    if (packs_.mods == mods_root()) packs_rescan();   // a public studio's package: Mod packages without it
    const std::string name = m.title.empty() ? m.id : m.title;
    if (!gone) {
        msg = strfmt(T("The mode %s is not deleted (a file in it in use, or it cannot go to the Recycle Bin): %s",
                       "Режим %s не удалён (файл в нём занят или его нельзя положить в Корзину): %s"),
                     name.c_str(), path_u8(dir).c_str());
        return false;
    }
    msg = strfmt(T("Deleted the mode %s: its folder is in the Recycle Bin (%s)", "Удалён режим %s: его папка в Корзине (%s)"), name.c_str(),
                 path_u8(dir).c_str());
    return true;
}

void App::modes_window() {
    win_keep("modes", ImVec2(640, 520));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Game modes###modes", &show_modes_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }
    win_esc(show_modes_);
    win_kept("modes");
    const ImVec4 dim(0.62f, 0.62f, 0.62f, 1), gold(0.95f, 0.75f, 0.35f, 1), warn(0.95f, 0.55f, 0.35f, 1);
    const fs::path root = modes_root();
    const bool pub = pb_public_ || bake_dir().empty();
    if (root.empty()) {
        ImGui::TextWrapped("%s", "Choose the game's mods folder first (Game and folders).");
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", pub ? "A game mode is a mod of its own with a line in the game's menu under EASY / NORMAL. It lies in mods; the game "
                                   "reads it only when the mode is chosen."
                                 : "A game mode is a line in the game's menu under EASY / NORMAL. Your modes lie in modes beside mods; the "
                                   "installer puts them into the game.");
    ImGui::TextColored(dim, "%s", path_u8(root).c_str());
    // what the studio works in now
    if (mode_on()) {
        ImGui::TextColored(gold, "Working in the mode %s: everything you save goes into it.", (mode_.title.empty() ? mode_.id : mode_.title).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Back to the game") && !switch_stop(work_pack())) mode_set(fs::path());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Work in your mod again (Mods: the one chosen there)");
    } else ImGui::TextColored(dim, "Working in %s (no mode).", work_label().c_str());
    ImGui::Separator();
    const float fh = ImGui::GetFrameHeight();
    // the list
    ImGui::BeginChild("##modes_list", ImVec2(220, -fh * 2.4f), ImGuiChildFlags_Borders);
    for (int i = 0; i < (int)modes_list_.size(); i++) {
        const ModeInfo& m = modes_list_[(size_t)i].second;
        const bool cur = mode_on() && same_dir(modes_list_[(size_t)i].first, mode_dir_);
        ImGui::PushID(i);
        if (cur) ImGui::PushStyleColor(ImGuiCol_Text, gold);
        if (ImGui::Selectable((m.title.empty() ? m.id : m.title).c_str(), modes_sel_ == i, ImGuiSelectableFlags_AllowDoubleClick)) {
            modes_sel_ = i;
            modes_edit_ = m;
            modes_msg_.clear();
            if (ImGui::IsMouseDoubleClicked(0) && !cur && !switch_stop(modes_list_[(size_t)i].first)) mode_set(modes_list_[(size_t)i].first);
        }
        if (cur) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", m.id.c_str(), path_u8(modes_list_[(size_t)i].first).c_str());
        ImGui::PopID();
    }
    if (modes_list_.empty()) ImGui::TextColored(dim, "%s", "No modes yet");
    ImGui::EndChild();
    ImGui::SameLine();
    // the mode picked: its block
    ImGui::BeginChild("##modes_edit", ImVec2(0, -fh * 2.4f), ImGuiChildFlags_Borders);
    if (modes_sel_ >= 0 && modes_sel_ < (int)modes_list_.size()) {
        const fs::path dir = modes_list_[(size_t)modes_sel_].first;
        ModeInfo& e = modes_edit_;
        ImGui::TextColored(dim, "id %s", e.id.c_str());
        ImGui::TextUnformatted("Menu line");
        ImGui::SetNextItemWidth(220);
        input_line("##title", e.title, 16, title_filter);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The line in the game's menu: up to 16 of A-Z, 0-9, space, - ! ? .");
        ImGui::TextUnformatted("About (the line under it)");
        ImGui::SetNextItemWidth(-1);
        input_line("##about", e.about, 40, ascii_filter);
        ImGui::TextUnformatted("Difficulty it starts from");
        if (ImGui::RadioButton("Normal", e.base != "easy")) e.base = "normal";
        ImGui::SameLine();
        if (ImGui::RadioButton("Easy", e.base == "easy")) e.base = "easy";
        ImGui::SetNextItemWidth(120);
        ImGui::InputInt("Order", &e.order);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The lines go by it, then by their name");
        // 13.12.2026 (S126, MODES_SPEC 0.4 and 4): the mode's profile - its settings, over them the player's changes in that mode
        checkbox("The player may change the cheats", &e.player_cheats);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "On: what the player changes in the game's CHEATS in this mode goes over the mode's settings (kept for this mode,\n"
                                    "saves\\<id>\\mode_user.cfg); his own game's cheats never come into a mode.\n"
                                    "Off: only the mode's settings - what he changes in CHEATS is not taken");
        // the packages it uses (under it in the game)
        ImGui::TextUnformatted("Mods it uses (under it)");
        if (packs_.mods != mods_root()) packs_rescan();
        int shown = 0;
        for (const ModPack& p : packs_.packs) {
            if (p.mode || p.merged) continue;
            const std::string nm = p.name.empty() ? p.dir : p.name;
            bool in = std::any_of(e.uses.begin(), e.uses.end(), [&](const std::string& u) { return !_stricmp(u.c_str(), nm.c_str()) || !_stricmp(u.c_str(), p.dir.c_str()); });
            ImGui::PushID(p.dir.c_str());
            if (checkbox(nm.c_str(), &in)) {
                e.uses.erase(std::remove_if(e.uses.begin(), e.uses.end(), [&](const std::string& u) { return !_stricmp(u.c_str(), nm.c_str()) || !_stricmp(u.c_str(), p.dir.c_str()); }), e.uses.end());
                if (in) e.uses.push_back(nm);
            }
            if (ImGui::IsItemHovered())   // (S126, MODES_SPEC 0.5) the player's mods that are on stay under a mode
                ImGui::SetTooltip("%s", "The game reads this mod under the mode when the mode is chosen, even if the player has it off\n"
                                        "(his mods that are on stay under the mode too)");
            ImGui::PopID();
            shown++;
        }
        if (!shown) ImGui::TextColored(dim, "%s", "(no other mods)");
        ImGui::TextUnformatted("Disc versions (empty - any)");
        std::string dv = join(e.disc);
        ImGui::SetNextItemWidth(-1);
        if (input_line("##disc", dv, 60, ascii_filter)) e.disc = split_ids(dv);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The versions of the disc the game shows the mode on (usa11, usa10, eu_pal...).\n"
                                    "A mode with rooms or texts of its own is for the disc they were made with:\n"
                                    "the studio adds usa11 itself when they are built of USA v1.1.");
        const bool cur = mode_on() && same_dir(dir, mode_dir_);
        // the start and the settings: written by Test in game state, a room's right click (The mode starts here) and Cheats (This mode)
        const std::string sn = cur ? mode_start_note() : e.start;
        ImGui::TextColored(dim, "Start: %s", sn.empty() ? "the game's NEW GAME" : sn.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Set it working in the mode: right click on a room's floor - The mode starts here,\n"
                                    "or Test in game state - Write into the mode's start (the bag, the weapons, the flags)");
        if (cur && !mode_.start.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("No start")) mode_start_clear();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The mode starts as the game's NEW GAME (its start.json removed)");
        }
        ImGui::TextColored(dim, "Settings: %s", (cur ? mode_.settings : e.settings).empty() ? "none" : (cur ? mode_.settings : e.settings).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Set them working in the mode: Cheats - Write into: This mode (mode.cfg: the cheats, and a preset's settings)");
        ImGui::Spacing();
        if (ImGui::Button("Save")) modes_save(dir, e, modes_msg_);   // (S128) the same in the probe
        ImGui::SameLine();
        if (!cur && ImGui::Button("Work in this mode") && !switch_stop(dir)) mode_set(dir);
        if (cur) {   // (S124, MODES_SPEC 9, S4) its NEW GAME in the test's game
            ImGui::BeginDisabled(job_ != nullptr);
            if (ImGui::Button("New game of the mode")) mode_new_game();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", job_ ? "Wait for the running job to end"
                                             : "Saves and builds first, then the game of Test in game starts the mode's NEW GAME\n"
                                               "with its start, its settings, the game as the mode has it");
        }
        ImGui::SameLine();
        if (ImGui::Button("Open folder")) open_in_explorer(dir);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(dir).c_str());
        // 14.12.2026 (S131, the player: "can a game mode be deleted? such a function is needed"): asked first (the question below)
        ImGui::SameLine();
        ImGui::BeginDisabled(job_ != nullptr);
        if (ImGui::Button(T("Delete...", "Удалить..."))) {
            modes_del_dir_ = dir;
            modes_del_ask_ = true;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            std::string tip = job_  ? T("Wait for the running job to end", "Дождитесь конца идущей задачи")
                              : pub ? T("Moves the mode's mod package (its whole folder in mods) to the Recycle Bin, asked first.",
                                        "Переносит пакет мода режима (всю его папку в mods) в Корзину, сначала спросив.")
                                    : T("Moves the mode's whole folder to the Recycle Bin, asked first.",
                                        "Переносит всю папку режима в Корзину, сначала спросив.");
            if (!job_)
                tip += std::string(cur ? T("\nThe studio works in it now: it goes back to the game first.",
                                           "\nСтудия сейчас работает в нём: сначала она вернётся к игре.")
                                       : "") +
                       "\n" + del_note(pub, e.id);
            ImGui::SetTooltip("%s", tip.c_str());
        }
    } else ImGui::TextColored(dim, "%s", "Pick a mode, or make a new one.");
    ImGui::EndChild();
    // a new one
    if (ImGui::Button("New mode...")) {
        modes_new_title_.clear();
        modes_new_base_ = 1;
        modes_new_open_ = true;
        ImGui::OpenPopup("New mode");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "A new game mode: its menu line, the difficulty it starts from. The studio works in it then");
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) modes_scan();
    if (!modes_msg_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(modes_msg_.rfind("Saved", 0) == 0 || modes_msg_.rfind("Made", 0) == 0 || modes_msg_.rfind(T("Deleted", "Удалён"), 0) == 0
                               ? dim
                               : warn,
                           "%s", modes_msg_.c_str());
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("New mode", &modes_new_open_, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Menu line (up to 16 of A-Z, 0-9, space, - ! ? .)");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(260);
        input_line("##newtitle", modes_new_title_, 16, title_filter);
        ImGui::TextUnformatted("Difficulty it starts from");
        ImGui::RadioButton("Normal", &modes_new_base_, 1);
        ImGui::SameLine();
        ImGui::RadioButton("Easy", &modes_new_base_, 0);
        std::string id;
        fs::path dir;
        mode_new_place(modes_new_title_, id, dir);
        ImGui::TextColored(dim, "id %s, folder %s", id.c_str(), path_u8(dir).c_str());
        const bool ok = mode_title_ok(modes_new_title_);
        ImGui::BeginDisabled(!ok);
        if (ImGui::Button("Make it and work in it")) {
            mode_make(modes_new_title_, modes_new_base_ != 0, modes_msg_);
            modes_new_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            modes_new_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    // (S131) Delete...'s question: what goes to the Recycle Bin, the way back to the game, what is not touched
    const std::string del_title = std::string(T("Delete the mode", "Удаление режима")) + "###modes_del";
    if (modes_del_ask_) {
        modes_del_ask_ = false;
        modes_del_open_ = true;
        ImGui::OpenPopup(del_title.c_str());
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(del_title.c_str(), &modes_del_open_, ImGuiWindowFlags_AlwaysAutoResize)) {
        ModeInfo dm;
        const bool is_mode = mode_read(modes_del_dir_, dm);
        if (!is_mode)
            ImGui::TextColored(warn, "%s", T("Not a game mode any more: Refresh the list", "Это уже не режим игры: обновите список (Refresh)"));
        else {
            ImGui::TextUnformatted(strfmt(T("Delete the mode \"%s\"?", "Удалить режим \"%s\"?"), (dm.title.empty() ? dm.id : dm.title).c_str()).c_str());
            ImGui::TextUnformatted(pub ? T("Its mod package goes to the Recycle Bin, the whole folder (it can be taken back from there):",
                                           "Его пакет мода уйдёт в Корзину, вся папка (оттуда его можно вернуть):")
                                       : T("Its whole folder goes to the Recycle Bin (it can be taken back from there):",
                                           "Вся его папка уйдёт в Корзину (оттуда её можно вернуть):"));
            ImGui::TextColored(dim, "%s", path_u8(modes_del_dir_).c_str());
            if (mode_on() && same_dir(modes_del_dir_, mode_dir_))
                ImGui::TextColored(gold, "%s", T("The studio works in it now: it goes back to the game first (as Back to the game).",
                                                 "Студия сейчас работает в нём: сначала она вернётся к игре (как Back to the game)."));
            ImGui::TextUnformatted(del_note(pub, dm.id).c_str());
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(!is_mode || job_ != nullptr);
        if (ImGui::Button(T("Delete", "Удалить"))) {
            modes_delete(modes_del_dir_, modes_msg_);
            modes_del_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        if (job_ && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", T("Wait for the running job to end", "Дождитесь конца идущей задачи"));
        ImGui::SameLine();
        if (ImGui::Button(T("Cancel", "Отмена")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            modes_del_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// --modes-probe <log> (13.12.2026, S124; with --shot, --mods of a temporary copy of his mod with one room of Lights (ST10D),
// --work Lights, --mode -, --game of a temporary file, --test-dry; --modes-public: the public studio's way; its own RoomBake beside
// the log): the room built in the work folder as it is (the baseline); New mode (mode_make): its folder and block, the work folder,
// the layers, where Save's bake goes; one file of the room in the mode - the rest read from the layers under it (his studio: his
// mod; a public one: the mod it uses), its DAT built of both = the baseline's, byte for byte; the block kept by Mod packages' info
// (pack_save_info); Cheats - This mode: mode.cfg (only the key set, no cheat.on), the block names it; the start (start.json) written,
// kept, cleared; New game of the mode: DC_TEST_MODE (his: DC_MODES_DIR), no quicksave; back to the game. 14.12.2026 (S131) Delete:
// a folder that is not a mode of the list - refused; the mode worked in again, a job running - not deleted; then deleted: back to
// the game first, its folder gone (the run's script finds it in the Recycle Bin), the list without it, another mode kept as it
// was, a public studio's Mod packages without its package; the window left with the question asked for the other one (the shot).
// Only the temporary folders are written (and the probe's mode goes to the Recycle Bin)
void App::modes_probe() {
    static int step = 0, wait = 0, pass = 0, fail = 0;
    static std::string log;
    static fs::path del_dir, keep_dir;   // (S131) Delete: the probe's mode, another one kept
    static std::string keep_json;
    const int n = ++modes_probe_n_;
    if (n < 0) return;
    const fs::path out = u8path(modes_probe_), dir = out.parent_path();
    auto say = [&](const std::string& s) { log += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        (ok ? pass : fail)++;
        say(std::string(ok ? "OK    " : "FAIL  ") + what);
    };
    auto text_of = [](const fs::path& p) {
        Bytes b;
        read_file(p, b);
        return std::string(b.begin(), b.end());
    };
    auto finish = [&]() {
        say(strfmt("\nPASS %d, FAIL %d", pass, fail));
        write_text(out, log);
        modes_probe_n_ = -1000;
    };
    auto labels = [&]() {
        std::string s;
        for (const auto& l : mods_layers(mods_root())) s += (s.empty() ? "" : " | ") + l.second;
        return s;
    };
    if (n > 30000) {
        say("timed out at step " + std::to_string(step));
        finish();
        return;
    }
    if (n < 10 || job_ || test_req_.newgame) return;   // a build or a test waits: the next step once it is done
    if (wait > 0) {
        wait--;
        return;
    }
    const bool pub = pb_public_ || bake_dir().empty();
    const fs::path mods = mods_root(), lights = mods / "Lights";
    const DiscFile* f = disc_.find("ST10D.DAT");
    if (!f) {
        say("FAIL  no ST10D on the disc");
        fail++;
        finish();
        return;
    }
    const fs::path lr = lights / "rooms" / "ST10D";
    if (step == 0) {
        say(std::string("modes probe: ") + (pub ? "the public studio" : "his studio") + ", mods " + path_u8(mods) + ", modes " + path_u8(modes_root()));
        check(!mode_on() && same_dir(work_root(), lights), "no mode at the start, the work folder: " + path_u8(work_root()));
        check(pub ? same_dir(modes_root(), mods) : same_dir(modes_root(), mods.parent_path() / "modes"),
              "the modes' folder: " + std::string(pub ? "mods (a mode is a package)" : "modes beside mods"));
        start_convert();   // the baseline: the room as the work folder builds it
        step = 1;
        return;
    }
    if (step == 1) {
        std::error_code ec;
        const fs::path won = lights / "rooms" / "ST10D.DAT", base = dir / "base_ST10D.DAT";
        check(!conv_.errors && fs::exists(won, ec), strfmt("the baseline built in Lights (errors %d)", conv_.errors));
        fs::copy_file(won, base, fs::copy_options::overwrite_existing, ec);
        std::string msg;
        const bool made = mode_make("PROBE MODE", true, msg);
        check(made && mode_on(), "New mode: " + msg);
        if (!made) {
            finish();
            return;
        }
        ModeInfo m;
        const bool read = mode_read(mode_dir_, m);  // before check(): the order of its arguments is not fixed
        check(read && m.id == "probe_mode" && m.title == "PROBE MODE" && m.base == "normal" && m.player_cheats,
              "its block in mod.json: id " + m.id + ", title " + m.title + ", base " + m.base);
        check(pub ? same_dir(mode_dir_.parent_path(), mods) : same_dir(mode_dir_, modes_root() / "probe_mode"), "its folder: " + path_u8(mode_dir_));
        check(same_dir(work_root(), mode_dir_) && work_label() == "mode: PROBE MODE" && bakes_in_mod(),
              "the work folder is the mode (" + work_label() + "), the bakes go into it");
        check(same_dir(room_bake_out("10D", "display"), mode_dir_ / "rooms" / "ST10D" / kEditMeshFile) && room_bake_out("10D", "lights").empty(),
              "Edit Mesh's Save: " + path_u8(room_bake_out("10D", "display")) + "; no bake of the lights");
        if (pub) {
            bool off = false, seen = false;
            for (const auto& po : pack_order(mods))
                if (same_dir(mods / u8path(po.first), mode_dir_)) {
                    seen = true;
                    off = !po.second;
                }
            check(seen && off, "the mode's package is never a layer of the game (pack_order: off)");
            check(labels() == "mods | mods\\Lights | mode: PROBE MODE", "the layers in the mode (the player's mods that are on stay under it, S126): " + labels());
            step = 11;   // the mod it uses: once the mode's build ended (mode_set waits for no job)
            return;
        }
        check(labels() == "mods | mods\\Lights | mode: PROBE MODE", "the layers in the mode (his mod under it): " + labels());
        step = 2;
        return;
    }
    if (step == 11) {
        mode_.uses = {"Lights"};   // the window's Save with Lights ticked under Mods it uses
        std::string err;
        check(mode_write(mode_dir_, mode_, err), "uses Lights written " + err);
        mode_set(mode_dir_);
        check(labels() == "mods | mods\\Lights | mode: PROBE MODE", "the layers with the mod it uses: " + labels());
        step = 2;
        return;
    }
    if (step == 2) {
        std::error_code ec;
        const fs::path md = mode_dir_ / "rooms" / "ST10D";
        check(!fs::exists(mode_dir_ / "rooms" / "ST10D.DAT", ec), "nothing of its own: no DAT of the room built in the mode");
        {   // (S128) nothing of the disc: no "disc" (any version)
            ModeInfo m0;
            const bool r0 = mode_read(mode_dir_, m0);
            check(r0 && m0.disc.empty() && mode_disc_file(mode_dir_).empty(), "nothing of the disc in the mode: no disc in its block (any version)");
        }
        check(same_dir(room_file(*f, "script.txt"), lr / "script.txt") && same_dir(room_under_file(*f, "lights.json"), lr / "lights.json"),
              "a file it has not got: read from the layer under it (" + path_u8(room_file(*f, "script.txt")) + ")");
        fs::create_directories(md, ec);
        fs::copy_file(lr / "lights.json", md / "lights.json", fs::copy_options::overwrite_existing, ec);
        check(same_dir(room_file(*f, "lights.json"), md / "lights.json") && same_dir(room_under_file(*f, "lights.json"), lr / "lights.json"),
              "its own file wins, the one under it is the room as in the game");
        start_convert();
        step = 3;
        return;
    }
    if (step == 3) {
        if (!door_in_ready_.load()) return;   // (S126) the doors of the rooms read: a start without its place enters through one
        std::error_code ec;
        const fs::path dat = mode_dir_ / "rooms" / "ST10D.DAT";
        Bytes a, b;
        read_file(dat, a);
        read_file(dir / "base_ST10D.DAT", b);
        check(!conv_.errors && !a.empty() && a == b,
              strfmt("its DAT of the room: its lights.json and the rest from under it = the baseline (%u and %u bytes, errors %d)", (unsigned)a.size(),
                     (unsigned)b.size(), conv_.errors));
        for (const std::string& l : conv_.lines)
            if (l.rfind("ST10D", 0) == 0 || l.rfind("Game mode: ", 0) == 0) say("      | " + l);
        {   // (S128, MODES_SPEC 2) its DAT built of USA v1.1: "disc": ["usa11"] in the block, the build's report says it; Save with
            // the field cleared puts it back; a version written by hand stays beside it
            std::string why;
            const bool usa11 = cheatpacks_disc_ok(disc_, why);
            const json jd = json::parse(text_of(mode_dir_ / "mod.json"), nullptr, false);
            const json dv = jd.is_object() && jd.contains("mode") && jd["mode"].is_object() && jd["mode"].contains("disc") ? jd["mode"]["disc"] : json();
            bool said = false;
            for (const std::string& l : conv_.lines) said = said || l.rfind("Game mode: the mode is for usa11 now: its rooms\\ST10D.DAT", 0) == 0;
            check(usa11 && dv == json::array({"usa11"}) && mode_.disc == std::vector<std::string>{"usa11"} && said,
                  "the mode's DAT built of USA v1.1: disc " + dv.dump() + " (" + (usa11 ? "USA v1.1" : why) + "), the report says it");
            ModeInfo e0;
            mode_read(mode_dir_, e0);
            e0.disc.clear();
            std::string smsg;
            const bool s1 = modes_save(mode_dir_, e0, smsg);
            ModeInfo e1;
            const bool r1 = mode_read(mode_dir_, e1);
            check(s1 && r1 && e1.disc == std::vector<std::string>{"usa11"} && smsg.find("usa11") != std::string::npos,
                  "Game modes' Save with Disc versions cleared: usa11 back - " + smsg);
            e1.disc = {"usa10"};
            const bool s2 = modes_save(mode_dir_, e1, smsg);
            ModeInfo e2;
            const bool r2 = mode_read(mode_dir_, e2);
            check(s2 && r2 && e2.disc == std::vector<std::string>{"usa10", "usa11"}, "a version written by hand stays: disc " + join(e2.disc));
            e2.disc = {"usa11"};
            modes_save(mode_dir_, e2, smsg);
        }
        if (pub) {   // (S128) load_order.txt: the mode's package an ordinary line, never "-" by the studio; one written by hand stays
            const std::string md = path_u8(mode_dir_.filename());
            const fs::path lo = mods / "load_order.txt";
            const std::string lo0 = text_of(lo);
            auto lines = [&]() {
                std::vector<std::string> v;
                const std::string t = text_of(lo);
                for (size_t a = 0; a < t.size();) {
                    size_t b2 = t.find('\n', a);
                    if (b2 == std::string::npos) b2 = t.size();
                    std::string l = t.substr(a, b2 - a);
                    while (!l.empty() && l.back() == '\r') l.pop_back();
                    if (!l.empty() && l[0] != '#') v.push_back(l);
                    a = b2 + 1;
                }
                return v;
            };
            PackSet ps;
            std::string oerr;
            const bool o1 = ps.scan(mods) && ps.save_order(oerr);
            const std::vector<std::string> l1 = lines();
            const bool plain = std::find(l1.begin(), l1.end(), md) != l1.end() && std::find(l1.begin(), l1.end(), "-" + md) == l1.end();
            check(o1 && plain, "Mod packages' order saved: the mode's package an ordinary line (" + join(l1) + ") " + oerr);
            std::string hand;
            for (const std::string& l : l1) hand += (l == md ? "-" + l : l) + "\n";
            write_text(lo, hand);
            PackSet ps2;
            const bool o2 = ps2.scan(mods) && ps2.save_order(oerr);
            const std::vector<std::string> l2 = lines();
            bool lay = false;
            for (const auto& po : pack_order(mods)) lay = lay || (same_dir(mods / u8path(po.first), mode_dir_) && po.second);
            check(o2 && std::find(l2.begin(), l2.end(), "-" + md) != l2.end() && std::find(l2.begin(), l2.end(), md) == l2.end() && !lay,
                  "\"-\" written by hand for it stays (" + join(l2) + "), and it is no layer still");
            if (lo0.empty()) fs::remove(lo, ec);
            else write_text(lo, lo0);
        }
        // Mod packages' info: the other fields of mod.json kept
        ModPack p;
        p.dir = path_u8(mode_dir_.filename());
        p.name = "Probe Mode";
        p.author = "probe";
        p.version = "1.1";
        p.description = "kept";
        std::string err;
        ModeInfo m;
        const bool saved = pack_save_info(mode_dir_.parent_path(), p, err);
        const json j = json::parse(text_of(mode_dir_ / "mod.json"), nullptr, false);
        check(saved && mode_read(mode_dir_, m) && m.id == "probe_mode" && m.title == "PROBE MODE" && j.is_object() && j.value("version", "") == "1.1",
              "Mod packages' info written: the mode block stays " + err);
        // Cheats - This mode
        cheats_mode_ = true;
        cheats_sync(true);
        const fs::path cfg = mode_dir_ / "mode.cfg";
        check(cheats_.mode && same_dir(cheats_.path, cfg), "Cheats - This mode: " + path_u8(cheats_.path));
        const int k = cheats_find("cheat.inf_ammo");
        if (k >= 0) cheats_set(k, 1.0f, false);
        cheats_flush();
        const std::string t = text_of(cfg);
        check(k >= 0 && t == "version=1\r\ncheat.inf_ammo=1.0000\r\n", "mode.cfg: only the key set, no cheat.on - \"" + t + "\"");
        const bool named = mode_read(mode_dir_, m);
        check(named && m.settings == "mode.cfg", "the block names it: settings " + m.settings);
        // (S126, MODES_SPEC 4) a preset in This mode: its cheats and its settings into mode.cfg - not the settings all modes share,
        // never the controls, no dc_user.cfg written; Save in This mode takes the mode's (a presets' folder of its own)
        presets_at_ = dir / "presets";
        fs::create_directories(presets_at_, ec);
        CheatPreset pr;
        pr.parts = PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS;
        for (int i = 0; i < CHEAT_COUNT; i++) pr.cheats.push_back({g_cheat_defs[i].key, g_cheat_defs[i].def});
        const int hp = cheats_find("cheat.enemy_hp");
        if (hp >= 0) pr.cheats[(size_t)hp].second = 200.0f;
        pr.settings = {{"cam.fov", "70"}, {"ui.lang", "1"}, {"scr.res", "1920x1080"}, {"gfx.autolow", "0"}};
        pr.controls = {{"bind.fire", "K_SPACE"}};
        std::string perr, pmsg;
        auto user_text = [&]() {   // the game's dc_user.cfg (either place) as it is: a load in This mode never writes it
            return cheats_.game.empty() ? std::string() : text_of(cheats_.game / "dc_user.cfg") + "|" + text_of(cheats_.game / "data" / "dc_user.cfg");
        };
        const std::string user0 = user_text();
        const bool pw = preset_write(presets_at_ / "probe.cfg", pr, perr);
        const bool pl = preset_load("probe", PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS, pmsg);
        const std::string mt = text_of(cfg);
        const bool no_user = user_text() == user0 && !fs::exists(mode_dir_ / "dc_user.cfg", ec);
        check(pw && pl && hp >= 0 && mt.find("cheat.enemy_hp=200.0000\r\n") != std::string::npos && mt.find("cam.fov=70\r\n") != std::string::npos &&
                  mt.find("ui.lang") == std::string::npos && mt.find("scr.res") == std::string::npos && mt.find("gfx.autolow") == std::string::npos &&
                  mt.find("bind.") == std::string::npos && no_user,
              "a preset in This mode: " + pmsg + " - mode.cfg \"" + mt + "\"");
        CheatPreset back;
        const bool ps = preset_save("probe back", PRESET_CHEATS | PRESET_SETTINGS | PRESET_CONTROLS, pmsg) && preset_read(presets_at_ / "probe back.cfg", back, perr);
        bool fov = false, common = false, hp2 = false;
        for (const auto& kv : back.settings) {
            fov = fov || (kv.first == "cam.fov" && kv.second == "70");
            common = common || preset_common_key(kv.first);
        }
        for (const auto& kv : back.cheats) hp2 = hp2 || (kv.first == "cheat.enemy_hp" && kv.second == 200.0f);
        check(ps && fov && !common && hp2 && back.controls.empty() && !(back.parts & PRESET_CONTROLS), "Save in This mode: the mode's cheats and settings, no controls - " + pmsg);
        presets_at_.clear();
        cheats_mode_ = false;
        cheats_sync(true);
        check(!cheats_.mode, "Cheats - My game again");
        // the start
        const TestState keep = ts_;
        ts_.bag_on = true;
        ts_.bag = {{16, 30}};
        ts_.weap_on = true;
        ts_.weap = (1 << 1) | (1 << 3);
        ts_.flags = {{3012, 1}, {5002, 0}};
        const int at[4] = {100, 0, -200, 1024};
        std::string msg;
        mode_start_write("ST10D", at, 0, msg);
        const json sj = json::parse(text_of(mode_dir_ / "start.json"), nullptr, false);
        check(sj.is_object() && sj.value("room", "") == "ST10D" && sj.value("at", json()) == json::array({100, 0, -200, 1024}) && sj.value("scene", -1) == 0 &&
                  sj.value("bag", json()) == json::parse("[[16,30]]") &&
                  sj.value("weapons", json()) == json::parse("[1,3]") && sj.value("flags", json()) == json::parse("[[3,12,1],[5,2,0]]") && mode_read(mode_dir_, m) && m.start == "start.json",
              "start.json: " + msg);
        ts_.bag_on = false;
        const bool again = mode_start_from_state(nullptr, msg, true);   // (S126) Test in game state's Write into the mode's start
        const json sj2 = json::parse(text_of(mode_dir_ / "start.json"), nullptr, false);
        check(again && sj2.is_object() && sj2.value("room", "") == "ST10D" && sj2.value("at", json()) == json::array({100, 0, -200, 1024}) &&
                  sj2.value("scene", -1) == 0 && !sj2.contains("bag"),
              "written again from Test in game state: its room, place and scene kept, the bag off - NEW GAME's own");
        // (S126, MODES_SPEC 3) an old start without its place: its note says the game does not go there; Write into the mode's start
        // enters the room through a door that leads into it (its place, facing and scene)
        write_text(mode_dir_ / "start.json", "{\"version\": 1, \"room\": \"ST10D\"}\n");
        const std::string old_note = mode_start_note();
        DoorIn di;
        bool door = false;
        {
            std::lock_guard<std::mutex> lk(door_in_mu_);
            auto it = door_in_.find("ST10D");
            door = it != door_in_.end();
            if (door) di = it->second;
        }
        const bool through = mode_start_from_state(nullptr, msg, true);
        const json sj3 = json::parse(text_of(mode_dir_ / "start.json"), nullptr, false);
        check(old_note.find("no place") != std::string::npos && door && through && sj3.is_object() && sj3.value("room", "") == "ST10D" &&
                  sj3.value("at", json()) == json::array({di.x, di.y, di.z, di.rot}) && sj3.value("scene", -1) == di.scene,
              "an old start without its place (\"" + old_note + "\"), written again: " + msg +
                  strfmt(" - (%d, %d, %d) facing %d, scene %d", di.x, di.y, di.z, di.rot, di.scene));
        // a room no door leads into: nothing written, why said
        const std::string nodoor = "{\"version\": 1, \"room\": \"ST999\"}\n";
        write_text(mode_dir_ / "start.json", nodoor);
        const bool none = mode_start_from_state(nullptr, msg, true);
        check(!none && text_of(mode_dir_ / "start.json") == nodoor && msg.find("No door leads into") != std::string::npos, "a room no door leads into: " + msg);
        mode_start_clear();
        check(!fs::exists(mode_dir_ / "start.json", ec) && mode_.start.empty() && mode_read(mode_dir_, m) && m.start.empty(), "No start: the game's NEW GAME");
        ts_ = keep;
        mode_new_game();
        wait = 10;
        step = 4;
        return;
    }
    if (step == 4) {
        const fs::path dry = !test_dry_.empty() ? u8path(test_dry_) : u8path(shot_path + ".test_dry.txt");
        const std::string t = text_of(dry);
        const std::string want_dir = "env: DC_MODES_DIR=" + path_u8(fs::absolute(modes_root()));
        check(t.find("env: DC_TEST_MODE=probe_mode\n") != std::string::npos && t.find("DC_SS_FILE") == std::string::npos &&
                  t.find("DC_TEST_ROOM") == std::string::npos && (pub ? t.find("DC_MODES_DIR") == std::string::npos : t.find(want_dir) != std::string::npos),
              "New game of the mode: DC_TEST_MODE, no quicksave, no room" + std::string(pub ? "" : ", DC_MODES_DIR"));
        say("      | " + t.substr(0, t.find('\n')));
        size_t q = 0;
        while ((q = t.find("env: ", q)) != std::string::npos) {
            const size_t e = t.find('\n', q);
            say("      | " + t.substr(q, e - q));
            q = e;
        }
        del_dir = mode_dir_;
        mode_set(fs::path());
        check(!mode_on() && same_dir(work_root(), lights) && labels().find("mode:") == std::string::npos && room_under_file(*f, "lights.json").empty() &&
                  same_dir(room_file(*f, "lights.json"), lr / "lights.json"),
              "back to the game: the work folder " + path_u8(work_root()) + ", the layers " + labels());
        // (S131) Delete: another mode beside it, kept; a folder that is not a mode of the list - refused; the probe's mode worked
        // in again - its build runs: not deleted
        std::error_code ec;
        modes_scan();
        std::string kid, kerr, dmsg;
        mode_new_place("KEEP MODE", kid, keep_dir);
        ModeInfo km;
        km.id = kid;
        km.title = "KEEP MODE";
        km.base = "easy";
        km.order = 99;
        const bool kw = mode_write(keep_dir, km, kerr);
        keep_json = text_of(keep_dir / "mod.json");
        check(kw && !keep_json.empty(), "another mode beside it: " + path_u8(keep_dir) + " " + kerr);
        const bool refused = !modes_delete(lights, dmsg);
        check(refused && fs::is_regular_file(lights / "mod.json", ec), "Delete of a folder that is not a mode of the list (Lights): " + dmsg);
        mode_set(del_dir);
        if (job_) {
            const bool r = modes_delete(del_dir, dmsg);
            check(!r && mode_on() && fs::is_regular_file(del_dir / "mod.json", ec), "a job running (the mode's build): " + dmsg);
        } else
            say("      | no job after Work in this mode: Delete during a job not checked");
        step = 5;
        return;
    }
    if (step == 5) {
        std::error_code ec;
        check(mode_on() && same_dir(mode_dir_, del_dir), "the probe's mode worked in again: " + work_label());
        modes_scan();
        for (int i = 0; i < (int)modes_list_.size(); i++)   // picked in the list, as for the window's Delete...
            if (same_dir(modes_list_[(size_t)i].first, del_dir)) {
                modes_sel_ = i;
                modes_edit_ = modes_list_[(size_t)i].second;
            }
        bool pk0 = false;
        if (pub) {
            packs_rescan();
            for (const ModPack& p : packs_.packs) pk0 = pk0 || same_dir(mods / u8path(p.dir), del_dir);
        }
        std::string dmsg;
        const bool del = modes_delete(del_dir, dmsg);
        check(del && !fs::exists(del_dir, ec), "Delete: " + dmsg);
        check(!mode_on() && same_dir(work_root(), lights) && labels().find("mode:") == std::string::npos,
              "back to the game first: the work folder " + path_u8(work_root()) + ", the layers " + labels());
        bool listed = false, kept = false;
        for (const auto& x : modes_list_) {
            listed = listed || same_dir(x.first, del_dir);
            kept = kept || same_dir(x.first, keep_dir);
        }
        check(!listed && modes_sel_ == -1, strfmt("the list without it (%d mode(s) left), nothing picked", (int)modes_list_.size()));
        check(kept && text_of(keep_dir / "mod.json") == keep_json, "the other mode kept as it was: " + path_u8(keep_dir));
        if (pub) {
            bool pk1 = false;
            for (const ModPack& p : packs_.packs) pk1 = pk1 || same_dir(mods / u8path(p.dir), del_dir);
            check(pk0 && !pk1, "Mod packages: its package there before, gone after");
        }
        say("      | deleted: " + path_u8(del_dir));   // the run's script looks for it in the Recycle Bin
        for (int i = 0; i < (int)modes_list_.size(); i++)   // the window with the question asked for the other one (the shot), not answered
            if (same_dir(modes_list_[(size_t)i].first, keep_dir)) {
                modes_sel_ = i;
                modes_edit_ = modes_list_[(size_t)i].second;
            }
        show_modes_ = true;
        modes_del_dir_ = keep_dir;
        modes_del_ask_ = true;
        finish();
        step = 6;
    }
}

}  // namespace dc
