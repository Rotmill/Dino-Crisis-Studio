// 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): doors of the rooms. The door line of the Script view - where it leads by the room's
// name, the arrival picked by a click on the floor of that room; the room map - every room by stage, the doors of their scripts
// as arrows (drag an arrow's head onto another room: the door leads there, then its arrival is picked the same way)
#include <imgui.h>
#include <imgui_internal.h>   // 08.11.2026 (S22d): ClosePopupsExceptModals (--room-add-probe)

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>
#include <sstream>

#include "i18n.h"
#include "placement.h"
#include "scn_ops.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

// 0xSRR of a room's name ("ST10A" -> 0x10A); -1 - not a room of a stage (ST1...ST9 are the stages' own files)
int room_id(const std::string& stem) {
    if (stem.size() != 5 || stem[0] != 'S' || stem[1] != 'T') return -1;
    int v = 0;
    for (int k = 2; k < 5; k++) {
        const char ch = stem[k];
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

MapDoor door_of(const uint8_t* p, const std::string& key) {
    MapDoor d;
    d.key = key;
    d.zone = p[1];
    d.to = le16(p + 28);
    d.x = s16(p + 30);
    d.y = s16(p + 32);
    d.z = s16(p + 34);
    d.rot = s16(p + 36);
    d.lock = p[40];
    for (int k = 0; k < 8; k++) d.q[k] = s16(p + 4 + k * 2);   // 09.11.2026 (S27): the zone's corners (the map joins rooms at them)
    return d;
}

// the doors of a script text (script.txt, RoomEdit::script): the lines "@XXXX" / "#N" with the 48 bytes of a door
void doors_of_text(const std::string& t, std::vector<MapDoor>& out) {
    std::istringstream all(t);
    std::string line;
    while (std::getline(all, line)) {
        const size_t sc = line.find(';');
        if (sc != std::string::npos) line.resize(sc);
        std::istringstream ss(line);
        std::string key, tok;
        if (!(ss >> key) || (key[0] != '@' && key[0] != '#')) continue;
        uint8_t b[48];
        int n = 0;
        bool ok = true;
        while (ok && ss >> tok) {
            ok = n < 48 && tok.size() == 2 && isxdigit((unsigned char)tok[0]) && isxdigit((unsigned char)tok[1]);
            if (ok) b[n++] = (uint8_t)strtol(tok.c_str(), nullptr, 16);
        }
        if (ok && n == 48 && b[0] == 0x28 && b[2] == 0) out.push_back(door_of(b, key));
    }
}

// the doors of a room as the disc has it (the script of its room block; keys of the game's lines); out null - none wanted.
// 09.11.2026 (S27): geo - its floor plan (the collision's floors by level, the walls that are on). S27b: cal - what the map of
// the game puts it on its plate by (its bounds, camera zones, the door zones of the disc: one a zone and room led to)
void doors_of_disc(Disc& d, const DiscFile& f, std::vector<MapDoor>* out, MapGeo* geo, MapCalRoom* cal) {
    Bytes raw;
    if (!d.read_file(f, raw)) return;
    for (auto& blk : ram_blocks(raw, parse_container(raw))) {
        if (blk.dest != 0x80100000) continue;
        RoomInfo r;
        if (!parse_room(blk.data, blk.dest, r)) return;
        if (cal) {
            const uint32_t o2 = r.ptr[2] - blk.dest;
            if (r.ptr[2] >= blk.dest && (size_t)o2 + 0x11C <= blk.data.size()) {
                const uint8_t* b = &blk.data[o2 + 0x114];
                cal->bounds[0] = s16(b);
                cal->bounds[1] = s16(b + 2);
                cal->bounds[2] = le16(b + 4);
                cal->bounds[3] = le16(b + 6);
                cal->ok = cal->bounds[2] > 0 && cal->bounds[3] > 0;
            }
            for (const CameraRec& c : r.cameras) {
                std::array<int, 8> q;
                for (int k = 0; k < 8; k++) q[k] = s16(c.raw + 4 + 2 * k);
                cal->cams.push_back(q);
            }
        }
        if (geo && r.coll.ok) {
            for (size_t row = 0; row < r.coll.floors.size(); row++)
                for (const FloorRec& fl : r.coll.floors[row]) {
                    const int lv = row > 0 ? (int)row - 1 : 0;
                    if (fl.type == 1) geo->floors.push_back({fl.x - (int)fl.sx, fl.z - (int)fl.sx, fl.x + (int)fl.sx, fl.z + (int)fl.sx, lv});
                    else geo->floors.push_back({fl.x, fl.z, fl.x + (int)fl.sx, fl.z + (int)fl.sz, lv});
                    geo->top = std::max(geo->top, lv);
                }
            for (const auto& row : r.coll.walls)
                for (const WallRec& w : row) {
                    if (w.attr & 0x8000) continue;
                    if (w.type == 1) geo->walls.push_back({w.x - (int)w.sx, w.z - (int)w.sx, w.x + (int)w.sx, w.z + (int)w.sx});
                    else geo->walls.push_back({w.x, w.z, w.x + (int)w.sx, w.z + (int)w.sz});
                }
        }
        if (!out && !cal) return;
        std::set<uint32_t> seen;
        std::set<std::pair<int, int>> zones;   // (cal) a zone and the room it leads to once
        for (auto& o : script_walk(blk.data, r.script_off, r.script_size, r.script_dir)) {
            if (o.op != 0x28 || o.size < 48 || (size_t)r.script_off + o.pc + 48 > blk.data.size() || !seen.insert(o.pc).second) continue;
            const uint8_t* p = &blk.data[r.script_off + o.pc];
            if (p[2] != 0) continue;
            if (out) out->push_back(door_of(p, strfmt("@%04X", (unsigned)o.pc)));
            if (cal && zones.insert({p[1], le16(p + 28)}).second) {
                MapCalDoor cd;
                for (int k = 0; k < 8; k++) cd.q[k] = s16(p + 4 + k * 2);
                cd.cx = (cd.q[0] + cd.q[2] + cd.q[4] + cd.q[6]) / 4.0f;
                cd.cz = (cd.q[1] + cd.q[3] + cd.q[5] + cd.q[7]) / 4.0f;
                cd.to = le16(p + 28);
                cd.mapid = p[39];
                cal->doors.push_back(cd);
            }
        }
        return;
    }
}

std::string bytes_hex(const Bytes& b) {
    std::string s;
    for (size_t k = 0; k < b.size(); k++) s += strfmt(k ? " %02X" : "%02X", b[k]);
    return s;
}

// 01.11.2026 (batch1, review: the Lock combo and the map said scn_lock_name's English in the Russian UI): a lock by name in the UI's
// language, a key item as "Key: <item>" everywhere (scn_lock_name stays the English of the scenario lines)
std::string lock_label(int v) {
    switch (v) {
    case 0: return T("No lock", "Без замка");
    case 1: return T("Locked from the other side", "Заперта с той стороны");
    case 2: return T("Opens from this side", "Открывается с этой стороны");
    case 3: return T("DDK lock", "Замок DDK");
    case 6: return T("Key card Lv.C", "Ключ-карта Lv.C");
    case 7: return T("Key card Lv.B", "Ключ-карта Lv.B");
    case 8: return T("Key card Lv.A", "Ключ-карта Lv.A");
    case 0xFD: return T("No need to enter now", "Сейчас входить незачем");
    case 0xFE: return T("Lift does not work", "Лифт не работает");
    case 0xFF: return T("Locked", "Заперта");
    default: {
        const std::string n = item_name(v);
        return strfmt(T("Key: %s", "Ключ: %s"), n.empty() ? strfmt(T("item %d", "предмет %d"), v).c_str() : n.c_str());
    }
    }
}

}  // namespace

bool door_line(const ScriptAtom& a) { return a.kind == ScriptAtom::OP && a.b.size() >= 48 && a.b[0] == 0x28 && a.b[2] == 0; }

// 08.11.2026 (S22e): the Room tab's kind of a Script line - 3 a door, 4 a zone (the tests of dz_rows), 5 a light, 6 an effect or a
// sound, 7 an event shot (sl_rows: with a place in the room); -1: none of them
int line_room_kind(const ScriptAtom& a) {
    if (a.kind != ScriptAtom::OP || a.b.empty()) return -1;
    if (scn_quad_at(a) >= 0) return door_line(a) ? 3 : a.b[2] >= 1 && a.b[2] <= 11 && a.b[2] != 4 ? 4 : -1;
    const int op = a.b[0];
    const int k = op == 0x5F ? 5 : op == 0x42 || op == 0x55 ? 6 : op == 0x2E || op == 0x4C ? 7 : -1;
    return k >= 0 && !scn_points(a).empty() ? k : -1;
}

const DiscFile* App::room_file(int code) const {
    for (auto& f : disc_.files)
        if (f.cat == "rooms" && room_id(f.stem) == code) return &f;
    return nullptr;
}

// 02.11.2026 (4.2 rest, F16): one name of a room everywhere. 02.11.2026 (b2b fixes): its code alone - the tree's hint ("1-02")
// only spells the code again; a place name read from the disc or the program would go here
std::string App::room_label(const DiscFile& f) const { return f.stem; }

std::string App::room_label(const std::string& stem) const {
    for (auto& f : disc_.files)
        if (f.cat == "rooms" && f.stem == stem) return room_label(f);
    return stem;
}

std::string App::room_label(int code) const {
    if (const DiscFile* f = room_file(code)) return room_label(*f);
    return room_code(code) + T(" (not on this disc)", " (нет на диске)");
}

// ---------------------------------------------------------------- the door line (the Script view's panel)
bool App::door_inspector(Loaded& L, ScriptAtom& a) {
    RoomEdit& E = L.ed;
    bool changed = false;
    const int to = le16(&a.b[28]);
    const std::string key = scn_key(a);
    const float w = ImGui::GetContentRegionAvail().x * 0.6f;
    {   // 02.11.2026 (item 20, the rest): the door the game shows in this door's scene, from mods - the mark of an enemy's panel
        std::string sf;
        const MvEntryP me = mods_of_door(a.b.data(), &sf);
        mods_mark(me);
        if (mods_probe_ && me && me->state.load() == 1 && mv_probe_mark_.empty()) {
            mv_probe_mark_ = strfmt("door %s (scene %d, %s): Model from mods (%s)", key.c_str(), a.b[38], sf.c_str(), me->rel.c_str());
            mods_probe_write();
        }
    }
    // where it leads: the rooms by name as the tree has them, a search on top
    ImGui::SetNextItemWidth(w);
    if (ImGui::BeginCombo(T("Leads to", "Ведёт в"), room_label(to).c_str(), ImGuiComboFlags_HeightLargest)) {
        if (ImGui::IsWindowAppearing()) {
            door_find_[0] = 0;
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##find", T("Search", "Поиск"), door_find_, sizeof door_find_);
        const std::string q = upper(door_find_);
        std::vector<const DiscFile*> rooms;
        for (auto& f : disc_.files) if (f.cat == "rooms" && room_id(f.stem) >= 0) rooms.push_back(&f);
        std::sort(rooms.begin(), rooms.end(), [](const DiscFile* x, const DiscFile* y) { return x->name < y->name; });
        for (const DiscFile* f : rooms) {
            const int id = room_id(f->stem);
            const std::string lb = room_label(*f);
            if (!q.empty() && upper(lb).find(q) == std::string::npos) continue;
            if (ImGui::Selectable(lb.c_str(), id == to) && id != to) {
                put16(&a.b[28], (uint16_t)id);
                // 01.11.2026 (batch1): the arrival from a door that arrives there already, said until it is picked
                const std::string from = door_arrival_guess(L, key, id, a.b.data());
                door_unpicked_[L.c.file->stem + " " + key] = DoorUnpicked{a.b, from};
                E.hist_next = strfmt(T("Lead door %d to %s", "Направление: Дверь %d в %s"), a.b[1], room_label(*f).c_str());   // (b2b_wording, finding 25)
                changed = true;
            }
            if (id == to && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
        }
        ImGui::EndCombo();
    }
    // where she arrives there, the way she faces; 01.11.2026 (batch1): led elsewhere and not picked yet - said
    auto un = door_unpicked_.find(L.c.file->stem + " " + key);
    if (un != door_unpicked_.end() && un->second.b == a.b) {
        const std::string s = un->second.from.empty()
                                  ? std::string(T("Arrival not picked: still the point of the old room", "Прибытие не указано: всё ещё точка старой комнаты"))
                                  : strfmt(T("Arrival not picked: taken from a door of %s", "Прибытие не указано: взято у двери из %s"),
                                           room_label(un->second.from).c_str());
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", s.c_str());
    }
    int xyz[3] = {s16(&a.b[30]), s16(&a.b[32]), s16(&a.b[34])};
    ImGui::SetNextItemWidth(w);
    // 02.11.2026 (4.2.22): the one position field - metres, up positive (the bytes stay the game's mm, Y down)
    if (pos_field(T("Arrival", "Прибытие"), xyz, "xyz", -32768, 32767, T("Where she stands in that room", "Где она стоит в той комнате"))) {
        for (int k = 0; k < 3; k++) put16(&a.b[30 + k * 2], (uint16_t)(int16_t)std::clamp(xyz[k], -32768, 32767));
        E.hist_next = strfmt(T("Set the arrival of door %d", "Прибытие: Дверь %d"), a.b[1]);
        changed = true;
    }
    int r = s16(&a.b[36]) & 4095;
    if (r >= 2048) r -= 4096;
    int deg = (int)lround(r * 360.0 / 4096.0);
    ImGui::SetNextItemWidth(w);
    if (ImGui::SliderInt(T("Turn (°)", "Поворот (°)"), &deg, -180, 180, "%d")) {   // 02.11.2026 (b2 fixes, finding 20): as every turn field
        put16(&a.b[36], (uint16_t)(int16_t)lround(deg * 4096.0 / 360.0));
        E.hist_next = strfmt(T("Set the arrival of door %d", "Прибытие: Дверь %d"), a.b[1]);
        changed = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Where she faces on arrival", "Куда она смотрит по прибытии"));
    const DiscFile* tf = room_file(to);
    ImGui::BeginDisabled(!tf);
    if (ImGui::Button(T("Pick arrival point", "Указать точку прибытия"))) door_pick_begin(L.c.file, key, tf, false);   // (batch1) as the map
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", tf ? T("That room opens: click its floor where she arrives", "Откроется та комната: щёлкни по полу, где она появится")
                                   : T("That room is not on this disc", "Этой комнаты нет на диске"));
    // the lock: by name (a key item by its name); the flag that keeps it unlocked as the flags of the other lines
    const int lk = a.b[40];
    ImGui::SetNextItemWidth(w);
    const bool lock_open = ImGui::BeginCombo(T("Lock", "Замок"), lock_label(lk).c_str(), ImGuiComboFlags_HeightLargest);
    if (!lock_open && door_lock_probe_ > 0 && door_lock_probe_ < 100) {   // --door-lock: where a click opens it
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        door_lock_rect_[0] = r0.x; door_lock_rect_[1] = r0.y; door_lock_rect_[2] = r1.x; door_lock_rect_[3] = r1.y;
        door_lock_rect_frame_ = frame_no;
    }
    if (lock_open) {
        if (door_lock_probe_ > 0 && door_lock_probe_ < 100) door_lock_rows_.clear();
        // 01.11.2026 (batch1, review: about a hundred rows with no search, English in the Russian UI): a search on top, as Leads to
        if (ImGui::IsWindowAppearing()) {
            door_find_[0] = 0;
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##lockfind", T("Search", "Поиск"), door_find_, sizeof door_find_);
        const std::string q = upper(door_find_);
        // 02.11.2026 (4.2 batch1 F14, review: "keys used by other doors listed first"): the key items the other doors lock with
        // at the top of the keys, how many doors dim beside (the room map's scan of every room, started here once)
        if (!map_have_ && !map_busy_.load() && !map_ready_.load()) map_scan_start();
        map_take();
        const std::map<int, int> used = door_keys_used(L.c.file, key);
        auto row = [&](int k, int doors) {
            const std::string n = lock_label(k);
            if (!q.empty() && upper(n).find(q) == std::string::npos) return;
            ImGui::PushID(k);
            if (ImGui::Selectable(n.c_str(), k == lk) && k != lk) {
                a.b[40] = (uint8_t)k;
                E.hist_next = strfmt(T("Change the lock of door %d", "Замок: Дверь %d"), a.b[1]);
                changed = true;
            }
            if (doors > 0) {
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Other doors that open with it: %d", "Других дверей с этим ключом: %d"), doors);
                ImGui::SameLine();
                ImGui::TextDisabled(doors == 1 ? T("1 door", "1 дверь") : T("%d doors", "дверей: %d"), doors);
            }
            if (k == lk && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            if (door_lock_probe_ > 0 && door_lock_probe_ < 100) door_lock_rows_.push_back(doors > 0 ? strfmt("%s (%d)", n.c_str(), doors) : n);
            ImGui::PopID();
        };
        static const int locks[] = {0, 1, 2, 3, 6, 7, 8, 0xFD, 0xFE, 0xFF};
        for (int k : locks) row(k, 0);
        ImGui::Separator();
        for (const auto& u : used)   // a key item: used up when the door opens
            if (!item_name(u.first).empty()) row(u.first, u.second);
        if (!used.empty()) ImGui::Separator();
        for (int id = 9; id < 0x70; id++)
            if (!item_name(id).empty() && !used.count(id)) row(id, 0);
        ImGui::EndCombo();
    }
    if (lk != 0) {
        // 02.11.2026 (4.2.16): the flag set once it is unlocked (bank 9) by name, from the list of that bank (the doors that share it)
        int k = 9000 + a.b[39];
        if (flag_pick(T("Unlocked flag", "Флаг «отперта»"), k, 9, 9, 0, w)) {
            a.b[39] = (uint8_t)(k % 1000);
            E.hist_next = strfmt(T("Change the unlocked flag of door %d", "Флаг «отперта»: Дверь %d"), a.b[1]);
            changed = true;
        }
    }
    return changed;
}

// the door line `key` of room f leads to `to`, at[0..2] x, y, z, at[3] the facing (nullptr - kept): one step of the history
bool App::door_set(const DiscFile* f, const std::string& key, int to, const int* at, std::string& why) {
    Loaded* L = f ? load(f) : nullptr;
    if (!L || !L->c.is_room) { why = T("Not applied: the room does not read", "Не применено: комната не читается"); return false; }
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    if (E.script_newer || !scenario_sync(*L)) { why = T("Not applied: the script does not read", "Не применено: скрипт не читается"); return false; }
    ScriptAtom* a = nullptr;
    for (auto& x : E.scn_atoms) if (door_line(x) && scn_key(x) == key) a = &x;
    if (!a) { why = T("Not applied: that door line is gone", "Не применено: этой строки двери больше нет"); return false; }
    room_flush(*L);   // a change of the room not recorded yet - a step of its own
    const std::vector<uint8_t> before = a->b;
    put16(&a->b[28], (uint16_t)to);
    // 01.11.2026 (batch1, review: led elsewhere, it kept the old room's arrival): no point given - the one of a door that arrives
    // there already
    const bool led = !at && le16(&before[28]) != to;
    const std::string from = led ? door_arrival_guess(*L, key, to, a->b.data()) : std::string();
    if (at) {
        for (int k = 0; k < 3; k++) put16(&a->b[30 + k * 2], (uint16_t)(int16_t)std::clamp(at[k], -32768, 32767));
        const int r = at[3] & 4095;
        if ((le16(&a->b[36]) & 4095) != r) put16(&a->b[36], (uint16_t)(int16_t)(r >= 2048 ? r - 4096 : r));   // the same way: bytes kept
    }
    if (a->b == before) return true;
    // (batch1, review: one style in the history - lowercase verbs, as the other steps)
    // 02.11.2026 (4.2 rest, b2b_wording, finding 25): the style of batch 2 now - in Russian a noun and the object with a capital
    // ("Прибытие: Дверь 2"), as the steps of the lists (ui_history.cpp list_change) and the lines above
    const std::string name = at ? strfmt(T("Set the arrival of door %d", "Прибытие: Дверь %d"), a->b[1])
                                : strfmt(T("Lead door %d to %s", "Направление: Дверь %d в %s"), a->b[1], room_label(to).c_str());
    const std::vector<uint8_t> now = a->b;
    if (!scenario_commit(*L)) { why = E.msg; return false; }
    if (led) door_unpicked_[f->stem + " " + key] = DoorUnpicked{now, from};
    else if (at) door_unpicked_.erase(f->stem + " " + key);
    E.hist_next = name;
    E.hist_k = K_SCRIPT;
    room_flush(*L);
    return true;
}

// 01.11.2026 (batch1, review: "a door led elsewhere keeps the arrival of the old room"): another line of this room that leads there
// (the same door in another state), else the door into that room that Test in game uses (door_in_, the game's rooms)
std::string App::door_arrival_guess(Loaded& L, const std::string& key, int to, uint8_t* b) {
    for (const ScriptAtom& x : L.ed.scn_atoms)
        if (door_line(x) && scn_key(x) != key && le16(&x.b[28]) == to) {
            memcpy(b + 30, &x.b[30], 8);   // x, y, z, facing
            return L.c.file->stem;
        }
    const DiscFile* tf = room_file(to);
    if (!tf) return std::string();
    std::lock_guard<std::mutex> lk(door_in_mu_);
    auto it = door_in_.find(tf->stem);
    if (it == door_in_.end()) return std::string();
    const int v[4] = {it->second.x, it->second.y, it->second.z, it->second.rot};
    for (int k = 0; k < 4; k++) put16(b + 30 + k * 2, (uint16_t)(int16_t)std::clamp(v[k], -32768, 32767));
    return it->second.from;
}

// ---------------------------------------------------------------- the arrival picked in the other room
void App::door_pick_begin(const DiscFile* from, const std::string& key, const DiscFile* to, bool map) {
    Loaded* L = from ? load(from) : nullptr;
    if (!L || !to || key.empty()) return;
    ensure_edit(*L);
    DoorPick P;
    P.on = true;
    P.map = map;
    P.from = from;
    P.to = to;
    P.key = key;
    if (scenario_sync(*L))
        for (const ScriptAtom& a : L->ed.scn_atoms)
            if (door_line(a) && scn_key(a) == key) {
                P.turn = le16(&a.b[36]) & 4095;
                P.zone = a.b[1];
                if (le16(&a.b[28]) == room_id(to->stem)) {   // it leads there already: where she arrives now, dim
                    P.old_on = true;
                    P.old[0] = s16(&a.b[30]);
                    P.old[1] = s16(&a.b[32]);
                    P.old[2] = s16(&a.b[34]);
                    P.old[3] = (float)P.turn;
                }
            }
    door_pick_ = P;
    select(Sel{to, K_DOORS, -1, -1});
}

bool App::door_pick_place(const FileContent& c, float sx, float sy) {
    float o[3], d[3], p[3];
    if (!v3d_.ray(sx, sy, o, d) || !floor_hit(c.room, o, d, p)) return false;
    door_pick_.placed = true;
    for (int k = 0; k < 3; k++) door_pick_.at[k] = p[k];
    door_pick_.why.clear();
    return true;
}

bool App::door_pick_view(const FileContent& c, bool hov, float x0, float y0, float w, float h, const float* top) {
    DoorPick& P = door_pick_;
    ImGuiIO& io = ImGui::GetIO();
    const float mx = io.MousePos.x - x0, my = io.MousePos.y - y0;
    bool took = false;
    // checks (--door-probe): the arrival at the first pixel of the floor around the middle, turned by Q / E twice;
    // --door-pick-hold leaves the pick open for the shot
    if (door_probe_step_ == 2 && frame_no >= door_probe_at_) {
        bool ok = false;
        for (int r = 0; r <= 14 && !ok; r++)
            for (int k = 0, n = std::max(1, r * 8); k < n && !ok; k++)
                ok = door_pick_place(c, w / 2 + cosf(k * 6.2831853f / n) * r * w / 32, h / 2 + sinf(k * 6.2831853f / n) * r * h / 32);
        if (!ok) {
            door_probe_log_.push_back("pick: no floor under the view");
            door_probe_step_ = 8;
            door_pick_end(false);
            return true;
        }
        P.turn = turn_step(turn_step(P.turn, 1, 256), 1, 256);
        door_probe_log_.push_back(strfmt("pick: floor at %.0f %.0f %.0f, facing %d (view %dx%d)", P.at[0], P.at[1], P.at[2], P.turn, (int)w, (int)h));
        if (door_probe_hold_) door_probe_step_ = 9;
        else {
            door_pick_end(true);
            door_probe_step_ = 3;
            door_probe_at_ = frame_no + 5;
            return true;
        }
    }
    // 01.11.2026 (batch1, review: "no title naming the door, no OK / Cancel; the click ends it although the hint says drag or Q / E"):
    // a bar - which door, what to do, OK (Enter) and Cancel (Esc); the point stays editable until OK. 02.11.2026 (4.2 rest, F13): at
    // the top between the corners' controls when it fits there (the view's middle if it can), else along the bottom
    const std::string title = strfmt(T("Arrival of door %d: %s -> %s", "Прибытие двери %d: %s -> %s"), P.zone, P.from ? room_label(*P.from).c_str() : "",
                                     P.to ? room_label(*P.to).c_str() : "");
    const std::string hint = !P.why.empty() ? P.why
                           : !P.placed      ? std::string(T("Click the floor where she arrives. Q / E: facing", "Щёлкни по полу, где она появится. Q / E: поворот"))
                                            : std::string(T("Drag it: move. Ring or Q / E: facing. Click: new point",
                                                            "Тяни её: сдвиг. Кольцо или Q / E: поворот. Щелчок: новая точка"));   // s1_fix (ux2)
    const char* ok_l = T("OK  Enter", "OK  Enter");
    const char* no_l = T("Cancel  Esc", "Отмена  Esc");
    const float lh = ImGui::GetTextLineHeight(), bh = lh + 10;
    const float tw = std::max(ImGui::CalcTextSize(title.c_str()).x, ImGui::CalcTextSize(hint.c_str()).x);
    const float okw = ImGui::CalcTextSize(ok_l).x + 16, now = ImGui::CalcTextSize(no_l).x + 16;
    const float bw = 8 + tw + 16 + okw + 6 + now + 8, bhh = 2 * lh + 16;
    ImVec2 b0(x0 + 6, y0 + h - 6 - bhh);
    if (top && top[1] - top[0] - 20 >= bw && h >= 3 * bhh) b0 = ImVec2(std::clamp(x0 + (w - bw) / 2, top[0] + 10, top[1] - 10 - bw), y0 + 6);
    const ImVec2 b1(b0.x + bw, b0.y + bhh);
    const ImVec2 ok0(b0.x + 8 + tw + 16, (b0.y + b1.y - bh) / 2), ok1(ok0.x + okw, ok0.y + bh);
    const ImVec2 no0(ok1.x + 6, ok0.y), no1(no0.x + now, ok1.y);
    const bool bar_hov = hov && ImGui::IsMouseHoveringRect(b0, b1);
    const bool ok_hov = hov && ImGui::IsMouseHoveringRect(ok0, ok1), no_hov = hov && ImGui::IsMouseHoveringRect(no0, no1);
    if (bar_hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) P.bar_press = true;
    if (P.bar_press) {   // a button of the bar: let go over it
        took = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            P.bar_press = false;
            if (ok_hov && P.placed) { door_pick_end(true); return true; }
            if (no_hov) { door_pick_end(false); return true; }
        }
    }
    // 02.11.2026 (item 23, S1.3, F8): once placed, the arrival is the common tool's point: its post or the ring at its feet
    // dragged along the floor, the tool's ring turns it; Esc or a right press in that drag puts it back (F5). A press elsewhere
    // on the floor still places it again and a drag from there aims, as before; Q / E as before
    // s1_fix (ux1): off the view's grid, as its click puts it (the grid moved the point off the floor's edge)
    ManipEnv env = manip_env(hov && !bar_hov && !P.bar_press, x0, y0);
    env.step_mm = 1;
    ManipSpec spec;
    spec.pivot = P.placed;
    for (int k = 0; k < 3; k++) spec.at[k] = spec.spin[k] = P.at[k];
    spec.turn = P.placed ? P.turn : -1;
    spec.axes = false;
    spec.stands = true;
    spec.lift = false;   // 08.11.2026: she arrives on the floor, Shift lifts nothing
    // the post first: where it crosses the ring's far side the press is the post's (the ring is long, reached elsewhere)
    bool mark_hov = false;   // the post, or the floor within 300 mm of its feet (inside the ring)
    if (env.hovered && P.placed && !P.held && !manip_.busy()) {
        float sx0, sy0, sx1, sy1;
        if (v3d_.project(P.at[0], P.at[1], P.at[2], sx0, sy0) && v3d_.project(P.at[0], P.at[1] - 1700, P.at[2], sx1, sy1)) {
            const float vx = sx1 - sx0, vy = sy1 - sy0, l2 = vx * vx + vy * vy;
            const float t = l2 > 0 ? std::clamp(((mx - sx0) * vx + (my - sy0) * vy) / l2, 0.0f, 1.0f) : 0.0f;
            mark_hov = hypotf(sx0 + vx * t - mx, sy0 + vy * t - my) < 8.0f;
        }
    }
    ManipEnv env_m = env;
    env_m.hovered = env.hovered && !mark_hov;   // on the post the tool lights and takes nothing
    const ManipOut mo = manip_.frame(env_m, spec, !P.held);
    if (!mark_hov && env.hovered && P.placed && !P.held && !manip_.busy() && manip_.hot() != MH_RING) {
        float gx, gz;
        if (v3d_.ground(mx, my, P.at[1], gx, gz))
            mark_hov = (gx - P.at[0]) * (gx - P.at[0]) + (gz - P.at[2]) * (gz - P.at[2]) < 300.0f * 300.0f;
    }
    const int probe_hot = mark_hov ? 1 : manip_.hot() == MH_RING ? 5 : 0;   // --manip-probe door
    if (mark_hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) manip_.grab(env, spec, MH_BODY);
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved) {
        if (mo.handle == MH_RING) {
            if (mo.turn != P.turn) { turn_tip_ = drag_turn_text(mo.turn, mo.turn0); turn_tip_t_ = ImGui::GetTime(); }
            P.turn = mo.turn;
        } else if (mo.handle == MH_BODY) {
            // s1_fix (ux1): only where she can stand, as a click; off the floor the point waits at its last place, the mark red
            float fy;
            if (mo.on_floor && floor_at(c.room, mo.at[0], mo.at[2], mo.at[1], fy)) {
                P.at[0] = mo.at[0];
                P.at[1] = fy;
                P.at[2] = mo.at[2];
                P.why.clear();
            } else
                P.why = T("Not the floor there: drag it where she can stand", "Там не пол: тяни туда, где можно стоять");
        }
    }
    if (mo.phase == MP_CANCEL) {   // F5: back where the press found it
        for (int k = 0; k < 3; k++) P.at[k] = mo.at0[k];
        P.turn = mo.turn0;
    }
    if ((mo.phase == MP_END || mo.phase == MP_CANCEL) && mo.handle == MH_BODY) P.why.clear();
    const bool tool = manip_.holds() || (mo.handle != MH_NONE && mo.phase != MP_TURN);   // the press is the tool's (its let go, cancel too)
    if (tool) took = true;
    // the floor under the mouse
    float fp[3] = {0, 0, 0};
    bool fl = false;
    if (hov && !P.held && !P.spent && !bar_hov && !P.bar_press && !tool && !mark_hov && manip_.hot() != MH_RING) {
        float o[3], d[3];
        fl = v3d_.ray(mx, my, o, d) && floor_hit(c.room, o, d, fp);
    }
    // Q / E: the way she faces (not with the Q / E of a flight)
    if (hov && !io.WantTextInput && !qe_block_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const int dir = ImGui::IsKeyPressed(ImGuiKey_Q) ? -1 : ImGui::IsKeyPressed(ImGuiKey_E) ? 1 : 0;
        if (dir) {
            const int from = P.turn;
            P.turn = turn_step(P.turn, dir, snap_turn_ ? snap_turn_ : 256);
            turn_tip_ = drag_turn_text(P.turn, from);
            turn_tip_t_ = ImGui::GetTime();
        }
    }
    // the press on the floor: the place; held and dragged - the way she faces; (batch1) let go - it stays, OK applies it
    static int turn0 = 0;
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && fl) {
        P.back_placed = P.placed;   // s1_fix (ux4): what Esc or a right press in this drag puts back
        for (int k = 0; k < 3; k++) P.back_at[k] = P.at[k];
        P.back_turn = P.turn;
        P.placed = P.held = true;
        for (int k = 0; k < 3; k++) P.at[k] = fp[k];
        P.why.clear();
        turn0 = P.turn;
    }
    if (hov && !P.held && !P.spent && !fl && !bar_hov && !P.bar_press && !tool && !mark_hov && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16)
        P.why = T("Not the floor there: click where she can stand", "Там не пол: щёлкни, где можно стоять");
    // s1_fix (ux4, F5): Esc or a right press in that drag - the point and the facing as before the press; its let go does nothing
    const bool aim_esc = P.held && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (P.held && (aim_esc || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) {
        P.placed = P.back_placed;
        for (int k = 0; k < 3; k++) P.at[k] = P.back_at[k];
        P.turn = P.back_turn;
        P.held = false;
        P.spent = true;
        if (!aim_esc) manip_.eat_rmb();   // flies nothing (fly_used_ below)
    }
    if (P.held) {
        took = true;
        float gx, gz;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.0f) && v3d_.ground(mx, my, P.at[1], gx, gz)) {
            const float dx = gx - P.at[0], dz = gz - P.at[2];
            if (dx * dx + dz * dz > 150.0f * 150.0f) {
                int r = (int)lroundf(atan2f(dx, dz) * 4096.0f / 6.2831853f) & 4095;
                if (snap_turn_) r = ((r + snap_turn_ / 2) / snap_turn_ * snap_turn_) & 4095;
                if (r != P.turn) { P.turn = r; turn_tip_ = drag_turn_text(r, turn0); turn_tip_t_ = ImGui::GetTime(); }
            }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) P.held = false;
    }
    if (!io.WantTextInput && P.placed && !P.held && !tool && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
        door_pick_end(true);
        return true;
    }
    if (!io.WantTextInput && !popup_was_ && !tool && !P.spent && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { door_pick_end(false); return true; }   // F5: not the Esc of a drag
    if (manip_.eats_rmb()) fly_used_ = true;   // F5: the right press that cancelled flies nothing
    if (P.spent) {   // s1_fix (ux4): the cancelled aim's left button, until let go
        took = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) P.spent = false;
    }
    // the marks: where she arrives now (dim, when the door leads here already), the new place (or the one under the mouse)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
    auto mark = [&](float x, float y, float z, int turn, ImU32 col) {
        auto pr = [&](float px, float py, float pz, ImVec2& o) {
            float sx, sy;
            if (!v3d_.project(px, py, pz, sx, sy)) return false;
            o = ImVec2(x0 + sx, y0 + sy);
            return true;
        };
        const float th = turn * 6.2831853f / 4096.0f;
        const ImU32 dark = IM_COL32(10, 11, 14, 200);
        ImVec2 ring[17], a, b;
        int n = 0;
        for (int k = 0; k <= 16 && pr(x + 300 * cosf(k * 0.3926991f), y - 8, z + 300 * sinf(k * 0.3926991f), ring[k]); k++) n = k + 1;
        if (n == 17) { dl->AddPolyline(ring, n, dark, 0, 4.0f); dl->AddPolyline(ring, n, col, 0, 2.0f); }
        if (pr(x, y, z, a) && pr(x, y - 1700, z, b)) { dl->AddLine(a, b, dark, 4.0f); dl->AddLine(a, b, col, 2.0f); }
        if (pr(x, y - 8, z, a) && pr(x + 550 * sinf(th), y - 8, z + 550 * cosf(th), b)) { dl->AddLine(a, b, dark, 4.0f); dl->AddLine(a, b, col, 2.0f); }
    };
    // (batch1, review: the marker was the light blue of the doors' zones) its own green
    if (P.old_on) mark(P.old[0], P.old[1], P.old[2], (int)P.old[3], IM_COL32(160, 160, 170, 150));
    if (fl && !P.held) mark(fp[0], fp[1], fp[2], P.turn, IM_COL32(120, 235, 140, 130));
    const bool off_floor = manip_.handle() == MH_BODY && !P.why.empty();   // s1_fix (ux1): the drag over no floor - red
    if (P.placed)
        mark(P.at[0], P.at[1], P.at[2], P.turn, off_floor ? IM_COL32(235, 80, 70, 255) : mark_hov || manip_.handle() == MH_BODY ? IM_COL32(255, 220, 70, 255)
                                                                                                                        : IM_COL32(120, 235, 140, 255));
    manip_.draw(dl, env, spec);   // S1.3: the ring that turns it
    // 02.11.2026 (4.2 rest, F13): a door of this room that leads back to the door's room - "back to A" over its zone's post.
    // 02.11.2026 (b2b fixes): the doors as the room's script has them now (Leads to edits them, as the room map shows), the disc's
    // while the script does not read
    if (P.from)
        if (Loaded* LB = load(c.file)) {
            struct BackDoor { float cx = 0, cz = 0; int floor = 0; };
            std::vector<BackDoor> backs;
            if (LB->ed.loaded && !LB->ed.script_newer && scenario_sync(*LB)) {
                const int from = room_id(P.from->stem);
                for (const ScriptAtom& a : LB->ed.scn_atoms) {
                    if (!door_line(a) || le16(&a.b[28]) != from) continue;
                    BackDoor d;
                    for (int k = 0; k < 4; k++) { d.cx += s16(&a.b[4 + k * 4]) * 0.25f; d.cz += s16(&a.b[6 + k * 4]) * 0.25f; }
                    d.floor = a.b[22];
                    backs.push_back(d);
                }
            } else
                for (const json& e : LB->doors) {
                    if (e.value("removed", false) || !e.count("to") || !e["to"].is_string() || e["to"].get<std::string>() != P.from->stem ||
                        !e.count("zone") || e["zone"].size() != 4)
                        continue;
                    BackDoor d;
                    for (int k = 0; k < 4; k++) { d.cx += e["zone"][k][0].get<int>() * 0.25f; d.cz += e["zone"][k][1].get<int>() * 0.25f; }
                    d.floor = e.value("floor", 0);
                    backs.push_back(d);
                }
            for (const BackDoor& d : backs) {
                float sx, sy;
                if (!v3d_.project(d.cx, -425.0f * d.floor - 15 - 2000, d.cz, sx, sy)) continue;   // the top of the post
                const std::string t = strfmt(T("back to %s", "назад в %s"), room_label(*P.from).c_str());
                const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
                ImVec2 p(x0 + sx - ts.x / 2, y0 + sy - ts.y - 4);
                p.x = std::clamp(p.x, x0 + 4, std::max(x0 + 4, x0 + w - 4 - ts.x));
                p.y = std::clamp(p.y, y0 + 2, std::max(y0 + 2, y0 + h - 2 - ts.y));
                dl->AddRectFilled(ImVec2(p.x - 3, p.y - 1), ImVec2(p.x + ts.x + 3, p.y + ts.y + 1), IM_COL32(15, 16, 20, 220), 3.0f);
                dl->AddText(p, IM_COL32(120, 205, 255, 255), t.c_str());
            }
        }
    // the bar: the door, what to do (or why the click did nothing), OK and Cancel
    dl->AddRectFilled(b0, b1, IM_COL32(20, 22, 26, 225), 4.0f);
    dl->AddText(ImVec2(b0.x + 8, b0.y + 6), IM_COL32(235, 238, 242, 255), title.c_str());
    dl->AddText(ImVec2(b0.x + 8, b0.y + 10 + lh), P.why.empty() ? IM_COL32(170, 175, 185, 255) : IM_COL32(255, 165, 80, 255), hint.c_str());
    auto button = [&](ImVec2 p0, ImVec2 p1, const char* s, bool on, bool hot) {
        dl->AddRectFilled(p0, p1, ImGui::GetColorU32(!on ? ImGuiCol_FrameBg : hot ? ImGuiCol_ButtonHovered : ImGuiCol_Button), 3.0f);
        dl->AddText(ImVec2(p0.x + 8, p0.y + 5), ImGui::GetColorU32(on ? ImGuiCol_Text : ImGuiCol_TextDisabled), s);
    };
    button(ok0, ok1, ok_l, P.placed, ok_hov);
    button(no0, no1, no_l, true, no_hov);
    dl->PopClipRect();
    if (ok_hov && !P.placed) ImGui::SetTooltip("%s", T("Click the floor first", "Сначала щёлкни по полу"));
    if (hov && ImGui::GetTime() - turn_tip_t_ < 1.0)
        ImGui::GetForegroundDrawList()->AddText(ImVec2(io.MousePos.x + 18, io.MousePos.y + 4), IM_COL32(255, 255, 255, 235), turn_tip_.c_str());
    if (manip_) {   // 02.11.2026 (S1.3): --manip-probe door - the arrival's post (1, its middle) and foot (2), the ring, read only
        std::vector<std::array<float, 3>> pts;
        float sx, sy;
        if (P.placed && v3d_.project(P.at[0], P.at[1] - 850, P.at[2], sx, sy)) pts.push_back({1.0f, sx, sy});
        if (P.placed && v3d_.project(P.at[0], P.at[1], P.at[2], sx, sy)) pts.push_back({2.0f, sx, sy});
        const ManipGeo& g = manip_.geo();
        std::vector<ImVec2> ring;
        for (size_t k = 0; k + 1 < g.ring.size(); k += 2) ring.push_back(ImVec2(g.ring[k], g.ring[k + 1]));
        const int held = manip_.handle() == MH_BODY ? 2 : manip_.handle() == MH_RING ? 3 : P.held ? 1 : 0;
        manip_seen_own(hov, x0, y0, w, h, probe_hot, held, pts, ring, g.ok && !ring.empty() ? g.so : nullptr);
    }
    return took;
}

void App::door_pick_end(bool apply) {
    const DoorPick P = door_pick_;
    door_pick_ = DoorPick();
    if (!P.from || !P.to) return;
    std::string why, said;
    if (apply && P.placed) {
        const int at[4] = {(int)lroundf(P.at[0]), (int)lroundf(P.at[1]), (int)lroundf(P.at[2]), P.turn};
        if (door_set(P.from, P.key, room_id(P.to->stem), at, why))
            said = strfmt(T("Arrival in %s: %s", "Прибытие в %s: %s"), room_label(*P.to).c_str(), pos_text(at, "xyz").c_str());   // (4.2.22) metres, up positive
    }
    if (P.map) {   // back to the map
        pick_folder(kPageMap);
        map_msg_ = !why.empty() ? why : said;
        map_msg_bad_ = !why.empty();
        return;
    }
    if (P.doors) {   // 08.11.2026 (S21): back to the room's Doors list, the door still picked
        dz_key_ = P.key;
        dz_room_ = P.from->stem;
        dz_scroll_ = true;
        select(Sel{P.from, K_DOORS, -1, -1});
        if (Loaded* L = load(P.from)) {
            if (!why.empty()) say_no(L->ed, why);
            else if (!said.empty()) L->ed.msg = said;
        }
        return;
    }
    select(Sel{P.from, K_SCRIPT, -1, -1});   // back to the door's room and its line
    if (Loaded* L = load(P.from)) {
        scn_show_line(*L, P.key);
        if (!why.empty()) say_no(L->ed, why);
        else if (!said.empty()) L->ed.msg = said;
    }
}

// ---------------------------------------------------------------- the Doors and Zones panel
// 08.11.2026 (S21, audit D8: "Doors and Zones - a list with door_inspector"): a room's doors (or zones) in a list, each line as the
// Script view says it; the picked one's inspector under it - a door: where it leads, the arrival picked in that room, the lock
// (More: every field); a zone: every field by name. A click on a zone in the view picks it (the picked one white, the one under
// the mouse yellow). They are lines of the room's script: an edit here is the Script's (a step of the history, Save, Revert to
// game...)
namespace {
json dz_zone(const ScriptAtom& a) {   // the line's zone as placement_overlay draws it: its corners (x, z) and floor
    const int q = scn_quad_at(a);
    json z = json::array();
    for (int k = 0; k < 4; k++) z.push_back({(int)(int16_t)le16(&a.b[q + k * 4]), (int)(int16_t)le16(&a.b[q + k * 4 + 2])});
    return json{{"zone", z}, {"floor", (int)a.b[22]}};
}
}  // namespace

// 22.12.2026 (S187): the event of a line - its own, else the one it stands in (a line just added has none until the script is saved)
static int line_event(const RoomEdit& E, int i) {
    if (E.scn_atoms[(size_t)i].sub >= 0) return E.scn_atoms[(size_t)i].sub;
    for (const ScnRegion& r : E.scn.regions)
        if (i >= r.first && i < r.end && !r.subs.empty()) return r.subs[0];
    return -1;
}

bool App::dz_rows(Loaded& L, bool doors, std::vector<int>& out) {
    out.clear();
    if (!L.c.is_room) return false;
    ensure_edit(L);
    if (!scenario_sync(L)) return false;
    const std::vector<ScriptAtom>& at = L.ed.scn_atoms;
    for (int i = 0; i < (int)at.size(); i++) {
        const ScriptAtom& a = at[i];
        if (scn_quad_at(a) < 0) continue;   // a zone line (0x28) with its corners
        // the zones as the Zones leaf counts them (room_zones_json): types 1 to 11 but an item's (4: the Items list's)
        if (doors ? door_line(a) : (a.b[2] >= 1 && a.b[2] <= 11 && a.b[2] != 4)) out.push_back(i);
    }
    return true;
}

// the lines whose zone has the floor under the view's point sx, sy (from the image's corner) inside its corners: the ones on that
// floor's height first, then the smaller (a zone in a zone - the inner one), then the script's order (one zone in two events)
std::vector<std::string> App::dz_under(Loaded& L, bool doors, float sx, float sy, std::vector<int>* at) {
    std::vector<int> rows;
    float o[3], d[3], p[3];
    if (!dz_rows(L, doors, rows) || rows.empty() || !v3d_.ray(sx, sy, o, d) || !floor_hit(L.c.room, o, d, p)) return {};
    struct Hit { bool near_floor; float area; int order; std::string key; };
    std::vector<Hit> hits;
    for (int i : rows) {
        const ScriptAtom& a = L.ed.scn_atoms[i];
        const int q = scn_quad_at(a);
        float x[4], z[4];
        for (int k = 0; k < 4; k++) {
            x[k] = (float)(int16_t)le16(&a.b[q + k * 4]);
            z[k] = (float)(int16_t)le16(&a.b[q + k * 4 + 2]);
        }
        bool in = false;   // the crossings of a ray along x
        for (int k = 0, j = 3; k < 4; j = k++)
            if ((z[k] > p[2]) != (z[j] > p[2]) && p[0] < (x[j] - x[k]) * (p[2] - z[k]) / (z[j] - z[k]) + x[k]) in = !in;
        if (!in) continue;
        float area = 0;
        for (int k = 0, j = 3; k < 4; j = k++) area += x[j] * z[k] - x[k] * z[j];
        area = std::fabs(area) * 0.5f;
        hits.push_back(Hit{std::fabs(p[1] - scn_quad_y(a)) < 300.0f, area, i, scn_key(a)});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) {
        if (x.near_floor != y.near_floor) return x.near_floor;
        if (std::fabs(x.area - y.area) > 1.0f) return x.area < y.area;
        return x.order < y.order;
    });
    std::vector<std::string> out;
    if (at) at->clear();
    for (const Hit& h : hits) {
        out.push_back(h.key);
        if (at) at->push_back(h.order);   // (S22a) its atom
    }
    return out;
}

