// 09.11.2026 (S25): gamefind.h. The lines are read as the CLI's scenariodump and the Script page read them (scn_parse: IF with
// its conditions on one line, REPEAT, the commands), the events named as App::sub_titles names them, the words as the Script
// page's (texts with the font's signs, places in metres, turns in degrees, flags by name)
#include "gamefind.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>

#include "placement.h"   // key_item_of_bit
#include "scenario.h"
#include "scn_ops.h"
#include "scn_scenes.h"
#include "script.h"
#include "ui_names.h"    // pos_text

namespace dc {

std::string find_lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

namespace {

std::string akey(const ScriptAtom& a) { return a.old >= 0 ? strfmt("@%04X", (unsigned)a.old) : strfmt("#%d", a.nid); }

// a field that is a place (as ui_scenario.cpp's scn_place_field)
bool place_field(const char* name) {
    static const char* places[] = {"place", "point", "target", "eye", "camera target", "camera eye"};
    for (const char* pn : places)
        if (strcmp(name, pn) == 0) return true;
    return false;
}

// the number in the room's texts (All texts "ROOM/N") of the text a field points at (as ui_scenario.cpp's sym_text_index): the
// room's text that starts there, else the one of the text atom it is in; -1 - a new text, or one Texts does not list
int text_index(const RoomInfo& r, const std::vector<ScriptAtom>& atoms, const ScriptSym& sy) {
    if (sy.tnew >= 0) return -1;
    for (size_t k = 0; k < r.strings.size(); k++)
        if (r.strings[k].off - r.script_off == sy.target) return (int)k;
    for (const ScriptAtom& s2 : atoms) {
        if (s2.kind != ScriptAtom::STRING || s2.old < 0 || sy.target < (uint32_t)s2.old || sy.target >= (uint32_t)s2.old + s2.old_len) continue;
        for (size_t k = 0; k < r.strings.size(); k++)
            if (r.strings[k].off - r.script_off == (uint32_t)s2.old + s2.text_from) return (int)k;
        return -1;
    }
    return -1;
}

void add_unique(std::vector<int>& v, int x) {
    if (std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
}

// a door lock that is an item (scn_lock_name: 0 none, 1-3 and 6-8 the locks and cards, 253-255 never opens)
bool lock_item(int v) { return v != 0 && v != 1 && v != 2 && v != 3 && v != 6 && v != 7 && v != 8 && v < 253; }

struct Room {
    const std::string& stem;
    const RoomInfo& r;
    const std::vector<ScriptAtom>& at;
    std::vector<int>& key_items;   // bit -> the item of bank 11's flag (-2: not looked up yet)
};

// what a command names: flags (a key item's of bank 11 - its item too), items, rooms, enemy kinds, the room's texts
void names_of(const ScriptAtom& a, Room& R, FindLine& L) {
    if (a.kind != ScriptAtom::OP || a.b.empty()) return;
    if (const ScnOp* o = scn_op(a))
        for (const ScnField& f : o->fields) {
            const int v = scn_get(a, f);
            switch (f.t) {
            case FT_FLAG:
                add_unique(L.flags, v);
                if (v / 1000 == 11 && v % 1000 < 256) {
                    int& it = R.key_items[v % 1000];
                    if (it == -2) it = key_item_of_bit(v % 1000);
                    if (it >= 0) add_unique(L.items, it);
                }
                break;
            case FT_ITEM: if (v != 255) add_unique(L.items, v); break;
            case FT_LOCK: if (lock_item(v)) add_unique(L.items, v); break;
            case FT_ROOMCODE: if (v) add_unique(L.rooms, v); break;
            case FT_KIND: if (v) add_unique(L.kinds, v); break;
            default: break;
            }
        }
    for (const ScriptSym& sy : a.syms)
        if (sy.type == 2) {
            const int ti = text_index(R.r, R.at, sy);
            if (ti >= 0) add_unique(L.texts, ti);
        }
}

// the lines of a room's script
void lines_of(Room& R, const ScriptImage& im, const std::map<int, std::string>& names, FindIndex& out) {
    const std::vector<ScriptAtom>& at = R.at;
    const Scenario s = scn_parse(im, at);
    // the events by what starts them (App::sub_titles). 09.12.2026 (S115): scn_routine_names - title: the name the lines say a
    // routine by ("Room start", "Camera N", "Event N"), ev_name: the event's name in the results ("Zone 9: Regina enters",
    // "Event 14 (started by Room start)"); a studio scene by its name in both
    std::set<int> cam;
    for (const CameraRec& c : R.r.cameras) cam.insert(c.raw[2]);
    const int n = (int)script_dir_atoms(im, at).size();
    std::map<int, std::string> title = scn_routine_names(at, n, cam, false), ev_name = scn_routine_names(at, n, cam, true);
    for (const ScnRegion& g : s.regions) {
        if (g.subs.empty()) continue;
        for (const ScnNode& nd : g.nodes) {
            ScnScene sc;
            if (!scn_scene_detect(at, nd, sc)) continue;
            const char* sn = sc.kind == SCENE_LEAP_IN ? "Raptor leaps in (window scene)" : "Raptor comes in (door scene)";
            for (int k : g.subs) title[k] = ev_name[k] = sn;
            break;
        }
    }
    ScnRoomNames rn;
    scn_room_names(at, rn);
    ScnCtx nm;
    scn_ctx_bind(nm, rn);
    nm.sub = [&title](int k) {
        auto it = title.find(k);
        return it == title.end() ? strfmt("event %d", k) : it->second;
    };
    nm.text = [&at](const ScriptSym& sy) { return script_text_quote(at, sy, 48, true); };
    nm.flag = [&names](int k) {
        auto it = names.find(k);
        return it == names.end() ? std::string() : it->second;
    };
    nm.units = [](const ScnField& f, const int* v) -> std::string {
        if (f.t == FT_TURN) return strfmt("%d\xC2\xB0", (int)lround(v[0] * 360.0 / 4096.0));
        return place_field(f.name) ? pos_text(v, "xyz") : std::string();
    };
    // 09.11.2026 (S27): the keypads - an event zone (0x28 type 3: its subroutine at +30, corners at +4) that runs the keypad's
    // subroutine, else one that runs a subroutine calling (0x0F) or forking (0x01) it, three steps up at most
    const int stage = R.stem.size() > 2 ? R.stem[2] - '0' : 0;
    std::map<int, std::vector<int>> callers;
    std::map<int, const ScriptAtom*> zone_of;
    for (const ScriptAtom& a : at) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
        if ((a.b[0] == 0x01 || a.b[0] == 0x0F) && a.sub >= 0) callers[(int16_t)le16(&a.b[2])].push_back(a.sub);
        if (a.b[0] == 0x28 && a.b.size() >= 32 && a.b[2] == 3) zone_of.emplace((int)le16(&a.b[30]), &a);
    }
    auto keypad_zone = [&](int sub) -> const ScriptAtom* {
        std::vector<int> now{sub};
        std::set<int> seen{sub};
        for (int depth = 0; depth < 4 && !now.empty(); depth++) {
            for (int s : now) {
                auto z = zone_of.find(s);
                if (z != zone_of.end()) return z->second;
            }
            std::vector<int> up;
            for (int s : now) {
                auto c = callers.find(s);
                if (c == callers.end()) continue;
                for (int k : c->second)
                    if (seen.insert(k).second) up.push_back(k);
            }
            now = std::move(up);
        }
        return nullptr;
    };
    std::string ev;
    auto push = [&](FindLine& L) {
        L.room = R.stem;
        L.sub = ev;
        L.hay = find_lower(R.stem + " " + ev + " " + L.phrase);
        for (int k : L.flags) L.hay += strfmt(" flag %d/%d", k / 1000, k % 1000);
        const int li = (int)out.lines.size();
        for (int ti : L.texts) out.text_lines[R.stem + "/" + std::to_string(ti)].push_back(li);
        out.lines.push_back(std::move(L));
    };
    std::function<void(const std::vector<ScnNode>&)> walk = [&](const std::vector<ScnNode>& ns) {
        for (const ScnNode& nd : ns) {
            if (nd.k == ScnNode::DATA || nd.atom < 0 || nd.atom >= (int)at.size()) continue;
            const ScriptAtom& a = at[nd.atom];
            FindLine L;
            L.key = akey(a);
            if (nd.k == ScnNode::IF) {   // the condition and its jump: one line (the Script's key of it - the jump's)
                std::vector<const ScriptAtom*> ca;
                for (int k : nd.cond)
                    if (k >= 0 && k < (int)at.size()) {
                        ca.push_back(&at[k]);
                        names_of(at[k], R, L);
                    }
                L.phrase = scn_if_phrase(ca, a, nm);
                if (!ca.empty() && !ca.back()->b.empty()) nm.last_test = ca.back()->b[0];
                push(L);
                walk(nd.a);
                if (nd.atom2 >= 0) walk(nd.b);
                continue;
            }
            if (nd.k == ScnNode::LOOP) {
                L.phrase = strfmt("Repeat %d times", a.b.size() >= 6 ? (int)le16(&a.b[4]) : 0);
                push(L);
                walk(nd.a);
                continue;
            }
            if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
            const uint8_t op = a.b[0];
            const bool jmp = op == 0x09 || op == 0x0A || op == 0x0B || op == 0x0C || op == 0x0E || op == 0x17;
            L.phrase = jmp ? scn_jump_phrase(a, nm) : scn_line_phrase(a, nm);
            names_of(a, R, L);
            if (a.b.size() >= 4 && op == 0x22) {
                nm.sel_cat = a.b[1];
                nm.sel_num = a.b[2];
            }
            if (scn_is_cond_op(op)) nm.last_test = op;
            push(L);
            const int row = op == 0x42 && a.b.size() >= 4 ? keypad_code_row(stage, a.b[2], a.b[3]) : -1;
            if (row >= 0) {
                FindKeypad K;
                K.room = R.stem;
                K.line = (int)out.lines.size() - 1;
                K.stage = stage;
                K.type = a.b[2];
                K.variant = a.b[3];
                K.row = row;
                if (const ScriptAtom* z = keypad_zone(a.sub)) {
                    K.zone = true;
                    K.zone_index = z->b[1];
                    for (int k = 0; k < 8; k++) K.quad[k] = (int16_t)le16(&z->b[4 + k * 2]);
                }
                out.keypads.push_back(K);
            }
        }
    };
    for (const ScnRegion& g : s.regions) {
        if (g.subs.empty()) continue;
        const auto e = ev_name.find(g.subs[0]);   // (S115) the event's name
        ev = e != ev_name.end() ? e->second : nm.sub(g.subs[0]);
        nm.sel_cat = nm.sel_num = 0;
        nm.last_test = -1;
        walk(g.nodes);
    }
}

// one room file: its texts and its lines (the work folder's script.txt over the disc's)
void index_room(const DiscFile& f, Disc& d, const fs::path& work, const std::map<int, std::string>& names, std::vector<int>& key_items,
                FindIndex& out) {
    Bytes raw;
    if (!d.read_file(f, raw)) {
        out.failed++;
        return;
    }
    for (const RamBlock& b : ram_blocks(raw, parse_container(raw))) {   // the room block, as analyze() finds it
        RoomInfo r;
        if (b.dest != 0x80100000 || !parse_room(b.data, b.dest, r)) continue;
        out.rooms.push_back(f.stem);
        for (size_t i = 0; i < r.strings.size(); i++) {
            TextRow t;
            t.id = f.stem + "/" + std::to_string(i);
            t.room = f.stem;
            t.index = (int)i;
            t.game = t.text = t.disc = r.strings[i].text;
            out.texts.push_back(std::move(t));
        }
        if (!r.script_size) return;
        ScriptImage im;
        std::string err;
        if (!script_decompose(b.data, r, im, err)) {
            out.failed++;
            return;
        }
        std::vector<ScriptAtom> at = im.atoms;
        if (!work.empty()) {
            Bytes sb;
            if (read_file(work / "rooms" / u8path(f.stem) / "script.txt", sb)) {
                std::vector<ScriptAtom> mine;
                if (script_from_text(im, std::string(sb.begin(), sb.end()), mine, err)) at = std::move(mine);
                else out.broken.push_back(f.stem + ": " + err);
            }
        }
        Room R{f.stem, r, at, key_items};
        lines_of(R, im, names, out);
        return;
    }
}

}  // namespace

void find_index_build(Disc& d, const fs::path& work, const std::map<int, std::string>& flag_names, FindIndex& out,
                      std::atomic<int>* done, std::atomic<int>* total, const std::atomic<bool>* cancel) {
    const auto t0 = std::chrono::steady_clock::now();
    out = FindIndex();
    out.work = work;
    std::vector<const DiscFile*> rooms;
    for (auto& f : d.files)
        if (f.cat == "rooms") rooms.push_back(&f);
    std::sort(rooms.begin(), rooms.end(), [](const DiscFile* a, const DiscFile* b) { return a->name < b->name; });
    if (total) *total = (int)rooms.size();
    std::vector<int> key_items(256, -2);
    for (const DiscFile* f : rooms) {
        if (cancel && cancel->load()) return;
        index_room(*f, d, work, flag_names, key_items, out);
        if (done) (*done)++;
    }
    texts_collect_program(out.texts);
    if (!work.empty()) texts_read_mods(work, out.texts);
    out.text_hay.reserve(out.texts.size());
    for (const TextRow& t : out.texts) {
        std::string h = font_signs(t.text);
        if (t.game != t.text) h += "\n" + font_signs(t.game);
        out.text_hay.push_back(find_lower(h));
    }
    for (int i = 0; i < (int)out.lines.size(); i++) {   // the lines that name each thing (a query does not walk every line)
        const FindLine& l = out.lines[i];
        for (int x : l.flags) out.by_flag[x].push_back(i);
        for (int x : l.items) out.by_item[x].push_back(i);
        for (int x : l.kinds) out.by_kind[x].push_back(i);
        for (int x : l.rooms) out.by_room[x].push_back(i);
    }
    for (auto& kv : out.by_flag) out.flag_keys.push_back(kv.first);
    for (auto& kv : out.by_kind) out.kinds.push_back(kv.first);
    std::sort(out.rooms.begin(), out.rooms.end());
    out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace dc
