// 12.11.2026 (S44): the walls of a room from your model of it (collroom.h). The plan of each level in cells of 25 mm (a cell
// counts when its middle is on a floor of the level: the first floor of its row there, as the records go); a cell holds a thing
// when a triangle of the room crosses its column between 150 mm and 1.7 m over that floor (not above the floor of another level
// over it). The game's model (old) and yours (new) - their cells compared one cell apart (a vertex moved by less than a cell
// makes no wall): a wall the game's model explains (a fifth of its cells, 8 at least, hold a thing) whose cells now mostly hold
// nothing goes off - unless the script switches it (it would switch it back); the new cells away from the old things and from
// the walls that stay on, 0.01 m2 or more of them together, are a new thing - one wall when it fills 80% of its box, else its
// box cut in two where the two boxes of its cells are the least, the emptiest box first, until each is 80% full (12 at most).
#include "collroom.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <set>

#include "retarget.h"

namespace dc {

namespace {

constexpr float kLow = 150.f, kHigh = 1700.f;   // the band over a floor where a thing stops Regina, mm
constexpr double kMinM2 = 0.01;                 // the smallest thing (and the least floor a box gives back when cut)
constexpr int kMaxBoxes = 12;                   // the walls of one thing at most
constexpr double kFill = 0.8;                   // a box this full of its thing is not cut
constexpr size_t kMaxCells = 3u << 20;          // the cells of the plan at most (a larger room: cells of 50 mm, 100 mm...)

int group_of(const std::string& key) {   // group_NN as the game names a part (-1: not)
    if (key.size() < 8 || key.size() > 10 || key.compare(0, 6, "group_") != 0) return -1;
    for (size_t i = 6; i < key.size(); i++)
        if (!isdigit((unsigned char)key[i])) return -1;
    const int g = atoi(key.c_str() + 6);
    return strfmt("group_%02d", g) == key ? g : -1;
}

int16_t mm16(float m) { return (int16_t)std::clamp(lroundf(m * 1000.f), -32768L, 32767L); }

struct P3 { float x, y, z; };

// Sutherland-Hodgman: the part of a polygon on one side of the plane x = v (z = v with along_z), the plane itself in it
int clip(const P3* in, int n, P3* out, bool along_z, float v, bool keep_above) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const P3& a = in[i];
        const P3& b = in[(i + 1) % n];
        const float pa = along_z ? a.z : a.x, pb = along_z ? b.z : b.x;
        const float da = keep_above ? pa - v : v - pa, db = keep_above ? pb - v : v - pb;
        if (da >= 0) out[m++] = a;
        if ((da >= 0) != (db >= 0)) {
            const float t = da / (da - db);
            out[m++] = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)};
        }
    }
    return m;
}

struct Plan {                      // the cells of the room's plan
    int x0 = 0, z0 = 0, nx = 0, nz = 0, cs = 25;
    struct Lv {
        int lv = 0;
        std::vector<float> lo, hi;   // the band (Y down: lo above hi); hi NAN - no floor there, lo NAN - no room for a thing
        std::vector<uint8_t> m;      // 1 - a thing of the game's model there, 2 - of yours
    };
    std::vector<Lv> lv;
    size_t n() const { return (size_t)nx * (size_t)nz; }
};

bool floor_ok(const FloorRec& f) { return f.type == 0 && f.sx > 0 && f.sz > 0; }

// the cells whose middle is in [ax, bx] x [az, bz] (at least the one of its middle); false - none in the plan
bool cells_in(const Plan& P, float ax, float bx, float az, float bz, int& i0, int& i1, int& k0, int& k1) {
    const float s = (float)P.cs;
    i0 = (int)ceilf((ax - P.x0) / s - 0.5f);
    i1 = (int)floorf((bx - P.x0) / s - 0.5f);
    if (i0 > i1) i0 = i1 = (int)floorf(((ax + bx) * 0.5f - P.x0) / s);
    k0 = (int)ceilf((az - P.z0) / s - 0.5f);
    k1 = (int)floorf((bz - P.z0) / s - 0.5f);
    if (k0 > k1) k0 = k1 = (int)floorf(((az + bz) * 0.5f - P.z0) / s);
    i0 = std::max(i0, 0); k0 = std::max(k0, 0);
    i1 = std::min(i1, P.nx - 1); k1 = std::min(k1, P.nz - 1);
    return i0 <= i1 && k0 <= k1;
}