void App::dz_refresh(Loaded& L, bool doors, bool force) {
    std::vector<int> rows;
    json arr = json::array();
    int sel = -1, hov = -1;
    const bool mine = L.c.file && dz_room_ == L.c.file->stem && !door_pick_.on;   // a door's arrival picked here: none of its own
    uint64_t h = 1469598103934665603ull;   // what is drawn (FNV-1a): drawn again only when it changes
    auto mix = [&h](const void* p, size_t n) {
        for (size_t k = 0; k < n; k++) {
            h ^= ((const uint8_t*)p)[k];
            h *= 1099511628211ull;
        }
    };
    const void* fp = L.c.file;
    mix(&fp, sizeof fp);
    mix(&doors, sizeof doors);
    if (dz_rows(L, doors, rows)) {
        for (int i : rows) {
            const ScriptAtom& a = L.ed.scn_atoms[i];
            const std::string k = scn_key(a);
            if (mine && k == dz_key_) sel = (int)arr.size();
            if (!door_pick_.on && k == dz_hov_) hov = (int)arr.size();
            arr.push_back(dz_zone(a));
            mix(a.b.data(), 24);
        }
    } else {   // the script is not read (it does not assemble): the disc's, as before
        for (const json& e : doors ? L.doors : L.zones)
            if (!e.value("removed", false)) arr.push_back(e);
        mix("disc", 4);
    }
    mix(&sel, sizeof sel);
    mix(&hov, sizeof hov);
    // 08.11.2026 (S22a): the other kinds' marks (their eyes in the Room tab), the one of them under the mouse, the state shown
    mix(room_layer_, sizeof room_layer_);
    mix(&room_hov_k_, sizeof room_hov_k_);
    mix(&room_hov_i_, sizeof room_hov_i_);
    mix(&L.ed.state_view, sizeof L.ed.state_view);
    const int vdyn = (int)view_dyn_;   // 13.11.2026 (S50): Dynamic (S65: the scene's step went with the scenes over the view)
    mix(&vdyn, sizeof vdyn);
    const size_t ns[3] = {L.ed.enemies.size(), L.ed.items.size(), L.ed.pieces.size()};
    mix(ns, sizeof ns);
    for (int k = 5; k <= 6; k++) {   // 08.11.2026 (S22b): the marks of the lights, the effects and sounds (a line moved in Script)
        std::vector<int> sr;
        if (!room_layer_[k] || !sl_rows(L, k, sr)) continue;
        for (int i : sr) {
            float p[3];
            if (sl_point(L.ed.scn_atoms[i], p[0], p[1], p[2])) mix(p, sizeof p);
            mix(&i, sizeof i);
        }
    }
    for (int k = 7; k <= 9; k++) {   // 08.11.2026 (S22c): the cameras, the collision, the footsteps (an edit, an Undo), the shots
        if (!room_layer_[k]) continue;
        const Bytes& b = k == 7 ? L.ed.cams : k == 8 ? L.ed.coll : L.ed.steps;
        if (!b.empty()) mix(b.data(), b.size());
        std::vector<int> sr;
        if (k == 7 && sl_rows(L, 7, sr))
            for (int i : sr) mix(L.ed.scn_atoms[i].b.data(), L.ed.scn_atoms[i].b.size());
        if (k == 7) mix(&view_cam_, sizeof view_cam_);
    }
    if (room_layer_[10]) {   // 08.11.2026 (S22g): the camera collision (an edit, an Undo)
        const CamMesh& m = L.ed.ccam;
        if (!m.v.empty()) mix(m.v.data(), m.v.size() * sizeof(float));
        if (!m.fv.empty()) mix(m.fv.data(), m.fv.size() * sizeof(int));
        if (!m.fp.empty()) mix(m.fp.data(), m.fp.size() * sizeof(int));
        for (const std::string& p : m.parts) mix(p.data(), p.size());
    }
    if (room_layer_[11])   // 09.11.2026 (S32): the light sources (an edit, an Undo)
        for (const RoomLight& l : L.ed.lights) {
            const int v[21] = {l.type, l.on ? 1 : 0, l.pos[0], l.pos[1], l.pos[2], l.col[0], l.col[1], l.col[2], l.radius, l.dir[0], l.dir[1], l.dir[2],
                               (int)(l.yaw * 100), (int)(l.pitch * 100), (int)(l.roll * 100), l.beam, (int)(l.angle[0] * 100),
                               (int)(l.angle[1] * 100), (int)(l.soft * 100), l.area[0], l.area[1]};   // (S36: a spot's beam)
            mix(v, sizeof v);
        }
    if (!force && h == dz_drawn_) return;
    dz_drawn_ = h;
    std::vector<float> lines;
    room_lines_others(L, doors ? 3 : 4, lines);
    const std::vector<int> grey(doors ? 0 : arr.size(), 0);   // zones: the others darker than the picked white (as the Script view's)
    placement_overlay_sel(arr, doors ? 2 : 3, sel, lines, doors ? nullptr : &grey, hov);
    v3d_.set_lines(lines);
}

