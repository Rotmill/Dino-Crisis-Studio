// The collision editor of a room: the Collision and the Footsteps views (01.11.2026, STUDIO_REVIEW_1101 4.2.13). The game's
// floors (rectangles with a height at each corner, by level) and walls (boxes of the floor plan, on a range of levels) and the
// zones of the sound of steps (four corners, a level, a material). A click picks one; its handles drag it: the middle moves
// it (Shift on a floor: up and down), the corners and the edges resize it, the knobs over a floor's corners set that corner's
// height; the exact numbers are in the panel. The right button adds one at the point, Delete deletes the picked one - refused
// when the room's script uses the records after it by number (0x3F walls, 0x41 / 0x6C floors, 0x64 zones: they would shift).
// Save to mods writes collision.json / footsteps.json (the build puts them back into the room, convert.cpp). Check: --coll-probe.
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <set>

#include "export.h"
#include "i18n.h"
#include "pieces.h"
#include "script_edit.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

constexpr int kZone = 20;          // one footstep zone (RoomEdit::steps has no count)
constexpr float kLevel = 425.0f;   // a floor level, mm
constexpr float kWallH = 900.0f;   // how high a wall is drawn (the game's walls are boxes of the floor plan, no height)
constexpr float kKnob = 400.0f;    // the height knobs over a floor's corners
constexpr int kMin = 10;           // the smallest side a drag leaves, mm

int nzones(const Bytes& b) { return (int)(b.size() / kZone); }
const uint8_t* zone(const Bytes& b, int i) { return &b[(size_t)i * kZone]; }
uint8_t* zone(Bytes& b, int i) { return &b[(size_t)i * kZone]; }

bool coll_of(const Bytes& b, Collision& c) { return b.size() >= 272 && parse_collision(b, 0, 0, (uint32_t)b.size(), c); }

int level_of(float y) { return std::clamp((int)lroundf(-y / kLevel), 0, 15); }   // the level of a height (Y down)
int16_t c16(int v) { return (int16_t)std::clamp(v, -32768, 32767); }
float snap_to(float v, int step) { return step > 1 ? roundf(v / step) * step : roundf(v); }

// the game's numbers of the records: walls and floors in the order of the section (the script's 0x3F and 0x6C count so)
int glob(const Collision& c, int kind, int row, int i) {
    int g = 0;
    for (int r = 0; r < row && r < 17; r++) g += (int)(kind ? c.walls[r].size() : c.floors[r].size());
    return g + i;
}

int wall_level(int row, const WallRec& w) { return row > 0 ? row - 1 : w.lvl_lo; }
float zone_y(const uint8_t* p) { return -kLevel * (p[16] < 64 ? p[16] : 0) - 18; }

// 08.11.2026 (S16, D6: "the material's number -> its name"): the sound its steps play in this room (content.cpp
// step_material_name); the number stays in the tooltips and under More
std::string material_name(const FileContent& c, int m) {
    std::string n = step_material_name(c, m);
    if (n.empty()) {
        const bool any = step_sound(c, m, 0).why.empty() || step_sound(c, m, 1).why.empty();
        n = strfmt(T("Material %d", "Материал %d"), m) + (any ? ": a sound of this room" : ": no sound");
    }
    return m == 0 ? n + T(" (as outside zones)", " (как вне зон)") : n;
}

// the zones' colour by material (the picked one white)
const float* mat_rgb(int m) {
    static const float pal[6][3] = {{0.7f, 0.7f, 0.7f}, {1.0f, 0.85f, 0.2f}, {0.3f, 0.85f, 1.0f}, {1.0f, 0.45f, 0.8f}, {0.5f, 1.0f, 0.4f}, {1.0f, 0.55f, 0.25f}};
    return pal[m % 6];
}

// what the room's script uses by number (atoms of RoomEdit::script; cached while the script is the same)
struct CollRefs {
    bool ok = false;
    int wall_max = -1;    // 0x3F: the highest wall it switches
    std::vector<int> walls;   // 12.11.2026 (S44): each wall it switches (0x3F)
    int piece_max = -1;   // 0x6C: the highest floor it switches (the numbers of the section)
    int zone_max = -1;    // 0x64: the highest footstep zone it changes
    std::vector<std::pair<int, int>> removes;   // 0x41: the floors it removes (row, index in it)
};

// the highest floor the script uses, in the numbers of the section: 0x6C counts so; 0x41 takes its row's offset, so a floor
// of an empty row is the next row's first (ST100: row 2, floor 0 - the floor of row 3)
int floor_ref(const CollRefs& rf, const Collision& c) {
    int m = rf.piece_max;
    for (const auto& x : rf.removes) m = std::max(m, glob(c, 0, x.first, x.second));
    return m;
}

const CollRefs& coll_refs(Loaded& L) {
    static const DiscFile* f = nullptr;
    static std::string from;
    static CollRefs r;
    if (f == L.c.file && from == L.ed.script) return r;
    f = L.c.file;
    from = L.ed.script;
    r = CollRefs();
    if (!L.c.is_room || L.c.room_block < 0) return r;
    ScriptImage im;
    std::string err;
    if (!script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, im, err)) return r;
    std::vector<ScriptAtom> atoms;
    if (L.ed.script.empty() || !script_from_text(im, L.ed.script, atoms, err)) atoms = im.atoms;   // the game's, if the text does not read
    for (const ScriptAtom& a : atoms) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
        const uint8_t* p = a.b.data();
        if (p[0] == 0x3F) { r.wall_max = std::max(r.wall_max, (int)p[1]); r.walls.push_back((int)p[1]); }
        else if (p[0] == 0x6C) r.piece_max = std::max(r.piece_max, (int)p[1]);
        else if (p[0] == 0x64) r.zone_max = std::max(r.zone_max, (int)p[1]);
        else if (p[0] == 0x41 && p[1] < 17) r.removes.push_back({(int)p[1], (int)p[2]});
    }
    r.ok = true;
    return r;
}

// why a new floor (kind 0, on row level + 1), wall (1, row 0) or zone (2) cannot be added ("" - it can)
std::string coll_add_why(Loaded& L, int kind, int level) {
    const CollRefs& rf = coll_refs(L);
    if (!rf.ok) return T("The room's script does not read: what it uses by number is not known", "Скрипт комнаты не читается: что он использует по номеру, неизвестно");
    if (kind == 2) {
        if (!L.c.room.trig_off) return T("This room has no footstep zones section", "В этой комнате нет раздела зон шагов");
        const int n = nzones(L.ed.steps);
        if (n >= 255) return T("255 zones is the most", "Больше 255 зон нельзя");
        if (rf.zone_max >= n) return strfmt(T("The script changes zone %d by number: a new zone would take that number", "Скрипт меняет зону %d по номеру: новая зона заняла бы этот номер"), rf.zone_max);
        return std::string();
    }
    Collision c;
    if (!coll_of(L.ed.coll, c)) return T("This room has no collision", "В этой комнате нет коллизии");
    if (kind == 0) {
        const int row = level + 1;
        if (c.floors[row].size() >= 127) return T("127 floors on a level is the most", "Больше 127 полов на этаже нельзя");
        const int g = glob(c, 0, row + 1, 0), m = floor_ref(rf, c);   // its number: after the floors of its row
        if (m >= g) return strfmt(T("The script uses floor %d by number: a new floor would shift it", "Скрипт использует пол %d по номеру: новый пол сдвинул бы его"), m);
        return std::string();
    }
    if (c.walls[0].size() >= 255) return T("255 walls is the most", "Больше 255 стен нельзя");
    if (rf.wall_max >= (int)c.walls[0].size())
        return strfmt(T("The script switches wall %d by number: a new wall would shift it", "Скрипт переключает стену %d по номеру: новая стена сдвинула бы её"), rf.wall_max);
    return std::string();
}

// a new record at the point at (game mm): its place in pk ("" - added, else why not)
std::string coll_add_at(Loaded& L, int kind, const float at[3], int snap, const int cur[3], int pk[3]) {
    RoomEdit& E = L.ed;
    const int level = level_of(at[1]);
    const std::string why = coll_add_why(L, kind, level);
    if (!why.empty()) return why;
    if (kind == 2) {
        Bytes z(kZone, 0);
        const int cx = (int)snap_to(at[0], snap), cz = (int)snap_to(at[2], snap), h = 750;
        // the corners as the game's zones go round (the disc's 324: x,z -> x,z+ -> x+,z+ -> x+,z; the test of func_80076920)
        const int xs[4] = {cx - h, cx - h, cx + h, cx + h}, zs[4] = {cz - h, cz + h, cz + h, cz - h};
        for (int k = 0; k < 4; k++) { put16(&z[k * 4], (uint16_t)c16(xs[k])); put16(&z[k * 4 + 2], (uint16_t)c16(zs[k])); }
        z[16] = (uint8_t)level;
        int mat = 1;   // the material of the picked zone, else of the first one
        if (cur[0] == 2 && cur[2] >= 0 && cur[2] < nzones(E.steps)) mat = zone(E.steps, cur[2])[17];
        else if (nzones(E.steps)) mat = zone(E.steps, 0)[17];
        z[17] = (uint8_t)mat;
        pk[0] = 2; pk[1] = 0; pk[2] = nzones(E.steps);
        E.steps.insert(E.steps.end(), z.begin(), z.end());
        return std::string();
    }
    Collision c;
    coll_of(E.coll, c);
    if (kind == 0) {
        FloorRec f{};
        f.x = c16((int)snap_to(at[0] - 1000, snap));
        f.z = c16((int)snap_to(at[2] - 1000, snap));
        f.sx = f.sz = 2000;
        for (int k = 0; k < 4; k++) f.h[k] = c16((int)lroundf(at[1]));
        const int row = level + 1;
        c.floors[row].push_back(f);
        pk[0] = 0; pk[1] = row; pk[2] = (int)c.floors[row].size() - 1;
    } else {
        WallRec w{};
        w.x = c16((int)snap_to(at[0] - 500, snap));
        w.z = c16((int)snap_to(at[2] - 250, snap));
        w.sx = 1000;
        w.sz = 500;
        // its levels as the nearest wall of that level has them (else that level only; level 0: all of them, as most walls)
        float best = 1e30f;
        w.lvl_lo = (uint8_t)level;
        w.lvl_hi = (uint8_t)(level ? level + 1 : 0);
        for (const WallRec& o : c.walls[0]) {
            if (o.lvl_lo > level || (o.lvl_hi != 0 && level >= o.lvl_hi)) continue;
            const float dx = o.x + o.sx * 0.5f - at[0], dz = o.z + o.sz * 0.5f - at[2], d = dx * dx + dz * dz;
            if (d < best) { best = d; w.lvl_lo = o.lvl_lo; w.lvl_hi = o.lvl_hi; }
        }
        c.walls[0].push_back(w);
        pk[0] = 1; pk[1] = 0; pk[2] = (int)c.walls[0].size() - 1;
    }
    E.coll = build_collision(c);
    return std::string();
}

// 02.11.2026 (4.2 batch1 F10): a record as the clipboard holds it ("rec" of {"what": floor / wall / zone, "row"}) and back; a
// record read back only when every number is there and in its range (the clipboard's text may be edited by hand)
json floor_json(const FloorRec& f) {
    return {{"type", f.type}, {"flags", f.flags}, {"pad", f.pad}, {"x", f.x}, {"z", f.z}, {"sx", f.sx}, {"sz", f.sz}, {"h", {f.h[0], f.h[1], f.h[2], f.h[3]}}};
}
json wall_json(const WallRec& w) {
    return {{"type", w.type}, {"flag", w.flag}, {"lvl_lo", w.lvl_lo}, {"lvl_hi", w.lvl_hi}, {"x", w.x}, {"z", w.z}, {"sx", w.sx}, {"sz", w.sz}, {"attr", w.attr}, {"spare", w.spare}};
}
json zone_json(const uint8_t* p) {
    json c = json::array();
    for (int k = 0; k < 4; k++) c.push_back({s16(p + k * 4), s16(p + k * 4 + 2)});
    return {{"corners", c}, {"level", p[16]}, {"material", p[17]}, {"b18", p[18]}, {"b19", p[19]}};
}
int jn(const json& j, const char* k, int lo, int hi, bool& ok) {
    if (!ok || !j.is_object() || !j.contains(k) || !j[k].is_number_integer()) { ok = false; return 0; }
    const long long v = j[k].get<long long>();
    if (v < lo || v > hi) { ok = false; return 0; }
    return (int)v;
}
int jn(const json& j, int i, int lo, int hi, bool& ok) {
    if (!ok || !j.is_array() || (int)j.size() <= i || !j[i].is_number_integer()) { ok = false; return 0; }
    const long long v = j[i].get<long long>();
    if (v < lo || v > hi) { ok = false; return 0; }
    return (int)v;
}
bool floor_of(const json& j, FloorRec& f) {
    bool ok = j.is_object() && j.contains("h") && j["h"].is_array() && j["h"].size() == 4;
    f.type = (uint8_t)jn(j, "type", 0, 255, ok); f.flags = (uint8_t)jn(j, "flags", 0, 255, ok); f.pad = (uint16_t)jn(j, "pad", 0, 65535, ok);
    f.x = (int16_t)jn(j, "x", -32768, 32767, ok); f.z = (int16_t)jn(j, "z", -32768, 32767, ok);
    f.sx = (uint16_t)jn(j, "sx", 0, 65535, ok); f.sz = (uint16_t)jn(j, "sz", 0, 65535, ok);
    for (int k = 0; k < 4 && ok; k++) f.h[k] = (int16_t)jn(j["h"], k, -32768, 32767, ok);
    return ok;
}
bool wall_of(const json& j, WallRec& w) {
    bool ok = j.is_object();
    w.type = (uint8_t)jn(j, "type", 0, 255, ok); w.flag = (uint8_t)jn(j, "flag", 0, 255, ok);
    w.lvl_lo = (uint8_t)jn(j, "lvl_lo", 0, 255, ok); w.lvl_hi = (uint8_t)jn(j, "lvl_hi", 0, 255, ok);
    w.x = (int16_t)jn(j, "x", -32768, 32767, ok); w.z = (int16_t)jn(j, "z", -32768, 32767, ok);
    w.sx = (uint16_t)jn(j, "sx", 0, 65535, ok); w.sz = (uint16_t)jn(j, "sz", 0, 65535, ok);
    w.attr = (uint16_t)jn(j, "attr", 0, 65535, ok); w.spare = (int16_t)jn(j, "spare", -32768, 32767, ok);
    return ok;
}
bool zone_of(const json& j, uint8_t z[kZone]) {
    bool ok = j.is_object() && j.contains("corners") && j["corners"].is_array() && j["corners"].size() == 4;
    for (int k = 0; k < 4 && ok; k++) {
        put16(z + k * 4, (uint16_t)(int16_t)jn(j["corners"][k], 0, -32768, 32767, ok));
        put16(z + k * 4 + 2, (uint16_t)(int16_t)jn(j["corners"][k], 1, -32768, 32767, ok));
    }
    z[16] = (uint8_t)jn(j, "level", 0, 255, ok); z[17] = (uint8_t)jn(j, "material", 0, 255, ok);
    z[18] = (uint8_t)jn(j, "b18", 0, 255, ok); z[19] = (uint8_t)jn(j, "b19", 0, 255, ok);
    return ok;
}
// what the clipboard holds: 0 a floor, 1 a wall, 2 a footstep zone (-1: none of them, or it does not read); its row
int clip_coll_kind(const json& cj, int* row = nullptr) {
    if (!cj.is_object() || !cj.contains("rec")) return -1;
    const std::string w = cj.value("what", std::string());
    bool ok = true;
    const int r = jn(cj, "row", 0, 16, ok);
    if (!ok) return -1;
    if (row) *row = r;
    FloorRec f;
    WallRec wr;
    uint8_t z[kZone];
    return w == "floor" && floor_of(cj["rec"], f) ? 0 : w == "wall" && wall_of(cj["rec"], wr) ? 1 : w == "zone" && zone_of(cj["rec"], z) ? 2 : -1;
}

// the rectangle of a floor or a wall: side s (0 -x, 1 +x, 2 -z, 3 +z) to v on the step's grid; the other side stays, kMin apart
struct Rect { int x, z, sx, sz; };
void rect_side(Rect& q, int s, float v, int snap) {
    const int w = (int)snap_to(v, snap);
    if (s == 0) {
        const int x1 = q.x + q.sx, x0 = std::clamp(w, std::max(-32768, x1 - 65535), std::min(32767, x1 - kMin));
        q.x = x0;
        q.sx = x1 - x0;
    } else if (s == 1) q.sx = std::clamp(w, q.x + kMin, q.x + 65535) - q.x;
    else if (s == 2) {
        const int z1 = q.z + q.sz, z0 = std::clamp(w, std::max(-32768, z1 - 65535), std::min(32767, z1 - kMin));
        q.z = z0;
        q.sz = z1 - z0;
    } else q.sz = std::clamp(w, q.z + kMin, q.z + 65535) - q.z;
}

