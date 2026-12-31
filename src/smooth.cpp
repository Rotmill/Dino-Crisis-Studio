// smooth.cpp - the bake key "smooth" (smooth.h): the game's reference smooth_ref.py one for one - its integers exact, its floats
// added in its order, a sum() of floats as Python 3.12 adds them (from its start 0, then Neumaier's compensation), the square of a
// normal's length an exact integer rounded to the nearest double (Python's int -> float)
#include "smooth.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <set>
#include <tuple>
#include <unordered_map>

#include "packs.h"

namespace dc {

namespace {

const double kPi = 3.141592653589793;              // Py_MATH_PI
const double kRadToDeg = 180.0 / kPi;              // mathmodule.c radToDeg (math.degrees)
const double kDegToRad = kPi / 180.0;              // degToRad (math.radians)

// sum() of three floats (bltinmodule.c builtin_sum_impl, 3.12): the first added to the int 0, the others by Neumaier's sum, its
// compensation added at the end when it is not 0 and finite
double py_sum3(double a, double b, double c) {
    double f = 0.0 + a, comp = 0.0;
    const double xs[2] = {b, c};
    for (double x : xs) {
        const double t = f + x;
        if (std::fabs(f) >= std::fabs(x)) comp += (f - t) + x;
        else comp += (x - t) + f;
        f = t;
    }
    if (comp != 0.0 && std::isfinite(comp)) f += comp;
    return f;
}

double py_dot(const double* a, const double* b) { return py_sum3(a[0] * b[0], a[1] * b[1], a[2] * b[2]); }

struct U128 { uint64_t hi = 0, lo = 0; };

void add_sq(U128& s, int64_t x) {
    const uint64_t u = (uint64_t)(x < 0 ? -x : x);
    uint64_t h = 0;
    const uint64_t l = _umul128(u, u, &h);
    s.lo += l;
    s.hi += h + (s.lo < l ? 1u : 0u);
}

// an unsigned 128-bit integer to the nearest double, a tie to the even one (longobject.c _PyLong_Frexp)
double u128_double(const U128& v) {
    if (!v.hi && v.lo < (1ull << 53)) return (double)v.lo;
    unsigned long top = 0;
    int nb;
    if (v.hi) { _BitScanReverse64(&top, v.hi); nb = 64 + (int)top + 1; }
    else { _BitScanReverse64(&top, v.lo); nb = (int)top + 1; }
    const int sh = nb - 53;   // 1..75
    uint64_t m = sh >= 64 ? v.hi >> (sh - 64) : (v.lo >> sh) | (v.hi << (64 - sh));   // < 2^53
    const int rb = sh - 1;    // the first bit dropped
    const uint64_t r = rb >= 64 ? (v.hi >> (rb - 64)) & 1u : (v.lo >> rb) & 1u;
    bool sticky = false;      // any bit below it
    if (rb >= 64) sticky = v.lo != 0 || (rb > 64 && (v.hi & ((1ull << (rb - 64)) - 1)) != 0);
    else if (rb > 0) sticky = (v.lo & ((1ull << rb) - 1)) != 0;
    if (r && (sticky || (m & 1))) m++;
    return std::ldexp((double)m, sh);
}

struct Poly {
    uint32_t gp = 0;
    char t = 't';
    int i = 0, nv = 3;
    int v[4][3] = {};
    uint16_t tp = 0, cl = 0;      // tpage & 0x19F, clut
    uint32_t col[4] = {};         // & 0xFFFFFF
    bool lit = false, hasn = false;
    double n[3] = {0, 0, 0};
};

void cross(const int* a, const int* b, const int* c, int64_t* o) {
    const int64_t ux = (int64_t)b[0] - a[0], uy = (int64_t)b[1] - a[1], uz = (int64_t)b[2] - a[2];
    const int64_t wx = (int64_t)c[0] - a[0], wy = (int64_t)c[1] - a[1], wz = (int64_t)c[2] - a[2];
    o[0] = uy * wz - uz * wy;
    o[1] = uz * wx - ux * wz;
    o[2] = ux * wy - uy * wx;
}

void poly_normal(Poly& p) {
    int64_t c[3];
    cross(p.v[0], p.v[1], p.v[2], c);
    if (p.nv == 4) {
        int64_t m[3];
        cross(p.v[1], p.v[3], p.v[2], m);
        for (int q = 0; q < 3; q++) c[q] += m[q];
    }
    U128 s;
    for (int q = 0; q < 3; q++) add_sq(s, c[q]);
    const double L = std::sqrt(u128_double(s));
    p.hasn = L > 0;
    if (p.hasn)
        for (int q = 0; q < 3; q++) p.n[q] = (double)c[q] / L;
}

// the polygon's angle at corner k between its two neighbours on the contour (a quad's: 0-1-3-2)
double corner_angle(const Poly& p, int k) {
    static const int NB3[3][2] = {{2, 1}, {0, 2}, {1, 0}}, NB4[4][2] = {{2, 1}, {0, 3}, {3, 0}, {1, 2}};
    const int a = p.nv == 4 ? NB4[k][0] : NB3[k][0], b = p.nv == 4 ? NB4[k][1] : NB3[k][1];
    int64_t e1[3], e2[3];
    for (int q = 0; q < 3; q++) {
        e1[q] = (int64_t)p.v[a][q] - p.v[k][q];
        e2[q] = (int64_t)p.v[b][q] - p.v[k][q];
    }
    const double l1 = std::sqrt((double)(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]));
    const double l2 = std::sqrt((double)(e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2]));
    if (l1 <= 0 || l2 <= 0) return 0.0;
    const double c = (double)(e1[0] * e2[0] + e1[1] * e2[1] + e1[2] * e2[2]) / (l1 * l2);
    return std::acos(std::max(-1.0, std::min(1.0, c)));
}