ManipHandle zone_side_handle(int id, const float a[2], const float b[2], const float mid[2], float y) {
    ManipHandle h;
    h.id = id;
    h.at[0] = (a[0] + b[0]) * 0.5f;
    h.at[1] = y;
    h.at[2] = (a[1] + b[1]) * 0.5f;
    h.shape = 1;
    h.size = 5.5f;
    h.col = IM_COL32(255, 165, 60, 235);
    h.moves = 3;   // by the mouse's own move on the zone's height from the press, its middle onto the step's grid
    h.steady = true;   // S37d: at a view along the floor a steady way, never off to the horizon
    h.prio = 55;   // after every other handle under the mouse: a side is a long line
    h.r_px = 7;    // out of the zone; into it only over its dot's width (a press inside drags the zone whole, as before)
    h.r_in = 5.5f;
    h.seg = true;
    h.seg_trim = 8;   // the player: "no pulling by the corners" - the corners are nobody's
    for (int e = 0; e < 2; e++) {
        h.ends[e][0] = e ? b[0] : a[0];
        h.ends[e][1] = y;
        h.ends[e][2] = e ? b[1] : a[1];
    }
    h.inner[0] = mid[0];
    h.inner[1] = y;
    h.inner[2] = mid[1];
    return h;
}

float zone_side_room(const float sa[2], const float sb[2], const float sm[2]) {
    const float ex = sb[0] - sa[0], ey = sb[1] - sa[1], l = std::hypot(ex, ey);
    if (l < 24.0f) return -1;
    return std::fabs(ex * (sm[1] - sa[1]) - ey * (sm[0] - sa[0])) / l >= 16.0f ? 5.5f : 0.0f;
}

void zone_quad_drag(Bytes& b, const Bytes& back, int q, int side, const float d[3], int& dx, int& dz) {
    float qb[4][2], qn[4][2];   // the corners at the press, now
    dx = (int)lroundf(d[0]);
    dz = (int)lroundf(d[2]);
    for (int k = 0; k < 4; k++) {
        qb[k][0] = (float)(int16_t)le16(&back[(size_t)(q + k * 4)]);
        qb[k][1] = (float)(int16_t)le16(&back[(size_t)(q + k * 4 + 2)]);
        qn[k][0] = qb[k][0] + (side < 0 ? (float)dx : 0.0f);
        qn[k][1] = qb[k][1] + (side < 0 ? (float)dz : 0.0f);
    }
    if (side >= 0) {   // the mouse's move along the side's outward normal; the side there, its corners along their other sides
        float n[2];
        quad_side_normal(qb, side, n);
        const float s = quad_side_pull(qb, side, d[0] * n[0] + d[2] * n[1], qn);
        dx = (int)lroundf(n[0] * s);
        dz = (int)lroundf(n[1] * s);
    }
    for (int k = 0; k < 4; k++) {
        put16(&b[(size_t)(q + k * 4)], (uint16_t)(int16_t)std::clamp((int)lroundf(qn[k][0]), -32760, 32760));
        put16(&b[(size_t)(q + k * 4 + 2)], (uint16_t)(int16_t)std::clamp((int)lroundf(qn[k][1]), -32760, 32760));
    }
}

namespace {
enum : int { DZ_MIDDLE = 4, DZ_SIDE = 5 };   // (S37c) the zone tool's handles: the middle, sides 5..8 (no corners)
}

bool App::dz_viewport(Loaded& L, bool hov, float x0, float y0, float vw, float vh) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool doors = sel_.k == K_DOORS;
    const int active = doors ? 3 : 4;
    RoomEdit& E = L.ed;
    if (!zone_probe_.empty() && zone_probe_n_ >= 0) zone_probe(L, x0, y0, vw, vh);
    // ---- 10.11.2026 (S37c): the player - "a door's zone: I cannot move it, I do not see its bounds, where it is at all - only a point".
    // The picked line's zone over the view (filled, outlined, named with its size: the floor never hides it), its middle and sides
    // the common tool's handles as in Script - the middle moves it by whole steps; the player then: "pull a side, so that it all
    // stays even" and "take the corners away, the middles only, so that it stays a rectangle, its corners at 90 degrees" - a side
    // (its dot or anywhere along it but its ends) goes straight out or in onto the step's grid, its corners along the neighbouring
    // sides (a rectangle stays one); let go - the script rebuilt, one step of the history ("Move ..." / "Resize ..."); Esc or a
    // right press - as at the drag's start. A drag anywhere else turns the view as before (the mouse's turn stays); F or the
    // panel's Look at it - the view onto the zone
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    int pi = -1;
    {
        std::vector<int> rows;
        if (!door_pick_.on && dz_room_ == stem && !dz_key_.empty() && dz_rows(L, doors, rows))
            for (int i : rows)
                if (scn_key(E.scn_atoms[(size_t)i]) == dz_key_) pi = i;
    }
    const std::string tool_key = pi >= 0 ? stem + "|" + dz_key_ + (doors ? "|d" : "|z") : std::string();
    if (tool_key != dz_tool_key_) {   // another line, room or page: the press ends where the data is
        dz_tool_key_ = tool_key;
        if (manip_.busy()) manip_.reset();
        dz_back_.clear();
        dz_back_at_ = -1;
    }
    auto rq = [](const ScriptAtom& a, int o) { return (float)(int16_t)le16(&a.b[(size_t)o]); };
    ManipSpec spec;
    spec.pivot = false;
    float qw[4][2] = {}, qs[4][2] = {}, qc[2] = {}, cx = 0, cz = 0, qy = 0;
    bool have_q = false, q_ok = false;
    auto geometry = [&]() {   // the zone's corners (game mm), on the image, and the tool's handles
        spec.handles.clear();
        have_q = q_ok = false;
        if (pi < 0) return;
        const ScriptAtom& a = E.scn_atoms[(size_t)pi];
        const int q = scn_quad_at(a);
        if (q < 0) return;
        have_q = q_ok = true;
        qy = scn_quad_y(a);
        cx = cz = 0;
        for (int k = 0; k < 4; k++) {
            qw[k][0] = rq(a, q + k * 4);
            qw[k][1] = rq(a, q + k * 4 + 2);
            cx += qw[k][0] * 0.25f;
            cz += qw[k][1] * 0.25f;
            if (!v3d_.project(qw[k][0], qy, qw[k][1], qs[k][0], qs[k][1])) q_ok = false;
        }
        if (!v3d_.project(cx, qy, cz, qc[0], qc[1])) q_ok = false;
        if (!q_ok) return;
        ManipHandle m;   // as Script's (ui_scenario.cpp): the middle - the whole zone by whole steps
        m.id = DZ_MIDDLE;
        m.at[0] = cx;
        m.at[1] = qy;
        m.at[2] = cz;
        m.col = IM_COL32(240, 240, 240, 235);
        m.moves = 3;   // by the mouse's own move on the zone's height from the press
        m.steady = true;   // S37d: at a view along the floor a steady way, never off to the horizon
        m.snap_delta = true;
        m.prio = 10;
        spec.handles.push_back(m);
        const float mid[2] = {cx, cz};
        for (int k = 0; k < 4 && q_ok; k++) {
            const float rin = zone_side_room(qs[k], qs[(k + 1) & 3], qc);
            if (rin < 0) continue;
            ManipHandle h = zone_side_handle(DZ_SIDE + k, qw[k], qw[(k + 1) & 3], mid, qy);
            h.r_in = rin;
            spec.handles.push_back(h);
        }
    };
    geometry();
    std::string title;   // the line as the list says it ("Zone 0: door to ST10D")
    if (pi >= 0) {
        std::vector<DzRow> tr;
        if (dz_titles(L, doors, tr))
            for (const DzRow& r : tr)
                if (r.atom == pi) title = r.title;
        if (title.empty()) title = strfmt("Zone %d", (int)E.scn_atoms[(size_t)pi].b[1]);
    }
    const ManipEnv env = manip_env(hov, x0, y0);
    // F (over the view or the panel, by the tool's gate: none while flying) or Look at it: the view onto the zone, wherever it is
    const bool fkey = ImGui::IsKeyPressed(ImGuiKey_F, false);
    if (have_q && fkey && (hov || panel_hov_) && !io.WantTextInput && (fly_hold_ || qe_block_)) focus_done_ = true;
    if (have_q && ((fkey && env.keys) || dz_look_)) {
        float ext = 0;
        for (int k = 0; k < 4; k++)
            for (int j = k + 1; j < 4; j++) ext = std::max(ext, std::hypot(qw[k][0] - qw[j][0], qw[k][1] - qw[j][1]));
        v3d_.focus(cx, qy, cz, std::clamp(ext * 1.6f, 3000.0f, 30000.0f));
        view_cam_ = -1;
        view_regina_ = false;
        focus_done_ = true;
        geometry();
    }
    dz_look_ = false;
    const ManipOut mo = manip_.frame(env, spec, true);
    const int mh = mo.handle;
    const bool on_q = mh >= MH_EXTRA + DZ_MIDDLE && mh < MH_EXTRA + DZ_SIDE + 4;
    const int side = on_q && mh >= MH_EXTRA + DZ_SIDE ? mh - MH_EXTRA - DZ_SIDE : -1;
    if (mo.phase == MP_BEGIN && on_q && pi >= 0) {
        dz_back_at_ = pi;
        dz_back_ = E.scn_atoms[(size_t)pi].b;
    }
    const bool back_ok = pi >= 0 && pi == dz_back_at_ && E.scn_atoms[(size_t)pi].b.size() == dz_back_.size();
    std::string tip;
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && on_q && back_ok) {
        ScriptAtom& a = E.scn_atoms[(size_t)pi];
        const int q = scn_quad_at(a);
        int dx = 0, dzz = 0;
        if (q >= 0) zone_quad_drag(a.b, dz_back_, q, side, mo.d, dx, dzz);
        tip = drag_move_text((float)dx, 0, (float)dzz, -1);
        geometry();
    }
    if (mo.phase == MP_END && back_ok && E.scn_atoms[(size_t)pi].b != dz_back_) {
        E.hist_next = (side >= 0 ? "Resize " : "Move ") + title;
        dz_back_.clear();
        dz_back_at_ = -1;
        dz_press_ = false;
        scenario_commit(L);
        return true;   // the atoms were rebuilt
    }
    if (mo.phase == MP_CANCEL && back_ok && E.scn_atoms[(size_t)pi].b != dz_back_) {   // as at the drag's start
        E.scn_atoms[(size_t)pi].b = dz_back_;
        geometry();
    }
    if (mo.phase == MP_END || mo.phase == MP_CLICK || mo.phase == MP_CANCEL) {
        dz_back_.clear();
        dz_back_at_ = -1;
    }
    // the zone over the view: filled, outlined (yellow while its middle is lit or dragged; a side lit or dragged - that side), the
    // tool's middle and sides, its name and size above it
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    dz_area_drawn_ = false;
    if (q_ok) {
        const int act = manip_.busy() ? manip_.handle() : manip_.hot();
        const bool lit = act == MH_EXTRA + DZ_MIDDLE;
        ImVec2 p[4];
        for (int k = 0; k < 4; k++) p[k] = ImVec2(x0 + qs[k][0], y0 + qs[k][1]);
        const ImU32 fill = lit ? IM_COL32(255, 220, 70, 70) : doors ? IM_COL32(90, 205, 255, 60) : IM_COL32(235, 235, 235, 50);
        const ImDrawListFlags fl = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;   // two triangles without a seam between them (a quad either way round)
        dl->AddTriangleFilled(p[0], p[1], p[2], fill);
        dl->AddTriangleFilled(p[0], p[2], p[3], fill);
        dl->Flags = fl;
        const ImU32 ec = lit ? IM_COL32(255, 220, 70, 255) : IM_COL32(255, 255, 255, 240);
        const int hs = act >= MH_EXTRA + DZ_SIDE && act < MH_EXTRA + DZ_SIDE + 4 ? act - MH_EXTRA - DZ_SIDE : -1;   // a side lit, held
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 4; k++)
                dl->AddLine(p[k], p[(k + 1) % 4], pass ? (k == hs ? IM_COL32(255, 220, 70, 255) : ec) : IM_COL32(10, 11, 14, 210),
                            (pass ? 2.5f : 5.0f) + (k == hs ? 1.5f : 0.0f));
        dz_area_drawn_ = true;
    }
    manip_.draw(dl, env, spec);
    if (q_ok) {
        const float w = std::hypot(qw[1][0] - qw[0][0], qw[1][1] - qw[0][1]), d = std::hypot(qw[2][0] - qw[1][0], qw[2][1] - qw[1][1]);
        const std::string t = title + strfmt("  %.2f x %.2f m", w / 1000.0f, d / 1000.0f);
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        float top = qs[0][1], bot = qs[0][1];   // above its topmost corner (below the lowest one at the view's top): no handle under it
        for (int k = 1; k < 4; k++) {
            top = std::min(top, qs[k][1]);
            bot = std::max(bot, qs[k][1]);
        }
        ImVec2 tp(x0 + qc[0] - ts.x / 2, y0 + top - ts.y - 12);
        if (tp.y < y0 + 2) tp.y = y0 + bot + 12;
        tp.x = std::clamp(tp.x, x0 + 4, std::max(x0 + 4, x0 + vw - 4 - ts.x));
        tp.y = std::clamp(tp.y, y0 + 2, std::max(y0 + 2, y0 + vh - 2 - ts.y));
        dl->AddRectFilled(ImVec2(tp.x - 3, tp.y - 1), ImVec2(tp.x + ts.x + 3, tp.y + ts.y + 1), IM_COL32(15, 16, 20, 220), 3.0f);
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), t.c_str());
    }
    dl->PopClipRect();
    if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());   // the drag's value at the cursor
    else if (hov && !manip_.holds() && manip_.hot() >= MH_EXTRA + DZ_MIDDLE && manip_.hot() < MH_EXTRA + DZ_SIDE + 4)
        ImGui::SetTooltip("%s", manip_.hot() == MH_EXTRA + DZ_MIDDLE ? "Drag: move the zone" : "Drag: move this side, kept straight");
    if (manip_.holds()) {   // the press is the tool's: nothing else under the mouse lights up, no click picks
        dz_hov_.clear();
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) dz_press_ = false;
        return true;
    }
    // 08.11.2026 (S22a, PLAN_43): whatever of the room is under the mouse - a line of this page: the first there, the picked one there
    // already - the next (one zone in two events: each in turn); another kind's thing (a mark, a model, the other zones): yellow and
    // named at the mouse, a click opens its page with it picked. The mouse over the Room tab's row - that one
    RoomHit rh;
    const bool got = hov && room_hit(L, active, io.MousePos.x - x0, io.MousePos.y - y0, rh);
    int rk = -1, ri = -1;
    if (got && rh.kind == active) dz_hov_ = rh.key;
    else {
        dz_hov_ = hov ? std::string() : dz_list_hov_;
        if (got) {
            rk = rh.kind;
            ri = rh.idx;
        } else if (!hov && room_list_k_ >= 0 && room_list_k_ != active) {
            rk = room_list_k_;
            ri = room_list_i_;
        }
    }
    if (rk != room_hov_k_ || ri != room_hov_i_) {
        room_hov_k_ = rk;
        room_hov_i_ = ri;
        room_hov_t_ = rk >= 0 ? room_title(L, rk, ri) : std::string();
    }
    if (hov && room_hov_k_ >= 0) {   // the view's image is the last item
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        room_hov_name(r0.x, r0.y, r1.x, r1.y, io.MousePos.x, io.MousePos.y);
    }
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) dz_press_ = true;
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (dz_press_ && hov && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 9.0f && !cyc_.again) {   // a click, not a turn
                                                                                                         // of the view (S22e: a
                                                                                                         // click again - room_cycle's)
            if (got) room_pick(L, active, rh);
            else {   // on nothing: none picked
                dz_key_.clear();
                dz_room_ = L.c.file ? L.c.file->stem : std::string();
            }
        }
        dz_press_ = false;
    }
    return false;   // the view's own moves stay (turn, fly)
}

