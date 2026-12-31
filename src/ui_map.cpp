// 09.11.2026 (S27, S27b): the Room map page - the map of the game. S27b (the player: "look at the game's own map - its rooms are
// the real rooms by their silhouettes: put them the same way, door to door"): the floors of the inventory MAP of the game
// (SLUS_009.22 of USA v1.1), a floor a block, each room on its plate. A room's own coordinates go to its
// plate through its doors, as the game's MAP puts Regina (map_calib.py of the QOL work): a quarter turn where the game's compass
// turns, then per axis piecewise linear (not going back) - the door zones on the door marks of the plate, the room's bounds on
// the plate's edges. The rooms the map has no plate of (stages 7 to 9 - copies of rooms of stages 3, 5, 6: the same bounds and
// camera zones) on the plate of the room they copy, a stage a block; the rest in a row of their own. S33 (the player: "as the
// game shows it, without the pictures"): a room is its plate (no plate: its box); its doors are arrows from their zone to where
// she arrives (drag a head onto another room: the door leads there, then its arrival is picked); the keypads with the code each
// takes (the index of Find in game, the Codes table). The page's 3D - a block's rooms joined door to door - is ui_level.cpp
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>

#include "gamefind.h"
#include "pieces.h"
#include "placement.h"
#include "script_edit.h"
#include "roomtwin.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

std::string door_lock_text(int v);   // ui_doors.cpp: a lock by name, as the Lock list says it

// (09.11.2026, S33: map_room_code, quad_mid, door_back, map_quarter, map_rot - the 3D levels' too, ui.h)
// 0xSRR of a room's name ("ST10A" -> 0x10A); -1 - not a room of a stage (ST1...ST9 are the stages' own files)
int map_room_code(const std::string& stem) {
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

// the middle of a zone: the middle of its diagonal (corners 0 and 2), where the game puts an item of the zone
void quad_mid(const int* q, float& x, float& z) {
    x = (q[0] + q[4]) * 0.5f;
    z = (q[1] + q[5]) * 0.5f;
}

// the door back of a door d of room a (id) in room b: the one to a nearest to where she arrives (null - none within 8 m)
const MapDoor* door_back(const std::vector<MapDoor>& bd, int a_id, const MapDoor& d) {
    const MapDoor* back = nullptr;
    float best = 8000.0f * 8000.0f;
    for (const MapDoor& e : bd) {
        if (e.to != a_id) continue;
        float ex, ez;
        quad_mid(e.q, ex, ez);
        const float dd = (ex - d.x) * (ex - d.x) + (ez - d.z) * (ez - d.z);
        if (dd < best) {
            best = dd;
            back = &e;
        }
    }
    return back;
}

// ---------------------------------------------------------------- a room on its plate (map_calib.py)
// the quarter turn of a room's axes on its plate, as the compass of the game's MAP turns them (func_8006D328: base 0x1000 -
// none); 0611 and 0614 turn back once flag 3/0x3F is set (both are tried)
int map_quarter(int key, bool flag) {
    int b = 0x1000;
    switch (key) {
    case 0x0201: case 0x0501: case 0x0607: b = 0xC00; break;
    case 0x0109: case 0x0403: case 0x0614: b = 0x1400; break;
    case 0x0509: case 0x050A: case 0x0611: b = 0x1800; break;
    default: break;
    }
    if (flag && key == 0x0611) b = 0x1000;
    if (flag && key == 0x0614) b = 0xC00;
    return ((b - 0x1000) & 0xFFF) / 0x400;
}

// a room's (x, z) turned: right and up on its plate
void map_rot(int q, float x, float z, float& r, float& u) {
    switch (q & 3) {
    case 0: r = x; u = z; break;
    case 1: r = -z; u = x; break;
    case 2: r = -x; u = -z; break;
    default: r = z; u = -x; break;
    }
}

namespace {

constexpr float kPx = 500.0f;   // map units a pixel of the game's map (square: its y of 480 lines halved) - about a room's mm

// when the work folder's script of a room was written (0 - it has none: the disc's)
long long script_sig(const fs::path& work, const std::string& stem) {
    if (work.empty()) return 0;
    std::error_code ec;
    const auto t = fs::last_write_time(work / "rooms" / u8path(stem) / "script.txt", ec);
    return ec ? 0 : (long long)t.time_since_epoch().count();
}

// the middle of a door mark (pixels of the map, y of 480)
void mark_mid(const GameMark& m, float& x, float& y) {
    x = (float)m.x + (m.t == 4 ? 0.0f : 2.0f);
    y = (float)m.y + (m.t == 4 ? 4.0f : 0.0f);
}

// a point near an edge of a plate's polygons (square pixels: y of 480 halved)
bool on_edge(float px, float py, const GamePlate& g, float tol) {
    const float qy = py * 0.5f;
    for (const auto& r : g.polys)
        for (size_t i = 0; i < r.size(); i++) {
            const auto& a = r[i];
            const auto& b = r[(i + 1) % r.size()];
            const float ax = (float)a[0], ay = a[1] * 0.5f, dx = b[0] - ax, dy = b[1] * 0.5f - ay, l = dx * dx + dy * dy;
            const float t = l > 0 ? std::clamp(((px - ax) * dx + (qy - ay) * dy) / l, 0.0f, 1.0f) : 0.0f;
            if (hypotf(px - ax - t * dx, qy - ay - t * dy) < tol) return true;
        }
    return false;
}

// pool adjacent violators: points (the room's axis, the map's) -> breakpoints with the map's not going back; two nearer than
// 1 mm - one
std::vector<std::array<float, 2>> map_pav(std::vector<std::array<float, 2>> pts) {
    std::sort(pts.begin(), pts.end());
    struct Pool { double w, m; int n; };
    std::vector<Pool> pl;
    for (const auto& p : pts) {
        pl.push_back({p[0], p[1], 1});
        while (pl.size() > 1 && pl[pl.size() - 2].m > pl.back().m) {
            const Pool b = pl.back();
            pl.pop_back();
            Pool& a = pl.back();
            const int k = a.n + b.n;
            a.w = (a.w * a.n + b.w * b.n) / k;
            a.m = (a.m * a.n + b.m * b.n) / k;
            a.n = k;
        }
    }
    std::vector<std::array<float, 2>> out;
    for (const Pool& p : pl) {
        if (!out.empty() && fabs(p.w - out.back()[0]) < 1) out.back() = {(float)((out.back()[0] + p.w) / 2), std::max(out.back()[1], (float)p.m)};
        else out.push_back({(float)p.w, (float)p.m});
    }
    return out;
}

float map_interp(const std::vector<std::array<float, 2>>& bp, float w) {
    if (bp.empty()) return 0;
    if (w <= bp[0][0]) return bp[0][1];
    for (size_t i = 1; i < bp.size(); i++)
        if (w <= bp[i][0]) {
            const float w0 = bp[i - 1][0], w1 = bp[i][0];
            return w1 > w0 ? bp[i - 1][1] + (bp[i][1] - bp[i - 1][1]) * (w - w0) / (w1 - w0) : bp[i][1];
        }
    return bp.back()[1];
}

// a room on its plate: its door zones (one a zone: the rooms a zone leads to together) paired with the plate's door marks -
// the mark of the zone's map id, else a mark on the edge to the plate of a room the zone leads to, else (a mark on no edge) the
// nearest within 10 pixels by the plate's box; then per axis the turned room -> the plate through them, its bounds (x, z, w, d)
// on the plate's box. fit: the pairs that end within 2 pixels of their mark
struct MapCal { bool ok = false; int q = 0, pairs = 0, fit = 0; std::vector<std::array<float, 2>> bx, by; };
MapCal map_calibrate(const GamePlate& r, const std::vector<GamePlate>& all, const int* bounds, const std::vector<MapCalDoor>& dz, bool flag) {
    MapCal c;
    float bb[4] = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const auto& p : r.polys)
        for (const auto& v : p) {
            bb[0] = std::min(bb[0], (float)v[0]);
            bb[1] = std::min(bb[1], (float)v[1]);
            bb[2] = std::max(bb[2], (float)v[0]);
            bb[3] = std::max(bb[3], (float)v[1]);
        }
    if (bb[0] > bb[2] || bounds[2] <= 0 || bounds[3] <= 0) return c;
    c.q = map_quarter(r.key, flag);
    float r0 = FLT_MAX, r1 = -FLT_MAX, u0 = FLT_MAX, u1 = -FLT_MAX;
    for (int k = 0; k < 4; k++) {
        float a, b;
        map_rot(c.q, (float)(bounds[0] + (k & 1) * bounds[2]), (float)(bounds[1] + (k >> 1) * bounds[3]), a, b);
        r0 = std::min(r0, a);
        r1 = std::max(r1, a);
        u0 = std::min(u0, b);
        u1 = std::max(u1, b);
    }
    auto rough = [&](float x, float z, float& mx, float& my) {
        float a, b;
        map_rot(c.q, x, z, a, b);
        mx = bb[0] + (a - r0) / (r1 - r0) * (bb[2] - bb[0]);
        my = bb[3] - (b - u0) / (u1 - u0) * (bb[3] - bb[1]);
    };
    struct Door { float cx, cz; std::set<int> to; int mapid; };
    std::vector<Door> doors;
    std::vector<std::array<int, 8>> zones;
    for (const MapCalDoor& d : dz) {
        std::array<int, 8> k;
        memcpy(k.data(), d.q, sizeof d.q);
        const size_t i = std::find(zones.begin(), zones.end(), k) - zones.begin();
        if (i == zones.size()) {
            zones.push_back(k);
            doors.push_back({d.cx, d.cz, {}, 0});
        }
        doors[i].to.insert(d.to);
        if (!doors[i].mapid) doors[i].mapid = d.mapid;
    }
    // the rooms whose plate a mark is on the edge of (a plate of the same polygons - the room drawn twice - is none of them)
    std::vector<std::set<int>> neigh(r.marks.size());
    for (size_t mi = 0; mi < r.marks.size(); mi++) {
        float mx, my;
        mark_mid(r.marks[mi], mx, my);
        for (const GamePlate& o : all)
            if (&o != &r && o.floor == r.floor && o.polys != r.polys && on_edge(mx, my, o, 1.6f)) neigh[mi].insert(o.key);
    }
    struct Cand { int pr; float dist; int di, mi; };
    std::vector<Cand> cand;
    for (int di = 0; di < (int)doors.size(); di++) {
        float rx, ry;
        rough(doors[di].cx, doors[di].cz, rx, ry);
        for (int mi = 0; mi < (int)r.marks.size(); mi++) {
            float mx, my;
            mark_mid(r.marks[mi], mx, my);
            const float dist = hypotf(rx - mx, (ry - my) / 2);
            bool edge = false;
            for (int t : doors[di].to) edge = edge || neigh[mi].count(t) > 0;
            if (doors[di].mapid && r.marks[mi].f9 == doors[di].mapid) cand.push_back({0, dist, di, mi});
            else if (edge) cand.push_back({1, dist, di, mi});
            else if (neigh[mi].empty() && dist < 10) cand.push_back({2, dist, di, mi});
        }
    }
    std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) {
        return a.pr != b.pr ? a.pr < b.pr : a.dist != b.dist ? a.dist < b.dist : a.di != b.di ? a.di < b.di : a.mi < b.mi;
    });
    std::vector<char> ud(doors.size(), 0), um(r.marks.size(), 0);
    std::vector<std::array<float, 2>> ax, ay;
    for (const Cand& k : cand) {
        if (ud[k.di] || um[k.mi]) continue;
        ud[k.di] = um[k.mi] = 1;
        float a, b, mx, my;
        map_rot(c.q, doors[k.di].cx, doors[k.di].cz, a, b);
        mark_mid(r.marks[k.mi], mx, my);
        ax.push_back({a, mx});
        ay.push_back({b, -my});
    }
    c.pairs = (int)ax.size();
    std::vector<std::array<float, 2>> px = ax, py = ay;
    px.push_back({r0, bb[0]});
    px.push_back({r1, bb[2]});
    py.push_back({u0, -bb[3]});
    py.push_back({u1, -bb[1]});
    c.bx = map_pav(px);
    c.by = map_pav(py);
    for (size_t i = 0; i < ax.size(); i++) c.fit += hypotf(map_interp(c.bx, ax[i][0]) - ax[i][1], (map_interp(c.by, ay[i][0]) - ay[i][1]) * 0.5f) < 2;
    c.ok = true;
    return c;
}

// what the last layout found (for --map-probe): each plate's breakpoints as the game's table has them (dc_map_calib.inc)
std::string g_map_cal;

// the middle of each polygon of a room's place (the mean of its corners: inside, they are convex) and its area, the biggest first
std::vector<std::array<float, 3>> poly_mids(const std::vector<std::vector<std::array<float, 2>>>& polys) {
    std::vector<std::array<float, 3>> out;
    for (const auto& p : polys) {
        if (p.empty()) continue;
        float cx = 0, cy = 0, ar = 0;
        for (size_t a = 0; a < p.size(); a++) {
            const auto& u = p[a];
            const auto& v = p[(a + 1) % p.size()];
            cx += u[0] / p.size();
            cy += u[1] / p.size();
            ar += u[0] * v[1] - v[0] * u[1];
        }
        out.push_back({cx, cy, fabsf(ar) * 0.5f});
    }
    std::sort(out.begin(), out.end(), [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return a[2] > b[2]; });
    return out;
}

}  // namespace

// ---------------------------------------------------------------- the game's map on the disc
// 09.11.2026 (S27b): the plates of the game's MAP of SLUS_009.22 of USA v1.1, as func_8006D848 draws them: per floor 0..6 the
// origin 0x8001953C (x, y), the count 0x800A8238, the records 0x800A821C; a record 16 bytes (+0 the vertices, +4 the commands,
// +9 stage, +10 room, +11 kind), a command 8 bytes (0 a triangle, 1 a quad, 4 and 20 a door mark). The program's data from
// 0x800 of the file at 0x80018000. false - not that program (why)
bool game_map_read(Disc& d, std::vector<GamePlate>& out, std::string& why) {
    out.clear();
    const DiscFile* f = d.find("SLUS_009.22");
    Bytes b;
    if (!f || !d.read_file(*f, b)) {
        why = "the disc has no SLUS_009.22";
        return false;
    }
    constexpr uint32_t kBase = 0x80018000u;
    auto in = [&](uint32_t a, uint32_t k) { return a >= kBase && (uint64_t)(a - kBase) + 0x800 + k <= b.size(); };
    auto at = [&](uint32_t a) { return &b[0x800 + (size_t)(a - kBase)]; };
    bool bad = b.size() < 0x800 || memcmp(b.data(), "PS-X EXE", 8) != 0 || le32(&b[0x18]) != kBase;
    for (int fl = 0; fl < 7 && !bad; fl++) {
        if (!in(0x8001953Cu + 4 * fl, 4) || !in(0x800A8238u + fl, 1) || !in(0x800A821Cu + 4 * fl, 4)) {
            bad = true;
            break;
        }
        const int ox = s16(at(0x8001953Cu + 4 * fl)), oy = s16(at(0x8001953Eu + 4 * fl));
        const int n = *at(0x800A8238u + fl);
        const uint32_t rec = le32(at(0x800A821Cu + 4 * fl));
        if (n < 1 || n > 64 || !in(rec, 16u * n)) {
            bad = true;
            break;
        }
        for (int i = 0; i < n && !bad; i++) {
            const uint8_t* r = at(rec + 16u * i);
            const uint32_t vp = le32(r), cp = le32(r + 4);
            GamePlate g;
            g.floor = fl;
            g.key = r[9] << 8 | r[10];
            g.kind = r[11];
            if (r[9] < 1 || r[9] > 9 || !in(cp, 8)) {
                bad = true;
                break;
            }
            const int cnt = at(cp)[1];
            if (!in(cp, 8u * cnt)) {
                bad = true;
                break;
            }
            for (int k = 0; k < cnt && !bad; k++) {
                const uint8_t* c = at(cp + 8u * k);
                auto V = [&](int j, std::array<int, 2>& v) {
                    const uint32_t a = vp + 4u * c[j];
                    if (!in(a, 4)) return false;
                    v = {s16(at(a)) + ox, s16(at(a) + 2) + oy};
                    return true;
                };
                if (c[0] == 0 || c[0] == 1) {
                    std::vector<std::array<int, 2>> p(c[0] == 0 ? 3 : 4);
                    if (!V(4, p[0]) || !V(5, p[1]) || !V(6, p[2]) || (c[0] == 1 && !V(7, p[3]))) {
                        bad = true;
                        break;
                    }
                    if (c[0] == 1) std::swap(p[2], p[3]);   // the ring: 4 5 7 6
                    g.polys.push_back(p);
                } else if (c[0] == 4 || c[0] == 20)
                    g.marks.push_back({c[0], c[3], s16(c + 4) + ox, s16(c + 6) + oy});
            }
            out.push_back(std::move(g));
        }
    }
    if (bad || out.size() < 60) {
        out.clear();
        why = "its SLUS_009.22 is not that of Dino Crisis USA v1.1";
        return false;
    }
    why.clear();
    return true;
}

void MapRoom::at(float x, float z, float& mx, float& my) const {
    if (plate < 0) {
        mx = ox + x;
        my = oy - z;
        return;
    }
    float r, u;
    map_rot(q, x, z, r, u);
    mx = sx + map_interp(bx, r) * kPx;
    my = sy - map_interp(by, u) * 0.5f * kPx;
}

// 17.12.2026 (S166): how much of two rooms' plans coincide in their own mm (Copy lights' same rooms): of the cells of 100 mm their
// collision's floors cover, the share both cover; the same of their walls (1: the same plan; no walls in both: 1)
static void map_plan_iou(const MapGeo& a, const MapGeo& b, float& fl, float& wl) {
    fl = wl = 0.f;
    if (a.floors.empty() || b.floors.empty()) return;
    int x0 = INT_MAX, z0 = INT_MAX, x1 = INT_MIN, z1 = INT_MIN;
    auto grow = [&](int ax, int az, int bx, int bz) {
        x0 = std::min(x0, std::min(ax, bx));
        z0 = std::min(z0, std::min(az, bz));
        x1 = std::max(x1, std::max(ax, bx));
        z1 = std::max(z1, std::max(az, bz));
    };
    for (const MapGeo* g : {&a, &b}) {
        for (const auto& f : g->floors) grow(f[0], f[1], f[2], f[3]);
        for (const auto& w : g->walls) grow(w[0], w[1], w[2], w[3]);
    }
    const int c = 100;
    const long long W = (long long)(x1 - x0) / c + 1, H = (long long)(z1 - z0) / c + 1;
    if (W <= 0 || H <= 0 || W * H > 16000000) return;
    std::vector<uint8_t> m((size_t)(W * H), 0);
    auto put = [&](int ax, int az, int bx, int bz, uint8_t bit) {
        const int i0 = (std::min(ax, bx) - x0) / c, i1 = (std::max(ax, bx) - x0) / c;
        const int j0 = (std::min(az, bz) - z0) / c, j1 = (std::max(az, bz) - z0) / c;
        for (int j = j0; j <= j1; j++)
            for (int i = i0; i <= i1; i++) m[(size_t)j * (size_t)W + (size_t)i] |= bit;
    };
    for (const auto& f : a.floors) put(f[0], f[1], f[2], f[3], 1);
    for (const auto& f : b.floors) put(f[0], f[1], f[2], f[3], 2);
    for (const auto& w : a.walls) put(w[0], w[1], w[2], w[3], 4);
    for (const auto& w : b.walls) put(w[0], w[1], w[2], w[3], 8);
    size_t fb = 0, fa = 0, wb = 0, wa = 0;
    for (uint8_t v : m) {
        fb += (v & 3) == 3;
        fa += (v & 3) != 0;
        wb += (v & 12) == 12;
        wa += (v & 12) != 0;
    }
    fl = fa ? (float)fb / (float)fa : 0.f;
    wl = wa ? (float)wb / (float)wa : (a.walls.empty() && b.walls.empty() ? 1.f : 0.f);
}

