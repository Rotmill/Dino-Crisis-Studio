// 09.11.2026 (S33): the Room map in 3D - the levels. The player: "one floor in full 3D, all its rooms put together: first door to
// door, an exit on its entrance one to one; then cut from one of the rooms every polygon that goes into the other room, and of
// those that z-fight keep one... the levels: Floor 1, Floor 2, as you split them". A level is a block of the map's page (a floor
// of the game's map, a stage of copies, the rooms not on it), built in a thread, one at a time:
// - a room's triangles where its script puts its pieces (as the room view shows it), turned a quarter as the game's map turns
//   it (a room not on the map: as the doors' facings turn it to the room it is joined to);
// - door to door: a door's zone meets the zone of the door back in the next room (each zone's outer edge, out of its room the
//   way she comes in through the other door, the floors at one height); where both rooms have the same triangles near the
//   door (the same shape and picture, else the same shape) - exactly on them. The joins make a tree, the surest first; the
//   joins out of it (loops of doors) are measured. A room no door joins: where the game's map has it;
// - cut: a triangle of a room in another room's place (over its floors, between its floor and ceiling) and not over its own
//   floors; twins: of the triangles of two rooms at one place (one plane, the middle of one in the other) the one over its
//   own room's floors is kept, else the first room's;
// - a picture a page of a room, one for the same pages of many rooms.
#include <imgui.h>
#include <imgui_internal.h>   // 09.11.2026 (S35): SetItemKeyOwner - the arrow keys move the rooms, not the window's focus

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

#include "pieces.h"
#include "script_edit.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

constexpr float kPi = 3.14159265358979f;

// a room of a block as the UI hands it to the thread (f: the UI's, not read there)
struct LvIn {
    std::string stem;
    const DiscFile* f = nullptr;
    int id = 0, q = 0;
    bool plate = false;
    float own_mid[2] = {0, 0}, map_mid[2] = {0, 0};   // its floors' middle: its own mm, on the page (map units)
    MapGeo geo;
    std::vector<MapDoor> doors;
    int arr_top = INT_MAX;   // the highest place she arrives at in it (its own y, Y down; INT_MAX: no door leads there)
};

// a room in the thread: its triangles (its own mm), its video memory (the pictures are read after the cut), how it is put
struct LvRoom {
    const LvIn* in = nullptr;
    bool ok = false, q_known = false, placed = false;
    std::vector<MTri> tris;
    Vram vram;
    int q = 0, how = 0, order = -1, kept = 0, cut = 0, twins = 0, backdrop = 0;
    float t[3] = {0, 0, 0};
    std::string by;
    struct Box { float x0, z0, x1, z1, y0, y1; };   // a floor of it in the level (y0 the top, y1 the bottom: Y down)
    std::vector<Box> space;
    float sb[4] = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};   // the box of its floors (x0 z0 x1 z1)
};

// a door's join: door d of room a, its door back e in room b (null: none). est: b's shift from a's (tb - ta) by the zones;
// off: the one taken - by the same triangles (kind 2: shape and picture, 1: shape) or est (0); ta, tb: the zones' outer
// edges turned (no shift), y their floor
struct LvEdge {
    int a = 0, b = 0;
    const MapDoor* d = nullptr;
    const MapDoor* e = nullptr;
    float est[3] = {0, 0, 0}, off[3] = {0, 0, 0}, ta[3] = {0, 0, 0}, tb[3] = {0, 0, 0};
    int kind = 0, zones = 0;
    float w = 0, conf = 0, turn = -1, mis = 0;   // turn: the angle between the doors' ways (deg; -1: no door back)
    bool tree = false;
    // the ways out of a through d and out of b through e (their own): behind her as she arrives (f), from there to the zone (z, if
    // any); the ones taken (o) and how many of them are the zones'
    float fa[2] = {0, 0}, fb[2] = {0, 0}, za[2] = {0, 0}, zb[2] = {0, 0}, oa[2] = {0, 0}, ob[2] = {0, 0};
    bool zav = false, zbv = false;
    int by_zone = 0;
};

// a triangle near a door, for the votes: the keys of its shape (turned, 8 mm) and of its shape with its picture's corners, its
// first corner (turned)
struct VT { uint64_t ks = 0, kuv = 0; float v0[3] = {0, 0, 0}; };

uint64_t fnv(uint64_t h, long long v) {
    for (int i = 0; i < 8; i++) {
        h ^= (uint64_t)(v >> (8 * i)) & 0xFF;
        h *= 1099511628211ull;
    }
    return h;
}

// map_rot back: the level's (right, up) -> a room's (x, z)
void unrot(int q, float r, float u, float& x, float& z) {
    switch (q & 3) {
    case 0: x = r; z = u; break;
    case 1: x = u; z = -r; break;
    case 2: x = -r; z = -u; break;
    default: x = -u; z = r; break;
    }
}

// the way she faces (4096 = 360 degrees) as x, z
void heading(int rot, float& x, float& z) {
    const float t = (float)(rot & 4095) * (2 * kPi / 4096.0f);
    x = sinf(t);
    z = cosf(t);
}

// the floor under a point of a room (its own y: -425 a level of its collision), its top floor's where there is none
float floor_y(const MapGeo& g, float x, float z) {
    for (const auto& f : g.floors)
        if (x >= std::min(f[0], f[2]) && x <= std::max(f[0], f[2]) && z >= std::min(f[1], f[3]) && z <= std::max(f[1], f[3])) return -425.0f * f[4];
    return -425.0f * g.top;
}

// a room read as the room view shows it: the pieces where the work folder's script puts them (else the disc's), its video
// memory with CORE.DAT's pictures over it (the game has both)
bool load_room(Disc& d, const std::map<std::string, const DiscFile*>& files, const fs::path& work, const FileContent* core, LvRoom& R) {
    auto rf = files.find(R.in->stem);
    FileContent c;
    if (rf == files.end() || !analyze(d, *rf->second, c) || !c.is_room || c.room_block < 0 || c.room_block >= (int)c.blocks.size()) return false;
    std::string text;
    Bytes b;
    if (!work.empty() && read_file(work / "rooms" / u8path(R.in->stem) / "script.txt", b)) text.assign(b.begin(), b.end());
    else {
        ScriptImage im;
        std::string e2;
        if (script_decompose(c.blocks[c.room_block].data, c.room, im, e2)) text = script_to_text(im, R.in->stem);
    }
    const json ps = text.empty() ? json::array() : room_pieces(c, text);
    R.tris = room_tris_placed(c, ps);
    R.vram = std::move(c.vram);
    if (core)
        for (const Upload& u : core->uploads)
            for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++) R.vram.px[(size_t)y * 1024 + x] = core->vram.px[(size_t)y * 1024 + x];
    return true;
}

// a room's triangles within 7 m of a point (turned), keyed for the votes
std::vector<VT> near_tris(const LvRoom& R, float cx, float cz) {
    std::vector<VT> out;
    for (const MTri& t : R.tris) {
        float p[3][3];
        for (int k = 0; k < 3; k++) {
            map_rot(R.q, t.v[k].x, t.v[k].z, p[k][0], p[k][2]);
            p[k][1] = t.v[k].y;
        }
        const float mx = (p[0][0] + p[1][0] + p[2][0]) / 3 - cx, mz = (p[0][2] + p[1][2] + p[2][2]) / 3 - cz;
        if (mx * mx + mz * mz > 7000.0f * 7000.0f) continue;
        int o[3] = {0, 1, 2};
        std::sort(o, o + 3, [&](int a, int b) {
            if (p[a][0] != p[b][0]) return p[a][0] < p[b][0];
            if (p[a][2] != p[b][2]) return p[a][2] < p[b][2];
            return p[a][1] < p[b][1];
        });
        VT v;
        uint64_t h = 1469598103934665603ull;
        for (int k = 1; k < 3; k++)
            for (int c = 0; c < 3; c++) h = fnv(h, lroundf((p[o[k]][c] - p[o[0]][c]) / 8.0f));
        v.ks = h;
        for (int k = 0; k < 3; k++) h = fnv(fnv(h, t.v[o[k]].u), t.v[o[k]].v);
        v.kuv = fnv(h, t.tpage == 0xFFFF ? -1 : 1);
        for (int c = 0; c < 3; c++) v.v0[c] = p[o[0]][c];
        out.push_back(v);
    }
    return out;
}

// the shift (b's from a's) the same triangles near a door agree on, within 4 m (1.5 m up and down) of the zones' guess: each
// pair of a key votes 1 / (its count in a x in b), 256 pairs of one key at most; bins of 8 mm, the peak of 3 x 3 x 3 bins
bool vote(const std::vector<VT>& A, const std::vector<VT>& B, bool uv, const float est[3], float out[3], float& wt) {
    std::unordered_map<uint64_t, std::vector<int>> ia, ib;
    for (int i = 0; i < (int)A.size(); i++) ia[uv ? A[i].kuv : A[i].ks].push_back(i);
    for (int i = 0; i < (int)B.size(); i++) ib[uv ? B[i].kuv : B[i].ks].push_back(i);
    struct Acc { double w = 0, x = 0, y = 0, z = 0; };
    std::unordered_map<uint64_t, Acc> bins;
    auto key = [](long x, long y, long z) {
        return ((uint64_t)(x + (1L << 20)) << 42) | ((uint64_t)(y + (1L << 20)) << 21) | (uint64_t)(z + (1L << 20));
    };
    for (const auto& kv : ia) {
        auto it = ib.find(kv.first);
        if (it == ib.end()) continue;
        const size_t na = kv.second.size(), nb = it->second.size();
        if (na * nb > 256) continue;
        const double w = 1.0 / (double)(na * nb);
        for (int a : kv.second)
            for (int b : it->second) {
                const float d[3] = {A[a].v0[0] - B[b].v0[0], A[a].v0[1] - B[b].v0[1], A[a].v0[2] - B[b].v0[2]};
                if (fabsf(d[0] - est[0]) > 4000 || fabsf(d[2] - est[2]) > 4000 || fabsf(d[1] - est[1]) > 1500) continue;
                Acc& s = bins[key(lroundf(d[0] / 8), lroundf(d[1] / 8), lroundf(d[2] / 8))];
                s.w += w;
                s.x += w * d[0];
                s.y += w * d[1];
                s.z += w * d[2];
            }
    }
    double best = 0;
    Acc top;
    for (const auto& kv : bins) {
        const long x = (long)(kv.first >> 42) - (1L << 20), y = (long)((kv.first >> 21) & 0x1FFFFF) - (1L << 20), z = (long)(kv.first & 0x1FFFFF) - (1L << 20);
        Acc s;
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dz = -1; dz <= 1; dz++) {
                    auto it = bins.find(key(x + dx, y + dy, z + dz));
                    if (it == bins.end()) continue;
                    s.w += it->second.w;
                    s.x += it->second.x;
                    s.y += it->second.y;
                    s.z += it->second.z;
                }
        if (s.w > best) {
            best = s.w;
            top = s;
        }
    }
    if (best < (uv ? 3.0 : 5.0)) return false;
    out[0] = (float)(top.x / top.w);
    out[1] = (float)(top.y / top.w);
    out[2] = (float)(top.z / top.w);
    wt = (float)best;
    return true;
}

// a door zone has an area (0.01 m2 at least)
bool zone_has_area(const MapDoor& z) {
    double ar = 0;
    for (int k = 0; k < 4; k++) {
        const int j = (k + 1) & 3;
        ar += (double)z.q[2 * k] * z.q[2 * j + 1] - (double)z.q[2 * j] * z.q[2 * k + 1];
    }
    return fabs(ar) * 0.5 >= 10000.0;
}