// 08.11.2026 (S22a, D8, PLAN_43): the room's doors and zones are rows of the Room tab (the Outliner, on the left) and zones in the
// view - a click on one picks it; here the picked one's inspector (S21's), else what to do and the way to the Script and the map
void App::dz_panel(Loaded& L) {
    RoomEdit& E = L.ed;
    const bool doors = sel_.k == K_DOORS;
    {   // what the header's Revert to game... takes back here: the script (the doors and zones are its lines)
        const bool have = fs::exists(room_mods_dir(*L.c.file) / "script.txt");
        revert_decl("script.txt", have || E.dirty_script, reset_text(have, "script.txt"), [this, &L] {
            revert_edit(L, 3);
            L.ed.scn_from.clear();
        });
        // 16.11.2026 (S70, the audit's B13): To last save - the script as saved (the doors and zones are its lines)
        revert_saved_decl(E.dirty_script || E.dirty_pieces, "The changes of the script since the last save go.", [this, &L] { edit_to_saved(L, 3); });
    }
    // (S37c) its zone dragged in the view: the middle moves it, a side resizes it kept straight (no corners: it stays a rectangle)
    hint_line(doors ? "Click a door in the view or in Room. Drag its zone's middle to move it, a side to resize it."
                    : "Click a zone in the view or in Room. Drag its middle to move it, a side to resize it.",
              doors ? "Each door is a line of the room's Script: a zone on the floor and the room it leads to.\n"
                      "A side goes straight out or in, the zone's other sides keep their lines.\n"
                      "F or Look at it: the view onto the picked one's zone.\n"
                      "Show in Script: the line among the others of its event."
                    : "Each zone is a line of the room's Script: an area on the floor and what it does there.\n"
                      "A side goes straight out or in, the zone's other sides keep their lines.\n"
                      "F or Look at it: the view onto the picked one.\n"
                      "The items' zones are in Items. Show in Script: the line among the others of its event.");
    room_add_row(L, doors ? 3 : 4);   // (S187)
    script_newer_line(E);
    std::vector<int> rows;
    if (!dz_rows(L, doors, rows)) {
        ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", E.scn_err.c_str());
        ImGui::TextDisabled("%s", "The room's script does not read: fix it in Script (Text).");
        return;
    }
    std::map<int, std::string> sub_title = sub_titles(L, false), sub_ui = sub_titles(L, true);
    ScnRoomNames rn;
    ScnCtx nm;
    scn_ctx_room(L, nm, rn, sub_title);
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    if (dz_room_ != stem) {   // another room: none of its lines picked yet
        dz_room_ = stem;
        dz_key_.clear();
    }
    dz_scroll_ = false;
    int pick = -1;
    for (int i : rows)
        if (scn_key(E.scn_atoms[i]) == dz_key_) pick = i;
    bool changed = false, go_script = false, go_map = false;
    ImGui::PushID("dzins");
    if (pick < 0) {
        ImGui::TextDisabled("%s", rows.empty() ? (doors ? "No doors in the room's script." : "No zones in the room's script.")
                                  : doors      ? "Pick a door: click its zone in the view, or in Room."
                                               : "Pick a zone: click it in the view, or in Room.");
        if (ImGui::Button("Open Script###dzscr")) go_script = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", doors ? "Doors are lines of the room's Script" : "Zones are lines of the room's Script");
        if (doors) {
            ImGui::SameLine();
            if (ImGui::Button("Room map###dzmap")) go_map = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The rooms and the doors between them: where a door leads, where she arrives");
        }
    } else {
        ScriptAtom& a = E.scn_atoms[pick];
        const ScnOp* o = scn_op(a);
        std::set<int> subs;   // the events of the lines: named after the line when there are more than one
        for (int i : rows) subs.insert(line_event(E, i));
        const int own = line_event(E, pick);
        auto su = sub_ui.find(own);
        const std::string ev = su != sub_ui.end() ? su->second : nm.sub(own);
        std::string t = scn_line_phrase(a, nm);
        if (subs.size() > 1) t += "  (" + ev + ")";
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.56f, 0.32f, 0.14f, 1));
        ImGui::CollapsingHeader((t + "###dzhead").c_str(), ImGuiTreeNodeFlags_Leaf);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Event: %s", ev.c_str());
        if (ImGui::Button("Look at it###dzlook")) dz_look_ = true;   // (S37c)
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The view onto its zone (F)");
        ImGui::SameLine();
        if (ImGui::Button("Show in Script")) go_script = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The line in the room's Script, among the others of its event");
        if (doors) {
            ImGui::SameLine();
            if (ImGui::Button("Room map###dzmap")) go_map = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The rooms and the doors between them: where a door leads, where she arrives");
            const bool was = door_pick_.on;
            if (door_inspector(L, a)) changed = true;
            if (!was && door_pick_.on) door_pick_.doors = true;   // the arrival picked in that room: back to this page
            if (o) {
                const bool more = ImGui::TreeNode("More###dzmore");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Every field of the line");
                if (more) {
                    for (auto& f : o->fields)
                        if (scn_field_ui(L, a, f, nm, sub_ui)) changed = true;
                    ImGui::TreePop();
                }
            }
        } else if (o) {
            for (auto& f : o->fields)
                if (scn_field_ui(L, a, f, nm, sub_ui)) changed = true;
        }
    }
    ImGui::PopID();
    if (changed) scenario_commit(L);
    if (go_script) {   // the room's Script: the picked line shown among the others of its event
        const DiscFile* f = L.c.file;
        const std::string k = pick >= 0 ? dz_key_ : std::string();
        select(Sel{f, K_SCRIPT, -1, -1});
        if (!k.empty())
            if (Loaded* LS = load(f)) scn_show_line(*LS, k);
        return;
    }
    if (go_map) {   // the room map: where the doors lead
        pick_folder(kPageMap);
        map_want_ = true;
        return;
    }
    if (sel_.f == L.c.file && (sel_.k == K_DOORS || sel_.k == K_ZONES)) dz_refresh(L, doors, false);
}

// 08.11.2026 (S22a): a door or zone picked (the view of any page of the room, the Room tab): its page, the line picked
void App::room_pick_dz(Loaded& L, bool doors, const std::string& key) {
    const DiscFile* f = L.c.file;
    dz_key_ = key;
    dz_room_ = f ? f->stem : std::string();
    dz_scroll_ = true;
    room_open_kind_ = doors ? 3 : 4;
    const Kind k = doors ? K_DOORS : K_ZONES;
    if (!(sel_.f == f && sel_.k == k)) {
        if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
        select(Sel{f, k, -1, -1});
    }
}

// 08.11.2026 (S22b): a line of the Script picked (a light's, an effect's or a sound's mark in the view or its row in the Room tab,
// a line of the drawer on another page): the Script page with it picked, in sight
void App::room_pick_line(Loaded& L, const std::string& key) {
    const DiscFile* f = L.c.file;
    if (!(sel_.f == f && sel_.k == K_SCRIPT)) {
        if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
        select(Sel{f, K_SCRIPT, -1, -1});
    }
    if (Loaded* LS = load(f)) {
        if (!scn_show_line(*LS, key)) LS->ed.scn_sel = key;   // (an Else row: of the event shown)
        scn_scroll_ = true;
    }
}

// the zones of the room's doors or zones in the colour col, the line of atom hov in hcol (the marks of another page, S22a)
void App::dz_lines(Loaded& L, bool doors, std::vector<float>& lines, const float* col, int hov, const float* hcol) {
    std::vector<int> rows;
    if (!dz_rows(L, doors, rows)) return;
    json a = json::array(), h = json::array();
    for (int i : rows) (i == hov ? h : a).push_back(dz_zone(L.ed.scn_atoms[i]));
    placement_overlay(a, doors ? 2 : 3, lines, col);
    placement_overlay(h, doors ? 2 : 3, lines, hcol);
}

// the room's doors or zones as the Script says them (the event in brackets when they are in more than one), made again only when
// the script changes (the Room tab draws them every frame)
bool App::dz_titles(Loaded& L, bool doors, std::vector<DzRow>& out) {
    out.clear();
    std::vector<int> rows;
    if (!dz_rows(L, doors, rows)) return false;
    return line_titles(L, rows, dz_tcache_[doors ? 1 : 0], out);
}

// 08.11.2026 (S22b): the lights (5) or the effects and sounds (6) of the room's script - its lines with a place in the room (the
// Script view's marks): a light moved to a point, an effect at a point (not one fixed to an actor), a sound at a point
// (S22c: 7 - the event shots, 0x2E and 0x4C: an eye and a target)
bool App::sl_rows(Loaded& L, int kind, std::vector<int>& out) {
    out.clear();
    if (!L.c.is_room) return false;
    ensure_edit(L);
    if (!scenario_sync(L)) return false;
    const std::vector<ScriptAtom>& at = L.ed.scn_atoms;
    for (int i = 0; i < (int)at.size(); i++) {
        const ScriptAtom& a = at[i];
        if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
        const int op = a.b[0];
        if (kind == 5 ? op != 0x5F : kind == 7 ? (op != 0x2E && op != 0x4C) : (op != 0x42 && op != 0x55)) continue;
        if (!scn_points(a).empty()) out.push_back(i);
    }
    return true;
}

bool App::sl_point(const ScriptAtom& a, float& x, float& y, float& z) {
    const std::vector<ScnPoint> ps = scn_points(a);
    if (ps.empty()) return false;
    const int p = ps[0].at;
    x = (int16_t)le16(&a.b[p]);
    y = (int16_t)le16(&a.b[p + 2]);
    z = (int16_t)le16(&a.b[p + 4]);
    return true;
}

bool App::sl_titles(Loaded& L, int kind, std::vector<DzRow>& out) {
    out.clear();
    std::vector<int> rows;
    if (!sl_rows(L, kind, rows)) return false;
    return line_titles(L, rows, sl_tcache_[kind == 5 ? 0 : kind == 6 ? 1 : 2], out);
}

// the lines rows (atoms) as the Script says them, made again only when the script changes
bool App::line_titles(Loaded& L, const std::vector<int>& rows, DzTitleCache& C, std::vector<DzRow>& out) {
    // 08.11.2026 (S22e): also made again when the language changes and when the library (motions, models) or the flags'
    // dictionary gets ready - titles made before them kept the stand-in names ("ST106_33", "Flag 4/245") till a script edit
    const bool lib = lib_.ready.load(), fd = fdict_ready_.load();
    if (!C.ready || C.f != L.c.file || C.src != L.ed.scn_from || C.lang != g_lang || C.lib != lib || C.fd != fd) {
        C.f = L.c.file;
        C.src = L.ed.scn_from;
        C.ready = true;
        C.lang = g_lang;
        C.lib = lib;
        C.fd = fd;
        tcache_builds_++;   // 08.11.2026 (S22e): counted (--polish-probe)
        C.rows.clear();
        std::map<int, std::string> sub_title = sub_titles(L, false), sub_ui = sub_titles(L, true);
        ScnRoomNames rn;
        ScnCtx nm;
        scn_ctx_room(L, nm, rn, sub_title);
        std::set<int> subs;
        for (int i : rows) subs.insert(line_event(L.ed, i));
        for (int i : rows) {
            const ScriptAtom& a = L.ed.scn_atoms[i];
            DzRow r;
            r.atom = i;
            r.key = scn_key(a);
            r.title = scn_line_phrase(a, nm);
            if (subs.size() > 1) {
                const int own = line_event(L.ed, i);
                auto su = sub_ui.find(own);
                r.title += "  (" + (su != sub_ui.end() ? su->second : nm.sub(own)) + ")";
            }
            C.rows.push_back(r);
        }
    }
    out = C.rows;
    return true;
}

std::string App::room_title(Loaded& L, int kind, int idx) {
    if (kind >= 7) {   // 08.11.2026 (S22c): a camera, a floor or a wall, a footsteps zone, an event shot
        std::vector<DzRow> rows;
        if (layer_rows(L, kind, rows))
            for (const DzRow& r : rows)
                if (r.atom == idx) return r.title;
        return std::string();
    }
    if (kind >= 3) {
        std::vector<DzRow> rows;
        if (kind >= 5 ? sl_titles(L, kind, rows) : dz_titles(L, kind == 3, rows))
            for (const DzRow& r : rows)
                if (r.atom == idx) return r.title;
        return std::string();
    }
    const json& arr = kind == 1 ? L.ed.items : kind == 2 ? L.ed.pieces : L.ed.enemies;
    const std::vector<std::string> t = entry_titles(L, arr, kind);
    return idx >= 0 && idx < (int)t.size() ? t[idx] : std::string();
}

// 08.11.2026 (S22e): the thing is the pick now (on its page)
bool App::room_hit_picked(Loaded& L, const RoomHit& h) {
    const DiscFile* f = L.c.file;
    if (!f || sel_.f != f || h.kind < 0) return false;
    if (sel_.k == K_SCRIPT) return !h.key.empty() && L.ed.scn_sel == h.key;   // a line of the Script (an event shot too)
    if (h.kind <= 2) {
        const Kind k = h.kind == 1 ? K_ITEMS : h.kind == 2 ? K_PIECES : K_ENEMIES;
        return sel_.k == k && edit_file_ == f && edit_items_ == h.kind && edit_sel_ == h.idx && edit_group_.empty();
    }
    if (h.kind <= 4) return sel_.k == (h.kind == 3 ? K_DOORS : K_ZONES) && dz_room_ == f->stem && dz_key_ == h.key;
    if (h.kind <= 6 || (h.kind == 7 && h.idx >= kRoomShot)) return false;   // picked on the Script page (above)
    const Kind k = h.kind == 7 ? (cams_merged(f) ? K_DISPLAY : K_CAMS)   // (S99) a camera of a room with Edit Mesh: there
                 : h.kind == 8 ? K_COLL : h.kind == 10 ? K_CCOLL : h.kind == 11 ? K_LIGHTS : K_TRIGS;
    return sel_.k == k && layer_sel(L, h.kind, h.idx);
}

// 08.11.2026 (S22e, PLAN_43 S9): a click again on the same spot picks the next thing there. Before the page (after = false), a
// press: the spot of the last click (under 3 px), the same room, view and camera, no undo step since, more than one thing there -
// again (the pages leave their own pick to this; the list's first becomes what that click took). After the page, let go unmoved:
// again - the next of them picked, "2 of 3 here: ..." in the toast; else the list of the things there made for the next click
void App::room_cycle(Loaded& L, bool hov, float x0, float y0, bool after) {
    const ImGuiIO& io = ImGui::GetIO();
    const float mx = io.MousePos.x - x0, my = io.MousePos.y - y0;
    float eye[3], tgt[3];
    v3d_.eye_mm(eye);
    v3d_.target_mm(tgt);
    auto same_view = [&]() {
        for (int k = 0; k < 3; k++)
            if (fabsf(eye[k] - cyc_.eye[k]) > 1.0f || fabsf(tgt[k] - cyc_.tgt[k]) > 1.0f) return false;
        return v3d_.view_w() == cyc_.vw && v3d_.view_h() == cyc_.vh;
    };
    auto picked = [&]() {
        for (int i = 0; i < (int)cyc_.hits.size(); i++)
            if (room_hit_picked(L, cyc_.hits[i])) return i;
        return -1;
    };
    if (!after) {
        if (!hov || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
        cyc_.down = !io.KeyAlt && !io.KeyCtrl && !io.KeyShift && room_page_kind() >= 0;
        cyc_.again = cyc_.down && cyc_.f == L.c.file && cyc_.hits.size() > 1 && cyc_.serial == hist_serial_ && fabsf(mx - cyc_.x) < 3.0f &&
                     fabsf(my - cyc_.y) < 3.0f && same_view();
        if (cyc_.again) {
            cyc_.at = picked();
            if (cyc_.fresh && cyc_.at > 0) {   // the list's first: what the click that made it took
                const RoomHit h = cyc_.hits[cyc_.at];
                cyc_.hits.erase(cyc_.hits.begin() + cyc_.at);
                cyc_.hits.insert(cyc_.hits.begin(), h);
                cyc_.at = 0;
            }
            cyc_.fresh = false;
        } else {
            cyc_.f = nullptr;
            cyc_.page = room_page_kind();
            cyc_.x = mx;
            cyc_.y = my;
        }
        return;
    }
    if (!cyc_.down || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) return;
    cyc_.down = false;
    const bool again = cyc_.again;
    cyc_.again = false;
    if (!hov || io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= 9.0f) {   // a drag (the view turned, a thing moved): no list
        cyc_.f = nullptr;
        return;
    }
    if (again) {
        const int n = (int)cyc_.hits.size();
        cyc_.at = (cyc_.at + 1) % n;
        const RoomHit h = cyc_.hits[cyc_.at];
        const int page = room_page_kind();
        const bool own_line = cyc_.page == 5 && page == 5 && !h.key.empty() && h.idx >= 0 && h.idx < (int)L.ed.scn_atoms.size();   // its list
        if (own_line) {   // the Script page's line: picked as its view picks it
            L.ed.scn_sel = h.key;
            scn_pt_key_ = h.key;
            scn_pt_ = std::max(0, h.pt);
            scn_scroll_ = true;
            manip_.reset();
            scenario_refresh(L);
        } else room_pick(L, page, h);
        std::string t = room_title(L, h.kind, own_line && h.kind == 7 ? kRoomShot + h.idx : h.idx);
        if (t.empty() && own_line)
            if (const ScnOp* o = scn_op(L.ed.scn_atoms[h.idx])) t = o->name;
        L.ed.msg = strfmt("%d of %d here: %s", cyc_.at + 1, n, t.empty() ? "?" : t.c_str());
    } else {
        cyc_.hits = room_hits_all(L, cyc_.page, cyc_.x, cyc_.y);
        cyc_.at = picked();
        cyc_.fresh = true;
        cyc_.f = L.c.file;
    }
    v3d_.eye_mm(cyc_.eye);
    v3d_.target_mm(cyc_.tgt);
    cyc_.vw = v3d_.view_w();
    cyc_.vh = v3d_.view_h();
    cyc_.serial = hist_serial_;
}

// the name of the thing of another kind under the mouse, below and right of it (its page in grey: a click opens it there)
void App::room_hov_name(float x0, float y0, float x1, float y1, float ax, float ay) {
    if (room_hov_t_.empty() || room_hov_k_ < 0 || room_hov_k_ > 11) return;
    static const char* kn[12] = {"Actors", "Items", "Placed pieces", "Doors", "Zones", "Script", "Script", "Cameras", "Collision",
                                 "Footsteps", "Camera collision", "Light sources"};   // (S22b, S22c, S22g, S32) its page
    const char* t = room_hov_t_.c_str();
    const std::string k = std::string("  ") + (room_hov_k_ == 7 && room_hov_i_ >= kRoomShot ? "Script" : kn[room_hov_k_]);   // a shot: Script
    const ImVec2 ts = ImGui::CalcTextSize(t), ks = ImGui::CalcTextSize(k.c_str());
    ImVec2 p(ax + 16, ay + 14);
    p.x = std::clamp(p.x, x0 + 4, std::max(x0 + 4, x1 - 4 - ts.x - ks.x));
    p.y = std::clamp(p.y, y0 + 2, std::max(y0 + 2, y1 - 2 - ts.y));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
    dl->AddRectFilled(ImVec2(p.x - 3, p.y - 1), ImVec2(p.x + ts.x + ks.x + 3, p.y + ts.y + 1), IM_COL32(15, 16, 20, 220), 3.0f);
    dl->AddText(p, IM_COL32(255, 220, 70, 255), t);
    dl->AddText(ImVec2(p.x + ts.x, p.y), IM_COL32(150, 150, 150, 255), k.c_str());
    dl->PopClipRect();
}

// 08.11.2026 (S21): --dz-probe <dir> (checks; with --select <room> --item doors, --open tables): the Doors list and its first door
// picked; the view's pick (a door's zone middle projected, picked as a click there picks); an edit of the lock as the inspector
// makes it, then Undo (back to the Doors list, the lock as it was); the arrival pick from the list and Cancel (back to the list,
// the door still picked); the Zones list; Game tables (Keypad codes picked): dz_probe.txt and frames
void App::dz_probe() {
    const fs::path dir = u8path(dz_probe_);
    const int n = ++dz_probe_n_;
    static int st = 0, at = 0, lock0 = -1;
    static std::string key0, key1;
    static const DiscFile* from = nullptr;
    auto line = [&](const std::string& s) { dz_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "dz_probe.txt").c_str(), "w")) {
            fputs(dz_log_.c_str(), t);
            fclose(t);
        }
        dz_probe_n_ = -1000;
    };
    Loaded* L = from ? load(from) : sel_.f ? load(sel_.f) : nullptr;
    auto list = [&](bool doors) {   // the rows as the panel says them
        std::vector<int> r;
        if (!L || !dz_rows(*L, doors, r)) {
            line("  (the script is not read)");
            return r;
        }
        std::map<int, std::string> sub_title = sub_titles(*L, false);
        ScnRoomNames rn;
        ScnCtx nm;
        scn_ctx_room(*L, nm, rn, sub_title);
        for (int i : r) line("  " + scn_key(L->ed.scn_atoms[i]) + "  " + scn_line_phrase(L->ed.scn_atoms[i], nm));
        return r;
    };
    auto atom = [&](const std::string& k) -> ScriptAtom* {
        if (L)
            for (auto& a : L->ed.scn_atoms)
                if (scn_key(a) == k) return &a;
        return nullptr;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (st == 0 && n >= 40 && L && L->c.is_room && sel_.k == K_DOORS) {
        from = L->c.file;
        line("room " + room_label(*from) + ", Doors:");
        const std::vector<int> r = list(true);
        if (r.empty()) {
            line("no doors");
            finish();
            return;
        }
        key0 = scn_key(L->ed.scn_atoms[r[0]]);
        dz_key_ = key0;
        dz_room_ = from->stem;
        dz_scroll_ = true;
        line("picked " + key0 + " (the list)");
        // the view's pick: the middle of a door's zone (the last first) projected - picked as a click there picks
        for (int j = (int)r.size() - 1; j >= 0 && key1.empty(); j--) {
            const ScriptAtom& a = L->ed.scn_atoms[r[j]];
            const int q = scn_quad_at(a);
            float x = 0, z = 0, sx = 0, sy = 0;
            for (int k = 0; k < 4; k++) {
                x += (int16_t)le16(&a.b[q + k * 4]) * 0.25f;
                z += (int16_t)le16(&a.b[q + k * 4 + 2]) * 0.25f;
            }
            if (!v3d_.project(x, scn_quad_y(a), z, sx, sy)) continue;
            const std::vector<std::string> got = dz_under(*L, true, sx, sy);
            if (got.empty()) continue;
            key1 = scn_key(a);
            std::string all;
            for (const std::string& g : got) all += (all.empty() ? "" : ", ") + g;
            line(strfmt("view pick at %.0f, %.0f (the middle of %s): %s - %s", sx, sy, key1.c_str(), all.c_str(),
                        std::find(got.begin(), got.end(), key1) != got.end() ? "ok" : "MISSING"));
            if (got.size() > 1) line("  one zone of more lines: a click picks " + got[0] + ", the next click " + got[1]);
        }
        if (key1.empty()) line("view pick: no door's zone middle in the view");
        st = 1;
        at = n;
    }
    if (st == 1 && n == at + 8) {
        snap_path = path_u8(dir / "1_doors.png");
        st = 2;
        at = n;
    }
    if (st == 2 && n == at + 4) {
        if (!key1.empty()) {
            dz_key_ = key1;
            dz_scroll_ = true;
        }
        st = 3;
        at = n;
    }
    if (st == 3 && n == at + 8) {
        snap_path = path_u8(dir / "2_view_pick.png");
        st = 4;
        at = n;
    }
    if (st == 4 && n == at + 4) {   // an edit as the inspector's lock makes it: a step of the history
        if (ScriptAtom* a = atom(dz_key_)) {
            lock0 = a->b[40];
            a->b[40] = (uint8_t)(lock0 == 0xFF ? 0 : 0xFF);
            const bool ok = scenario_commit(*L);
            line(strfmt("lock of %s: %d -> %d, commit %s, script changed %d", dz_key_.c_str(), lock0, lock0 == 0xFF ? 0 : 0xFF, ok ? "ok" : "REFUSED",
                        (int)L->ed.dirty_script));
        }
        st = 5;
        at = n;
    }
    if (st == 5 && n == at + 10) {
        hist_undo();
        st = 6;
        at = n;
    }
    if (st == 6 && n == at + 6) {
        ScriptAtom* a = atom(dz_key_);
        line(strfmt("Undo: lock %d (was %d) - %s; the page after it: %s", a ? (int)a->b[40] : -1, lock0, a && a->b[40] == lock0 ? "ok" : "NOT BACK",
                    sel_.f == from && sel_.k == K_DOORS ? "Doors of the room" : "ANOTHER"));
        // the arrival pick as the inspector starts it, then Cancel
        const DiscFile* tf = a ? room_file(le16(&a->b[28])) : nullptr;
        if (tf) {
            door_pick_begin(from, dz_key_, tf, false);
            if (door_pick_.on) door_pick_.doors = true;
            line("arrival pick in " + room_label(*tf) + (door_pick_.on ? "" : ": NOT STARTED"));
        } else line("arrival pick: the door leads to no room of the disc");
        st = 7;
        at = n;
    }
    if (st == 7 && n == at + 30) {
        snap_path = path_u8(dir / "3_arrival_pick.png");
        st = 8;
        at = n;
    }
    if (st == 8 && n == at + 4) {
        const std::string k = dz_key_;
        door_pick_end(false);
        line(strfmt("Cancel: the page %s, the door %s", sel_.f == from && sel_.k == K_DOORS ? "Doors of the room" : "ANOTHER",
                    dz_key_ == k && dz_room_ == from->stem ? "still picked" : "NOT PICKED"));
        st = 9;
        at = n;
    }
    if (st == 9 && n == at + 10) {
        snap_path = path_u8(dir / "4_back.png");
        st = 10;
        at = n;
    }
    if (st == 10 && n == at + 4) {
        select(Sel{from, K_ZONES, -1, -1});
        line("Zones:");
        const std::vector<int> r = list(false);
        if (!r.empty()) {
            dz_key_ = scn_key(L->ed.scn_atoms[r[0]]);
            dz_scroll_ = true;
            line("picked " + dz_key_);
        }
        st = 11;
        at = n;
    }
    if (st == 11 && n == at + 10) {
        snap_path = path_u8(dir / "5_zones.png");
        st = 12;
        at = n;
    }
    if (st == 12 && n == at + 4) {   // Game tables: Keypad codes of the program
        const DiscFile* exe = nullptr;
        for (auto& f : disc_.files)
            if (f.cat == "other" && f.name == "SLUS_009.22") exe = &f;
        line(exe ? "Game tables: Keypad codes of " + exe->name : std::string("Game tables: no SLUS_009.22"));
        if (exe) select(Sel{exe, K_CODES, -1, -1});
        st = 13;
        at = n;
    }
    if (st == 13 && n == at + 20) {
        snap_path = path_u8(dir / "6_tables.png");
        st = 14;
        at = n;
    }
    if (st == 14 && n == at + 4) finish();
}