int cdiff(uint32_t a, uint32_t b) {
    int m = 0;
    for (int s = 0; s < 24; s += 8) m = std::max(m, std::abs((int)((a >> s) & 255) - (int)((b >> s) & 255)));
    return m;
}

uint64_t point_key(const int* v) {
    return ((uint64_t)(uint16_t)v[0] << 32) | ((uint64_t)(uint16_t)v[1] << 16) | (uint64_t)(uint16_t)v[2];
}

std::vector<Poly> polys_of(const FileContent& c) {
    std::vector<Poly> out;
    const std::vector<BakeGroup> g = bake_groups(c);
    if (g.empty()) return out;
    const Bytes& d = c.blocks[(size_t)c.room_block].data;
    for (const BakeGroup& m : g)
        for (int kind = 0; kind < 2; kind++) {
            const bool q = kind == 1;
            const uint32_t off0 = q ? m.quad_off : m.tri_off, n = q ? m.nq : m.nt, size = q ? 52u : 40u, tpo = q ? 32u : 24u;
            const int nv = q ? 4 : 3;
            for (uint32_t i = 0; i < n; i++) {
                const size_t o = off0 + (size_t)i * size;
                if (o + size > d.size()) break;
                Poly p;
                p.gp = m.gp;
                p.t = q ? 'q' : 't';
                p.i = (int)i;
                p.nv = nv;
                for (int k = 0; k < nv; k++)
                    for (int e = 0; e < 3; e++) p.v[k][e] = s16(&d[o + (size_t)k * 8 + (size_t)e * 2]);
                p.tp = (uint16_t)(le16(&d[o + tpo]) & 0x19F);
                p.cl = le16(&d[o + tpo + 2]);
                for (int k = 0; k < nv; k++) {
                    p.col[k] = le32(&d[o + tpo + 4 + (size_t)k * 4]) & 0xFFFFFFu;
                    p.lit = p.lit || p.col[k] != 0x808080u;
                }
                poly_normal(p);
                out.push_back(p);
            }
        }
    return out;
}