// the way out of a room through a door (its own), two ways: behind her as she arrives next to it (arr: the door back - where and
// how she arrives here); from there to the door's zone (the door is past its zone) - false where the zone has no area or she
// arrives on it
void face_out(const MapDoor& arr, float o[2]) {
    heading(arr.rot, o[0], o[1]);
    o[0] = -o[0];
    o[1] = -o[1];
}

bool zone_out(const MapDoor& zone, const MapDoor& arr, float o[2]) {
    if (!zone_has_area(zone)) return false;
    float mx, mz;
    quad_mid(zone.q, mx, mz);
    const float gx = mx - arr.x, gz = mz - arr.z, l = sqrtf(gx * gx + gz * gz);
    if (l < 100) return false;
    o[0] = gx / l;
    o[1] = gz / l;
    return true;
}

// a door zone's outer edge along a way out (its own mm): from its middle to its farthest corner that way; false - no area
bool zone_edge(const MapDoor& z, const float o[2], float& x, float& zz) {
    if (!zone_has_area(z)) return false;
    float mx, mz;
    quad_mid(z.q, mx, mz);
    float reach = 0;   // ("far" is a macro of Windows' headers)
    for (int k = 0; k < 4; k++) reach = std::max(reach, (z.q[2 * k] - mx) * o[0] + (z.q[2 * k + 1] - mz) * o[1]);
    x = mx + o[0] * reach;
    zz = mz + o[1] * reach;
    return true;
}

// a point in a triangle of a plane's 2D (a, b: its corners), tol mm outside its edges too
bool in_tri(const float* a, const float* b, float x, float y, float tol) {
    const float ar = (a[1] - a[0]) * (b[2] - b[0]) - (a[2] - a[0]) * (b[1] - b[0]);
    if (fabsf(ar) < 1e-3f) return false;
    const float s = ar > 0 ? 1.0f : -1.0f;
    for (int k = 0; k < 3; k++) {
        const int j = (k + 1) % 3;
        const float ex = a[j] - a[k], ey = b[j] - b[k], l = sqrtf(ex * ex + ey * ey);
        if (l < 1e-3f) return false;
        if (s * (ex * (y - b[k]) - ey * (x - a[k])) / l < -tol) return false;
    }
    return true;
}

bool in_space(const LvRoom& R, const float c[3], float grow, float ygrow) {
    if (c[0] < R.sb[0] - grow || c[0] > R.sb[2] + grow || c[2] < R.sb[1] - grow || c[2] > R.sb[3] + grow) return false;
    for (const LvRoom::Box& b : R.space)
        if (c[0] >= b.x0 - grow && c[0] <= b.x1 + grow && c[2] >= b.z0 - grow && c[2] <= b.z1 + grow && c[1] >= b.y0 - ygrow && c[1] <= b.y1 + ygrow)
            return true;
    return false;
}

std::string door_name(const MapDoor* x) {
    return !x ? std::string("?") : !x->key.empty() ? x->key : strfmt("zone %d", x->zone);
}