// 10.11.2026 (S37c): --zone-probe <dir> (checks; with --select <room> --item doors): the first door picked and looked at - its area
// drawn over the view; a side pressed a quarter along it and dragged out (its two corners straight across it, a rectangle stays
// one, "Resize ..."), the side before it the same, the middle dragged (all four by the same, "Move ..."); a corner pressed and
// dragged out (the player: "no pulling by the corners" - the view turns, the zone as it was, no step), a drag beside the zone
// (the view turned, the zone not), a drag of the middle cancelled by Esc (no change, no step), Undo back to the disc's; then
// Zones, its first one picked and looked at. zone_probe.txt and frames. The mouse is ImGui's own input
void App::zone_probe(Loaded& L, float x0, float y0, float vw, float vh) {
    const fs::path dir = u8path(zone_probe_);
    const int n = ++zone_probe_n_;
    static int step = 0, wait = 0, fails = 0, feed = 0, feed_at = 0, nundo = 0, u0 = 0, nback = 0;
    static float from[2] = {0, 0}, to[2] = {0, 0}, eye0[3] = {0, 0, 0}, low_deg = 90, low_old = -1;
    static Bytes b0, b1;
    static bool esc = false;
    RoomEdit& E = L.ed;
    ImGuiIO& io = ImGui::GetIO();
    auto line = [&](const std::string& s) { zone_log_ += s + "\n"; };
    auto ok = [&](bool c, const std::string& s) {
        line(std::string(c ? "ok   " : "FAIL ") + s);
        if (!c) fails++;
    };
    auto finish = [&]() {
        line(strfmt("%s: %d FAIL", fails ? "BAD" : "OK", fails));
        if (FILE* t = fopen(path_u8(dir / "zone_probe.txt").c_str(), "w")) {
            fputs(zone_log_.c_str(), t);
            fclose(t);
        }
        zone_probe_n_ = -1000;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n < 40) return;
    if (feed) {   // a drag: the mouse to `from`, pressed, moved to `to` in 6 frames (Esc in it: cancelled), let go
        const int f = n - feed_at;
        if (f >= 1 && f <= 3) io.AddMousePosEvent(from[0], from[1]);
        if (f == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f >= 5 && f <= 10) {
            const float t = (float)(f - 4) / 6.0f;
            io.AddMousePosEvent(from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t);
        }
        if (esc && f == 11) io.AddKeyEvent(ImGuiKey_Escape, true);
        if (esc && f == 12) io.AddKeyEvent(ImGuiKey_Escape, false);
        if (f == 14) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (f == 16) {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            feed = 0;
            esc = false;
        }
        return;
    }
    if (wait > 0) {
        wait--;
        return;
    }
    const bool doors = sel_.k == K_DOORS;
    std::vector<int> rows;
    const bool have = L.c.is_room && dz_rows(L, doors, rows);
    int pi = -1;
    for (int i : rows)
        if (scn_key(E.scn_atoms[(size_t)i]) == dz_key_) pi = i;
    auto quad = [&](const Bytes& b, int k, int c) { return (int)(int16_t)le16(&b[(size_t)(4 + k * 4 + c * 2)]); };
    auto at_screen = [&](int corner, float* s) {   // a corner (0..3) or the middle (4) of the picked zone on the screen
        if (pi < 0) return false;
        const ScriptAtom& a = E.scn_atoms[(size_t)pi];
        float x = 0, z = 0;
        for (int k = 0; k < 4; k++) {
            if (corner < 4 && k != corner) continue;
            const float w = corner < 4 ? 1.0f : 0.25f;
            x += quad(a.b, k, 0) * w;
            z += quad(a.b, k, 1) * w;
        }
        float sx, sy;
        if (!v3d_.project(x, scn_quad_y(a), z, sx, sy)) return false;
        s[0] = x0 + sx;
        s[1] = y0 + sy;
        return true;
    };
    auto drag = [&](const float* f, float dx, float dy, bool cancel) {
        from[0] = f[0];
        from[1] = f[1];
        to[0] = f[0] + dx;
        to[1] = f[1] + dy;
        esc = cancel;
        feed = 1;
        feed_at = n;
        nundo = (int)E.undo.size();
    };
    // a side (corners k - k+1) pressed a quarter along it from corner k (its middle when short: clear of its ends, nobody's),
    // dragged 40 px straight out on the screen
    auto side_drag = [&](int k) {
        float a[2], c[2], m[2];
        if (!at_screen(k, a) || !at_screen((k + 1) & 3, c) || !at_screen(4, m)) {
            line("FAIL the side off the screen");
            fails++;
            return false;
        }
        const float ex = c[0] - a[0], ey = c[1] - a[1], el = std::hypot(ex, ey), t = el > 64 ? 0.25f : 0.5f;
        float p[2] = {a[0] + ex * t, a[1] + ey * t}, nx = el > 0 ? -ey / el : 0, ny = el > 0 ? ex / el : 0;
        if ((p[0] - m[0]) * nx + (p[1] - m[1]) * ny < 0) {
            nx = -nx;
            ny = -ny;
        }
        drag(p, nx * 40, ny * 40, false);
        return true;
    };
    auto worst_cos = [&](const Bytes& b) {   // the zone's corners off square: the largest |cos| of a corner's angle (0: a rectangle)
        float w = 0;
        for (int k = 0; k < 4; k++) {
            const int j = (k + 1) & 3, i = (k + 3) & 3;
            const float ax = (float)(quad(b, j, 0) - quad(b, k, 0)), az = (float)(quad(b, j, 1) - quad(b, k, 1));
            const float bx = (float)(quad(b, i, 0) - quad(b, k, 0)), bz = (float)(quad(b, i, 1) - quad(b, k, 1));
            const float l = std::hypot(ax, az) * std::hypot(bx, bz);
            w = std::max(w, l > 0 ? std::fabs(ax * bx + az * bz) / l : 1.0f);
        }
        return w;
    };
    const std::string what = E.undo.empty() ? std::string("-") : E.undo.back().what;
    // side k (corners k - k+1) pulled out of b1: those two corners by the same, straight across the side, the rest as it was, a
    // rectangle stays one, one step "Resize ..."
    auto side_check = [&](int k) {
        const int j = (k + 1) & 3;
        const Bytes& b = E.scn_atoms[(size_t)std::max(pi, 0)].b;
        const int ax = quad(b, k, 0) - quad(b1, k, 0), az = quad(b, k, 1) - quad(b1, k, 1);
        const int bx = quad(b, j, 0) - quad(b1, j, 0), bz = quad(b, j, 1) - quad(b1, j, 1);
        const float ex = (float)(quad(b1, j, 0) - quad(b1, k, 0)), ez = (float)(quad(b1, j, 1) - quad(b1, k, 1)), el = std::hypot(ex, ez);
        const float along = el > 0 ? std::fabs(ax * ex + az * ez) / el : 1e9f;
        bool rest = pi >= 0 && b.size() == b1.size();
        for (size_t i = 0; i < b.size() && rest; i++) {
            const size_t ck = (size_t)(4 + k * 4), cj = (size_t)(4 + j * 4);
            if ((i < ck || i >= ck + 4) && (i < cj || i >= cj + 4)) rest = b[i] == b1[i];
        }
        ok(rest && (ax || az) && ax == bx && az == bz && along <= 1.0f,
           strfmt("side %d pressed a quarter along it, dragged 40 px out: corners %d and %d by %d %d mm (%.0f mm along the side), "
                  "the other corners and bytes as they were", k, k, j, ax, az, along));
        const float w0 = worst_cos(b1), w1 = worst_cos(b);
        ok(w0 > 0.002f || w1 <= 0.002f, strfmt("... the zone a rectangle before and after it (its corners off square %.4f, %.4f)", w0, w1));
        ok(what.rfind("Resize ", 0) == 0 && (int)E.undo.size() == nundo + 1, "its step: \"" + what + "\"");
        b1 = b;
    };
    switch (step) {
    case 0:   // the first door picked as the list picks it, looked at
        if (!have || sel_.k != K_DOORS || rows.empty()) {
            line(have ? "no doors on this page" : "the room's script is not read");
            finish();
            return;
        }
        dz_key_ = scn_key(E.scn_atoms[(size_t)rows[0]]);
        dz_room_ = L.c.file->stem;
        dz_scroll_ = true;
        dz_look_ = true;
        line("room " + L.c.file->stem + ", door " + dz_key_ + " picked, looked at");
        step = 1;
        wait = 12;
        break;
    case 1: {
        float c0[2] = {0, 0}, m[2] = {0, 0};
        const bool seen = pi >= 0 && dz_area_drawn_ && at_screen(0, c0) && at_screen(4, m) && c0[0] > x0 && c0[0] < x0 + vw && c0[1] > y0 &&
                          c0[1] < y0 + vh;
        ok(seen, strfmt("its area drawn over the view, its corner 0 at %.0f %.0f, the middle at %.0f %.0f", c0[0], c0[1], m[0], m[1]));
        snap_path = path_u8(dir / "zone_picked.png");
        if (pi < 0 || !at_screen(0, c0)) {
            finish();
            return;
        }
        b0 = b1 = E.scn_atoms[(size_t)pi].b;
        u0 = (int)E.undo.size();
        if (!side_drag(1)) {   // the player: "pull a side, so that it all stays even"
            finish();
            return;
        }
        step = 20;
        wait = 4;
        break;
    }
    case 20:   // side 1 pulled out: corners 1 and 2 by the same, straight across the side; 0 and 3 as they were; a rectangle stays one
        side_check(1);
        snap_path = path_u8(dir / "zone_side.png");
        step = 24;
        break;
    case 24:   // as a hand would: the same thing changed again within 0.4 s of its step is that step (record_step, ui_history.cpp)
        if (E.hist_t >= 0 && ImGui::GetTime() - E.hist_t < 0.5) break;
        if (!side_drag(0)) {   // the side before it (corners 0 - 1), that side's line now longer
            finish();
            return;
        }
        step = 21;
        wait = 4;
        break;
    case 21: {
        side_check(0);
        float m[2];
        if (!at_screen(4, m)) {
            line("FAIL the middle off the screen");
            fails++;
            finish();
            return;
        }
        drag(m, 50, 30, false);   // from the view looked at (S37d: a view along the floor - case 30)
        step = 3;
        wait = 4;
        break;
    }
    case 3: {
        const Bytes& b = E.scn_atoms[(size_t)std::max(pi, 0)].b;
        const int dx = quad(b, 0, 0) - quad(b1, 0, 0), dzz = quad(b, 0, 1) - quad(b1, 0, 1);
        bool same = pi >= 0 && (dx || dzz);
        for (int k = 1; k < 4 && same; k++) same = quad(b, k, 0) - quad(b1, k, 0) == dx && quad(b, k, 1) - quad(b1, k, 1) == dzz;
        ok(same, strfmt("the middle dragged 50 30 px: all four corners by %d %d mm", dx, dzz));
        ok(what.rfind("Move ", 0) == 0 && (int)E.undo.size() == nundo + 1, "its step: \"" + what + "\"");
        snap_path = path_u8(dir / "zone_moved.png");
        b1 = b;
        float c0[2], m[2];
        if (!at_screen(0, c0) || !at_screen(4, m)) {
            line("FAIL corner 0 off the screen");
            fails++;
            finish();
            return;
        }
        v3d_.eye_mm(eye0);
        const float ux = c0[0] - m[0], uy = c0[1] - m[1], ul = std::max(std::hypot(ux, uy), 1.0f);
        drag(c0, ux / ul * 40, uy / ul * 40, false);   // the player: "no pulling by the corners" - pressed on it, dragged out
        step = 2;
        wait = 4;
        break;
    }
    case 2: {   // corner 0: no handle there - the view turned, the zone as it was (still a rectangle), no step
        float e[3];
        v3d_.eye_mm(e);
        const float moved = std::fabs(e[0] - eye0[0]) + std::fabs(e[1] - eye0[1]) + std::fabs(e[2] - eye0[2]);
        const bool same = pi >= 0 && E.scn_atoms[(size_t)pi].b == b1 && (int)E.undo.size() == nundo;
        const float w = worst_cos(b1);
        ok(same, strfmt("corner 0 pressed, dragged 40 px out: the zone as it was (its corners off square %.4f), no step", w));
        ok(moved > 1.0f, strfmt("... the view turned instead (its eye %.0f mm)", moved));
        step = 30;
        wait = 2;
        break;
    }
    case 30: {   // (S37d) a view along the floor: the eye 600 mm over the zone's height, 8 m off its middle, looking at it
        if (E.hist_t >= 0 && ImGui::GetTime() - E.hist_t < 0.5) break;   // its own step, not the middle's before (record_step)
        const ScriptAtom& a = E.scn_atoms[(size_t)std::max(pi, 0)];
        float c[3] = {0, scn_quad_y(a), 0}, e[3];
        for (int k = 0; k < 4; k++) {
            c[0] += quad(a.b, k, 0) * 0.25f;
            c[2] += quad(a.b, k, 1) * 0.25f;
        }
        v3d_.eye_mm(e);
        const float hx = e[0] - c[0], hz = e[2] - c[2], hl = std::max(std::hypot(hx, hz), 1.0f);
        const float eye[3] = {c[0] + hx / hl * 8000, c[1] - 600, c[2] + hz / hl * 8000};
        v3d_.look_from(eye, c);
        step = 31;
        wait = 3;
        break;
    }
    case 31: {   // the middle pressed, dragged 50 px right and 30 px up (toward the horizon: the plane's point races off there)
        float m[2];
        if (pi < 0 || !at_screen(4, m)) {
            line("FAIL the middle off the screen (the low view)");
            fails++;
            finish();
            return;
        }
        const float qy = scn_quad_y(E.scn_atoms[(size_t)pi]);
        float o[3], d[3], ga[2], gb[2];
        low_deg = 90;
        if (v3d_.ray(m[0] - x0, m[1] - y0, o, d)) low_deg = std::asin(std::clamp(qy >= o[1] ? d[1] : -d[1], -1.0f, 1.0f)) * 57.29578f;
        low_old = v3d_.ground(m[0] - x0, m[1] - y0, qy, ga[0], ga[1]) && v3d_.ground(m[0] + 50 - x0, m[1] - 30 - y0, qy, gb[0], gb[1])
                      ? std::hypot(gb[0] - ga[0], gb[1] - ga[1])
                      : -1;
        drag(m, 50, -30, false);
        step = 32;
        wait = 4;
        break;
    }
    case 32: {   // a bounded move along the mouse: all four corners by the same, its middle still beside the mouse; one step
        const Bytes& b = E.scn_atoms[(size_t)std::max(pi, 0)].b;
        const int dx = quad(b, 0, 0) - quad(b1, 0, 0), dzz = quad(b, 0, 1) - quad(b1, 0, 1);
        bool same = pi >= 0 && (dx || dzz);
        for (int k = 1; k < 4 && same; k++) same = quad(b, k, 0) - quad(b1, k, 0) == dx && quad(b, k, 1) - quad(b1, k, 1) == dzz;
        const float dist = std::hypot((float)dx, (float)dzz);
        ok(same && low_deg < 10.0f,
           strfmt("a low view (the ray %.1f deg down onto the zone's plane at its middle): the middle dragged 50 -30 px, all four "
                  "corners by %d %d mm", low_deg, dx, dzz));
        const std::string old = low_old >= 0 ? strfmt("%.0f mm", low_old) : std::string("none (over the horizon)");
        ok(dist > 0 && (low_old < 0 ? dist < 5000 : dist < low_old * 0.5f),
           strfmt("... a steady way: %.0f mm (the plane's own point under the mouse: %s)", dist, old.c_str()));
        float m[2] = {0, 0};
        const bool seen = at_screen(4, m);
        ok(seen && std::fabs(m[0] - to[0]) <= 10.0f,
           strfmt("... its middle kept up sideways: %.0f px beside the mouse (%.0f px below it)", m[0] - to[0], m[1] - to[1]));
        ok(what.rfind("Move ", 0) == 0 && (int)E.undo.size() == nundo + 1, "its step: \"" + what + "\"");
        snap_path = path_u8(dir / "zone_low.png");
        b1 = b;
        v3d_.eye_mm(eye0);
        // beside it: the view's corner farthest from the zone's middle, 60 px in from it
        float p[2];
        if (!seen) {
            m[0] = x0 + vw / 2;
            m[1] = y0 + vh / 2;
        }
        p[0] = m[0] < x0 + vw / 2 ? x0 + vw - 90 : x0 + 60;
        p[1] = m[1] < y0 + vh / 2 ? y0 + vh - 90 : y0 + 140;
        drag(p, 80, 0, false);
        step = 4;
        wait = 4;
        break;
    }
    case 4: {
        float e[3];
        v3d_.eye_mm(e);
        const float moved = std::fabs(e[0] - eye0[0]) + std::fabs(e[1] - eye0[1]) + std::fabs(e[2] - eye0[2]);
        ok(pi >= 0 && E.scn_atoms[(size_t)pi].b == b1 && (int)E.undo.size() == nundo, "a drag beside the zone: the zone as it was, no step");
        ok(moved > 1.0f, strfmt("... and the view turned (its eye %.0f mm)", moved));
        float m[2];
        if (!at_screen(4, m)) {
            line("FAIL the middle off the screen");
            fails++;
            finish();
            return;
        }
        drag(m, 60, 0, true);
        step = 5;
        wait = 4;
        break;
    }
    case 5:
        ok(pi >= 0 && E.scn_atoms[(size_t)pi].b == b1 && (int)E.undo.size() == nundo, "the middle dragged, Esc in the drag: as it was, no step");
        nback = 0;
        step = 6;
        wait = 1;
        break;
    case 6:   // the steps undone back to where it began (side 1, side 0, the middle, the middle at the low view)
        if ((int)E.undo.size() > u0 && nback < 8) {
            hist_undo();
            nback++;
            wait = 3;
            break;
        }
        step = 7;
        wait = 6;
        break;
    case 7:
        ok(pi >= 0 && E.scn_atoms[(size_t)pi].b == b0 && nback == 4,
           strfmt("Undo %d times: the zone as the disc's (%s)", nback, E.dirty_script ? "script changed" : "script as the disc's"));
        select(Sel{L.c.file, K_ZONES, -1, -1});
        step = 8;
        wait = 8;
        break;
    case 8:
        if (sel_.k != K_ZONES || !have || rows.empty()) {
            line("no zones on the Zones page");
            finish();
            return;
        }
        dz_key_ = scn_key(E.scn_atoms[(size_t)rows[0]]);
        dz_room_ = L.c.file->stem;
        dz_scroll_ = true;
        dz_look_ = true;
        step = 9;
        wait = 12;
        break;
    case 9:
        ok(pi >= 0 && dz_area_drawn_, "Zones: " + dz_key_ + " picked and looked at, its area drawn");
        snap_path = path_u8(dir / "zone_zones.png");
        step = 10;
        wait = 3;
        break;
    default:
        finish();
        return;
    }
}

// ---------------------------------------------------------------- the room map
void App::map_scan_start() {
    if (map_busy_.load() || !disc_.is_open()) return;
    if (map_job_ && map_job_->joinable()) map_job_->join();   // the scan before: done (map_busy_)
    const fs::path img = disc_.image_path, work = work_root();
    int gen;
    {
        std::lock_guard<std::mutex> lk(map_mu_);
        gen = ++map_gen_;
    }
    map_busy_ = true;
    map_job_ = std::make_unique<std::thread>([this, img, work, gen] {
        Disc d;   // its own handle on the image: the UI keeps reading with disc_
        std::string err;
        std::map<std::string, std::vector<MapDoor>> m;
        std::map<std::string, MapGeo> geo;   // 09.11.2026 (S27): the floor plans (the disc's)
        std::map<std::string, MapCalRoom> cal;   // 09.11.2026 (S27b): the game's map and what puts each room on its plate
        std::vector<GamePlate> plates;
        std::string why;
        if (d.open(img, err)) {
            for (auto& f : d.files) {
                if (f.cat != "rooms" || room_id(f.stem) < 0) continue;
                std::vector<MapDoor>& v = m[f.stem];
                Bytes b;   // the script the Studio edits: the work folder's, else the disc's
                const bool txt = read_file(work / "rooms" / u8path(f.stem) / "script.txt", b);
                if (txt) doors_of_text(std::string(b.begin(), b.end()), v);
                doors_of_disc(d, f, txt ? nullptr : &v, &geo[f.stem], &cal[f.stem]);
            }
            game_map_read(d, plates, why);
        } else
            why = err;
        std::lock_guard<std::mutex> lk(map_mu_);
        if (gen == map_gen_) {
            map_job_doors_ = std::move(m);
            map_job_geo_ = std::move(geo);
            map_job_cal_ = std::move(cal);
            map_job_plates_ = std::move(plates);
            map_job_game_why_ = why;
            map_ready_ = true;
        }
        map_busy_ = false;
    });
}

// a room's doors as they are now: a room in memory from its script (the keys of its lines), the others as the scan read them
const std::vector<MapDoor>& App::map_room_doors(const DiscFile& f) {
    auto it = cache_.find(&f);
    if (it != cache_.end() && it->second->ed.loaded) {
        Loaded& L = *it->second;
        auto& live = map_live_[f.stem];
        if (live.first != L.ed.script || live.second.empty()) {
            live.first = L.ed.script;
            live.second.clear();
            if (!L.ed.script_newer && scenario_sync(L)) {
                for (const ScriptAtom& a : L.ed.scn_atoms)
                    if (door_line(a)) live.second.push_back(door_of(a.b.data(), scn_key(a)));
            } else
                doors_of_text(L.ed.script, live.second);
        }
        return live.second;
    }
    static const std::vector<MapDoor> none;
    auto m = map_doors_.find(f.stem);
    return m != map_doors_.end() ? m->second : none;
}