// corner k of a rectangle (bit 0: the +x side, bit 1: the +z side); its edges: 0 -z, 1 +x, 2 +z, 3 -x (the corners at their ends)
const int kEdge[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
void corner_xz(const Rect& q, int k, float& x, float& z) {
    x = (float)(k & 1 ? q.x + q.sx : q.x);
    z = (float)(k & 2 ? q.z + q.sz : q.z);
}

// a record of the pick (pk: kind, row, index) in b - E.coll (floors, walls) or E.steps (zones); false - not there
bool pick_ok(const Bytes& b, const int pk[3]) {
    if (pk[0] == 2) return pk[2] >= 0 && pk[2] < nzones(b);
    Collision c;
    if (pk[0] < 0 || pk[1] < 0 || pk[1] > 16 || !coll_of(b, c)) return false;
    return pk[2] >= 0 && pk[2] < (int)(pk[0] ? c.walls[pk[1]].size() : c.floors[pk[1]].size());
}

// the point of handle t (1 the middle, 2 corner n, 3 edge n, 4 the knob over corner n) of the pick in b, game mm
bool handle_at(const Bytes& b, const int pk[3], int t, int n, float g[3]) {
    if (!pick_ok(b, pk)) return false;
    if (pk[0] == 2) {
        const uint8_t* p = zone(b, pk[2]);
        const float y = zone_y(p);
        auto cx = [&](int k) { return (float)s16(p + k * 4); };
        auto cz = [&](int k) { return (float)s16(p + k * 4 + 2); };
        g[1] = y;
        if (t == 2) { g[0] = cx(n); g[2] = cz(n); }
        else if (t == 3) { g[0] = (cx(n) + cx((n + 1) % 4)) / 2; g[2] = (cz(n) + cz((n + 1) % 4)) / 2; }
        else if (t == 1) {
            g[0] = g[2] = 0;
            for (int k = 0; k < 4; k++) { g[0] += cx(k) / 4; g[2] += cz(k) / 4; }
        } else return false;
        return true;
    }
    Collision c;
    coll_of(b, c);
    Rect q;
    float h[4];
    if (pk[0] == 0) {
        const FloorRec& f = c.floors[pk[1]][pk[2]];
        q = {f.x, f.z, f.sx, f.sz};
        for (int k = 0; k < 4; k++) h[k] = f.h[k];
    } else {
        const WallRec& w = c.walls[pk[1]][pk[2]];
        q = {w.x, w.z, w.sx, w.sz};
        for (float& v : h) v = -kLevel * wall_level(pk[1], w);
        if (t == 4) return false;
    }
    if (t == 1) {
        g[0] = q.x + q.sx * 0.5f;
        g[2] = q.z + q.sz * 0.5f;
        g[1] = (h[0] + h[1] + h[2] + h[3]) / 4;
    } else if (t == 2 || t == 4) {
        corner_xz(q, n, g[0], g[2]);
        g[1] = h[n] - (t == 4 ? kKnob : 0);
    } else {
        float x0, z0, x1, z1;
        corner_xz(q, kEdge[n][0], x0, z0);
        corner_xz(q, kEdge[n][1], x1, z1);
        g[0] = (x0 + x1) / 2;
        g[2] = (z0 + z1) / 2;
        g[1] = (h[kEdge[n][0]] + h[kEdge[n][1]]) / 2;
    }
    return true;
}

// the pick after a drag of handle t, n from `from` (the bytes at the press) by d (game mm; d[1] up positive), on the step's grid
Bytes drag_result(const Bytes& from, const int pk[3], int t, int n, bool vertical, const float d[3], int snap) {
    float g[3];
    if (!handle_at(from, pk, t, n, g)) return from;
    if (pk[0] == 2) {
        Bytes b = from;
        uint8_t* p = zone(b, pk[2]);
        auto mv = [&](int k, int dx, int dz) {
            put16(p + k * 4, (uint16_t)c16(s16(p + k * 4) + dx));
            put16(p + k * 4 + 2, (uint16_t)c16(s16(p + k * 4 + 2) + dz));
        };
        // the corner a move is measured by lands on the grid (the middle: corner 0, an edge: its first corner)
        const int k0 = t == 1 ? 0 : n;
        const float x0 = s16(p + k0 * 4), z0 = s16(p + k0 * 4 + 2);
        const int dx = (int)(snap_to(x0 + d[0], snap) - x0), dz = (int)(snap_to(z0 + d[2], snap) - z0);
        if (t == 1) for (int k = 0; k < 4; k++) mv(k, dx, dz);
        else if (t == 2) mv(n, dx, dz);
        else if (t == 3) { mv(n, dx, dz); mv((n + 1) % 4, dx, dz); }
        return b;
    }
    Collision c;
    coll_of(from, c);
    Rect q;
    if (pk[0] == 0) { const FloorRec& f = c.floors[pk[1]][pk[2]]; q = {f.x, f.z, f.sx, f.sz}; }
    else { const WallRec& w = c.walls[pk[1]][pk[2]]; q = {w.x, w.z, w.sx, w.sz}; }
    int dh[4] = {0, 0, 0, 0};
    if (t == 1 && vertical && pk[0] == 0) {   // the floor up and down: every corner by the same, the first on the grid
        const FloorRec& f = c.floors[pk[1]][pk[2]];
        const int dy = (int)(f.h[0] - snap_to(f.h[0] - d[1], snap));
        for (int& v : dh) v = -dy;
    } else if (t == 1) {
        q.x = c16((int)snap_to(q.x + d[0], snap));
        q.z = c16((int)snap_to(q.z + d[2], snap));
    } else if (t == 2) {
        rect_side(q, n & 1 ? 1 : 0, g[0] + d[0], snap);
        rect_side(q, n & 2 ? 3 : 2, g[2] + d[2], snap);
    } else if (t == 3) {
        static const int side[4] = {2, 1, 3, 0};
        rect_side(q, side[n], side[n] < 2 ? g[0] + d[0] : g[2] + d[2], snap);
    } else if (t == 4 && pk[0] == 0) {
        const FloorRec& f = c.floors[pk[1]][pk[2]];
        dh[n] = (int)snap_to(f.h[n] - d[1], snap) - f.h[n];
    }
    if (pk[0] == 0) {
        FloorRec& f = c.floors[pk[1]][pk[2]];
        f.x = (int16_t)q.x; f.z = (int16_t)q.z; f.sx = (uint16_t)q.sx; f.sz = (uint16_t)q.sz;
        for (int k = 0; k < 4; k++) f.h[k] = c16(f.h[k] + dh[k]);
    } else {
        WallRec& w = c.walls[pk[1]][pk[2]];
        w.x = (int16_t)q.x; w.z = (int16_t)q.z; w.sx = (uint16_t)q.sx; w.sz = (uint16_t)q.sz;
    }
    return build_collision(c);
}

// the ray o + t d against a triangle (t; -1: misses)
double ray_tri(const float o[3], const float d[3], const double a[3], const double b[3], const double c[3]) {
    double e1[3], e2[3], s[3];
    for (int k = 0; k < 3; k++) { e1[k] = b[k] - a[k]; e2[k] = c[k] - a[k]; s[k] = o[k] - a[k]; }
    const double p[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
    const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
    if (fabs(det) < 1e-9) return -1;
    const double u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) / det;
    if (u < 0 || u > 1) return -1;
    const double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
    const double v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    if (v < 0 || u + v > 1) return -1;
    const double t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
    return t > 0 ? t : -1;
}

// the ray against a box (the near side; -1: misses, or the eye is inside)
double ray_box(const float o[3], const float d[3], const double mn[3], const double mx[3]) {
    double t0 = 0, t1 = 1e30;
    for (int k = 0; k < 3; k++) {
        if (fabs(d[k]) < 1e-9) {
            if (o[k] < mn[k] || o[k] > mx[k]) return -1;
            continue;
        }
        double a = (mn[k] - o[k]) / d[k], b = (mx[k] - o[k]) / d[k];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return -1;
    }
    return t0 > 0 ? t0 : -1;
}

bool in_quad(const float x[4], const float z[4], float px, float pz) {   // a point in four corners (either way round)
    bool in = false;
    for (int i = 0, j = 3; i < 4; j = i++)
        if ((z[i] > pz) != (z[j] > pz) && px < (x[j] - x[i]) * (pz - z[i]) / (z[j] - z[i]) + x[i]) in = !in;
    return in;
}

// the record under the ray (pk; false - none): the floors and the walls (zones: the Footsteps view), the nearest one
bool ray_pick(const Bytes& coll, const Bytes& steps, bool zones, const float o[3], const float d[3], int pk[3],
              std::vector<std::pair<double, int>>* all = nullptr) {   // (S22e) all: every record the ray meets (its id, its nearest t)
    double best = 1e30;
    bool hit = false;
    auto take = [&](double t, int kind, int row, int i) {
        if (t > 0 && t < best) { best = t; pk[0] = kind; pk[1] = row; pk[2] = i; hit = true; }
        if (all && t > 0) {
            const int id = zones ? i : (kind << 20) | (row << 12) | i;
            auto it = std::find_if(all->begin(), all->end(), [&](const std::pair<double, int>& h) { return h.second == id; });
            if (it == all->end()) all->push_back({t, id});
            else if (t < it->first) it->first = t;
        }
    };
    if (zones) {
        for (int i = 0; i < nzones(steps); i++) {
            const uint8_t* p = zone(steps, i);
            const float y = zone_y(p);
            if (fabsf(d[1]) < 1e-6f) continue;
            const double t = (y - o[1]) / d[1];
            float x[4], z[4];
            for (int k = 0; k < 4; k++) { x[k] = s16(p + k * 4); z[k] = s16(p + k * 4 + 2); }
            if (t > 0 && in_quad(x, z, o[0] + d[0] * (float)t, o[2] + d[2] * (float)t)) take(t, 2, 0, i);
        }
        return hit;
    }
    Collision c;
    if (!coll_of(coll, c)) return false;
    for (int r = 0; r < 17; r++) {
        for (int i = 0; i < (int)c.floors[r].size(); i++) {
            const FloorRec& f = c.floors[r][i];
            const double p0[3] = {(double)f.x, (double)f.h[0], (double)f.z}, p1[3] = {(double)f.x + f.sx, (double)f.h[1], (double)f.z};
            const double p2[3] = {(double)f.x, (double)f.h[2], (double)f.z + f.sz}, p3[3] = {(double)f.x + f.sx, (double)f.h[3], (double)f.z + f.sz};
            take(ray_tri(o, d, p0, p1, p3), 0, r, i);
            take(ray_tri(o, d, p0, p3, p2), 0, r, i);
        }
        for (int i = 0; i < (int)c.walls[r].size(); i++) {
            const WallRec& w = c.walls[r][i];
            const double y = -kLevel * wall_level(r, w);
            const double mn[3] = {(double)w.x, y - kWallH, (double)w.z}, mx[3] = {(double)w.x + w.sx, y, (double)w.z + w.sz};
            take(ray_box(o, d, mn, mx), 1, r, i);
        }
    }
    return hit;
}

// what the view's lines are made of: the records, the view, the pick
Bytes lines_key(const Bytes& b, bool zones, const int pk[3]) {
    Bytes k = b;
    k.push_back(zones ? 1 : 0);
    for (int i = 0; i < 3; i++)
        for (int s = 0; s < 32; s += 8) k.push_back((uint8_t)((uint32_t)pk[i] >> s));
    return k;
}

std::string hex20(const uint8_t* p, int n) {
    std::string s;
    for (int k = 0; k < n; k++) s += strfmt("%02x", p[k]);
    return s;
}

bool read_json(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}


}  // namespace

// ---------------------------------------------------------------- the words of the history
// 02.11.2026 (4.2 rest, b2b_wording, finding 25): in Russian a noun and the object as the list names it ("Сдвиг: Стена 3"), as
// the steps of batch 2 (ui_history.cpp list_change); in English a verb (no "Levels of wall 3")
std::string coll_change_name(const Bytes& a, const Bytes& b) {
    Collision ca, cb;
    if (!coll_of(a, ca) || !coll_of(b, cb)) return std::string();
    for (int kind = 0; kind < 2; kind++) {
        int g = 0;
        for (int r = 0; r < 17; r++) {
            const int na = (int)(kind ? ca.walls[r].size() : ca.floors[r].size()), nb = (int)(kind ? cb.walls[r].size() : cb.floors[r].size());
            int i = 0;
            for (; i < std::min(na, nb); i++) {
                const bool same = kind ? memcmp(&ca.walls[r][i], &cb.walls[r][i], sizeof(WallRec)) == 0
                                       : memcmp(&ca.floors[r][i], &cb.floors[r][i], sizeof(FloorRec)) == 0;
                if (!same) break;
            }
            if (na != nb) {
                if (nb > na) return strfmt(kind ? T("Add wall %d", "Добавление: Стена %d") : T("Add floor %d", "Добавление: Пол %d"), g + i);
                return strfmt(kind ? T("Delete wall %d", "Удаление: Стена %d") : T("Delete floor %d", "Удаление: Пол %d"), g + i);
            }
            if (i < na) {
                if (kind) {
                    const WallRec &x = ca.walls[r][i], &y = cb.walls[r][i];
                    if (x.sx != y.sx || x.sz != y.sz) return strfmt(T("Resize wall %d", "Размер: Стена %d"), g + i);
                    if (x.x != y.x || x.z != y.z) return strfmt(T("Move wall %d", "Сдвиг: Стена %d"), g + i);
                    if ((x.attr ^ y.attr) == 0x8000) return strfmt(y.attr & 0x8000 ? T("Turn wall %d off", "Выключение: Стена %d") : T("Turn wall %d on", "Включение: Стена %d"), g + i);
                    if (x.lvl_lo != y.lvl_lo || x.lvl_hi != y.lvl_hi) return strfmt(T("Set the levels of wall %d", "Этажи: Стена %d"), g + i);
                    return strfmt(T("Change wall %d", "Правка: Стена %d"), g + i);
                }
                const FloorRec &x = ca.floors[r][i], &y = cb.floors[r][i];
                if (x.sx != y.sx || x.sz != y.sz) return strfmt(T("Resize floor %d", "Размер: Пол %d"), g + i);
                if (x.x != y.x || x.z != y.z) return strfmt(T("Move floor %d", "Сдвиг: Пол %d"), g + i);
                if (memcmp(x.h, y.h, sizeof(x.h)) != 0) return strfmt(T("Set the heights of floor %d", "Высоты: Пол %d"), g + i);
                return strfmt(T("Change floor %d", "Правка: Пол %d"), g + i);
            }
            g += na;
        }
    }
    return std::string();
}

std::string steps_change_name(const Bytes& a, const Bytes& b) {
    const int na = nzones(a), nb = nzones(b);
    int i = 0;
    while (i < std::min(na, nb) && memcmp(zone(a, i), zone(b, i), kZone) == 0) i++;
    if (nb > na) return strfmt(T("Add footstep zone %d", "Добавление: Зона шагов %d"), i);
    if (nb < na) return strfmt(T("Delete footstep zone %d", "Удаление: Зона шагов %d"), i);
    if (i >= na) return std::string();
    const uint8_t *x = zone(a, i), *y = zone(b, i);
    if (memcmp(x, y, 16) != 0) {
        const int dx = s16(y) - s16(x), dz = s16(y + 2) - s16(x + 2);
        bool moved = true;
        for (int k = 1; k < 4 && moved; k++) moved = s16(y + k * 4) - s16(x + k * 4) == dx && s16(y + k * 4 + 2) - s16(x + k * 4 + 2) == dz;
        return strfmt(moved ? T("Move footstep zone %d", "Сдвиг: Зона шагов %d") : T("Reshape footstep zone %d", "Форма: Зона шагов %d"), i);
    }
    if (x[17] != y[17]) return strfmt(T("Set the material of footstep zone %d", "Материал: Зона шагов %d"), i);
    return strfmt(T("Change footstep zone %d", "Правка: Зона шагов %d"), i);
}

// ---------------------------------------------------------------- load, save
void App::coll_load(Loaded& L) {
    RoomEdit& E = L.ed;
    const RoomInfo& r = L.c.room;
    E.coll_orig = r.coll.ok ? build_collision(r.coll) : Bytes();
    E.coll = E.coll_orig;
    E.steps_orig.clear();
    for (const TriggerRec& t : r.triggers) E.steps_orig.insert(E.steps_orig.end(), t.raw, t.raw + kZone);
    E.steps = E.steps_orig;
    // collision.json, footsteps.json (the old name triggers.json) of the work folder: as the build makes them. 13.12.2026 (S124): a
    // game mode - the game's files under it first, the room "as in the game" there
    // 22.12.2026 (S182): own - the work folder's: a file of it that does not read says so (RoomEdit::bad)
    auto lay = [&](const fs::path& md, Bytes& coll, Bytes& steps, bool own = false) {
        json j;
        std::string err;
        std::error_code ec;
        if (md.empty()) return;
        if (r.coll.ok && fs::is_regular_file(md / "collision.json", ec)) {
            Collision c = r.coll;
            if (read_json(md / "collision.json", j) && collision_from_json(j, c, err)) coll = build_collision(c);   // not readable: the game's (Convert all says why)
            else if (own) part_bad(E, 5, "collision.json", err);
        }
        const bool old_name = !fs::is_regular_file(md / "footsteps.json", ec);
        const fs::path sf = md / (old_name ? "triggers.json" : "footsteps.json");
        if (r.trig_off && fs::is_regular_file(sf, ec) && !read_json(sf, j)) {
            if (own) part_bad(E, 6, old_name ? "triggers.json" : "footsteps.json", std::string());
        } else if (r.trig_off && fs::is_regular_file(sf, ec)) {
            try {
                const json& tr = j.count("zones") ? j.at("zones") : j.at("triggers");
                Bytes b;
                for (size_t i = 0; i < tr.size(); i++) {
                    const Bytes z = footstep_rec_from_json(tr[i], i < r.triggers.size() ? r.triggers[i].raw : nullptr);
                    b.insert(b.end(), z.begin(), z.end());
                }
                steps = std::move(b);
            } catch (...) {
                if (own) part_bad(E, 6, old_name ? "triggers.json" : "footsteps.json", std::string());
            }
        }
    };
    E.bad[5].clear();
    E.bad[6].clear();
    if (mode_on()) {
        const fs::path uc = room_under_file(*L.c.file, "collision.json");
        const fs::path us = room_under_file(*L.c.file, "footsteps.json");
        const fs::path ut = room_under_file(*L.c.file, "triggers.json");
        Bytes dummy;
        if (!uc.empty()) lay(uc.parent_path(), E.coll_orig, dummy);
        dummy.clear();
        if (!us.empty() || !ut.empty()) lay((!us.empty() ? us : ut).parent_path(), dummy, E.steps_orig);
        E.coll = E.coll_orig;
        E.steps = E.steps_orig;
    }
    lay(room_mods_dir(*L.c.file), E.coll, E.steps, true);
}

bool App::coll_save(Loaded& L, const fs::path& dir, bool steps) {
    RoomEdit& E = L.ed;
    if (!steps) {
        if (E.coll == E.coll_orig) return remove_gone(dir / "collision.json");   // as in the game: the file leaves mods
        Collision c;
        if (!coll_of(E.coll, c)) return false;
        return write_text(dir / "collision.json", room_collision_json(L.c.file->stem, c).dump(1), WF_DISK);
    }
    // triggers.json - the old name (footsteps.json comes first for the build anyway); (S182, the review) it goes once the new one is there
    if (E.steps == E.steps_orig) return remove_gone(dir / "footsteps.json") && remove_gone(dir / "triggers.json");
    json arr = json::array();
    for (int i = 0; i < nzones(E.steps); i++) {
        const uint8_t* p = zone(E.steps, i);
        json q = json::array();
        for (int k = 0; k < 4; k++) q.push_back({s16(p + k * 4), s16(p + k * 4 + 2)});
        json e = {{"zone", q}, {"floor", p[16]}, {"material", p[17]}};
        // bytes 18, 19 (0 on the disc): written when the build would not take them from the game's zone of that number
        const uint8_t* o = i < (int)L.c.room.triggers.size() ? L.c.room.triggers[i].raw : nullptr;
        if ((o ? o[18] : 0) != p[18] || (o ? o[19] : 0) != p[19]) e["raw"] = hex20(p, kZone);
        arr.push_back(e);
    }
    const json j = {{"format", "dc-footsteps-1"}, {"room", L.c.file->stem},
                    {"about", "Floor zones for the sound of steps: zone (x,z corners), floor level, material."}, {"zones", arr}};
    if (!write_text(dir / "footsteps.json", j.dump(1), WF_DISK)) return false;
    std::error_code ec;
    fs::remove(dir / "triggers.json", ec);
    return true;
}