bool plan_of(const Collision& c, Plan& P) {
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (int L = 0; L < 16; L++) {
        bool any = false;
        for (const FloorRec& f : c.floors[(size_t)L + 1]) {
            if (!floor_ok(f)) continue;
            any = true;
            lo[0] = std::min(lo[0], (float)f.x); hi[0] = std::max(hi[0], (float)f.x + f.sx);
            lo[1] = std::min(lo[1], (float)f.z); hi[1] = std::max(hi[1], (float)f.z + f.sz);
        }
        if (any) { P.lv.emplace_back(); P.lv.back().lv = L; }
    }
    if (P.lv.empty()) return false;
    for (P.cs = 25;; P.cs *= 2) {
        P.x0 = (int)floorf(lo[0] / P.cs) * P.cs;
        P.z0 = (int)floorf(lo[1] / P.cs) * P.cs;
        P.nx = (int)ceilf((hi[0] - P.x0) / P.cs) + 1;
        P.nz = (int)ceilf((hi[1] - P.z0) / P.cs) + 1;
        if (P.n() * P.lv.size() <= kMaxCells || P.cs >= 800) break;
    }
    std::vector<std::vector<float>> hf(P.lv.size(), std::vector<float>(P.n(), NAN));   // the floor at each middle
    for (size_t l = 0; l < P.lv.size(); l++)
        for (const FloorRec& f : c.floors[(size_t)P.lv[l].lv + 1]) {
            if (!floor_ok(f)) continue;
            int i0, i1, k0, k1;
            if (!cells_in(P, f.x, (float)f.x + f.sx, f.z, (float)f.z + f.sz, i0, i1, k0, k1)) continue;
            for (int k = k0; k <= k1; k++)
                for (int i = i0; i <= i1; i++) {
                    float& h = hf[l][(size_t)k * P.nx + i];
                    if (!std::isnan(h)) continue;   // the first floor there
                    const float u = std::clamp((P.x0 + (i + 0.5f) * P.cs - f.x) / f.sx, 0.f, 1.f);
                    const float v = std::clamp((P.z0 + (k + 0.5f) * P.cs - f.z) / f.sz, 0.f, 1.f);
                    h = (1 - u) * (1 - v) * f.h[0] + u * (1 - v) * f.h[1] + (1 - u) * v * f.h[2] + u * v * f.h[3];
                }
        }
    for (size_t l = 0; l < P.lv.size(); l++) {
        Plan::Lv& V = P.lv[l];
        V.lo.assign(P.n(), NAN);
        V.hi.assign(P.n(), NAN);
        V.m.assign(P.n(), 0);
        for (size_t q = 0; q < P.n(); q++) {
            const float h = hf[l][q];
            if (std::isnan(h)) continue;
            float top = h - kHigh;   // Y down: up is less
            for (size_t o = 0; o < P.lv.size(); o++)
                if (o != l && !std::isnan(hf[o][q]) && hf[o][q] < h - 1.f) top = std::max(top, hf[o][q]);   // a floor above
            V.hi[q] = h - kLow;
            if (top < V.hi[q]) V.lo[q] = top;
        }
    }
    return true;
}