// 09.11.2026 (S27): view_room_map - the map of the game, ui_map.cpp; it names locks as the Lock list does
std::string door_lock_text(int v) { return lock_label(v); }

// ---------------------------------------------------------------- checks
// --map-drop: the mouse of ImGui presses FROM's door by its head (frame 2) and moves it to the aim (5..16), then holds it. 30.11.2026
// (S95, second review): it lets go when the room under the mouse (the tooltip's "Leads to") has been TO 0.4 s running, past the
// names' 0.3 s; TO's name drawn and the mouse not on TO: on to that name (8 frames, 4 times at most); 2.5 s with no TO under it:
// it lets go there, a FAIL line. The room under the mouse and the names are the last map frame's (map_hov_, map_names_)
void App::map_drop_probe() {
    if (map_drop_req_.empty() || map_drop_t0_ < 0 || map_drop_key_.empty() || map_drop_up_ >= 0) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - map_drop_t0_;
    if (f < 0) return;
    auto move = [&](float k) {
        io.AddMousePosEvent(map_drop_pts_[0] + (map_drop_pts_[2] - map_drop_pts_[0]) * k, map_drop_pts_[1] + (map_drop_pts_[3] - map_drop_pts_[1]) * k);
    };
    if (f <= 16) {
        move(f <= 4 ? 0.0f : (f - 4) / 12.0f);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        return;
    }
    if (map_drop_mv_f_ >= 0) {   // on to TO's name
        const int g = frame_no - map_drop_mv_f_;
        move(std::min(1.0f, g / 8.0f));
        if (g >= 8) map_drop_mv_f_ = -1;
        map_drop_ok_ = 0;
        return;
    }
    const double now = ImGui::GetTime();
    if (map_drop_hold_t_ < 0) map_drop_hold_t_ = now;
    const int t = map_drop_name_;
    auto stem = [&](int i) { return i >= 0 && i < (int)map_rooms_.size() ? map_rooms_[i].stem : std::string("no room"); };
    const bool fresh = map_hov_frame_ == frame_no;   // the frame just drawn found it, the mouse where it was put
    if (fresh && t >= 0 && map_hov_ == t) {
        if (map_drop_ok_++ == 0) map_drop_ok_t_ = now;
    } else if (fresh)
        map_drop_ok_ = 0;
    auto let_go = [&](const std::string& why) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        map_drop_up_ = frame_no;
        door_probe_log_.push_back(why);
    };
    if (map_drop_ok_ >= 2 && now - map_drop_ok_t_ >= 0.4) {
        let_go(strfmt("map: let go on %s - the room under the mouse %.2f s running (held %.2f s)", stem(t).c_str(), now - map_drop_ok_t_, now - map_drop_hold_t_));
        return;
    }
    if (fresh && map_drop_ok_ == 0 && map_names_frame_ == frame_no && map_drop_moves_ < 4)
        for (const MapName& nm : map_names_)
            if (nm.room == t) {
                const float x = (nm.r[0] + nm.r[2]) * 0.5f, y = (nm.r[1] + nm.r[3]) * 0.5f;
                if (fabsf(x - map_drop_pts_[2]) < 0.5f && fabsf(y - map_drop_pts_[3]) < 0.5f) break;   // on it already
                door_probe_log_.push_back(strfmt("map: under the mouse %s, the name of %s drawn (held %.2f s): on to it", stem(map_hov_).c_str(), stem(t).c_str(),
                                                 now - map_drop_hold_t_));
                map_drop_pts_[0] = map_drop_pts_[2];
                map_drop_pts_[1] = map_drop_pts_[3];
                map_drop_pts_[2] = x;
                map_drop_pts_[3] = y;
                map_drop_mv_f_ = frame_no;
                map_drop_moves_++;
                return;
            }
    if (now - map_drop_hold_t_ >= 2.5)
        let_go(strfmt("FAIL map: %s not under the mouse within 2.5 s (under it: %s), let go there", stem(t).c_str(), stem(map_hov_).c_str()));
}

// 02.11.2026 (4.2 batch1 F14): the key items the other doors lock with (lock 9..0x6F, the Lock list's keys), how many doors
// each - every room as the room map read it, a room in memory as it is now; the door `key` of room f itself not counted
std::map<int, int> App::door_keys_used(const DiscFile* f, const std::string& key) {
    std::map<int, int> used;
    for (const DiscFile& rf : disc_.files) {
        if (rf.cat != "rooms" || room_id(rf.stem) < 0) continue;
        for (const MapDoor& d : map_room_doors(rf))
            if (d.lock >= 9 && d.lock < 0x70 && !(&rf == f && d.key == key)) used[d.lock]++;
    }
    return used;
}

// the room map's scan: its result taken once it is there (the map's page, the Lock list)
void App::map_take() {
    if (!map_ready_.load()) return;
    std::lock_guard<std::mutex> lk(map_mu_);
    map_doors_.swap(map_job_doors_);
    map_job_doors_.clear();
    map_geo_.swap(map_job_geo_);   // 09.11.2026 (S27): the map put again by the new scan
    map_job_geo_.clear();
    map_cal_.swap(map_job_cal_);   // 09.11.2026 (S27b): the game's map
    map_job_cal_.clear();
    map_plates_.swap(map_job_plates_);
    map_job_plates_.clear();
    map_game_why_ = map_job_game_why_;
    map_layout_gen_ = -1;
    map_ready_ = false;
    map_have_ = true;
}

// --door-lock: the first door line of the --select room shown (Script), the scan of every room done, a click of ImGui's input on
// its Lock list, the rows written as drawn (<shot>.doorlock.txt); the list stays open for the shot
void App::door_lock_feed() {
    if (door_lock_probe_ != 3) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - door_lock_at_;
    const float x = (door_lock_rect_[0] + door_lock_rect_[2]) * 0.5f, y = (door_lock_rect_[1] + door_lock_rect_[3]) * 0.5f;
    if (f >= 1 && f <= 6) io.AddMousePosEvent(x, y);
    if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
}

void App::door_lock_tick() {
    if (door_lock_probe_ <= 0 || door_lock_probe_ >= 100) return;
    static std::string log, key;
    auto finish = [&]() {
        write_text(u8path(shot_path + ".doorlock.txt"), log);
        door_lock_probe_ = 100;
    };
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (door_lock_probe_ == 1) {   // the door line shown, the scan started
        if (frame_no < 60 || !L || !L->c.is_room) return;
        ensure_edit(*L);
        if (scenario_sync(*L))
            for (const ScriptAtom& a : L->ed.scn_atoms)
                if (key.empty() && door_line(a)) key = scn_key(a);
        if (key.empty()) { log = "no door line\n"; finish(); return; }
        scn_show_line(*L, key);
        if (!map_have_ && !map_busy_.load() && !map_ready_.load()) map_scan_start();
        door_lock_probe_ = 2;
        door_lock_at_ = frame_no;
        return;
    }
    if (door_lock_probe_ == 2) {   // the scan in, the list drawn closed: a click on it
        map_take();
        if (!map_have_ || door_lock_rect_frame_ < frame_no - 2) {
            if (frame_no - door_lock_at_ > 1200) { log = "the scan or the Lock list did not come\n"; finish(); }
            return;
        }
        int doors = 0;
        for (const auto& kv : map_doors_) doors += (int)kv.second.size();
        const std::map<int, int> used = door_keys_used(L ? L->c.file : nullptr, key);
        log = strfmt("%s door %s; the scan: %d rooms, %d doors; key items other doors use: %d\n", sel_.f->stem.c_str(), key.c_str(), (int)map_doors_.size(),
                     doors, (int)used.size());
        for (const auto& u : used) log += strfmt("  %s: %d doors\n", lock_label(u.first).c_str(), u.second);
        door_lock_probe_ = 3;
        door_lock_at_ = frame_no;
        return;
    }
    if (frame_no - door_lock_at_ < 12) return;   // the list open: its rows as drawn
    log += strfmt("the Lock list open: %s; its rows in order (%d):\n", door_lock_rows_.empty() ? "NO" : "yes", (int)door_lock_rows_.size());
    for (size_t i = 0; i < door_lock_rows_.size() && i < 24; i++) log += "  " + door_lock_rows_[i] + "\n";
    if (door_lock_rows_.size() > 24) log += strfmt("  ... %d more\n", (int)door_lock_rows_.size() - 24);
    finish();
}

// --door-probe <room>: the first door of the --select room leads to <room> (the map's way: door_set), its arrival is picked at
// a pixel of that room's floor (door_pick_view), Undo twice and Redo twice, the script saved (no build); <shot>.door.txt
void App::door_probe_tick() {
    if (door_probe_to_.empty() || door_probe_step_ >= 9) return;
    auto bytes_now = [&](Loaded& L) -> Bytes {
        if (scenario_sync(L))
            for (auto& a : L.ed.scn_atoms) if (door_line(a) && scn_key(a) == door_probe_key_) return a.b;
        return Bytes();
    };
    auto finish = [&]() {
        door_probe_step_ = 9;
        std::string rep;
        for (auto& l : door_probe_log_) rep += l + "\n";
        if (!shot_path.empty()) write_text(u8path(shot_path + ".door.txt"), rep);
    };
    if (door_probe_step_ == 0) {
        if (frame_no < 30 || !sel_.f) return;
        Loaded* L = load(sel_.f);
        const DiscFile* to = nullptr;
        for (auto& f : disc_.files) if (f.cat == "rooms" && f.stem == upper(door_probe_to_)) to = &f;
        if (!L || !L->c.is_room || !to) { door_probe_log_.push_back("no room"); finish(); return; }
        ensure_edit(*L);
        if (scenario_sync(*L))
            for (auto& a : L->ed.scn_atoms)
                if (door_line(a)) { door_probe_key_ = scn_key(a); door_probe_b_[0] = a.b; break; }
        if (door_probe_key_.empty()) { door_probe_log_.push_back("no door in " + sel_.f->stem); finish(); return; }
        door_probe_src_ = sel_.f;
        std::string why;
        const bool ok = door_set(sel_.f, door_probe_key_, room_id(to->stem), nullptr, why);
        door_probe_b_[1] = bytes_now(*L);
        door_probe_log_.push_back(strfmt("room %s, first door %s -> %s", sel_.f->stem.c_str(), door_probe_key_.c_str(), to->stem.c_str()));
        door_probe_log_.push_back("before:   " + bytes_hex(door_probe_b_[0]));
        door_probe_log_.push_back(std::string("retarget: ") + bytes_hex(door_probe_b_[1]) + (ok ? "" : "  FAILED " + why));
        door_probe_log_.push_back(strfmt("undo steps %d, step name: %s", (int)L->ed.undo.size(), L->ed.undo.empty() ? "" : L->ed.undo.back().what.c_str()));
        door_pick_begin(sel_.f, door_probe_key_, to, false);
        door_probe_step_ = door_pick_.on ? 2 : 8;
        door_probe_at_ = frame_no + 20;   // the other room's view built and fitted
        if (door_probe_step_ == 8) door_probe_log_.push_back("pick did not start");
        return;
    }
    if (door_probe_step_ == 8) { finish(); return; }
    if (door_probe_step_ != 3 || frame_no < door_probe_at_) return;
    Loaded* L = door_probe_src_ ? load(door_probe_src_) : nullptr;
    if (!L) { door_probe_log_.push_back("room gone"); finish(); return; }
    door_probe_b_[2] = bytes_now(*L);
    const Bytes& b0 = door_probe_b_[0];
    const Bytes& b2 = door_probe_b_[2];
    door_probe_log_.push_back("picked:   " + bytes_hex(b2));
    door_probe_log_.push_back(strfmt("shown after the pick: %s %s, line %s", sel_.f ? sel_.f->stem.c_str() : "-", sel_.k == K_SCRIPT ? "Script" : "other",
                                     L->ed.scn_sel.c_str()));
    int other = 0;
    for (size_t k = 0; k < b0.size() && k < b2.size(); k++) other += (k < 28 || k > 37) && b0[k] != b2[k];
    door_probe_log_.push_back(strfmt("to %s, arrival %d %d %d, facing %d; bytes changed outside 28-37: %d", room_code(le16(&b2[28])).c_str(), s16(&b2[30]),
                                     s16(&b2[32]), s16(&b2[34]), s16(&b2[36]), other));
    door_probe_log_.push_back(strfmt("undo steps %d, step name: %s", (int)L->ed.undo.size(), L->ed.undo.empty() ? "" : L->ed.undo.back().what.c_str()));
    hist_undo();
    const bool u1 = bytes_now(*L) == door_probe_b_[1];
    hist_undo();
    const bool u2 = bytes_now(*L) == b0;
    hist_redo();
    const bool r1 = bytes_now(*L) == door_probe_b_[1];
    hist_redo();
    const bool r2 = bytes_now(*L) == b2;
    door_probe_log_.push_back(strfmt("undo -> retarget %s, undo -> before %s, redo -> retarget %s, redo -> picked %s", u1 ? "OK" : "FAIL", u2 ? "OK" : "FAIL",
                                     r1 ? "OK" : "FAIL", r2 ? "OK" : "FAIL"));
    const bool saved = save_edit(*L, 3, false);
    door_probe_log_.push_back(std::string("saved script.txt: ") + (saved ? "yes" : "no " + L->ed.msg));
    finish();
}

// ---------------------------------------------------------------- --names-probe, --hover-test
// 02.11.2026 (4.2 rest, F16): what this part names where numbers stood, into <shot>.names.txt; the pieces' panel gets its first
// piece picked first (as a click on its row) so its line is drawn for the shot and read here
void App::names_probe_tick() {
    if (names_probe_ <= 0 || names_probe_ >= 3 || frame_no < 30) return;
    Loaded* L = sel_.f && sel_.f->cat == "rooms" ? load(sel_.f) : nullptr;
    if (L && !L->c.is_room) L = nullptr;
    if (names_probe_ == 1) {
        if (L && sel_.k == K_PIECES) {
            ensure_edit(*L);
            for (int i = 0; i < (int)L->ed.pieces.size(); i++)
                if (L->ed.pieces[i].value("placed", false) && L->ed.pieces[i].value("lead", i) == i) {
                    edit_file_ = L->c.file;
                    edit_items_ = 2;
                    pick_set({i}, i);
                    edit_scroll_ = true;
                    break;
                }
        }
        names_probe_ = 2;
        return;
    }
    if (!lib_.ready.load() || !fdict_ready_.load() || frame_no < 90) return;
    std::string rep;
    // rooms: the first room of each stage as the map's box shows it (code, the name under it) and as every label says it
    std::map<char, const DiscFile*> first;
    int nrooms = 0;
    for (auto& f : disc_.files)
        if (f.cat == "rooms" && room_id(f.stem) >= 0) {
            nrooms++;
            auto it = first.find(f.stem[2]);
            if (it == first.end() || f.name < it->second->name) first[f.stem[2]] = &f;
        }
    rep += strfmt("rooms on the map: %d; the first of each stage - box \"code / name\", label:\n", nrooms);
    for (auto& kv : first) rep += strfmt("  %s / %s   \"%s\"\n", kv.second->stem.c_str(), file_hint(*kv.second).c_str(), room_label(*kv.second).c_str());
    rep += strfmt("  a code no file has (0x1FF): \"%s\"; by a name (ST10A): \"%s\"\n", room_label(0x1FF).c_str(), room_label(std::string("ST10A")).c_str());
    rep += "Test in game, its tooltip: \"" + test_tip_ + "\"\n";
    // Add here: the kinds of another room, tagged as the menu tags them
    int nb = 0, nall = 0;
    for (const EnemyLook& l : enemy_looks()) {
        nall++;
        if (!l.full || !l.full->f || (L && l.full->f == L->c.file)) continue;
        if (++nb <= 6) rep += strfmt("Add here: %s   [%s]\n", l.name.c_str(), strfmt(T("from %s", "из %s"), room_label(*l.full->f).c_str()).c_str());
    }
    rep += strfmt("Add here: %d kinds, %d of them from another room\n", nall, nb);
    // the pieces' line (drawn by the panel this frame or before)
    rep += "pieces line: \"" + piece_line_ + "\"\npieces tooltip: \"" + piece_tip_ + "\"\n";
    // bank 11: every bit with a key item of the program's table - its name now, the first use it was named by before
    int nkeys = 0;
    for (int bit = 1; bit < 256; bit++) {
        const int id = key_item_of_bit(bit);
        if (id < 0) continue;
        nkeys++;
        auto it = fdict_.find(11000 + bit);
        const std::string was = it != fdict_.end() && !it->second.empty() ? flag_use_text(it->second[0], true) : std::string("(no use: was \"free\")");
        if (nkeys <= 40) rep += strfmt("11/%-3d  item %3d  \"%s\"   was \"%s\"\n", bit, id, flag_title(11000 + bit).c_str(), was.c_str());
    }
    rep += strfmt("bank 11: %d bits named by their item\n", nkeys);
    if (L) {
        ensure_edit(*L);
        if (scenario_sync(*L)) {
            // the item zones' models, by name (the address stays dim next to it in the field)
            for (auto& a : L->ed.scn_atoms) {
                if (a.kind != ScriptAtom::OP || a.b.size() < 44 || a.b[0] != 0x28 || a.b[2] != 4) continue;
                const ScnOp* o = scn_op(a);
                if (!o) continue;
                for (auto& f : o->fields)
                    if (!strcmp(f.name, "model")) {
                        const uint32_t v = (uint32_t)scn_get(a, f);
                        rep += strfmt("item zone %s (%s): model %08X -> \"%s\"\n", scn_key(a).c_str(), item_title(a.b[28]).c_str(), v,
                                      scn_ptr_name(L->c, a, f, v).c_str());
                    }
            }
            // the Script view in Russian: the subroutines of its list, a line's labels; the lines' own next to them (S117: the names in
            // English at any language)
            const std::map<int, std::string> en = sub_titles(*L, false);
            const int keep = g_lang;
            g_lang = LANG_RU;
            const std::map<int, std::string> ru = sub_titles(*L, true);
            int n = 0;
            for (auto& kv : ru) {
                auto e = en.find(kv.first);
                rep += strfmt("sub %d: \"%s\" (lines: \"%s\")\n", kv.first, kv.second.c_str(), e != en.end() ? e->second.c_str() : "");
                if (++n >= 10) break;
            }
            for (auto& a : L->ed.scn_atoms) {
                if (a.kind != ScriptAtom::OP || a.b.size() < 44 || a.b[0] != 0x28 || a.b[2] != 4) continue;
                if (const ScnOp* o = scn_op(a)) {
                    std::string ls;
                    for (auto& f : o->fields) ls += strfmt("%s%s = %s", ls.empty() ? "" : ", ", f.name, scn_label(f.name));
                    rep += "labels (item zone): " + ls + "\n";
                }
                break;
            }
            g_lang = keep;
        }
    }
    if (!shot_path.empty()) write_text(u8path(shot_path + ".names.txt"), rep);
    names_probe_ = 3;
}

void App::names_hover_feed() {
    if (!hover_test_ || frame_no < 40 || test_btn_[2] <= test_btn_[0]) return;
    ImGui::GetIO().AddMousePosEvent((test_btn_[0] + test_btn_[2]) / 2, (test_btn_[1] + test_btn_[3]) / 2);
}

// 08.11.2026 (S22a): --room-view-probe <dir> (checks; --select <room> --item room): the room opened as a click in Library opens it
// (the Room tab, Actors); the view's picks of another kind's things - a door's zone, an actor's mark, an item's mark, a zone (its eye
// on) - open their page with it picked (room_hit at the point the mark or the zone's middle projects to, room_pick as a click
// there); the view's top edge; a row of the Room tab (a placed piece) - its page, picked; a door's room opened as from the map (the
// Room tab with it). room_view_probe.txt and studio shots in <dir>
void App::rv_probe() {
    const fs::path dir = u8path(rv_probe_);
    const int n = ++rv_probe_n_;
    static const DiscFile* from = nullptr;
    static const DiscFile* other = nullptr;
    static std::string want_key;
    static int want_kind = -1, want_idx = -1;
    static const char* kn[7] = {"Actors", "Items", "Placed pieces", "Doors", "Zones", "Light moves (script)", "Effects and sounds"};
    auto name = [&](int k) { return k >= 0 && k < 7 ? kn[k] : "nothing"; };
    auto line = [&](const std::string& s) { rv_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "room_view_probe.txt").c_str(), "w")) {
            fputs(rv_log_.c_str(), t);
            fclose(t);
        }
        rv_probe_n_ = -1000;
    };
    auto page = [&]() {
        return sel_.k == K_ENEMIES ? 0 : sel_.k == K_ITEMS ? 1 : sel_.k == K_PIECES ? 2 : sel_.k == K_DOORS ? 3 : sel_.k == K_ZONES ? 4 : -1;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
        std::vector<int> d, z;
        dz_rows(*L0, true, d);
        dz_rows(*L0, false, z);
        auto live = [&](int what) {
            int k = 0;
            for (char c : room_live(*L0, what)) k += c ? 1 : 0;
            return k;
        };
        line(strfmt("room %s opened: the Room tab %s (its room %s), the page %s; the view shows actors %d, items %d, placed pieces %d, "
                    "doors %d, zones %d", room_label(*from).c_str(), room_tab_ ? "on" : "OFF", room_tab_f_ == from ? "this one, ok" : "BAD",
                    name(page()), live(0), live(1), live(2), (int)d.size(), (int)z.size()));
        snap_path = path_u8(dir / "1_room_view.png");
    }
    Loaded* L = n >= 40 && from ? load(from) : nullptr;
    if (!L) return;
    // a point of the view where room_hit from this page finds that thing: a mark (its post, then its foot) or a zone's middle
    auto point_of = [&](int kind, int active, float& sx, float& sy, RoomHit& rh) {
        const float w = (float)v3d_.view_w(), h = (float)v3d_.view_h();
        auto inside = [&](float x, float y) { return x > 8 && y > 8 && x < w - 8 && y < h - 8; };
        if (kind >= 3) {
            std::vector<int> rows;
            if (!dz_rows(*L, kind == 3, rows)) return false;
            for (int i : rows) {
                const ScriptAtom& a = L->ed.scn_atoms[i];
                const int q = scn_quad_at(a);
                float x = 0, z = 0;
                for (int k = 0; k < 4; k++) {
                    x += (int16_t)le16(&a.b[q + k * 4]) * 0.25f;
                    z += (int16_t)le16(&a.b[q + k * 4 + 2]) * 0.25f;
                }
                if (v3d_.project(x, scn_quad_y(a), z, sx, sy) && inside(sx, sy) && room_hit(*L, active, sx, sy, rh) && rh.kind == kind) return true;
            }
            return false;
        }
        const json& arr = kind == 1 ? L->ed.items : kind == 2 ? L->ed.pieces : L->ed.enemies;
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z;
            if (!room_row_live(*L, kind, i) || !placement_point(arr[i], kind == 1, x, y, z)) continue;
            for (float up : {kind == 1 ? 300.0f : 900.0f, 0.0f})
                if (v3d_.project(x, y - up, z, sx, sy) && inside(sx, sy) && room_hit(*L, active, sx, sy, rh) && rh.kind == kind && rh.idx == i)
                    return true;
        }
        return false;
    };
    auto click = [&](int kind, const char* what) {
        const int act = page();
        float sx = 0, sy = 0;
        RoomHit rh;
        want_kind = -1;
        if (!point_of(kind, act, sx, sy, rh)) {
            line(strfmt("a click on %s on the page %s: none the view shows (not checked)", what, name(act)));
            return;
        }
        want_kind = rh.kind;
        want_idx = rh.idx;
        want_key = rh.key;
        line(strfmt("a click on %s at (%.0f %.0f) on the page %s: %s %d %s (%s)", what, sx, sy, name(act), name(rh.kind), rh.idx, rh.key.c_str(),
                    room_title(*L, rh.kind, rh.idx).c_str()));
        room_pick(*L, act, rh);
    };
    auto check = [&](const char* shot) {
        if (want_kind < 0) return;
        const int pg = page();
        bool ok = pg == want_kind && sel_.f == from;
        std::string got, want;
        if (want_kind >= 3) {
            ok = ok && dz_room_ == from->stem && dz_key_ == want_key;
            got = dz_key_;
            want = want_key;
        } else {
            ok = ok && edit_file_ == from && edit_items_ == want_kind && edit_sel_ == want_idx && edit_group_.empty();
            got = std::to_string(edit_sel_);
            want = std::to_string(want_idx);
        }
        line(strfmt("  -> the page %s, picked %s (want %s %s): %s; the Room tab showed the row %s", name(pg), got.c_str(), name(want_kind),
                    want.c_str(), ok ? "ok" : "BAD", room_seen_.c_str()));
        if (shot) snap_path = path_u8(dir / shot);
    };
    if (n == 50) click(3, "a door's zone");
    if (n == 62) check("2_door.png");
    if (n == 70) click(0, "an actor's mark");
    if (n == 84) check("3_actor.png");
    if (n == 92) click(1, "an item's mark");
    if (n == 104) check(nullptr);
    if (n == 110) {   // the view's top edge: what is there
        const float w = (float)v3d_.view_w();
        for (float x : {4.0f, w / 2, w - 4}) {
            RoomHit rh;
            const bool got = room_hit(*L, page(), x, 4, rh);
            line(strfmt("the view's top at %.0f: %s %d %s", x, got ? name(rh.kind) : "nothing", rh.idx, rh.key.c_str()));
        }
    }
    if (n == 116) {   // a row of the Room tab: the first placed piece the view shows
        int first = -1;
        const std::vector<char> lv = room_live(*L, 2);
        for (int i = 0; i < (int)lv.size() && first < 0; i++)
            if (lv[i]) first = i;
        want_kind = first >= 0 ? 2 : -1;
        want_idx = first;
        if (first >= 0) {
            line(strfmt("the Room tab's row Placed pieces / %d (%s)", first, room_title(*L, 2, first).c_str()));
            room_row_click(*L, 2, first);
        } else line("no placed piece in the view");
    }
    if (n == 130) check("4_piece.png");
    if (n == 136) {
        room_layer_[4] = true;   // the zones' eye on (off at first)
        click(4, "a zone (its eye on)");
    }
    if (n == 150) check("5_zone.png");
    if (n == 156) {
        room_layer_[4] = false;
        std::vector<int> d;
        if (dz_rows(*L, true, d))
            for (int i : d)
                if (!other) {
                    const DiscFile* t = room_file(le16(&L->ed.scn_atoms[i].b[28]));
                    if (t && t != from) other = t;
                }
        if (other) {
            line("a door's room " + room_label(*other) + " opened as a click on it in Library or on the map");
            room_open(other);
        } else line("no door to another room of the disc");
    }
    if (n == 175 && other) {
        const bool ok = room_tab_ && room_tab_f_ == other && sel_.f == other && page() == 0;
        line(strfmt("  -> the Room tab %s, its room %s, the page %s: %s", room_tab_ ? "on" : "OFF",
                    room_tab_f_ ? room_label(*room_tab_f_).c_str() : "none", name(page()), ok ? "ok" : "BAD"));
        snap_path = path_u8(dir / "6_other_room.png");
    }
    if (n == 182) finish();
}