// ---------------------------------------------------------------- the view
void App::coll_lines(Loaded& L, std::vector<float>& out) {
    ensure_edit(L);
    const RoomEdit& E = L.ed;
    const bool zones = sel_.k == K_TRIGS;
    int pk[3] = {-1, -1, -1};
    if (coll_pick_f_ == L.c.file) memcpy(pk, coll_pick_, sizeof(pk));
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, const float c[3]) {
        out.insert(out.end(), {x0, y0, z0, c[0], c[1], c[2], x1, y1, z1, c[0], c[1], c[2]});
    };
    static const float white[3] = {1, 1, 1};
    if (zones) {
        for (int i = 0; i < nzones(E.steps); i++) {
            const uint8_t* p = zone(E.steps, i);
            const float* c = pk[0] == 2 && pk[2] == i ? white : mat_rgb(p[17]);
            const float y = zone_y(p);
            for (int k = 0; k < 4; k++) {
                const int e = (k + 1) % 4;
                seg(s16(p + k * 4), y, s16(p + k * 4 + 2), s16(p + e * 4), y, s16(p + e * 4 + 2), c);
                seg(s16(p + k * 4), y, s16(p + k * 4 + 2), s16(p + k * 4), y - 680, s16(p + k * 4 + 2), c);
            }
        }
    } else {
        Collision c;
        if (coll_of(E.coll, c))
            for (int r = 0; r < 17; r++) {
                for (int i = 0; i < (int)c.floors[r].size(); i++) {
                    const FloorRec& f = c.floors[r][i];
                    static const float green[3] = {0.25f, 0.95f, 0.35f};
                    const float* col = pk[0] == 0 && pk[1] == r && pk[2] == i ? white : green;
                    const float xs[4] = {(float)f.x, (float)f.x + f.sx, (float)f.x + f.sx, (float)f.x};
                    const float zs[4] = {(float)f.z, (float)f.z, (float)f.z + f.sz, (float)f.z + f.sz};
                    const float hs[4] = {(float)f.h[0], (float)f.h[1], (float)f.h[3], (float)f.h[2]};
                    for (int k = 0; k < 4; k++) seg(xs[k], hs[k] - 5, zs[k], xs[(k + 1) % 4], hs[(k + 1) % 4] - 5, zs[(k + 1) % 4], col);
                }
                for (int i = 0; i < (int)c.walls[r].size(); i++) {
                    const WallRec& w = c.walls[r][i];
                    static const float red[3] = {1.0f, 0.3f, 0.25f}, dim[3] = {0.5f, 0.17f, 0.15f};
                    const float* col = pk[0] == 1 && pk[1] == r && pk[2] == i ? white : (w.attr & 0x8000) ? dim : red;
                    const float y = -kLevel * wall_level(r, w);
                    const float xs[4] = {(float)w.x, (float)w.x + w.sx, (float)w.x + w.sx, (float)w.x};
                    const float zs[4] = {(float)w.z, (float)w.z, (float)w.z + w.sz, (float)w.z + w.sz};
                    for (int k = 0; k < 4; k++) {
                        const int e = (k + 1) % 4;
                        seg(xs[k], y - 5, zs[k], xs[e], y - 5, zs[e], col);
                        seg(xs[k], y - kWallH, zs[k], xs[e], y - kWallH, zs[e], col);
                        seg(xs[k], y - 5, zs[k], xs[k], y - kWallH, zs[k], col);
                    }
                }
            }
    }
    coll_lines_key_ = lines_key(zones ? E.steps : E.coll, zones, pk);
}

// 08.11.2026 (S22c, PLAN_43 S7): the Room tab's Collision (floors, then walls; idx (wall << 20) | (row << 12) | i) and Footsteps
// (zones), named as the page's lists and the view's tooltip name them; a wall off - dim
void App::coll_rows(Loaded& L, bool zones, std::vector<DzRow>& out) {
    out.clear();
    ensure_edit(L);
    const RoomEdit& E = L.ed;
    if (zones) {
        for (int i = 0; i < nzones(E.steps); i++) {
            DzRow r;
            r.atom = i;
            r.title = strfmt(T("Zone %d: ", "Зона %d: "), i) + material_name(L.c, zone(E.steps, i)[17]);
            out.push_back(r);
        }
        return;
    }
    Collision c;
    if (!coll_of(E.coll, c)) return;
    for (int w = 0; w < 2; w++)
        for (int row = 0; row < 17; row++) {
            const int n = (int)(w ? c.walls[row].size() : c.floors[row].size());
            for (int i = 0; i < n; i++) {
                DzRow r;
                r.atom = (w << 20) | (row << 12) | i;
                const int lv = w ? wall_level(row, c.walls[row][i]) : std::max(0, row - 1);
                r.title = strfmt(w ? T("Wall %d", "Стена %d") : T("Floor %d", "Пол %d"), glob(c, w, row, i)) +
                          (lv > 0 ? strfmt(", level %d", lv) : std::string());
                r.dim = w && (c.walls[row][i].attr & 0x8000);
                out.push_back(r);
            }
        }
}

// the collision (floors in col, walls red, the ones off darker) or the footsteps zones (dim, by material) in the view of the room's
// other pages; the one under the mouse (or under the Room tab's row) in hcol
void App::coll_marks(Loaded& L, bool zones, int hov, const float* col, const float* hcol, std::vector<float>& out) {
    ensure_edit(L);
    const RoomEdit& E = L.ed;
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, const float* c) {
        out.insert(out.end(), {x0, y0, z0, c[0], c[1], c[2], x1, y1, z1, c[0], c[1], c[2]});
    };
    if (zones) {
        for (int i = 0; i < nzones(E.steps); i++) {
            const uint8_t* p = zone(E.steps, i);
            const float* m = mat_rgb(p[17]);
            const float d[3] = {m[0] * 0.55f, m[1] * 0.55f, m[2] * 0.55f};
            const float* c = i == hov ? hcol : d;
            const float y = zone_y(p);
            for (int k = 0; k < 4; k++) {
                const int e = (k + 1) % 4;
                seg(s16(p + k * 4), y, s16(p + k * 4 + 2), s16(p + e * 4), y, s16(p + e * 4 + 2), c);
            }
        }
        return;
    }
    Collision c;
    if (!coll_of(E.coll, c)) return;
    static const float red[3] = {0.55f, 0.2f, 0.17f}, off[3] = {0.3f, 0.11f, 0.1f};
    for (int r = 0; r < 17; r++) {
        for (int i = 0; i < (int)c.floors[r].size(); i++) {
            const FloorRec& f = c.floors[r][i];
            const float* k3 = ((r << 12) | i) == hov ? hcol : col;
            const float xs[4] = {(float)f.x, (float)f.x + f.sx, (float)f.x + f.sx, (float)f.x};
            const float zs[4] = {(float)f.z, (float)f.z, (float)f.z + f.sz, (float)f.z + f.sz};
            const float hs[4] = {(float)f.h[0], (float)f.h[1], (float)f.h[3], (float)f.h[2]};
            for (int k = 0; k < 4; k++) seg(xs[k], hs[k] - 5, zs[k], xs[(k + 1) % 4], hs[(k + 1) % 4] - 5, zs[(k + 1) % 4], k3);
        }
        for (int i = 0; i < (int)c.walls[r].size(); i++) {
            const WallRec& w = c.walls[r][i];
            const float* k3 = ((1 << 20) | (r << 12) | i) == hov ? hcol : (w.attr & 0x8000) ? off : red;
            const float y = -kLevel * wall_level(r, w);
            const float xs[4] = {(float)w.x, (float)w.x + w.sx, (float)w.x + w.sx, (float)w.x};
            const float zs[4] = {(float)w.z, (float)w.z, (float)w.z + w.sz, (float)w.z + w.sz};
            for (int k = 0; k < 4; k++) {
                const int e = (k + 1) % 4;
                seg(xs[k], y - 5, zs[k], xs[e], y - 5, zs[e], k3);
                seg(xs[k], y - kWallH, zs[k], xs[e], y - kWallH, zs[e], k3);
                seg(xs[k], y - 5, zs[k], xs[k], y - kWallH, zs[k], k3);
            }
        }
    }
}

// what of the collision (a floor, a wall) or of the footsteps (a zone) the view's point is on, the nearest one
bool App::coll_hit(Loaded& L, bool zones, float mx, float my, int& idx, std::vector<int>* all) {
    idx = -1;
    if (all) all->clear();
    ensure_edit(L);
    float o[3], d[3];
    int pk[3] = {-1, -1, -1};
    std::vector<std::pair<double, int>> met;
    if (!v3d_.ray(mx, my, o, d) || !ray_pick(L.ed.coll, L.ed.steps, zones, o, d, pk, all ? &met : nullptr)) return false;
    idx = zones ? pk[2] : (pk[0] << 20) | (pk[1] << 12) | pk[2];
    if (all) {   // 08.11.2026 (S22e): the nearest first (room_cycle)
        std::stable_sort(met.begin(), met.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first < b.first; });
        for (const auto& m : met) all->push_back(m.second);
    }
    return true;
}

// 08.11.2026 (S22g): the walls that are on, as the camera collision's Make automatically takes them: x0, the floor of its lowest
// level (Y down), z0, x1, the same, z1 (the game's walls are boxes of the floor plan; how high - the caller's)
void App::ccam_wall_boxes(Loaded& L, std::vector<std::array<float, 6>>& out) {
    out.clear();
    ensure_edit(L);
    Collision c;
    if (!coll_of(L.ed.coll, c)) return;
    for (int r = 0; r < 17; r++)
        for (const WallRec& w : c.walls[r]) {
            if ((w.attr & 0x8000) || w.sx < 1 || w.sz < 1) continue;
            const float y = -kLevel * wall_level(r, w);
            out.push_back({(float)w.x, y, (float)w.z, (float)w.x + w.sx, y, (float)w.z + w.sz});
        }
}

bool App::coll_mid(Loaded& L, bool zones, int idx, float g[3]) {
    ensure_edit(L);
    int pk[3] = {2, 0, idx};
    if (!zones) {
        pk[0] = idx >> 20;
        pk[1] = (idx >> 12) & 255;
        pk[2] = idx & 4095;
    }
    if (!handle_at(zones ? L.ed.steps : L.ed.coll, pk, 1, 0, g)) return false;
    if (pk[0] == 1) g[1] -= kWallH / 2;   // a wall: the middle of its box
    return true;
}

bool App::coll_viewport(const FileContent& c, bool hov, float x0, float y0, float vw, float vh) {
    Loaded* L = load(sel_.f);
    if (!L) return false;
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    ImGuiIO& io = ImGui::GetIO();
    coll_probes(*L);
    const bool zones = sel_.k == K_TRIGS;
    const Bytes& B = zones ? E.steps : E.coll;
    // the pick of another room or view, or gone (Undo): none
    if (coll_pick_f_ != c.file || (coll_pick_[0] == 2) != zones || !pick_ok(B, coll_pick_)) {
        coll_pick_[0] = coll_pick_[1] = coll_pick_[2] = -1;
        coll_drag_ = 0;
        if (manip_.busy()) manip_.reset();   // S1.3: its drag ends where the data is
    }
    coll_pick_f_ = c.file;
    // 08.11.2026 (S22d): a floor, a wall or a footstep zone another page's menu (or the Room tab's "+") asked for - added at its point
    // as this page's menu adds it, picked; a paste there - as this page's Paste here
    if (room_add_due(*L, sel_.k)) {
        RoomAdd a = room_add_;
        room_add_ = RoomAdd();
        room_add_mid(*L, a);
        for (int k = 0; k < 3; k++) add_at_[k] = a.at[k];
        add_floor_ = a.floor;
        if (a.what < 0) act_ask(a.act);
        else {
            int pk[3];
            const std::string r = coll_add_at(*L, a.id, a.at, snap_move_, coll_pick_, pk);
            if (r.empty()) memcpy(coll_pick_, pk, sizeof(pk));
            else say_no(E, r);
        }
    }
    if (lines_key(B, zones, coll_pick_) != coll_lines_key_) {
        std::vector<float> lines;
        coll_lines(*L, lines);
        v3d_.set_lines(lines);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    const float mx = io.MousePos.x - x0, my = io.MousePos.y - y0;
    auto pr = [&](const float g[3], ImVec2& o) {
        float sx, sy;
        if (!v3d_.project(g[0], g[1], g[2], sx, sy)) return false;
        o = ImVec2(x0 + sx, y0 + sy);
        return true;
    };
    const ImU32 dark = IM_COL32(10, 11, 14, 220), hot = IM_COL32(255, 220, 60, 255);
    const bool picked = coll_pick_[0] >= 0;
    // the handles of the pick: the middle, the corners, the edges, the knobs over a floor's corners (the one under the mouse
    // yellow). 02.11.2026 (item 23, S1.3): on the common tool - the nearest within 9 px as before (one prio: a knob over its
    // corner does not hide the corner); the drag from the press's bytes by the mouse's own move (drag_result, as before); Shift switches a
    // floor's drag to up and down and back while dragging, from where it is then (F7); Esc or a right press puts it back, no
    // step (F5)
    struct Handle { int t, n; ImVec2 s; ImVec2 base; };
    std::vector<Handle> hs;
    const ManipEnv env = manip_env(hov, x0, y0);
    ManipSpec spec;
    spec.pivot = false;
    if (picked)
        for (int t = 1; t <= 4; t++)
            for (int n = 0; n < (t == 1 ? 1 : 4); n++) {
                float g[3];
                Handle h{t, n, ImVec2(0, 0), ImVec2(0, 0)};
                if (!handle_at(B, coll_pick_, t, n, g) || !pr(g, h.s)) continue;
                if (t == 4) {
                    float gb[3] = {g[0], g[1] + kKnob, g[2]};
                    if (!pr(gb, h.base)) continue;
                }
                hs.push_back(h);
                ManipHandle mh;
                mh.id = t * 10 + n;
                for (int k = 0; k < 3; k++) mh.at[k] = g[k];
                mh.shape = 1;                 // round, 9 px (drawn below, as before)
                mh.r_px = 9;
                mh.snap = false;              // drag_result puts it on the step's grid
                mh.moves = t == 4 ? 2 : 3;    // a knob up and down; the rest on the plane of its height
                mh.prio = 40;                 // equal: the nearest wins, the first of equal (today's order, arch 2.2 row 13)
                mh.shift_up = t == 1 && coll_pick_[0] == 0;
                spec.handles.push_back(mh);
            }
    if (!manip_.busy()) coll_drag_back_.clear();   // s1_fix (E5): a drag's start only (a reset in a drag leaves none behind)
    const ManipOut mo = manip_.frame(env, spec, true);
    const int mact = manip_.busy() ? manip_.handle() : manip_.hot();
    int hh = -1;
    for (int i = 0; i < (int)hs.size(); i++)
        if (mact == MH_EXTRA + hs[i].t * 10 + hs[i].n) hh = i;
    const int probe_hot = manip_.hot() >= MH_EXTRA ? manip_.hot() - MH_EXTRA : 0;   // --manip-probe floor, wall
    coll_drag_ = manip_.busy() && mact >= MH_EXTRA ? (mact - MH_EXTRA) / 10 : 0;
    coll_drag_n_ = manip_.busy() && mact >= MH_EXTRA ? (mact - MH_EXTRA) % 10 : 0;
    const bool held = manip_.holds() || mo.handle != MH_NONE;   // the press is the tool's (this frame's let go or cancel too)
    if (manip_.eats_rmb()) fly_used_ = true;                     // F5: the right press that cancelled opens no menu when let go
    // the record under the mouse (outlined yellow, picked by a click)
    int under[3] = {-1, -1, -1};
    float o[3], d[3];
    const bool over = hov && hh < 0 && !held && v3d_.ray(mx, my, o, d) && ray_pick(E.coll, E.steps, zones, o, d, under);
    auto outline = [&](const int pk[3], ImU32 col, float th, bool fill) {
        float g[4][3];
        ImVec2 s[4];
        for (int k = 0; k < 4; k++) {
            // the four corners in order round (a rectangle: 0, 1, 3, 2)
            const int ck = pk[0] == 2 ? k : (k == 2 ? 3 : k == 3 ? 2 : k);
            if (!handle_at(B, pk, 2, ck, g[k]) || !pr(g[k], s[k])) return;
        }
        if (fill) {
            dl->AddTriangleFilled(s[0], s[1], s[2], (col & 0x00FFFFFF) | 0x28000000);
            dl->AddTriangleFilled(s[0], s[2], s[3], (col & 0x00FFFFFF) | 0x28000000);
        }
        dl->AddPolyline(s, 4, dark, ImDrawFlags_Closed, th + 2);
        dl->AddPolyline(s, 4, col, ImDrawFlags_Closed, th);
    };
    if (over && !(under[0] == coll_pick_[0] && under[1] == coll_pick_[1] && under[2] == coll_pick_[2])) outline(under, hot, 1.5f, false);
    if (picked) outline(coll_pick_, IM_COL32(255, 255, 255, 255), 2.0f, true);
    for (int i = 0; i < (int)hs.size(); i++) {
        const Handle& h = hs[i];
        const ImU32 col = i == hh ? hot : h.t == 4 ? IM_COL32(110, 210, 255, 255) : IM_COL32(255, 255, 255, 255);
        if (h.t == 1) {
            dl->AddCircleFilled(h.s, 8.0f, dark);
            dl->AddCircleFilled(h.s, 6.0f, col);
            dl->AddLine(ImVec2(h.s.x - 3, h.s.y), ImVec2(h.s.x + 3, h.s.y), dark, 1.5f);
            dl->AddLine(ImVec2(h.s.x, h.s.y - 3), ImVec2(h.s.x, h.s.y + 3), dark, 1.5f);
        } else if (h.t == 2) {
            dl->AddRectFilled(ImVec2(h.s.x - 6, h.s.y - 6), ImVec2(h.s.x + 6, h.s.y + 6), dark);
            dl->AddRectFilled(ImVec2(h.s.x - 4.5f, h.s.y - 4.5f), ImVec2(h.s.x + 4.5f, h.s.y + 4.5f), col);
        } else if (h.t == 3) {
            dl->AddRectFilled(ImVec2(h.s.x - 4.5f, h.s.y - 4.5f), ImVec2(h.s.x + 4.5f, h.s.y + 4.5f), dark);
            dl->AddRectFilled(ImVec2(h.s.x - 3, h.s.y - 3), ImVec2(h.s.x + 3, h.s.y + 3), col);
        } else {
            dl->AddLine(h.base, h.s, dark, 3.5f);
            dl->AddLine(h.base, h.s, col, 1.5f);
            dl->AddTriangleFilled(ImVec2(h.s.x, h.s.y - 8), ImVec2(h.s.x - 6.5f, h.s.y + 4), ImVec2(h.s.x + 6.5f, h.s.y + 4), dark);
            dl->AddTriangleFilled(ImVec2(h.s.x, h.s.y - 6), ImVec2(h.s.x - 4.5f, h.s.y + 3), ImVec2(h.s.x + 4.5f, h.s.y + 3), col);
        }
    }
    const bool took = held;
    std::string tip;
    Bytes& dst = zones ? E.steps : E.coll;
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.handle >= MH_EXTRA) {
        const int t = (mo.handle - MH_EXTRA) / 10, n = (mo.handle - MH_EXTRA) % 10;
        if (mo.phase == MP_BEGIN) coll_drag_from_ = coll_drag_back_ = B;
        if (mo.anchor) coll_drag_from_ = B;   // F7: Shift changed - on from the record as it is now
        const bool vert = mo.axis == 1;
        float g[3];
        if (mo.moved && handle_at(coll_drag_from_, coll_pick_, t, n, g)) {
            const float mv[3] = {vert ? 0.0f : mo.d[0], vert ? -mo.d[1] : 0.0f, vert ? 0.0f : mo.d[2]};   // up positive
            dst = drag_result(coll_drag_from_, coll_pick_, t, n, vert, mv, ImGui::GetIO().KeyCtrl ? 1 : snap_move_);   // (S22e) Ctrl: no step
            float g1[3];
            handle_at(dst, coll_pick_, t, n, g1);
            if (t == 4) tip = strfmt(T("Corner %d: height %+.2f m", "Угол %d: высота %+.2f м"), n + 1, (g[1] - g1[1]) / 1000);   // (4.2.22) metres
            else if (t == 1 || zones) tip = drag_move_text(g1[0] - g[0], g[1] - g1[1], g1[2] - g[2], vert ? 1 : -1);
            else {
                Collision cc;
                coll_of(dst, cc);
                const int sx = coll_pick_[0] ? cc.walls[coll_pick_[1]][coll_pick_[2]].sx : cc.floors[coll_pick_[1]][coll_pick_[2]].sx;
                const int sz = coll_pick_[0] ? cc.walls[coll_pick_[1]][coll_pick_[2]].sz : cc.floors[coll_pick_[1]][coll_pick_[2]].sz;
                tip = strfmt(T("Size %s x %s m", "Размер %s x %s м"), pos_num(sx, 's').c_str(), pos_num(sz, 's').c_str());   // (4.2.22) metres
            }
        }
    }
    if (mo.phase == MP_CANCEL && !coll_drag_back_.empty()) dst = coll_drag_back_;
    if (mo.phase == MP_END && mo.handle >= MH_EXTRA) {   // F2: the step named by the record (the middle moves it, the rest reshape)
        const bool move = (mo.handle - MH_EXTRA) / 10 == 1;
        int num = coll_pick_[2];
        Collision cc;
        if (coll_pick_[0] != 2 && coll_of(E.coll, cc)) num = glob(cc, coll_pick_[0], coll_pick_[1], coll_pick_[2]);
        const char* fmt = coll_pick_[0] == 2 ? (move ? T("Move Zone %d", "Сдвиг: Зона %d") : T("Reshape Zone %d", "Форма: Зона %d"))
                        : coll_pick_[0] == 1 ? (move ? T("Move Wall %d", "Сдвиг: Стена %d") : T("Reshape Wall %d", "Форма: Стена %d"))
                                             : (move ? T("Move Floor %d", "Сдвиг: Пол %d") : T("Reshape Floor %d", "Форма: Пол %d"));
        E.hist_next = strfmt(fmt, num);
    }
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) coll_drag_back_.clear();
    // a click (no drag) on a record picks it; 01.11.2026 (batch1, review: one rule for the room editors, as Pieces): on nothing -
    // none
    if (hov && !took && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 9 &&
        !cyc_.again) {   // (S22e) a click again on the spot: room_cycle's
        if (over) memcpy(coll_pick_, under, sizeof(under));
        else coll_pick_[0] = coll_pick_[1] = coll_pick_[2] = -1;
        coll_pick_f_ = c.file;
    }
    // 01.11.2026 (batch1, review: the menu's Delete took a pick made before, off screen): the right button let go over a record
    // (not after a flight or a pan) picks it first, as the other editors do; the menu names it
    if (over && !fly_used_ && !manip_.eats_rmb() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        memcpy(coll_pick_, under, sizeof(under));
        coll_pick_f_ = c.file;
    }
    // Delete, Esc (or the Edit menu's Delete, Pick none); F - look at the picked one
    const bool keys = (hov || panel_hov_) && !io.WantTextInput;
    const char act = act_req_;
    if (act == 'X' || act == 'N') act_req_ = 0;
    // 02.11.2026 (4.2 batch1 F10): Ctrl+C / X / V / D and the Edit menu's (the view's menu: Paste here), as the enemies'
    coll_clip_probe(*L, x0, y0, vw, vh);
    char ca = act == 'C' || act == 'U' || act == 'V' || act == 'D' || act == 'P' ? act : 0;
    if (ca) act_req_ = 0;
    else if (!io.WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && editor_keys()) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) ca = 'C';
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X)) ca = 'U';
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) ca = 'V';
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) ca = 'D';
    }
    if (ca && !held) coll_clip(*L, ca);
    if (coll_pick_[0] >= 0 && !held) {   // S1.3 (F5): not in a drag, nor the Esc that cancelled one
        if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) || act == 'X') coll_delete(*L);   // s1_fix: F1, not with Ctrl
        else if ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act == 'N') coll_pick_[0] = coll_pick_[1] = coll_pick_[2] = -1;
        else if (keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            float g[3], a[3], b[3];
            if (handle_at(B, coll_pick_, 1, 0, g) && handle_at(B, coll_pick_, 2, 0, a) && handle_at(B, coll_pick_, 2, 3, b)) {
                const float size = std::max(1500.0f, 1.6f * std::max(fabsf(b[0] - a[0]), fabsf(b[2] - a[2])));
                v3d_.focus(g[0], g[1], g[2], size);
                focus_done_ = true;
            }
        }
    }
    if (hov && tip.empty() && !held) {
        if (hh >= 0) {
            const int t = hs[hh].t;
            tip = t == 1 ? (coll_pick_[0] == 0 ? T("Drag: move. Shift: height", "Тянуть: сдвиг. Shift: вверх и вниз") : T("Drag: move", "Тянуть: сдвиг"))
                : t == 4 ? T("Drag: the height of this corner", "Тянуть: высота этого угла")
                : coll_pick_[0] == 2 ? T("Drag: reshape", "Тянуть: форма") : T("Drag: resize", "Тянуть: размер");
        } else if (over) {
            Collision cc;
            if (under[0] == 2) tip = strfmt(T("Zone %d: ", "Зона %d: "), under[2]) + material_name(c, zone(E.steps, under[2])[17]);
            else if (coll_of(E.coll, cc)) {
                const int g = glob(cc, under[0], under[1], under[2]);
                const int lv = under[0] ? wall_level(under[1], cc.walls[under[1]][under[2]]) : std::max(0, under[1] - 1);
                tip = strfmt(under[0] ? T("Wall %d, level %d", "Стена %d, этаж %d") : T("Floor %d, level %d", "Пол %d, этаж %d"), g, lv);
            }
        }
    }
    if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
    if (manip_) {   // 02.11.2026 (S1.3): --manip-probe floor, wall - the handles (t * 10 + n), read only
        std::vector<std::array<float, 3>> pts;
        for (const Handle& h : hs) pts.push_back({(float)(h.t * 10 + h.n), h.s.x - x0, h.s.y - y0});
        manip_seen_own(hov, x0, y0, vw, vh, probe_hot, coll_drag_ ? coll_drag_ * 10 + coll_drag_n_ : 0, pts, {}, nullptr);
    }
    dl->PopClipRect();
    return took;
}