void mark(Plan& P, const std::vector<MTri>& tris, uint8_t bit) {
    float y0 = 1e30f, y1 = -1e30f;   // all the bands
    for (auto& V : P.lv)
        for (size_t q = 0; q < P.n(); q++)
            if (!std::isnan(V.lo[q])) { y0 = std::min(y0, V.lo[q]); y1 = std::max(y1, V.hi[q]); }
    if (y0 > y1) return;
    const float s = (float)P.cs;
    P3 A[12], B[12], C[12], D[12];
    for (const MTri& t : tris) {
        P3 T[3];
        float x0 = 1e30f, x1 = -1e30f, ty0 = 1e30f, ty1 = -1e30f;
        for (int k = 0; k < 3; k++) {
            T[k] = {(float)t.v[k].x, (float)t.v[k].y, (float)t.v[k].z};
            x0 = std::min(x0, T[k].x); x1 = std::max(x1, T[k].x);
            ty0 = std::min(ty0, T[k].y); ty1 = std::max(ty1, T[k].y);
        }
        if (ty1 < y0 || ty0 > y1) continue;
        const int i0 = std::max(0, (int)ceilf((x0 - P.x0) / s) - 1), i1 = std::min(P.nx - 1, (int)floorf((x1 - P.x0) / s));
        for (int i = i0; i <= i1; i++) {
            const float cx = (float)P.x0 + i * s;
            const int na = clip(T, 3, A, false, cx, true);
            const int nb = clip(A, na, B, false, cx + s, false);
            if (nb < 1) continue;
            float z0 = 1e30f, z1 = -1e30f;
            for (int k = 0; k < nb; k++) { z0 = std::min(z0, B[k].z); z1 = std::max(z1, B[k].z); }
            const int k0 = std::max(0, (int)ceilf((z0 - P.z0) / s) - 1), k1 = std::min(P.nz - 1, (int)floorf((z1 - P.z0) / s));
            for (int k = k0; k <= k1; k++) {
                const float cz = (float)P.z0 + k * s;
                const int nc = clip(B, nb, C, true, cz, true);
                const int nd = clip(C, nc, D, true, cz + s, false);
                if (nd < 1) continue;
                float qy0 = 1e30f, qy1 = -1e30f;
                for (int j = 0; j < nd; j++) { qy0 = std::min(qy0, D[j].y); qy1 = std::max(qy1, D[j].y); }
                const size_t q = (size_t)k * P.nx + i;
                for (auto& V : P.lv)
                    if (qy1 >= V.lo[q] && qy0 <= V.hi[q]) V.m[q] |= bit;   // NAN - false
            }
        }
    }
}

// the cells of src (bit) and of their 8 neighbours
std::vector<uint8_t> grown(const Plan& P, const std::vector<uint8_t>& src, uint8_t bit) {
    std::vector<uint8_t> row(P.n(), 0), out(P.n(), 0);
    for (int k = 0; k < P.nz; k++)
        for (int i = 0; i < P.nx; i++) {
            const size_t q = (size_t)k * P.nx + i;
            row[q] = (src[q] & bit) || (i > 0 && (src[q - 1] & bit)) || (i + 1 < P.nx && (src[q + 1] & bit));
        }
    for (int k = 0; k < P.nz; k++)
        for (int i = 0; i < P.nx; i++) {
            const size_t q = (size_t)k * P.nx + i;
            out[q] = row[q] || (k > 0 && row[q - P.nx]) || (k + 1 < P.nz && row[q + P.nx]);
        }
    return out;
}

bool wall_on(int row, const WallRec& w, int L) {   // on level L (row 0: its range of levels; hi 0 - every one from lo)
    if (row > 0) return L == row - 1;
    return w.lvl_lo <= L && (w.lvl_hi == 0 || L < w.lvl_hi);
}

struct Box {
    int a0 = 0, a1 = -1, b0 = 0, b1 = -1;   // cells of the thing's mask
    long long n = 0;                        // the thing's cells in it
    long long area() const { return (long long)(a1 - a0 + 1) * (b1 - b0 + 1); }
};

Box tight(const std::vector<uint8_t>& mk, int W, int a0, int a1, int b0, int b1) {   // the box of the thing's cells in it
    Box r;
    r.a0 = INT_MAX; r.b0 = INT_MAX; r.a1 = r.b1 = INT_MIN;
    for (int k = b0; k <= b1; k++)
        for (int i = a0; i <= a1; i++)
            if (mk[(size_t)k * W + i]) {
                r.a0 = std::min(r.a0, i); r.a1 = std::max(r.a1, i);
                r.b0 = std::min(r.b0, k); r.b1 = std::max(r.b1, k);
                r.n++;
            }
    if (!r.n) r = Box();
    return r;
}