// ---------------------------------------------------------------- the rooms put
void App::map_layout() {
    map_rooms_.clear();
    map_blocks_.clear();
    map_aside_ = 0;
    g_map_cal.clear();
    const fs::path work = work_root();
    std::set<std::string> seen;
    for (const DiscFile& f : disc_.files) {
        if (f.cat != "rooms" || map_room_code(f.stem) < 0 || !seen.insert(f.stem).second) continue;
        MapRoom r;
        r.stem = f.stem;
        r.f = &f;
        r.id = map_room_code(f.stem);
        r.stage = f.stem[2];
        r.sig = script_sig(work, f.stem);
        auto g = map_geo_.find(f.stem);
        if (g != map_geo_.end()) r.geo = g->second;
        if (r.geo.floors.empty()) {
            r.box[0] = r.box[1] = -2000;
            r.box[2] = r.box[3] = 2000;
        } else {
            r.box[0] = r.box[1] = INT_MAX;
            r.box[2] = r.box[3] = INT_MIN;
            for (const auto& fl : r.geo.floors) {
                r.box[0] = std::min(r.box[0], fl[0]);
                r.box[1] = std::min(r.box[1], fl[1]);
                r.box[2] = std::max(r.box[2], fl[2]);
                r.box[3] = std::max(r.box[3], fl[3]);
            }
        }
        map_rooms_.push_back(std::move(r));
    }
    std::sort(map_rooms_.begin(), map_rooms_.end(), [](const MapRoom& a, const MapRoom& b) { return a.stem < b.stem; });
    const int n = (int)map_rooms_.size();
    std::map<int, int> room_at;   // a room's code -> its place
    for (int i = 0; i < n; i++) room_at[map_rooms_[i].id] = i;
    auto cal_of = [&](int i) -> const MapCalRoom* {
        auto it = map_cal_.find(map_rooms_[i].stem);
        return it != map_cal_.end() ? &it->second : nullptr;
    };
    // each plate with its room put on it (a room on its first plate): the disc's bounds of the room, else its floors' box
    const int np = (int)map_plates_.size();
    std::vector<MapCal> pcal(np);
    std::vector<int> proom(np, -1);
    std::map<int, int> plate_of;   // a room's code -> its plate
    static const std::vector<MapCalDoor> no_doors;
    for (int p = 0; p < np; p++) {
        const GamePlate& g = map_plates_[p];
        auto it = room_at.find(g.key);
        if (it == room_at.end() || plate_of.count(g.key) || g.polys.empty()) continue;
        const MapRoom& R = map_rooms_[it->second];
        const MapCalRoom* c = cal_of(it->second);
        int b[4] = {R.box[0], R.box[1], R.box[2] - R.box[0], R.box[3] - R.box[1]};
        if (c && c->ok) memcpy(b, c->bounds, sizeof b);
        const std::vector<MapCalDoor>& dz = c ? c->doors : no_doors;
        MapCal k = map_calibrate(g, map_plates_, b, dz, false);
        if (g.key == 0x0611 || g.key == 0x0614) {   // the other turn of the compass: the one whose doors end on their marks
            const MapCal k2 = map_calibrate(g, map_plates_, b, dz, true);
            if (k2.ok && k2.fit > k.fit) k = k2;
        }
        if (!k.ok) continue;
        pcal[p] = k;
        proom[p] = it->second;
        plate_of[g.key] = p;
    }
    // the rooms the map has no plate of: the plate of a room with the same bounds and camera zones (else the same bounds); of
    // more than one, the plate whose room's doors lead to the most of the plates its doors lead to
    std::vector<int> twin(n, -1);
    std::vector<std::vector<int>> cands(n);
    auto same_room = [&](int a, int b, bool cams) {
        const MapCalRoom* ca = cal_of(a);
        const MapCalRoom* cb = cal_of(b);
        if (!ca || !cb || !ca->ok || !cb->ok || memcmp(ca->bounds, cb->bounds, sizeof ca->bounds) != 0) return false;
        return !cams || ca->cams == cb->cams;
    };
    for (int i = 0; i < n; i++) {
        if (plate_of.count(map_rooms_[i].id)) continue;
        for (int pass = 0; pass < 2 && cands[i].empty(); pass++)
            for (const auto& kv : plate_of)
                if (same_room(i, proom[kv.second], pass == 0)) cands[i].push_back(kv.second);
        if (cands[i].size() == 1) twin[i] = cands[i][0];
    }
    auto led = [&](int i) {   // the plates the doors of room i lead to (a room with none: its copy's)
        std::set<int> s;
        if (const MapCalRoom* c = cal_of(i))
            for (const MapCalDoor& d : c->doors) {
                auto it = room_at.find(d.to);
                if (it == room_at.end()) continue;
                auto pk = plate_of.find(d.to);
                const int k = pk != plate_of.end() ? pk->second : twin[it->second];
                if (k >= 0) s.insert(k);
            }
        return s;
    };
    for (int i = 0; i < n; i++) {
        if (cands[i].size() < 2) continue;
        const std::set<int> mine = led(i);
        int best = -1, most = -1;
        for (int p : cands[i]) {
            const std::set<int> theirs = led(proom[p]);
            int s = 0;
            for (int k : mine) s += (int)theirs.count(k);
            if (s > most) {
                most = s;
                best = p;
            }
        }
        twin[i] = best;
    }
    // the blocks: the floors of the game's map (every plate of a floor, those of no room of the disc too), a stage of copies
    // (a plate once: a second copy of one room goes with the rooms not on the map), the rooms not on the map
    struct Blk { std::string name, tip; int floor = -1; char stage = 0; std::vector<int> rooms; std::vector<int> plates; };
    std::vector<Blk> blk;
    std::map<int, int> floor_blk;
    std::map<char, int> stage_blk;
    for (int p = 0; p < np; p++) {
        if (map_plates_[p].polys.empty()) continue;
        const int fl = map_plates_[p].floor;
        if (!floor_blk.count(fl)) {
            floor_blk[fl] = (int)blk.size();
            Blk b;
            b.name = strfmt("Floor %d", fl + 1);
            b.floor = fl;
            blk.push_back(b);
        }
        blk[floor_blk[fl]].plates.push_back(p);
    }
    std::vector<int> aside;
    for (int i = 0; i < n; i++) {
        MapRoom& r = map_rooms_[i];
        auto pk = plate_of.find(r.id);
        int p = -1;
        if (pk != plate_of.end()) {
            p = pk->second;
            r.block = floor_blk[map_plates_[p].floor];
        } else if (twin[i] >= 0) {
            p = twin[i];
            if (!stage_blk.count(r.stage)) {
                stage_blk[r.stage] = (int)blk.size();
                Blk b;
                b.name = strfmt("Stage %c", r.stage);
                b.stage = r.stage;
                blk.push_back(b);
            }
            Blk& b = blk[stage_blk[r.stage]];
            if (std::find(b.plates.begin(), b.plates.end(), p) != b.plates.end()) p = -1;
            else {
                b.plates.push_back(p);
                r.block = stage_blk[r.stage];
                r.twin = proom[p];
            }
        }
        if (p < 0) {
            aside.push_back(i);
            continue;
        }
        r.plate = p;
        r.q = pcal[p].q;
        r.pairs = pcal[p].pairs;
        r.bx = pcal[p].bx;
        r.by = pcal[p].by;
        blk[r.block].rooms.push_back(i);
    }
    if (!aside.empty()) {
        Blk b;
        b.name = map_plates_.empty() ? "Rooms" : "Not on the map";
        b.tip = map_plates_.empty() ? "The game's map: " + (map_game_why_.empty() ? std::string("not read") : map_game_why_) + ". The rooms in rows, a stage a row"
                                    : "Rooms the game's map has no plate of";
        b.rooms = aside;
        for (int i : aside) map_rooms_[i].block = (int)blk.size();
        blk.push_back(b);
    }
    map_aside_ = (int)aside.size();
    for (Blk& b : blk) {   // what is in it
        if (b.floor < 0 && !b.stage) continue;
        std::map<char, int> st, of;
        for (int i : b.rooms) {
            st[map_rooms_[i].stage]++;
            if (map_rooms_[i].twin >= 0) of[map_rooms_[i].twin < n ? map_rooms_[map_rooms_[i].twin].stage : '?']++;
        }
        std::string s;
        for (auto& kv : st) s += strfmt("%sstage %c: %d", s.empty() ? "" : ", ", kv.first, kv.second);
        if (b.stage) {
            std::string o;
            for (auto& kv : of) o += strfmt("%s%c", o.empty() ? "" : ", ", kv.first);
            b.tip = strfmt("Copies of rooms of stage %s, on their plates (%d rooms)", o.c_str(), (int)b.rooms.size());
        } else
            b.tip = "The game's map: " + s + strfmt(" rooms; %d plates", (int)b.plates.size());
    }
    // where each block goes: its plates' box (square pixels), 4 a row, 40 pixels apart
    float bxp = 0, byp = 0, rowh = 0;
    int inrow = 0;
    for (Blk& b : blk) {
        float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
        if (b.floor >= 0 || b.stage) {
            for (int p : b.plates)
                for (const auto& poly : map_plates_[p].polys)
                    for (const auto& v : poly) {
                        x0 = std::min(x0, v[0] * kPx);
                        y0 = std::min(y0, v[1] * 0.5f * kPx);
                        x1 = std::max(x1, v[0] * kPx);
                        y1 = std::max(y1, v[1] * 0.5f * kPx);
                    }
        } else {   // the rooms not on the map: in rows by name, 4 m apart, a row at most 120 m (no game's map: a stage a row)
            float cx = 0, cy = 0, rh = 0;
            char st = 0;
            x0 = y0 = 0;
            x1 = y1 = 0;
            for (int i : b.rooms) {
                MapRoom& r = map_rooms_[i];
                const float w = (float)(r.box[2] - r.box[0]), h = (float)(r.box[3] - r.box[1]);
                if (cx > 0 && (cx + w > 120000 || (map_plates_.empty() && r.stage != st))) {
                    cx = 0;
                    cy += rh + 4000;
                    rh = 0;
                }
                st = r.stage;
                r.ox = cx - r.box[0];
                r.oy = cy + r.box[3];
                x1 = std::max(x1, cx + w);
                y1 = std::max(y1, cy + h);
                cx += w + 4000;
                rh = std::max(rh, h);
            }
        }
        if (x0 > x1) continue;
        if (inrow == 4) {
            bxp = 0;
            byp += rowh + 40 * kPx;
            rowh = 0;
            inrow = 0;
        }
        const float dx = bxp - x0, dy = byp - y0;
        MapBlock mb;
        mb.name = b.name;
        mb.tip = b.tip;
        mb.box[0] = bxp;
        mb.box[1] = byp;
        mb.box[2] = bxp + (x1 - x0);
        mb.box[3] = byp + (y1 - y0);
        mb.sx = dx;
        mb.sy = dy;
        mb.plates = b.plates;
        for (int i : b.rooms) {
            MapRoom& r = map_rooms_[i];
            r.block = (int)map_blocks_.size();
            r.poly.clear();
            r.marks.clear();
            if (r.plate >= 0) {
                r.sx = dx;
                r.sy = dy;
                const GamePlate& g = map_plates_[r.plate];
                for (const auto& poly : g.polys) {
                    std::vector<std::array<float, 2>> pts;
                    for (const auto& v : poly) pts.push_back({dx + v[0] * kPx, dy + v[1] * 0.5f * kPx});
                    r.poly.push_back(pts);
                }
                for (const GameMark& m : g.marks)
                    r.marks.push_back({dx + m.x * kPx, dy + m.y * 0.5f * kPx, dx + (m.x + (m.t == 4 ? 0 : 4)) * kPx, dy + (m.y + (m.t == 4 ? 8 : 0)) * 0.5f * kPx});
            } else {
                r.ox += dx;
                r.oy += dy;
                const float ax = r.ox + r.box[0], ay = r.oy - r.box[3], bx = r.ox + r.box[2], by = r.oy - r.box[1];
                r.poly.push_back({{ax, ay}, {bx, ay}, {bx, by}, {ax, by}});
            }
            r.pb[0] = r.pb[1] = FLT_MAX;
            r.pb[2] = r.pb[3] = -FLT_MAX;
            for (const auto& pts : r.poly)
                for (const auto& v : pts) {
                    r.pb[0] = std::min(r.pb[0], v[0]);
                    r.pb[1] = std::min(r.pb[1], v[1]);
                    r.pb[2] = std::max(r.pb[2], v[0]);
                    r.pb[3] = std::max(r.pb[3], v[1]);
                }
            // its outline (the edges no two of its polygons share: the game's map draws the room, not its pieces), the box of
            // its biggest polygon
            r.edges.clear();
            float big = -1;
            for (const auto& pts : r.poly) {
                float ar = 0, pb2[4] = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
                for (size_t a = 0; a < pts.size(); a++) {
                    const auto& u = pts[a];
                    const auto& v = pts[(a + 1) % pts.size()];
                    ar += u[0] * v[1] - v[0] * u[1];
                    pb2[0] = std::min(pb2[0], u[0]);
                    pb2[1] = std::min(pb2[1], u[1]);
                    pb2[2] = std::max(pb2[2], u[0]);
                    pb2[3] = std::max(pb2[3], u[1]);
                    bool shared = false;
                    for (const auto& o : r.poly) {
                        if (&o == &pts) continue;
                        for (size_t c = 0; c < o.size() && !shared; c++) {
                            const auto& p = o[c];
                            const auto& w = o[(c + 1) % o.size()];
                            shared = (p == v && w == u) || (p == u && w == v);
                        }
                        if (shared) break;
                    }
                    if (!shared) r.edges.push_back({u[0], u[1], v[0], v[1]});
                }
                if (fabsf(ar) > big) {
                    big = fabsf(ar);
                    memcpy(r.lb, pb2, sizeof pb2);
                }
            }
        }
        map_blocks_.push_back(mb);
        bxp += (x1 - x0) + 40 * kPx;
        rowh = std::max(rowh, y1 - y0);
        inrow++;
    }
    // 17.12.2026 (S166): the same rooms (the lights of a floor pasted into another's) - the same plan in their own mm (of the cells
    // of 100 mm their collision's floors cover 90 % both, of their walls' 80 %: ST114 and ST10E, one room before and after, each on
    // its own plate), or the same bounds and camera zones (a copy on the plate of the room it copies; the surest: 3); the plans
    // measured of rooms whose floors' boxes overlap half or more (--map-probe)
    map_same_.clear();
    map_same_log_.clear();
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++) {
            const MapRoom& A = map_rooms_[a];
            const MapRoom& B = map_rooms_[b];
            const bool strict = same_room(a, b, true);
            float fl = 0, wl = 0;
            if (!A.geo.floors.empty() && !B.geo.floors.empty()) {
                const double ix = std::max(0, std::min(A.box[2], B.box[2]) - std::max(A.box[0], B.box[0]));
                const double iz = std::max(0, std::min(A.box[3], B.box[3]) - std::max(A.box[1], B.box[1]));
                const double aa = (double)(A.box[2] - A.box[0]) * (A.box[3] - A.box[1]);
                const double ab = (double)(B.box[2] - B.box[0]) * (B.box[3] - B.box[1]);
                const double in = ix * iz, un = aa + ab - in;
                if (un > 0 && in / un >= 0.5) map_plan_iou(A.geo, B.geo, fl, wl);
            }
            const bool plan = fl >= 0.9f && wl >= 0.8f;
            if (strict || plan) {
                const float k = strict ? 3.f : (fl + wl) * 0.5f;
                map_same_[std::make_pair(A.stem, B.stem)] = k;
                map_same_[std::make_pair(B.stem, A.stem)] = k;
            }
            if (strict || fl > 0.f)
                map_same_log_ += strfmt(" %s=%s(f%.2f w%.2f%s%s)", A.stem.c_str(), B.stem.c_str(), fl, wl, strict ? " s" : "", strict || plan ? "" : " no");
        }
    // (--map-probe) each plate's breakpoints as the game's table has them: the room's axis, the map's x4, a point once
    for (int p = 0; p < np; p++) {
        if (proom[p] < 0) continue;
        auto pts = [](const std::vector<std::array<float, 2>>& bp, bool neg) {
            std::string s;
            long last = LONG_MIN;
            for (const auto& v : bp) {
                const long w = lroundf(v[0]), m = lroundf((neg ? -v[1] : v[1]) * 4);
                if (w <= last) continue;
                last = w;
                s += strfmt(" %ld,%ld", w, m);
            }
            return s;
        };
        g_map_cal += strfmt("%d %04X q%d pairs %d fit %d |%s |%s\n", map_plates_[p].floor, map_plates_[p].key, pcal[p].q, pcal[p].pairs, pcal[p].fit,
                            pts(pcal[p].bx, false).c_str(), pts(pcal[p].by, true).c_str());
    }
}

int App::map_room_at(float mx, float my, std::vector<int>* all) const {
    int best = -1;
    float area_best = FLT_MAX;
    if (all) all->clear();
    for (int i = 0; i < (int)map_rooms_.size(); i++) {
        const MapRoom& r = map_rooms_[i];
        if (mx < r.pb[0] || mx > r.pb[2] || my < r.pb[1] || my > r.pb[3]) continue;
        bool in = false;
        for (const auto& p : r.poly) {
            bool c = false;
            for (size_t a = 0, b = p.size() - 1; a < p.size(); b = a++)
                if ((p[a][1] > my) != (p[b][1] > my) && mx < (p[b][0] - p[a][0]) * (my - p[a][1]) / (p[b][1] - p[a][1]) + p[a][0]) c = !c;
            if (c) {
                in = true;
                break;
            }
        }
        if (!in) continue;
        if (all) all->push_back(i);
        const float area = (r.pb[2] - r.pb[0]) * (r.pb[3] - r.pb[1]);   // the smaller one (drawn over the bigger one)
        if (area < area_best) {
            best = i;
            area_best = area;
        }
    }
    return best;
}

// 30.11.2026 (S95): the room of a name at a point of the screen - of the names the last frame drew, the one drawn last first (it
// is over the others); whether they are of this view - the caller's; fit: that name drawn as it fits
int App::map_name_at(float x, float y, bool* fit) const {
    if (fit) *fit = false;
    for (int k = (int)map_names_.size() - 1; k >= 0; k--) {
        const MapName& a = map_names_[k];
        if (a.room >= 0 && a.room < (int)map_rooms_.size() && x >= a.r[0] && x < a.r[2] && y >= a.r[1] && y < a.r[3]) {
            if (fit) *fit = a.fit;
            return a.room;
        }
    }
    return -1;
}

void App::map_fit(float x0, float y0, float x1, float y1, float w, float h) {
    const float bw = std::max(1.0f, x1 - x0), bh = std::max(1.0f, y1 - y0);
    map_zoom_ = std::clamp(std::min((w - 40) / bw, (h - 40) / bh), 0.0005f, 0.5f);
    map_off_[0] = (w - bw * map_zoom_) / 2 - x0 * map_zoom_;
    map_off_[1] = (h - bh * map_zoom_) / 2 - y0 * map_zoom_;
}