// 08.11.2026 (S22c): --layers-probe <dir> (checks; --select <room> --item room): the Room tab's Cameras, Collision and Footsteps
// (their rows; their eyes off at first); each eye on - a click in the view of the Actors page on a camera's eye or target, on a
// camera's zone, on a footsteps zone, on a floor, on a wall opens its page with it picked; the Room tab's row of an event shot
// opens Script with its line, the row of a wall its page with it; the eyes off again: layers_probe.txt and frames in <dir>
void App::lp_probe() {
    const fs::path dir = u8path(lp_probe_);
    const int n = ++lp_probe_n_;
    static const DiscFile* from = nullptr;
    static int want_kind = -1, want_idx = -1;
    static std::string want_key;
    static const char* kn[12] = {"Actors", "Items", "Placed pieces", "Doors", "Zones", "Light moves (script)", "Effects and sounds", "Cameras",
                                 "Collision", "Footsteps", "Camera collision", "Light sources"};
    auto name = [&](int k) { return k >= 0 && k < 12 ? kn[k] : "nothing"; };
    auto line = [&](const std::string& s) { lp_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "layers_probe.txt").c_str(), "w")) {
            fputs(lp_log_.c_str(), t);
            fclose(t);
        }
        lp_probe_n_ = -1000;
    };
    auto page = [&]() -> const char* {
        switch (sel_.k) {
        case K_ENEMIES: return "Actors";
        case K_SCRIPT: return "Script";
        case K_CAMS: return "Cameras";
        case K_COLL: return "Collision";
        case K_TRIGS: return "Footsteps";
        default: return "another";
        }
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
    }
    Loaded* L = n >= 40 && from ? load(from) : nullptr;
    if (!L) return;
    auto eyes = [&](bool c7, bool c8, bool c9) {   // as the Room tab's eyes (the Actors page draws its marks again)
        room_layer_[7] = c7;
        room_layer_[8] = c8;
        room_layer_[9] = c9;
        if (sel_.k == K_ENEMIES) placement_lines(*L, 0);
    };
    auto back = [&]() {   // the Actors page again (the same room: the view stays)
        if (sel_.k == K_ENEMIES) return;
        keep_view_next_ = true;
        select(Sel{from, K_ENEMIES, -1, -1});
    };
    // a click at g in the view of the Actors page where room_hit finds that thing (inside the view; bare: no mark of any kind there)
    auto try_at = [&](const float g[3], int kind, int idx, const char* what, bool bare) {
        const float w = (float)v3d_.view_w(), h = (float)v3d_.view_h();
        float sx, sy;
        if (!v3d_.project(g[0], g[1], g[2], sx, sy) || sx < 8 || sy < 8 || sx > w - 8 || sy > h - 8) return false;
        int mk = -1, mi = -1;
        if (bare && room_mark_at(*L, 0, sx, sy, mk, mi)) return false;
        RoomHit rh;
        if (!room_hit(*L, 0, sx, sy, rh) || rh.kind != kind || (idx >= 0 && rh.idx != idx)) return false;
        want_kind = rh.kind;
        want_idx = rh.idx;
        want_key = rh.key;
        line(strfmt("a click on %s at (%.0f %.0f) on the page %s: %s %d %s (%s)", what, sx, sy, page(), name(rh.kind), rh.idx,
                    rh.key.c_str(), room_title(*L, rh.kind, rh.idx).c_str()));
        room_pick(*L, 0, rh);
        return true;
    };
    auto none = [&](const char* what) {
        want_kind = -1;
        line(strfmt("a click on %s on the page %s: none the view shows (not checked)", what, page()));
    };
    auto check = [&](const char* shot) {
        if (want_kind < 0) return;
        bool ok = sel_.f == from;
        std::string got;
        if (!want_key.empty()) {   // an event shot: Script with its line
            ok = ok && sel_.k == K_SCRIPT && L->ed.scn_sel == want_key;
            got = L->ed.scn_sel;
        } else if (want_kind == 7) {
            ok = ok && (sel_.k == K_CAMS || sel_.k == K_DISPLAY) && cams_sel_ == want_idx;   // (S99) Edit Mesh's Cameras
            got = std::to_string(cams_sel_);
        } else {
            ok = ok && sel_.k == (want_kind == 8 ? K_COLL : K_TRIGS) && layer_sel(*L, want_kind, want_idx);
            got = strfmt("%d %d %d", coll_pick_[0], coll_pick_[1], coll_pick_[2]);
        }
        line(strfmt("  -> the page %s, picked %s (want %s %d %s): %s; the Room tab showed the row %s", page(), got.c_str(),
                    name(want_kind), want_idx, want_key.c_str(), ok ? "ok" : "BAD", room_seen_.c_str()));
        if (shot) snap_path = path_u8(dir / shot);
        want_kind = -1;
    };
    if (n == 40) {
        for (int k = 7; k <= 9; k++) {
            std::vector<DzRow> rows;
            const bool ok = layer_rows(*L, k, rows);
            int shots = 0, off = 0;
            std::string t;
            for (size_t r = 0; r < rows.size(); r++) {
                shots += rows[r].key.empty() ? 0 : 1;
                off += rows[r].dim ? 1 : 0;
                if (r < 4) t += (r ? "; " : "") + rows[r].title;
            }
            line(strfmt("the Room tab's %s: %s, rows %d (event shots %d, off %d): %s%s; its eye %s", name(k), ok ? "read" : "NOT READ",
                        (int)rows.size(), shots, off, t.c_str(), rows.size() > 4 ? "; ..." : "", room_layer_[k] ? "ON (want off)" : "off, ok"));
        }
        line(strfmt("room %s, the page %s", from->stem.c_str(), page()));
        snap_path = path_u8(dir / "1_rows.png");
    }
    if (n == 44) eyes(true, false, false);
    if (n == 48) snap_path = path_u8(dir / "2_cameras_on.png");
    if (n == 52) {   // a camera's eye or target
        std::vector<float> pts;
        cams_mark_pts(*L, pts);
        bool done = false;
        for (size_t p = 0; p + 3 < pts.size() && !done; p += 4)
            if ((int)pts[p] < kRoomShot) done = try_at(&pts[p + 1], 7, (int)pts[p], "a camera's eye or target", false);
        if (!done) none("a camera's eye or target");
    }
    if (n == 64) check("3_camera_picked.png");
    if (n == 66) back();
    if (n == 76) {   // a camera's zone: the middle of one of its zones, no mark there
        bool done = false;
        for (int r = 0; r < (int)(L->ed.cams.size() / 68) && !done; r++) {
            float g[3];
            if (cams_mid(*L, r, g)) done = try_at(g, 7, -1, "a camera's zone", true);
        }
        if (!done) none("a camera's zone");
    }
    if (n == 88) check("4_camera_zone_picked.png");
    if (n == 90) back();
    if (n == 94) eyes(false, false, true);
    if (n == 100) {   // a footsteps zone
        bool done = false;
        for (int i = 0; i < (int)(L->ed.steps.size() / 20) && !done; i++) {
            float g[3];
            if (coll_mid(*L, true, i, g)) done = try_at(g, 9, i, "a footsteps zone", true);
        }
        if (!done) none("a footsteps zone");
    }
    if (n == 112) check("5_footsteps_picked.png");
    if (n == 114) back();
    if (n == 118) eyes(false, true, false);
    if (n == 124 || n == 148) {   // a floor, then a wall (not one off)
        const bool wall = n == 148;
        std::vector<DzRow> rows;
        layer_rows(*L, 8, rows);
        bool done = false;
        for (const DzRow& w : rows) {
            if (done || (w.atom >= (1 << 20)) != wall || w.dim) continue;
            float g[3];
            if (coll_mid(*L, false, w.atom, g)) done = try_at(g, 8, w.atom, wall ? "a wall" : "a floor", true);
        }
        if (!done) none(wall ? "a wall" : "a floor");
    }
    if (n == 136) check("6_floor_picked.png");
    if (n == 138) back();
    if (n == 160) check("7_wall_picked.png");
    if (n == 162) back();
    if (n == 172) {   // the Room tab's row of an event shot: Script with its line
        std::vector<DzRow> rows;
        layer_rows(*L, 7, rows);
        want_kind = -1;
        for (const DzRow& w : rows)
            if (want_kind < 0 && !w.key.empty()) {
                want_kind = 7;
                want_idx = w.atom;
                want_key = w.key;
                line(strfmt("the Room tab's row Cameras / %s (%s)", w.key.c_str(), w.title.c_str()));
                room_open_kind_ = 7;   // its group open (a click on its row finds it so)
                room_pick_line(*L, w.key);
            }
        if (want_kind < 0) line("no event shot in the room (not checked)");
    }
    if (n == 186) check("8_shot_in_script.png");
    if (n == 188) back();
    if (n == 192) {   // the Room tab's row of a wall: its page with it
        std::vector<DzRow> rows;
        layer_rows(*L, 8, rows);
        want_kind = -1;
        for (const DzRow& w : rows)
            if (want_kind < 0 && w.atom >= (1 << 20)) {
                want_kind = 8;
                want_idx = w.atom;
                want_key.clear();
                line(strfmt("the Room tab's row Collision / %s", w.title.c_str()));
                layer_pick(*L, 8, w.atom);
            }
        if (want_kind < 0) line("no wall in the room (not checked)");
    }
    if (n == 204) check("9_wall_row.png");
    if (n == 206) {
        back();
        eyes(false, false, false);
    }
    if (n == 216) {
        line(strfmt("the eyes off again: %s; the page %s", !room_layer_[7] && !room_layer_[8] && !room_layer_[9] ? "ok" : "BAD", page()));
        snap_path = path_u8(dir / "10_eyes_off.png");
    }
    if (n == 222) finish();
}

// 08.11.2026 (S22d): --room-add-probe <dir> (checks; --select <room> --item room): the "+" of a kind and a group's right click
// (frames); one of each kind added from another page as its menu asks it (room_add_ask) - an item and an enemy by the "+" (they
// follow the mouse: put as a click puts them), a door line of Script, a floor, a wall from its own page, a footstep zone, a paste of
// an enemy's copy from the Doors page: its page up, one more, picked, one step of Undo (its name), Undo - as it was; the enemies to
// the room's limit - the reason the "+" gives then; Show only this and again: room_add_probe.txt and frames in <dir>
void App::ra_probe() {
    const fs::path dir = u8path(ra_probe_);
    const int n = ++ra_probe_n_;
    static const DiscFile* from = nullptr;
    struct Count { int enemies, items, floors, walls, zones, atoms, undo; };
    static Count c0;
    static int t0 = 0;
    static Kind want = K_NONE;
    static int want_d = 0;   // which count goes up: 0 enemies, 1 items, 2 floors, 3 walls, 4 zones, 5 atoms
    static std::string into_was;
    static bool layer_was[12];
    auto line = [&](const std::string& s) { ra_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "room_add_probe.txt").c_str(), "w")) {
            fputs(ra_log_.c_str(), t);
            fclose(t);
        }
        ra_probe_n_ = -1000;
    };
    auto page = [&]() -> const char* {
        switch (sel_.k) {
        case K_ENEMIES: return "Actors";
        case K_ITEMS: return "Items";
        case K_SCRIPT: return "Script";
        case K_COLL: return "Collision";
        case K_TRIGS: return "Footsteps";
        case K_DOORS: return "Doors";
        default: return "another";
        }
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
    }
    Loaded* L = n >= 40 && from ? load(from) : nullptr;
    if (!L) return;
    RoomEdit& E = L->ed;
    auto count = [&]() {
        Count c{};
        for (const json& e : E.enemies) c.enemies += e.value("removed", false) ? 0 : 1;
        for (const json& e : E.items) c.items += e.value("removed", false) ? 0 : 1;
        Collision cc;
        if (E.coll.size() >= 272 && parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), cc)) {
            for (const auto& r : cc.floors) c.floors += (int)r.size();
            for (const auto& r : cc.walls) c.walls += (int)r.size();
        }
        c.zones = (int)(E.steps.size() / 20);
        c.atoms = (int)E.scn_atoms.size();
        c.undo = (int)E.undo.size();
        return c;
    };
    auto of = [](const Count& c, int d) { return d == 0 ? c.enemies : d == 1 ? c.items : d == 2 ? c.floors : d == 3 ? c.walls : d == 4 ? c.zones : c.atoms; };
    static const char* dn[6] = {"enemies", "items", "floors", "walls", "footstep zones", "script atoms"};
    auto shut = [&]() { ImGui::ClosePopupsExceptModals(); };
    auto go = [&](Kind k) {   // a page of the room (the view stays)
        if (sel_.f == from && sel_.k == k) return;
        keep_view_next_ = true;
        select(Sel{from, k, -1, -1});
    };
    // a request as a menu makes it, at the floor the view's middle looks at (the "+"); plus - an enemy or an item follows the mouse
    auto ask = [&](RoomAdd a, bool plus, Kind k, int d, const std::string& what) {
        const std::string was_page = page();
        c0 = count();
        want = k;
        want_d = d;
        t0 = n;
        into_was = strfmt("%d", scn_into_);
        a.mid = true;
        ra_plus_ = plus;
        room_add_ask(*L, a);
        ra_plus_ = false;
        line(strfmt("%s from the page %s (%s)", what.c_str(), was_page.c_str(), plus ? "the \"+\"" : "a menu"));
    };
    // its page up, one more, picked; the follow put as a click puts it
    auto check_add = [&]() {
        const Count c = count();
        std::string pick = "?";
        if (want == K_ENEMIES || want == K_ITEMS) {
            const json& arr = want == K_ITEMS ? E.items : E.enemies;
            pick = edit_sel_ == (int)arr.size() - 1 ? std::string("the new one, ok") : strfmt("%d (BAD)", edit_sel_);
            if (copy_follow_ >= 0) {
                pick += copy_follow_ == edit_sel_ ? "; it follows the mouse, ok" : "; follows ANOTHER (BAD)";
                copy_follow_ = -1;   // put here, as a click puts it
            } else pick += "; no follow";
        } else if (want == K_COLL || want == K_TRIGS) {
            pick = strfmt("%d %d %d", coll_pick_[0], coll_pick_[1], coll_pick_[2]);
            const int pk0 = want == K_TRIGS ? 2 : want_d == 3 ? 1 : 0;
            pick += coll_pick_[0] == pk0 ? " (its kind, ok)" : " (BAD)";
        } else if (want == K_SCRIPT) {
            pick = E.scn_sel.empty() ? std::string("none") : E.scn_sel;
            pick += strfmt("; Add to %d (was %s): %s", scn_into_, into_was.c_str(),
                           into_was == strfmt("%d", scn_into_) && scn_into_back_ < 0 ? "as it was, ok" : "BAD");
        }
        const int was = of(c0, want_d), now = of(c, want_d);
        const bool ok = sel_.f == from && sel_.k == want && now == was + 1;
        line(strfmt("  -> the page %s, %s %d -> %d, picked %s: %s (frames %d)", page(), dn[want_d], was, now, pick.c_str(), ok ? "ok" : "BAD", n - t0));
    };
    auto check_step = [&](const std::string& shot) {
        const Count c = count();
        const std::string what = E.undo.empty() ? std::string("none") : E.undo.back().what;
        line(strfmt("  -> Undo steps %d -> %d, the top \"%s\": %s", c0.undo, c.undo, what.c_str(), c.undo == c0.undo + 1 ? "one step, ok" : "BAD"));
        snap_path = path_u8(dir / shot);
        hist_undo();
    };
    auto check_undo = [&]() {
        const Count c = count();
        const int was = of(c0, want_d), now = of(c, want_d);
        line(strfmt("  -> after Undo: the page %s, %s %d (was %d), Undo steps %d: %s", page(), dn[want_d], now, was, c.undo,
                    now == was && c.undo == c0.undo ? "as it was, ok" : "BAD"));
    };
    if (n == 40) {
        const Count c = count();
        line(strfmt("room %s, the page %s: enemies %d, items %d, floors %d, walls %d, footstep zones %d, script atoms %d, Undo steps %d",
                    from->stem.c_str(), page(), c.enemies, c.items, c.floors, c.walls, c.zones, c.atoms, c.undo));
        for (int k = 0; k < 12; k++) layer_was[k] = room_layer_[k];
        room_tab_ = true;   // the Room tab shown (its "+" and right click below)
        room_tab_f_ = from;
    }
    if (n == 46) ra_open_ = 0;   // the "+" of Actors
    if (n == 54) {
        line("the \"+\" of Actors open (frame 1)");
        snap_path = path_u8(dir / "1_plus_actors.png");
    }
    if (n == 58) {
        shut();
        ra_open_ = 107;   // the right click on Cameras (a kind with Add, Show only this, Export)
    }
    if (n == 66) {
        line("the right click on Cameras open (frame 2)");
        snap_path = path_u8(dir / "2_group_menu.png");
    }
    if (n == 70) shut();
    // the cases, 50 frames each: the request, its check +14, its step +30 (then Undo), as it was +44
    const int base = 80, span = 50;
    const int ci = n >= base ? (n - base) / span : -1, cn = n >= base ? (n - base) % span : -1;
    if (ci >= 0 && ci < 7) {
        if (cn == 0) {
            RoomAdd a;
            if (ci == 0) {   // an item by the "+" from Actors
                int id = -1;
                for (int i = 1; i < 0x70 && id < 0; i++)
                    if (!item_name(i).empty()) id = i;
                a.k = K_ITEMS;
                a.what = 1;
                a.id = id;
                ask(a, true, K_ITEMS, 1, "the \"+\" of Items: " + item_title(id));
            } else if (ci == 6) {   // an enemy by the "+" from Doors (last: the kinds of enemies are read by then)
                const std::vector<EnemyLook> looks = enemy_looks();
                if (looks.empty()) line("no kinds of enemies read (not checked)");
                else {
                    a.k = K_ENEMIES;
                    a.what = 0;
                    a.look = looks[0];
                    ask(a, true, K_ENEMIES, 0, "the \"+\" of Actors: " + looks[0].name);
                }
            } else if (ci == 1) {   // a door line of Script from Items
                const ScnOp* door = nullptr;
                for (int cat = SC_FLOW; cat < SC_COUNT && !door; cat++)
                    for (const ScnOp* o : scn_ops_of((ScnCat)cat))
                        if (!door && cat != SC_COND && door_line(scn_new_atom(*o))) door = o;
                if (!door) line("no door line among the Script's commands (not checked)");
                else {
                    a.k = K_SCRIPT;
                    a.what = 3;
                    a.op = door;
                    ask(a, false, K_SCRIPT, 5, std::string("Script line: ") + door->name);
                }
            } else if (ci == 2) {   // a floor from Script
                a.k = K_COLL;
                a.what = 8;
                a.id = 0;
                ask(a, false, K_COLL, 2, "Collision > Floor");
            } else if (ci == 3) {   // a wall from its own page (the "+" of Collision)
                a.k = K_COLL;
                a.what = 8;
                a.id = 1;
                ask(a, true, K_COLL, 3, "the \"+\" of Collision: Wall");
            } else if (ci == 4) {   // a footstep zone from Collision
                a.k = K_TRIGS;
                a.what = 9;
                a.id = 2;
                ask(a, false, K_TRIGS, 4, "Footstep zone");
            } else if (ci == 5) {   // the copy of an enemy (Ctrl+C on Actors), pasted from the Doors page
                const json& cj = clip_get();
                if (cj.value("what", std::string()) != "enemy") line("no copy of an enemy (not checked)");
                else {
                    a.k = K_ENEMIES;
                    a.act = 'P';
                    ask(a, false, K_ENEMIES, 0, "Paste here: " + cj.value("title", std::string("?")));
                }
            }
        }
        if (cn == 14 && want != K_NONE) check_add();
        if (cn == 30 && want != K_NONE) check_step(strfmt("%d_add_%d.png", 3 + ci, ci));
        if (cn == 44 && want != K_NONE) {
            check_undo();
            want = K_NONE;
        }
        if ((ci == 4 || ci == 5) && cn == 46) go(K_ENEMIES);   // before the paste: an enemy copied on Actors, then the Doors page
        if (ci == 4 && cn == 47 && !E.enemies.empty()) {
            pick_set({0}, 0);
            act_ask('C');
        }
        if ((ci == 4 || ci == 5) && cn == 49) {
            const json& cj = clip_get();
            if (ci == 4)
                line(strfmt("Ctrl+C on Actors: the copy \"%s\" (%s)", cj.value("title", std::string("?")).c_str(), cj.value("what", std::string("?")).c_str()));
            go(K_DOORS);
        }
    }
    const int lim = base + 7 * span;   // the enemies to the room's limit
    if (n == lim) {
        go(K_ENEMIES);
        c0 = count();
    }
    if (n == lim + 6) {
        const std::vector<EnemyLook> looks = enemy_looks();
        // 14.12.2026 (S133): added dinosaurs over the 10 slots wait in the creature queue - the slots' limit is a person's
        size_t lk = 0;
        for (size_t q = 0; q < looks.size(); q++)
            if (looks[q].kind == 1) { lk = q; break; }
        int added = 0;
        std::string why = add_why(*L, 0);
        while (why.empty() && added < 16 && !looks.empty()) {
            if (add_any_enemy(*L, looks[lk], 0, 0, 0) < 0) break;
            added++;
            why = add_why(*L, 0);
        }
        line(strfmt("enemies added to the limit: %d (%d -> %d); then the \"+\" says: %s", added, c0.enemies, count().enemies,
                    why.empty() ? "NOTHING (BAD: no limit met in 16)" : why.c_str()));
        ra_open_ = 0;
    }
    if (n == lim + 14) snap_path = path_u8(dir / "10_plus_full.png");
    if (n == lim + 18) shut();
    if (n == lim + 34) {
        const Count c = count();
        line(strfmt("  -> Undo steps %d -> %d, the top \"%s\"", c0.undo, c.undo, E.undo.empty() ? "none" : E.undo.back().what.c_str()));
        hist_undo();
    }
    if (n == lim + 48) {
        const Count c = count();
        line(strfmt("  -> after Undo: enemies %d (was %d): %s", c.enemies, c0.enemies, c.enemies == c0.enemies ? "as it was, ok" : "BAD"));
        room_solo(8);   // Show only this: Collision
    }
    if (n == lim + 54) {
        std::string t;
        for (int k = 0; k < 12; k++) t += room_layer_[k] ? "1" : "0";
        line(strfmt("Show only this (Collision): the eyes %s: %s", t.c_str(), t == "000000001000" ? "ok" : "BAD"));
        snap_path = path_u8(dir / "11_only_collision.png");
    }
    if (n == lim + 60) room_solo(8);
    if (n == lim + 66) {
        bool same = true;
        for (int k = 0; k < 12; k++) same = same && room_layer_[k] == layer_was[k];
        line(strfmt("again: the eyes as they were: %s", same ? "ok" : "BAD"));
        snap_path = path_u8(dir / "12_eyes_back.png");
    }
    if (n == lim + 72) finish();
}