// ---------------------------------------------------------------- add, delete
// 08.11.2026 (S22d, PLAN_43 S8): a floor and a wall (kind 8), a footstep zone (9), or what the page's own items do not add (-1: all
// three) at the point at - asked of its page (room_add_); flat: a group's list of the Room tab, else a view menu's rows (a floor and
// a wall under Collision)
void App::coll_add_items(Loaded& L, int kind, const float at[3], bool flat) {
    ensure_edit(L);
    const int level = level_of(at[1]);
    auto item = [&](int ck, const char* label) {
        const std::string why = coll_add_why(L, ck, level);
        if (ImGui::MenuItem(label, nullptr, false, why.empty())) {
            RoomAdd a;
            a.k = ck == 2 ? K_TRIGS : K_COLL;
            a.what = ck == 2 ? 9 : 8;
            a.id = ck;
            for (int k = 0; k < 3; k++) a.at[k] = at[k];
            room_add_ask(L, a);
        }
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
    };
    if (kind != 9 && L.c.room.coll.ok) {
        if (flat) {
            item(0, "Floor");
            item(1, "Wall");
        } else if (ImGui::BeginMenu("Collision")) {
            item(0, "Floor");
            item(1, "Wall");
            ImGui::EndMenu();
        }
    }
    if (kind != 8 && L.c.room.trig_off) item(2, "Footstep zone");
}

// 22.12.2026 (S187, room_add_row): Collision's Add [Floor][Wall], Footsteps' Add [Zone]: at the floor the view looks at, picked; what the
// room takes no more is off, with why
void App::coll_add_row(Loaded& L, bool zones) {
    ensure_edit(L);
    if (zones ? !L.c.room.trig_off : !L.c.room.coll.ok) return;
    RoomAdd a;
    a.mid = true;
    room_add_mid(L, a);
    a.mid = false;   // the point is known
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Add");
    auto one = [&](int ck, const char* label) {
        const std::string why = coll_add_why(L, ck, level_of(a.at[1]));
        ImGui::SameLine();
        ImGui::BeginDisabled(!why.empty());
        const bool hit = ImGui::Button(label);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", why.empty() ? "At the floor the view looks at (right click in the view: there)" : why.c_str());
        if (!hit) return;
        RoomAdd q = a;
        q.k = ck == 2 ? K_TRIGS : K_COLL;
        q.what = ck == 2 ? 9 : 8;
        q.id = ck;
        room_add_ask(L, q);
    };
    if (zones) one(2, "Zone###addrow9");
    else {
        one(0, "Floor###addrow80");
        one(1, "Wall###addrow81");
    }
}

// 08.11.2026 (S22d): Paste here of what the page's own items do not paste - a copy of another page's kind goes to its page
// (room_add_), pasted at the point as that page's Paste here does it (lines: as the Script's Ctrl+V)
void App::room_paste_item(Loaded& L, const float at[3], bool on_floor) {
    const json& cj = clip_get();
    if (!cj.is_object()) return;
    const std::string w = cj.value("what", std::string());
    const Kind k = w == "enemy" ? K_ENEMIES : w == "item" ? K_ITEMS : w == "lines" ? K_SCRIPT : w == "floor" || w == "wall" ? K_COLL : w == "zone" ? K_TRIGS : K_NONE;
    if (k == K_NONE || (k == sel_.k && k != K_SCRIPT)) return;   // the page's own Paste (the Script view's menu has none)
    std::string why;
    if (k == K_ENEMIES || k == K_ITEMS) why = add_why(L, k == K_ITEMS ? 1 : 0);
    else if (k != K_SCRIPT) {
        int row = 1;
        const int ck = clip_coll_kind(cj, &row);
        why = ck < 0 ? std::string("The copy does not read") : coll_add_why(L, ck, ck == 0 ? row - 1 : 0);
    }
    if (ImGui::MenuItem(("Paste here: " + cj.value("title", std::string()) + "###rapaste").c_str(), k == sel_.k ? "Ctrl+V" : nullptr, false, why.empty())) {
        RoomAdd a;
        a.k = k;
        a.act = k == K_SCRIPT ? 'V' : 'P';
        for (int i = 0; i < 3; i++) a.at[i] = at[i];
        a.floor = on_floor;
        room_add_ask(L, a);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !why.empty() ? why.c_str() : k == K_SCRIPT ? "After the line picked in Script, as its Ctrl+V" : "Its page opens with it picked");
}