// the cut of b in two (across x or z, between two cells) whose two boxes of the thing's cells are the least (false: none)
bool cut(const std::vector<uint8_t>& mk, int W, const Box& b, Box& l, Box& r) {
    long long best = LLONG_MAX;
    for (int ax = 0; ax < 2; ax++) {
        const int n0 = ax ? b.b0 : b.a0, n1 = ax ? b.b1 : b.a1;    // along
        const int m0 = ax ? b.a0 : b.b0, m1 = ax ? b.a1 : b.b1;    // across
        const int len = n1 - n0 + 1;
        if (len < 2) continue;
        std::vector<int> lo((size_t)len, INT_MAX), hi((size_t)len, INT_MIN);   // each line's cells across
        for (int s = 0; s < len; s++)
            for (int t = m0; t <= m1; t++) {
                const int i = ax ? t : n0 + s, k = ax ? n0 + s : t;
                if (mk[(size_t)k * W + i]) { lo[(size_t)s] = std::min(lo[(size_t)s], t); hi[(size_t)s] = std::max(hi[(size_t)s], t); }
            }
        // before line s: the lines n0..s-1, from s: s..n1
        std::vector<int> pf((size_t)len, -1), pl((size_t)len, -1), plo((size_t)len), phi((size_t)len);
        int f = -1, la = -1, mn = INT_MAX, mx = INT_MIN;
        for (int s = 0; s < len; s++) {
            if (lo[(size_t)s] != INT_MAX) { if (f < 0) f = s; la = s; mn = std::min(mn, lo[(size_t)s]); mx = std::max(mx, hi[(size_t)s]); }
            pf[(size_t)s] = f; pl[(size_t)s] = la; plo[(size_t)s] = mn; phi[(size_t)s] = mx;
        }
        f = -1; la = -1; mn = INT_MAX; mx = INT_MIN;
        std::vector<int> sf((size_t)len, -1), sl((size_t)len, -1), slo((size_t)len), shi((size_t)len);
        for (int s = len - 1; s >= 0; s--) {
            if (lo[(size_t)s] != INT_MAX) { if (la < 0) la = s; f = s; mn = std::min(mn, lo[(size_t)s]); mx = std::max(mx, hi[(size_t)s]); }
            sf[(size_t)s] = f; sl[(size_t)s] = la; slo[(size_t)s] = mn; shi[(size_t)s] = mx;
        }
        for (int s = 1; s < len; s++) {
            if (pf[(size_t)s - 1] < 0 || sf[(size_t)s] < 0) continue;
            const long long al = (long long)(pl[(size_t)s - 1] - pf[(size_t)s - 1] + 1) * (phi[(size_t)s - 1] - plo[(size_t)s - 1] + 1);
            const long long ar = (long long)(sl[(size_t)s] - sf[(size_t)s] + 1) * (shi[(size_t)s] - slo[(size_t)s] + 1);
            const long long bal = std::abs((len - s) - s);   // the same: the cut nearer the middle
            const long long key = (al + ar) * 4096 + std::min(bal, 4095LL);
            if (key >= best) continue;
            best = key;
            if (ax) {
                l = tight(mk, W, b.a0, b.a1, b.b0, n0 + s - 1);
                r = tight(mk, W, b.a0, b.a1, n0 + s, b.b1);
            } else {
                l = tight(mk, W, b.a0, n0 + s - 1, b.b0, b.b1);
                r = tight(mk, W, n0 + s, b.a1, b.b0, b.b1);
            }
        }
    }
    return best != LLONG_MAX && l.n && r.n;
}

}  // namespace

bool collroom_read(const fs::path& file, int parts, std::vector<MTri>& tris, std::vector<int>& parts_in, std::string& err) {
    tris.clear();
    parts_in.clear();
    RtModel m;
    if (!rt_read(file, m, err)) return false;
    if (m.skinned) { err = "the model has a skin: the parts of a room are meshes with no bones"; return false; }
    // the parts of each joint (no skin: each node) - the nodes group_NN at it and above it; one part - every mesh
    std::vector<std::vector<int>> in(m.joints.size());
    for (size_t j = 0; j < m.joints.size(); j++) {
        if (parts <= 1) { in[j].push_back(0); continue; }
        for (int k = (int)j, guard = 0; k >= 0 && k < (int)m.joints.size() && guard < 256; k = m.joints[(size_t)k].parent, guard++) {
            const int g = group_of(m.joints[(size_t)k].key);
            if (g >= 0 && g < parts && std::find(in[j].begin(), in[j].end(), g) == in[j].end()) in[j].push_back(g);
        }
    }
    const std::vector<int> one = {0};
    std::set<int> have;
    for (const RtPrim& p : m.prims) {
        const size_t nv = p.pos.size() / 3;
        for (size_t t = 0; t + 2 < p.idx.size(); t += 3) {
            const uint32_t v3[3] = {p.idx[t], p.idx[t + 1], p.idx[t + 2]};
            if (v3[0] >= nv || v3[1] >= nv || v3[2] >= nv) continue;
            const int j = v3[0] < p.inf.size() ? p.inf[v3[0]][0].j : -1;
            const std::vector<int>* gs = j >= 0 && j < (int)in.size() ? &in[(size_t)j] : parts <= 1 ? &one : nullptr;
            if (!gs || gs->empty()) continue;
            MTri u;
            for (int k = 0; k < 3; k++) {
                const float* q = &p.pos[(size_t)v3[k] * 3];
                u.v[k].x = mm16(q[0]);
                u.v[k].y = mm16(-q[1]);
                u.v[k].z = mm16(-q[2]);
            }
            for (int g : *gs) {
                u.group = (uint16_t)g;
                tris.push_back(u);
                have.insert(g);
            }
        }
    }
    parts_in.assign(have.begin(), have.end());
    if (tris.empty()) {
        err = parts > 1 ? strfmt("no mesh under a node group_00 ... group_%02d", parts - 1) : std::string("no triangles in the file");
        return false;
    }
    return true;
}