// the object's round pieces (the reference's classify): good - the polygons of its faceted round pieces; shape - of its round
// pieces by the shape alone (14.12.2026, S139: the steps not asked)
void classify(const std::vector<Poly>& P, const std::vector<int>& ks, int& good, int& shape) {
    const int m = (int)ks.size();
    std::vector<int> par((size_t)m);
    for (int x = 0; x < m; x++) par[(size_t)x] = x;
    auto find = [&](int x) {
        while (par[(size_t)x] != x) {
            par[(size_t)x] = par[(size_t)par[(size_t)x]];
            x = par[(size_t)x];
        }
        return x;
    };
    std::unordered_map<uint64_t, int> first;
    for (int x = 0; x < m; x++) {
        const Poly& p = P[(size_t)ks[(size_t)x]];
        for (int j = 0; j < p.nv; j++) {
            const uint64_t vv = point_key(p.v[j]);
            auto it = first.find(vv);
            if (it != first.end()) {
                const int a = find(it->second), b = find(x);
                if (a != b) par[(size_t)a] = b;
            } else first.emplace(vv, x);
        }
    }
    std::map<int, std::vector<int>> comp;
    for (int x = 0; x < m; x++) comp[find(x)].push_back(ks[(size_t)x]);
    good = shape = 0;
    for (auto& kv : comp) {
        const std::vector<int>& mem = kv.second;
        std::vector<int> L;
        for (int k : mem)
            if (P[(size_t)k].lit) L.push_back(k);
        if (mem.size() < 12 || L.size() < 8) continue;
        std::unordered_map<uint64_t, std::vector<std::pair<int, uint32_t>>> at;
        for (int k : L) {
            const Poly& p = P[(size_t)k];
            for (int j = 0; j < p.nv; j++) at[point_key(p.v[j])].push_back({k, p.col[j]});
        }
        long long pairs[3] = {0, 0, 0}, steps[3] = {0, 0, 0};
        for (auto& a : at) {
            const auto& lst = a.second;
            for (size_t x = 0; x < lst.size(); x++)
                for (size_t y = x + 1; y < lst.size(); y++) {
                    const int k1 = lst[x].first, k2 = lst[y].first;
                    if (k1 == k2 || !P[(size_t)k1].hasn || !P[(size_t)k2].hasn) continue;
                    const double d = py_dot(P[(size_t)k1].n, P[(size_t)k2].n);
                    const double ang = std::acos(std::max(-1.0, std::min(1.0, d))) * kRadToDeg;
                    const int b = ang < 2 ? 0 : ang < 75 ? 1 : 2;
                    pairs[b]++;
                    if (cdiff(lst[x].second, lst[y].second) > 6) steps[b]++;
                }
        }
        const long long tot = pairs[0] + pairs[1] + pairs[2];
        if (!tot || (double)pairs[1] < 0.7 * (double)tot) continue;   // not round
        shape += (int)mem.size();
        if (steps[1] >= 10 && (double)steps[1] >= 0.2 * (double)pairs[1]) good += (int)mem.size();
    }
}

// rgb: false (S139) - the records keep the polygons' own colours ("rgb" = "org"), only their normals smoothed
void smooth_object(const std::vector<Poly>& P, const std::vector<int>& ks, bool rgb, std::vector<SmoothRec>& out, int& nchg) {
    static const double kCos135 = std::cos(135.0 * kDegToRad);
    std::unordered_map<uint64_t, std::vector<std::pair<int, int>>> at;   // point -> (polygon, corner), in the object's order
    for (int k : ks) {
        const Poly& p = P[(size_t)k];
        for (int j = 0; j < p.nv; j++) at[point_key(p.v[j])].push_back({k, j});
    }
    for (int k : ks) {
        const Poly& p = P[(size_t)k];
        SmoothRec r;
        r.k.gp = p.gp;
        r.k.tq = p.t;
        r.k.i = p.i;
        r.nv = p.nv;
        for (int j = 0; j < p.nv; j++) {
            const auto& here = at[point_key(p.v[j])];
            double sw = 0.0, s[3] = {0.0, 0.0, 0.0};
            for (const auto& kj : here) {
                const Poly& p2 = P[(size_t)kj.first];
                if (!p2.lit) continue;
                const double w = corner_angle(p2, kj.second) + 0.001;
                const uint32_t c = p2.col[kj.second];
                sw += w;
                s[0] += w * (double)(c & 255);
                s[1] += w * (double)((c >> 8) & 255);
                s[2] += w * (double)((c >> 16) & 255);
            }
            const uint32_t c0 = p.col[j];
            for (int q = 0; q < 3; q++) {
                const int own = (int)((c0 >> (8 * q)) & 255);
                r.rgb[j][q] = (uint8_t)(rgb && sw > 0 ? std::min(255, (int)(s[q] / sw + 0.5)) : own);
                r.org[j][q] = (uint8_t)own;
            }
            double sn[3] = {0.0, 0.0, 0.0};
            if (p.hasn)
                for (const auto& kj : here) {
                    const Poly& p2 = P[(size_t)kj.first];
                    if (!p2.hasn || py_dot(p.n, p2.n) < kCos135) continue;
                    const double w = corner_angle(p2, kj.second) + 0.001;
                    for (int q = 0; q < 3; q++) sn[q] += w * p2.n[q];
                }
            double L = std::sqrt(py_sum3(sn[0] * sn[0], sn[1] * sn[1], sn[2] * sn[2]));
            if (L <= 0) {
                for (int q = 0; q < 3; q++) sn[q] = p.hasn ? p.n[q] : 0.0;
                L = 1.0;
            }
            for (int q = 0; q < 3; q++) r.nrm[j][q] = (int16_t)(int)std::nearbyint(4096.0 * sn[q] / L);   // round(): a tie to the even
            const uint32_t now = (uint32_t)r.rgb[j][0] | (uint32_t)r.rgb[j][1] << 8 | (uint32_t)r.rgb[j][2] << 16;
            if (now != c0) nchg++;
        }
        out.push_back(r);
    }
}