// ---------------------------------------------------------------- the page
void App::view_room_map() {
    if (map_want_ && !map_busy_.load()) {
        map_want_ = false;
        map_scan_start();
    }
    map_take();   // a scan's result: the doors, the floor plans (the map put again)
    if (map_have_ && map_layout_gen_ < 0) {
        // 11.11.2026 (S37r): the map read again (opened again: the Map tab, Ctrl+M) - its view stays where the player left it;
        // put in the page the first time only (Fit, a double click: the whole map)
        const bool first = map_blocks_.empty();
        map_layout();
        map_layout_gen_ = map_gen_;
        if (first) map_zoom_ = 0;
    }
    map_kp_want_ = true;   // the keypads: the index of Find in game (find_tick)
    map_level_tick();      // 09.11.2026 (S33): the 3D level asked - built in a thread, taken here
    if (map_3d_)   // 09.11.2026 (S35): the rooms moved by hand, nothing cut till the player says the places are ready
        hint_line("A block's rooms joined door to door. Click a room: pick it, drag its arrows: move it",
                  "3D: the rooms of a block (a floor of the game's map) put together - each room turned as the game's map turns it, a door\n"
                  "on the door back of the next room (where both rooms have the same triangles there - exactly on them). Nothing is cut:\n"
                  "the rooms are put where they should be first.\n"
                  "Click a room: pick it (Ctrl: add or drop it, Ctrl+A: all, Esc: none); a double click: open it.\n"
                  "The rooms picked: drag an arrow - along it, the square - on the floor, by the step; the arrow keys, Page Up and\n"
                  "Page Down - a step; Q / E - a quarter turn left / right. Ctrl+Z / Ctrl+Y: undo / redo. The places are kept.\n"
                  "Ceilings: what is high over a room's floors shown too. The lines: the doors' joins (green: they meet, blue: within\n"
                  "0.5 m, orange: apart). Left button: turn the view. Right or middle button: move it. Wheel: zoom. Right button held\n"
                  "with W A S D (Q E down and up, Shift faster): fly. F: fit (the rooms picked, if any); a double click on nothing: fit.");
    else
        hint_line("Every room on its plate of the game's map, door to door. Drag an arrow's head onto a room: the door leads there",
                  "The floors of the game's MAP as the game draws them: each room its plate, its doors on the plate's door marks (white).\n"
                  "A room with no plate that copies another (the same bounds and camera zones): on that room's plate, a stage a block;\n"
                  "the rest - in a block of their own.\n"
                  "An arrow: a door, from its zone to where she arrives (dashed: locked; an orange dot: arrival not picked;\n"
                  "a short one with a name: to another block). A yellow square: a keypad - the code it takes, a click: its line.\n"
                  "Drag an arrow's head onto another room or its name: the door leads there, then pick where she arrives.\n"
                  "Baked by you: a green plate with a check - the room (Save), a gold dot - its lights, a blue dot - its collision.\n"
                  "Ctrl+C on a room: its lights; Ctrl+V on another room: they replace its lights (baked with its light map). Ctrl+C on a\n"
                  "floor's name or button, Ctrl+V on another floor: into its same rooms (a right click: the same).\n"
                  "Click a room or its name: open it (the mouse over a room brings up the names of all the rooms there). Wheel: zoom.\n"
                  "Right or middle button: move. Double click: fit.");
    const MapBlock* fit_to = nullptr;
    const float bar_x1 = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    // 09.11.2026 (S33, the player: "two maps - 2D as the game shows it, and 3D full: the levels"): the page's two views
    if (ImGui::RadioButton("2D", !map_3d_)) map_3d_ = false;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The game's map: the rooms' plates, the doors, the keypads");
    ImGui::SameLine();
    if (ImGui::RadioButton("3D", map_3d_)) {
        map_3d_ = true;
        if (map_lv_want_ < 0) map_lv_want_ = 0;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("A block's rooms joined door to door, in 3D");
    ImGui::SameLine();
    if (ImGui::SmallButton("Fit")) {
        if (map_3d_) map_level_fit(0);
        else map_zoom_ = 0;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(map_3d_ ? "The whole level in the view" : "The whole map in the page");
    lxc_bar_hov_ = -1;   // 17.12.2026 (S166): the floor's button under the mouse (Ctrl+C, Ctrl+V: lights_copy_keys)
    for (int bi = 0; bi < (int)map_blocks_.size(); bi++) {   // a block a button, a new row where the row is full
        const MapBlock& b = map_blocks_[bi];
        const float w = ImGui::CalcTextSize(b.name.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w < bar_x1) ImGui::SameLine();
        ImGui::PushID(bi);
        const bool on = map_3d_ && bi == map_lv_want_;   // in 3D: the level shown
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::SmallButton(b.name.c_str())) {
            if (map_3d_) map_lv_want_ = bi;
            else fit_to = &b;
        }
        if (on) ImGui::PopStyleColor();
        ImGui::PopID();
        if (!map_3d_ && ImGui::IsItemHovered()) {   // (S166) the lights of its rooms copied, a floor's pasted into its same rooms
            lxc_bar_hov_ = bi;
            ImGui::SetTooltip("%s%s%s", b.tip.c_str(), b.tip.empty() ? "" : "\n",
                              T("Ctrl+C: the lights of its rooms; Ctrl+V: a floor's copied into its same rooms (a right click: the menu)",
                                "Ctrl+C - свет его комнат; Ctrl+V - скопированный этаж в такие же комнаты (правая кнопка - меню)"));
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !lxc_.on) {
                lxc_ctx_.clear();
                lxc_ctx_blk_ = bi;
                ImGui::OpenPopup("##mapcopyctx");
            }
        } else if (ImGui::IsItemHovered() && !b.tip.empty()) ImGui::SetTooltip("%s", b.tip.c_str());
    }
    if (map_3d_) {
        const float w = ImGui::CalcTextSize("Ceilings, backdrops").x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w < bar_x1) ImGui::SameLine();
        if (ImGui::Checkbox("Ceilings, backdrops", &map_lv_ceil_)) map_level_set(true);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("What is high over a room's floors (ceilings, roofs) and far around them (cliffs, the jungle by a yard)");
        if (map_level_keys()) map_level_bar(bar_x1);   // 09.11.2026 (S35): the step, the turns, back
    }
    auto status = [&](const std::string& s) {   // on the row where it fits, else under it
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(s.c_str()).x < bar_x1) ImGui::SameLine();
        ImGui::TextDisabled("%s", s.c_str());
    };
    if (!map_have_ || map_busy_.load()) {
        status("Reading the rooms...");
    } else if (map_3d_ && (map_lv_busy_.load() || (map_lv_want_ >= 0 && map_lv_.block != map_lv_want_))) {
        const int k = map_lv_want_;
        status(strfmt("Building %s: %d/%d rooms", k >= 0 && k < (int)map_blocks_.size() ? map_blocks_[k].name.c_str() : "the level", map_lv_n_.load(),
                      map_lv_total_.load()));
    } else if (map_3d_ && map_lv_.block >= 0) {
        int moved = 0;   // 09.11.2026 (S35)
        for (const LevelRoom& r : map_lv_.rooms) moved += r.q != r.q0 || r.t[0] != r.t0[0] || r.t[1] != r.t0[1] || r.t[2] != r.t0[2];
        std::string s = strfmt("%d rooms, %d joined by doors; moved by hand %d", (int)map_lv_.rooms.size(), map_lv_.joined, moved);
        if (!map_lv_sel_.empty()) s += strfmt("; picked %d", (int)map_lv_sel_.size());
        status(s);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", strfmt("Door joins %d; loops of doors %d (as built they meet within %.0f mm on the median, %.0f mm at most);\n"
                                           "rooms no door joins, put where the game's map has them: %d.\n"
                                           "Nothing is cut yet: the rooms are put by hand first. Their places are kept for the next time",
                                           map_lv_.edges, map_lv_.loops, map_lv_.loop_med, map_lv_.loop_max, map_lv_.by_map).c_str());
    } else if (!map_3d_) {   // 10.11.2026 (S37c): the rooms the player baked (ui_yours.cpp)
        yours_scan();
        if (yours_rooms_ > 0) {
            std::string s;
            if (yours_n_[0]) s += strfmt("%d room%s", yours_n_[0], yours_n_[0] == 1 ? "" : "s");
            if (yours_n_[1]) s += (s.empty() ? "" : ", ") + strfmt("lights of %d", yours_n_[1]);
            if (yours_n_[2]) s += (s.empty() ? "" : ", ") + strfmt("collision of %d", yours_n_[2]);
            status("Baked by you: " + s);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", strfmt("A green plate with a check: the room baked by you (Save), your mod's bake or RoomBake;\n"
                                               "a gold dot: its lights (Bake lights); a blue dot: its collision bake (an older studio's).\n"
                                               "The game's own bakes (auto-bake, auto-types) are not marked. In the tree: filter \"baked\",\n"
                                               "\"lights\", \"collision\" or \"yours\". RoomBake: %s", yours_dir_.c_str()).c_str());
        }
    }
    if (!map_3d_ && (!lxc_line_.empty() || lxc_clip_.kind || !lxc_.done.empty())) {   // 17.12.2026 (S166): the lights copied, the last paste
        std::string s = !lxc_line_.empty()      ? lxc_line_
                        : lxc_clip_.kind == 1 ? strfmt(T("Copied: the lights of %s (%d, %s) - Ctrl+V on a room", "Скопирован свет %s (ламп: %d, %s) - Ctrl+V на комнате"),
                                                       lxc_clip_.name.c_str(), (int)lxc_clip_.snap.v.size(), lxc_clip_.what.c_str())
                        : lxc_clip_.kind == 2 ? strfmt(T("Copied: the lights of %s - Ctrl+V on a floor", "Скопирован свет: %s - Ctrl+V на этаже"), lxc_clip_.name.c_str())
                                              : std::string();
        if (!lxc_.done.empty()) s += (s.empty() ? "" : ";  ") + lxc_.done;
        status(s);
        if (!lxc_.fails.empty() && ImGui::IsItemHovered()) {
            std::string t;
            for (const std::string& f : lxc_.fails) t += f + "\n";
            ImGui::SetTooltip("%s", t.c_str());
        }
    }
    if (map_have_ && !map_busy_.load() && !map_game_why_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "No map of the game: %s", map_game_why_.c_str());
    }
    if (!map_msg_.empty()) {
        if (map_msg_bad_) ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", map_msg_.c_str());
        else ImGui::TextDisabled("%s", map_msg_.c_str());
    }
    const ImVec2 c0 = ImGui::GetCursorScreenPos(), csz = ImGui::GetContentRegionAvail();
    if (csz.x < 60 || csz.y < 60 || map_rooms_.empty()) return;
    map_canvas_[0] = c0.x;
    map_canvas_[1] = c0.y;
    map_canvas_[2] = csz.x;
    map_canvas_[3] = csz.y;
    if (map_3d_) {   // 09.11.2026 (S33): the level of the block asked, in 3D
        view_room_map_3d(c0.x, c0.y, csz.x, csz.y);
        return;
    }
    ImGui::InvisibleButton("##roommap", csz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    ImGuiIO& io = ImGui::GetIO();
    if (map_zoom_ <= 0 && !map_blocks_.empty()) {   // fit the whole map
        float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
        for (const MapBlock& b : map_blocks_) {
            x0 = std::min(x0, b.box[0]);
            y0 = std::min(y0, b.box[1] - 8000);   // its name above it
            x1 = std::max(x1, b.box[2]);
            y1 = std::max(y1, b.box[3]);
        }
        map_fit(x0, y0, x1, y1, csz.x, csz.y);
    }
    if (map_fit_block_ >= 0) {   // 11.11.2026 (S37r): a block's name clicked on the Map tab
        if (map_fit_block_ < (int)map_blocks_.size()) fit_to = &map_blocks_[map_fit_block_];
        map_fit_block_ = -1;
    }
    if (fit_to) map_fit(fit_to->box[0], fit_to->box[1] - 8000, fit_to->box[2], fit_to->box[3], csz.x, csz.y);
    if (map_zoom_ <= 0) map_zoom_ = 0.003f;
    if (hov && io.MouseWheel != 0) {   // zoom about the mouse
        const float nz = std::clamp(map_zoom_ * powf(1.15f, io.MouseWheel), 0.0005f, 0.5f), mx = io.MousePos.x - c0.x, my = io.MousePos.y - c0.y;
        map_off_[0] = mx - (mx - map_off_[0]) * nz / map_zoom_;
        map_off_[1] = my - (my - map_off_[1]) * nz / map_zoom_;
        map_zoom_ = nz;
    }
    if (act && (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))) {
        map_off_[0] += io.MouseDelta.x;
        map_off_[1] += io.MouseDelta.y;
    }
    const float z = map_zoom_;
    auto S = [&](float x, float y) { return ImVec2(c0.x + map_off_[0] + x * z, c0.y + map_off_[1] + y * z); };
    auto P = [&](const MapRoom& r, float x, float zz) {   // a point of a room (its own mm)
        float mx, my;
        r.at(x, zz, mx, my);
        return S(mx, my);
    };
    const float cx1 = c0.x + csz.x, cy1 = c0.y + csz.y;
    auto off_canvas = [&](ImVec2 a, ImVec2 b) { return b.x < c0.x || a.x > cx1 || b.y < c0.y || a.y > cy1; };
    const int n = (int)map_rooms_.size();
    std::map<int, int> at;   // a room's code -> its place
    for (int i = 0; i < n; i++) at[map_rooms_[i].id] = i;
    // the arrows: a door from its zone to where she arrives in the room it leads to (a room of another block, not on a plate, or
    // none: a short one out of the room, the room's name at its head); shorter than 12 px on the screen - 12 px its way
    struct Arrow { int from, to; const MapDoor* d; ImVec2 p0, p1, dir; bool stub, away; };
    std::vector<Arrow> arrows;
    for (int i = 0; i < n; i++) {
        const MapRoom& r = map_rooms_[i];
        const float pcx = (r.pb[0] + r.pb[2]) * 0.5f, pcy = (r.pb[1] + r.pb[3]) * 0.5f;   // the middle of its place
        for (const MapDoor& d : map_room_doors(*r.f)) {
            float qx, qz, zx, zy;
            quad_mid(d.q, qx, qz);
            r.at(qx, qz, zx, zy);
            auto it = at.find(d.to);
            Arrow a{i, it == at.end() ? -1 : it->second, &d, S(zx, zy), ImVec2(), ImVec2(1, 0), false, false};
            float ox = zx - pcx, oy = zy - pcy;   // out of the room: from its middle through the zone (map units)
            const float ol = sqrtf(ox * ox + oy * oy);
            if (ol < 1) {
                ox = 0;
                oy = -1;
            } else {
                ox /= ol;
                oy /= ol;
            }
            if (a.to >= 0 && a.to != i && r.plate >= 0 && map_rooms_[a.to].plate >= 0 && map_rooms_[a.to].block == r.block) {
                float bx, by;
                map_rooms_[a.to].at((float)d.x, (float)d.z, bx, by);
                a.p1 = S(bx, by);
                a.away = (bx - zx) * (bx - zx) + (by - zy) * (by - zy) > 9000.0f * 9000.0f;
            } else {
                a.p1 = S(zx + ox * 2500, zy + oy * 2500);
                a.stub = true;
            }
            float vx = a.p1.x - a.p0.x, vy = a.p1.y - a.p0.y, vl = sqrtf(vx * vx + vy * vy);
            if (vl < 1) {
                vx = ox;
                vy = oy;
                vl = 1;
            } else {
                vx /= vl;
                vy /= vl;
            }
            a.dir = ImVec2(vx, vy);
            if (vl < 12) a.p1 = ImVec2(a.p0.x + vx * 12, a.p0.y + vy * 12);
            arrows.push_back(a);
        }
    }
    // the keypads: at the middle of their zone (one the room's events open: at the top of the room)
    struct Badge { const FindKeypad* k; ImVec2 p; };
    std::vector<Badge> badges;
    if (find_ix_) {
        std::map<std::string, int> by_stem;
        for (int i = 0; i < n; i++) by_stem[map_rooms_[i].stem] = i;
        for (const FindKeypad& k : find_ix_->keypads) {
            auto it = by_stem.find(k.room);
            if (it == by_stem.end()) continue;
            const MapRoom& r = map_rooms_[it->second];
            float x = (r.box[0] + r.box[2]) * 0.5f, zz = (float)r.box[3] - 700;
            if (k.zone) quad_mid(k.quad, x, zz);
            badges.push_back({&k, P(r, x, zz)});
        }
    }
    TabState* codes = badges.empty() ? nullptr : tab_get("codes");
    auto kp_digits = [&](int row) -> std::string {   // the code a row has now (the Codes table's edits too)
        if (!codes || !codes->now.is_array() || row < 0 || row >= (int)codes->now.size()) return std::string();
        const json& e = codes->now[row];
        return e.is_object() && e.contains("digits") && e["digits"].is_string() ? e["digits"].get<std::string>() : std::string();
    };
    // 30.11.2026 (S95): the rooms' names the last frame drew - if drawn in this view (the same layout, canvas, zoom and place)
    const float view_now[5] = {c0.x, c0.y, z, map_off_[0], map_off_[1]};
    const bool names_now = map_names_frame_ == frame_no - 1 && map_names_gen_ == map_layout_gen_ && memcmp(view_now, map_names_view_, sizeof view_now) == 0;
    // checks (--map-drop FROM,TO): where the mouse of ImGui takes FROM's first door from and moves it to (map_drop_probe holds it
    // there till TO is under the mouse) - its head, a point of TO's own floor (no room over it, no other room's name on it; S95: a
    // room on the plate of another - its name: where it is drawn, else where its plate brings it up); after the doors of the
    // rooms are found (door_in_), as a modder's drop comes
    if (!map_drop_req_.empty() && map_have_ && map_layout_gen_ >= 0 && map_drop_t0_ < 0 && frame_no > 60 && (door_in_ready_.load() || frame_no > 3000)) {
        const size_t cm = map_drop_req_.find(',');
        const std::string fr = upper(map_drop_req_.substr(0, cm)), tr = cm == std::string::npos ? std::string() : upper(map_drop_req_.substr(cm + 1));
        int t = -1;
        for (int j = 0; j < n; j++)
            if (map_rooms_[j].stem == tr) t = j;
        for (auto& a : arrows) {
            // (S95) a door that leads to TO already: the drop would show nothing - the next one
            if (t < 0 || map_rooms_[a.from].stem != fr || a.d->key.empty() || a.to < 0 || a.to == a.from || a.to == t) continue;
            const MapRoom& r = map_rooms_[t];
            float bx = (r.pb[0] + r.pb[2]) * 0.5f, by = (r.pb[1] + r.pb[3]) * 0.5f;
            bool own = false;
            const auto mids = poly_mids(r.poly);
            for (const auto& c : mids) {   // the middle of its biggest polygon that finds it (S95: with no other room's name on it)
                const ImVec2 sp = S(c[0], c[1]);
                const int on = names_now ? map_name_at(sp.x, sp.y) : -1;
                if (map_room_at(c[0], c[1]) != t || (on >= 0 && on != t)) continue;
                bx = c[0];
                by = c[1];
                own = true;
                break;
            }
            if (!own && !mids.empty()) {   // (S95) none: its plate (the middle of its biggest polygon), where its name comes up
                bx = mids[0][0];
                by = mids[0][1];
            }
            ImVec2 tp = S(bx, by);
            std::string aim = own ? "a point of its own" : "its plate, then its name";
            if (!own && names_now)   // (S95) its name drawn already: straight onto it
                for (const MapName& nm : map_names_)
                    if (nm.room == t) {
                        tp = ImVec2((nm.r[0] + nm.r[2]) * 0.5f, (nm.r[1] + nm.r[3]) * 0.5f);
                        aim = "its name";
                        break;
                    }
            const float pts[4] = {a.p1.x - a.dir.x * 2, a.p1.y - a.dir.y * 2, tp.x, tp.y};
            memcpy(map_drop_pts_, pts, sizeof pts);
            map_drop_key_ = a.d->key;
            map_drop_name_ = t;   // (S95, second review) held over TO till it is under the mouse
            map_drop_up_ = map_drop_mv_f_ = -1;
            map_drop_ok_ = map_drop_moves_ = 0;
            map_drop_hold_t_ = -1;
            map_drop_t0_ = frame_no + 2;
            door_probe_log_.push_back(strfmt("map: %s door %s (to %s) dragged by its head onto %s (%s)", fr.c_str(), a.d->key.c_str(), room_code(a.d->to).c_str(),
                                             tr.c_str(), aim.c_str()));
            break;
        }
        if (map_drop_t0_ < 0) {
            door_probe_log_.push_back("map: no arrow of " + fr + " that does not lead to " + tr + " already, or no room " + tr);
            map_drop_t0_ = frame_no;
        }
    }
    // under the mouse: a keypad, an arrow's head, an arrow, a room
    const ImVec2 m = io.MousePos;
    const bool dragging = !map_drag_key_.empty();
    int hov_room = -1, hov_arrow = -1, head = -1, hov_kp = -1;
    // 11.11.2026 (S37r): a room's row under the mouse on the Map tab - that room lit as under the mouse here (its edge, its name,
    // its doors' arrows)
    if (!hov && !dragging && map_list_hov_ >= 0 && map_list_hov_ < (int)map_rooms_.size()) hov_room = map_list_hov_;
    std::vector<int> names_up;   // (S95) the rooms whose names the mouse brings up: every room under it
    int on_name = -1;
    bool names_kept = false;   // (S95) the names brought up kept: no other name brought up over them
    if (hov || dragging) {
        hov_room = map_room_at((m.x - c0.x - map_off_[0]) / z, (m.y - c0.y - map_off_[1]) / z, &names_up);
        // 30.11.2026 (S95): a room's name under the mouse - that room (ST510's name on the plate it shares with ST50B: ST510); the
        // names the mouse brought up stay while it is on a name (no name moves from under it) or in their box (the names and the
        // point they came up at: the way from a small plate to its names). Second review: 0.3 s on no name over a plate whose room
        // is not among them - they go, that plate's names come up; on a name that fits the rooms under the mouse come up too (a
        // small room under a big one's name)
        if (names_now) {
            const int plate_room = hov_room;
            bool on_fit = false;
            on_name = map_name_at(m.x, m.y, &on_fit);
            if (on_name >= 0) hov_room = on_name;
            const bool in_box = m.x >= map_names_box_[0] && m.x <= map_names_box_[2] && m.y >= map_names_box_[1] && m.y <= map_names_box_[3];
            const bool other = on_name < 0 && plate_room >= 0 && std::find(map_names_up_.begin(), map_names_up_.end(), plate_room) == map_names_up_.end();
            if (!other) map_names_other_t_ = -1;
            else if (map_names_other_t_ < 0) map_names_other_t_ = ImGui::GetTime();
            const bool linger = other && ImGui::GetTime() - map_names_other_t_ >= 0.3;
            if (on_name >= 0 || (in_box && !map_names_up_.empty() && !linger)) {
                std::vector<int> add;
                if (on_fit) add.swap(names_up);   // the rooms under the mouse
                if (on_name >= 0) add.push_back(on_name);
                names_up = map_names_up_;
                for (int u : add)
                    if (std::find(names_up.begin(), names_up.end(), u) == names_up.end()) names_up.push_back(u);
                names_kept = true;
            }
        } else
            map_names_other_t_ = -1;
        float best = 6.0f, hbest = 10.0f, kbest = 8.0f;
        for (int i = 0; i < (int)badges.size() && !dragging; i++) {
            const float dx = badges[i].p.x - m.x, dy = badges[i].p.y - m.y, dd = sqrtf(dx * dx + dy * dy);
            if (dd < kbest) {
                kbest = dd;
                hov_kp = i;
            }
        }
        for (int i = 0; i < (int)arrows.size() && !dragging && hov_kp < 0 && on_name < 0; i++) {   // (S95) a name is over the arrows
            const Arrow& a = arrows[i];
            const float vx = a.p1.x - a.p0.x, vy = a.p1.y - a.p0.y, l2 = vx * vx + vy * vy;
            const float t = l2 > 0 ? std::clamp(((m.x - a.p0.x) * vx + (m.y - a.p0.y) * vy) / l2, 0.0f, 1.0f) : 0;
            const float ex = a.p0.x + vx * t - m.x, ey = a.p0.y + vy * t - m.y, dist = sqrtf(ex * ex + ey * ey);
            if (dist < best) {
                best = dist;
                hov_arrow = i;
            }
            const float hx = a.p1.x - m.x, hy = a.p1.y - m.y, hd = sqrtf(hx * hx + hy * hy);
            if (!a.d->key.empty() && hd < hbest) {
                hbest = hd;
                head = i;
            }
        }
    } else
        map_names_other_t_ = -1;
    map_hov_ = hov_room;   // (S95, second review) the room the tooltip names: --map-drop lets go on TO by it
    map_hov_frame_ = frame_no;
    if ((head >= 0 || hov_kp >= 0) && !dragging) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        map_msg_drop_ = true;   // (S95) the message goes as the mouse lets go: the map under the click does not move up a line
        if (hov_kp >= 0) {
            map_msg_.clear();
            if (find_go_line(badges[hov_kp].k->line)) return;   // the keypad's line in Script
        } else if (head >= 0) {
            map_drag_room_ = map_rooms_[arrows[head].from].stem;
            map_drag_key_ = arrows[head].d->key;
            map_drag_to_ = arrows[head].d->to;
        } else if (hov_room >= 0)
            map_press_ = map_rooms_[hov_room].stem;
        else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            map_zoom_ = 0;   // fit (the next frame)
    }
    // 17.12.2026 (S166): Ctrl+C / Ctrl+V - the room under the mouse (the map's or the Map tab's row), else its floor: a floor's name
    // or a plate of no room, its button on the bar; a right click (not a drag of the view) - the menu
    int hov_blk = -1;
    if (hov && hov_room >= 0) hov_blk = map_rooms_[hov_room].block;
    else if (hov)
        for (int bi = 0; bi < (int)map_blocks_.size() && hov_blk < 0; bi++) {
            const MapBlock& b = map_blocks_[bi];
            const ImVec2 a = S(b.box[0], b.box[1]), e = S(b.box[2], b.box[3]);
            if (m.x >= a.x && m.x <= e.x && m.y >= a.y - ImGui::GetFontSize() - 4 && m.y <= e.y) hov_blk = bi;
        }
    else if (lxc_bar_hov_ >= 0) hov_blk = lxc_bar_hov_;
    lights_copy_keys(hov_room, hov_blk);
    if (hov && (hov_room >= 0 || hov_blk >= 0) && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16 && !lxc_.on) {
        lxc_ctx_ = hov_room >= 0 ? map_rooms_[hov_room].stem : std::string();
        lxc_ctx_blk_ = hov_blk;
        ImGui::OpenPopup("##mapcopyctx");
    }
    // draw: the canvas, the blocks' names, the plates of the game's map with no room of the disc, the rooms (the big ones first:
    // a small one over a big one stays seen) - a room on a plate: the plate and its edge (S33: no pictures); the door marks
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    dl->PushClipRect(c0, ImVec2(cx1, cy1), true);
    dl->AddRectFilled(c0, ImVec2(cx1, cy1), IM_COL32(18, 20, 24, 255));
    for (const MapBlock& b : map_blocks_) {
        const ImVec2 p = S(b.box[0], b.box[1]);
        dl->AddText(font, fs, ImVec2(p.x, p.y - fs - 4), IM_COL32(150, 156, 168, 255), b.name.c_str());
    }
    auto poly_draw = [&](const std::vector<std::array<float, 2>>& pts, ImU32 fill, ImU32 edge, float th) {
        ImVec2 v[8];
        const int k = std::min(8, (int)pts.size());
        for (int j = 0; j < k; j++) v[j] = S(pts[j][0], pts[j][1]);
        if (fill) dl->AddConvexPolyFilled(v, k, fill);
        if (edge) dl->AddPolyline(v, k, edge, ImDrawFlags_Closed, th);
    };
    const float mark_th = std::clamp(kPx * z, 1.5f, 4.0f);
    {
        std::set<std::pair<int, int>> used;
        for (const MapRoom& r : map_rooms_)
            if (r.plate >= 0) used.insert({r.block, r.plate});
        for (int bi = 0; bi < (int)map_blocks_.size(); bi++) {
            const MapBlock& b = map_blocks_[bi];
            for (int p : b.plates) {
                if (used.count({bi, p}) || p >= (int)map_plates_.size()) continue;
                const GamePlate& g = map_plates_[p];
                for (const auto& poly : g.polys) {
                    std::vector<std::array<float, 2>> pts;
                    for (const auto& v : poly) pts.push_back({b.sx + v[0] * kPx, b.sy + v[1] * 0.5f * kPx});
                    poly_draw(pts, IM_COL32(30, 38, 34, 255), IM_COL32(80, 90, 84, 255), 1.0f);
                }
                for (const GameMark& m : g.marks)
                    dl->AddLine(S(b.sx + m.x * kPx, b.sy + m.y * 0.5f * kPx), S(b.sx + (m.x + (m.t == 4 ? 0 : 4)) * kPx, b.sy + (m.y + (m.t == 4 ? 8 : 0)) * 0.5f * kPx),
                                IM_COL32(150, 150, 150, 255), mark_th);
            }
        }
    }
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    auto area = [&](int i) { const MapRoom& r = map_rooms_[i]; return (double)(r.pb[2] - r.pb[0]) * (double)(r.pb[3] - r.pb[1]); };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return area(a) > area(b); });
    yours_map_drawn_.clear();   // 10.11.2026 (S37c): the rooms the player baked - their plates green, a check after the name
    for (int i : order) {
        const MapRoom& r = map_rooms_[i];
        const ImVec2 p0 = S(r.pb[0], r.pb[1]), p1 = S(r.pb[2], r.pb[3]);
        if (off_canvas(p0, p1)) continue;
        const bool target = dragging && i == hov_room;
        const YourBake* yb = yours_of(r.stem);
        const bool baked = yb && yb->kind[0] == 1;
        // 09.11.2026 (S33, the player: "as the game shows it, without the pictures"): a room - its plate; with none - its box
        if (r.plate >= 0)
            for (const auto& pts : r.poly)
                poly_draw(pts, baked ? IM_COL32(48, 100, 62, 255) : IM_COL32(40, 58, 48, 255), 0, 0);
        else
            dl->AddRectFilled(p0, p1, baked ? IM_COL32(54, 100, 70, 255) : IM_COL32(52, 58, 68, 255));
        if (target)
            for (const auto& pts : r.poly) poly_draw(pts, IM_COL32(110, 220, 120, 50), 0, 0);
        const ImU32 edge = target ? IM_COL32(110, 220, 120, 255) : i == hov_room ? IM_COL32(220, 225, 235, 255)
                         : r.plate >= 0 ? IM_COL32(120, 134, 126, 200) : IM_COL32(110, 118, 132, 80);
        const float eth = target ? 2.5f : i == hov_room ? 1.8f : 1.0f;
        for (const auto& e : r.edges) dl->AddLine(S(e[0], e[1]), S(e[2], e[3]), edge, eth);
    }
    for (const MapRoom& r : map_rooms_)   // the door marks of the plates, white as the game draws them
        for (const auto& m : r.marks) dl->AddLine(S(m[0], m[1]), S(m[2], m[3]), IM_COL32(235, 235, 235, 255), mark_th);
    // the doors: their zones, the arrows
    const int focus = dragging ? -1 : hov_room;
    // 01.11.2026 (batch1): a door led elsewhere whose arrival is not picked yet (door_unpicked_, while its line is as it was left)
    auto unpicked = [&](const std::string& stem, const MapDoor& d) {
        auto u = d.key.empty() ? door_unpicked_.end() : door_unpicked_.find(stem + " " + d.key);
        if (u == door_unpicked_.end() || u->second.b.size() < 48) return false;
        const uint8_t* p = u->second.b.data();
        return le16(p + 28) == d.to && s16(p + 30) == d.x && s16(p + 32) == d.y && s16(p + 34) == d.z && s16(p + 36) == d.rot;
    };
    for (int i = 0; i < (int)arrows.size(); i++) {
        const Arrow& a = arrows[i];
        if (off_canvas(ImVec2(std::min(a.p0.x, a.p1.x) - 10, std::min(a.p0.y, a.p1.y) - 10), ImVec2(std::max(a.p0.x, a.p1.x) + 10, std::max(a.p0.y, a.p1.y) + 10)))
            continue;
        const bool hot = i == hov_arrow || i == head, lit = focus >= 0 && (a.from == focus || a.to == focus);
        const MapRoom& r = map_rooms_[a.from];
        const ImVec2 q[4] = {P(r, (float)a.d->q[0], (float)a.d->q[1]), P(r, (float)a.d->q[2], (float)a.d->q[3]), P(r, (float)a.d->q[4], (float)a.d->q[5]),
                             P(r, (float)a.d->q[6], (float)a.d->q[7])};
        if (fabsf(q[0].x - q[2].x) + fabsf(q[0].y - q[2].y) > 5) dl->AddPolyline(q, 4, IM_COL32(120, 175, 235, hot || lit ? 210 : 100), ImDrawFlags_Closed, 1.0f);
        const int al = hot || lit ? 255 : a.away ? 60 : 210;
        const ImU32 col = hot ? IM_COL32(255, 220, 80, 255) : a.stub ? IM_COL32(195, 165, 240, al) : IM_COL32(120, 175, 235, al);
        const float th = hot ? 2.5f : lit ? 2.0f : 1.4f;
        const float vx = a.p1.x - a.p0.x, vy = a.p1.y - a.p0.y, vl = sqrtf(vx * vx + vy * vy);
        if (a.d->lock && vl > 1) {   // locked: dashed
            for (float t = 0; t < vl; t += 7.0f) {
                const float t1 = std::min(vl, t + 4.0f);
                dl->AddLine(ImVec2(a.p0.x + vx * t / vl, a.p0.y + vy * t / vl), ImVec2(a.p0.x + vx * t1 / vl, a.p0.y + vy * t1 / vl), col, th);
            }
        } else
            dl->AddLine(a.p0, a.p1, col, th);
        const float hl = std::min(9.0f, vl * 0.6f), hwd = hl * 0.5f;
        const ImVec2 b(a.p1.x - a.dir.x * hl, a.p1.y - a.dir.y * hl);
        dl->AddTriangleFilled(a.p1, ImVec2(b.x - a.dir.y * hwd, b.y + a.dir.x * hwd), ImVec2(b.x + a.dir.y * hwd, b.y - a.dir.x * hwd), col);
        if (unpicked(r.stem, *a.d)) {
            dl->AddCircleFilled(b, 4.5f, IM_COL32(10, 11, 14, 230));
            dl->AddCircleFilled(b, 3.0f, IM_COL32(255, 150, 60, 255));
        }
        if (a.stub && (hot || lit || (r.pb[2] - r.pb[0]) * z > 70)) {   // where it leads, at its head
            const std::string t = room_code(a.d->to);
            const ImVec2 ts = font->CalcTextSizeA(fs * 0.85f, FLT_MAX, 0, t.c_str());
            const ImVec2 tp(a.p1.x + a.dir.x * 4 - (a.dir.x < 0 ? ts.x : 0), a.p1.y + a.dir.y * 4 - (a.dir.y < 0 ? ts.y : 0));
            dl->AddRectFilled(ImVec2(tp.x - 2, tp.y - 1), ImVec2(tp.x + ts.x + 2, tp.y + ts.y + 1), IM_COL32(10, 11, 14, 190), 2);
            dl->AddText(font, fs * 0.85f, tp, IM_COL32(205, 185, 245, 255), t.c_str());
        }
    }
    // the rooms' names over everything, at the corner of a room's biggest polygon (where they fit, the room under the mouse always;
    // S95: every room under the mouse - a room on the plate of another shows its name to be clicked). Second review: the names that
    // fit first, then the others - a name brought up never pushes a name that fits a line lower
    std::vector<ImVec2> name_end(map_rooms_.size(), ImVec2(-1, -1));   // (S37c) where a name ends (the marks after it)
    std::vector<std::array<float, 4>> name_at;   // (S37c) the names drawn: a room on the plate of another (the same corner) - a line lower
    std::vector<MapName> names;   // (S95) the names drawn, for the mouse of the next frame
    float ubox[4] = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};   // (S95) the names the mouse brought up
    for (int pass = 0; pass < 2; pass++)
        for (int i : order) {
            const MapRoom& r = map_rooms_[i];
            const ImVec2 p0 = S(r.lb[0], r.lb[1]), p1 = S(r.lb[2], r.lb[3]);
            if (off_canvas(p0, p1)) continue;
            auto ci = cache_.find(r.f);
            const bool unsaved = ci != cache_.end() && ci->second->ed.unsaved();
            const std::string t = r.stem + (unsaved ? " *" : "");
            const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str());
            const bool fits = ts.x + 8 <= p1.x - p0.x && ts.y + 6 <= p1.y - p0.y;
            const bool up = std::find(names_up.begin(), names_up.end(), i) != names_up.end();
            if (pass == 0 ? !fits : fits || (!up && (i != hov_room || names_kept))) continue;   // (S95) kept: the room under the mouse waits
            ImVec2 tp(std::max(p0.x, c0.x) + 4, std::max(p0.y, c0.y) + 3);
            for (int k = 0; k < 4; k++) {
                bool hit = false;
                for (const auto& a : name_at)
                    hit = hit || (tp.x < a[2] && tp.x + ts.x > a[0] && tp.y < a[3] && tp.y + ts.y > a[1]);
                if (!hit) break;
                tp.y += ts.y + 3;
            }
            name_at.push_back({tp.x - 2, tp.y - 1, tp.x + ts.x + 2, tp.y + ts.y + 1});
            names.push_back({i, {tp.x - 2, tp.y - 1, tp.x + ts.x + 2, tp.y + ts.y + 1}, fits});
            if (!fits && up) {   // (S95) brought up by the mouse: the box keeps it up
                ubox[0] = std::min(ubox[0], tp.x - 2);
                ubox[1] = std::min(ubox[1], tp.y - 1);
                ubox[2] = std::max(ubox[2], tp.x + ts.x + 2);
                ubox[3] = std::max(ubox[3], tp.y + ts.y + 1);
            }
            dl->AddRectFilled(ImVec2(tp.x - 2, tp.y - 1), ImVec2(tp.x + ts.x + 2, tp.y + ts.y + 1), IM_COL32(10, 11, 14, 170), 2);
            dl->AddText(font, fs, tp, unsaved ? IM_COL32(255, 220, 120, 255) : IM_COL32(230, 232, 236, 255), t.c_str());
            name_end[i] = ImVec2(tp.x + ts.x + 2, tp.y + ts.y * 0.5f);
        }
    map_names_ = std::move(names);   // (S95) for the mouse of the next frame
    map_names_up_ = names_up;
    if (ubox[0] <= ubox[2]) {   // (S95) their box: the names and the point they came up at (kept: the box they came up with)
        float b[4] = {ubox[0] - 4, ubox[1] - 4, ubox[2] + 4, ubox[3] + 4};
        const bool was = names_kept && map_names_box_[0] <= map_names_box_[2];
        const float at[4] = {was ? map_names_box_[0] : m.x - 4, was ? map_names_box_[1] : m.y - 4, was ? map_names_box_[2] : m.x + 4,
                             was ? map_names_box_[3] : m.y + 4};
        b[0] = std::min(b[0], at[0]);
        b[1] = std::min(b[1], at[1]);
        b[2] = std::max(b[2], at[2]);
        b[3] = std::max(b[3], at[3]);
        memcpy(map_names_box_, b, sizeof b);
    } else {
        map_names_box_[0] = map_names_box_[1] = 0;
        map_names_box_[2] = map_names_box_[3] = -1;
    }
    memcpy(map_names_view_, view_now, sizeof view_now);
    map_names_frame_ = frame_no;
    map_names_gen_ = map_layout_gen_;
    // 10.11.2026 (S37c): baked by the player - a green check (the room), a gold dot (its lights), a blue dot (its collision),
    // after its name (where the name does not fit - at the corner)
    for (int i : order) {
        const MapRoom& r = map_rooms_[i];
        const YourBake* yb = yours_of(r.stem);
        if (!yb || !yb->any()) continue;
        const YourBake b = *yb;
        const ImVec2 p0 = S(r.lb[0], r.lb[1]), p1 = S(r.lb[2], r.lb[3]);
        if (off_canvas(p0, p1)) continue;
        const ImVec2 at = name_end[i].x >= 0 ? ImVec2(name_end[i].x + 9, name_end[i].y) : ImVec2(std::max(p0.x, c0.x) + 9, std::max(p0.y, c0.y) + 9);
        float x = at.x;
        if (b.kind[0] == 1) {
            dl->AddCircleFilled(ImVec2(x, at.y), 7.0f, IM_COL32(10, 11, 14, 220));
            const ImVec2 ck[3] = {ImVec2(x - 3.6f, at.y + 0.2f), ImVec2(x - 1.0f, at.y + 2.9f), ImVec2(x + 3.8f, at.y - 3.0f)};
            dl->AddPolyline(ck, 3, IM_COL32(115, 225, 140, 255), 0, 2.2f);
            x += 15;
        }
        for (int k = 1; k < 3; k++) {
            if (b.kind[k] != 1) continue;
            dl->AddCircleFilled(ImVec2(x, at.y), 5.5f, IM_COL32(10, 11, 14, 220));
            dl->AddCircleFilled(ImVec2(x, at.y), 3.8f, k == 1 ? IM_COL32(255, 210, 90, 255) : IM_COL32(140, 200, 255, 255));
            x += 12;
        }
        yours_map_drawn_.insert(r.stem);
    }
    // the keypads, their codes while there is room for them
    map_kp_drawn_ = 0;
    for (int i = 0; i < (int)badges.size(); i++) {
        const Badge& b = badges[i];
        if (b.p.x < c0.x - 8 || b.p.x > cx1 + 8 || b.p.y < c0.y - 8 || b.p.y > cy1 + 8) continue;
        const float h = i == hov_kp ? 6.0f : 4.5f;
        dl->AddRectFilled(ImVec2(b.p.x - h - 1.5f, b.p.y - h - 1.5f), ImVec2(b.p.x + h + 1.5f, b.p.y + h + 1.5f), IM_COL32(10, 11, 14, 230), 2);
        dl->AddRectFilled(ImVec2(b.p.x - h, b.p.y - h), ImVec2(b.p.x + h, b.p.y + h), i == hov_kp ? IM_COL32(255, 240, 140, 255) : IM_COL32(240, 200, 60, 255), 1.5f);
        map_kp_drawn_++;
        if (z > 0.02f || i == hov_kp) {
            const std::string dg = kp_digits(b.k->row);
            if (!dg.empty()) {
                const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, dg.c_str()), tp(b.p.x + h + 5, b.p.y - ts.y / 2);
                dl->AddRectFilled(ImVec2(tp.x - 2, tp.y - 1), ImVec2(tp.x + ts.x + 2, tp.y + ts.y + 1), IM_COL32(10, 11, 14, 200), 2);
                dl->AddText(font, fs, tp, IM_COL32(250, 215, 90, 255), dg.c_str());
            }
        }
    }
    if (dragging) {   // the dragged head follows the mouse from its door
        for (auto& a : arrows)
            if (map_rooms_[a.from].stem == map_drag_room_ && a.d->key == map_drag_key_) {
                dl->AddLine(a.p0, m, IM_COL32(255, 255, 255, 210), 2.0f);
                dl->AddCircleFilled(m, 4.0f, IM_COL32(255, 255, 255, 230));
                break;
            }
    }
    dl->PopClipRect();
    // what is under the mouse
    if (dragging)
        ImGui::SetTooltip("%s", hov_room >= 0 ? strfmt("Leads to %s", room_label(map_rooms_[hov_room].id).c_str()).c_str() : "Let go over a room");
    else if (hov && hov_kp >= 0) {
        const FindKeypad& k = *badges[hov_kp].k;
        const std::string dg = kp_digits(k.row);
        ImGui::SetTooltip("%s", (strfmt("Keypad of %s", k.room.c_str()) + (k.zone ? strfmt(", zone %d", k.zone_index) : std::string(" (the room's events open it)")) +
                                 "\nCode: " + (dg.empty() ? std::string("?") : dg) + " (the Codes table)\nClick: its line in Script").c_str());
    } else if (hov && (head >= 0 || hov_arrow >= 0)) {
        const Arrow& a = arrows[head >= 0 ? head : hov_arrow];
        const MapDoor& d = *a.d;
        int r = d.rot & 4095;
        if (r >= 2048) r -= 4096;
        ImGui::BeginTooltip();
        ImGui::Text("%s, zone %d: door to %s", map_rooms_[a.from].stem.c_str(), d.zone, room_label(d.to).c_str());
        const int dp[3] = {d.x, d.y, d.z};   // metres, up positive, as the field
        ImGui::TextDisabled("Arrival %s, facing %d°", pos_text(dp, "xyz").c_str(), (int)lround(r * 360.0 / 4096.0));
        if (unpicked(map_rooms_[a.from].stem, d)) ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "Arrival not picked yet");
        if (d.lock) ImGui::TextDisabled("%s", door_lock_text(d.lock).c_str());
        if (a.away) ImGui::TextDisabled("Where she arrives is away from it on the map");
        if (!d.key.empty()) ImGui::TextDisabled("Drag the head onto a room: the door leads there");
        else ImGui::TextDisabled("Its script line has no @ / # label: the head does not drag");
        ImGui::EndTooltip();
    } else if (hov && hov_room >= 0) {
        const MapRoom& r = map_rooms_[hov_room];
        int out = 0, in = 0;
        for (auto& a : arrows) {
            out += a.from == hov_room;
            in += a.to == hov_room && a.from != hov_room;
        }
        const std::string where = r.plate < 0 ? (map_plates_.empty() ? std::string() : std::string("\nThe game's map has no plate of it"))
                                  : r.twin >= 0 ? "\nOn the plate of " + map_rooms_[r.twin].stem + " (the same room)" : std::string();
        const std::string mine = yours_tip(r.stem);   // (S37c) what the player baked of it
        ImGui::SetTooltip("%s", (strfmt("%s\nDoors out %d, in %d", room_label(r.id).c_str(), out, in) + where + (mine.empty() ? "" : "\n" + mine) +
                                 "\nClick: open the room").c_str());
    }
    if (map_msg_drop_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // (S95) let go: the message of before the click goes
        map_msg_.clear();
        map_msg_drop_ = false;
    }
    // let go: a head over a room - the door leads there (one step), its arrival next; a click on a room - the room
    if (dragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const DiscFile* src = nullptr;
        for (auto& r : map_rooms_)
            if (r.stem == map_drag_room_) src = r.f;
        if (src && hov_room >= 0 && map_rooms_[hov_room].id != map_drag_to_ && map_rooms_[hov_room].f != src) {
            std::string why;
            if (door_set(src, map_drag_key_, map_rooms_[hov_room].id, nullptr, why)) {
                map_ask_from_ = src;
                map_ask_to_ = map_rooms_[hov_room].f;
                map_ask_key_ = map_drag_key_;
                ImGui::OpenPopup("##mapask");
            } else {
                map_msg_ = why;
                map_msg_bad_ = true;
            }
        }
        map_drag_key_.clear();
        map_drag_room_.clear();
        map_drag_to_ = -1;
    }
    if (!map_press_.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const std::string pressed = map_press_;
        map_press_.clear();
        if (hov_room >= 0 && map_rooms_[hov_room].stem == pressed && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16) {
            const DiscFile* f = map_rooms_[hov_room].f;
            room_open(f);   // the Room tab, its page (15.12.2026, S141: Library shows a room in place; the map keeps this)
            open_req_ = f;
            return;
        }
    }
    // --map-drop: what it did - 12 frames after it let go (S95, second review: map_drop_probe lets go when TO is under the mouse;
    // no door: 30 frames after the start)
    if (!map_drop_req_.empty() && map_drop_t0_ >= 0 &&
        (map_drop_key_.empty() ? frame_no >= map_drop_t0_ + 30 : map_drop_up_ >= 0 && frame_no >= map_drop_up_ + 12)) {
        const size_t cm = map_drop_req_.find(',');
        const std::string fr_s = upper(map_drop_req_.substr(0, cm)), to_s = cm == std::string::npos ? std::string() : upper(map_drop_req_.substr(cm + 1));
        const DiscFile* fr = nullptr;
        for (auto& r : map_rooms_)
            if (r.stem == fr_s) fr = r.f;
        std::string now = "?", step, arr = "?";
        if (fr)
            for (const MapDoor& d : map_room_doors(*fr))
                if (d.key == map_drop_key_) {
                    now = room_code(d.to);
                    arr = strfmt("%d %d %d, facing %d", d.x, d.y, d.z, d.rot);
                }
        if (fr && cache_.count(fr) && !cache_[fr]->ed.undo.empty()) step = cache_[fr]->ed.undo.back().what;
        door_probe_log_.push_back(strfmt("map: the door leads to %s now; undo step: %s; popup open: %s", now.c_str(), step.c_str(),
                                         ImGui::IsPopupOpen("##mapask") ? "yes" : "no"));
        if (!map_drop_key_.empty() && now != to_s) door_probe_log_.push_back(strfmt("FAIL map: the door leads to %s, not to %s", now.c_str(), to_s.c_str()));
        // (batch1) the arrival it took: from a door that arrives there (door_arrival_guess) or the old room's point
        auto un = fr ? door_unpicked_.find(fr->stem + " " + map_drop_key_) : door_unpicked_.end();
        door_probe_log_.push_back(strfmt("map: arrival %s; %s; doors of the rooms found: %s", arr.c_str(),
                                         un == door_unpicked_.end() ? "not marked as not picked"
                                         : un->second.from.empty() ? "the old point, marked as not picked"
                                                                   : ("taken from a door of " + un->second.from + ", marked as not picked").c_str(),
                                         door_in_ready_.load() ? "yes" : "no"));
        std::string rep;
        for (auto& l : door_probe_log_) rep += l + "\n";
        if (!shot_path.empty()) write_text(u8path(shot_path + ".map.txt"), rep);
        map_drop_req_.clear();
    }
    lights_copy_window();   // 17.12.2026 (S166): the right click's menu, Ctrl+V's question, the floor's window
    if (ImGui::BeginPopup("##mapask")) {
        if (map_ask_from_ && map_ask_to_) {
            ImGui::Text("%s: the door leads to %s now", room_label(*map_ask_from_).c_str(), room_label(*map_ask_to_).c_str());
            // where its arrival is now; Pick is the default (Enter), the other button says what it keeps
            auto u = door_unpicked_.find(map_ask_from_->stem + " " + map_ask_key_);
            const bool copied = u != door_unpicked_.end() && !u->second.from.empty();
            const std::string where = copied ? strfmt("Its arrival is taken from a door of %s for now", room_label(u->second.from).c_str())
                                             : std::string("Its arrival is still the point of the old room");
            ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", where.c_str());
            if (ImGui::Button("Pick arrival point") || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
                ImGui::CloseCurrentPopup();
                door_pick_begin(map_ask_from_, map_ask_key_, map_ask_to_, true);
            }
            ImGui::SameLine();
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);   // Enter stays Pick's
            if (ImGui::Button(copied ? "Keep it" : "Keep the old point")) ImGui::CloseCurrentPopup();
            ImGui::PopItemFlag();
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- 17.12.2026 (S166) the lights of rooms copied on the map
// (ui_lights.cpp lights_copy_tick). The player: "copy from any one room onto any other room - I just point, Ctrl+C, Ctrl+V ... and
// a floor onto a floor at once, all the matching rooms; a room that is not there is just not copied; you know the same rooms by
// their structure and names - this one a copy of that one with small changes." The same room (map_layout puts them in map_same_):
// the same plan in their own mm (the floors and walls of their collision: ST114 and ST10E, one room before and after, each on its
// own plate), or the same bounds and camera zones (as the map puts a copy on the plate of the room it copies: stages 7 to 9 on
// rooms of floors 3, 5, 6); of two the same name's (ST303 for ST703) first
bool App::map_same_room(const std::string& a, const std::string& b) const {
    return map_same_rank(a, b) > 0.f;
}

float App::map_same_rank(const std::string& a, const std::string& b) const {
    if (a == b) return 0.f;
    auto it = map_same_.find(std::make_pair(a, b));
    return it != map_same_.end() ? it->second : 0.f;
}

// Ctrl+C on a room: its lights as its Light sources page has them now (the clipboard keeps them so)
void App::lights_clip_room(const std::string& stem) {
    const MapRoom* r = nullptr;
    for (const MapRoom& o : map_rooms_)
        if (o.stem == stem) r = &o;
    if (!r || !r->f) return;
    LxClip c;
    c.kind = 1;
    c.name = stem;
    c.block = r->block;
    c.snap.from = r->f;
    c.snap.snap = true;
    if (!lights_room_now(*r->f, c.snap, &c.what)) {
        lxc_line_ = strfmt(T("%s: no lights to copy", "%s: копировать нечего, ламп нет"), stem.c_str());
        return;
    }
    lxc_clip_ = c;
    lxc_line_.clear();
    std::fprintf(stderr, "lights clip: %s, %d lights (%s)%c", stem.c_str(), (int)c.snap.v.size(), c.what.c_str(), 10);
}

// Ctrl+C on a floor (its name or a plate of no room on the map, its button on the bar): its rooms - their lights as they have them
// when pasted
void App::lights_clip_floor(int blk) {
    if (blk < 0 || blk >= (int)map_blocks_.size()) return;
    LxClip c;
    c.kind = 2;
    c.block = blk;
    c.name = map_blocks_[blk].name;
    lxc_clip_ = c;
    lxc_line_.clear();
    std::fprintf(stderr, "lights clip: %s%c", c.name.c_str(), 10);
}

// Ctrl+V: a room's lights into the room under the mouse (its question first), a floor's into the same rooms of the floor under it
// (its window)
void App::lights_paste_at(const std::string& stem, int blk) {
    if (lxc_.on || lmb_.on || job_ != nullptr) return;
    if (lxc_clip_.kind == 1) {
        if (stem.empty()) lxc_line_ = T("Ctrl+V on a room pastes the lights copied", "Ctrl+V на комнате вставляет скопированный свет");
        else if (stem == lxc_clip_.name) lxc_line_ = T("The lights copied are of this room", "Скопирован свет этой же комнаты");
        else {
            lxc_paste_ = stem;
            lxc_paste_open_ = true;
        }
    } else if (lxc_clip_.kind == 2 && blk >= 0 && blk < (int)map_blocks_.size()) {
        lxc_from_blk_ = lxc_clip_.block;
        lxc_to_blk_ = blk;
        lxc_open_ = true;
    } else if (lxc_clip_.kind == 0)
        lxc_line_ = T("Nothing copied: Ctrl+C on a room or a floor's name first", "Ничего не скопировано: сначала Ctrl+C на комнате или имени этажа");
}

// the keys over the map: the room under the mouse (the map's or the Map tab's row), else the floor
void App::lights_copy_keys(int room, int blk) {
    if (map_3d_ || lxc_.on || lmb_.on) return;
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    const std::string stem = room >= 0 && room < (int)map_rooms_.size() ? map_rooms_[room].stem : std::string();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) {
        if (!stem.empty()) lights_clip_room(stem);
        else if (blk >= 0) lights_clip_floor(blk);
    } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V) && (!stem.empty() || blk >= 0))
        lights_paste_at(stem, blk);
}