void collroom_plan(const Collision& c, const std::vector<MTri>& old_tris, const std::vector<MTri>& new_tris,
                   const std::vector<int>& script_walls, CrPlan& out) {
    out = CrPlan();
    Plan P;
    if (!c.ok || c.floors.size() < 17 || c.walls.size() < 17 || !plan_of(c, P)) return;
    out.cell = P.cs;
    for (auto& V : P.lv) out.levels.push_back(V.lv);
    mark(P, old_tris, 1);
    mark(P, new_tris, 2);
    const double cell_m2 = (double)P.cs * P.cs / 1e6;
    std::vector<std::vector<uint8_t>> near_new(P.lv.size());
    for (size_t l = 0; l < P.lv.size(); l++) {
        const Plan::Lv& V = P.lv[l];
        near_new[l] = grown(P, V.m, 2);
        for (size_t q = 0; q < P.n(); q++) {
            if (std::isnan(V.hi[q])) continue;
            out.cells_old += (V.m[q] & 1) != 0;
            out.cells_new += (V.m[q] & 2) != 0;
            if ((V.m[q] & 1) && !near_new[l][q]) out.gone_m2 += cell_m2;
        }
    }
    // the game's walls: the ones its model explains, and whose things are gone
    std::set<std::pair<int, int>> off;
    int gn = 0;   // the number of the wall in the section
    for (int row = 0; row < 17; row++)
        for (size_t wi = 0; wi < c.walls[(size_t)row].size(); wi++, gn++) {
            const WallRec& w = c.walls[(size_t)row][wi];
            if (w.type != 0 || (w.attr & 0x8000)) continue;
            int i0, i1, k0, k1;
            if (!cells_in(P, w.x, (float)w.x + w.sx, w.z, (float)w.z + w.sz, i0, i1, k0, k1)) continue;
            long long rc = 0, o = 0, kept = 0;
            for (size_t l = 0; l < P.lv.size(); l++) {
                if (!wall_on(row, w, P.lv[l].lv)) continue;
                const Plan::Lv& V = P.lv[l];
                for (int k = k0; k <= k1; k++)
                    for (int i = i0; i <= i1; i++) {
                        const size_t q = (size_t)k * P.nx + i;
                        if (std::isnan(V.hi[q])) continue;
                        rc++;
                        if (!(V.m[q] & 1)) continue;
                        o++;
                        kept += near_new[l][q] != 0;
                    }
            }
            if (o < std::max(8LL, rc / 5)) continue;   // not a thing of the game's model (a wall of the room's edge, no thing)
            const std::pair<int, int> id = {row, (int)wi};
            out.explained.push_back({row, (int)wi, (int)o, (int)rc});
            if (kept * 5 <= o) {
                if (std::find(script_walls.begin(), script_walls.end(), gn) != script_walls.end()) out.held.push_back(id);
                else { out.off.push_back(id); off.insert(id); }
            } else if ((o - kept) * 5 >= o) out.part.push_back(id);
        }
    // the new things: the new cells away from the old things and from the walls that stay on
    const bool one_level = P.lv.size() == 1 && P.lv[0].lv == 0;
    const long long min_cells = std::max(1LL, (long long)ceil(kMinM2 / cell_m2 - 1e-9));
    for (size_t l = 0; l < P.lv.size(); l++) {
        const Plan::Lv& V = P.lv[l];
        std::vector<uint8_t> stay = V.m;   // bit 4: under a wall that stays on
        for (int row = 0; row < 17; row++)
            for (size_t wi = 0; wi < c.walls[(size_t)row].size(); wi++) {
                const WallRec& w = c.walls[(size_t)row][wi];
                if ((w.attr & 0x8000) || off.count({row, (int)wi}) || !wall_on(row, w, V.lv)) continue;
                int i0, i1, k0, k1;
                if (!cells_in(P, w.x, (float)w.x + w.sx, w.z, (float)w.z + w.sz, i0, i1, k0, k1)) continue;
                for (int k = k0; k <= k1; k++)
                    for (int i = i0; i <= i1; i++) stay[(size_t)k * P.nx + i] |= 4;
            }
        const std::vector<uint8_t> near_old = grown(P, stay, 1 | 4);
        std::vector<uint8_t> fresh(P.n(), 0);
        for (size_t q = 0; q < P.n(); q++) fresh[q] = (V.m[q] & 2) && !near_old[q] && !std::isnan(V.hi[q]);
        std::vector<size_t> stack, cells;
        for (size_t s = 0; s < P.n(); s++) {
            if (fresh[s] != 1) continue;
            cells.clear();
            stack.assign(1, s);
            fresh[s] = 2;
            int a0 = INT_MAX, a1 = INT_MIN, b0 = INT_MAX, b1 = INT_MIN;
            while (!stack.empty()) {   // one thing: its cells together (by a side or a corner)
                const size_t q = stack.back();
                stack.pop_back();
                cells.push_back(q);
                const int i = (int)(q % (size_t)P.nx), k = (int)(q / (size_t)P.nx);
                a0 = std::min(a0, i); a1 = std::max(a1, i); b0 = std::min(b0, k); b1 = std::max(b1, k);
                for (int dk = -1; dk <= 1; dk++)
                    for (int di = -1; di <= 1; di++) {
                        const int ii = i + di, kk = k + dk;
                        if ((!di && !dk) || ii < 0 || kk < 0 || ii >= P.nx || kk >= P.nz) continue;
                        const size_t r = (size_t)kk * P.nx + ii;
                        if (fresh[r] == 1) { fresh[r] = 2; stack.push_back(r); }
                    }
            }
            if ((long long)cells.size() < min_cells) continue;   // a speck
            const int W = a1 - a0 + 1, H = b1 - b0 + 1;
            std::vector<uint8_t> mk((size_t)W * H, 0);
            for (size_t q : cells) mk[(q / (size_t)P.nx - (size_t)b0) * (size_t)W + (q % (size_t)P.nx - (size_t)a0)] = 1;
            std::vector<Box> bs = {tight(mk, W, 0, W - 1, 0, H - 1)};
            std::vector<uint8_t> whole(1, 0);   // a box that does not cut smaller
            while ((int)bs.size() < kMaxBoxes) {
                int pick = -1;
                long long most = 0;
                for (size_t b = 0; b < bs.size(); b++) {
                    const long long empty = bs[b].area() - bs[b].n;
                    if (whole[b] || (double)bs[b].n >= kFill * (double)bs[b].area() || empty < min_cells) continue;
                    if (empty > most) { most = empty; pick = (int)b; }
                }
                if (pick < 0) break;
                Box l, r;
                if (!cut(mk, W, bs[(size_t)pick], l, r)) { whole[(size_t)pick] = 1; continue; }
                bs[(size_t)pick] = l;
                whole[(size_t)pick] = 0;
                bs.push_back(r);
                whole.push_back(0);
            }
            out.things++;
            out.add_m2 += (double)cells.size() * cell_m2;
            for (const Box& b : bs) {
                WallRec w{};
                w.type = 0;
                w.x = (int16_t)std::clamp(P.x0 + (a0 + b.a0) * P.cs, -32768, 32767);
                w.z = (int16_t)std::clamp(P.z0 + (b0 + b.b0) * P.cs, -32768, 32767);
                w.sx = (uint16_t)std::clamp((b.a1 - b.a0 + 1) * P.cs, 1, 65535);
                w.sz = (uint16_t)std::clamp((b.b1 - b.b0 + 1) * P.cs, 1, 65535);
                w.lvl_lo = (uint8_t)V.lv;
                w.lvl_hi = (uint8_t)(one_level ? 0 : V.lv + 1);
                out.add.push_back(w);
                out.wall_m2 += (double)b.area() * cell_m2;
            }
        }
    }
}

}  // namespace dc