bool frame_of(const MTri& t, float F[3][3]) {   // rows: the first edge, the face's side, its normal (of length 1)
    float p[3][3];
    for (int k = 0; k < 3; k++) { p[k][0] = t.v[k].x; p[k][1] = t.v[k].y; p[k][2] = t.v[k].z; }
    float e1[3], e2[3], w[3];
    for (int q = 0; q < 3; q++) { e1[q] = p[1][q] - p[0][q]; e2[q] = p[2][q] - p[0][q]; }
    w[0] = e1[1] * e2[2] - e1[2] * e2[1]; w[1] = e1[2] * e2[0] - e1[0] * e2[2]; w[2] = e1[0] * e2[1] - e1[1] * e2[0];
    const float l1 = std::sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]), lw = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    if (!(l1 > 1e-6f) || !(lw > 1e-6f)) return false;
    for (int q = 0; q < 3; q++) { F[0][q] = e1[q] / l1; F[2][q] = w[q] / lw; }
    F[1][0] = F[2][1] * F[0][2] - F[2][2] * F[0][1];
    F[1][1] = F[2][2] * F[0][0] - F[2][0] * F[0][2];
    F[1][2] = F[2][0] * F[0][1] - F[2][1] * F[0][0];
    return true;
}

}  // namespace

std::vector<SmoothRec> smooth_room(const FileContent& c, std::vector<SmoothObj>* objs) {
    std::vector<SmoothRec> out;
    if (objs) objs->clear();
    const std::vector<Poly> P = polys_of(c);
    std::map<std::tuple<uint32_t, uint16_t, uint16_t>, std::vector<int>> by;
    for (size_t k = 0; k < P.size(); k++) by[{P[k].gp, P[k].tp, P[k].cl}].push_back((int)k);
    for (auto& kv : by) {
        int good = 0, shape = 0;
        classify(P, kv.second, good, shape);
        const int m = (int)kv.second.size();
        const bool rgb = good * 2 >= m && good > 0;                // smoothed: its colours and normals (the rule of 09.12)
        if (!rgb && !(shape * 2 >= m && shape > 0)) continue;     // 14.12.2026 (S139): round by its shape - its normals only
        int nchg = 0;
        smooth_object(P, kv.second, rgb, out, nchg);
        if (objs) {
            SmoothObj o;
            o.gp = std::get<0>(kv.first);
            o.tpage = std::get<1>(kv.first);
            o.clut = std::get<2>(kv.first);
            o.n = m;
            o.good = good;
            o.nchg = nchg;
            o.shape = shape;
            o.rgb = rgb;
            objs->push_back(o);
        }
    }
    std::sort(out.begin(), out.end(), [](const SmoothRec& a, const SmoothRec& b) { return a.k < b.k; });
    return out;
}

// 13.12.2026 (S124): the game's layers (packs.cpp mods_layers: in a game mode the studio works in, the mode's) - it took the Mod
// packages' scan with every package's files counted
fs::path dat_game_reads(const fs::path& mods, const std::string& file_name) {
    std::error_code ec;
    fs::path won;
    for (const auto& l : mods_layers(mods))
        if (fs::is_regular_file(l.first / "rooms" / u8path(file_name), ec)) won = l.first / "rooms" / u8path(file_name);
    return won;
}

bool smooth_room_read(Disc& d, const DiscFile& f, const fs::path& mods, std::vector<SmoothRec>& out, std::vector<SmoothObj>* objs,
                      std::string* from, std::string* err) {
    out.clear();
    if (objs) objs->clear();
    const fs::path won = mods.empty() ? fs::path() : dat_game_reads(mods, f.name);
    FileContent c;
    bool ok = false;
    if (!won.empty()) {
        Bytes raw;
        ok = read_file(won, raw) && analyze_raw(d, f, std::move(raw), c);
        if (from) *from = path_u8(won);
    } else {
        ok = analyze(d, f, c);
        if (from) *from = "disc";
    }
    if (!ok || !c.is_room || bake_groups(c).empty()) {
        if (err) *err = f.stem + ": no room mesh" + (won.empty() ? std::string() : " in " + path_u8(won));
        return false;
    }
    out = smooth_room(c, objs);
    return true;
}