void App::coll_menu(Loaded& L) {
    ensure_edit(L);
    const bool zones = sel_.k == K_TRIGS;
    const int level = level_of(add_at_[1]);
    auto item = [&](int kind, const char* label) {
        const std::string why = coll_add_why(L, kind, level);
        if (ImGui::MenuItem(label, nullptr, false, why.empty())) {
            int pk[3];
            const std::string r = coll_add_at(L, kind, add_at_, snap_move_, coll_pick_, pk);
            if (r.empty()) { memcpy(coll_pick_, pk, sizeof(pk)); coll_pick_f_ = L.c.file; }
            else say_no(L.ed, r);
        }
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
    };
    if (zones) item(2, T("Add footstep zone here", "Добавить зону шагов сюда"));
    else {
        item(0, T("Add floor here", "Добавить пол сюда"));
        item(1, T("Add wall here", "Добавить стену сюда"));
    }
    if (coll_pick_f_ == L.c.file && coll_pick_[0] >= 0) {
        const std::string why = coll_del_why(L);
        // 01.11.2026 (batch1): the item names it, by the panel's numbers
        Collision cc;
        const std::string what = coll_pick_[0] == 2 ? strfmt(T("Delete zone %d", "Удалить зону %d"), coll_pick_[2])
                               : !coll_of(L.ed.coll, cc) ? std::string(T("Delete the picked one", "Удалить выбранное"))
                               : strfmt(coll_pick_[0] ? T("Delete wall %d", "Удалить стену %d") : T("Delete floor %d", "Удалить пол %d"),
                                        glob(cc, coll_pick_[0], coll_pick_[1], coll_pick_[2]));
        if (ImGui::MenuItem((what + "###colldel").c_str(), "Del", false, why.empty())) coll_delete(L);
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
    }
    // 02.11.2026 (4.2 batch1 F10): as the Edit menu - the picked one copied, cut, duplicated; the clipboard's pasted here
    EditCan ec;
    ec.del = coll_pick_f_ == L.c.file && coll_pick_[0] >= 0 && coll_del_why(L).empty();
    coll_can(L, ec);
    auto off_why = [](bool on, const std::string& s) {
        if (!on && !s.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", s.c_str());
    };
    if (ec.copy) {
        if (ImGui::MenuItem(T("Cut", "Вырезать"), "Ctrl+X", false, ec.cut)) act_ask('U');
        off_why(ec.cut, coll_del_why(L));
        if (ImGui::MenuItem(T("Copy", "Копировать"), "Ctrl+C")) act_ask('C');
        if (ImGui::MenuItem(T("Duplicate", "Дублировать"), "Ctrl+D", false, ec.dup)) act_ask('D');
        off_why(ec.dup, ec.dup_note);
    }
    if (!ec.paste_title.empty() && (clip_coll_kind(clip_get()) == 2) == zones) {   // (S22d: the other one's - Paste here of the end)
        if (ImGui::MenuItem((T("Paste here: ", "Вставить сюда: ") + ec.paste_title + "###collpaste").c_str(), nullptr, false, ec.paste)) act_ask('P');
        off_why(ec.paste, ec.paste_note);
    }
    ImGui::Separator();
}

// 02.11.2026 (4.2 batch1 F10): what the Edit menu can do with the collision's records (as the enemies': Cut, Copy, Paste,
// Duplicate; the reasons of the ones that are off). c.del is the Delete's already
void App::coll_can(Loaded& L, EditCan& c) {
    const bool zones = sel_.k == K_TRIGS;
    const Bytes& B = zones ? L.ed.steps : L.ed.coll;
    const bool picked = coll_pick_f_ == L.c.file && coll_pick_[0] >= 0 && (coll_pick_[0] == 2) == zones && pick_ok(B, coll_pick_);
    const char* first = T("Pick one in the view first", "Сначала выбери в виде");
    c.copy = picked;
    c.cut = picked && c.del;
    c.copy_note = picked ? std::string() : std::string(first);
    const std::string add = picked ? coll_add_why(L, coll_pick_[0], coll_pick_[0] == 0 ? coll_pick_[1] - 1 : 0) : std::string(first);
    c.dup = picked && add.empty();
    c.dup_note = add;
    const json& cj = clip_get();
    int row = 1;
    const int k = clip_coll_kind(cj, &row);
    if (k < 0) return;   // the default words (nothing copied; something else)
    c.paste_title = cj.value("title", std::string());
    if ((k == 2) != zones) {
        c.paste_note = k == 2 ? T("A footstep zone pastes in Footsteps", "Зона шагов вставляется в виде «Звук шагов»") : T("A floor or a wall pastes in Collision", "Пол или стена вставляется в виде «Коллизия»");
        return;
    }
    c.paste_note = coll_add_why(L, k, k == 0 ? row - 1 : 0);
    c.paste = c.paste_note.empty();
}

// 02.11.2026 (4.2 batch1 F10): C / U the picked one onto the clipboard (U: and away, one step); D a copy of the picked one 600
// mm along X; V the clipboard's beside the copied one (each paste of the same copy 600 mm further on, a cut one back at its
// place first), of another room at the view's middle; P at the point of the view's menu (a floor to the height there). The new
// one goes to the end of its row as Add here puts it (a wall to the first row, the levels its row meant), picked; the numbers
// the script uses stay (coll_add_why)
void App::coll_clip(Loaded& L, char act) {
    RoomEdit& E = L.ed;
    const bool zones = sel_.k == K_TRIGS;
    const Bytes& B = zones ? E.steps : E.coll;
    const bool picked = coll_pick_f_ == L.c.file && coll_pick_[0] >= 0 && (coll_pick_[0] == 2) == zones && pick_ok(B, coll_pick_);
    Collision c;
    const bool has = coll_of(E.coll, c);
    if (!zones && !has) return;
    auto title_of = [&](const int pk[3]) {
        return pk[0] == 2 ? strfmt(T("Zone %d", "Зона %d"), pk[2]) : strfmt(pk[0] ? T("Wall %d", "Стена %d") : T("Floor %d", "Пол %d"), glob(c, pk[0], pk[1], pk[2]));
    };
    auto picked_json = [&]() {
        const int kind = coll_pick_[0], row = coll_pick_[1], i = coll_pick_[2];
        json j = {{"what", kind == 0 ? "floor" : kind == 1 ? "wall" : "zone"}, {"room", L.c.file->stem}, {"row", row}};
        j["rec"] = kind == 2 ? zone_json(zone(E.steps, i)) : kind ? wall_json(c.walls[row][i]) : floor_json(c.floors[row][i]);
        return j;
    };
    if (act == 'C' || act == 'U') {
        if (!picked) return;
        const std::string why = act == 'U' ? coll_del_why(L) : std::string();
        if (!why.empty()) { say_no(E, T("Not cut: ", "Не вырезано: ") + why); return; }
        json j = picked_json();
        if (act == 'U') j["cut"] = true;
        const std::string t = clip_put(j, title_of(coll_pick_));
        coll_paste_raw_ = clip_raw_;
        coll_paste_f_ = L.c.file;
        coll_paste_n_ = 0;
        if (act == 'C') E.msg = T("Copied: ", "Скопировано: ") + t;
        else {
            E.msg = T("Cut: ", "Вырезано: ") + t;
            E.hist_next = T("Cut ", "Вырезание: ") + t;   // 02.11.2026 (b2b_wording, finding 25): a noun in Russian
            coll_delete(L);
        }
        E.msg_seen.clear();
        return;
    }
    if (act != 'D' && act != 'V' && act != 'P') return;
    if (act == 'D' && !picked) return;
    const json j = act == 'D' ? picked_json() : clip_get();
    int row = 0;
    const int kind = clip_coll_kind(j, &row);
    const std::string title = act == 'D' ? title_of(coll_pick_) : j.value("title", std::string());
    if (kind < 0 || (kind == 2) != zones) {
        say_no(E, std::string(T("Not pasted: ", "Не вставлено: ")) + (kind < 0 ? T("the clipboard holds no floor, wall or zone", "в буфере нет пола, стены или зоны")
                                                                               : kind == 2 ? T("a footstep zone pastes in Footsteps", "зона шагов вставляется в виде «Звук шагов»")
                                                                                           : T("a floor or a wall pastes in Collision", "пол или стена вставляется в виде «Коллизия»")));
        return;
    }
    FloorRec f{};
    WallRec w{};
    uint8_t z[kZone] = {};
    float cx = 0, cz = 0, cy = 0;   // its middle (a floor: its mean height)
    if (kind == 0) {
        floor_of(j["rec"], f);
        cx = f.x + f.sx * 0.5f; cz = f.z + f.sz * 0.5f;
        cy = (f.h[0] + f.h[1] + f.h[2] + f.h[3]) * 0.25f;
    } else if (kind == 1) {
        wall_of(j["rec"], w);
        cx = w.x + w.sx * 0.5f; cz = w.z + w.sz * 0.5f;
        if (row > 0) { w.lvl_lo = (uint8_t)(row - 1); w.lvl_hi = (uint8_t)row; }   // a wall of one level's row: that level, in the first row
        row = 0;
    } else {
        zone_of(j["rec"], z);
        for (int k = 0; k < 4; k++) { cx += s16(z + k * 4) * 0.25f; cz += s16(z + k * 4 + 2) * 0.25f; }
    }
    // where it goes
    float dx = 0, dz = 0, dy = 0;
    bool counted = false;
    if (act == 'D') dx = 600;
    else if (act == 'P') {
        dx = snap_to(add_at_[0], snap_move_) - snap_to(cx, snap_move_);
        dz = snap_to(add_at_[2], snap_move_) - snap_to(cz, snap_move_);
        if (kind == 0) { dy = roundf(add_at_[1] - cy); row = std::clamp(level_of(add_at_[1]) + 1, 1, 16); }
        if (kind == 2) z[16] = (uint8_t)level_of(add_at_[1]);
    } else if (j.value("room", std::string()) == L.c.file->stem) {
        if (coll_paste_raw_ != clip_raw_ || coll_paste_f_ != L.c.file) { coll_paste_raw_ = clip_raw_; coll_paste_f_ = L.c.file; coll_paste_n_ = 0; }
        dx = 600.0f * (coll_paste_n_ + (j.value("cut", false) ? 0 : 1));
        counted = true;
    } else {
        float t[3];
        v3d_.target_mm(t);
        dx = snap_to(t[0], snap_move_) - snap_to(cx, snap_move_);
        dz = snap_to(t[2], snap_move_) - snap_to(cz, snap_move_);
    }
    const std::string why = coll_add_why(L, kind, kind == 0 ? row - 1 : 0);
    if (!why.empty()) {
        say_no(E, (act == 'D' ? T("Not duplicated: ", "Не дублировано: ") : T("Not pasted: ", "Не вставлено: ")) + why);
        return;
    }
    const int ix = (int)lroundf(dx), iz = (int)lroundf(dz), iy = (int)lroundf(dy);
    int pk[3] = {kind, row, 0};
    if (kind == 2) {
        for (int k = 0; k < 4; k++) {
            put16(z + k * 4, (uint16_t)c16(s16(z + k * 4) + ix));
            put16(z + k * 4 + 2, (uint16_t)c16(s16(z + k * 4 + 2) + iz));
        }
        pk[2] = nzones(E.steps);
        E.steps.insert(E.steps.end(), z, z + kZone);
    } else {
        if (kind == 0) {
            f.x = c16(f.x + ix); f.z = c16(f.z + iz);
            for (int k = 0; k < 4; k++) f.h[k] = c16(f.h[k] + iy);   // (P) its mean height to the point's
            c.floors[row].push_back(f);
            pk[2] = (int)c.floors[row].size() - 1;
        } else {
            w.x = c16(w.x + ix); w.z = c16(w.z + iz);
            c.walls[0].push_back(w);
            pk[2] = (int)c.walls[0].size() - 1;
        }
        E.coll = build_collision(c);
    }
    if (counted) coll_paste_n_++;
    memcpy(coll_pick_, pk, sizeof(pk));
    coll_pick_f_ = L.c.file;
    if (act == 'D') E.hist_next = T("Duplicate ", "Дублирование: ") + title;   // 02.11.2026 (b2b_wording, finding 25): nouns in Russian
    else {
        E.msg = T("Pasted: ", "Вставлено: ") + title;
        E.hist_next = T("Paste ", "Вставка: ") + title;
        E.msg_seen.clear();
    }
}

// 02.11.2026 (4.2 batch1 F10): --coll-clip-probe - in Collision the first floor picked, Ctrl+C and Ctrl+V by ImGui's own input
// (the copy 600 mm along X, its other numbers the same), Ctrl+D (the next one 600 mm on), the first wall by the Edit menu's
// Copy and Paste, then Ctrl+Z for each step: the section as at the start; in Footsteps zone 0 the same (<shot>.collclip.txt).
// At the end the first one picked again and the view's menu open at the middle for the shot. The person's clipboard is not
// touched (clip_put, clip_get)
void App::coll_clip_feed() {
    const int s = coll_clip_probe_;
    if (s != 3 && s != 5 && s != 7 && s != 11 && s != 12 && s != 13 && s != 14) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - coll_clip_at_;
    const ImGuiKey key = s == 3 ? ImGuiKey_C : s == 5 ? ImGuiKey_V : s == 7 ? ImGuiKey_D : ImGuiKey_Z;
    if (f >= 1 && f <= 8) io.AddMousePosEvent(coll_clip_xy_[0], coll_clip_xy_[1]);
    if (f == 2) io.AddKeyEvent(ImGuiMod_Ctrl, true);
    if (f == 3) io.AddKeyEvent(key, true);
    if (f == 4) io.AddKeyEvent(key, false);
    if (f == 5) io.AddKeyEvent(ImGuiMod_Ctrl, false);
}

void App::coll_clip_probe(Loaded& L, float x0, float y0, float vw, float vh) {
    if (coll_clip_probe_ <= 0 || coll_clip_probe_ >= 100) return;
    static Bytes orig;
    static std::string log;
    static int undo0 = 0;
    static int pk0[3] = {-1, -1, -1};
    RoomEdit& E = L.ed;
    const bool zones = sel_.k == K_TRIGS;
    Bytes& B = zones ? E.steps : E.coll;
    const int f = frame_no - coll_clip_at_;
    auto rec_text = [&](const int pk[3]) -> std::string {
        if (!pick_ok(B, pk)) return "-";
        if (pk[0] == 2) {
            const uint8_t* p = zone(B, pk[2]);
            return strfmt("corners %d,%d %d,%d %d,%d %d,%d level %d material %d", s16(p), s16(p + 2), s16(p + 4), s16(p + 6), s16(p + 8), s16(p + 10), s16(p + 12),
                          s16(p + 14), p[16], p[17]);
        }
        Collision c;
        coll_of(B, c);
        if (pk[0] == 1) {
            const WallRec& w = c.walls[pk[1]][pk[2]];
            return strfmt("wall %d (row %d): x %d z %d size %d %d levels %d-%d attr %04X type %d", glob(c, 1, pk[1], pk[2]), pk[1], w.x, w.z, w.sx, w.sz, w.lvl_lo,
                          w.lvl_hi, w.attr, w.type);
        }
        const FloorRec& fl = c.floors[pk[1]][pk[2]];
        return strfmt("floor %d (row %d): x %d z %d size %d %d heights %d %d %d %d type %d flags %d", glob(c, 0, pk[1], pk[2]), pk[1], fl.x, fl.z, fl.sx, fl.sz,
                      fl.h[0], fl.h[1], fl.h[2], fl.h[3], fl.type, fl.flags);
    };
    auto can_text = [&]() {
        const EditCan c = edit_can();
        return strfmt("Edit menu: Cut %s, Copy %s, Paste %s%s, Duplicate %s%s, Delete %s", c.cut ? "on" : "off", c.copy ? "on" : "off", c.paste ? "on" : "off",
                      c.paste ? (" (" + c.paste_title + ")").c_str() : (" (" + c.paste_note + ")").c_str(), c.dup ? "on" : "off",
                      c.dup ? "" : (" (" + c.dup_note + ")").c_str(), c.del ? "on" : "off");
    };
    auto next = [&]() { coll_clip_probe_++; coll_clip_at_ = frame_no; };
    switch (coll_clip_probe_) {
    case 1: {   // the first record picked
        if (frame_no < std::max(60, shot_after - 400)) return;
        orig = B;
        undo0 = (int)E.undo.size();
        int pk[3] = {-1, -1, -1};
        if (zones) { if (nzones(B)) { pk[0] = 2; pk[1] = 0; pk[2] = 0; } }
        else {
            Collision c;
            if (coll_of(B, c))
                for (int r = 0; r < 17 && pk[0] < 0; r++)
                    if (!c.floors[r].empty()) { pk[0] = 0; pk[1] = r; pk[2] = 0; }
        }
        log = strfmt("%s %s: %d bytes\n", L.c.file->stem.c_str(), zones ? "Footsteps" : "Collision", (int)B.size());
        if (pk[0] < 0) { log += "nothing to copy\n"; write_text(u8path(shot_path + ".collclip.txt"), log); coll_clip_probe_ = 100; return; }
        memcpy(coll_pick_, pk, sizeof(pk));
        coll_pick_f_ = L.c.file;
        coll_clip_xy_[0] = x0 + vw * 0.5f;
        coll_clip_xy_[1] = y0 + vh * 0.5f;
        log += "picked: " + rec_text(pk) + "\n";
        memcpy(pk0, pk, sizeof(pk));
        next();
        return;
    }
    case 2:
        if (f < 3) return;
        log += can_text() + "\n";
        next();
        return;
    case 3: case 5: case 7: case 9: case 10: {   // a key (coll_clip_feed) or the menu's act, then what it did
        if (coll_clip_probe_ == 9 && f == 1) { act_ask('C'); return; }
        if (coll_clip_probe_ == 10 && f == 1) { act_ask('V'); return; }
        if (f < 12) return;
        const char* what = coll_clip_probe_ == 3 ? "Ctrl+C" : coll_clip_probe_ == 5 ? "Ctrl+V" : coll_clip_probe_ == 7 ? "Ctrl+D" : coll_clip_probe_ == 9 ? "Edit menu Copy" : "Edit menu Paste";
        log += strfmt("%s: %s; picked %s; %d bytes; undo steps %d%s%s\n", what, E.msg.c_str(), rec_text(coll_pick_).c_str(), (int)B.size(), (int)E.undo.size(),
                      E.undo.empty() ? "" : ", step name: ", E.undo.empty() ? "" : E.undo.back().what.c_str());
        if (coll_clip_probe_ == 3) log += "clipboard (the Studio's, not the system's): " + clip_raw_.substr(0, 200) + "\n";
        if (coll_clip_probe_ == 7 && !zones) {   // the first wall picked for the menu's Copy and Paste
            Collision c;
            if (coll_of(B, c)) for (int r = 0; r < 17; r++) if (!c.walls[r].empty()) { coll_pick_[0] = 1; coll_pick_[1] = r; coll_pick_[2] = 0; break; }
            log += "picked: " + rec_text(coll_pick_) + "\n";
            coll_clip_probe_ = 8;
        } else if (coll_clip_probe_ == 7) coll_clip_probe_ = 10;   // the zones: no wall step
        next();
        return;
    }
    case 11: case 12: case 13: case 14:   // Ctrl+Z until the check's steps are undone (Collision three, Footsteps two)
        if (f < 12) return;
        if (coll_clip_probe_ < (zones ? 13 : 14) && (int)E.undo.size() > undo0) { next(); return; }
        log += strfmt("Ctrl+Z x%d: undo steps %d (at the start %d); %d bytes; the section as at the start: %s\n", coll_clip_probe_ - 10, (int)E.undo.size(), undo0,
                      (int)B.size(), B == orig ? "yes" : "NO");
        memcpy(coll_pick_, pk0, sizeof(pk0));   // the first one picked again; for the shot the view's menu at its middle (--pick-menu's way)
        log += "picked again: " + rec_text(pk0) + "; " + can_text() + "\n";
        write_text(u8path(shot_path + ".collclip.txt"), log);
        pick_menu_ = true;
        pick_probe_xy_[0] = pick_probe_xy_[1] = -1;
        coll_clip_probe_ = 100;
        return;
    default:
        next();
    }
}

std::string App::coll_del_why(Loaded& L) {
    const int kind = coll_pick_[0], row = coll_pick_[1], i = coll_pick_[2];
    if (coll_pick_f_ != L.c.file || kind < 0) return T("Pick one in the view first", "Сначала выбери в виде");
    const CollRefs& rf = coll_refs(L);
    if (!rf.ok) return T("The room's script does not read: what it uses by number is not known", "Скрипт комнаты не читается: что он использует по номеру, неизвестно");
    if (kind == 2)
        return rf.zone_max >= i ? strfmt(T("The script changes zone %d by number: deleting this one would shift it", "Скрипт меняет зону %d по номеру: удаление этой сдвинуло бы её"), rf.zone_max)
                                : std::string();
    Collision c;
    if (!coll_of(L.ed.coll, c)) return T("This room has no collision", "В этой комнате нет коллизии");
    if (kind == 0) {
        const int m = floor_ref(rf, c);
        if (m >= glob(c, 0, row, i))
            return strfmt(T("The script uses floor %d by number: deleting this one would shift it", "Скрипт использует пол %d по номеру: удаление этого сдвинуло бы его"), m);
        return std::string();
    }
    if (rf.wall_max >= glob(c, 1, row, i))
        return strfmt(T("The script switches wall %d by number: deleting this one would shift it. Turn it off instead", "Скрипт переключает стену %d по номеру: удаление этой сдвинуло бы её. Лучше выключи её"), rf.wall_max);
    return std::string();
}

bool App::coll_delete(Loaded& L) {
    RoomEdit& E = L.ed;
    if (coll_pick_f_ != L.c.file || coll_pick_[0] < 0 || !pick_ok(coll_pick_[0] == 2 ? E.steps : E.coll, coll_pick_)) return false;
    const std::string why = coll_del_why(L);
    if (!why.empty()) { say_no(E, why); return false; }
    if (coll_pick_[0] == 2) E.steps.erase(E.steps.begin() + (size_t)coll_pick_[2] * kZone, E.steps.begin() + (size_t)(coll_pick_[2] + 1) * kZone);
    else {
        Collision c;
        coll_of(E.coll, c);
        if (coll_pick_[0] == 0) c.floors[coll_pick_[1]].erase(c.floors[coll_pick_[1]].begin() + coll_pick_[2]);
        else c.walls[coll_pick_[1]].erase(c.walls[coll_pick_[1]].begin() + coll_pick_[2]);
        E.coll = build_collision(c);
    }
    coll_pick_[0] = coll_pick_[1] = coll_pick_[2] = -1;
    coll_drag_ = 0;
    return true;
}

// 16.11.2026 (S72, the player on the audit's item 15: "there is the collision, its editing already. What the function Bake
// collision is I do not know. Probably remove it"): Bake collision is gone - its row of the panel (the button and the state
// beside it), its file's path and write, its probe (--coll-bake-probe). It wrote the edits as RoomBake\collision\STxxx.json,
// a file no game reads (the game's step G5 was never made); the collision reaches the game by Save - a part of the room's
// file in the mod. The file's format stays in roombake.cpp (collision_bake, collision_bake_apply) with the CLI's check of it;
// the rooms' mark "collision" (ui_yours.cpp) still shows a file an older studio left

// ---------------------------------------------------------------- the panel
void App::coll_panel(Loaded& L) {
    RoomEdit& E = L.ed;
    const bool zones = sel_.k == K_TRIGS;
    edit_bar(L, zones ? 6 : 5, zones ? E.dirty_steps : E.dirty_coll);
    // 08.11.2026 (S19, D5): the one hint line of every view (move_hint) at the top of the panel, the (?) in the same groups
    if (zones)
        hint_line(T(move_hint(false, false, "Corners: shape", "add here").c_str(), "Щелчок выбирает зону, тяни её ручки"),
                  T("Pick: click a zone; Esc: none\n\n"
                    "Move: drag its middle; a corner or an edge: reshape\nIn a drag: Ctrl - no step; Esc or right click - back\nDelete: delete the picked one\n\n"
                    "View: F looks at it\n\n"
                    "Right click: add a zone there\n\n"
                    "Regina's steps take the material of the first zone of her level that holds her; outside all zones - material 0.",
                    "Щелчок по зоне в виде: выбрать.\nТянуть середину: сдвиг. Угол или край: форма.\nПри перетаскивании: Esc или правый щелчок - отмена.\n"
                    "Правый щелчок в виде: добавить зону туда.\n"
                    "Delete: удалить выбранную. Esc: снять выбор. F: показать её.\n"
                    "Шаги Регины берут материал первой зоны её этажа, в которой она стоит; вне всех зон - материал 0."));
    else
        hint_line(T(move_hint(true, false, "Corners: size", "add here").c_str(), "Щелчок выбирает пол или стену, тяни ручки"),
                  T("Pick: click a floor or a wall; Esc: none\n\n"
                    "Move: drag its middle; Shift in a drag: height (a floor)\n"
                    "A corner or an edge: resize; the blue knobs over a floor's corners: that corner's height\n"
                    "In a drag: Ctrl - no step; Esc or right click - back; the step of the drags: the corner of the view\nDelete: delete the picked one\n\n"
                    "View: F looks at it\n\n"
                    "Right click: add a floor or a wall there",
                    "Щелчок по полу или стене в виде: выбрать.\nТянуть середину: сдвиг (Shift на полу: вверх и вниз).\n"
                    "Угол или край: размер. Синие ручки над углами пола: высота этого угла.\n"
                    "При перетаскивании: Esc или правый щелчок - отмена.\n"
                    "Правый щелчок в виде: добавить туда пол или стену.\nDelete: удалить выбранное. Esc: снять выбор. F: показать.\n"
                    "Шаг перетаскивания: в углу вида."));
    room_add_row(L, zones ? 9 : 8);   // (S187)
    if (!zones) game_reads_line(2);   // 16.11.2026 (S72): Bake collision's row is gone; how this page reaches the game
    if (!zones) croom_row(L);       // 12.11.2026 (S44): Walls from your room...
    ImGui::Separator();
    const bool mine = coll_pick_f_ == L.c.file;
    auto is_pick = [&](int kind, int row, int i) { return mine && coll_pick_[0] == kind && coll_pick_[1] == row && coll_pick_[2] == i; };
    auto pick = [&](int kind, int row, int i) {
        coll_pick_[0] = kind; coll_pick_[1] = row; coll_pick_[2] = i;
        coll_pick_f_ = L.c.file;
    };
    auto look = [&](const Bytes& b, const int pk[3]) {   // a double click: the view at it
        float g[3], a[3], e[3];
        if (handle_at(b, pk, 1, 0, g) && handle_at(b, pk, 2, 0, a) && handle_at(b, pk, 2, 3, e))
            v3d_.focus(g[0], g[1], g[2], std::max(1500.0f, 1.6f * std::max(fabsf(e[0] - a[0]), fabsf(e[2] - a[2]))));
    };
    auto del_button = [&]() {   // true - deleted (01.11.2026, batch1)
        const std::string why = coll_del_why(L);
        bool gone = false;
        ImGui::BeginDisabled(!why.empty());
        if (ImGui::SmallButton(T("Delete", "Удалить"))) gone = coll_delete(L);
        ImGui::EndDisabled();
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
        return gone;
    };
    auto tip = [](const char* s) { if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s); };
    if (zones) {
        const int n = nzones(E.steps);
        if (!L.c.room.trig_off) { ImGui::TextDisabled("%s", T("This room has no footstep zones section", "В этой комнате нет раздела зон шагов")); return; }
        if (steps_snd_probe_ == 1) {   // checks (02.11.2026, 4.2 rest, F15): each material's step sounds, then zone 0 picked for the shot
            steps_snd_probe_ = 2;
            std::string rep = strfmt("%s: step sounds by material (02.11.2026, 4.2 rest, F15)\n", L.c.file->stem.c_str());
            int per[256] = {0};
            for (int i = 0; i < n; i++) per[zone(E.steps, i)[17]]++;
            for (int m = 0; m < 8; m++) {
                rep += strfmt("material %d (zones %d) \"%s\":", m, per[m], material_name(L.c, m).c_str());
                for (int foot = 0; foot < 2; foot++) {
                    const StepSound ss = step_sound(L.c, m, foot);
                    rep += strfmt(" | sound %02X entry %02X %02X %02X %02X", ss.id, ss.e[0], ss.e[1], ss.e[2], ss.e[3]);
                    if (ss.why.empty()) {
                        const VabSample& smp = L.c.banks[ss.bank].vab.samples[ss.sample];
                        const int rate = sample_rate_for(smp, true);
                        rep += strfmt(": slot %d, program %d, tone %d -> bank %d (SPU %05X), sample %d (addr %04X), %d Hz, %.2f s", ss.slot, ss.prog, ss.tone, ss.bank,
                                      (unsigned)L.c.banks[ss.bank].vab.dest, ss.sample, (unsigned)smp.addr, rate, smp.pcm.size() / (double)std::max(1, rate));
                    } else rep += ": " + ss.why;
                }
                rep += "\n";
            }
            if (n > 0) pick(2, 0, 0);
            if (!shot_path.empty()) write_text(u8path(shot_path + ".steps_sound.txt"), rep);
        }
        ImGui::TextDisabled(T("Zones: %d", "Зон: %d"), n);
        if (!n) ImGui::TextDisabled("%s", T("Right click in the view: add one", "Правый щелчок в виде: добавить"));
        for (int i = 0; i < n; i++) {
            ImGui::PushID(i);
            const bool sel = is_pick(2, 0, i);
            const uint8_t* p0 = zone(E.steps, i);
            const float q = ImGui::GetFontSize() * 0.8f;
            const float* rgb = mat_rgb(p0[17]);
            ImGui::ColorButton("##m", ImVec4(rgb[0], rgb[1], rgb[2], 1), ImGuiColorEditFlags_NoTooltip, ImVec2(q, q));
            ImGui::SameLine();
            // 01.11.2026 (batch1, review: rows of only "Zone N"): its material in the row
            // 08.11.2026 (S16, D6): the material by the name of its sound, its number in the tooltip
            if (ImGui::Selectable(strfmt(T("Zone %d: %s###z", "Зона %d: %s###z"), i, material_name(L.c, p0[17]).c_str()).c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
                pick(2, 0, i);
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) look(E.steps, coll_pick_);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", strfmt(T("Material %d, level %d", "Материал %d, этаж %d"), p0[17], p0[16]).c_str());
            bool gone = false;
            if (sel) {
                ImGui::Indent();
                Bytes b = E.steps;
                uint8_t* p = zone(b, i);
                int m = p[17];
                // 02.11.2026 (4.2 rest, F15): narrower by the Play button after it, so the row fits the panel (b2b fixes: the studio's
                // preview button, ">" 40 px wide)
                ImGui::SetNextItemWidth(std::max(ImGui::GetFontSize() * 6.0f, ImGui::CalcItemWidth() - 40 - ImGui::GetStyle().ItemSpacing.x));
                if (ImGui::BeginCombo(T("Material###zm", "Материал###zm"), material_name(L.c, m).c_str())) {
                    for (int k = 0; k < 8; k++)
                        if (ImGui::Selectable(strfmt("%d  %s", k, material_name(L.c, k).c_str()).c_str(), k == m)) p[17] = (uint8_t)k;
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip(T("Material %d: Regina's steps on it play sounds %02X and %02X", "Материал %d: шаги Регины на ней - звуки %02X и %02X"), m,
                                      (0xB0 + 2 * m) & 255, (0xB1 + 2 * m) & 255);
                {   // 02.11.2026 (4.2 rest, F15): the step's sound through the sample player, each click the other foot (as she walks)
                    StepSound ss = step_sound(L.c, m, steps_foot_);
                    if (!ss.why.empty()) {
                        const StepSound other = step_sound(L.c, m, steps_foot_ ^ 1);
                        if (other.why.empty()) ss = other;
                    }
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!ss.why.empty());
                    if (ImGui::Button(">###zplay", ImVec2(40, 0))) {
                        const VabSample& smp = L.c.banks[ss.bank].vab.samples[ss.sample];
                        audio_.play(smp.pcm, 1, sample_rate_for(smp, true));
                        steps_foot_ = (ss.id & 1) ^ 1;
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", ss.why.empty() ? strfmt(T("Listen in the studio; each click plays the other foot\nSound %02X: bank %d, sample %d of this room",
                                                                          "Послушать в студии; каждый щелчок - другая нога\nЗвук %02X: банк %d, сэмпл %d этой комнаты"), ss.id,
                                                                        ss.bank, ss.sample).c_str()
                                                               : ss.why.c_str());
                }
                int lv = p[16];
                if (ImGui::InputInt(T("Level###zl", "Этаж###zl"), &lv)) p[16] = (uint8_t)std::clamp(lv, 0, 255);
                tip(T("The floor level it is on: only steps on that level take it", "Этаж, на котором она лежит: её берут только шаги на этом этаже"));
                if (units_probe_ > 0 && units_probe_ < 100) ImGui::SetNextItemOpen(true);   // 02.11.2026 (4.2.22): --units-probe types here
                if (ImGui::TreeNode(T("More###zmore", "Ещё###zmore"))) {
                    for (int k = 0; k < 4; k++) {
                        int xz[2] = {s16(p + k * 4), s16(p + k * 4 + 2)};
                        // 02.11.2026 (4.2.22): the one position field - metres (the bytes stay the game's mm)
                        if (pos_field(strfmt(T("Corner %d###zc%d", "Угол %d###zc%d"), k + 1, k).c_str(), xz, "xz")) {
                            put16(p + k * 4, (uint16_t)c16(xz[0]));
                            put16(p + k * 4 + 2, (uint16_t)c16(xz[1]));
                        }
                    }
                    int mv = p[17], ex[2] = {p[18], p[19]};
                    if (ImGui::InputInt(T("Material number###zmn", "Номер материала###zmn"), &mv)) p[17] = (uint8_t)std::clamp(mv, 0, 255);
                    if (ImGui::InputInt2(T("Bytes 18, 19###zb", "Байты 18, 19###zb"), ex)) { p[18] = (uint8_t)std::clamp(ex[0], 0, 255); p[19] = (uint8_t)std::clamp(ex[1], 0, 255); }
                    tip(T("Not read by the game (0 on the disc)", "Игра их не читает (на диске 0)"));
                    ImGui::TextDisabled("%s", T("Corners X, Z in the game's order round", "Углы X, Z по кругу, как у игры"));
                    ImGui::TreePop();
                }
                // 01.11.2026 (batch1, review: the copy from before the delete was written back - the button deleted nothing):
                // deleted - nothing written back, and the rows after it (moved up, one fewer) next frame
                gone = del_button();
                if (!gone && b != E.steps) E.steps = std::move(b);
                ImGui::Unindent();
            }
            ImGui::PopID();
            if (gone) break;
        }
        return;
    }
    Collision c;
    if (!coll_of(E.coll, c)) { ImGui::TextDisabled("%s", T("This room has no collision", "В этой комнате нет коллизии")); return; }
    int nf = 0, nw = 0;
    for (int r = 0; r < 17; r++) { nf += (int)c.floors[r].size(); nw += (int)c.walls[r].size(); }
    bool changed = false;
    auto rect_fields = [&](int16_t& x, int16_t& z, uint16_t& sx, uint16_t& sz, const char* id) {
        int pos[2] = {x, z}, size[2] = {sx, sz};
        ImGui::PushID(id);
        // 02.11.2026 (4.2.22): the one position field - metres (the records stay the game's mm)
        if (pos_field(T("Position", "Место"), pos, "xz", -32768, 32767, T("X, Z of its first corner", "X, Z первого угла"))) { x = c16(pos[0]); z = c16(pos[1]); changed = true; }
        if (pos_field(T("Size", "Размер"), size, "ss", 0, 65535, T("Along X, along Z", "По X, по Z"))) { sx = (uint16_t)std::clamp(size[0], 0, 65535); sz = (uint16_t)std::clamp(size[1], 0, 65535); changed = true; }
        ImGui::PopID();
    };
    if (section_header(strfmt(T("Floors (%d)###cfl", "Полы (%d)###cfl"), nf).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (!nf) ImGui::TextDisabled("%s", T("Right click in the view: add one", "Правый щелчок в виде: добавить"));
        int g = 0;
        for (int r = 0; r < 17; r++)
            for (int i = 0; i < (int)c.floors[r].size(); i++, g++) {
                ImGui::PushID(g);
                const bool sel = is_pick(0, r, i);
                if (ImGui::Selectable(strfmt(T("Floor %d###f", "Пол %d###f"), g).c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
                    pick(0, r, i);
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) look(E.coll, coll_pick_);
                }
                ImGui::SameLine();
                ImGui::TextDisabled(T("level %d", "этаж %d"), std::max(0, r - 1));
                if (sel) {
                    ImGui::Indent();
                    FloorRec& f = c.floors[r][i];
                    rect_fields(f.x, f.z, f.sx, f.sz, "fr");
                    int h[4] = {f.h[0], f.h[1], f.h[2], f.h[3]};
                    // 02.11.2026 (4.2.22): the one position field - metres, up positive (the record stays mm, Y down)
                    if (pos_field(T("Heights###fh", "Высоты###fh"), h, "yyyy", -32768, 32767,
                                  T("Of the corners x z, x+ z, x z+, x+ z+; up is plus", "Углов x z, x+ z, x z+, x+ z+; вверх - плюс"))) {
                        for (int k = 0; k < 4; k++) f.h[k] = c16(h[k]);
                        changed = true;
                    }
                    if (ImGui::TreeNode(T("More###fmore", "Ещё###fmore"))) {
                        int t = f.type, fl = f.flags;
                        if (ImGui::InputInt(T("Shape###ft", "Форма###ft"), &t)) { f.type = (uint8_t)std::clamp(t, 0, 255); changed = true; }
                        tip(T("0 rectangle (most), 1 circle (radius = size x), 2..6 triangles", "0 прямоугольник (почти все), 1 круг (радиус = размер по x), 2..6 треугольники"));
                        if (ImGui::InputInt(T("Flags###ff", "Флаги###ff"), &fl)) { f.flags = (uint8_t)std::clamp(fl, 0, 255); changed = true; }
                        tip(T("Bit 0x80: off for the floor test (the script switches it, 0x6C)", "Бит 0x80: выключен для проверки пола (скрипт переключает, 0x6C)"));
                        ImGui::TextDisabled(T("Row %d of the collision, record %d in it", "Строка %d коллизии, запись %d в ней"), r, i);
                        ImGui::TreePop();
                    }
                    if (del_button()) changed = false;   // (batch1) deleted: the copy is not written back
                    ImGui::Unindent();
                }
                ImGui::PopID();
            }
    }
    if (section_header(strfmt(T("Walls (%d)###cwl", "Стены (%d)###cwl"), nw).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (!nw) ImGui::TextDisabled("%s", T("Right click in the view: add one", "Правый щелчок в виде: добавить"));
        int g = 0;
        for (int r = 0; r < 17; r++)
            for (int i = 0; i < (int)c.walls[r].size(); i++, g++) {
                ImGui::PushID(1000 + g);
                const bool sel = is_pick(1, r, i);
                WallRec& w = c.walls[r][i];
                if (ImGui::Selectable(strfmt(T("Wall %d###w", "Стена %d###w"), g).c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
                    pick(1, r, i);
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) look(E.coll, coll_pick_);
                }
                ImGui::SameLine();
                if (w.attr & 0x8000) ImGui::TextDisabled("%s", T("off", "выкл."));
                else if (r > 0) ImGui::TextDisabled(T("level %d", "этаж %d"), r - 1);
                else if (w.lvl_hi == 0) ImGui::TextDisabled(w.lvl_lo ? T("levels %d+", "этажи %d+") : T("all levels", "все этажи"), w.lvl_lo);
                else ImGui::TextDisabled(T("levels %d-%d", "этажи %d-%d"), w.lvl_lo, w.lvl_hi - 1);
                if (sel) {
                    ImGui::Indent();
                    rect_fields(w.x, w.z, w.sx, w.sz, "wr");
                    if (r == 0) {
                        int lv[2] = {w.lvl_lo, w.lvl_hi};
                        if (ImGui::InputInt2(T("Levels###wl", "Этажи###wl"), lv)) { w.lvl_lo = (uint8_t)std::clamp(lv[0], 0, 255); w.lvl_hi = (uint8_t)std::clamp(lv[1], 0, 255); changed = true; }
                        tip(T("From, to: it stands on the levels from..to-1; to 0 - on every level from 'from'", "С, по: стоит на этажах с..по-1; по 0 - на всех этажах начиная с «с»"));
                    }
                    bool off = (w.attr & 0x8000) != 0;
                    if (checkbox(T("Off###woff", "Выключена###woff"), &off)) { w.attr = (uint16_t)(off ? w.attr | 0x8000 : w.attr & ~0x8000); changed = true; }
                    tip(T("The game walks through it (bit 0x8000); the script may switch it on (0x3F)", "Игра проходит сквозь неё (бит 0x8000); скрипт может включить её (0x3F)"));
                    if (ImGui::TreeNode(T("More###wmore", "Ещё###wmore"))) {
                        int t = w.type;
                        if (ImGui::InputInt(T("Shape###wt", "Форма###wt"), &t)) { w.type = (uint8_t)std::clamp(t, 0, 255); changed = true; }
                        tip(T("0 box (most), 1 circle, 2..6 triangles", "0 коробка (почти все), 1 круг, 2..6 треугольники"));
                        uint16_t at = w.attr;
                        if (ImGui::InputScalar(T("Bits###wa", "Биты###wa"), ImGuiDataType_U16, &at, nullptr, nullptr, "%04X", ImGuiInputTextFlags_CharsHexadecimal)) { w.attr = at; changed = true; }
                        tip(T("8000 off; 4000 not seen by the enemies' line check", "8000 выключена; 4000 не видна проверке линии врагов"));
                        ImGui::TextDisabled(T("Row %d of the collision, record %d in it", "Строка %d коллизии, запись %d в ней"), r, i);
                        ImGui::TreePop();
                    }
                    if (del_button()) changed = false;   // (batch1) deleted: the copy is not written back
                    ImGui::Unindent();
                }
                ImGui::PopID();
            }
    }
    if (changed) E.coll = build_collision(c);
}

// ---------------------------------------------------------------- checks without a person
// --coll-probe (--shot, near the end of the run): Collision - the first floor (none: one added at the view's middle) moved, its
// +x edge dragged, one corner raised, all three undone and redone, a wall added, deleted and the delete undone, saved to the
// work folder, read back as the build reads it and built into <ROOM>.DAT next to the shot (its collision read back from the
// file); Footsteps - zone 0's corner, its material, the same undo / redo / add / save / build. Report: <shot>.coll.txt
void App::coll_probes(Loaded& L) {
    if (!coll_probe_) return;
    static int base = -1;
    static Bytes orig, edited, before_sec;
    static int pk0[3] = {-1, -1, -1}, wall_added = -1;
    if (base < 0) {
        if (frame_no < std::max(30, shot_after - 100)) return;
        base = frame_no;
    }
    const int frame = frame_no - base + 1;
    RoomEdit& E = L.ed;
    const bool zones = sel_.k == K_TRIGS;
    Bytes& B = zones ? E.steps : E.coll;
    const std::string rep_path = shot_path + ".coll.txt";
    auto out = [&](const std::string& s) {
        Bytes was;
        read_file(u8path(rep_path), was);
        write_text(u8path(rep_path), std::string(was.begin(), was.end()) + s);
    };
    auto rec_hex = [&](const Bytes& b, const int pk[3]) {
        if (!pick_ok(b, pk)) return std::string("-");
        if (pk[0] == 2) return hex20(zone(b, pk[2]), kZone);
        Collision c;
        coll_of(b, c);
        const int g = glob(c, pk[0], pk[1], pk[2]);
        uint32_t nf = 0;
        for (int r = 0; r < 17; r++) nf += (uint32_t)c.floors[r].size();
        const size_t at = 272 + (pk[0] ? nf * 20u + (uint32_t)g * 16u : (uint32_t)g * 20u);
        return at + (pk[0] ? 16 : 20) <= b.size() ? hex20(&b[at], pk[0] ? 16 : 20) : std::string("-");
    };
    auto row_hex = [&](const Bytes& b, int row) { return b.size() >= 272 ? hex20(&b[(size_t)row * 16], 16) : std::string("-"); };
    auto drag = [&](int t, int n, bool vert, float dx, float dup, float dz) {
        const float d[3] = {dx, dup, dz};
        B = drag_result(B, pk0, t, n, vert, d, snap_move_);
    };
    auto undo_redo = [&](bool undo) {
        if (undo) edit_undo(L);
        else edit_redo(L);
        out(strfmt("%s -> %s; back %d, forward %d; unsaved %d; as before the steps %s, as edited %s; record %s\n", undo ? "undo" : "redo", E.msg.c_str(),
                   (int)E.undo.size(), (int)E.redo.size(), (int)(zones ? E.dirty_steps : E.dirty_coll), B == orig ? "yes" : "no", B == edited ? "yes" : "no",
                   rec_hex(B, pk0).c_str()));
    };
    if (frame == 1) {
        write_text(u8path(rep_path), "");
        before_sec = B;
        // (a saved edit in mods is the start; the game's own size beside it)
        out(strfmt("%s %s probe; %s %d bytes (game %d)\n", L.c.file->stem.c_str(), zones ? "footsteps" : "collision", zones ? "zones" : "section", (int)B.size(),
                   (int)(zones ? E.steps_orig.size() : E.coll_orig.size())));
        int pk[3] = {-1, -1, -1};
        if (zones) {
            if (nzones(E.steps)) { pk[0] = 2; pk[1] = 0; pk[2] = 0; }
        } else {
            Collision c;
            if (coll_of(E.coll, c))
                for (int r = 0; r < 17 && pk[0] < 0; r++)
                    if (!c.floors[r].empty()) { pk[0] = 0; pk[1] = r; pk[2] = 0; }
        }
        if (pk[0] < 0) {   // none: one added at the middle of the view, on the floor (level 0)
            float at[3];
            v3d_.target_mm(at);
            at[1] = 0;
            const std::string why = coll_add_at(L, zones ? 2 : 0, at, snap_move_, coll_pick_, pk);
            if (!why.empty()) {
                out("none to edit and none added: " + why + "\n");
                coll_probe_ = false;
                return;
            }
            out(strfmt("none in the room: added %s at %.0f %.0f (level 0)\n", zones ? "zone" : "floor", at[0], at[2]));
        }
        memcpy(pk0, pk, sizeof(pk));
        memcpy(coll_pick_, pk, sizeof(pk));
        coll_pick_f_ = L.c.file;
    }
    if (frame == 3) {
        orig = B;
        out(strfmt("picked: kind %d row %d index %d; record before %s; row header before %s\n", pk0[0], pk0[1], pk0[2], rec_hex(B, pk0).c_str(),
                   zones ? "-" : row_hex(B, pk0[1]).c_str()));
        const std::string why = coll_del_why(L);
        out("delete of the picked one: " + (why.empty() ? std::string("allowed") : "refused: " + why) + "\n");
        // the mouse's way: a corner's point on the screen back onto its plane (s1_fix, E7: the drag's own plane, manip_plane)
        float g[3], at[3], sx, sy;
        if (handle_at(B, pk0, 2, 1, g) && v3d_.project(g[0], g[1], g[2], sx, sy) && manip_plane(v3d_, sx, sy, g, false, at))
            out(strfmt("drag: corner 2 on the screen %.1f %.1f -> its plane %.0f %.0f %.0f (off %.2f mm)\n", sx, sy, at[0], at[1], at[2],
                       sqrtf((at[0] - g[0]) * (at[0] - g[0]) + (at[2] - g[2]) * (at[2] - g[2]))));
    }
    if (frame == 5) {
        drag(1, 0, false, 500, 0, 300);
        out("step 1: the middle +500 +300 -> " + rec_hex(B, pk0) + "\n");
    }
    if (frame == 9) {
        if (zones) {
            drag(2, 2, false, 300, 0, 200);
            out("step 2: corner 3 +300 +200 -> " + rec_hex(B, pk0) + "\n");
        } else {
            drag(3, 1, false, 400, 0, 0);
            out("step 2: the +x edge +400 -> " + rec_hex(B, pk0) + "\n");
        }
    }
    if (frame == 13) {
        if (zones) {
            zone(B, pk0[2])[17] = (uint8_t)(zone(B, pk0[2])[17] == 2 ? 1 : 2);
            out("step 3: material -> " + rec_hex(B, pk0) + "\n");
        } else {
            drag(4, 1, true, 0, 200, 0);
            out("step 3: corner 2 up 200 -> " + rec_hex(B, pk0) + "\n");
        }
    }
    if (frame == 17) {
        edited = B;
        std::string steps;
        for (const EditSnap& s : E.undo) steps += " [" + s.what + "]";
        out(strfmt("history:%s; unsaved %d\n", steps.c_str(), (int)(zones ? E.dirty_steps : E.dirty_coll)));
    }
    if (frame == 17 || frame == 21 || frame == 25) undo_redo(true);
    if (frame == 29 || frame == 33 || frame == 37) undo_redo(false);
    if (frame == 41) {   // a new one beside the picked one, deleted, the delete undone
        float g[3];
        handle_at(B, pk0, 1, 0, g);
        g[0] += 2500;
        int pk[3];
        const std::string why = coll_add_at(L, zones ? 2 : 1, g, snap_move_, coll_pick_, pk);
        if (why.empty()) {
            memcpy(coll_pick_, pk, sizeof(pk));
            wall_added = pk[2];
            out(strfmt("add %s: index %d; record %s\n", zones ? "zone" : "wall", pk[2], rec_hex(B, pk).c_str()));
        } else out("add refused: " + why + "\n");
    }
    if (frame == 45 && wall_added >= 0) {
        const std::string why = coll_del_why(L);
        const bool ok = coll_delete(L);
        out(strfmt("delete it: %s%s\n", ok ? "ok" : "refused: ", ok ? "" : why.c_str()));
    }
    if (frame == 49 && wall_added >= 0) {
        edit_undo(L);
        out(strfmt("undo -> %s; size %d (at the start %d)\n", E.msg.c_str(), (int)B.size(), (int)before_sec.size()));
    }
    if (frame == 53) {
        const bool saved = save_edit(L, zones ? 6 : 5, false);
        const fs::path md = room_mods_dir(*L.c.file);
        json j;
        std::string err;
        Bytes back;
        if (zones) {
            if (read_json(md / "footsteps.json", j) && j.count("zones"))
                for (size_t i = 0; i < j["zones"].size(); i++) {
                    const Bytes z = footstep_rec_from_json(j["zones"][i], i < L.c.room.triggers.size() ? L.c.room.triggers[i].raw : nullptr);
                    back.insert(back.end(), z.begin(), z.end());
                }
        } else if (read_json(md / "collision.json", j)) {
            Collision c = L.c.room.coll;
            if (collision_from_json(j, c, err)) back = build_collision(c);
        }
        out(strfmt("save: %s; unsaved after %d; read back %d bytes, same as the edit %s\n", saved ? "ok" : E.msg.c_str(), (int)(zones ? E.dirty_steps : E.dirty_coll),
                   (int)back.size(), back == B ? "yes" : "no"));
        // the build of this room into the shot's folder, read back from the file
        const fs::path dat = u8path(shot_path).parent_path() / u8path(L.c.file->stem + ".DAT");
        ConvertReport rep;
        const bool built = convert_room(disc_, *L.c.file, md, dat, rep);
        std::string lines;
        for (const std::string& s : rep.lines) lines += "  " + s + "\n";
        out(strfmt("build: %s, errors %d\n%s", built ? "ok" : "failed", rep.errors, lines.c_str()));
        Bytes raw;
        FileContent fc;
        if (built && read_file(dat, raw) && analyze_raw(disc_, *L.c.file, raw, fc) && fc.is_room) {
            Bytes got;
            if (zones)
                for (const TriggerRec& t : fc.room.triggers) got.insert(got.end(), t.raw, t.raw + kZone);
            else if (fc.room.coll.ok) got = build_collision(fc.room.coll);
            // the other parts of the room as they were (cameras; the zones or the collision the probe did not touch)
            bool cams_same = fc.room.cameras.size() == L.c.room.cameras.size();
            for (size_t i = 0; cams_same && i < fc.room.cameras.size(); i++) cams_same = memcmp(fc.room.cameras[i].raw, L.c.room.cameras[i].raw, 68) == 0;
            bool other_same;
            if (zones) other_same = fc.room.coll.ok == L.c.room.coll.ok && (!fc.room.coll.ok || build_collision(fc.room.coll) == build_collision(L.c.room.coll));
            else {
                other_same = fc.room.triggers.size() == L.c.room.triggers.size();
                for (size_t i = 0; other_same && i < fc.room.triggers.size(); i++) other_same = memcmp(fc.room.triggers[i].raw, L.c.room.triggers[i].raw, kZone) == 0;
            }
            out(strfmt("built file read back: %s %d bytes, same as the edit %s; cameras same %s; %s same %s; script %u bytes (game %u)\n",
                       zones ? "zones" : "collision", (int)got.size(), got == B ? "yes" : "no", cams_same ? "yes" : "no", zones ? "collision" : "zones",
                       other_same ? "yes" : "no", fc.room.script_size, L.c.room.script_size));
        } else out("built file: not read back\n");
        // the bytes that changed from the start
        std::string offs;
        int nchg = 0;
        for (size_t i = 0; i < std::min(B.size(), before_sec.size()); i++)
            if (B[i] != before_sec[i] && ++nchg <= 64) offs += strfmt(" %d", (int)i);
        out(strfmt("changed from the start: %d bytes of %d (size %d -> %d), at%s%s\n", nchg, (int)std::min(B.size(), before_sec.size()), (int)before_sec.size(),
                   (int)B.size(), offs.c_str(), nchg > 64 ? " ..." : ""));
        out(strfmt("record after %s; row header after %s\n", rec_hex(B, pk0).c_str(), zones ? "-" : row_hex(B, pk0[1]).c_str()));
        Bytes fb;
        if (read_file(md / (zones ? "footsteps.json" : "collision.json"), fb))
            write_text(u8path(shot_path + (zones ? ".footsteps.json" : ".collision.json")), std::string(fb.begin(), fb.end()));
    }
    if (frame == 57) {   // the shot: the picked one with its handles, the view at it
        memcpy(coll_pick_, pk0, sizeof(pk0));
        coll_pick_f_ = L.c.file;
        float g[3], a[3], e[3];
        if (handle_at(B, pk0, 1, 0, g) && handle_at(B, pk0, 2, 0, a) && handle_at(B, pk0, 2, zones ? 2 : 3, e))
            v3d_.focus(g[0], g[1], g[2], std::max(2500.0f, 2.2f * std::max(fabsf(e[0] - a[0]), fabsf(e[2] - a[2]))));
        coll_probe_ = false;
    }
}

// ---------------------------------------------------------------- 12.11.2026 (S44): Walls from your room... (collroom.h)

namespace {

const MeshPart* cr_body(const FileContent& c) {   // the room's own mesh (pieces.cpp room_part)
    for (auto& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}
int cr_parts(const MeshPart& m) { return std::max(1, m.hdrs.empty() ? m.ngroups : (int)m.hdrs.size()); }

// the probe's model of a room as a person's editor writes one: an OBJ (metres, Y up), the objects group_NN
bool probe_obj(const fs::path& f, const std::vector<MTri>& tris) {
    std::map<int, std::vector<const MTri*>> by;
    for (const MTri& t : tris) by[t.group].push_back(&t);
    std::string s = "# DC ME Studio --collroom-probe\n";
    size_t nv = 0;
    for (auto& kv : by) {
        s += strfmt("o group_%02d\n", kv.first);
        for (const MTri* t : kv.second) {
            for (int k = 0; k < 3; k++) s += strfmt("v %.4f %.4f %.4f\n", t->v[k].x * 0.001, -t->v[k].y * 0.001, -t->v[k].z * 0.001);
            s += strfmt("f %zu %zu %zu\n", nv + 1, nv + 3, nv + 2);
            nv += 3;
        }
    }
    return write_text(f, s);
}

// a box of sx x sz x h mm standing on the floor hf at (cx, cz), turned by deg about the vertical, into tris (part g)
void probe_box(std::vector<MTri>& tris, int g, float cx, float cz, float hf, float sx, float sz, float h, float deg) {
    const float a = deg * 3.14159265f / 180.f, c = cosf(a), s = sinf(a);
    MVert p[8];
    for (int i = 0; i < 8; i++) {
        const float lx = (i & 1 ? 0.5f : -0.5f) * sx, lz = (i & 2 ? 0.5f : -0.5f) * sz;
        p[i].x = (int16_t)lroundf(cx + lx * c - lz * s);
        p[i].z = (int16_t)lroundf(cz + lx * s + lz * c);
        p[i].y = (int16_t)lroundf(i & 4 ? hf - h : hf);
    }
    const int q[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (auto& f : q)
        for (int k = 0; k < 2; k++) {
            MTri t;
            t.group = (uint16_t)g;
            t.v[0] = p[f[0]];
            t.v[1] = p[f[k + 1]];
            t.v[2] = p[f[k + 2]];
            tris.push_back(t);
        }
}

// a flat place of level 0 for a thing of radius r: no wall that is on and no triangle of the room between 50 mm and 2 m over
// the floor within r + 300 mm of it (the first such place on a grid of 250 mm, from the middle of each floor out)
bool probe_spot(const Collision& c, const std::vector<MTri>& placed, float r, float& cx, float& cz, float& hf) {
    const float m = r + 300.f;
    for (const FloorRec& f : c.floors[1]) {
        if (f.type != 0 || f.sx < 2 * m || f.sz < 2 * m) continue;
        const int hmin = std::min({f.h[0], f.h[1], f.h[2], f.h[3]}), hmax = std::max({f.h[0], f.h[1], f.h[2], f.h[3]});
        if (hmax - hmin > 20) continue;
        const float h = (f.h[0] + f.h[1] + f.h[2] + f.h[3]) * 0.25f;
        const int nx = (int)((f.sx - 2 * m) / 250.f), nz = (int)((f.sz - 2 * m) / 250.f);
        for (int b = 0; b <= std::max(nx, nz); b++)
            for (int k = -b; k <= b; k++)
                for (int i = -b; i <= b; i++) {
                    if (std::max(std::abs(i), std::abs(k)) != b || std::abs(i) * 2 > nx || std::abs(k) * 2 > nz) continue;
                    const float x = f.x + f.sx * 0.5f + i * 250.f, z = f.z + f.sz * 0.5f + k * 250.f;
                    bool ok = true;
                    for (int row = 0; row < 17 && ok; row++)
                        for (const WallRec& w : c.walls[(size_t)row])
                            if (!(w.attr & 0x8000) && wall_level(row, w) == 0 && w.x < x + m && w.x + w.sx > x - m && w.z < z + m && w.z + w.sz > z - m) {
                                ok = false;
                                break;
                            }
                    for (size_t ti = 0; ti < placed.size() && ok; ti++) {
                        const MTri& t = placed[ti];
                        float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
                        for (int v = 0; v < 3; v++) {
                            x0 = std::min(x0, (float)t.v[v].x); x1 = std::max(x1, (float)t.v[v].x);
                            z0 = std::min(z0, (float)t.v[v].z); z1 = std::max(z1, (float)t.v[v].z);
                            y0 = std::min(y0, (float)t.v[v].y); y1 = std::max(y1, (float)t.v[v].y);
                        }
                        ok = !(x0 < x + m && x1 > x - m && z0 < z + m && z1 > z - m && y0 < h - 50.f && y1 > h - 2000.f);
                    }
                    if (ok) { cx = x; cz = z; hf = h; return true; }
                }
    }
    return false;
}

}  // namespace

std::vector<MTri> App::croom_tris(Loaded& L, const std::vector<MTri>* own) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    if (E.pieces_src != E.script) {   // the pieces of the script text (ui_edit.cpp pieces_fresh)
        E.pieces = room_pieces(L.c, E.script);
        E.pieces_src = E.script;
    }
    json all = E.pieces;   // every piece the script puts, of all the room's states
    for (auto& m : room_item_models(L.c, E.script, E.items)) all.push_back(m);
    return room_tris_placed(L.c, all, nullptr, nullptr, own);
}

fs::path App::croom_model(Loaded& L, bool now) {
    if (!L.c.file) return fs::path();
    const double t = ImGui::GetTime();
    if (now || cr_seen_f_ != L.c.file || t - cr_seen_t_ > 1.0) {   // the folder looked at once a second
        cr_seen_f_ = L.c.file;
        cr_seen_t_ = t;
        cr_seen_.clear();   // 13.12.2026 (S124): the model the game shows - in a game mode a layer's under it, if the mode has none
        for (const fs::path& d : room_dirs(*L.c.file))
            if (cr_seen_.empty()) cr_seen_ = mv_model_in(d, L.c.file->stem);
    }
    return cr_seen_;
}

bool App::croom_plan(Loaded& L) {
    cr_ = CrPlan();
    cr_err_.clear();
    cr_model_.clear();
    cr_have_ = cr_parts_ = 0;
    const MeshPart* mp = cr_body(L.c);
    Collision c;
    if (!mp) { cr_err_ = T("This room has no mesh of its own", "У этой комнаты нет своего меша"); return false; }
    if (!coll_of(L.ed.coll, c)) { cr_err_ = T("This room has no collision", "В этой комнате нет коллизии"); return false; }
    const fs::path f = croom_model(L, true);
    if (f.empty()) {
        cr_err_ = strfmt(T("No model of yours in rooms\\%s", "Вашей модели нет в rooms\\%s"), L.c.file->stem.c_str());
        return false;
    }
    cr_model_ = "rooms\\" + L.c.file->stem + "\\" + path_u8(f.filename());
    cr_parts_ = cr_parts(*mp);
    std::vector<MTri> mine;
    std::vector<int> have;
    std::string err;
    if (!collroom_read(f, cr_parts_, mine, have, err)) {
        cr_err_ = std::string(T("Not read: ", "Не читается: ")) + err;
        return false;
    }
    cr_have_ = (int)have.size();
    for (const MTri& t : mp->tris)   // the parts the file has not: the game's
        if (!std::binary_search(have.begin(), have.end(), (int)t.group)) mine.push_back(t);
    const CollRefs& rf = coll_refs(L);
    collroom_plan(c, croom_tris(L, nullptr), croom_tris(L, &mine), rf.walls, cr_);
    if (!rf.ok) {   // the script does not read: what it switches is not known - no wall goes off
        cr_.held.insert(cr_.held.end(), cr_.off.begin(), cr_.off.end());
        cr_.off.clear();
    }
    if (cr_.levels.empty()) {
        cr_err_ = T("This room has no floor to stand on", "В этой комнате нет пола, на котором стоят");
        return false;
    }
    return true;
}

void App::croom_make(Loaded& L, bool adds) {
    RoomEdit& E = L.ed;
    Collision c;
    if (!coll_of(E.coll, c)) return;
    int offs = 0, added = 0;
    for (const auto& id : cr_.off)
        if (id.first >= 0 && id.first < 17 && id.second >= 0 && id.second < (int)c.walls[(size_t)id.first].size()) {
            c.walls[(size_t)id.first][(size_t)id.second].attr |= 0x8000;
            offs++;
        }
    const int first = (int)c.walls[0].size();
    if (adds)
        for (const WallRec& w : cr_.add) {
            c.walls[0].push_back(w);
            added++;
        }
    E.hist_next = T("Walls from your room", "Стены из вашей комнаты");
    E.coll = build_collision(c);
    E.msg = strfmt(T("Walls from your room: %d new, %d off. Save to mods puts them into the game",
                     "Стены из вашей комнаты: новых %d, выключено %d. В игру их отдаёт «Сохранить в mods»"),
                   added, offs);
    if (added) {   // the first new one picked
        coll_pick_[0] = 1;
        coll_pick_[1] = 0;
        coll_pick_[2] = first;
        coll_pick_f_ = L.c.file;
    }
    cr_ = CrPlan();   // made: the plan was of the walls before
}

void App::croom_row(Loaded& L) {
    if (!L.c.file || !L.c.room.coll.ok) return;
    const fs::path f = croom_model(L, false);
    const std::string where = "rooms\\" + L.c.file->stem;
    ImGui::BeginDisabled(job_ != nullptr || f.empty());
    const bool go = ImGui::Button(T("Walls from your room...###croom_b", "Стены из вашей комнаты...###croom_b"));
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (f.empty())
            ImGui::SetTooltip(T("No model of yours in %s.\nExport the room, change it in Blender or another editor,\nReplace... puts it there",
                                "Вашей модели нет в %s.\nВыгрузите комнату (Export), поправьте в Blender или другом редакторе,\nReplace... положит её туда"),
                              where.c_str());
        else
            ImGui::SetTooltip(T("The walls by your model of the room (%s):\nnew walls where it has a new thing, off where a thing is gone.\n"
                                "It shows what it makes first. The floors stay as they are",
                                "Стены по вашей модели комнаты (%s):\nновые стены там, где у неё новая вещь, выключенные там, где вещи нет.\n"
                                "Сначала покажет, что сделает. Полы остаются как есть"),
                              path_u8(f.filename()).c_str());
    }
    if (go || (cr_ask_ && !f.empty())) {
        cr_ask_ = false;
        croom_plan(L);
        ImGui::OpenPopup("###croom");
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(T("Walls from your room###croom", "Стены из вашей комнаты###croom"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        cr_open_ = false;
        return;
    }
    cr_open_ = true;
    const ImVec4 warn(1.0f, 0.75f, 0.3f, 1);
    Collision c;
    const bool have_c = coll_of(L.ed.coll, c);
    auto nums = [&](const std::vector<std::pair<int, int>>& v) {   // the walls' numbers in the section
        std::string s;
        for (size_t i = 0; i < v.size() && i < 16; i++) s += (i ? ", " : "") + std::to_string(have_c ? glob(c, 1, v[i].first, v[i].second) : v[i].second);
        return v.size() > 16 ? s + ", ..." : s;
    };
    std::string why;   // why no new wall can go in ("" - they can)
    if (cr_err_.empty()) {
        ImGui::Text(T("Your model: %s - its parts %d of %d (the others stay the game's)", "Ваша модель: %s - её частей %d из %d (остальные - игры)"),
                    cr_model_.c_str(), cr_have_, cr_parts_);
        if (cr_.things)
            ImGui::Text(T("New things: %d, %.2f m2 - new walls: %d (%.2f m2)", "Новые вещи: %d, %.2f м2 - новых стен: %d (%.2f м2)"), cr_.things, cr_.add_m2,
                        (int)cr_.add.size(), cr_.wall_m2);
        else ImGui::TextDisabled("%s", T("New things: none", "Новых вещей нет"));
        if (!cr_.off.empty())
            ImGui::Text(T("Things gone: %.2f m2 - walls off: %s", "Пропавшие вещи: %.2f м2 - выключатся стены: %s"), cr_.gone_m2, nums(cr_.off).c_str());
        else ImGui::TextDisabled("%s", T("Things gone: none", "Пропавших вещей нет"));
        if (!cr_.part.empty())
            ImGui::TextColored(warn, T("Partly gone: walls %s - left as they are, resize them by hand", "Частично пропали: стены %s - остаются как есть, подгоните руками"),
                               nums(cr_.part).c_str());
        if (!cr_.held.empty())
            ImGui::TextColored(warn, T("Gone, but the script switches walls %s: left on", "Пропали, но стены %s переключает скрипт: остаются"), nums(cr_.held).c_str());
        ImGui::TextDisabled("%s", T("The floors stay as they are", "Полы остаются как есть"));
        if (!cr_.add.empty()) {
            why = coll_add_why(L, 1, 0);
            if (why.empty() && have_c && c.walls[0].size() + cr_.add.size() > 255) why = T("More than 255 walls", "Больше 255 стен");
            if (!why.empty()) ImGui::TextColored(warn, "%s", (why + T(": Make only turns walls off", ": «Сделать» только выключит стены")).c_str());
        }
    } else ImGui::TextColored(warn, "%s", cr_err_.c_str());
    const bool adds = !cr_.add.empty() && why.empty();
    const bool can = cr_err_.empty() && (adds || !cr_.off.empty());
    if (cr_err_.empty() && !can) ImGui::TextUnformatted(T("Nothing to make: the walls already go with your model", "Делать нечего: стены уже как у вашей модели"));
    ImGui::Separator();
    ImGui::BeginDisabled(!can);
    const bool make = ImGui::Button(T("Make", "Сделать")) || (cr_press_ && can);
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool close = ImGui::Button(can ? T("Cancel", "Отмена") : T("Close", "Закрыть")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (cr_press_ && !can);
    cr_press_ = false;
    if (make) {
        croom_make(L, adds);
        ImGui::CloseCurrentPopup();
    } else if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// --collroom-probe <dir> (with --select <a room> --item coll and --mods <a temporary folder>): no model of yours - the button
// off, an untouched Export too; the Export without its mark and an OBJ of the game's own room - nothing to make, the same
// cells; a box of 1000 x 800 x 600 mm put on a free floor - one wall at its plan (25 mm); the box turned 30 degrees - 12
// walls at most, every point of its plan under one; the triangles of the thing of the wall the game's model explains most
// taken out - that wall off; all of it in one model: the window (1_popup.png), Make (2_made.png), undo and redo, Save to mods
// and the build of the room read back - the walls as made, the cameras as they were. collroom_probe.txt in <dir>
void App::croom_probe() {
    if (cr_probe_step_ >= 100) return;
    if (cr_probe_wait_ > 0) { cr_probe_wait_--; return; }
    if (!sel_.f || job_ || built_ != sel_ || frame_no < 30) return;
    const fs::path dir = u8path(cr_probe_);
    std::error_code ec;
    auto log = [&](const std::string& s) { cr_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) cr_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", cr_probe_fail_ ? "RESULT FAIL" : "RESULT OK", cr_probe_fail_));
        fs::create_directories(dir, ec);
        write_text(dir / "collroom_probe.txt", cr_log_);
        cr_probe_step_ = 100;
    };
    Loaded* Lp = load(sel_.f);
    if (!Lp) { check(false, "the room is loaded"); finish(); return; }
    Loaded& L = *Lp;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const fs::path md = room_mods_dir(*L.c.file);
    const std::string stem = L.c.file->stem;
    auto plan_line = [&](const char* what) {
        const bool ok = croom_plan(L);
        log(strfmt("%s: %s; parts %d of %d; levels %d, cell %d mm; cells old %zu, new %zu; things %d (%.3f m2), walls new %d (%.3f m2), "
                   "off %d, part %d, held %d, gone %.3f m2; explained %d",
                   what, ok ? "planned" : cr_err_.c_str(), cr_have_, cr_parts_, (int)cr_.levels.size(), cr_.cell, cr_.cells_old, cr_.cells_new,
                   cr_.things, cr_.add_m2, (int)cr_.add.size(), cr_.wall_m2, (int)cr_.off.size(), (int)cr_.part.size(), (int)cr_.held.size(),
                   cr_.gone_m2, (int)cr_.explained.size()));
        for (const WallRec& w : cr_.add) log(strfmt("  new wall: x %d..%d, z %d..%d, levels %d-%d", w.x, w.x + w.sx, w.z, w.z + w.sz, w.lvl_lo, w.lvl_hi));
        return ok;
    };
    static std::vector<MTri> game, gone_cut, box1, box2;
    static std::pair<int, int> wall_x = {-1, -1};
    static Bytes before, made;
    static float b1[3], b2[3];
    static size_t n0 = 0, n_add = 0;
    switch (cr_probe_step_) {
    case 0: {
        fs::create_directories(dir, ec);
        const MeshPart* mp = cr_body(L.c);
        Collision c;
        const bool have_c = coll_of(E.coll, c);
        check(sel_.k == K_COLL && L.c.is_room && mp && have_c, "the room's Collision (" + L.c.file->name + ")");
        if (!mp || !have_c) { finish(); return; }
        fs::create_directories(md, ec);
        check(croom_model(L, true).empty(), "no model of yours in " + path_u8(md) + ": the button is off");
        ExportOptions o;
        o.native = false;
        o.room_part = "mesh";
        o.model_format = ModelFormat::Gltf;
        Exporter ex(disc_, dir / "ex", o, nullptr, false);
        const bool exported = ex.export_file(*L.c.file);
        fs::path gl;
        for (fs::recursive_directory_iterator it(dir / "ex", ec), end; it != end && !ec; it.increment(ec))
            if (it->is_regular_file() && path_u8(it->path().filename()) == stem + ".gltf") gl = it->path();
        check(exported && !gl.empty(), "the room's body exported (glTF): " + path_u8(gl));
        if (gl.empty()) { finish(); return; }
        for (const char* x : {".gltf", ".bin", ".json"}) fs::copy_file(gl.parent_path() / u8path(stem + x), md / u8path(stem + x), fs::copy_options::overwrite_existing, ec);
        check(croom_model(L, true).empty(), "the untouched Export (its mark " + stem + ".json) is not a model of yours: the button is off");
        fs::remove(md / u8path(stem + ".json"), ec);
        const fs::path m1 = croom_model(L, true);
        check(m1 == md / u8path(stem + ".gltf"), "without its mark the glTF is your model: " + path_u8(m1));
        std::set<int> parts;
        for (const MTri& t : mp->tris) parts.insert(t.group);
        const bool p1 = plan_line("the Export as it is");
        check(p1 && cr_have_ == (int)parts.size() && cr_.add.empty() && cr_.off.empty() && cr_.part.empty() && cr_.cells_old == cr_.cells_new &&
                  cr_.cells_old > 0,
              strfmt("the Export as it is: its %d parts with triangles, nothing to make, the same cells", (int)parts.size()));
        // the game's own room as an OBJ of a person's editor (metres, Y up, the objects group_NN)
        fs::remove(md / u8path(stem + ".gltf"), ec);
        fs::remove(md / u8path(stem + ".bin"), ec);
        game = mp->tris;
        for (size_t i = 0; i < game.size(); i++) game[i].rec = (uint32_t)i;
        probe_obj(md / u8path(stem + ".obj"), game);
        const fs::path m2 = croom_model(L, true);
        check(m2 == md / u8path(stem + ".obj"), "the OBJ is your model now: " + path_u8(m2));
        const bool p2 = plan_line("an OBJ of the game's room");
        check(p2 && cr_have_ == (int)parts.size() && cr_.add.empty() && cr_.off.empty() && cr_.part.empty() && cr_.cells_old == cr_.cells_new,
              "the OBJ of the game's room: nothing to make, the same cells");
        // the wall of level 0 the game's model explains most (of its cells, the most hold a thing), not one the script switches
        const CollRefs& rf = coll_refs(L);
        double best = 0;
        for (const auto& x : cr_.explained) {
            const WallRec& w = c.walls[(size_t)x[0]][(size_t)x[1]];
            const int gn = glob(c, 1, x[0], x[1]);
            if (wall_level(x[0], w) != 0 || std::find(rf.walls.begin(), rf.walls.end(), gn) != rf.walls.end() || x[3] <= 0) continue;
            const double r = (double)x[2] / x[3];
            if (r > best) { best = r; wall_x = {x[0], x[1]}; }
        }
        const int gx = wall_x.first >= 0 ? glob(c, 1, wall_x.first, wall_x.second) : -1;
        check(wall_x.first >= 0, strfmt("a wall the game's model explains: wall %d (%.0f%% of its cells hold a thing)", gx, best * 100));
        cr_probe_step_ = 1;
        return;
    }
    case 1: {   // a box on a free floor; another, turned 30 degrees (in a part the room puts once, in that part's own place)
        Collision c;
        coll_of(E.coll, c);
        const std::vector<MTri> placed = croom_tris(L, nullptr);
        json all = E.pieces;
        for (auto& p : room_item_models(L.c, E.script, E.items)) all.push_back(p);
        std::set<int> gs;
        for (const MTri& t : game) gs.insert(t.group);
        int body = -1;
        float T0[3] = {0, 0, 0}, ax[3][3] = {};   // its place: the room's point = T0 + ax[0] * x + ax[1] * y + ax[2] * z
        for (int g : gs) {
            std::vector<MTri> test(2);   // the part's points 0, x, z (the one), 0, y (the other), 10 m out
            for (MTri& u : test) u.group = (uint16_t)g;
            test[0].v[1].x = 10000;
            test[0].v[2].z = 10000;
            test[1].v[1].y = 10000;
            const std::vector<MTri> at = room_tris_placed(L.c, all, nullptr, nullptr, &test);
            if (at.size() != 2) continue;   // not put, or put more than once
            const MVert& o = at[0].v[0];
            T0[0] = o.x; T0[1] = o.y; T0[2] = o.z;
            const MVert* e[3] = {&at[0].v[1], &at[1].v[1], &at[0].v[2]};
            for (int k = 0; k < 3; k++) {
                ax[k][0] = (e[k]->x - o.x) / 10000.f;
                ax[k][1] = (e[k]->y - o.y) / 10000.f;
                ax[k][2] = (e[k]->z - o.z) / 10000.f;
            }
            body = g;
            break;
        }
        check(body >= 0, strfmt("a part of the room the script puts once: group_%02d at %.0f, %.0f, %.0f (its x goes to %.3f, %.3f, %.3f)", body, T0[0], T0[1],
                                T0[2], ax[0][0], ax[0][1], ax[0][2]));
        if (body < 0) { finish(); return; }
        auto local = [&](std::vector<MTri> v) {   // the room's points -> the part's own (its place turned back)
            for (MTri& t : v)
                for (int k = 0; k < 3; k++) {
                    const float d[3] = {t.v[k].x - T0[0], t.v[k].y - T0[1], t.v[k].z - T0[2]};
                    int16_t* dst[3] = {&t.v[k].x, &t.v[k].y, &t.v[k].z};
                    for (int q = 0; q < 3; q++) *dst[q] = (int16_t)std::clamp(lroundf(ax[q][0] * d[0] + ax[q][1] * d[1] + ax[q][2] * d[2]), -32768L, 32767L);
                }
            return v;
        };
        const bool s1 = probe_spot(c, placed, 640.f, b1[0], b1[2], b1[1]);
        check(s1, strfmt("a free floor for the box: %.0f, %.0f, the floor %.0f", b1[0], b1[2], b1[1]));
        if (!s1) { finish(); return; }
        std::vector<MTri> w1, w2;   // the boxes in the room
        probe_box(w1, body, b1[0], b1[2], b1[1], 1000.f, 800.f, 600.f, 0.f);
        box1 = local(w1);
        std::vector<MTri> v = game;
        v.insert(v.end(), box1.begin(), box1.end());
        probe_obj(md / u8path(stem + ".obj"), v);
        plan_line("the room and the box");
        bool at = cr_.add.size() == 1;
        if (at) {
            const WallRec& w = cr_.add[0];
            at = std::abs(w.x - (b1[0] - 500)) <= 25 && std::abs(w.x + w.sx - (b1[0] + 500)) <= 25 && std::abs(w.z - (b1[2] - 400)) <= 25 &&
                 std::abs(w.z + w.sz - (b1[2] + 400)) <= 25;
        }
        check(at && cr_.things == 1 && cr_.off.empty() && cr_.part.empty(), "one new wall at the box's plan (within 25 mm), nothing off");
        std::vector<MTri> p2 = placed;
        p2.insert(p2.end(), w1.begin(), w1.end());
        const bool s2 = probe_spot(c, p2, 640.f, b2[0], b2[2], b2[1]);
        check(s2, strfmt("a free floor for the turned box: %.0f, %.0f, the floor %.0f", b2[0], b2[2], b2[1]));
        if (!s2) { finish(); return; }
        probe_box(w2, body, b2[0], b2[2], b2[1], 1000.f, 800.f, 600.f, 30.f);
        box2 = local(w2);
        v = game;
        v.insert(v.end(), box2.begin(), box2.end());
        probe_obj(md / u8path(stem + ".obj"), v);
        plan_line("the room and the turned box");
        int out = 0, pts = 0;   // the points of its plan (each 50 mm) under no new wall (3 mm: the box's way there and back is rounded)
        const float a = 30.f * 3.14159265f / 180.f, cs = cosf(a), sn = sinf(a);
        for (float lz = -400.f; lz <= 400.f; lz += 50.f)
            for (float lx = -500.f; lx <= 500.f; lx += 50.f) {
                const float x = b2[0] + lx * cs - lz * sn, z = b2[2] + lx * sn + lz * cs;
                bool in = false;
                for (const WallRec& w : cr_.add) in = in || (x >= w.x - 3 && x <= w.x + w.sx + 3 && z >= w.z - 3 && z <= w.z + w.sz + 3);
                pts++;
                out += !in;
            }
        check(cr_.things == 1 && !cr_.add.empty() && cr_.add.size() <= 12 && cr_.off.empty() && out == 0,
              strfmt("the turned box: %d walls (12 at most), %d of %d points of its plan under none", (int)cr_.add.size(), out, pts));
        check(cr_.wall_m2 <= 0.8 * 1.6, strfmt("its walls take %.3f m2 for its 0.800 m2 (%.2f times; its whole box would take 1.89)", cr_.wall_m2, cr_.wall_m2 / 0.8));
        cr_probe_step_ = 2;
        return;
    }
    case 2: {   // the thing of the explained wall taken out; then all of it in one model, the window from the button
        Collision c;
        coll_of(E.coll, c);
        gone_cut = game;
        if (wall_x.first >= 0) {
            const WallRec& w = c.walls[(size_t)wall_x.first][(size_t)wall_x.second];
            const std::vector<MTri> placed = croom_tris(L, &game);   // rec: the triangle of the room each one is of
            std::set<uint32_t> cut;
            for (const MTri& t : placed) {
                const float x = (t.v[0].x + t.v[1].x + t.v[2].x) / 3.f, z = (t.v[0].z + t.v[1].z + t.v[2].z) / 3.f;
                if (x >= w.x && x <= w.x + w.sx && z >= w.z && z <= w.z + w.sz) cut.insert(t.rec);
            }
            gone_cut.clear();
            for (const MTri& t : game)
                if (!cut.count(t.rec)) gone_cut.push_back(t);
            const int gx = glob(c, 1, wall_x.first, wall_x.second);
            log(strfmt("wall %d (x %d..%d, z %d..%d, levels %d-%d): %d triangles of the room taken out", gx, w.x, w.x + w.sx, w.z, w.z + w.sz, w.lvl_lo,
                       w.lvl_hi, (int)cut.size()));
            probe_obj(md / u8path(stem + ".obj"), gone_cut);
            plan_line("the room without that thing");
            const bool off_in = std::find(cr_.off.begin(), cr_.off.end(), wall_x) != cr_.off.end();
            check(off_in && cr_.things == 0, strfmt("wall %d goes off, no new thing", gx));
        }
        std::vector<MTri> v = gone_cut;
        v.insert(v.end(), box1.begin(), box1.end());
        v.insert(v.end(), box2.begin(), box2.end());
        probe_obj(md / u8path(stem + ".obj"), v);
        before = E.coll;
        cr_ask_ = true;
        cr_probe_wait_ = 4;
        cr_probe_step_ = 3;
        return;
    }
    case 3: {
        Collision c;
        coll_of(E.coll, c);
        const bool off_in = wall_x.first < 0 || std::find(cr_.off.begin(), cr_.off.end(), wall_x) != cr_.off.end();
        const int gx = wall_x.first >= 0 ? glob(c, 1, wall_x.first, wall_x.second) : -1;
        check(cr_open_ && cr_err_.empty() && cr_.things == 2 && off_in,
              strfmt("the window: %d things, %d new walls, %d off (wall %d among them)", cr_.things, (int)cr_.add.size(), (int)cr_.off.size(), gx));
        snap_path = path_u8(dir / "1_popup.png");
        cr_probe_wait_ = 3;
        cr_probe_step_ = 4;
        return;
    }
    case 4: {
        Collision c;
        coll_of(E.coll, c);
        const std::string why = coll_add_why(L, 1, 0);
        log("new walls: " + (why.empty() ? std::string("can go in") : why));
        n0 = c.walls[0].size();
        n_add = why.empty() && n0 + cr_.add.size() <= 255 ? cr_.add.size() : 0;
        cr_press_ = true;
        cr_probe_wait_ = 4;
        cr_probe_step_ = 5;
        return;
    }
    case 5: {
        Collision c;
        coll_of(E.coll, c);
        const bool off_set = wall_x.first < 0 || (c.walls[(size_t)wall_x.first][(size_t)wall_x.second].attr & 0x8000) != 0;
        const size_t now = c.walls[0].size();
        check(!cr_open_ && now == n0 + n_add && off_set,
              strfmt("Make: the walls of row 0 %d -> %d (%d new), the wall off; %s", (int)n0, (int)now, (int)n_add, E.msg.c_str()));
        made = E.coll;
        if (n_add) {
            coll_pick_[0] = 1;
            coll_pick_[1] = 0;
            coll_pick_[2] = (int)n0;
            coll_pick_f_ = L.c.file;
        }
        const float d = hypotf(b1[0] - b2[0], b1[2] - b2[2]);
        v3d_.focus((b1[0] + b2[0]) * 0.5f, b2[1] - 300.f, (b1[2] + b2[2]) * 0.5f, std::max(4000.f, d + 3000.f));
        cr_probe_wait_ = 6;
        cr_probe_step_ = 6;
        return;
    }
    case 6:
        snap_path = path_u8(dir / "2_made.png");
        cr_probe_wait_ = 3;
        cr_probe_step_ = 7;
        return;
    case 7: {
        edit_undo(L);
        const bool back = E.coll == before;
        check(back, "undo: the walls as before (" + E.msg + ")");
        cr_probe_wait_ = 2;
        cr_probe_step_ = 8;
        return;
    }
    case 8: {
        edit_redo(L);
        const bool again = E.coll == made;
        check(again, "redo: the walls as made (" + E.msg + ")");
        const bool saved = save_edit(L, 5, false);
        json j;
        std::string err;
        Bytes back;
        if (read_json(md / "collision.json", j)) {
            Collision c = L.c.room.coll;
            if (collision_from_json(j, c, err)) back = build_collision(c);
        }
        check(saved && back == made, "Save to mods: collision.json read back - the walls as made" + (err.empty() ? std::string() : " (" + err + ")"));
        const fs::path dat = dir / u8path(stem + ".DAT");
        ConvertReport rep;
        const bool built = convert_room(disc_, *L.c.file, md, dat, rep);
        Bytes raw;
        FileContent fc;
        bool same = false, cams = false;
        if (built && read_file(dat, raw) && analyze_raw(disc_, *L.c.file, raw, fc) && fc.is_room && fc.room.coll.ok) {
            same = build_collision(fc.room.coll) == made;
            cams = fc.room.cameras.size() == L.c.room.cameras.size();
            for (size_t i = 0; cams && i < fc.room.cameras.size(); i++) cams = memcmp(fc.room.cameras[i].raw, L.c.room.cameras[i].raw, 68) == 0;
        }
        check(built && same && cams, strfmt("the build of the room (%d errors) read back: the walls as made %s, the cameras as they were %s", rep.errors,
                                            same ? "yes" : "no", cams ? "yes" : "no"));
        for (const std::string& s : rep.lines) log("  build: " + s);
        finish();
        return;
    }
    default:
        finish();
    }
}

}  // namespace dc