// the right click's menu, Ctrl+V's question on a room, the floor's window
void App::lights_copy_window() {
    const ImVec4 warn(1.0f, 0.72f, 0.3f, 1.0f);
    auto room_of = [&](const std::string& s) -> const MapRoom* {
        for (const MapRoom& r : map_rooms_)
            if (r.stem == s) return &r;
        return nullptr;
    };
    auto own_n = [&](const MapRoom& r) -> int {   // the room's own lights as saved (-1: none), once a window
        auto it = lxc_n_.find(r.stem);
        if (it != lxc_n_.end()) return it->second;
        std::vector<RoomLight> v;
        const int n = r.f && lights_own_saved(*r.f, &v, nullptr, nullptr) ? (int)v.size() : -1;
        lxc_n_[r.stem] = n;
        return n;
    };
    auto unsaved = [&](const MapRoom& r) {
        auto it = r.f ? cache_.find(r.f) : cache_.end();
        return it != cache_.end() && it->second->ed.loaded && it->second->ed.dirty_lights;
    };
    const bool idle = !lxc_.on && !lmb_.on && job_ == nullptr;
    if (ImGui::BeginPopup("##mapcopyctx")) {
        if (!lxc_ctx_.empty()) {
            ImGui::TextDisabled("%s", room_label(lxc_ctx_).c_str());
            ImGui::BeginDisabled(!idle);
            if (ImGui::MenuItem(T("Copy its lights###lxccopy", "Копировать его свет###lxccopy"), "Ctrl+C")) lights_clip_room(lxc_ctx_);
            if (lxc_clip_.kind == 1) {
                ImGui::BeginDisabled(lxc_clip_.name == lxc_ctx_);
                if (ImGui::MenuItem(strfmt(T("Paste the lights of %s###lxcpaste1", "Вставить свет %s###lxcpaste1"), lxc_clip_.name.c_str()).c_str(), "Ctrl+V"))
                    lights_paste_at(lxc_ctx_, lxc_ctx_blk_);
                ImGui::EndDisabled();
            }
            ImGui::EndDisabled();
        }
        if (lxc_ctx_blk_ >= 0 && lxc_ctx_blk_ < (int)map_blocks_.size()) {
            if (!lxc_ctx_.empty()) ImGui::Separator();
            const std::string& bn = map_blocks_[lxc_ctx_blk_].name;
            ImGui::BeginDisabled(!idle);
            if (ImGui::MenuItem(strfmt(T("Copy the lights of %s (its rooms)###lxccopyfl", "Копировать свет: %s (его комнаты)###lxccopyfl"), bn.c_str()).c_str(),
                                lxc_ctx_.empty() ? "Ctrl+C" : nullptr))
                lights_clip_floor(lxc_ctx_blk_);
            if (lxc_clip_.kind == 2 &&
                ImGui::MenuItem(strfmt(T("Paste the lights of %s into %s...###lxcpastefl", "Вставить свет %s в %s...###lxcpastefl"), lxc_clip_.name.c_str(), bn.c_str()).c_str(),
                                "Ctrl+V"))
                lights_paste_at(std::string(), lxc_ctx_blk_);
            ImGui::EndDisabled();
        }
        ImGui::EndPopup();
    }

    // Ctrl+V on a room: what goes, then Paste (Enter)
    const char* kAsk = T("Paste lights###lxcpasteask", "Вставка света###lxcpasteask");
    if (lxc_paste_open_) {
        ImGui::OpenPopup(kAsk);
        lxc_paste_open_ = false;
        lxc_n_.clear();
        // (S197) the same room by the map's measure, or by its walls: ST615 is ST605 with another floor plan
        const MapRoom* to = room_of(lxc_paste_);
        lxc_same_ = to && lxc_clip_.kind == 1 && map_same_room(lxc_clip_.name, to->stem);
        if (!lxc_same_ && to && to->f && lxc_clip_.kind == 1 && lxc_clip_.snap.from) {
            const Loaded* F = load(lxc_clip_.snap.from);
            const Loaded* L = load(to->f);
            F = load(lxc_clip_.snap.from);
            lxc_same_ = F && L && room_twin(F->c, L->c).same();
        }
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kAsk, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const MapRoom* to = room_of(lxc_paste_);
        const std::string& fn = lxc_clip_.name;
        if (!to || !to->f || lxc_clip_.kind != 1) ImGui::CloseCurrentPopup();
        else {
            ImGui::Text(T("The lights of %s (%d, %s) into %s.", "Свет %s (ламп: %d, %s) - в %s."), room_label(fn).c_str(), (int)lxc_clip_.snap.v.size(),
                        lxc_clip_.what.c_str(), room_label(to->stem).c_str());
            ImGui::TextUnformatted(T("Its lamps - the game's and yours - and its look (Room look) go, these come in; then Bake lights writes\n"
                                     "them with its light map. Undo (Ctrl+Z) in it brings its lights before back.",
                                     "Его лампы - игровые и твои - и вид (Room look) уходят, приходят эти; потом Bake lights пишет\n"
                                     "их с картой света. Undo (Ctrl+Z) в комнате возвращает прежний свет."));
            if (lxc_same_)
                ImGui::Text(T("The same room as %s: its emissive areas come too.", "Та же комната, что %s: светящиеся места тоже переходят."), fn.c_str());
            else
                ImGui::TextColored(warn, T("Not the same room as %s (its walls, floor plan, camera zones): the lamps stand where they\n"
                                           "are in %s; its emissive areas stay its own.",
                                           "Не та же комната, что %s (план пола, границы, зоны камер): лампы встанут, где они\n"
                                           "в %s; светящиеся места остаются её."),
                                   fn.c_str(), fn.c_str());
            const int nt = own_n(*to);
            if (nt >= 0) ImGui::TextColored(warn, T("It has %d lights of yours: replaced.", "В ней твоих ламп: %d, заменятся."), nt);
            if (unsaved(*to)) ImGui::TextColored(warn, "%s", T("Its light edits not saved are replaced too.", "Её несохранённые правки света тоже заменятся."));
            ImGui::BeginDisabled(!idle);
            const bool ok = ImGui::Button(T("Paste###lxcpastego", "Вставить###lxcpastego")) || (idle && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
            ImGui::EndDisabled();
            ImGui::SameLine();
            const bool no = ImGui::Button(T("Cancel###lxcpasteno", "Отмена###lxcpasteno")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            if (ok) {
                LxCopyPair p = lxc_clip_.snap;
                p.to = to->f;
                lights_copy_start({p});
                ImGui::CloseCurrentPopup();
            } else if (no) ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // a floor's lights into the same rooms of another floor (or of itself): a target its source, of two the surer, the same name's
    const char* kWin = T("Paste the lights of a floor###lxcopywin", "Вставка света этажа###lxcopywin");
    if (lxc_open_) {
        ImGui::OpenPopup(kWin);
        lxc_open_ = false;
        lxc_pick_.clear();
        lxc_n_.clear();
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(kWin, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted(T("Each room of To with the same room in From (the same floor plan and walls, or bounds and camera zones) gets\n"
                             "the lights that room has now: its lamps - the game's and yours - and its look go, these come in, Bake\n"
                             "lights writes them with its light map. A room with no same room there is not pasted. Undo (Ctrl+Z) in a\n"
                             "room brings its lights before back.",
                             "Каждая комната «Куда», у которой есть такая же в «Откуда» (тот же план пола и стен или те же границы и\n"
                             "зоны камер), получает свет той комнаты, как он у неё сейчас: её лампы - игровые и твои - и вид уходят,\n"
                             "приходят эти, Bake lights пишет их с картой света. Комната без такой же не трогается. Undo (Ctrl+Z) в\n"
                             "комнате возвращает её прежний свет."));
    ImGui::Separator();
    auto blk_name = [&](int b) { return b >= 0 && b < (int)map_blocks_.size() ? map_blocks_[b].name : std::string(T("(a floor)", "(этаж)")); };
    for (int side = 0; side < 2; side++) {
        int& bk = side ? lxc_to_blk_ : lxc_from_blk_;
        ImGui::SetNextItemWidth(220);
        if (side) ImGui::SameLine();
        if (ImGui::BeginCombo(side ? T("To###lxcbto", "Куда###lxcbto") : T("From###lxcbfrom", "Откуда###lxcbfrom"), blk_name(bk).c_str())) {
            for (int b = 0; b < (int)map_blocks_.size(); b++)
                if (ImGui::Selectable((map_blocks_[b].name + "##lxcb" + std::to_string(side) + "_" + std::to_string(b)).c_str(), b == bk)) bk = b;
            ImGui::EndCombo();
        }
    }
    struct Row { const MapRoom* from; const MapRoom* to; int nf, nt; };
    std::vector<Row> rows;
    std::string none;   // the rooms of From with no same room in To
    int none_n = 0;
    if (lxc_from_blk_ >= 0 && lxc_to_blk_ >= 0) {
        std::set<std::string> used;
        for (const MapRoom& o : map_rooms_) {
            if (o.block != lxc_to_blk_) continue;
            const MapRoom* best = nullptr;
            float bk = 0.f;
            for (const MapRoom& r : map_rooms_) {
                if (r.block != lxc_from_blk_) continue;
                float k = map_same_rank(r.stem, o.stem);
                if (k <= 0.f) continue;
                if (r.stem.size() > 3 && o.stem.size() > 3 && r.stem.substr(3) == o.stem.substr(3)) k += 1.f;   // the same name (ST303, ST703)
                if (k > bk) {
                    bk = k;
                    best = &r;
                }
            }
            if (!best) continue;
            rows.push_back(Row{best, &o, own_n(*best), own_n(o)});
            used.insert(best->stem);
        }
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.from->stem != b.from->stem ? a.from->stem < b.from->stem : a.to->stem < b.to->stem; });
        for (const MapRoom& r : map_rooms_)
            if (r.block == lxc_from_blk_ && !used.count(r.stem)) {
                bool any = false;
                for (const MapRoom& o : map_rooms_) any = any || (o.block == lxc_to_blk_ && map_same_room(r.stem, o.stem));
                if (!any) none += (none_n++ ? ", " : "") + r.stem;
            }
    }
    // the rows: ticked by default where the source has lights of its own (yours); into its own floor only rooms with none of their own.
    // A target once, no chain (a room a source and a target in one paste)
    std::vector<LxCopyPair> go;
    std::set<std::string> taken, srcs;
    const bool self = lxc_from_blk_ == lxc_to_blk_;
    if (rows.empty() && lxc_from_blk_ >= 0 && lxc_to_blk_ >= 0) ImGui::TextDisabled("%s", T("No same rooms there", "Таких же комнат там нет"));
    if (!rows.empty()) {
        ImGui::BeginChild("##lxcrows", ImVec2(640, std::min(380.f, 26.f * (float)rows.size() + 8.f)), true);
        for (const Row& w : rows) {
            const std::string key = w.from->stem + ">" + w.to->stem;
            const bool chain = taken.count(w.from->stem) || srcs.count(w.to->stem);
            const bool can = !taken.count(w.to->stem) && !chain;
            auto pk = lxc_pick_.find(key);
            bool on = can && (pk != lxc_pick_.end() ? pk->second : (w.nf >= 0 && (!self || w.nt < 0)));
            ImGui::BeginDisabled(!can);
            std::string lab = w.to->stem + "  <-  " + w.from->stem;
            lab += w.nf >= 0 ? strfmt(T("  (%d lights of yours)", "  (твоих ламп: %d)"), w.nf) : std::string(T("  (the game's lights)", "  (свет игры)"));
            if (ImGui::Checkbox((lab + "###lxcr" + key).c_str(), &on)) lxc_pick_[key] = on;
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s  <-  %s", room_label(w.to->stem).c_str(), room_label(w.from->stem).c_str());
            std::string note;
            if (chain) note = T("its source or target is in a paste above", "её источник или цель уже во вставке выше");
            else {
                if (w.nt >= 0) note = strfmt(T("has %d lights of yours: replaced", "в ней твоих ламп: %d, заменятся"), w.nt);
                if (unsaved(*w.to)) note += std::string(note.empty() ? "" : "; ") + T("its light edits not saved are replaced", "её несохранённые правки света заменятся");
                if (unsaved(*w.from)) note += std::string(note.empty() ? "" : "; ") + T("the source's edits not saved come too", "несохранённые правки источника тоже переходят");
            }
            if (!note.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", note.c_str());
            }
            if (on) {
                LxCopyPair p;
                p.from = w.from->f;
                p.to = w.to->f;
                go.push_back(p);
                taken.insert(w.to->stem);
                srcs.insert(w.from->stem);
            }
        }
        ImGui::EndChild();
    }
    if (none_n) {
        ImGui::TextDisabled(T("Not pasted (no same room in %s): %s", "Не переносятся (нет такой же в %s): %s"), blk_name(lxc_to_blk_).c_str(), none.c_str());
    }
    ImGui::BeginDisabled(go.empty() || !idle);
    const bool ok = ImGui::Button(strfmt(T("Paste into %d room%s###lxcgo", "Вставить в комнаты: %d###lxcgo"), (int)go.size(), go.size() == 1 ? "" : "s").c_str());
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool no = ImGui::Button(T("Cancel###lxcno", "Отмена###lxcno")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (ok) {
        lights_copy_start(go);
        ImGui::CloseCurrentPopup();
    } else if (no) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- checks
// --map-probe <dir>: the map read, put and drawn - every room of the disc on the page, on the plates of the game's map (its own
// or a copied room's), door to door (a door's zone and the zone of the door back at one place of the map), the room under a point,
// the keypads; shots of all, each block, ST103; map_probe.txt, map_cal.txt (each plate's breakpoints). 09.11.2026 (S33): then
// each block's 3D level - built, its log, all its rooms in it, a shot from above (Floor 1 from aside too)
void App::map_probe() {
    if (map_probe_step_ >= 1000) return;
    if (!map_probe_ev_.empty()) {   // 09.11.2026 (S35): the mouse and keys the probe plays - one a frame, its steps wait for them
        const MapProbeEv e = map_probe_ev_.front();
        map_probe_ev_.erase(map_probe_ev_.begin());
        ImGuiIO& io = ImGui::GetIO();
        if (e.kind == 0) io.AddMousePosEvent(e.x, e.y);
        else if (e.kind == 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, e.down);
        else if (e.kind == 2) io.AddKeyEvent((ImGuiKey)e.key, e.down);
        return;
    }
    if (map_probe_wait_ > 0) {
        map_probe_wait_--;
        return;
    }
    if (map_probe_until_ > 0) {   // (S95, second review) a wait by the clock: the probe's frames come faster than the screen's
        if (ImGui::GetTime() < map_probe_until_) return;
        map_probe_until_ = 0;
    }
    const fs::path dir = u8path(map_probe_);
    auto log = [&](const std::string& s) { map_probe_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) map_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", map_probe_fail_ ? "RESULT FAIL" : "RESULT OK", map_probe_fail_));
        write_text(dir / "map_probe.txt", map_probe_log_);
        map_probe_step_ = 1000;
    };
    const int n = (int)map_rooms_.size();
    auto room_ix = [&](const std::string& stem) {
        for (int i = 0; i < n; i++)
            if (map_rooms_[i].stem == stem) return i;
        return -1;
    };
    const int nb = (int)map_blocks_.size();
    switch (map_probe_step_) {
    case 0:
        if (!lib_.ready.load()) return;
        {
            std::error_code ec;
            fs::remove(dir / "level_layout.json", ec);   // 09.11.2026 (S35): the places of an earlier run
        }
        pick_folder(kPageMap);
        map_want_ = true;
        map_probe_t0_ = frame_no;
        map_probe_step_ = 1;
        return;
    case 1: {
        const bool ready = map_have_ && !map_busy_.load() && map_layout_gen_ >= 0 && find_ix_ != nullptr;
        if (!ready) {
            if (frame_no - map_probe_t0_ > 6000) {
                check(false, strfmt("the map and the index of the game within 6000 frames (scan %d, layout %d, index %d)", (int)map_have_,
                                    map_layout_gen_, (int)(find_ix_ != nullptr)));
                finish();
            }
            return;
        }
        log(strfmt("ready in %d frames", frame_no - map_probe_t0_));
        std::set<std::string> seen;
        int disc_rooms = 0;
        for (const DiscFile& f : disc_.files)
            if (f.cat == "rooms" && map_room_code(f.stem) >= 0 && seen.insert(f.stem).second) disc_rooms++;
        int own = 0, copies = 0;
        std::string own_s, copy_s, aside_s;
        for (const MapRoom& r : map_rooms_) {
            if (r.plate >= 0 && r.twin < 0) own++;
            if (r.twin >= 0) {
                copies++;
                copy_s += " " + r.stem + "=" + map_rooms_[r.twin].stem;
            }
            if (r.plate < 0) aside_s += " " + r.stem;
        }
        log(strfmt("the game's map: %d plates%s", (int)map_plates_.size(), map_game_why_.empty() ? "" : ("; " + map_game_why_).c_str()));
        check(map_game_why_.empty() && map_plates_.size() >= 60, "the game's map read from the disc's SLUS_009.22 (60 plates or more)");
        log(strfmt("rooms on the disc %d, on the page %d: on their own plate %d, on the plate of the room they copy %d, not on the map %d", disc_rooms, n, own,
                   copies, map_aside_));
        if (!copy_s.empty()) log("  copies:" + copy_s);
        {   // 17.12.2026 (S166): the same rooms (the same plan, or bounds and camera zones), every pair once; the plans measured (f the
            // floors, w the walls; s - the same bounds and camera zones; "no" - not the same)
            std::string same_s;
            int same_n = 0;
            for (size_t a = 0; a < map_rooms_.size(); a++)
                for (size_t b = a + 1; b < map_rooms_.size(); b++)
                    if (map_same_room(map_rooms_[a].stem, map_rooms_[b].stem)) {
                        same_s += " " + map_rooms_[a].stem + "=" + map_rooms_[b].stem;
                        same_n++;
                    }
            log(strfmt("  same rooms (Copy lights): %d pairs", same_n) + same_s);
            log("  the plans measured:" + map_same_log_);
        }
        if (!aside_s.empty()) log("  not on the map:" + aside_s);
        check(n == disc_rooms && n > 100, "every room of the disc is on the page (more than 100)");
        check(own >= 90, "90 rooms or more on their own plate of the game's map");
        check(copies >= 20, "20 rooms or more on the plate of the room they copy");
        // the blocks; in a block a plate is a room's once
        int twice = 0;
        for (int bi = 0; bi < nb; bi++) {
            const MapBlock& b = map_blocks_[bi];
            std::map<int, int> per;
            int rooms = 0;
            for (const MapRoom& r : map_rooms_)
                if (r.block == bi) {
                    rooms++;
                    if (r.plate >= 0 && ++per[r.plate] == 2) twice++;
                }
            log(strfmt("  block %s: %d rooms, %d plates, %.0f x %.0f px; %s", b.name.c_str(), rooms, (int)b.plates.size(), (b.box[2] - b.box[0]) / kPx,
                       (b.box[3] - b.box[1]) / kPx, b.tip.c_str()));
        }
        check(twice == 0, "no plate is two rooms' in one block");
        // the plates of one block over each other: a room whose middle finds another room of its block
        std::string over;
        int overs = 0;
        for (int i = 0; i < n; i++) {
            const MapRoom& r = map_rooms_[i];
            if (r.plate < 0) continue;
            for (const auto& c : poly_mids(r.poly)) {
                const int o = map_room_at(c[0], c[1]);
                if (o >= 0 && o != i && map_rooms_[o].block == r.block) {
                    if (++overs <= 12) over += " " + r.stem + "/" + map_rooms_[o].stem + strfmt("(kind %d/%d)", map_plates_[r.plate].kind, map_rooms_[o].plate >= 0 ? map_plates_[map_rooms_[o].plate].kind : -1);
                    break;
                }
            }
        }
        log(strfmt("rooms with a part under another room of their block: %d%s", overs, over.empty() ? "" : (":" + over).c_str()));
        // 30.11.2026 (S95): the rooms no click on their place opens (a point every half pixel of the game's map: none finds the
        // room) - each must open by a click on its name (the steps from 70)
        map_probe_hid_.clear();
        std::string hid_s;
        int partly = 0;
        std::vector<int> all;
        for (int i = 0; i < n; i++) {
            const MapRoom& r = map_rooms_[i];
            int mine = 0, won = 0;
            std::map<std::string, int> by;
            for (float y = r.pb[1] + kPx * 0.25f; y < r.pb[3]; y += kPx * 0.5f)
                for (float x = r.pb[0] + kPx * 0.25f; x < r.pb[2]; x += kPx * 0.5f) {
                    const int w = map_room_at(x, y, &all);
                    if (std::find(all.begin(), all.end(), i) == all.end()) continue;
                    mine++;
                    if (w == i) won++;
                    else by[map_rooms_[w].stem]++;
                }
            if (won && won < mine) partly++;
            if (won) continue;
            map_probe_hid_.push_back(i);
            std::string o;
            for (const auto& kv : by) o += (o.empty() ? "" : ", ") + kv.first;
            hid_s += strfmt(" %s (%d points: %s)", r.stem.c_str(), mine, o.empty() ? "-" : o.c_str());
        }
        log(strfmt("S95: rooms no click on their place opens: %d%s; a part of the place under another room: %d", (int)map_probe_hid_.size(),
                   hid_s.empty() ? "" : (" -" + hid_s).c_str(), partly));
        if ((int)map_probe_hid_.size() > 9) log(strfmt("S95: the first 9 of them are clicked by their names near, %d not", (int)map_probe_hid_.size() - 9));
        // door to door: the zone of a door and the zone of the door back, each where its room's plate puts it (pixels of the map)
        std::map<int, int> at;
        for (int i = 0; i < n; i++) at[map_rooms_[i].id] = i;
        int pairs = 0, near3 = 0, arr3 = 0;
        std::vector<float> gaps;
        std::vector<std::pair<float, std::string>> worst;
        for (int a = 0; a < n; a++) {
            const MapRoom& A = map_rooms_[a];
            if (A.plate < 0) continue;
            for (const MapDoor& d : map_room_doors(*A.f)) {
                auto it = at.find(d.to);
                if (it == at.end() || it->second == a) continue;
                const MapRoom& B = map_rooms_[it->second];
                if (B.plate < 0 || B.block != A.block) continue;
                const MapDoor* back = door_back(map_room_doors(*B.f), A.id, d);
                if (!back) continue;
                float qa[2], qb[2], ma[2], mb[2], mv[2];
                quad_mid(d.q, qa[0], qa[1]);
                quad_mid(back->q, qb[0], qb[1]);
                A.at(qa[0], qa[1], ma[0], ma[1]);
                B.at(qb[0], qb[1], mb[0], mb[1]);
                B.at((float)d.x, (float)d.z, mv[0], mv[1]);
                const float gap = hypotf(ma[0] - mb[0], ma[1] - mb[1]) / kPx, arr = hypotf(ma[0] - mv[0], ma[1] - mv[1]) / kPx;
                pairs++;
                gaps.push_back(gap);
                near3 += gap <= 3;
                arr3 += arr <= 3;
                worst.push_back({gap, strfmt("%s %s -> %s: %.1f px (arrival %.1f px)", A.stem.c_str(), d.key.c_str(), B.stem.c_str(), gap, arr)});
            }
        }
        std::sort(worst.begin(), worst.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
        std::sort(gaps.begin(), gaps.end());
        std::string ws;
        for (size_t i = 0; i < worst.size() && i < 8; i++) ws += "\n    " + worst[i].second;
        log(strfmt("doors with a door back in the block: %d; the two zones within 3 px of the map: %d (median %.2f px); where she arrives within 3 px "
                   "of the door: %d%s", pairs, near3, gaps.empty() ? 0.0f : gaps[gaps.size() / 2], arr3, ws.empty() ? "" : ("; the farthest:" + ws).c_str()));
        check(pairs > 100 && near3 * 10 >= pairs * 8, "door to door: 80% of the doors or more meet the door back within 3 px of the game's map");
        // the room under a point of its place
        const int i103 = room_ix("ST103");
        bool hit = false;
        if (i103 >= 0)
            for (const auto& c : poly_mids(map_rooms_[i103].poly)) hit = hit || map_room_at(c[0], c[1]) == i103;
        check(hit, "a point of ST103's place finds ST103");
        // the keypads: each in a room of the map
        int kp_in = 0;
        for (const FindKeypad& k : find_ix_->keypads) kp_in += room_ix(k.room) >= 0;
        log(strfmt("keypads %d, in rooms of the map %d", (int)find_ix_->keypads.size(), kp_in));
        check(kp_in == (int)find_ix_->keypads.size() && kp_in >= 9, "every keypad is in a room of the map (9 or more)");
        write_text(dir / "map_cal.txt", g_map_cal);
        map_probe_step_ = 2;
        return;
    }
    case 2:
        map_zoom_ = 0;
        map_probe_wait_ = 4;
        map_probe_step_ = 3;
        return;
    case 3:
        log(strfmt("all: zoom %.5f px a unit, keypads drawn %d", map_zoom_, map_kp_drawn_));
        snap_path = path_u8(dir / "1_map.png");
        map_probe_wait_ = 2;
        map_probe_step_ = 10;
        return;
    default:
        if (map_probe_step_ >= 60 && map_probe_step_ < 70) {   // rooms and around them: ST103 (its keypad), a U of a plate (ST114),
            // a room of many doors (ST509), a plate the game shows only while she is in it (ST501)
            static const char* const kShots[] = {"ST103", "ST114", "ST509", "ST501"};
            const int k = (map_probe_step_ - 60) / 2;
            if (k >= 4) {
                map_probe_step_ = 70;   // (S95) then the rooms no click on their place opens
                return;
            }
            const int i = room_ix(kShots[k]);
            if ((map_probe_step_ - 60) % 2 == 0) {
                if (i >= 0) {
                    const MapRoom& r = map_rooms_[i];
                    map_fit(r.pb[0] - 30 * kPx, r.pb[1] - 30 * kPx, r.pb[2] + 30 * kPx, r.pb[3] + 30 * kPx, map_canvas_[2], map_canvas_[3]);
                }
                map_probe_wait_ = 4;
            } else {
                log(strfmt("%s: zoom %.5f px a unit", kShots[k], map_zoom_));
                if (k == 0) check(map_kp_drawn_ >= 1, strfmt("keypads drawn around ST103: %d", map_kp_drawn_));
                snap_path = path_u8(dir / strfmt("3_%s.png", kShots[k]));
                map_probe_wait_ = 2;
            }
            map_probe_step_++;
            return;
        }
        // 30.11.2026 (S95): the mouse of ImGui for the steps from 70 - a move, frames of nothing, a click (down, up); the middle of a
        // name the last frame drew; a room opened (the Room tab, its page)
        auto mouse = [&](float x, float y) {
            MapProbeEv e;
            e.kind = 0;
            e.x = x;
            e.y = y;
            map_probe_ev_.push_back(e);
        };
        auto idle = [&](int f) {
            for (int j = 0; j < f; j++) map_probe_ev_.push_back(MapProbeEv());   // kind 3: a frame of nothing
        };
        auto click = [&] {
            MapProbeEv e;
            e.kind = 1;
            e.down = true;
            map_probe_ev_.push_back(e);
            idle(1);
            e.down = false;
            map_probe_ev_.push_back(e);
            idle(4);
        };
        auto name_mid = [&](int i, float& x, float& y) {
            for (const MapName& nm : map_names_)
                if (nm.room == i) {
                    x = (nm.r[0] + nm.r[2]) * 0.5f;
                    y = (nm.r[1] + nm.r[3]) * 0.5f;
                    return true;
                }
            return false;
        };
        auto opened = [&](int i) { return room_tab_f_ && sel_.f == room_tab_f_ && room_tab_f_->stem == map_rooms_[i].stem; };
        // (S95, second review) the room a point of the screen finds by the last frame's view; a room among the names brought up
        const float zz = map_zoom_, ox = map_canvas_[0] + map_off_[0], oy = map_canvas_[1] + map_off_[1];
        auto at_px = [&](float x, float y, std::vector<int>* all) { return zz > 0 ? map_room_at((x - ox) / zz, (y - oy) / zz, all) : -1; };
        auto in_up = [&](int i) { return std::find(map_names_up_.begin(), map_names_up_.end(), i) != map_names_up_.end(); };
        if (map_probe_step_ == 97) {   // (second review) the names a plate brought up stay while the mouse is in their box and go when
            // it stays 0.3 s on no name over a plate whose room is not among them. The whole map: the mouse on a room near ST510's
            // place (mode 0; none of them does: on ST510's place, mode 1) brings names up; the mouse in one frame onto a point of
            // their box off the names - ST510's place (mode 0), the plate of a room not among them (mode 1): the names stay; 0.6 s
            // there: that room's names come up; a click on its name opens it
            const int i510 = room_ix("ST510");
            if (i510 < 0 || poly_mids(map_rooms_[i510].poly).empty()) {
                check(false, "S95: the wait - ST510 has a place on the map");
                map_probe_sub_ = 0;
                map_probe_step_ = 98;
                return;
            }
            const auto mids = poly_mids(map_rooms_[i510].poly);
            const int mode = (int)map_probe_f_[7], t2 = (int)map_probe_f_[6];
            switch (map_probe_sub_) {
            case 0:
                map_zoom_ = 0;   // the whole map
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_f_[3] = map_probe_f_[7] = 0;
                map_probe_wait_ = 4;
                map_probe_sub_ = 1;
                return;
            case 1: {   // the mouse onto the next point near (mode 0) or onto ST510's place (mode 1)
                const float px = floorf(ox + mids[0][0] * zz), py = floorf(oy + mids[0][1] * zz);
                float qx = px, qy = py;
                if (mode == 0) {
                    std::vector<std::array<float, 2>> qs;
                    std::set<std::pair<int, int>> seen;   // a room once a ring of 16 px
                    std::vector<int> all;
                    for (int ring = 1; ring <= 18; ring++)
                        for (int a = 0; a < 24; a++) {
                            const float x = floorf(px + ring * 4.0f * cosf(a * 0.2617994f)), y = floorf(py + ring * 4.0f * sinf(a * 0.2617994f));
                            const int w = at_px(x, y, &all);
                            if (w < 0 || std::find(all.begin(), all.end(), i510) != all.end() || !seen.insert({w, ring / 4}).second) continue;
                            qs.push_back({x, y});
                        }
                    const int k = (int)map_probe_f_[3];
                    if (k >= (int)qs.size() || k >= 40) {
                        log(strfmt("S95: the wait - %d points of rooms near ST510's place tried, the names none of them brings up have its place in their box off the names", k));
                        map_probe_f_[7] = 1;   // then ST510's own names and a plate of another room in their box
                    } else {
                        qx = qs[k][0];
                        qy = qs[k][1];
                    }
                }
                mouse(-FLT_MAX, -FLT_MAX);
                mouse(qx, qy);
                idle(2);
                map_probe_f_[4] = qx;
                map_probe_f_[5] = qy;
                map_probe_sub_ = 2;
                return;
            }
            case 2: {   // the names up: a point of their box off the names - ST510's place (mode 0), a plate of a room not among them (1)
                std::vector<int> all;
                int got = -1;
                float gx = 0, gy = 0;
                if (map_names_frame_ == frame_no && !map_names_up_.empty() && map_names_box_[0] <= map_names_box_[2] && (mode == 1 || !in_up(i510)))
                    for (float y = ceilf(map_names_box_[1]); y <= map_names_box_[3] && got < 0; y += 1)
                        for (float x = ceilf(map_names_box_[0]); x <= map_names_box_[2] && got < 0; x += 1) {
                            if (map_name_at(x, y) >= 0) continue;
                            const int w = at_px(x, y, &all);
                            if (w < 0 || (mode == 0 ? std::find(all.begin(), all.end(), i510) == all.end() : in_up(w))) continue;
                            got = mode == 0 ? i510 : w;
                            gx = x;
                            gy = y;
                        }
                std::string set_s;
                for (int i : map_names_up_) set_s += " " + map_rooms_[i].stem;
                if (got < 0) {
                    if (mode == 0) {
                        map_probe_f_[3] += 1;   // the next point near
                        map_probe_sub_ = 1;
                    } else {
                        log("S95: the wait - in the box of the names ST510's place brings up (" + set_s + " ) no plate of another room off the names: not tried");
                        mouse(-FLT_MAX, -FLT_MAX);
                        map_probe_wait_ = 4;
                        map_probe_sub_ = 0;
                        map_probe_step_ = 98;
                    }
                    return;
                }
                const int q = at_px(map_probe_f_[4], map_probe_f_[5], nullptr);
                const std::string where = mode == 0 ? std::string("ST510's place") : "the plate of " + map_rooms_[got].stem;
                log(strfmt("S95: the wait - the mouse on %s (%.0f %.0f) brings up the names of%s; their box holds %s at %.0f %.0f, off the names",
                           q >= 0 ? map_rooms_[q].stem.c_str() : "nothing", map_probe_f_[4], map_probe_f_[5], set_s.c_str(), where.c_str(), gx, gy));
                map_probe_f_[4] = gx;
                map_probe_f_[5] = gy;
                map_probe_f_[6] = (float)got;
                mouse(gx, gy);   // in one frame, as a quick hand
                idle(1);
                map_probe_sub_ = 3;
                return;
            }
            case 3: {   // just there: the names stay
                std::string set_s;
                for (int i : map_names_up_) set_s += " " + map_rooms_[i].stem;
                check(!in_up(t2) && !map_names_up_.empty(), strfmt("S95: the wait - the mouse quickly there: the names stay (%s ), %s's not among them",
                                                                   set_s.c_str(), map_rooms_[t2].stem.c_str()));
                map_probe_until_ = ImGui::GetTime() + 0.6;
                map_probe_sub_ = 4;
                return;
            }
            case 4: {   // 0.6 s there: its names up - onto its name, a click
                float x = 0, y = 0;
                const bool up = in_up(t2) && name_mid(t2, x, y);
                check(up, strfmt("S95: the wait - 0.6 s there, off the names: the names before go, the name of %s comes up", map_rooms_[t2].stem.c_str()));
                if (!up) {
                    mouse(-FLT_MAX, -FLT_MAX);
                    map_probe_wait_ = 4;
                    map_probe_sub_ = 0;
                    map_probe_step_ = 98;
                    return;
                }
                for (int j = 1; j <= 6; j++) mouse(map_probe_f_[4] + (x - map_probe_f_[4]) * j / 6, map_probe_f_[5] + (y - map_probe_f_[5]) * j / 6);
                idle(4);
                click();
                map_probe_sub_ = 5;
                return;
            }
            default:
                check(opened(t2), strfmt("S95: the wait - a click on the name of %s opens it (the Room tab: %s)", map_rooms_[t2].stem.c_str(),
                                         room_tab_f_ ? room_tab_f_->stem.c_str() : "-"));
                pick_folder(kPageMap);
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_wait_ = 4;
                map_probe_sub_ = 0;
                map_probe_step_ = 98;
                return;
            }
        }
        if (map_probe_step_ == 98) {   // (second review) each room a click on whose place finds it only under names that fit (the blocks'
            // shots looked for them; 6 at most): its block fitted, the mouse there (on the name over it) brings its name up, a click on
            // that name opens it
            const int nc = std::min(6, (int)map_probe_cov_.size()), k = (int)map_probe_f_[3];
            switch (map_probe_sub_) {
            case 0:
                log(strfmt("S95: rooms a click on whose place finds them only under names that fit: %d%s", (int)map_probe_cov_.size(),
                           map_probe_cov_.size() > 6 ? strfmt(", the first 6 clicked, %d not", (int)map_probe_cov_.size() - 6).c_str() : ""));
                map_probe_f_[3] = 0;
                map_probe_sub_ = 1;
                return;
            case 1: {
                if (k >= nc) {
                    map_probe_sub_ = 0;
                    map_probe_step_ = 100;
                    return;
                }
                const MapBlock& b = map_blocks_[map_probe_cov_[k].block];
                map_fit(b.box[0], b.box[1] - 8000, b.box[2], b.box[3], map_canvas_[2], map_canvas_[3]);   // as its shot
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_wait_ = 4;
                map_probe_sub_ = 2;
                return;
            }
            case 2: {   // the mouse onto that point of its place
                const MapProbeCov& c = map_probe_cov_[k];
                bool fit = false;
                const int on = map_name_at(c.x, c.y, &fit), w = at_px(c.x, c.y, nullptr);
                check(w == c.room && on >= 0 && on != c.room && fit,
                      strfmt("S95: %s - at %.0f %.0f its plate found (%s) under the name of %s (it fits: %s)", map_rooms_[c.room].stem.c_str(), c.x, c.y,
                             w >= 0 ? map_rooms_[w].stem.c_str() : "nothing", on >= 0 ? map_rooms_[on].stem.c_str() : "nothing", fit ? "yes" : "no"));
                mouse(c.x, c.y);
                idle(3);
                map_probe_sub_ = 3;
                return;
            }
            case 3: {   // its name up: onto it, a click
                const MapProbeCov& c = map_probe_cov_[k];
                float x = 0, y = 0;
                const bool up = in_up(c.room) && name_mid(c.room, x, y);
                check(up, strfmt("S95: %s - the mouse on the name over its place brings its name up", map_rooms_[c.room].stem.c_str()));
                map_probe_f_[2] = up ? 1.0f : 0.0f;
                if (up) {
                    for (int j = 1; j <= 6; j++) mouse(c.x + (x - c.x) * j / 6, c.y + (y - c.y) * j / 6);
                    idle(4);
                    click();
                }
                map_probe_sub_ = 4;
                return;
            }
            default: {
                const MapProbeCov& c = map_probe_cov_[k];
                if (map_probe_f_[2] > 0)
                    check(opened(c.room), strfmt("S95: %s - a click on its name opens it (the Room tab: %s)", map_rooms_[c.room].stem.c_str(),
                                                 room_tab_f_ ? room_tab_f_->stem.c_str() : "-"));
                pick_folder(kPageMap);
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_f_[3] = (float)(k + 1);
                map_probe_wait_ = 4;
                map_probe_sub_ = 1;
                return;
            }
            }
        }
        if (map_probe_step_ >= 70 && map_probe_step_ < 90) {   // 30.11.2026 (S95): each room no click on its place opens (9 at most) -
            // near (fitted to it), its name drawn and found under its middle; a click on it by the mouse of ImGui opens it
            const int k = (map_probe_step_ - 70) / 2, nh = std::min(9, (int)map_probe_hid_.size());
            if ((map_probe_step_ - 70) % 2 == 0) {
                if (k > 0) {   // the room before: its name clicked - opened? Then the map again
                    const int p = map_probe_hid_[k - 1];
                    if (map_probe_f_[2] > 0)
                        check(opened(p), strfmt("S95: %s near - a click on its name opens it (the Room tab: %s)", map_rooms_[p].stem.c_str(),
                                                room_tab_f_ ? room_tab_f_->stem.c_str() : "-"));
                    pick_folder(kPageMap);
                }
                map_probe_f_[2] = 0;
                mouse(-FLT_MAX, -FLT_MAX);   // away: the names as they are with no mouse
                if (k >= nh) {
                    map_probe_wait_ = 4;
                    map_probe_step_ = 90;
                    return;
                }
                const MapRoom& r = map_rooms_[map_probe_hid_[k]];
                map_fit(r.pb[0] - 30 * kPx, r.pb[1] - 30 * kPx, r.pb[2] + 30 * kPx, r.pb[3] + 30 * kPx, map_canvas_[2], map_canvas_[3]);
                map_probe_wait_ = 4;
            } else {
                const int i = map_probe_hid_[k];
                const MapRoom& r = map_rooms_[i];
                float x = 0, y = 0;
                const int got = name_mid(i, x, y) ? map_name_at(x, y) : -1;
                const auto mids = poly_mids(r.poly);
                const int plate = mids.empty() ? -1 : map_room_at(mids[0][0], mids[0][1]);
                check(got == i, strfmt("S95: %s near - its name drawn, under its middle the name of %s (on the middle of its place: %s)", r.stem.c_str(),
                                       got >= 0 ? map_rooms_[got].stem.c_str() : "nothing", plate >= 0 ? map_rooms_[plate].stem.c_str() : "nothing"));
                if (got == i) {   // the mouse onto its name, a click
                    mouse(x, y);
                    idle(4);
                    click();
                    map_probe_f_[2] = 1;
                }
            }
            map_probe_step_++;
            return;
        }
        if (map_probe_step_ >= 90 && map_probe_step_ < 100) {   // 30.11.2026 (S95): ST510 (its place is ST50B's) opened by a click on
            // its name, by the mouse of ImGui - on the whole map (the mouse on the place brings the names up, then onto ST510's name
            // in 6 steps) and on its floor fitted (the player's view)
            const int i510 = room_ix("ST510"), i50b = room_ix("ST50B");
            if (i510 < 0 || i50b < 0) {
                check(false, "S95: ST510 and ST50B on the map");
                map_probe_step_ = 97;
                return;
            }
            switch (map_probe_step_) {
            case 90:   // the whole map
                map_zoom_ = 0;
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            case 91: {   // the mouse on the middle of the place
                const auto mids = poly_mids(map_rooms_[i510].poly);
                if (mids.empty()) {
                    check(false, "S95: ST510 has a place on the map");
                    map_probe_step_ = 94;
                    return;
                }
                const int under = map_room_at(mids[0][0], mids[0][1]);
                log(strfmt("S95: the whole map (zoom %.5f): a click on the middle of ST510's place finds %s", map_zoom_,
                           under >= 0 ? map_rooms_[under].stem.c_str() : "nothing"));
                map_probe_f_[0] = map_canvas_[0] + map_off_[0] + mids[0][0] * map_zoom_;
                map_probe_f_[1] = map_canvas_[1] + map_off_[1] + mids[0][1] * map_zoom_;
                mouse(map_probe_f_[0], map_probe_f_[1]);
                idle(6);
                map_probe_step_++;
                return;
            }
            case 92: {   // the names up: onto ST510's name, a click
                float x = 0, y = 0, bx = 0, by = 0;
                const bool a = name_mid(i510, x, y), b = name_mid(i50b, bx, by);
                check(a && b, strfmt("S95: the whole map - the mouse on the place brings up the names of ST50B (%s) and ST510 (%s)", b ? "yes" : "no",
                                     a ? "yes" : "no"));
                if (!a) {
                    map_probe_step_ = 94;
                    return;
                }
                log(strfmt("S95: the mouse %.0f %.0f -> ST510's name %.0f %.0f (ST50B's %.0f %.0f)", map_probe_f_[0], map_probe_f_[1], x, y, bx, by));
                for (int j = 1; j <= 6; j++) mouse(map_probe_f_[0] + (x - map_probe_f_[0]) * j / 6, map_probe_f_[1] + (y - map_probe_f_[1]) * j / 6);
                idle(4);
                click();
                map_probe_step_++;
                return;
            }
            case 93:
                check(opened(i510), strfmt("S95: the whole map - a click on ST510's name opens ST510 (the Room tab: %s)", room_tab_f_ ? room_tab_f_->stem.c_str() : "-"));
                pick_folder(kPageMap);   // the map again
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            case 94: {   // ST510's floor fitted, as the player had it
                const int bi = map_rooms_[i510].block;
                if (bi >= 0 && bi < nb) {
                    const MapBlock& b = map_blocks_[bi];
                    map_fit(b.box[0], b.box[1] - 8000, b.box[2], b.box[3], map_canvas_[2], map_canvas_[3]);
                }
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            }
            case 95: {
                float x = 0, y = 0, bx = 0, by = 0;
                const bool a = name_mid(i510, x, y), b = name_mid(i50b, bx, by);
                const int bi = map_rooms_[i510].block;
                check(a && b, strfmt("S95: %s fitted (zoom %.5f) - the names of ST50B (%s) and ST510 (%s) drawn with no mouse",
                                     bi >= 0 && bi < nb ? map_blocks_[bi].name.c_str() : "?", map_zoom_, b ? "yes" : "no", a ? "yes" : "no"));
                if (!a) {
                    map_probe_step_ = 97;
                    return;
                }
                snap_path = path_u8(dir / "3_ST510_names.png");
                mouse(x, y);
                idle(6);
                click();
                map_probe_step_++;
                return;
            }
            case 96:
                check(opened(i510), strfmt("S95: a click on ST510's name on its floor opens ST510 (the Room tab: %s)", room_tab_f_ ? room_tab_f_->stem.c_str() : "-"));
                pick_folder(kPageMap);
                mouse(-FLT_MAX, -FLT_MAX);
                map_probe_wait_ = 4;
                map_probe_step_ = 97;   // (second review) the names that go, the rooms under names
                map_probe_sub_ = 0;
                return;
            default:
                map_probe_step_ = 100;
                return;
            }
        }
        if (map_probe_step_ >= 900) {   // 09.11.2026 (S35): Floor 1's rooms moved by hand - a click picks; the up arrow dragged moves
            // by whole steps, the view not turned; a drag elsewhere turns the view; E a quarter turn about their middle; Ctrl+Z,
            // Ctrl+Y; the places in the file and taken again when the level is built anew
            auto ev = [&](int kind, float x, float y, int key, bool down) {
                MapProbeEv e;
                e.kind = kind;
                e.x = x;
                e.y = y;
                e.key = key;
                e.down = down;
                map_probe_ev_.push_back(e);
            };
            auto wait = [&](int f) {
                for (int i = 0; i < f; i++) ev(3, 0, 0, 0, false);
            };
            auto drag = [&](float x, float y, float dx, float dy) {   // the mouse there, pressed, to dx dy in 10 frames, let go
                ev(0, x, y, 0, false);
                wait(4);
                ev(1, 0, 0, 0, true);
                for (int i = 1; i <= 10; i++) ev(0, x + dx * i / 10, y + dy * i / 10, 0, false);
                wait(1);
                ev(1, 0, 0, 0, false);
                wait(3);
            };
            auto key = [&](int kk, bool ctrl) {
                if (ctrl) ev(2, 0, 0, ImGuiMod_Ctrl, true);
                ev(2, 0, 0, kk, true);
                wait(1);
                ev(2, 0, 0, kk, false);
                if (ctrl) ev(2, 0, 0, ImGuiMod_Ctrl, false);
                wait(3);
            };
            auto moved_n = [&] {
                int m = 0;
                for (const LevelRoom& x : map_lv_.rooms) m += x.q != x.q0 || x.t[0] != x.t0[0] || x.t[1] != x.t0[1] || x.t[2] != x.t0[2];
                return m;
            };
            auto box = [&](int i, float mn[3], float mx[3]) {   // a room's floors and 3 m around
                for (int c = 0; c < 3; c++) {
                    mn[c] = FLT_MAX;
                    mx[c] = -FLT_MAX;
                }
                for (const auto& f : map_lv_.rooms[i].floors) {
                    mn[0] = std::min(mn[0], f[0] - 3000);
                    mx[0] = std::max(mx[0], f[2] + 3000);
                    mn[2] = std::min(mn[2], f[1] - 3000);
                    mx[2] = std::max(mx[2], f[3] + 3000);
                    mn[1] = std::min(mn[1], f[4] - 3000);
                    mx[1] = std::max(mx[1], f[4] + 500);
                }
                return mn[0] <= mx[0];
            };
            const int vi = (int)map_probe_f_[7], nr = (int)map_lv_.rooms.size();
            const bool built = map_lv_.block == 0 && !map_lv_busy_.load() && map_lv_.sig == map_level_sig(0);
            if (map_probe_step_ > 901 && map_probe_step_ != 910 && (vi < 0 || vi >= nr)) {
                check(false, "S35: the vent's room in the level");
                finish();
                return;
            }
            float yaw = 0, pitch = 0;
            map_v3d_.angles(yaw, pitch);
            switch (map_probe_step_) {
            case 900:
                map_3d_ = true;
                map_lv_want_ = 0;
                map_probe_t0_ = frame_no;
                map_probe_step_++;
                return;
            case 901: {
                if (!built) {
                    if (frame_no - map_probe_t0_ > 9000) {
                        check(false, "S35: Floor 1 built again within 9000 frames");
                        finish();
                    }
                    return;
                }
                int v = -1, a = -1, all = 0;
                for (int i = 0; i < nr; i++) {
                    if (map_lv_.rooms[i].stem == "ST110") v = i;
                    if (map_lv_.rooms[i].stem == "ST101") a = i;
                    all += map_lv_.rooms[i].tris;
                }
                check(v >= 0 && a >= 0, strfmt("S35: Floor 1 has ST110 (the vent: %d) and ST101 (%d)", v, a));
                if (v < 0 || a < 0) {
                    finish();
                    return;
                }
                check(moved_n() == 0 && map_lv_.cut == 0 && map_lv_.twins == 0,
                      strfmt("S35: no places kept yet - none moved (%d), nothing cut (%d), no twins (%d)", moved_n(), map_lv_.cut, map_lv_.twins));
                check((int)map_lv_.tris.size() == all, strfmt("S35: every triangle of the rooms kept (%d of %d)", (int)map_lv_.tris.size(), all));
                map_probe_f_[7] = (float)v;
                map_probe_f_[6] = (float)a;
                map_lv_step_ = 256;
                map_lv_sel_.clear();
                map_level_lines();
                map_level_fit(1);
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            }
            case 902: {   // a click on ST101's floor from above
                const LevelRoom& a = map_lv_.rooms[(int)map_probe_f_[6]];
                float sx = 0, sy = 0;
                const bool on = !a.floors.empty() && map_v3d_.project((a.floors[0][0] + a.floors[0][2]) * 0.5f, a.floors[0][4],
                                                                      (a.floors[0][1] + a.floors[0][3]) * 0.5f, sx, sy);
                check(on, "S35: ST101's floor on the screen");
                if (!on) {
                    finish();
                    return;
                }
                ev(0, map_canvas_[0] + sx, map_canvas_[1] + sy, 0, false);
                wait(6);
                ev(1, 0, 0, 0, true);
                wait(1);
                ev(1, 0, 0, 0, false);
                wait(3);
                map_probe_step_++;
                return;
            }
            case 903: {
                check(map_lv_sel_.size() == 1 && map_lv_hov_ >= 0 && map_lv_sel_[0] == map_lv_hov_ && sel_folder_ == kPageMap && !sel_.f,
                      strfmt("S35: a click picks the room under the mouse, the page stays (picked %d: %s; under the mouse %s)", (int)map_lv_sel_.size(),
                             map_lv_sel_.empty() ? "-" : map_lv_.rooms[map_lv_sel_[0]].stem.c_str(),
                             map_lv_hov_ >= 0 ? map_lv_.rooms[map_lv_hov_].stem.c_str() : "-"));
                map_lv_sel_ = {vi};   // the vent picked, seen from aside
                map_level_lines();
                float mn[3], mx[3];
                if (box(vi, mn, mx)) map_v3d_.fit_box(mn, mx);
                map_v3d_.set_angles(0.6f, 0.35f);
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            }
            case 904: {   // its up arrow dragged 120 px up
                check(map_lv_gz_on_, "S35: the handles of the room picked shown");
                if (!map_lv_gz_on_) {
                    finish();
                    return;
                }
                for (int c = 0; c < 3; c++) map_probe_f_[c] = map_lv_.rooms[vi].t[c];
                map_probe_f_[3] = yaw;
                map_probe_f_[4] = pitch;
                const float* o = map_lv_gz_[0];
                const float* u = map_lv_gz_[2];
                log(strfmt("S35: the up arrow on the screen %.0f %.0f -> %.0f %.0f, %.0f mm long", o[0], o[1], u[0], u[1], map_lv_gz_len_));
                drag(o[0] + (u[0] - o[0]) * 0.8f, o[1] + (u[1] - o[1]) * 0.8f, 0, -120);
                map_probe_step_++;
                return;
            }
            case 905: {
                const LevelRoom& r = map_lv_.rooms[vi];
                const float dx = r.t[0] - map_probe_f_[0], dy = r.t[1] - map_probe_f_[1], dz = r.t[2] - map_probe_f_[2], st = dy / 256.0f;
                check(dy < 0 && fabsf(st - roundf(st)) < 1e-3f && dx == 0 && dz == 0,
                      strfmt("S35: the up arrow dragged 120 px moves ST110 up by whole steps of 256: %+.1f %+.1f %+.1f", dx, dy, dz));
                check(yaw == map_probe_f_[3] && pitch == map_probe_f_[4],
                      strfmt("S35: the view did not turn while the arrow was held (%.4f %.4f)", yaw - map_probe_f_[3], pitch - map_probe_f_[4]));
                check(map_lv_undo_.size() == 1 && map_lv_grab_ < 0, strfmt("S35: the hold over, one step of undo (%d)", (int)map_lv_undo_.size()));
                map_probe_f_[5] = r.t[1];
                drag(map_canvas_[0] + 30, map_canvas_[1] + map_canvas_[3] - 40, 80, 0);   // a drag near the view's corner
                map_probe_step_++;
                return;
            }
            case 906: {
                check(fabsf(yaw - map_probe_f_[3]) > 0.1f && map_lv_.rooms[vi].t[1] == map_probe_f_[5] && map_lv_undo_.size() == 1,
                      strfmt("S35: a drag elsewhere turns the view (%.3f), the room stays", yaw - map_probe_f_[3]));
                float c[3] = {0, 0, 0};
                map_level_pivot(c);
                for (int i = 0; i < 3; i++) map_probe_f_[i] = c[i];
                map_probe_f_[3] = (float)map_lv_.rooms[vi].q;
                ev(0, map_canvas_[0] + map_canvas_[2] * 0.5f, map_canvas_[1] + map_canvas_[3] * 0.5f, 0, false);   // the mouse over the view
                wait(2);
                key(ImGuiKey_E, false);
                map_probe_step_++;
                return;
            }
            case 907: {
                const LevelRoom& r = map_lv_.rooms[vi];
                float c[3] = {0, 0, 0};
                map_level_pivot(c);
                check(r.q == (((int)map_probe_f_[3] - 1) & 3) && fabsf(c[0] - map_probe_f_[0]) < 1 && fabsf(c[1] - map_probe_f_[1]) < 1 &&
                          fabsf(c[2] - map_probe_f_[2]) < 1,
                      strfmt("S35: E turns ST110 a quarter right about its middle (q %d -> %d, the middle moved %.2f %.2f %.2f)", (int)map_probe_f_[3], r.q,
                             c[0] - map_probe_f_[0], c[1] - map_probe_f_[1], c[2] - map_probe_f_[2]));
                check(map_lv_undo_.size() == 2, strfmt("S35: two steps of undo (%d)", (int)map_lv_undo_.size()));
                snap_path = path_u8(dir / "5_vent_up_turned.png");
                key(ImGuiKey_Z, true);
                key(ImGuiKey_Z, true);
                map_probe_step_++;
                return;
            }
            case 908: {
                const LevelRoom& r = map_lv_.rooms[vi];
                check(r.q == r.q0 && r.t[0] == r.t0[0] && r.t[1] == r.t0[1] && r.t[2] == r.t0[2] && map_lv_redo_.size() == 2,
                      strfmt("S35: Ctrl+Z twice - ST110 back where the build put it (q %d, %+.1f %+.1f %+.1f), 2 steps to redo (%d)", r.q, r.t[0] - r.t0[0],
                             r.t[1] - r.t0[1], r.t[2] - r.t0[2], (int)map_lv_redo_.size()));
                key(ImGuiKey_Y, true);
                map_probe_step_++;
                return;
            }
            case 909: {
                const LevelRoom& r = map_lv_.rooms[vi];
                check(r.t[1] == map_probe_f_[5] && r.q == r.q0, strfmt("S35: Ctrl+Y - the move again (up %.0f)", r.t0[1] - r.t[1]));
                Bytes b;
                float fy = NAN;
                if (read_file(map_layout_file(), b)) {
                    try {
                        const json j = json::parse(b.begin(), b.end());
                        fy = j.at("blocks").at(map_lv_.name).at("ST110").at("t").at(1).get<float>();
                    } catch (...) {
                    }
                }
                check(fy == r.t[1], strfmt("S35: level_layout.json keeps ST110 where it is (%.3f, %.3f)", fy, r.t[1]));
                snap_path = path_u8(dir / "5_vent_up.png");
                map_probe_wait_ = 2;
                map_probe_step_++;
                return;
            }
            case 910:   // Floor 1 built anew: the places from the file
                map_lv_.sig = 0;
                map_probe_t0_ = frame_no;
                map_probe_step_++;
                return;
            case 911: {
                if (!built) {
                    if (frame_no - map_probe_t0_ > 9000) {
                        check(false, "S35: Floor 1 built anew within 9000 frames");
                        finish();
                    }
                    return;
                }
                const LevelRoom& r = map_lv_.rooms[vi];
                check(r.t[1] == map_probe_f_[5] && moved_n() == 1,
                      strfmt("S35: built anew - ST110 where it was put (up %.0f), moved by hand %d", r.t0[1] - r.t[1], moved_n()));
                check(map_lv_sel_.size() == 1 && map_lv_sel_[0] == vi, "S35: the room picked stays picked");
                finish();
                return;
            }
            default:
                finish();
                return;
            }
        }
        if (map_probe_step_ >= 100) {   // 09.11.2026 (S33): each block's 3D level - built, its log, from above (Floor 1 from aside too)
            const int k = (map_probe_step_ - 100) / 10, sub = (map_probe_step_ - 100) % 10;
            if (k >= nb) {
                map_probe_step_ = 900;   // (S35) then Floor 1's rooms moved by hand
                return;
            }
            const MapBlock& b = map_blocks_[k];
            std::string nm = b.name;
            for (char& ch : nm)
                if (ch == ' ') ch = '_';
            switch (sub) {
            case 0:
                map_3d_ = true;
                map_lv_want_ = k;
                map_probe_t0_ = frame_no;
                map_probe_step_++;
                return;
            case 1: {
                if (map_lv_.block != k || map_lv_busy_.load() || map_lv_.sig != map_level_sig(k)) {
                    if (frame_no - map_probe_t0_ > 9000) {
                        check(false, strfmt("level %s built within 9000 frames (rooms %d/%d)", b.name.c_str(), map_lv_n_.load(), map_lv_total_.load()));
                        map_probe_step_ = 100 + (k + 1) * 10;
                    }
                    return;
                }
                int rooms = 0;
                for (const MapRoom& r : map_rooms_) rooms += r.block == k;
                log(strfmt("level %s built in %d frames:", b.name.c_str(), frame_no - map_probe_t0_));
                log(map_lv_.log);
                check((int)map_lv_.rooms.size() == rooms, strfmt("level %s: its %d rooms all in it (%d)", b.name.c_str(), rooms, (int)map_lv_.rooms.size()));
                check(!map_lv_shown_.empty(), strfmt("level %s: triangles shown (%d of %d)", b.name.c_str(), (int)map_lv_shown_.size(), (int)map_lv_.tris.size()));
                if (k == 0)
                    check(map_lv_.joined >= rooms - 2, strfmt("level %s: its rooms joined door to door - all but 2 at most (%d of %d)", b.name.c_str(),
                                                              map_lv_.joined, rooms));
                map_level_fit(1);
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            }
            case 2:
                snap_path = path_u8(dir / strfmt("4_%02d_%s_top.png", k, nm.c_str()));
                map_probe_wait_ = 2;
                map_probe_step_ = k == 0 ? map_probe_step_ + 1 : 100 + (k + 1) * 10;
                return;
            case 3:
                map_level_fit(2);
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            case 4:
                snap_path = path_u8(dir / strfmt("4_%02d_%s_side.png", k, nm.c_str()));
                map_probe_wait_ = 2;
                map_probe_step_++;
                return;
            case 5:
            case 7: {   // near, from aside: the doors of ST107, ST113, ST108; of ST101, ST104, ST111
                static const char* const kNear[2][3] = {{"ST107", "ST113", "ST108"}, {"ST101", "ST104", "ST111"}};
                const int j = (sub - 5) / 2;
                float mn[3] = {FLT_MAX, FLT_MAX, FLT_MAX}, mx[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
                for (const LevelRoom& r : map_lv_.rooms)
                    if (r.stem == kNear[j][0] || r.stem == kNear[j][1] || r.stem == kNear[j][2])
                        for (const auto& f : r.floors) {
                            mn[0] = std::min(mn[0], f[0]);
                            mx[0] = std::max(mx[0], f[2]);
                            mn[2] = std::min(mn[2], f[1]);
                            mx[2] = std::max(mx[2], f[3]);
                            mn[1] = std::min(mn[1], f[4] - 2500);
                            mx[1] = std::max(mx[1], f[4]);
                        }
                if (mn[0] <= mx[0]) {
                    map_v3d_.fit_box(mn, mx);
                    map_v3d_.set_angles(0.6f, 0.7f);
                }
                map_probe_wait_ = 4;
                map_probe_step_++;
                return;
            }
            default:
                snap_path = path_u8(dir / strfmt("4_%02d_%s_near%d.png", k, nm.c_str(), (sub - 6) / 2 + 1));
                map_probe_wait_ = 2;
                map_probe_step_ = sub == 6 ? map_probe_step_ + 1 : 100 + (k + 1) * 10;
                return;
            }
        }
        if (map_probe_step_ >= 10 && map_probe_step_ < 60) {   // each block: fit it, then its shot
            const int k = (map_probe_step_ - 10) / 2;
            if (k >= nb) {
                map_probe_step_ = 60;
                return;
            }
            const MapBlock& b = map_blocks_[k];
            if ((map_probe_step_ - 10) % 2 == 0) {
                map_fit(b.box[0], b.box[1] - 8000, b.box[2], b.box[3], map_canvas_[2], map_canvas_[3]);
                mouse(-FLT_MAX, -FLT_MAX);   // (S95) the names with no mouse
                map_probe_wait_ = 4;
            } else {
                std::string nm = b.name;
                for (char& ch : nm)
                    if (ch == ' ') ch = '_';
                log(strfmt("%s: zoom %.5f px a unit, keypads drawn %d", b.name.c_str(), map_zoom_, map_kp_drawn_));
                snap_path = path_u8(dir / strfmt("2_%02d_%s.png", k, nm.c_str()));
                map_probe_wait_ = 2;
                // 30.11.2026 (S95, second review): the rooms of the block a click on whose place finds them (no plate of another
                // room over it) only under names that fit - a click there opens the name's room; the mouse there brings their names up
                // (step 98 clicks them)
                if (k == 0) map_probe_cov_.clear();
                std::string cov_s;
                int cov_n = 0;
                const float cx1 = map_canvas_[0] + map_canvas_[2] - 1, cy1 = map_canvas_[1] + map_canvas_[3] - 1;
                for (int i = 0; i < n; i++) {
                    const MapRoom& r = map_rooms_[i];
                    if (r.block != k) continue;
                    bool drawn = false;
                    for (const MapName& a : map_names_) drawn = drawn || (a.room == i && a.fit);
                    if (drawn) continue;   // its own name fits
                    int won = 0, bare = 0, on1 = -1;   // the pixels it is found at, of them with no name over them
                    float ux = 0, uy = 0;
                    const float px0 = std::max(map_canvas_[0], ceilf(ox + r.pb[0] * zz)), px1 = std::min(cx1, ox + r.pb[2] * zz);
                    const float py0 = std::max(map_canvas_[1], ceilf(oy + r.pb[1] * zz)), py1 = std::min(cy1, oy + r.pb[3] * zz);
                    for (float y = py0; y <= py1 && !bare; y += 1)
                        for (float x = px0; x <= px1 && !bare; x += 1) {
                            if (at_px(x, y, nullptr) != i) continue;
                            won++;
                            bool fit = false;
                            const int on = map_name_at(x, y, &fit);
                            if (on < 0 || !fit) bare++;
                            else if (on1 < 0) {
                                on1 = on;
                                ux = x;
                                uy = y;
                            }
                        }
                    if (!won || bare || on1 < 0) continue;
                    cov_n++;
                    cov_s += strfmt(" %s (%d px, under the name of %s)", r.stem.c_str(), won, map_rooms_[on1].stem.c_str());
                    MapProbeCov c;
                    c.block = k;
                    c.room = i;
                    c.x = ux;
                    c.y = uy;
                    map_probe_cov_.push_back(c);
                }
                log(strfmt("S95: %s - rooms a click on whose place finds them only under names that fit: %d%s", b.name.c_str(), cov_n, cov_s.c_str()));
            }
            map_probe_step_++;
            return;
        }
        finish();
        return;
    }
}

}  // namespace dc