json smooth_json(const std::vector<SmoothRec>& r) {
    json a = json::array();
    for (const SmoothRec& s : r) {
        json rgb = json::array(), org = json::array(), nrm = json::array();
        for (int j = 0; j < s.nv; j++) {
            rgb.push_back(json::array({(int)s.rgb[j][0], (int)s.rgb[j][1], (int)s.rgb[j][2]}));
            org.push_back(json::array({(int)s.org[j][0], (int)s.org[j][1], (int)s.org[j][2]}));
            nrm.push_back(json::array({(int)s.nrm[j][0], (int)s.nrm[j][1], (int)s.nrm[j][2]}));
        }
        json e = json::object();
        e["gp"] = hex_up(s.k.gp, 6);
        e["t"] = std::string(1, s.k.tq);
        e["i"] = s.k.i;
        e["rgb"] = std::move(rgb);
        e["org"] = std::move(org);
        e["nrm"] = std::move(nrm);
        a.push_back(std::move(e));
    }
    return a;
}

static bool read_corners(const json& a, int nv, int lo, int hi, int out[4][3]) {
    if (!a.is_array() || (int)a.size() != nv) return false;
    for (int j = 0; j < nv; j++) {
        const json& c = a[(size_t)j];
        if (!c.is_array() || c.size() != 3) return false;
        for (int q = 0; q < 3; q++) {
            if (!c[(size_t)q].is_number_integer()) return false;
            const long long v = c[(size_t)q].get<long long>();
            if (v < lo || v > hi) return false;
            out[j][q] = (int)v;
        }
    }
    return true;
}

std::map<PolyKey, SmoothRec> smooth_read(const json& bake, int* bad) {
    std::map<PolyKey, SmoothRec> m;
    int nb = 0;
    if (bake.is_object() && bake.contains("smooth") && bake["smooth"].is_array())
        for (const json& e : bake["smooth"]) {
            SmoothRec s;
            int rgb[4][3], org[4][3], nrm[4][3];
            bool ok = false;
            std::string t;
            try {   // a key of another type: not read (value() throws)
                t = e.is_object() ? e.value("t", std::string()) : std::string();
                s.nv = t == "q" ? 4 : 3;
                ok = (t == "t" || t == "q") && hex_parse(e.value("gp", std::string()), s.k.gp) && e.contains("i") && e["i"].is_number_integer() &&
                     e["i"].get<long long>() >= 0 && read_corners(e.value("rgb", json()), s.nv, 0, 255, rgb) &&
                     read_corners(e.value("org", json()), s.nv, 0, 255, org) && read_corners(e.value("nrm", json()), s.nv, -32768, 32767, nrm);
            } catch (...) {
                ok = false;
            }
            if (!ok) {
                nb++;
                continue;
            }
            s.k.tq = t[0];
            s.k.i = (int)e["i"].get<long long>();
            for (int j = 0; j < s.nv; j++)
                for (int q = 0; q < 3; q++) {
                    s.rgb[j][q] = (uint8_t)rgb[j][q];
                    s.org[j][q] = (uint8_t)org[j][q];
                    s.nrm[j][q] = (int16_t)nrm[j][q];
                }
            m[s.k] = s;
        }
    if (bad) *bad = nb;
    return m;
}

bool smooth_put(json& bake, const std::vector<SmoothRec>& r) {
    if (!bake.is_object()) return false;
    if (r.empty()) {
        if (!bake.contains("smooth")) return false;
        bake.erase("smooth");
        return true;
    }
    json a = smooth_json(r);
    auto it = bake.find("smooth");
    if (it != bake.end() && *it == a) return false;
    bake["smooth"] = std::move(a);
    return true;
}

std::string smooth_line(const std::string& stem, const SmoothObj& o) {
    if (!o.rgb)   // 14.12.2026 (S139): its normals only
        return strfmt("%s group %06X tpage %04X clut %04X (%d,%d): %d polygons (%d in round pieces), normals only", stem.c_str(),
                      (unsigned)o.gp, (unsigned)o.tpage, (unsigned)o.clut, (o.clut & 0x3F) * 16, (o.clut >> 6) & 0x1FF, o.n, o.shape);
    return strfmt("%s group %06X tpage %04X clut %04X (%d,%d): %d polygons (%d in faceted round pieces), %d corners recoloured; %d in round pieces",
                  stem.c_str(), (unsigned)o.gp, (unsigned)o.tpage, (unsigned)o.clut, (o.clut & 0x3F) * 16, (o.clut >> 6) & 0x1FF, o.n, o.good,
                  o.nchg, o.shape);
}