// 08.11.2026 (S22e): --polish-probe <dir> (checks; with --select <room> --item room): the Script drawer's door line under the mouse
// lights its zone in the views of Actors and Doors; the Room tab's rows of a door and a light (fed as the drawer's rows feed them)
// light their marks in the Script view; a click again on the same spot picks the next thing there, each in turn, the toast says
// which; a drag with Ctrl held is off the step, without it on the step; the titles made again in a drag of a light, their cold
// build (ms); the Room tab's Texts - All texts with this room's texts only, then every text; an enemy picked with the drawer open
// and a door on Doors (the overlaps at this window's size) - polish_probe.txt and frames
void App::pl_probe() {
    const fs::path dir = u8path(pl_probe_);
    const int n = ++pl_probe_n_;
    static const DiscFile* from = nullptr;
    static int ok_n = 0, bad_n = 0, fk = 3, lk = 5, clicks = 0, enemy = -1, light = -1, door = -1, b0 = 0, b1 = 0, snap_was = 10, tx_at = -1,
               tx_all = 0, s8 = -1;
    static float spot[2] = {-1, -1}, pos0[3] = {0, 0, 0}, foot[2] = {0, 0};
    static bool drag_ok = false;
    auto line = [&](const std::string& s) { pl_log_ += s + "\n"; };
    auto verdict = [&](bool g) {
        (g ? ok_n : bad_n)++;
        return g ? "ok" : "WRONG";
    };
    auto finish = [&]() {
        line(strfmt("checks: %d ok, %d wrong", ok_n, bad_n));
        if (FILE* t = fopen(path_u8(dir / "polish_probe.txt").c_str(), "w")) {
            fputs(pl_log_.c_str(), t);
            fclose(t);
        }
        pl_probe_n_ = -1000;
    };
    auto page = [&]() -> const char* {
        switch (sel_.k) {
        case K_ENEMIES: return "Actors";
        case K_ITEMS: return "Items";
        case K_PIECES: return "Placed pieces";
        case K_SCRIPT: return "Script";
        case K_DOORS: return "Doors";
        case K_ZONES: return "Zones";
        case K_CAMS: return "Cameras";
        case K_COLL: return "Collision";
        case K_TRIGS: return "Footsteps";
        default: return "another";
        }
    };
    auto go = [&](Kind k) {   // a page of the room (the view stays)
        if (sel_.f == from && sel_.k == k) return;
        keep_view_next_ = true;
        select(Sel{from, k, -1, -1});
    };
    ImGuiIO& io = ImGui::GetIO();
    auto mouse_at = [&](float x, float y) { io.AddMousePosEvent(view_img_[0] + x, view_img_[1] + y); };   // a point of the view
    auto mouse_off = [&]() { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
        line(strfmt("room %s, the window %.0f x %.0f", from->stem.c_str(), io.DisplaySize.x, io.DisplaySize.y));
        go(K_ENEMIES);
        scn_drawer_on_ = true;
        pl_row_want_ = fk = 3;
        pl_row_atom_ = -1;
        pl_row_xy_[0] = pl_row_xy_[1] = -1;
    }
    Loaded* L = n >= 40 && from ? load(from) : nullptr;
    if (!L) return;
    RoomEdit& E = L->ed;
    auto title = [&](const RoomHit& h) {
        const std::string t = room_title(*L, h.kind, h.idx);
        return t.empty() ? h.key : t;
    };
    // ---- 1. the drawer's door line under the mouse: its zone yellow in the view of Actors (room_hov_*), then of Doors (dz_hov_)
    if (n == 56 && pl_row_xy_[0] < 0) {
        line("no door line in the drawer: a zone line instead");
        pl_row_want_ = fk = 4;
        pl_row_atom_ = -1;
    }
    if (n >= 60 && n <= 68 && pl_row_xy_[0] >= 0) io.AddMousePosEvent(pl_row_xy_[0], pl_row_xy_[1]);
    if (n == 68) {
        const bool good = pl_row_xy_[0] >= 0 && pl_row_atom_ >= 0 && sel_.k == K_ENEMIES && room_hov_k_ == fk && room_hov_i_ == pl_row_atom_;
        line(strfmt("the drawer's %s line under the mouse on %s: the view's thing lit %d/%d (want %d/%d) \"%s\": %s", fk == 3 ? "door" : "zone",
                    page(), room_hov_k_, room_hov_i_, fk, pl_row_atom_, room_hov_t_.c_str(), verdict(good)));
        snap_path = path_u8(dir / "1_drawer_line_on_actors.png");
    }
    if (n == 72) {
        go(fk == 3 ? K_DOORS : K_ZONES);
        pl_row_xy_[0] = pl_row_xy_[1] = -1;
        pl_row_want_ = fk;
        pl_row_atom_ = -1;
    }
    if (n >= 96 && n <= 104 && pl_row_xy_[0] >= 0) io.AddMousePosEvent(pl_row_xy_[0], pl_row_xy_[1]);
    if (n == 104) {
        const std::string want = pl_row_atom_ >= 0 && pl_row_atom_ < (int)E.scn_atoms.size() ? scn_key(E.scn_atoms[pl_row_atom_]) : std::string();
        const bool good = pl_row_xy_[0] >= 0 && !want.empty() && dz_hov_ == want;
        line(strfmt("the same on %s: the line lit %s (want %s): %s", page(), dz_hov_.c_str(), want.c_str(), verdict(good)));
        snap_path = path_u8(dir / "2_drawer_line_on_doors.png");
    }
    // ---- 2. the Room tab's rows of a door and a light (fed as the drawer's rows feed them) light their marks in the Script view
    if (n == 110) {
        pl_row_want_ = -1;
        scn_drawer_on_ = false;
        mouse_off();
        go(K_SCRIPT);
        std::vector<int> rows;
        door = dz_rows(*L, true, rows) && !rows.empty() ? rows[0] : -1;
        auto lone = [&](const std::vector<int>& rs) {   // a line whose point is away from the others' (a drag takes it, not them)
            for (int a : rs) {
                float x, y, z, x2, y2, z2;
                if (!sl_point(E.scn_atoms[a], x, y, z)) continue;
                bool alone = true;
                for (int b : rs)
                    if (b != a && sl_point(E.scn_atoms[b], x2, y2, z2) && fabsf(x2 - x) + fabsf(y2 - y) + fabsf(z2 - z) < 300) alone = false;
                if (alone) return a;
            }
            return rs.empty() ? -1 : rs[0];
        };
        lk = 5;
        light = sl_rows(*L, 5, rows) && !rows.empty() ? lone(rows) : -1;
        if (light < 0 && sl_rows(*L, 6, rows) && !rows.empty()) {   // no lights: an effect or a sound
            lk = 6;
            light = lone(rows);
        }
        line(strfmt("the Room tab is of %s: %s", room_tab_f_ ? room_tab_f_->stem.c_str() : "none", verdict(room_tab_f_ == from)));
    }
    auto feed = [&](int k, int atom) {   // the row under the mouse, as the drawer's row says it
        rd_hov_k_ = k;
        rd_hov_i_ = atom;
        rd_hov_key_ = k <= 4 ? scn_key(E.scn_atoms[atom]) : std::string();
    };
    if (n >= 130 && n <= 137 && door >= 0) feed(3, door);
    if (n == 137) {
        const std::string want = door >= 0 ? scn_key(E.scn_atoms[door]) : std::string();
        line(strfmt("the row of a door on %s: the view lights %s (want %s): %s", page(), scn_hov_key_.c_str(), want.c_str(),
                    verdict(door >= 0 && scn_hov_key_ == want)));
        snap_path = path_u8(dir / "3_script_door_row.png");
    }
    if (n >= 142 && n <= 149 && light >= 0) feed(lk, light);
    if (n == 149) {
        const std::string want = light >= 0 ? scn_key(E.scn_atoms[light]) : std::string();
        line(strfmt("the row of %s on %s: the view lights %s (want %s): %s", lk == 5 ? "a light" : "an effect or a sound", page(),
                    scn_hov_key_.c_str(), want.c_str(), verdict(light >= 0 && scn_hov_key_ == want)));
        snap_path = path_u8(dir / "4_script_light_row.png");
    }
    // ---- 3. a click again on the same spot picks the next thing there (room_cycle): the spot of Actors' view with the most things
    if (n == 156) {
        go(K_ENEMIES);
        mouse_off();
    }
    if (n == 170) {
        const int vw = v3d_.view_w(), vh = v3d_.view_h();
        int best = 0, best_kinds = 0;
        for (int y = 24; y < vh - 24; y += 20)
            for (int x = 24; x < vw - 24; x += 20) {
                const std::vector<RoomHit> hs = room_hits_all(*L, 0, (float)x, (float)y);
                std::set<int> kinds;
                for (const RoomHit& h : hs) kinds.insert(h.kind);
                if (hs.size() >= 2 && ((int)kinds.size() > best_kinds || ((int)kinds.size() == best_kinds && (int)hs.size() > best))) {
                    best = (int)hs.size();
                    best_kinds = (int)kinds.size();
                    spot[0] = (float)x;
                    spot[1] = (float)y;
                }
            }
        clicks = best >= 2 ? std::min(best, 7) + 1 : 0;
        line(strfmt("the spot of Actors' view with the most things: %.0f, %.0f (%d things of %d kinds)", spot[0], spot[1], best, best_kinds));
        if (!clicks) line("  fewer than two things anywhere: not checked");
    }
    if (n >= 180 && n < 180 + 26 * clicks) {
        const int c = (n - 180) / 26, f = (n - 180) % 26;
        if (f <= 6) mouse_at(spot[0], spot[1]);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (f == 22) {
            const int N = (int)cyc_.hits.size();
            if (c == 0) {
                std::string names;
                int pk = -1;
                for (int i = 0; i < N; i++) {
                    names += (i ? ", " : "") + title(cyc_.hits[i]) + strfmt(" (%d)", cyc_.hits[i].kind);
                    if (pk < 0 && room_hit_picked(*L, cyc_.hits[i])) pk = i;
                }
                line(strfmt("click 1: %d things there - %s; picked: %s, on %s: %s", N, names.c_str(), pk >= 0 ? title(cyc_.hits[pk]).c_str() : "none",
                            page(), verdict(cyc_.f == from && N >= 2 && pk >= 0)));
            } else {
                const int e = N > 0 ? c % N : -1;
                const std::string want = strfmt("%d of %d here: ", e + 1, N);
                const bool good = e >= 0 && cyc_.at == e && room_hit_picked(*L, cyc_.hits[e]) && E.msg.rfind(want, 0) == 0;
                line(strfmt("click %d on the same spot: \"%s\", on %s: %s", c + 1, E.msg.c_str(), page(), verdict(good)));
                if (c == 1) snap_path = path_u8(dir / "5_click_again.png");
            }
        }
    }
    // ---- 4. a drag with Ctrl held: off the step; without it: on the step (100 mm); Undo after each
    if (n == 400 && (!lib_.ready.load() || !fdict_ready_.load())) {   // (S22f) the library and the flags' dictionary ready first:
        pl_probe_n_--;                                                 // their getting ready makes the titles again, not the drag
        return;
    }
    if (n == 400) {
        mouse_off();
        go(K_ENEMIES);
        snap_was = snap_move_;
        snap_move_ = 100;
        enemy = -1;
        for (int i = 0; i < (int)E.enemies.size() && enemy < 0; i++)
            if (room_row_live(*L, 0, i)) enemy = i;
    }
    if (n == 402 && enemy >= 0) {
        float x = 0, y = 0, z = 0;
        if (placement_point(E.enemies[enemy], false, x, y, z)) {
            v3d_.focus(x, y - 900, z, 4500);
            view_cam_ = -1;
        }
        pick_set({enemy}, enemy);
    }
    for (int d = 0; d < 2; d++) {   // 0 with Ctrl, 1 without
        const int f = n - (410 + d * 50);
        if (enemy < 0 || f < 0 || f > 40) continue;
        float x = 0, y = 0, z = 0, sx = 0, sy = 0;
        if (f == 0) {
            drag_ok = placement_point(E.enemies[enemy], false, x, y, z) && v3d_.project(x, y, z, sx, sy);
            pos0[0] = x;
            pos0[1] = y;
            pos0[2] = z;
            foot[0] = sx;
            foot[1] = sy;
            b0 = tcache_builds_;
            if (!drag_ok) line("the enemy's foot is not in the view: the drag not checked");
        }
        if (!drag_ok) continue;
        const float k = (float)std::clamp(f - 3, 0, 10);
        if (f <= 17) mouse_at(foot[0] + k * 4.3f, foot[1] + k * 1.7f);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (d == 0 && f == 5) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (d == 0 && f == 12) snap_path = path_u8(dir / "7_ctrl_drag.png");
        if (f == 15) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (d == 0 && f == 17) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        if (f == 30) {
            const bool got = placement_point(E.enemies[enemy], false, x, y, z);
            const int ix = (int)lroundf(x), iz = (int)lroundf(z);
            const bool moved = got && (fabsf(x - pos0[0]) > 1 || fabsf(z - pos0[2]) > 1);
            const bool on_step = ix % 100 == 0 && iz % 100 == 0;
            line(strfmt("a drag of %s %s: %.0f, %.0f -> %.0f, %.0f, %s; the titles made again %d times: %s", room_title(*L, 0, enemy).c_str(),
                        d == 0 ? "with Ctrl held" : "without Ctrl (the step 100)", pos0[0], pos0[2], x, z, on_step ? "on the step" : "off the step",
                        tcache_builds_ - b0, verdict(moved && (d == 0 ? !on_step : on_step))));
            hist_undo();
        }
        if (f == 38) {
            const bool back = placement_point(E.enemies[enemy], false, x, y, z) && fabsf(x - pos0[0]) < 0.5f && fabsf(z - pos0[2]) < 0.5f;
            line(strfmt("  Undo: %.0f, %.0f: %s", x, z, verdict(back)));
        }
    }
    if (n == 505) snap_move_ = snap_was;
    // ---- 5. the titles made again while a light of the Script is dragged (none: they follow the script, made when let go)
    if (n == 520) {
        mouse_off();
        if (light >= 0) room_pick_line(*L, scn_key(E.scn_atoms[light]));
    }
    if (n == 524 && light >= 0) {
        float x = 0, y = 0, z = 0;
        if (sl_point(E.scn_atoms[light], x, y, z)) {
            v3d_.focus(x, y, z, 4500);
            view_cam_ = -1;
        }
    }
    if (light >= 0 && n >= 530 && n <= 575) {
        const int f = n - 530;
        float x = 0, y = 0, z = 0, sx = 0, sy = 0;
        if (f == 0) {
            drag_ok = sel_.k == K_SCRIPT && sl_point(E.scn_atoms[light], x, y, z) && v3d_.project(x, y, z, sx, sy);
            foot[0] = sx;
            foot[1] = sy;
            pos0[0] = x;
            pos0[1] = y;
            pos0[2] = z;
            if (!drag_ok) line("the line is not in the Script view: its drag not checked");
        }
        if (drag_ok) {
            const float k = (float)std::clamp(f - 3, 0, 10);
            if (f <= 17) mouse_at(foot[0] + k * 4.3f, foot[1] + k * 1.7f);
            if (f == 2) {
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
                b0 = tcache_builds_;
            }
            if (f == 14) b1 = tcache_builds_;
            if (f == 15) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            if (f == 35) {
                const bool moved = sl_point(E.scn_atoms[light], x, y, z) && (fabsf(x - pos0[0]) > 1 || fabsf(z - pos0[2]) > 1);
                line(strfmt("a drag of %s on Script: moved %s; the titles made again in the drag %d times, after it %d: %s",
                            room_title(*L, lk, light).c_str(), moved ? "yes" : "no", b1 - b0, tcache_builds_ - b1, verdict(moved && b1 == b0)));
                hist_undo();
            }
            if (f == 45) {
                const bool back = sl_point(E.scn_atoms[light], x, y, z) && fabsf(x - pos0[0]) < 0.5f && fabsf(z - pos0[2]) < 0.5f;
                line(strfmt("  Undo: %s", verdict(back)));
            }
        }
    }
    // ---- 6. the titles built cold (the caches emptied) and again from the caches: the time
    if (n == 590) {
        for (DzTitleCache& c : dz_tcache_) c.ready = false;
        for (DzTitleCache& c : sl_tcache_) c.ready = false;
        for (LayerCache& c : layer_cache_) c.f = nullptr;
        const int bb = tcache_builds_;
        std::vector<DzRow> rows;
        int cnt[8] = {};
        const auto t0 = std::chrono::steady_clock::now();
        if (dz_titles(*L, true, rows)) cnt[0] = (int)rows.size();
        if (dz_titles(*L, false, rows)) cnt[1] = (int)rows.size();
        for (int k = 5; k <= 7; k++)
            if (sl_titles(*L, k, rows)) cnt[k - 3] = (int)rows.size();
        for (int k = 7; k <= 9; k++)
            if (layer_rows(*L, k, rows)) cnt[k - 2] = (int)rows.size();
        const auto t1 = std::chrono::steady_clock::now();
        for (int k = 0; k < 2; k++) dz_titles(*L, k == 0, rows);
        for (int k = 5; k <= 7; k++) sl_titles(*L, k, rows);
        for (int k = 7; k <= 9; k++) layer_rows(*L, k, rows);
        const auto t2 = std::chrono::steady_clock::now();
        const double cold = std::chrono::duration<double, std::milli>(t1 - t0).count(), warm = std::chrono::duration<double, std::milli>(t2 - t1).count();
        line(strfmt("the Room tab's titles built cold: %.2f ms (%d made), from the caches: %.3f ms; rows: doors %d, zones %d, lights %d, "
                    "effects and sounds %d, shots %d, cameras %d, collision %d, footsteps %d",
                    cold, tcache_builds_ - bb, warm, cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], cnt[6], cnt[7]));
    }
    // ---- 7. the Room tab's Texts: All texts with this room's texts only, then every text (the plate's x)
    if (n == 600) {
        mouse_off();
        texts_room(from);
    }
    if (n > 600 && tx_at < 0 && tx_loaded_ && sel_folder_ == kPageTexts && tx_room_ == from->stem) tx_at = n;
    auto shown = [&](bool room_only) {
        int c = 0;
        for (const TextRow& r : tx_rows_)
            if (!(!tx_codes_ && r.text == r.game && text_codes_only(r.game)) && (!room_only || r.room == from->stem)) c++;
        return c;
    };
    if (tx_at > 0 && n == tx_at + 4) {
        const int want = shown(true);
        tx_all = shown(false);
        line(strfmt("the Room tab's Texts: All texts shows %d rows (this room's: %d, of %d): %s", tx_vis_n_, want, tx_all,
                    verdict(want > 0 && tx_vis_n_ == want)));
        snap_path = path_u8(dir / "6_texts_room.png");
    }
    if (tx_at > 0 && n == tx_at + 8) {   // its plate's x
        tx_room_.clear();
        tx_focus_ = -1;
    }
    if (tx_at > 0 && n == tx_at + 12) {
        line(strfmt("  the plate's x: %d rows (every text: %d): %s", tx_vis_n_, tx_all, verdict(tx_vis_n_ == tx_all)));
        snap_path = path_u8(dir / "6b_texts_all.png");
    }
    // ---- 8. the overlaps at this window's size: an enemy picked with the drawer open, a door picked on Doors
    if (s8 < 0 && tx_at > 0 && n == tx_at + 20) s8 = n;
    if (s8 < 0 && n == 1350) {
        line("All texts not read in time: not checked");
        s8 = n;
    }
    if (s8 > 0 && n == s8) {
        go(K_ENEMIES);
        scn_drawer_on_ = true;
    }
    if (s8 > 0 && n == s8 + 4 && enemy >= 0) pick_set({enemy}, enemy);
    if (s8 > 0 && n == s8 + 24) snap_path = path_u8(dir / "8_enemy_drawer.png");
    if (s8 > 0 && n == s8 + 30) {
        go(K_DOORS);
        if (door >= 0) {
            dz_key_ = scn_key(E.scn_atoms[door]);
            dz_room_ = from->stem;
        }
    }
    if (s8 > 0 && n == s8 + 54) snap_path = path_u8(dir / "9_door_drawer.png");
    if (s8 > 0 && n == s8 + 60) finish();
}

}  // namespace dc