// the level of a block's rooms (the thread): out gets the rooms, triangles, pictures, the joins' lines and the log
void level_build(const fs::path& img, const fs::path& work, const std::vector<LvIn>& in, LevelOut& out, std::atomic<int>& n_done,
                 const std::atomic<bool>& cancel) {
    std::string& lg = out.log;
    Disc d;
    std::string err;
    if (!d.open(img, err)) {
        lg = "the image did not open: " + err + "\n";
        return;
    }
    FileContent core;
    const DiscFile* cf = d.find("CORE.DAT");
    const bool have_core = cf && analyze(d, *cf, core);
    std::map<std::string, const DiscFile*> files;
    for (const DiscFile& f : d.files)
        if (f.cat == "rooms") files.emplace(f.stem, &f);
    const int n = (int)in.size();
    std::vector<LvRoom> R(n);
    std::map<int, int> at;   // a room's code -> its place
    for (int i = 0; i < n; i++) {
        if (cancel.load()) return;
        R[i].in = &in[i];
        R[i].q = in[i].q;
        R[i].q_known = in[i].plate;
        R[i].ok = load_room(d, files, work, have_core ? &core : nullptr, R[i]);
        at[in[i].id] = i;
        n_done++;
    }
    // the joins: a door to a room of the block and its door back there; a door and its door back - one join
    std::vector<LvEdge> edges;
    std::set<std::pair<uintptr_t, uintptr_t>> seen;
    for (int a = 0; a < n; a++)
        for (const MapDoor& dr : in[a].doors) {
            auto it = at.find(dr.to);
            if (it == at.end() || it->second == a) continue;
            const int b = it->second;
            const MapDoor* e = door_back(in[b].doors, in[a].id, dr);
            const uintptr_t k1 = (uintptr_t)&dr, k2 = (uintptr_t)e;
            if (!seen.insert(e ? std::make_pair(std::min(k1, k2), std::max(k1, k2)) : std::make_pair(k1, (uintptr_t)0)).second) continue;
            LvEdge E;
            E.a = a;
            E.b = b;
            E.d = &dr;
            E.e = e;
            edges.push_back(E);
        }
    // the ways out of the two rooms (their own): out of a through d - behind her as she comes into a through e (or from there to
    // d's zone), and the other way
    for (LvEdge& E : edges)
        if (E.e) {
            face_out(*E.e, E.fa);
            face_out(*E.d, E.fb);
            E.zav = zone_out(*E.d, *E.e, E.za);
            E.zbv = zone_out(*E.e, *E.d, E.zb);
            memcpy(E.oa, E.fa, sizeof E.oa);
            memcpy(E.ob, E.fb, sizeof E.ob);
        }
    // the turns: a room on the game's map as the map turns it; another one as the doors' ways turn it to a room turned already
    // (the first of a part no turned room joins: as it is)
    std::vector<int> deg(n, 0);
    for (const LvEdge& E : edges) {
        deg[E.a]++;
        deg[E.b]++;
    }
    std::deque<int> dq;
    for (int i = 0; i < n; i++)
        if (R[i].q_known) dq.push_back(i);
    auto spread = [&] {
        while (!dq.empty()) {
            const int x = dq.front();
            dq.pop_front();
            for (const LvEdge& E : edges) {
                if (!E.e || (E.a != x && E.b != x)) continue;
                const int y = E.a == x ? E.b : E.a;
                if (R[y].q_known) continue;
                float kx, kz;
                const float* known = E.a == x ? E.oa : E.ob;
                const float* mine = E.a == x ? E.ob : E.oa;
                map_rot(R[x].q, known[0], known[1], kx, kz);
                int bq = 0;
                float best = -2;
                for (int qq = 0; qq < 4; qq++) {
                    float rx, rz;
                    map_rot(qq, mine[0], mine[1], rx, rz);
                    const float dot = -(rx * kx + rz * kz);
                    if (dot > best) {
                        best = dot;
                        bq = qq;
                    }
                }
                R[y].q = bq;
                R[y].q_known = true;
                dq.push_back(y);
            }
        }
    };
    spread();
    for (;;) {
        int pick = -1;
        for (int i = 0; i < n; i++)
            if (!R[i].q_known && (pick < 0 || deg[i] > deg[pick])) pick = i;
        if (pick < 0) break;
        R[pick].q_known = true;
        dq.push_back(pick);
        spread();
    }
    // each join: the zones' edges (turned), the guess by them, the votes of the same triangles near them
    int by_kind[3] = {0, 0, 0}, with_back = 0, turn_ok = 0, zone_ways = 0;
    for (LvEdge& E : edges) {
        if (cancel.load()) return;
        const LvRoom& A = R[E.a];
        const LvRoom& B = R[E.b];
        float* oa = E.oa;
        float* ob = E.ob;
        if (E.e) {
            auto turn_of = [&](const float* wa, const float* wb) {
                float ax, az, bx, bz;
                map_rot(A.q, wa[0], wa[1], ax, az);
                map_rot(B.q, wb[0], wb[1], bx, bz);
                return acosf(std::clamp(-(ax * bx + az * bz), -1.0f, 1.0f)) * 180.0f / kPi;
            };
            // her facings; where they part (over 10 deg), the zones' ways for one or both - those that part least
            E.turn = turn_of(E.fa, E.fb);
            if (E.turn > 10) {
                const float* ca[2] = {E.fa, E.zav ? E.za : nullptr};
                const float* cb[2] = {E.fb, E.zbv ? E.zb : nullptr};
                for (int i = 0; i < 2; i++)
                    for (int j = 0; j < 2; j++) {
                        if (!ca[i] || !cb[j] || (i == 0 && j == 0)) continue;
                        const float tt = turn_of(ca[i], cb[j]);
                        if (tt < E.turn - 1) {
                            E.turn = tt;
                            memcpy(oa, ca[i], 2 * sizeof(float));
                            memcpy(ob, cb[j], 2 * sizeof(float));
                            E.by_zone = i + j;
                        }
                    }
            }
            with_back++;
            turn_ok += E.turn <= 10;
            zone_ways += E.by_zone;
        } else {   // no door back: a's way out is b's turned back
            heading(E.d->rot, ob[0], ob[1]);
            ob[0] = -ob[0];
            ob[1] = -ob[1];
            float wx, wz;
            map_rot(B.q, ob[0], ob[1], wx, wz);
            unrot(A.q, -wx, -wz, oa[0], oa[1]);
        }
        float pa[2], pb[2];
        if (zone_edge(*E.d, oa, pa[0], pa[1])) E.zones++;
        else if (E.e) {
            pa[0] = E.e->x + oa[0] * 1000;
            pa[1] = E.e->z + oa[1] * 1000;
        } else
            quad_mid(E.d->q, pa[0], pa[1]);
        if (E.e && zone_edge(*E.e, ob, pb[0], pb[1])) E.zones++;
        else {
            pb[0] = E.d->x + ob[0] * 1000;
            pb[1] = E.d->z + ob[1] * 1000;
        }
        map_rot(A.q, pa[0], pa[1], E.ta[0], E.ta[2]);
        E.ta[1] = E.e ? (float)E.e->y : floor_y(A.in->geo, pa[0], pa[1]);
        map_rot(B.q, pb[0], pb[1], E.tb[0], E.tb[2]);
        E.tb[1] = (float)E.d->y;
        for (int c = 0; c < 3; c++) E.est[c] = E.ta[c] - E.tb[c];
        if (A.ok && B.ok && !A.tris.empty() && !B.tris.empty()) {
            const std::vector<VT> va = near_tris(A, E.ta[0], E.ta[2]), vb = near_tris(B, E.tb[0], E.tb[2]);
            if (vote(va, vb, true, E.est, E.off, E.w)) E.kind = 2;
            else if (vote(va, vb, false, E.est, E.off, E.w)) E.kind = 1;
        }
        if (E.kind == 0) memcpy(E.off, E.est, sizeof E.off);
        by_kind[E.kind]++;
        // the doors' ways parting (over 30 deg): such a join the last - one of its doors is not where its zone says
        E.conf = E.kind == 2   ? 100 + E.w
                 : E.kind == 1 ? 50 + E.w
                 : E.turn > 30 ? 0.5f - E.turn / 720
                               : 1 + E.zones - (E.turn > 0 ? E.turn / 90 : 0);
    }
    // the tree of joins, the surest first, from the room of the most doors. A room of the game's map whose surest join left is of
    // doors whose ways part (over 30 deg: a duct, a ladder) and puts it over 6 m off where the map has it: where the map has it,
    // at the height of that join. A room no door joins to the rooms put: where the map has it
    static const char* const kHow[3] = {"the doors' zones", "the same shapes", "the same triangles"};
    int root = 0;
    for (int i = 1; i < n; i++)
        if (deg[i] > deg[root]) root = i;
    int placed = 0, order = 0, map_over = 0;
    if (n > 0) {
        R[root].placed = true;
        R[root].order = order++;
        placed = 1;
    }
    auto mid_at = [&](int i, const float t[3], float out[2]) {   // a room's middle in the level (x, z) by a shift
        float mx, mz;
        map_rot(R[i].q, in[i].own_mid[0], in[i].own_mid[1], mx, mz);
        out[0] = mx + t[0];
        out[1] = mz + t[2];
    };
    // where the game's map has room s (its middle): from the room put nearest it on the map (of the map's for one of the map's)
    auto map_place = [&](int s, float g[2]) {
        int p = -1;
        float bd = FLT_MAX;
        for (int pass = 0; pass < 2 && p < 0; pass++)
            for (int j = 0; j < n; j++) {
                if (!R[j].placed || j == s || (pass == 0 && in[s].plate && !in[j].plate)) continue;
                const float dx = in[j].map_mid[0] - in[s].map_mid[0], dy = in[j].map_mid[1] - in[s].map_mid[1];
                if (dx * dx + dy * dy < bd) {
                    bd = dx * dx + dy * dy;
                    p = j;
                }
            }
        if (p < 0) return -1;
        float lp[2];
        mid_at(p, R[p].t, lp);
        g[0] = lp[0] + (in[s].map_mid[0] - in[p].map_mid[0]);
        g[1] = lp[1] - (in[s].map_mid[1] - in[p].map_mid[1]);
        return p;
    };
    auto put_by_map = [&](int s, float y) {
        float g[2] = {0, 0}, os[2];
        const float t0[3] = {0, 0, 0};
        const int p = map_place(s, g);
        mid_at(s, t0, os);
        R[s].t[0] = g[0] - os[0];
        R[s].t[2] = g[1] - os[1];
        R[s].t[1] = !std::isnan(y) ? y : p >= 0 ? R[p].t[1] : 0.0f;
        R[s].placed = true;
        R[s].how = 2;
        R[s].order = order++;
        placed++;
    };
    while (placed < n) {
        LvEdge* best = nullptr;
        for (LvEdge& E : edges)
            if (R[E.a].placed != R[E.b].placed && (!best || E.conf > best->conf)) best = &E;
        if (best) {
            const bool a_put = R[best->a].placed;
            const int s2 = a_put ? best->b : best->a, o = a_put ? best->a : best->b;   // the room put now, the room it joins
            float nt[3];
            for (int c = 0; c < 3; c++) nt[c] = a_put ? R[o].t[c] + best->off[c] : R[o].t[c] - best->off[c];
            const MapDoor* via = a_put ? best->d : best->e;
            if (best->conf < 1 && in[s2].plate) {
                float g[2], m[2];
                if (map_place(s2, g) >= 0) {
                    mid_at(s2, nt, m);
                    const float dev = sqrtf((m[0] - g[0]) * (m[0] - g[0]) + (m[1] - g[1]) * (m[1] - g[1]));
                    if (dev > 6000) {
                        put_by_map(s2, nt[1]);
                        R[s2].by = strfmt("its doors' ways part - %s, its door %s would put it %.1f m off", in[o].stem.c_str(), door_name(via).c_str(),
                                          dev / 1000);
                        map_over++;
                        continue;
                    }
                }
            }
            memcpy(R[s2].t, nt, sizeof nt);
            R[s2].by = strfmt("%s, its door %s - %s", in[o].stem.c_str(), door_name(via).c_str(), kHow[best->kind]);
            R[s2].placed = true;
            R[s2].how = 1;
            R[s2].order = order++;
            best->tree = true;
            placed++;
            continue;
        }
        int s = -1;
        for (int i = 0; i < n; i++)
            if (!R[i].placed && (s < 0 || deg[i] > deg[s])) s = i;
        put_by_map(s, NAN);
    }
    // how far each room of the game's map is from where the map has it (from the room of the map nearest it there)
    std::vector<float> map_dev(n, -1);
    for (int i = 0; i < n; i++) {
        float g[2], m[2];
        if (!in[i].plate || map_place(i, g) < 0) continue;
        mid_at(i, R[i].t, m);
        map_dev[i] = sqrtf((m[0] - g[0]) * (m[0] - g[0]) + (m[1] - g[1]) * (m[1] - g[1]));
    }
    // the loops: the joins out of the tree - how far their doors are from each other
    std::vector<float> mis;
    for (LvEdge& E : edges) {
        float s = 0;
        for (int c = 0; c < 3; c++) {
            const float v = R[E.b].t[c] - R[E.a].t[c] - E.off[c];
            s += v * v;
        }
        E.mis = sqrtf(s);
        if (!E.tree) mis.push_back(E.mis);
    }
    std::sort(mis.begin(), mis.end());
    out.edges = (int)edges.size();
    out.loops = (int)mis.size();
    out.loop_med = mis.empty() ? 0 : mis[mis.size() / 2];
    out.loop_max = mis.empty() ? 0 : mis.back();
    // each room's place: its floors in the level, between the lowest and the highest of its triangles over them
    for (LvRoom& X : R) {
        for (const auto& f : X.in->geo.floors) {
            const float fx0 = (float)std::min(f[0], f[2]), fx1 = (float)std::max(f[0], f[2]), fz0 = (float)std::min(f[1], f[3]), fz1 = (float)std::max(f[1], f[3]);
            const float fy = -425.0f * f[4];
            float y0 = FLT_MAX, y1 = -FLT_MAX;
            for (const MTri& t : X.tris) {
                const float cx = (t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f, cz = (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f;
                if (cx < fx0 || cx > fx1 || cz < fz0 || cz > fz1) continue;
                for (int k = 0; k < 3; k++) {
                    y0 = std::min(y0, (float)t.v[k].y);
                    y1 = std::max(y1, (float)t.v[k].y);
                }
            }
            if (y0 > y1) {
                y0 = fy - 3000;
                y1 = fy + 200;
            }
            y0 = std::min(y0, fy - 1800);
            y1 = std::max(y1, fy);
            float ax, az, bx, bz;
            map_rot(X.q, fx0, fz0, ax, az);
            map_rot(X.q, fx1, fz1, bx, bz);
            LvRoom::Box b{std::min(ax, bx) + X.t[0], std::min(az, bz) + X.t[2], std::max(ax, bx) + X.t[0], std::max(az, bz) + X.t[2], y0 + X.t[1], y1 + X.t[1]};
            X.space.push_back(b);
            X.sb[0] = std::min(X.sb[0], b.x0);
            X.sb[1] = std::min(X.sb[1], b.z0);
            X.sb[2] = std::max(X.sb[2], b.x1);
            X.sb[3] = std::max(X.sb[3], b.z1);
        }
    }
    if (cancel.load()) return;
    // the cut: a triangle in another room's place (its floors 150 mm in, 200 mm over and under) not over its own floors (700 mm
    // out, 1 m over and under); the rest in the order of the twins - over its own floors first, then by the order put.
    // 09.11.2026 (S35, the player: "cut nothing; when I have put it all in place and say it is ready - then apply it"): the cut
    // and the twins waited for the places put by hand. 16.11.2026 (S72, the player on the audit's item 16: "the 3D map - yes, it
    // is done. No need to cut, leave it as it is"): no cut and no twins for good - every triangle of every room is kept
    const bool trim = false;
    struct Cand { int room, tri, prio; };
    std::vector<std::vector<std::array<float, 9>>> wt(n);   // the triangles in the level
    std::vector<std::vector<uint8_t>> keep(n);
    std::vector<Cand> cands;
    for (int r = 0; r < n; r++) {
        LvRoom& X = R[r];
        wt[r].resize(X.tris.size());
        keep[r].assign(X.tris.size(), 0);
        for (size_t i = 0; i < X.tris.size(); i++) {
            const MTri& t = X.tris[i];
            std::array<float, 9>& p = wt[r][i];
            float c[3] = {0, 0, 0};
            for (int k = 0; k < 3; k++) {
                map_rot(X.q, t.v[k].x, t.v[k].z, p[3 * k], p[3 * k + 2]);
                p[3 * k] += X.t[0];
                p[3 * k + 1] = t.v[k].y + X.t[1];
                p[3 * k + 2] += X.t[2];
                for (int j = 0; j < 3; j++) c[j] += p[3 * k + j] / 3;
            }
            if (trim && !in_space(X, c, 700, 1000)) {
                bool other = false;
                for (int s = 0; s < n && !other; s++) other = s != r && in_space(R[s], c, -150, 200);
                if (other) {
                    X.cut++;
                    continue;
                }
            }
            cands.push_back({r, (int)i, in_space(X, c, 0, 0) ? 0 : 1});
        }
    }
    if (cancel.load()) return;
    std::stable_sort(cands.begin(), cands.end(), [&](const Cand& a, const Cand& b) {
        if (a.prio != b.prio) return a.prio < b.prio;
        return R[a.room].order < R[b.room].order;
    });
    // the twins: a triangle whose middle is in a triangle of another room kept already, on one plane (its normal in 64ths, its
    // distance in cm, one either way), the plane's 2D cut in metre cells
    struct Kept2 { int room; long nx, ny, nz, dk; float a[3], b[3]; };
    std::vector<Kept2> kept2;
    std::unordered_map<uint64_t, std::vector<int>> grid;
    auto gkey = [](long nx, long ny, long nz, long dk, long cx, long cy) {
        uint64_t h = 1469598103934665603ull;
        for (long v : {nx, ny, nz, dk, cx, cy}) h = fnv(h, v);
        return h;
    };
    for (const Cand& cd : cands) {
        if (!trim) {   // (S35) no twins yet
            keep[cd.room][cd.tri] = 1;
            continue;
        }
        const std::array<float, 9>& p = wt[cd.room][cd.tri];
        const float e1[3] = {p[3] - p[0], p[4] - p[1], p[5] - p[2]}, e2[3] = {p[6] - p[0], p[7] - p[1], p[8] - p[2]};
        float nv[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const float len = sqrtf(nv[0] * nv[0] + nv[1] * nv[1] + nv[2] * nv[2]);
        if (len < 1.0f) {   // a sliver: kept, not matched
            keep[cd.room][cd.tri] = 1;
            continue;
        }
        for (float& v : nv) v /= len;
        const float dd = nv[0] * p[0] + nv[1] * p[1] + nv[2] * p[2];
        const long nx = lroundf(nv[0] * 64), ny = lroundf(nv[1] * 64), nz = lroundf(nv[2] * 64), dk = lroundf(dd / 10);
        const int ax = fabsf(nv[0]) > fabsf(nv[1]) ? (fabsf(nv[0]) > fabsf(nv[2]) ? 0 : 2) : (fabsf(nv[1]) > fabsf(nv[2]) ? 1 : 2);
        const int i0 = ax == 0 ? 1 : 0, i1 = ax == 2 ? 1 : 2;
        Kept2 k2;
        k2.room = cd.room;
        k2.nx = nx;
        k2.ny = ny;
        k2.nz = nz;
        k2.dk = dk;
        for (int v = 0; v < 3; v++) {
            k2.a[v] = p[3 * v + i0];
            k2.b[v] = p[3 * v + i1];
        }
        const float ca = (k2.a[0] + k2.a[1] + k2.a[2]) / 3, cb = (k2.b[0] + k2.b[1] + k2.b[2]) / 3;
        const long gx = (long)floorf(ca / 1000), gy = (long)floorf(cb / 1000);
        bool twin = false;
        for (long d2 = dk - 1; d2 <= dk + 1 && !twin; d2++) {
            auto it = grid.find(gkey(nx, ny, nz, d2, gx, gy));
            if (it == grid.end()) continue;
            for (int j : it->second) {
                const Kept2& o = kept2[j];
                if (o.room == cd.room || o.nx != nx || o.ny != ny || o.nz != nz || std::abs(o.dk - dk) > 1) continue;
                if (in_tri(o.a, o.b, ca, cb, 2.0f)) {
                    twin = true;
                    break;
                }
            }
        }
        if (twin) {
            R[cd.room].twins++;
            continue;
        }
        keep[cd.room][cd.tri] = 1;
        const int me = (int)kept2.size();
        kept2.push_back(k2);
        const long x0 = (long)floorf(std::min({k2.a[0], k2.a[1], k2.a[2]}) / 1000), x1 = (long)floorf(std::max({k2.a[0], k2.a[1], k2.a[2]}) / 1000);
        const long y0 = (long)floorf(std::min({k2.b[0], k2.b[1], k2.b[2]}) / 1000), y1 = (long)floorf(std::max({k2.b[0], k2.b[1], k2.b[2]}) / 1000);
        for (long x = x0; x <= x1 && x - x0 < 64; x++)
            for (long y = y0; y <= y1 && y - y0 < 64; y++) grid[gkey(nx, ny, nz, dk, x, y)].push_back(me);
    }
    if (cancel.load()) return;
    // the level: the kept triangles room by room, their pictures (a page of a room decoded once; the same picture once), what is
    // high over the room's floors (all corners over 2.2 m above where she arrives highest) - shown with Ceilings only
    std::unordered_map<uint64_t, std::vector<int>> by_hash;
    int high = 0, far_n = 0;
    for (int r = 0; r < n; r++) {
        LvRoom& X = R[r];
        const float base = X.in->arr_top != INT_MAX ? (float)X.in->arr_top : -425.0f * X.in->geo.top;
        std::map<uint32_t, int> pic_of;
        for (size_t i = 0; i < X.tris.size(); i++) {
            if (!keep[r][i]) continue;
            const MTri& t = X.tris[i];
            View3D::LevelTri L;
            for (int k = 0; k < 3; k++) {
                for (int c = 0; c < 3; c++) L.p[k][c] = wt[r][i][3 * k + c];
                L.u[k] = t.v[k].u;
                L.v[k] = t.v[k].v;
                L.rgb[k] = t.rgb[k];
            }
            L.semi = (t.code & 2) != 0;
            L.mode = (uint8_t)((t.tpage >> 5) & 3);
            if (t.tpage != 0xFFFF) {
                const uint32_t pk = (uint32_t)t.tpage << 16 | t.clut;
                auto pf = pic_of.find(pk);
                if (pf != pic_of.end()) L.pic = pf->second;
                else {
                    std::vector<uint32_t> px;
                    X.vram.decode_rect(t.tpage, clut_x(t.clut), clut_y(t.clut), 0, 0, 256, 256, px, 0xBF);
                    uint64_t h = 1469598103934665603ull;
                    for (size_t j = 0; j < px.size(); j += 1) h = (h ^ px[j]) * 1099511628211ull;
                    int pic = -1;
                    for (int c : by_hash[h])
                        if (out.pics[c] == px) {
                            pic = c;
                            break;
                        }
                    if (pic < 0 && px.size() == 256 * 256) {
                        pic = (int)out.pics.size();
                        by_hash[h].push_back(pic);
                        out.pics.push_back(std::move(px));
                    }
                    pic_of[pk] = pic;
                    L.pic = pic;
                }
            }
            const bool hi = t.v[0].y < base - 2200 && t.v[1].y < base - 2200 && t.v[2].y < base - 2200;
            // far: its middle over 6 m from the room's floors - a backdrop (cliffs, the jungle around a yard), shown with Ceilings
            bool fa = false;
            if (!hi && !X.in->geo.floors.empty()) {
                const float cx = (t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f, cz = (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f;
                float best = FLT_MAX;
                for (const auto& f : X.in->geo.floors) {
                    const float dx = std::max({0.0f, (float)std::min(f[0], f[2]) - cx, cx - (float)std::max(f[0], f[2])});
                    const float dz = std::max({0.0f, (float)std::min(f[1], f[3]) - cz, cz - (float)std::max(f[1], f[3])});
                    best = std::min(best, dx * dx + dz * dz);
                }
                fa = best > 6000.0f * 6000.0f;
            }
            high += hi;
            far_n += fa;
            X.backdrop += fa;
            out.tris.push_back(L);
            out.high.push_back(hi ? 1 : fa ? 2 : 0);
            out.room.push_back(r);
            X.kept++;
        }
        X.vram = Vram();   // its pictures read: its memory freed
        X.vram.px.clear();
        X.vram.px.shrink_to_fit();
        if (cancel.load()) return;
    }
    // the rooms as the UI shows them: their place, their name's (over the middle of their floors, 1.6 m up), their floors
    int cut = 0, twins = 0, all = 0;
    for (int r = 0; r < n; r++) {
        const LvRoom& X = R[r];
        LevelRoom o;
        o.stem = X.in->stem;
        o.f = X.in->f;
        o.id = X.in->id;
        o.q = X.q;
        o.how = X.how;
        o.by = X.by;
        memcpy(o.t, X.t, sizeof o.t);
        float mx, mz;
        map_rot(X.q, X.in->own_mid[0], X.in->own_mid[1], mx, mz);
        const float fy = X.in->arr_top != INT_MAX ? (float)X.in->arr_top : -425.0f * X.in->geo.top;
        o.mid[0] = mx + X.t[0];
        o.mid[1] = fy + X.t[1] - 1600;
        o.mid[2] = mz + X.t[2];
        for (size_t k = 0; k < X.space.size() && k < X.in->geo.floors.size(); k++)
            o.floors.push_back({X.space[k].x0, X.space[k].z0, X.space[k].x1, X.space[k].z1, -425.0f * X.in->geo.floors[k][4] + X.t[1]});
        o.q0 = o.q;   // (S35) where the build put it: the level's triangles are kept as there
        memcpy(o.t0, o.t, sizeof o.t0);
        memcpy(o.mid0, o.mid, sizeof o.mid0);
        o.floors0 = o.floors;
        o.tris = (int)X.tris.size();
        o.kept = X.kept;
        o.cut = X.cut;
        o.twins = X.twins;
        cut += X.cut;
        twins += X.twins;
        all += (int)X.tris.size();
        out.joined += X.how == 1 || (X.how == 0 && deg[r] > 0);
        out.by_map += X.how == 2;
        out.rooms.push_back(o);
    }
    out.cut = cut;
    out.twins = twins;
    // the joins: a door's zone edge and the door back's (they meet: one point) as built; their lines - map_level_lines
    for (const LvEdge& E : edges) {
        LevelJoin j;
        j.a = E.a;
        j.b = E.b;
        for (int c = 0; c < 3; c++) {
            j.pa[c] = E.ta[c] + R[E.a].t[c];
            j.pb[c] = E.tb[c] + R[E.b].t[c];
        }
        j.tree = E.tree;
        out.joins.push_back(j);
    }
    // the log
    lg += strfmt("  %d rooms (%d read), %d door joins: by the same triangles %d, by the same shapes %d, by the doors' zones %d; joined by doors %d, "
                 "put where the game's map has them %d (%d of them: their doors' ways part and would put them over 6 m off it)\n",
                 n, (int)std::count_if(R.begin(), R.end(), [](const LvRoom& x) { return x.ok; }), (int)edges.size(), by_kind[2], by_kind[1], by_kind[0],
                 out.joined, out.by_map, map_over);
    lg += strfmt("  the doors' ways: %d joins with a door back, %d of them within 10 deg of each other; %d ways from where she arrives to the zone "
                 "(her facing over 30 deg off it)\n",
                 with_back, turn_ok, zone_ways);
    lg += strfmt("  loops: %d joins out of the tree, their doors apart %.0f mm on the median, %.0f mm at most\n", out.loops, out.loop_med, out.loop_max);
    lg += strfmt("  triangles %d: cut (in another room's place) %d, twins %d, kept %d (high %d, backdrops %d); pictures %d\n", all, cut, twins,
                 (int)out.tris.size(), high, far_n, (int)out.pics.size());
    std::vector<int> ord(n);
    for (int i = 0; i < n; i++) ord[i] = i;
    std::sort(ord.begin(), ord.end(), [&](int a, int b) { return R[a].order < R[b].order; });
    for (int r : ord) {
        const LvRoom& X = R[r];
        lg += strfmt("    %s q%d%s %s: shift %.0f %.0f %.0f; triangles %d, kept %d, cut %d, twins %d, backdrops %d%s%s\n", X.in->stem.c_str(), X.q,
                     X.in->plate ? "" : " (no plate)",
                     X.how == 0   ? "first"
                     : X.how == 1 ? ("by " + X.by).c_str()
                                  : ("where the map has it" + (X.by.empty() ? std::string() : " (" + X.by + ")")).c_str(),
                     X.t[0], X.t[1], X.t[2], (int)X.tris.size(), X.kept, X.cut, X.twins, X.backdrop,
                     map_dev[r] >= 0 ? strfmt("; off the map %.1f m", map_dev[r] / 1000).c_str() : "", X.ok ? "" : " (not read)");
    }
    lg += "  joins:\n";
    for (const LvEdge& E : edges)
        lg += strfmt("    %s %s -> %s %s: %s%s (w %.1f), off %.0f %.0f %.0f, zones' guess %+.0f %+.0f %+.0f, zones %d, turn %s%s, %s %.0f mm\n",
                     in[E.a].stem.c_str(), door_name(E.d).c_str(), in[E.b].stem.c_str(), door_name(E.e).c_str(), kHow[E.kind], E.e ? "" : " (no door back)",
                     E.w, E.off[0], E.off[1], E.off[2], E.est[0] - E.off[0], E.est[1] - E.off[1], E.est[2] - E.off[2], E.zones,
                     E.turn < 0 ? "-" : strfmt("%.0f", E.turn).c_str(), E.by_zone ? strfmt(" (%d by the zone)", E.by_zone).c_str() : "",
                     E.tree ? "tree" : "loop, apart", E.tree ? 0.0f : E.mis);
}

}  // namespace

// ---------------------------------------------------------------- the level asked: built, taken
unsigned long long App::map_level_sig(int block) {
    uint64_t h = 1469598103934665603ull;
    h = fnv(h, block);
    for (const MapRoom& r : map_rooms_) {
        if (r.block != block) continue;
        for (char c : r.stem) h = fnv(h, c);
        h = fnv(fnv(fnv(h, r.q), r.plate), r.sig);
        for (const MapDoor& d : map_room_doors(*r.f)) {
            for (int v : {d.to, d.x, d.y, d.z, d.rot}) h = fnv(h, v);
            for (int v : d.q) h = fnv(h, v);
        }
    }
    return h;
}

void App::map_level_tick() {
    // a build over: the thread joined, its level taken (its pictures made textures, then let go)
    if (!map_lv_busy_.load() && map_lv_job_) {
        if (map_lv_job_->joinable()) map_lv_job_->join();
        map_lv_job_.reset();
    }
    std::unique_ptr<LevelOut> got;
    {
        std::lock_guard<std::mutex> lk(map_lv_mu_);
        got.swap(map_lv_done_);
    }
    if (got) {
        // 09.11.2026 (S35): the same block built again (its rooms the same) - the rooms picked stay picked, undo stays; the places
        // kept for the block - onto it
        std::vector<std::string> picked;
        for (int r : map_lv_sel_)
            if (r >= 0 && r < (int)map_lv_.rooms.size()) picked.push_back(map_lv_.rooms[r].stem);
        bool same = got->block == map_lv_.block && got->rooms.size() == map_lv_.rooms.size();
        for (size_t i = 0; same && i < got->rooms.size(); i++) same = got->rooms[i].stem == map_lv_.rooms[i].stem;
        map_lv_ = std::move(*got);
        map_lv_hov_ = -1;
        map_lv_hot_ = -1;
        map_lv_grab_ = -1;
        map_lv_press_ = -2;
        map_lv_gz_on_ = false;
        map_lv_sel_.clear();
        if (same) {
            for (const std::string& s : picked)
                for (int i = 0; i < (int)map_lv_.rooms.size(); i++)
                    if (map_lv_.rooms[i].stem == s) map_lv_sel_.push_back(i);
        } else {
            map_lv_undo_.clear();
            map_lv_redo_.clear();
        }
        map_layout_load();
        map_level_set(false);
        map_lv_.pics.clear();
        map_lv_.pics.shrink_to_fit();
    }
    if (!map_3d_ || map_lv_want_ < 0 || map_lv_want_ >= (int)map_blocks_.size() || !map_have_ || map_busy_.load() || map_layout_gen_ < 0 || !disc_.is_open())
        return;
    const unsigned long long sig = map_level_sig(map_lv_want_);
    if (map_lv_job_) {   // building: another block asked (or its rooms changed) - stopped, built again after
        if (map_lv_building_ != map_lv_want_ || map_lv_building_sig_ != sig) map_lv_cancel_ = true;
        return;
    }
    if (map_lv_.block == map_lv_want_ && map_lv_.sig == sig) return;
    // the rooms of the block as the page has them: the turn, the floors, the doors; the highest place she arrives at in each
    std::map<int, int> arr;
    for (const MapRoom& r : map_rooms_)
        for (const MapDoor& d : map_room_doors(*r.f)) {
            auto it = arr.find(d.to);
            if (it == arr.end() || d.y < it->second) arr[d.to] = d.y;
        }
    std::vector<LvIn> in;
    for (const MapRoom& r : map_rooms_) {
        if (r.block != map_lv_want_) continue;
        LvIn x;
        x.stem = r.stem;
        x.f = r.f;
        x.id = r.id;
        x.q = r.q;
        x.plate = r.plate >= 0;
        x.geo = r.geo;
        x.doors = map_room_doors(*r.f);
        x.own_mid[0] = (r.box[0] + r.box[2]) * 0.5f;
        x.own_mid[1] = (r.box[1] + r.box[3]) * 0.5f;
        r.at(x.own_mid[0], x.own_mid[1], x.map_mid[0], x.map_mid[1]);
        auto a = arr.find(r.id);
        if (a != arr.end()) x.arr_top = a->second;
        in.push_back(std::move(x));
    }
    const int block = map_lv_want_;
    map_lv_building_ = block;
    map_lv_building_sig_ = sig;
    map_lv_cancel_ = false;
    map_lv_busy_ = true;
    map_lv_n_ = 0;
    map_lv_total_ = (int)in.size();
    const fs::path img = disc_.image_path, work = work_root();
    const std::string name = map_blocks_[block].name;
    map_lv_job_ = std::make_unique<std::thread>([this, img, work, in = std::move(in), block, sig, name] {
        auto out = std::make_unique<LevelOut>();
        out->block = block;
        out->sig = sig;
        out->name = name;
        level_build(img, work, in, *out, map_lv_n_, map_lv_cancel_);
        if (!map_lv_cancel_.load()) {
            std::lock_guard<std::mutex> lk(map_lv_mu_);
            map_lv_done_ = std::move(out);
        }
        map_lv_busy_ = false;
    });
}

void App::map_level_reset() {
    map_lv_cancel_ = true;
    if (map_lv_job_ && map_lv_job_->joinable()) map_lv_job_->join();
    map_lv_job_.reset();
    {
        std::lock_guard<std::mutex> lk(map_lv_mu_);
        map_lv_done_.reset();
    }
    map_lv_ = LevelOut();
    map_lv_shown_.clear();
    map_lv_busy_ = false;
    map_lv_cancel_ = false;
    map_lv_n_ = 0;
    map_lv_total_ = 0;
    map_lv_hov_ = -1;
    map_lv_building_ = -1;
    map_lv_sel_.clear();   // (S35)
    map_lv_grp_.clear();
    map_lv_undo_.clear();
    map_lv_redo_.clear();
    map_lv_applied_ = LevelPlaces();
    map_lv_grab_ = -1;
    map_lv_hot_ = -1;
    map_lv_press_ = -2;
    map_lv_gz_on_ = false;
    map_v3d_.clear();
}

// ---------------------------------------------------------------- the rooms moved by hand (S35)
namespace {
// a point of the level as built (the room at q0 t0) where the room is now (q t)
void lv_xf(const LevelRoom& r, const float* in, float* o) {
    float x, z;
    map_rot((r.q - r.q0) & 3, in[0] - r.t0[0], in[2] - r.t0[2], x, z);
    o[0] = x + r.t[0];
    o[1] = in[1] - r.t0[1] + r.t[1];
    o[2] = z + r.t[2];
}
bool lv_moved(const LevelRoom& r) { return r.q != r.q0 || r.t[0] != r.t0[0] || r.t[1] != r.t0[1] || r.t[2] != r.t0[2]; }
// the steps of a move (game units): the player's "1, 5, 10 ... or 1, 2, 4, 8, 16"
const int kLvSteps[] = {1, 2, 4, 5, 8, 10, 16, 32, 50, 64, 100, 128, 256, 500, 512, 1000, 1024, 2048, 4096};
}  // namespace

void App::map_level_place(int r) {
    if (r < 0 || r >= (int)map_lv_.rooms.size()) return;
    LevelRoom& R = map_lv_.rooms[r];
    lv_xf(R, R.mid0, R.mid);
    R.floors.resize(R.floors0.size());
    for (size_t k = 0; k < R.floors0.size(); k++) {
        const auto& f = R.floors0[k];
        const float a[3] = {f[0], f[4], f[1]}, b[3] = {f[2], f[4], f[3]};
        float pa[3], pb[3];
        lv_xf(R, a, pa);
        lv_xf(R, b, pb);
        R.floors[k] = {std::min(pa[0], pb[0]), std::min(pa[2], pb[2]), std::max(pa[0], pb[0]), std::max(pa[2], pb[2]), pa[1]};
    }
}

App::LevelPlaces App::map_level_places() const {
    LevelPlaces p;
    for (const LevelRoom& r : map_lv_.rooms) {
        p.q.push_back(r.q);
        p.t.push_back({r.t[0], r.t[1], r.t[2]});
    }
    return p;
}

void App::map_level_put(const LevelPlaces& p) {
    if (p.q.size() != map_lv_.rooms.size() || p.t.size() != map_lv_.rooms.size()) return;
    for (size_t i = 0; i < p.q.size(); i++) {
        LevelRoom& r = map_lv_.rooms[i];
        r.q = p.q[i] & 3;
        for (int c = 0; c < 3; c++) r.t[c] = p.t[i][c];
    }
}

// the view where the rooms are now: their triangles shifted in place (a room turned: the view's triangles set again), their
// names and floors, the lines
void App::map_level_show() {
    const size_t n = map_lv_.rooms.size();
    bool again = map_lv_applied_.q.size() != n || map_lv_applied_.t.size() != n;
    for (size_t r = 0; r < n && !again; r++) again = map_lv_.rooms[r].q != map_lv_applied_.q[r];
    if (again) {
        map_level_set(true);
        return;
    }
    std::vector<float> d(n * 3);
    for (size_t r = 0; r < n; r++)
        for (int c = 0; c < 3; c++) d[r * 3 + c] = map_lv_.rooms[r].t[c] - map_lv_applied_.t[r][c];
    map_v3d_.level_shift(map_lv_grp_, d);
    for (size_t r = 0; r < n; r++) map_level_place((int)r);
    map_level_lines();
}

void App::map_level_commit(const LevelPlaces& before) {
    map_lv_undo_.push_back(before);
    if (map_lv_undo_.size() > 300) map_lv_undo_.erase(map_lv_undo_.begin());
    map_lv_redo_.clear();
    map_layout_save();
}

void App::map_level_undo(bool redo) {
    std::vector<LevelPlaces>& from = redo ? map_lv_redo_ : map_lv_undo_;
    std::vector<LevelPlaces>& to = redo ? map_lv_undo_ : map_lv_redo_;
    if (from.empty() || map_lv_grab_ >= 0) return;
    to.push_back(map_level_places());
    map_level_put(from.back());
    from.pop_back();
    map_level_show();
    map_layout_save();
}

bool App::map_level_pivot(float c[3]) const {
    float mn[2] = {FLT_MAX, FLT_MAX}, mx[2] = {-FLT_MAX, -FLT_MAX};
    double ys = 0;
    int ny = 0;
    for (int r : map_lv_sel_) {
        if (r < 0 || r >= (int)map_lv_.rooms.size()) continue;
        const LevelRoom& R = map_lv_.rooms[r];
        for (const auto& f : R.floors) {
            mn[0] = std::min(mn[0], f[0]);
            mn[1] = std::min(mn[1], f[1]);
            mx[0] = std::max(mx[0], f[2]);
            mx[1] = std::max(mx[1], f[3]);
            ys += f[4];
            ny++;
        }
        if (R.floors.empty()) {   // no floors: its name's place, 1.6 m down
            mn[0] = std::min(mn[0], R.mid[0]);
            mx[0] = std::max(mx[0], R.mid[0]);
            mn[1] = std::min(mn[1], R.mid[2]);
            mx[1] = std::max(mx[1], R.mid[2]);
            ys += R.mid[1] + 1600;
            ny++;
        }
    }
    if (!ny) return false;
    c[0] = (mn[0] + mx[0]) * 0.5f;
    c[1] = (float)(ys / ny);
    c[2] = (mn[1] + mx[1]) * 0.5f;
    return true;
}

// a quarter turn of the rooms picked about their middle: +1 left (from above +x goes to +z), -1 right
void App::map_level_turn(int dir) {
    float c[3];
    if (map_lv_grab_ >= 0 || !map_level_pivot(c)) return;
    const LevelPlaces before = map_level_places();
    for (int r : map_lv_sel_) {
        if (r < 0 || r >= (int)map_lv_.rooms.size()) continue;
        LevelRoom& R = map_lv_.rooms[r];
        float x, z;
        map_rot(dir & 3, R.t[0] - c[0], R.t[2] - c[2], x, z);
        R.t[0] = x + c[0];
        R.t[2] = z + c[2];
        R.q = (R.q + dir) & 3;
    }
    map_level_show();
    map_level_commit(before);
}

void App::map_level_nudge(float dx, float dy, float dz) {
    if (map_lv_grab_ >= 0 || map_lv_sel_.empty()) return;
    const LevelPlaces before = map_level_places();
    for (int r : map_lv_sel_)
        if (r >= 0 && r < (int)map_lv_.rooms.size()) {
            map_lv_.rooms[r].t[0] += dx;
            map_lv_.rooms[r].t[1] += dy;
            map_lv_.rooms[r].t[2] += dz;
        }
    map_level_show();
    map_level_commit(before);
}

void App::map_level_back() {
    if (map_lv_grab_ >= 0 || map_lv_sel_.empty()) return;
    const LevelPlaces before = map_level_places();
    bool any = false;
    for (int r : map_lv_sel_)
        if (r >= 0 && r < (int)map_lv_.rooms.size() && lv_moved(map_lv_.rooms[r])) {
            LevelRoom& R = map_lv_.rooms[r];
            R.q = R.q0;
            memcpy(R.t, R.t0, sizeof R.t);
            any = true;
        }
    if (!any) return;
    map_level_show();
    map_level_commit(before);
}

bool App::map_level_keys() const {
    return !sel_.f && sel_folder_ == kPageMap && map_3d_ && map_lv_.block >= 0 && map_lv_.block == map_lv_want_ && !map_lv_.tris.empty();
}

// where the places are kept: the studio's settings folder; a check run - its probe's folder (no probe: nowhere)
fs::path App::map_layout_file() const {
    if (!map_probe_.empty()) return u8path(map_probe_) / "level_layout.json";
    if (!shot_path.empty() || settings_dir_.empty()) return fs::path();
    return settings_dir_ / "level_layout.json";
}

void App::map_layout_save(bool places) {
    const fs::path p = map_layout_file();
    if (p.empty()) return;
    json j = json::object();
    Bytes b;
    if (read_file(p, b)) {
        try {
            j = json::parse(b.begin(), b.end());
        } catch (...) {
            j = json::object();
        }
        if (!j.is_object()) j = json::object();
    }
    j["format"] = "dc-level-layout-1";
    j["about"] = "The Room map's 3D levels as put by hand: a room's own point (x, y, z) goes to the level at (x, z) turned q quarters "
                 "left (from above +x to +z), then t added; game units (mm), Y down";
    j["step"] = map_lv_step_;
    if (places && map_lv_.block >= 0 && !map_lv_.rooms.empty() && !map_lv_.name.empty()) {
        json bl = json::object();   // t as the floats are: taken back the same
        for (const LevelRoom& r : map_lv_.rooms) bl[r.stem] = json{{"q", r.q}, {"t", json::array({r.t[0], r.t[1], r.t[2]})}};
        if (!j.contains("blocks") || !j["blocks"].is_object()) j["blocks"] = json::object();
        j["blocks"][map_lv_.name] = bl;
    }
    write_text(p, j.dump(1));
}

void App::map_layout_load() {
    const fs::path p = map_layout_file();
    Bytes b;
    if (p.empty() || !read_file(p, b)) return;
    json j;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return;
    }
    if (!j.is_object()) return;
    auto st = j.find("step");
    if (st != j.end() && st->is_number_integer()) map_lv_step_ = std::clamp(st->get<int>(), 1, 4096);
    auto bs = j.find("blocks");
    if (bs == j.end() || !bs->is_object()) return;
    auto bl = bs->find(map_lv_.name);
    if (bl == bs->end() || !bl->is_object()) return;
    for (LevelRoom& r : map_lv_.rooms) {
        auto e = bl->find(r.stem);
        if (e == bl->end() || !e->is_object()) continue;
        auto q = e->find("q");
        auto t = e->find("t");
        if (q != e->end() && q->is_number_integer()) r.q = q->get<int>() & 3;
        if (t != e->end() && t->is_array() && t->size() == 3 && (*t)[0].is_number() && (*t)[1].is_number() && (*t)[2].is_number())
            for (int c = 0; c < 3; c++) r.t[c] = (*t)[c].get<float>();
    }
}

// (S35, the player: "the transform's step in units - 1, 5, 10 ... or 1, 2, 4, 8, 16"): the Room map's row in 3D - the step, the
// quarter turns and back where the build put them, for the rooms picked
void App::map_level_bar(float bar_x1) {
    const ImGuiStyle& st = ImGui::GetStyle();
    auto fit = [&](float w) {   // on the row where it fits, else under it
        if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + w < bar_x1) ImGui::SameLine();
    };
    const float cw = ImGui::CalcTextSize("00000").x + ImGui::GetFrameHeight() + st.FramePadding.x * 2;
    fit(ImGui::CalcTextSize("Step").x + st.ItemInnerSpacing.x + cw);
    ImGui::SetNextItemWidth(cw);
    if (ImGui::BeginCombo("Step", strfmt("%d", map_lv_step_).c_str(), ImGuiComboFlags_HeightLargest)) {
        for (int s : kLvSteps)
            if (ImGui::Selectable(strfmt("%d", s).c_str(), s == map_lv_step_)) {
                map_lv_step_ = s;
                map_layout_save(false);
            }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The rooms move by this many game units (mm): the arrows, the arrow keys, Page Up and Down. [ ]: smaller, bigger");
    const bool any = !map_lv_sel_.empty();
    bool back = false;
    for (int r : map_lv_sel_) back = back || (r >= 0 && r < (int)map_lv_.rooms.size() && lv_moved(map_lv_.rooms[r]));
    const char* none = "Pick rooms first: a click on one (Ctrl: more)";
    fit(ImGui::CalcTextSize("Turn left").x + st.FramePadding.x * 2);
    ImGui::BeginDisabled(!any);
    if (ImGui::SmallButton("Turn left")) map_level_turn(1);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", any ? "The rooms picked a quarter turn left, about their middle (Q)" : none);
    fit(ImGui::CalcTextSize("Turn right").x + st.FramePadding.x * 2);
    ImGui::BeginDisabled(!any);
    if (ImGui::SmallButton("Turn right")) map_level_turn(-1);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", any ? "The rooms picked a quarter turn right, about their middle (E)" : none);
    fit(ImGui::CalcTextSize("Put back").x + st.FramePadding.x * 2);
    ImGui::BeginDisabled(!back);
    if (ImGui::SmallButton("Put back")) map_level_back();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", back ? "The rooms picked back where the build put them (Ctrl+Z: undo)" : any ? "The rooms picked are where the build put them" : none);
}

// the view's triangles: all of the level, or without what is high over the rooms' floors (Ceilings off); each room where it is
// now (S35)
void App::map_level_set(bool keep_view) {
    if (!map_v3d_.init()) return;
    View3D& v = map_v3d_;
    v.textured = true;
    v.vcolors = true;
    v.grid = false;
    v.cull = true;
    v.wire = false;
    v.skeleton = false;
    std::vector<View3D::LevelTri> shown;
    map_lv_shown_.clear();
    map_lv_grp_.clear();
    const int nr = (int)map_lv_.rooms.size();
    for (size_t i = 0; i < map_lv_.tris.size(); i++) {
        if (!map_lv_ceil_ && i < map_lv_.high.size() && map_lv_.high[i]) continue;
        View3D::LevelTri t = map_lv_.tris[i];
        const int r = i < map_lv_.room.size() ? map_lv_.room[i] : -1;
        if (r >= 0 && r < nr && lv_moved(map_lv_.rooms[r]))
            for (int k = 0; k < 3; k++) {
                float o[3];
                lv_xf(map_lv_.rooms[r], t.p[k], o);
                memcpy(t.p[k], o, sizeof o);
            }
        shown.push_back(t);
        map_lv_shown_.push_back((int)i);
        map_lv_grp_.push_back(r);
    }
    v.set_level(shown, map_lv_.pics, keep_view);
    v.lit = false;
    map_lv_applied_ = map_level_places();
    for (int r = 0; r < nr; r++) map_level_place(r);
    if (!keep_view) {
        v.set_angles(0, 0.95f);
        map_level_fit(0);
    }
    map_level_lines();
}

// the doors' joins where the rooms are now - from a door's zone edge to the door back's, a post 1.5 m up at each (green: they
// meet, blue: within 0.5 m, orange: apart); the floors of the rooms picked in yellow, of the room under the mouse in white
void App::map_level_lines() {
    std::vector<float> l;
    const int nr = (int)map_lv_.rooms.size();
    for (const LevelJoin& j : map_lv_.joins) {
        if (j.a < 0 || j.a >= nr || j.b < 0 || j.b >= nr) continue;
        float wa[3], wb[3];
        lv_xf(map_lv_.rooms[j.a], j.pa, wa);
        lv_xf(map_lv_.rooms[j.b], j.pb, wb);
        const float dist = sqrtf((wa[0] - wb[0]) * (wa[0] - wb[0]) + (wa[1] - wb[1]) * (wa[1] - wb[1]) + (wa[2] - wb[2]) * (wa[2] - wb[2]));
        const float col[3] = {dist < 500 ? 0.3f : 1.0f, dist < 50 ? 1.0f : dist < 500 ? 0.8f : 0.5f, dist < 50 ? 0.4f : dist < 500 ? 0.9f : 0.2f};
        auto put = [&](float x, float y, float z) { l.insert(l.end(), {x, y, z, col[0], col[1], col[2]}); };
        put(wa[0], wa[1], wa[2]);
        put(wb[0], wb[1], wb[2]);
        put(wa[0], wa[1], wa[2]);
        put(wa[0], wa[1] - 1500, wa[2]);
        if (dist > 50) {
            put(wb[0], wb[1], wb[2]);
            put(wb[0], wb[1] - 1500, wb[2]);
        }
    }
    auto frame = [&](int r, float cr, float cg, float cb) {
        if (r < 0 || r >= nr) return;
        for (const auto& f : map_lv_.rooms[r].floors) {
            const float y = f[4] - 20, c[4][2] = {{f[0], f[1]}, {f[2], f[1]}, {f[2], f[3]}, {f[0], f[3]}};
            for (int k = 0; k < 4; k++) {
                const float* a = c[k];
                const float* b = c[(k + 1) % 4];
                l.insert(l.end(), {a[0], y, a[1], cr, cg, cb, b[0], y, b[1], cr, cg, cb});
            }
        }
    };
    for (int r : map_lv_sel_) frame(r, 1.0f, 0.85f, 0.3f);
    if (std::find(map_lv_sel_.begin(), map_lv_sel_.end(), map_lv_hov_) == map_lv_sel_.end()) frame(map_lv_hov_, 1, 1, 1);
    map_v3d_.set_lines(l);
}

// the view on the level's floors (3 m over them); 1 - from straight above (north up), 2 - from aside
void App::map_level_fit(int how) {
    float mn[3] = {FLT_MAX, FLT_MAX, FLT_MAX}, mx[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const LevelRoom& r : map_lv_.rooms)
        for (const auto& f : r.floors) {
            mn[0] = std::min(mn[0], f[0]);
            mx[0] = std::max(mx[0], f[2]);
            mn[2] = std::min(mn[2], f[1]);
            mx[2] = std::max(mx[2], f[3]);
            mn[1] = std::min(mn[1], f[4] - 3000);
            mx[1] = std::max(mx[1], f[4]);
        }
    if (mn[0] > mx[0]) map_v3d_.fit();
    else map_v3d_.fit_box(mn, mx);
    if (how == 1) map_v3d_.set_angles(0, 1.5f);
    else if (how == 2) map_v3d_.set_angles(0.45f, 0.8f);
}

// ---------------------------------------------------------------- the page in 3D
void App::view_room_map_3d(float x0, float y0, float w, float h) {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 c0(x0, y0), c1(x0 + w, y0 + h);
    ImGui::InvisibleButton("##roommap3d", ImVec2(w, h), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    if (!map_lv_sel_.empty())   // 09.11.2026 (S35): the arrow keys and Page Up / Down move the rooms picked, not the window's focus
        for (ImGuiKey k : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_PageUp, ImGuiKey_PageDown})
            ImGui::SetItemKeyOwner(k);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    View3D& v = map_v3d_;
    if (map_lv_.block < 0 || map_lv_.block != map_lv_want_ || map_lv_.tris.empty() || !v.init()) {
        dl->AddRectFilled(c0, c1, IM_COL32(18, 20, 24, 255));
        const char* t = map_lv_busy_.load() || (map_lv_want_ >= 0 && map_lv_.block != map_lv_want_) ? "Building the level..."
                        : map_lv_.block >= 0                                                         ? "No rooms of this block were read"
                                                                                                     : "Pick a block above";
        dl->AddText(ImVec2(c0.x + 12, c0.y + 10), IM_COL32(150, 156, 168, 255), t);
        return;
    }
    // flying, as in a room: the right button held with W A S D (Q E down and up, Shift three times faster); the wheel then - the
    // speed; once flying the mouse turns the view about its eye. A hold that moved the mouse first pans
    const bool was = map_lv_fly_;
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        map_lv_fly_ = true;
        map_lv_fly_used_ = false;
        map_lv_rmb_ = 0;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) map_lv_fly_ = false;
    if (map_lv_fly_ && map_lv_rmb_ == 0 && !io.WantTextInput) {
        const bool key = ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_D) ||
                         ImGui::IsKeyDown(ImGuiKey_Q) || ImGui::IsKeyDown(ImGuiKey_E) || io.MouseWheel != 0;
        if (key) map_lv_rmb_ = 2;
        else if (io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] >= 16) map_lv_rmb_ = 1;
    }
    if (map_lv_fly_ && map_lv_rmb_ == 2 && !io.WantTextInput) {
        auto k = [](ImGuiKey x) { return ImGui::IsKeyDown(x) ? 1.0f : 0.0f; };
        const float f = k(ImGuiKey_W) - k(ImGuiKey_S), r = k(ImGuiKey_D) - k(ImGuiKey_A), u = k(ImGuiKey_E) - k(ImGuiKey_Q);
        if (f != 0 || r != 0 || u != 0) {
            if (!map_lv_fly_used_) v.pivot_ahead(1.5f);
            const float sp = std::clamp(v.size_m() * 0.1f, 3.0f, 15.0f) * map_lv_fly_speed_ * (io.KeyShift ? 3.0f : 1.0f) * std::min(io.DeltaTime, 0.1f);
            v.fly(f * sp, r * sp, u * sp);
            map_lv_fly_used_ = true;
        }
        if (io.MouseWheel != 0) {
            map_lv_fly_speed_ = std::clamp(map_lv_fly_speed_ * powf(2.0f, io.MouseWheel), 0.25f, 8.0f);
            map_lv_fly_used_ = true;
        }
        if (map_lv_fly_used_ && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) v.look(io.MouseDelta.x, io.MouseDelta.y);
    }
    if (was && !map_lv_fly_ && map_lv_fly_used_) v.pivot_ahead(8.0f);   // the flight over: it turns about a point ahead
    const int nr = (int)map_lv_.rooms.size();
    // 09.11.2026 (S35, the player: "let me move these rooms, put them together into one map"): the handles of the rooms picked
    // (where the last frame drew them) - the one under the mouse; a press on it holds it: the rooms go along its arrow (the
    // square: on the floor) by the step; Esc or the right button - back where they were. A drag anywhere else turns the view
    auto handle_at = [&](float mx, float my) {
        if (!map_lv_gz_on_) return -1;
        const float* o = map_lv_gz_[0];
        for (int k = 0; k < 3; k++) {
            const float* a = map_lv_gz_[k + 1];
            const float dx = a[0] - o[0], dy = a[1] - o[1], l2 = dx * dx + dy * dy;
            if (l2 < 14 * 14) continue;   // seen end on: no handle
            const float l = sqrtf(l2);
            float t = ((mx - o[0]) * dx + (my - o[1]) * dy) / l2;
            if (t < 0.15f || t > 1 + 8 / l) continue;
            t = std::min(t, 1.0f);
            const float qx = o[0] + dx * t - mx, qy = o[1] + dy * t - my;
            if (qx * qx + qy * qy < 7 * 7) return k;
        }
        const float ux = map_lv_gz_[1][0] - o[0], uy = map_lv_gz_[1][1] - o[1], vx = map_lv_gz_[3][0] - o[0], vy = map_lv_gz_[3][1] - o[1];
        const float det = ux * vy - uy * vx;
        if (fabsf(det) > 60) {   // the floor seen edge on: no square
            const float px = mx - o[0], py = my - o[1], a = (px * vy - py * vx) / det, b = (ux * py - uy * px) / det;
            if (a >= 0.2f && a <= 0.45f && b >= 0.2f && b <= 0.45f) return 3;
        }
        return -1;
    };
    const bool grabbing = map_lv_grab_ >= 0;   // a hold this frame began with (the keys wait the frame it ends)
    if (map_lv_grab_ < 0)
        map_lv_hot_ = hov && !map_lv_fly_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
                              (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                          ? handle_at(io.MousePos.x, io.MousePos.y)
                          : -1;
    if (map_lv_grab_ < 0 && map_lv_hot_ >= 0 && hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        map_lv_grab_ = map_lv_hot_;
        map_lv_grab0_ = map_level_places();
        map_lv_grab_m_[0] = io.MousePos.x;
        map_lv_grab_m_[1] = io.MousePos.y;
        memset(map_lv_grab_d_, 0, sizeof map_lv_grab_d_);
        map_lv_press_ = -2;
        if (map_lv_grab_ < 3) {
            const float* o = map_lv_gz_[0];
            const float* a = map_lv_gz_[map_lv_grab_ + 1];
            const float dx = a[0] - o[0], dy = a[1] - o[1], l = std::max(1.0f, sqrtf(dx * dx + dy * dy));
            map_lv_grab_dir_[0] = dx / l;
            map_lv_grab_dir_[1] = dy / l;
            map_lv_grab_mpp_ = map_lv_gz_len_ / l;   // game mm a pixel along the arrow
        } else {
            map_lv_grab_g_[2] = map_lv_gz_c_[1];
            if (!v.ground(io.MousePos.x - c0.x, io.MousePos.y - c0.y, map_lv_grab_g_[2], map_lv_grab_g_[0], map_lv_grab_g_[1])) map_lv_grab_ = -1;
        }
    }
    if (map_lv_grab_ >= 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {   // back where they were
            map_level_put(map_lv_grab0_);
            map_lv_grab_ = -1;
            map_level_show();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // let go: a step of undo if they moved
            map_lv_grab_ = -1;
            if (map_lv_grab_d_[0] != 0 || map_lv_grab_d_[1] != 0 || map_lv_grab_d_[2] != 0) map_level_commit(map_lv_grab0_);
        } else {
            float d[3] = {0, 0, 0};
            if (map_lv_grab_ < 3) {
                const float s = ((io.MousePos.x - map_lv_grab_m_[0]) * map_lv_grab_dir_[0] + (io.MousePos.y - map_lv_grab_m_[1]) * map_lv_grab_dir_[1]) *
                                map_lv_grab_mpp_;
                d[map_lv_grab_] = map_lv_grab_ == 1 ? -s : s;   // up: the game's Y goes down
            } else {
                float gx, gz;
                if (v.ground(io.MousePos.x - c0.x, io.MousePos.y - c0.y, map_lv_grab_g_[2], gx, gz)) {
                    d[0] = gx - map_lv_grab_g_[0];
                    d[2] = gz - map_lv_grab_g_[1];
                } else memcpy(d, map_lv_grab_d_, sizeof d);
            }
            const float st = (float)std::max(1, map_lv_step_);
            for (float& x : d) x = roundf(x / st) * st + 0.0f;
            if (d[0] != map_lv_grab_d_[0] || d[1] != map_lv_grab_d_[1] || d[2] != map_lv_grab_d_[2]) {
                memcpy(map_lv_grab_d_, d, sizeof d);
                map_level_put(map_lv_grab0_);
                for (int r : map_lv_sel_)
                    if (r >= 0 && r < nr)
                        for (int c = 0; c < 3; c++) map_lv_.rooms[r].t[c] += d[c];
                map_level_show();
            }
        }
    }
    if (act || hov) {
        if (act && map_lv_grab_ < 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) v.orbit(io.MouseDelta.x, io.MouseDelta.y);
        if (act && ((map_lv_rmb_ != 2 && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f)) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)))
            v.pan(io.MouseDelta.x, io.MouseDelta.y);
        if (hov && io.MouseWheel != 0 && !(map_lv_fly_ && map_lv_rmb_ != 1)) v.zoom(io.MouseWheel);
        if (hov && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {   // (S35) the rooms picked, if any
            float mn[3] = {FLT_MAX, FLT_MAX, FLT_MAX}, mx[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
            for (int r : map_lv_sel_)
                if (r >= 0 && r < nr)
                    for (const auto& f : map_lv_.rooms[r].floors) {
                        mn[0] = std::min(mn[0], f[0]);
                        mx[0] = std::max(mx[0], f[2]);
                        mn[2] = std::min(mn[2], f[1]);
                        mx[2] = std::max(mx[2], f[3]);
                        mn[1] = std::min(mn[1], f[4] - 3000);
                        mx[1] = std::max(mx[1], f[4]);
                    }
            if (mn[0] <= mx[0]) v.fit_box(mn, mx);
            else map_level_fit(0);
        }
    }
    // (S35) the keys of the rooms picked - the mouse over the view, not flying, no hold: Q / E a quarter turn left / right, the
    // arrow keys (along X or Z, as the view shows them) and Page Up / Down a step, [ ] the step, Ctrl+A all, Esc none;
    // Ctrl+Z / Ctrl+Y - undo and redo of the places (the page's own: edit_history leaves them)
    const bool keys = !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && editor_keys();
    if (keys && hov && !grabbing && map_lv_grab_ < 0 && !map_lv_fly_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        if (!io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) map_level_turn(1);
            if (ImGui::IsKeyPressed(ImGuiKey_E, false)) map_level_turn(-1);
            const int ns = (int)(sizeof kLvSteps / sizeof kLvSteps[0]);
            int si = 0;
            while (si < ns - 1 && kLvSteps[si] < map_lv_step_) si++;
            if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) {
                map_lv_step_ = kLvSteps[std::max(0, si - 1)];
                map_layout_save(false);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) {
                map_lv_step_ = kLvSteps[std::min(ns - 1, kLvSteps[si] == map_lv_step_ ? si + 1 : si)];
                map_layout_save(false);
            }
            const float st = (float)std::max(1, map_lv_step_);
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) map_level_nudge(0, -st, 0);
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) map_level_nudge(0, st, 0);
            const int ar = (int)ImGui::IsKeyPressed(ImGuiKey_RightArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
            const int au = (int)ImGui::IsKeyPressed(ImGuiKey_UpArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_DownArrow);
            if ((ar || au) && map_lv_gz_on_) {   // right: X or Z, whichever goes more across the screen; up: the other one
                const float* o = map_lv_gz_[0];
                float ex[2] = {map_lv_gz_[1][0] - o[0], map_lv_gz_[1][1] - o[1]}, ez[2] = {map_lv_gz_[3][0] - o[0], map_lv_gz_[3][1] - o[1]};
                for (float* e : {ex, ez}) {
                    const float l = sqrtf(e[0] * e[0] + e[1] * e[1]);
                    if (l > 1e-3f) {
                        e[0] /= l;
                        e[1] /= l;
                    }
                }
                const bool right_x = fabsf(ex[0]) >= fabsf(ez[0]);
                const float rs = (right_x ? ex[0] : ez[0]) >= 0 ? 1.0f : -1.0f, us = (right_x ? ez[1] : ex[1]) <= 0 ? 1.0f : -1.0f;
                float d[3] = {0, 0, 0};
                d[right_x ? 0 : 2] += ar * rs * st;
                d[right_x ? 2 : 0] += au * us * st;
                map_level_nudge(d[0], d[1], d[2]);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !map_lv_sel_.empty()) {
                map_lv_sel_.clear();
                map_level_lines();
            }
        } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) {
            map_lv_sel_.clear();
            for (int r = 0; r < nr; r++) map_lv_sel_.push_back(r);
            map_level_lines();
        }
    }
    if (keys && !ImGui::IsAnyItemActive() && map_level_keys()) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) map_level_undo(false);
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
            map_level_undo(true);
    }
    const int iw = std::max(8, (int)w), ih = std::max(8, (int)h);
    v.render(iw, ih);
    dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)v.texture()), c0, ImVec2(c0.x + iw, c0.y + ih), ImVec2(0, 1), ImVec2(1, 0));
    // the room under the mouse: the triangle there (the view's numbers, not more often than every 3 frames, the mouse still)
    const float mx = io.MousePos.x - c0.x, my = io.MousePos.y - c0.y;
    int hr = map_lv_hov_;
    if (!hov || map_lv_fly_) hr = -1;
    else if ((mx != map_lv_hov_xy_[0] || my != map_lv_hov_xy_[1]) && frame_no - map_lv_hov_frame_ >= 3 && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
             !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        map_lv_hov_frame_ = frame_no;
        map_lv_hov_xy_[0] = mx;
        map_lv_hov_xy_[1] = my;
        const std::vector<int> ids = v.ids_in_box((int)mx, (int)my, (int)mx + 1, (int)my + 1);
        hr = -1;
        for (int id : ids)
            if (id >= 0 && id < (int)map_lv_shown_.size()) {
                const int full = map_lv_shown_[id];
                if (full >= 0 && full < (int)map_lv_.room.size()) hr = map_lv_.room[full];
                break;
            }
    }
    if (hr != map_lv_hov_) {
        map_lv_hov_ = hr;
        map_level_lines();
    }
    // (S35) a click on a room (no drag): it is picked (Ctrl: added or dropped), on nothing - none picked; a double click on a
    // room: it opens, on nothing - fit
    if (hov && map_lv_grab_ < 0 && !grabbing && map_lv_hot_ < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        map_lv_press_ = map_lv_hov_;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            map_lv_press_ = -2;
            if (map_lv_hov_ >= 0 && map_lv_hov_ < nr && map_lv_.rooms[map_lv_hov_].f) {
                const DiscFile* f = map_lv_.rooms[map_lv_hov_].f;
                room_open(f);   // as a click on it in Library - the Room tab, its page
                open_req_ = f;
                return;
            }
            map_level_fit(0);
        }
    }
    if (map_lv_press_ != -2 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const int p = map_lv_press_;
        map_lv_press_ = -2;
        if (hov && p == map_lv_hov_ && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16) {
            if (io.KeyCtrl) {
                if (p >= 0) {
                    auto it = std::find(map_lv_sel_.begin(), map_lv_sel_.end(), p);
                    if (it != map_lv_sel_.end()) map_lv_sel_.erase(it);
                    else map_lv_sel_.push_back(p);
                }
            } else {
                map_lv_sel_.clear();
                if (p >= 0) map_lv_sel_.push_back(p);
            }
            map_level_lines();
        }
    }
    // the rooms' names over their middle (orange: put where the game's map has it - no door joins it; yellow ground: picked)
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    dl->PushClipRect(c0, c1, true);
    std::vector<ImVec4> put;   // the names drawn (a name over another moves down a line)
    for (int i = 0; i < nr; i++) {
        const LevelRoom& r = map_lv_.rooms[i];
        float sx, sy;
        if (!v.project(r.mid[0], r.mid[1], r.mid[2], sx, sy)) continue;
        const ImVec2 p(c0.x + sx, c0.y + sy);
        if (p.x < c0.x - 60 || p.x > c1.x + 60 || p.y < c0.y - 20 || p.y > c1.y + 20) continue;
        auto ci = cache_.find(r.f);
        const bool unsaved = ci != cache_.end() && ci->second->ed.unsaved();
        const std::string t = r.stem + (unsaved ? " *" : "");
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str());
        ImVec2 tp(p.x - ts.x / 2, p.y - ts.y / 2);
        for (int tries = 0; tries < 6; tries++) {
            bool over = false;
            for (const ImVec4& o : put) over = over || (tp.x - 3 < o.z && tp.x + ts.x + 3 > o.x && tp.y - 1 < o.w && tp.y + ts.y + 1 > o.y);
            if (!over) break;
            tp.y += ts.y + 3;
        }
        put.push_back(ImVec4(tp.x - 3, tp.y - 1, tp.x + ts.x + 3, tp.y + ts.y + 1));
        const bool hot = i == map_lv_hov_, picked = std::find(map_lv_sel_.begin(), map_lv_sel_.end(), i) != map_lv_sel_.end();
        const bool prob = room_problem(room_st(r.stem));   // 13.11.2026 (S56): marked Problem in Display - its name on red
        dl->AddRectFilled(ImVec2(tp.x - 3, tp.y - 1), ImVec2(tp.x + ts.x + 3, tp.y + ts.y + 1),
                          hot ? IM_COL32(44, 48, 58, 235) : picked ? IM_COL32(92, 74, 22, 235) : prob ? IM_COL32(150, 46, 46, 235) : IM_COL32(10, 11, 14, 170), 2);
        dl->AddText(font, fs, tp,
                    hot || picked ? IM_COL32(255, 230, 140, 255)
                    : r.how == 2  ? IM_COL32(255, 180, 110, 255)
                    : unsaved     ? IM_COL32(255, 220, 120, 255)
                                  : IM_COL32(230, 232, 236, 255),
                    t.c_str());
    }
    // (S35) the handles of the rooms picked over their middle: X red, up green, Z blue, the floor's square yellow; the longest
    // arrow 90 px
    map_lv_gz_on_ = false;
    float pc[3];
    if (!map_lv_sel_.empty() && !map_lv_fly_ && map_level_pivot(pc)) {
        static const float kAx[3][3] = {{1, 0, 0}, {0, -1, 0}, {0, 0, 1}};
        float ox = 0, oy = 0, big = 0;
        bool ok = v.project(pc[0], pc[1], pc[2], ox, oy);
        for (int k = 0; k < 3 && ok; k++) {
            float sx, sy;
            ok = v.project(pc[0] + kAx[k][0] * 1000, pc[1] + kAx[k][1] * 1000, pc[2] + kAx[k][2] * 1000, sx, sy);
            big = std::max(big, sqrtf((sx - ox) * (sx - ox) + (sy - oy) * (sy - oy)));
        }
        if (ok && big > 1e-3f) {
            const float L = 1000.0f * 90.0f / big;
            float g[4][2] = {{c0.x + ox, c0.y + oy}};
            for (int k = 0; k < 3 && ok; k++) {
                float sx, sy;
                ok = v.project(pc[0] + kAx[k][0] * L, pc[1] + kAx[k][1] * L, pc[2] + kAx[k][2] * L, sx, sy);
                g[k + 1][0] = c0.x + sx;
                g[k + 1][1] = c0.y + sy;
            }
            if (ok) {
                memcpy(map_lv_gz_, g, sizeof g);
                memcpy(map_lv_gz_c_, pc, sizeof pc);
                map_lv_gz_len_ = L;
                map_lv_gz_on_ = true;
            }
        }
    }
    if (map_lv_gz_on_) {
        const ImVec2 o(map_lv_gz_[0][0], map_lv_gz_[0][1]);
        const int cur = map_lv_grab_ >= 0 ? map_lv_grab_ : map_lv_hot_;
        const ImVec2 ux(map_lv_gz_[1][0] - o.x, map_lv_gz_[1][1] - o.y), uz(map_lv_gz_[3][0] - o.x, map_lv_gz_[3][1] - o.y);
        auto at = [&](float a, float b) { return ImVec2(o.x + ux.x * a + uz.x * b, o.y + ux.y * a + uz.y * b); };
        if (fabsf(ux.x * uz.y - ux.y * uz.x) > 60)
            dl->AddQuadFilled(at(0.2f, 0.2f), at(0.45f, 0.2f), at(0.45f, 0.45f), at(0.2f, 0.45f), cur == 3 ? IM_COL32(255, 230, 120, 210) : IM_COL32(240, 200, 60, 120));
        static const ImU32 kCol[3] = {IM_COL32(235, 75, 70, 255), IM_COL32(95, 215, 95, 255), IM_COL32(80, 145, 255, 255)};
        for (int k = 0; k < 3; k++) {
            const ImVec2 e(map_lv_gz_[k + 1][0], map_lv_gz_[k + 1][1]);
            const float dx = e.x - o.x, dy = e.y - o.y, l = sqrtf(dx * dx + dy * dy);
            if (l < 14) continue;
            const ImU32 col = cur == k ? IM_COL32(255, 230, 120, 255) : kCol[k];
            const float ex = dx / l, ey = dy / l;
            dl->AddLine(ImVec2(o.x + dx * 0.15f, o.y + dy * 0.15f), ImVec2(e.x - ex * 6, e.y - ey * 6), col, cur == k ? 3.5f : 2.5f);
            dl->AddTriangleFilled(ImVec2(e.x + ex * 5, e.y + ey * 5), ImVec2(e.x - ex * 9 - ey * 6, e.y - ey * 9 + ex * 6), ImVec2(e.x - ex * 9 + ey * 6, e.y - ey * 9 - ex * 6),
                                  col);
        }
        dl->AddCircleFilled(o, 3.5f, IM_COL32(240, 240, 240, 230));
        if (map_lv_grab_ >= 0) {   // how far the hold took them
            const float* d = map_lv_grab_d_;
            const std::string t = map_lv_grab_ == 0   ? strfmt("X %+.0f", d[0])
                                  : map_lv_grab_ == 1 ? strfmt("up %+.0f", 0.0f - d[1])
                                  : map_lv_grab_ == 2 ? strfmt("Z %+.0f", d[2])
                                                      : strfmt("X %+.0f  Z %+.0f", d[0], d[2]);
            const ImVec2 tp(o.x + 12, o.y + 10), ts = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str());
            dl->AddRectFilled(ImVec2(tp.x - 3, tp.y - 1), ImVec2(tp.x + ts.x + 3, tp.y + ts.y + 1), IM_COL32(10, 11, 14, 200), 2);
            dl->AddText(font, fs, tp, IM_COL32(255, 230, 140, 255), t.c_str());
        }
    }
    dl->PopClipRect();
    if (hov && !map_lv_fly_ && map_lv_grab_ < 0 && map_lv_hot_ >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        static const char* const kWhat[4] = {"along X", "up and down", "along Z", "on the floor (X and Z)"};
        ImGui::SetTooltip("Drag: the rooms picked %s, by the step (%d)", kWhat[map_lv_hot_], map_lv_step_);
    } else if (hov && map_lv_hov_ >= 0 && map_lv_hov_ < nr && !map_lv_fly_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const LevelRoom& r = map_lv_.rooms[map_lv_hov_];
        const std::string how = r.how == 0 ? std::string("The first room of the level")
                                : r.how == 1  ? "Joined to " + r.by
                                : r.by.empty() ? std::string("No door joins it: where the game's map has it")
                                               : "Where the game's map has it: " + r.by;
        ImGui::SetTooltip("%s", strfmt("%s\n%s%s\nTriangles %d\nClick: pick it (Ctrl: add or drop), double click: open it", room_label(r.id).c_str(), how.c_str(),
                                       lv_moved(r) ? "\nMoved by hand" : "", r.tris)
                                    .c_str());
    }
}

}  // namespace dc