int smooth_view(const std::map<PolyKey, SmoothRec>& sm, const std::vector<BakeGroup>& g, const std::vector<MTri>& base,
                std::vector<MTri>& tris, std::vector<SmoothTri>& nt, const std::vector<uint8_t>* use) {
    nt.assign(tris.size(), SmoothTri());
    if (sm.empty() || g.empty()) return 0;
    std::vector<const SmoothRec*> rec(tris.size(), nullptr);
    std::set<PolyKey> bad;   // a triangle of it with a colour not its "org": the game takes none of the polygon
    for (size_t i = 0; i < tris.size(); i++) {
        if (use && (i >= use->size() || !(*use)[i])) continue;
        PolyKey k;
        if (!poly_of(g, tris[i], k)) continue;
        auto it = sm.find(k);
        if (it == sm.end() || (k.tq == 'q') != (it->second.nv == 4)) continue;
        const SmoothRec& s = it->second;
        for (int j = 0; j < 3; j++) {
            const int c = smooth_corner(tris[i].part, j);
            const uint32_t o = (uint32_t)s.org[c][0] | (uint32_t)s.org[c][1] << 8 | (uint32_t)s.org[c][2] << 16;
            if ((tris[i].rgb[j] & 0xFFFFFFu) != o) bad.insert(k);
        }
        rec[i] = &s;
    }
    std::unordered_map<uint64_t, const MTri*> own;   // the room mesh's triangle by its group, record and part
    auto key = [](const MTri& t) { return ((uint64_t)t.group << 40) | ((uint64_t)t.rec << 2) | t.part; };
    for (const MTri& t : base) own.emplace(key(t), &t);
    int n = 0;
    for (size_t i = 0; i < tris.size(); i++) {
        const SmoothRec* s = rec[i];
        if (!s || bad.count(s->k)) continue;
        MTri& t = tris[i];
        for (int j = 0; j < 3; j++) {
            const int c = smooth_corner(t.part, j);
            t.rgb[j] = (uint32_t)s->rgb[c][0] | (uint32_t)s->rgb[c][1] << 8 | (uint32_t)s->rgb[c][2] << 16;
        }
        n++;
        if (t.code & 2) continue;   // see-through: the colours only (the game: one mark a triangle in its queue of them)
        float nn[3][3];
        bool ok = true;
        for (int j = 0; j < 3 && ok; j++) {
            const int c = smooth_corner(t.part, j);
            const float x = s->nrm[c][0], y = s->nrm[c][1], z = s->nrm[c][2], l = std::sqrt(x * x + y * y + z * z);
            ok = l > 0.5f;
            if (ok) { nn[j][0] = x / l; nn[j][1] = y / l; nn[j][2] = z / l; }
        }
        if (!ok) continue;   // a degenerate polygon's (no normal): the face's, as the game
        auto o = own.find(key(t));
        if (o != own.end()) {   // a piece at its place: its normals turned as the triangle is turned against its own
            const MTri& b = *o->second;
            bool same = true;
            for (int k = 1; k < 3 && same; k++)
                same = t.v[k].x - t.v[0].x == b.v[k].x - b.v[0].x && t.v[k].y - t.v[0].y == b.v[k].y - b.v[0].y &&
                       t.v[k].z - t.v[0].z == b.v[k].z - b.v[0].z;
            float A[3][3], B[3][3];
            if (!same && frame_of(b, A) && frame_of(t, B))
                for (int j = 0; j < 3; j++) {
                    float a[3], r[3] = {0, 0, 0};
                    for (int e = 0; e < 3; e++) a[e] = A[e][0] * nn[j][0] + A[e][1] * nn[j][1] + A[e][2] * nn[j][2];
                    for (int e = 0; e < 3; e++)
                        for (int q = 0; q < 3; q++) r[q] += a[e] * B[e][q];
                    memcpy(nn[j], r, sizeof r);
                }
        }
        nt[i].on = true;
        memcpy(nt[i].n, nn, sizeof nn);
    }
    return n;
}

}  // namespace dc
