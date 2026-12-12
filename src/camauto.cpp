// 21.11.2026 (S86): the camera collision made from the room's own faces (camauto.h). Each function is the prototype's of the same
// name (WORK_2026-11-21_CAMCOLL\v5\proto6.py, proto5.py, geo.py), the same numbers, the same order of things
#include "camauto.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace dc {
namespace {

// ---------------------------------------------------------------- the prototype's numbers
constexpr double S = 50.0;              // the voxel (mm)
constexpr double REACH = 3000.0;        // the camera is at most this far from the walkable floors (horizontally)
constexpr double HMAX = 3000.0;         // and this high over them
constexpr double SKY_WALL = 4000.0;     // the outline's walls this high over the floor when there is no ceiling
constexpr double GAP = 100.0;           // parts this close make one thing
constexpr double MIN_VOL = 40.0e6;      // a smaller thing gets no shape (40 litres)
constexpr double LOW_DROP_H = 500.0, LOW_DROP_V = 200.0e6;   // a thing on the floor lower and smaller than this - no shape
constexpr double HANG_DROP = 150.0e6;   // a hanging thing smaller than this - no shape
constexpr double JOIN_REL = 0.01;       // two shapes become one when the one eats at most this share of its volume more (or JOIN)
constexpr int EDGE_IN = 3;              // voxels: what is within this of the outline is the wall itself
constexpr double GAPV = 500.0;          // parts of a column's stack from the floor up closer than this are one stack
constexpr double DH = 250.0;            // neighbouring columns whose stacks' tops differ less than this are one thing
constexpr double MIN_AREA = 0.08e6;     // mm^2: a smaller thing from above joins its neighbour
constexpr int CLOSE_R = 6;              // voxels: the outline closes gaps up to twice this
constexpr int OPEN_R = 3;               // and drops spurs thinner than twice this
constexpr double DP_TOL = 1.6;          // voxels: the outline keeps steps bigger than this
constexpr double SNAP = 150.0;          // an outline edge moves onto the room's wall within this
constexpr double REACH_GAP = 300.0;     // a shape's face this close to the outline - to it
constexpr double ON_FLOOR = 300.0;      // a thing this close to the floor stands on it
constexpr double UNDER = 1200.0;        // in a thing's column, free space under it this tall is its own (under a desk)
constexpr double OVER = 800.0;          // and over it up to the zone's top this tall (over a hanging lamp)
constexpr double CUT_MIN = 0.01, CUT_MIN_ABS = 40.0e6;   // a cut takes off at least this much empty space (share, mm^3)
constexpr int MAX_CUTS = 4;
constexpr double SPLIT_EAT = 0.25, SPLIT_EAT_ABS = 40.0e6, SPLIT_GAIN = 0.55;
constexpr int MAX_DEPTH = 4;
constexpr double JOIN = 150.0e6;
constexpr int CAM_R = 3;                // voxels: the camera's radius - free space nearer than this to anything is not the camera's
constexpr double LOW_H = 1000.0;        // free space this low over the floor counts LOW_W (the camera is there only looking up)
constexpr float LOW_W = 0.25f;
constexpr float OVER_THINGS = 0.2f;     // free space over the things and in narrow gaps counts this much
constexpr double HIGH_H = 2200.0;       // free space this high over the walkable floor counts HIGH_W
constexpr float HIGH_W = 0.5f;
constexpr int WALK_R = 4;               // voxels: the walkable floor - free columns in passages at least twice this wide
constexpr double SPLIT_EAT_BIG = 300.0e6, SPLIT_ABS_GAIN = 500.0e6;
constexpr double YAW_PEN = 2.0e6;       // a shape turned off the room's square costs this much (mm^3 of free space)
constexpr double STORY_H = 2200.0;      // a walkable level this high over a story's floor or more starts the next story
constexpr double RAISE_MIN = 500.0;     // a walkable floor this high over its story's floor stands on it as a thing
constexpr double CEIL_FULL = 0.75;      // ceiling levels together over this share of the story's floor: it has a ceiling
constexpr int OPEN_OUT = 4;             // voxels: an edge has no wall where, this far outside it, another story's free space goes on
constexpr float VOID_W = 0.1f;          // a voxel outside the story's floor columns that is no story's free space costs this much
constexpr double kPi = 3.14159265358979323846;
constexpr double S3 = S * S * S;

// ---------------------------------------------------------------- small things
struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator-(const V3& a) { return {-a.x, -a.y, -a.z}; }
inline V3 operator*(const V3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline V3 operator/(const V3& a, double s) { return {a.x / s, a.y / s, a.z / s}; }
inline double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double norm(const V3& a) { return std::sqrt(dot(a, a)); }
inline double l1(const V3& a) { return std::fabs(a.x) + std::fabs(a.y) + std::fabs(a.z); }
struct V2 {
    double x = 0, z = 0;
};
inline V2 operator+(const V2& a, const V2& b) { return {a.x + b.x, a.z + b.z}; }
inline V2 operator-(const V2& a, const V2& b) { return {a.x - b.x, a.z - b.z}; }
inline V2 operator*(const V2& a, double s) { return {a.x * s, a.z * s}; }
inline double dot2(const V2& a, const V2& b) { return a.x * b.x + a.z * b.z; }
inline double len2(const V2& a) { return std::hypot(a.x, a.z); }
inline double rad(double d) { return d * (kPi / 180.0); }
inline double pymod(double a, double m) {   // Python's a % m (m > 0): in [0, m)
    double r = std::fmod(a, m);
    if (r < 0) r += m;
    return r;
}
inline double pyround(double v) { return std::nearbyint(v); }   // numpy's round: half to even

std::string fmt(const char* f, ...) {
    char b[4096];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}

using B = std::vector<uint8_t>;
using Vox = std::array<int, 3>;

struct Grid {
    double lo[3] = {};
    int n[3] = {};
    size_t size() const { return (size_t)n[0] * n[1] * n[2]; }
    size_t cols() const { return (size_t)n[0] * n[2]; }
    size_t lin(int i, int j, int k) const { return ((size_t)i * n[1] + j) * n[2] + k; }
    size_t lin(const Vox& v) const { return lin(v[0], v[1], v[2]); }
    size_t col(int i, int k) const { return (size_t)i * n[2] + k; }
    int vox(int a, double p) const {
        const double q = std::floor((p - lo[a]) / S);
        return q < -1e9 ? -1000000000 : q > 1e9 ? 1000000000 : (int)q;
    }
    double cen(int a, int q) const { return lo[a] + (q + 0.5) * S; }
    V3 cen(const Vox& v) const { return {cen(0, v[0]), cen(1, v[1]), cen(2, v[2])}; }
};

// ---------------------------------------------------------------- masks: 2D (the columns), 3D (the voxels)
B erode_sq(const B& M, int n0, int n1, int r) {   // a square (2r + 1), outside - empty
    B R(M.size(), 0), E(M.size(), 0);
    for (int i = 0; i < n0; i++)
        for (int k = r; k + r < n1; k++) {
            bool ok = true;
            for (int q = k - r; ok && q <= k + r; q++) ok = M[(size_t)i * n1 + q] != 0;
            R[(size_t)i * n1 + k] = ok;
        }
    for (int i = r; i + r < n0; i++)
        for (int k = 0; k < n1; k++) {
            bool ok = true;
            for (int q = i - r; ok && q <= i + r; q++) ok = R[(size_t)q * n1 + k] != 0;
            E[(size_t)i * n1 + k] = ok;
        }
    return E;
}
B dilate_sq(const B& M, int n0, int n1, int r) {
    B R(M.size(), 0), D(M.size(), 0);
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) {
            bool on = false;
            for (int q = std::max(0, k - r); !on && q <= std::min(n1 - 1, k + r); q++) on = M[(size_t)i * n1 + q] != 0;
            R[(size_t)i * n1 + k] = on;
        }
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) {
            bool on = false;
            for (int q = std::max(0, i - r); !on && q <= std::min(n0 - 1, i + r); q++) on = R[(size_t)q * n1 + k] != 0;
            D[(size_t)i * n1 + k] = on;
        }
    return D;
}
B close2d(const B& M, int n0, int n1, int r) {   // padded, as the prototype's: what is outside stays empty
    const int p = r + 1, m0 = n0 + 2 * p, m1 = n1 + 2 * p;
    B P((size_t)m0 * m1, 0);
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) P[(size_t)(i + p) * m1 + k + p] = M[(size_t)i * n1 + k];
    const B E = erode_sq(dilate_sq(P, m0, m1, r), m0, m1, r);
    B out(M.size(), 0);
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) out[(size_t)i * n1 + k] = E[(size_t)(i + p) * m1 + k + p];
    return out;
}
B open2d(const B& M, int n0, int n1, int r) { return dilate_sq(erode_sq(M, n0, n1, r), n0, n1, r); }
B fill_holes(const B& M, int n0, int n1) {   // the empty cells the border does not reach (4-connected) - filled
    B seen(M.size(), 0);
    std::vector<size_t> st;
    auto push = [&](int i, int k) {
        const size_t c = (size_t)i * n1 + k;
        if (!M[c] && !seen[c]) {
            seen[c] = 1;
            st.push_back(c);
        }
    };
    for (int i = 0; i < n0; i++) {
        push(i, 0);
        push(i, n1 - 1);
    }
    for (int k = 0; k < n1; k++) {
        push(0, k);
        push(n0 - 1, k);
    }
    while (!st.empty()) {
        const size_t c = st.back();
        st.pop_back();
        const int i = (int)(c / n1), k = (int)(c % n1);
        if (i > 0) push(i - 1, k);
        if (i + 1 < n0) push(i + 1, k);
        if (k > 0) push(i, k - 1);
        if (k + 1 < n1) push(i, k + 1);
    }
    B out(M.size(), 0);
    for (size_t c = 0; c < M.size(); c++) out[c] = !seen[c];
    return out;
}
B dilate_cross2(const B& M, int n0, int n1) {
    B D(M.size(), 0);
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) {
            const size_t c = (size_t)i * n1 + k;
            D[c] = M[c] || (i > 0 && M[c - n1]) || (i + 1 < n0 && M[c + n1]) || (k > 0 && M[c - 1]) || (k + 1 < n1 && M[c + 1]);
        }
    return D;
}
// connected parts (4-connected), numbered in the order their first cells come row by row (as scipy's label)
int label2(const B& M, int n0, int n1, std::vector<int>& lab) {
    lab.assign(M.size(), 0);
    int nl = 0;
    std::vector<size_t> st;
    for (size_t c0 = 0; c0 < M.size(); c0++) {
        if (!M[c0] || lab[c0]) continue;
        lab[c0] = ++nl;
        st.assign(1, c0);
        while (!st.empty()) {
            const size_t c = st.back();
            st.pop_back();
            const int i = (int)(c / n1), k = (int)(c % n1);
            const size_t nb[4] = {i > 0 ? c - n1 : SIZE_MAX, i + 1 < n0 ? c + n1 : SIZE_MAX, k > 0 ? c - 1 : SIZE_MAX, k + 1 < n1 ? c + 1 : SIZE_MAX};
            for (size_t q : nb)
                if (q != SIZE_MAX && M[q] && !lab[q]) {
                    lab[q] = nl;
                    st.push_back(q);
                }
        }
    }
    return nl;
}
// 3D, a box d0 x d1 x d2: 6- or 26-connected parts, numbered as scipy's label
int label3(const B& M, int d0, int d1, int d2, bool c26, std::vector<int>& lab) {
    lab.assign(M.size(), 0);
    int nl = 0;
    std::vector<size_t> st;
    const size_t s0 = (size_t)d1 * d2, s1 = (size_t)d2;
    for (size_t c0 = 0; c0 < M.size(); c0++) {
        if (!M[c0] || lab[c0]) continue;
        lab[c0] = ++nl;
        st.assign(1, c0);
        while (!st.empty()) {
            const size_t c = st.back();
            st.pop_back();
            const int i = (int)(c / s0), j = (int)((c / s1) % d1), k = (int)(c % s1);
            for (int a = -1; a <= 1; a++)
                for (int b = -1; b <= 1; b++)
                    for (int e = -1; e <= 1; e++) {
                        const int m = std::abs(a) + std::abs(b) + std::abs(e);
                        if (m == 0 || (!c26 && m > 1)) continue;
                        const int i2 = i + a, j2 = j + b, k2 = k + e;
                        if (i2 < 0 || i2 >= d0 || j2 < 0 || j2 >= d1 || k2 < 0 || k2 >= d2) continue;
                        const size_t q = (size_t)i2 * s0 + (size_t)j2 * s1 + k2;
                        if (M[q] && !lab[q]) {
                            lab[q] = nl;
                            st.push_back(q);
                        }
                    }
        }
    }
    return nl;
}
B erode_cross3(const B& M, int d0, int d1, int d2, int iters) {   // outside - empty
    B a = M, b(M.size(), 0);
    const size_t s0 = (size_t)d1 * d2, s1 = (size_t)d2;
    for (int it = 0; it < iters; it++) {
        std::fill(b.begin(), b.end(), 0);
        for (int i = 1; i + 1 < d0; i++)
            for (int j = 1; j + 1 < d1; j++)
                for (int k = 1; k + 1 < d2; k++) {
                    const size_t c = (size_t)i * s0 + (size_t)j * s1 + k;
                    b[c] = a[c] && a[c - s0] && a[c + s0] && a[c - s1] && a[c + s1] && a[c - 1] && a[c + 1];
                }
        std::swap(a, b);
    }
    return a;
}
B dilate_cross3(const B& M, int d0, int d1, int d2) {
    B b(M.size(), 0);
    const size_t s0 = (size_t)d1 * d2, s1 = (size_t)d2;
    for (int i = 0; i < d0; i++)
        for (int j = 0; j < d1; j++)
            for (int k = 0; k < d2; k++) {
                const size_t c = (size_t)i * s0 + (size_t)j * s1 + k;
                b[c] = M[c] || (i > 0 && M[c - s0]) || (i + 1 < d0 && M[c + s0]) || (j > 0 && M[c - s1]) || (j + 1 < d1 && M[c + s1]) ||
                       (k > 0 && M[c - 1]) || (k + 1 < d2 && M[c + 1]);
            }
    return b;
}
// each cell's nearest cell with has (Euclidean, the lower envelope of parabolas along each axis); one with has - itself
std::vector<size_t> nearest_has(const B& has, int n0, int n1) {
    const double INF = 1e30;
    std::vector<double> f((size_t)n0 * n1, INF);
    std::vector<int> kn((size_t)n0 * n1, -1);
    for (int i = 0; i < n0; i++) {
        int last = -1;
        for (int k = 0; k < n1; k++) {
            if (has[(size_t)i * n1 + k]) last = k;
            if (last >= 0) {
                f[(size_t)i * n1 + k] = (double)(k - last) * (k - last);
                kn[(size_t)i * n1 + k] = last;
            }
        }
        last = -1;
        for (int k = n1 - 1; k >= 0; k--) {
            if (has[(size_t)i * n1 + k]) last = k;
            if (last >= 0 && (double)(last - k) * (last - k) < f[(size_t)i * n1 + k]) {
                f[(size_t)i * n1 + k] = (double)(last - k) * (last - k);
                kn[(size_t)i * n1 + k] = last;
            }
        }
    }
    std::vector<size_t> out((size_t)n0 * n1, 0);
    std::vector<int> v(n0 + 1);
    std::vector<double> z(n0 + 2);
    for (int k = 0; k < n1; k++) {
        int m = -1;
        for (int q = 0; q < n0; q++) {
            const double fq = f[(size_t)q * n1 + k];
            if (fq >= INF) continue;
            if (m < 0) {
                m = 0;
                v[0] = q;
                z[0] = -INF;
                z[1] = INF;
                continue;
            }
            auto cut = [&](int p) { return ((fq + (double)q * q) - (f[(size_t)p * n1 + k] + (double)p * p)) / (2.0 * (q - p)); };
            double s = cut(v[m]);
            while (s <= z[m]) {
                m--;
                s = cut(v[m]);
            }
            m++;
            v[m] = q;
            z[m] = s;
            z[m + 1] = INF;
        }
        if (m < 0) continue;
        int t = 0;
        for (int i = 0; i < n0; i++) {
            while (z[t + 1] < i) t++;
            const int q = v[t];
            out[(size_t)i * n1 + k] = (size_t)q * n1 + kn[(size_t)q * n1 + k];
        }
    }
    return out;
}

// ---------------------------------------------------------------- the room's planes (for snapping)
struct Planes {
    std::vector<V3> n;
    std::vector<double> d, a;   // the planes of 2 m^2 / 100 at least (smaller ones no snap takes), in their keys' order
    void build(const std::vector<V3>& T) {
        std::map<std::array<long long, 4>, std::array<double, 5>> acc;
        const size_t nt = T.size() / 3;
        for (size_t t = 0; t < nt; t++) {
            const V3 c = cross(T[3 * t + 1] - T[3 * t], T[3 * t + 2] - T[3 * t]);
            const double A = norm(c) / 2;
            if (!(A > 1e-6)) continue;
            const V3 N = c / (2 * A);
            const V3 C = (T[3 * t] + T[3 * t + 1] + T[3 * t + 2]) / 3.0;
            const double D = dot(N, C);
            const std::array<long long, 4> key = {(long long)pyround(N.x * 60), (long long)pyround(N.y * 60), (long long)pyround(N.z * 60),
                                                  (long long)pyround(D / 5.0)};
            std::array<double, 5>& e = acc[key];
            e[0] += A;
            e[1] += N.x * A;
            e[2] += N.y * A;
            e[3] += N.z * A;
            e[4] += D * A;
        }
        for (const auto& kv : acc) {
            const std::array<double, 5>& e = kv.second;
            if (e[0] < 2.0e4) continue;
            const V3 s = {e[1], e[2], e[3]};
            n.push_back(s / std::max(norm(s), 1e-12));
            d.push_back(e[4] / std::max(e[0], 1e-12));
            a.push_back(e[0]);
        }
    }
    // the room's biggest plane with its normal within 2 degrees of nn (either way round) and its offset in [dd + lo, dd + hi]
    bool snap(const V3& nn, double dd, double lo, double hi, double& out) const {
        static const double cosmin = std::cos(rad(2.0));
        bool have = false;
        double ba = 0;
        for (int sgn = 1; sgn >= -1; sgn -= 2) {
            int bi = -1;
            for (size_t q = 0; q < n.size(); q++) {
                if (!(dot(n[q], nn) * sgn > cosmin)) continue;
                const double e = d[q] * sgn;
                if (!(e >= dd + lo - 0.5 && e <= dd + hi + 0.5)) continue;
                if (bi < 0 || a[q] > a[(size_t)bi]) bi = (int)q;
            }
            if (bi < 0) continue;
            if (a[(size_t)bi] > ba) {
                ba = a[(size_t)bi];
                out = d[(size_t)bi] * sgn;
                have = true;
            }
        }
        return have;
    }
};

// ---------------------------------------------------------------- a convex shape: planes n.x <= d
struct Plane {
    V3 n;
    double d = 0;
};
struct Face {
    std::vector<V3> p;
    int plane = -1;
};
std::vector<V3> clip_poly(const std::vector<V3>& poly, const V3& n, double d) {
    std::vector<V3> out;
    const size_t m = poly.size();
    for (size_t i = 0; i < m; i++) {
        const V3& a = poly[i];
        const V3& b = poly[(i + 1) % m];
        const double da = dot(n, a) - d, db = dot(n, b) - d;
        if (da <= 1e-7) out.push_back(a);
        if ((da < -1e-7 && db > 1e-7) || (da > 1e-7 && db < -1e-7)) out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}
std::vector<Face> poly_from_planes(const std::vector<Plane>& pl) {
    std::vector<Face> faces;
    for (size_t i = 0; i < pl.size(); i++) {
        const V3 n = pl[i].n;
        const V3 p0 = n * pl[i].d;
        V3 u = cross(n, std::fabs(n.y) < 0.9 ? V3{0, 1, 0} : V3{1, 0, 0});
        u = u / norm(u);
        const V3 v = cross(n, u);
        const double R = 1e6;
        std::vector<V3> poly = {p0 + (u + v) * R, p0 + (-u + v) * R, p0 + (-u - v) * R, p0 + (u - v) * R};
        if (dot(cross(poly[1] - poly[0], poly[2] - poly[0]), n) < 0) std::reverse(poly.begin(), poly.end());
        for (size_t j = 0; j < pl.size() && poly.size() >= 3; j++)
            if (j != i) poly = clip_poly(poly, pl[j].n, pl[j].d);
        if (poly.size() < 3) continue;
        std::vector<V3> q;
        for (const V3& p : poly)
            if (q.empty() || norm(p - q.back()) > 0.5) q.push_back(p);
        if (q.size() > 1 && norm(q.front() - q.back()) <= 0.5) q.pop_back();
        if (q.size() >= 3) faces.push_back({q, (int)i});
    }
    return faces;
}
inline bool inside(const V3& c, const std::vector<Plane>& pl) {
    for (const Plane& p : pl)
        if (!(dot(c, p.n) <= p.d + 1e-6)) return false;
    return true;
}
double support(const std::vector<V3>& pts, const V3& n) {   // the support of the voxel cubes centred at pts along n
    double m = -1e300;
    for (const V3& p : pts) m = std::max(m, dot(p, n));
    return m + 0.5 * S * l1(n);
}

// ---------------------------------------------------------------- the room
struct Shape {
    std::vector<Plane> planes;
    double eaten = 0, score = 0, yaw = 0, eaten_final = 0;
    long long vol = 0;
    int cuts = 0, id = 0;
    bool on_floor = false, hanging = false;
    std::vector<Vox> vox;
};
using Normals = std::vector<std::pair<V3, double>>;

struct Room {
    Grid g;
    std::vector<V3> T;                          // 3 corners a triangle, in the room's frame (turned by -yaw)
    std::vector<V3> N, C;                       // each triangle's normal and centre
    std::vector<double> A;                      // and area
    B hz;                                       // lies flat
    B surf;                                     // the voxels the faces go through
    std::vector<std::pair<int64_t, int>> TV;    // (voxel, triangle), by voxel
    Planes pl;
    B D2, blocked;                              // columns: within the room's box from above; where the DAT's walls stand
    std::vector<double> bx, bz;                 // each column's centre in the room's own frame
    double dom[4] = {};
    bool clipped[4] = {};
    std::vector<CaFloor> floors;
    B Fall;                                     // every story's free space
    double y_sky = 0;
    std::string L;
    std::chrono::steady_clock::time_point t0;
    void say(const std::string& s) {
        L += s;
        L += '\n';
    }
    double secs() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
};

// the voxels of these triangles (each sampled finer than a voxel); pairs: (voxel, triangle), each voxel once a triangle
void voxelize(const Grid& g, const std::vector<V3>& T, const std::vector<int>& ids, std::vector<size_t>* lins,
              std::vector<std::pair<int64_t, int>>* pairs) {
    std::vector<size_t> loc;
    for (int ti : ids) {
        const V3 a = T[3 * (size_t)ti], b = T[3 * (size_t)ti + 1], c = T[3 * (size_t)ti + 2];
        const double e = std::max({norm(b - a), norm(c - a), norm(c - b)});
        const int n = std::max(2, (int)std::ceil(e / (S * 0.45)) + 1);
        const V3 ba = b - a, ca = c - a;
        loc.clear();
        for (int i = 0; i < n; i++)
            for (int j = 0; i + j <= n - 1; j++) {
                const V3 p = (a + ba * ((double)i / (n - 1))) + ca * ((double)j / (n - 1));
                const int q0 = g.vox(0, p.x), q1 = g.vox(1, p.y), q2 = g.vox(2, p.z);
                if (q0 < 0 || q0 >= g.n[0] || q1 < 0 || q1 >= g.n[1] || q2 < 0 || q2 >= g.n[2]) continue;
                loc.push_back(g.lin(q0, q1, q2));
            }
        if (loc.empty()) continue;
        if (lins) lins->insert(lins->end(), loc.begin(), loc.end());
        if (pairs) {
            std::sort(loc.begin(), loc.end());
            loc.erase(std::unique(loc.begin(), loc.end()), loc.end());
            for (size_t l : loc) pairs->push_back({(int64_t)l, ti});
        }
    }
}

double room_yaw(const std::vector<V3>& T0) {
    double h[90] = {};
    std::vector<double> ang, w;
    const size_t nt = T0.size() / 3;
    for (size_t t = 0; t < nt; t++) {
        const V3 c = cross(T0[3 * t + 1] - T0[3 * t], T0[3 * t + 2] - T0[3 * t]);
        const double A = norm(c) / 2;
        const V3 n = c / std::max(2 * A, 1e-9);
        if (!(std::fabs(n.y) < 0.3) || !(A > 0)) continue;
        const double a = pymod(std::atan2(n.z, n.x) * (180.0 / kPi), 90.0);
        h[(int)a % 90] += A;
        ang.push_back(a);
        w.push_back(A);
    }
    int pk = 0;
    double best = -1;
    for (int i = 0; i < 90; i++) {
        const double s = h[i] + h[(i + 89) % 90] + h[(i + 1) % 90];
        if (s > best) {
            best = s;
            pk = i;
        }
    }
    double sw = 0, sd = 0;
    for (size_t q = 0; q < ang.size(); q++) {
        const double d = pymod(ang[q] - pk + 45, 90.0) - 45;
        if (std::fabs(d) <= 2) {
            sw += w[q];
            sd += d * w[q];
        }
    }
    double yd = pk + (sw > 0 ? sd / sw : 0.0);
    if (yd > 45) yd -= 90;
    if (std::fabs(yd) < 0.5) yd = 0.0;
    return rad(yd);
}

// ---------------------------------------------------------------- a convex shape fitted to a thing's voxels
struct Fitter {
    Room* R = nullptr;
    const std::vector<float>* F = nullptr;   // the weighted free space
    const B* Fr1 = nullptr;                  // the raw free space: Fr1 | Fr2 (for the cuts: a shape that follows its thing)
    const B* Fr2 = nullptr;
    const std::vector<int>* jf2 = nullptr;
    const std::vector<int>* jz = nullptr;    // each column's zone top (lower under an upper story's floor)
    int j_lo = 0;
    std::vector<int> clo, chi;
    std::vector<uint32_t> stamp;
    uint32_t stamp_n = 0;
    std::vector<size_t> touched;

    void init(Room& room) {
        R = &room;
        clo.assign(room.g.cols(), 1);
        chi.assign(room.g.cols(), 0);
        stamp.assign(room.g.cols(), 0);
    }
    bool covered(const Vox& v) const {
        const size_t c = R->g.col(v[0], v[2]);
        return v[1] >= clo[c] && v[1] <= chi[c];
    }
    std::pair<bool, bool> kind(const std::vector<Vox>& vox) const {
        int hmin = INT_MAX;
        bool hang = false;
        for (const Vox& v : vox) {
            const size_t c = R->g.col(v[0], v[2]);
            hmin = std::min(hmin, (*jf2)[c] - v[1]);
            if (v[1] <= (jz ? (*jz)[c] : j_lo) + 1) hang = true;
        }
        return {(double)hmin * S <= ON_FLOOR + S, hang};
    }
    // the free space that is the thing's own: in each of its columns between its voxels, down to the floor if it stands on it,
    // up to the zone's top if it hangs
    std::pair<bool, bool> set_cover(const std::vector<Vox>& vox) {
        for (size_t c : touched) {
            clo[c] = 1;
            chi[c] = 0;
        }
        touched.clear();
        ++stamp_n;
        for (const Vox& v : vox) {
            const size_t c = R->g.col(v[0], v[2]);
            if (stamp[c] != stamp_n) {
                stamp[c] = stamp_n;
                touched.push_back(c);
                clo[c] = chi[c] = v[1];
            } else {
                clo[c] = std::min(clo[c], v[1]);
                chi[c] = std::max(chi[c], v[1]);
            }
        }
        for (size_t c : touched) {
            int lo = clo[c], hi = chi[c];
            const int jfc = (*jf2)[c];
            if ((jfc - hi) * S <= UNDER) hi = jfc;
            const int jzc = jz ? (*jz)[c] : j_lo;
            if ((lo - jzc) * S <= OVER) lo = jzc > j_lo ? jzc : 0;
            clo[c] = lo;
            chi[c] = hi;
        }
        return kind(vox);
    }
    bool box_voxels(const std::vector<Plane>& pl, std::vector<Vox>* ijk, std::vector<V3>* cen) const {
        const Grid& g = R->g;
        const std::vector<Face> faces = poly_from_planes(pl);
        if (faces.empty()) return false;
        double mn[3] = {1e300, 1e300, 1e300}, mx[3] = {-1e300, -1e300, -1e300};
        for (const Face& f : faces)
            for (const V3& p : f.p) {
                const double q[3] = {p.x, p.y, p.z};
                for (int a = 0; a < 3; a++) {
                    mn[a] = std::min(mn[a], q[a]);
                    mx[a] = std::max(mx[a], q[a]);
                }
            }
        int lo[3], hi[3];
        for (int a = 0; a < 3; a++) {
            lo[a] = std::clamp(g.vox(a, mn[a]) - 1, 0, g.n[a] - 1);
            hi[a] = std::clamp(g.vox(a, mx[a]) + 1, 0, g.n[a] - 1);
        }
        if (ijk) ijk->clear();
        if (cen) cen->clear();
        for (int i = lo[0]; i <= hi[0]; i++)
            for (int j = lo[1]; j <= hi[1]; j++)
                for (int k = lo[2]; k <= hi[2]; k++) {
                    const V3 c = {g.cen(0, i), g.cen(1, j), g.cen(2, k)};
                    if (!inside(c, pl)) continue;
                    if (ijk) ijk->push_back({i, j, k});
                    if (cen) cen->push_back(c);
                }
        return true;
    }
    bool fit(const std::vector<Vox>& vox, const std::vector<V3>& extra, const std::vector<double>& yaws, Shape& best) {
        const Grid& g = R->g;
        const std::pair<bool, bool> fh = set_cover(vox);
        const bool on_floor = fh.first, hanging = fh.second;
        std::vector<V3> cen(vox.size());
        for (size_t q = 0; q < vox.size(); q++) cen[q] = g.cen(vox[q]);
        bool have = false;
        std::vector<Vox> ijk;
        std::vector<V3> ca;
        for (double yaw : yaws) {
            const V3 ax = {std::cos(yaw), 0, std::sin(yaw)}, ay = {0, 1.0, 0}, az = {-std::sin(yaw), 0, std::cos(yaw)};
            const V3 A6[6] = {ax, -ax, ay, -ay, az, -az};
            Plane raw[6], pls[6];
            for (int a = 0; a < 6; a++) {
                raw[a] = {A6[a], support(cen, A6[a])};
                pls[a] = raw[a];
                double sd;
                if (R->pl.snap(A6[a], raw[a].d, -S * l1(A6[a]), 0.0, sd)) pls[a].d = sd;
            }
            for (int a = 0; a < 6; a += 2)   // a thin thing keeps a voxel of thickness
                if (pls[a].d + pls[a + 1].d < S) {
                    pls[a] = raw[a];
                    pls[a + 1] = raw[a + 1];
                }
            std::vector<V3> cands;
            for (int i = 0; i < 6; i++)
                for (int j = i + 1; j < 6; j++) {
                    if (std::fabs(dot(A6[i], A6[j])) > 0.5) continue;
                    const V3 s = A6[i] + A6[j];
                    cands.push_back(s / norm(s));
                }
            for (const V3& n : extra)   // both ways: the room's faces do not all look into the free space
                for (const V3& nn : {n, -n})
                    if (std::max({std::fabs(dot(nn, ax)), std::fabs(dot(nn, ay)), std::fabs(dot(nn, az))}) < 0.99) cands.push_back(nn);
            if (on_floor) cands.erase(std::remove_if(cands.begin(), cands.end(), [](const V3& n) { return !(n.y <= 0.1); }), cands.end());
            if (hanging) cands.erase(std::remove_if(cands.begin(), cands.end(), [](const V3& n) { return !(n.y >= -0.1); }), cands.end());
            std::vector<Plane> planes(pls, pls + 6);
            if (!box_voxels(planes, &ijk, &ca)) continue;
            std::vector<float> fv(ijk.size()), fr(ijk.size());
            for (size_t q = 0; q < ijk.size(); q++) {
                const bool cov = covered(ijk[q]);
                const size_t l = g.lin(ijk[q]);
                fv[q] = cov ? 0.0f : (*F)[l];
                fr[q] = cov ? 0.0f : (((*Fr1)[l] || (Fr2 && (*Fr2)[l])) ? 1.0f : 0.0f);
            }
            std::vector<double> cd(cands.size());
            for (size_t c = 0; c < cands.size(); c++) {
                double d = support(cen, cands[c]), sd;
                if (R->pl.snap(cands[c], d, -S * l1(cands[c]), 0.0, sd)) d = sd;
                cd[c] = d;
            }
            std::vector<Plane> cuts;
            for (int it = 0; it < MAX_CUTS; it++) {
                const double vol = (double)ijk.size();
                int bc = -1;
                double bgain = 0;
                for (size_t c = 0; c < cands.size(); c++) {
                    double gain = 0;
                    for (size_t q = 0; q < ca.size(); q++)
                        if (dot(ca[q], cands[c]) > cd[c] + 1e-6) gain += fr[q];
                    if (gain > bgain) {
                        bc = (int)c;
                        bgain = gain;
                    }
                }
                if (bc < 0 || bgain * S3 < std::max(CUT_MIN * vol * S3, CUT_MIN_ABS)) break;
                const Plane cut = {cands[(size_t)bc], cd[(size_t)bc]};
                cuts.push_back(cut);
                size_t w = 0;
                for (size_t q = 0; q < ca.size(); q++)
                    if (dot(ca[q], cut.n) <= cut.d + 1e-6) {
                        ijk[w] = ijk[q];
                        ca[w] = ca[q];
                        fv[w] = fv[q];
                        fr[w] = fr[q];
                        w++;
                    }
                ijk.resize(w);
                ca.resize(w);
                fv.resize(w);
                fr.resize(w);
            }
            double e = 0;
            for (float x : fv) e += x;
            const double score = e * S3 + 0.5e6 * (double)cuts.size() + (std::fabs(yaw) > 1e-6 ? YAW_PEN : 0.0);
            if (!have || score < best.score) {
                have = true;
                best = Shape();
                best.planes = planes;
                best.planes.insert(best.planes.end(), cuts.begin(), cuts.end());
                best.eaten = e;
                best.vol = (long long)ijk.size();
                best.yaw = yaw;
                best.cuts = (int)cuts.size();
                best.score = score;
                best.on_floor = on_floor;
                best.hanging = hanging;
            }
        }
        return have;
    }
};

Normals thing_normals(const Room& R, const std::vector<Vox>& vox) {
    std::vector<int> near;
    for (const Vox& v : vox) {
        const int64_t l = (int64_t)R.g.lin(v);
        auto it = std::lower_bound(R.TV.begin(), R.TV.end(), std::make_pair(l, INT_MIN));
        for (; it != R.TV.end() && it->first == l; ++it) near.push_back(it->second);
    }
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());
    Normals out;
    if (near.empty()) return out;
    std::vector<size_t> order(near.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return R.A[(size_t)near[a]] > R.A[(size_t)near[b]]; });
    std::vector<uint8_t> used(near.size(), 0);
    static const double c4 = std::cos(rad(4));
    for (size_t i : order) {
        if (used[i]) continue;
        const V3 ni = R.N[(size_t)near[i]];
        double a = 0;
        V3 s;
        for (size_t q = 0; q < near.size(); q++)
            if (!used[q] && dot(R.N[(size_t)near[q]], ni) > c4) {
                used[q] = 1;
                a += R.A[(size_t)near[q]];
                s = s + R.N[(size_t)near[q]] * R.A[(size_t)near[q]];
            }
        if (a < 2.0e4) continue;
        out.push_back({s / norm(s), a});
        if (out.size() == 8) break;
    }
    return out;
}

std::vector<V3> normals_of(const Normals& nrm) {
    std::vector<V3> out;
    for (const auto& p : nrm) out.push_back(p.first);
    return out;
}

std::vector<double> yaw_candidates(const Normals& nrm, const std::vector<Vox>& vox, const Grid& g) {
    std::vector<double> ys = {0.0};
    double tot = 0;
    for (const auto& p : nrm)
        if (std::fabs(p.first.y) <= 0.7) tot += p.second;
    for (const auto& p : nrm) {
        if (!(std::fabs(p.first.y) <= 0.7) || p.second < 0.1 * tot) continue;
        double ang = pymod(std::atan2(p.first.z, p.first.x), kPi / 2);
        if (ang > kPi / 4) ang -= kPi / 2;
        bool fresh = true;
        for (double y : ys) fresh = fresh && std::fabs(ang - y) > rad(3);
        if (fresh) ys.push_back(ang);
    }
    std::vector<std::pair<int, int>> cols;
    for (const Vox& v : vox) cols.push_back({v[0], v[2]});
    std::sort(cols.begin(), cols.end());
    cols.erase(std::unique(cols.begin(), cols.end()), cols.end());
    if (cols.size() >= 3) {   // the footprint's min-area rectangle, when clearly better than the room's square
        std::vector<V2> pts;
        for (const auto& c : cols) pts.push_back({g.cen(0, c.first), g.cen(2, c.second)});
        auto area = [&](double a) {
            const V2 u = {std::cos(a), std::sin(a)}, v = {-std::sin(a), std::cos(a)};
            double u0 = 1e300, u1 = -1e300, v0 = 1e300, v1 = -1e300;
            for (const V2& p : pts) {
                const double pu = dot2(p, u), pv = dot2(p, v);
                u0 = std::min(u0, pu);
                u1 = std::max(u1, pu);
                v0 = std::min(v0, pv);
                v1 = std::max(v1, pv);
            }
            return (u1 - u0 + S) * (v1 - v0 + S);
        };
        const double a0 = area(0.0);
        double best = 0, ba = 1e300;
        for (int dg = -44; dg < 46; dg += 2) {
            const double a = area(rad(dg));
            if (a < ba) {
                ba = a;
                best = rad(dg);
            }
        }
        const double fill = (double)cols.size() * S * S / ba;   // a turned box only for a box-like footprint (not an L)
        bool fresh = true;
        for (double y : ys) fresh = fresh && std::fabs(best - y) > rad(3);
        if (ba < 0.85 * a0 && fill >= 0.5 && fresh) ys.push_back(best);
    }
    if (ys.size() > 5) ys.resize(5);
    return ys;
}

// a thing's parts closer than GAP to each other (a split's half can be two pieces far apart)
std::vector<std::vector<Vox>> components(const std::vector<Vox>& vox) {
    int lo[3] = {INT_MAX, INT_MAX, INT_MAX}, hi[3] = {INT_MIN, INT_MIN, INT_MIN};
    for (const Vox& v : vox)
        for (int a = 0; a < 3; a++) {
            lo[a] = std::min(lo[a], v[a]);
            hi[a] = std::max(hi[a], v[a]);
        }
    const int d0 = hi[0] - lo[0] + 3, d1 = hi[1] - lo[1] + 3, d2 = hi[2] - lo[2] + 3;
    auto at = [&](const Vox& v) { return ((size_t)(v[0] - lo[0] + 1) * d1 + (v[1] - lo[1] + 1)) * d2 + (v[2] - lo[2] + 1); };
    B M((size_t)d0 * d1 * d2, 0);
    for (const Vox& v : vox) M[at(v)] = 1;
    const int r = std::max(1, (int)pyround(GAP / S / 2));
    for (int q = 0; q < r; q++) M = dilate_cross3(M, d0, d1, d2);
    std::vector<int> lab;
    const int n = label3(M, d0, d1, d2, true, lab);
    if (n <= 1) return {vox};
    std::vector<std::vector<Vox>> parts((size_t)n);
    for (const Vox& v : vox) parts[(size_t)lab[at(v)] - 1].push_back(v);
    std::vector<std::vector<Vox>> out;
    for (auto& p : parts)
        if (!p.empty()) out.push_back(std::move(p));
    return out;
}

bool best_split(Fitter& FT, const std::vector<Vox>& vox, const std::vector<V3>& extra, const Shape& f, std::vector<Vox>& outA,
                std::vector<Vox>& outB);

std::vector<Shape> fit_thing(Fitter& FT, const std::vector<Vox>& vox, int depth) {
    const std::vector<std::vector<Vox>> parts = components(vox);
    if (parts.size() > 1) {
        std::vector<Shape> out;
        for (const auto& pv : parts)
            if ((double)pv.size() * S3 >= MIN_VOL) {
                std::vector<Shape> o = fit_thing(FT, pv, depth);
                out.insert(out.end(), o.begin(), o.end());
            }
        return out;
    }
    const Normals nrm = thing_normals(*FT.R, vox);
    const std::vector<V3> extra = normals_of(nrm);
    Shape f;
    if (!FT.fit(vox, extra, yaw_candidates(nrm, vox, FT.R->g), f)) return {};
    f.vox = vox;
    if (depth < MAX_DEPTH && f.eaten * S3 > SPLIT_EAT_ABS && (f.eaten > SPLIT_EAT * (double)f.vol || f.eaten * S3 > SPLIT_EAT_BIG)) {
        std::vector<Vox> va, vb;
        if (best_split(FT, vox, extra, f, va, vb)) {
            std::vector<Shape> fa = fit_thing(FT, va, depth + 1), fb = fit_thing(FT, vb, depth + 1);
            double tot = 0;
            for (const Shape& x : fa) tot += x.eaten;
            for (const Shape& x : fb) tot += x.eaten;
            if (depth == 0 && f.eaten * S3 > 1e9)
                FT.R->say(fmt("   split of a %.0f l thing eating %.0f l: %d + %d shapes eating %.0f l", (double)vox.size() * S3 / 1e6, f.eaten * S3 / 1e6,
                              (int)fa.size(), (int)fb.size(), tot * S3 / 1e6));
            if (tot <= SPLIT_GAIN * f.eaten || (f.eaten - tot) * S3 >= SPLIT_ABS_GAIN) {
                fa.insert(fa.end(), fb.begin(), fb.end());
                return fa;
            }
        }
    }
    return {f};
}

// split the thing in two along one of its frame's axes (or its own upright faces) where the halves' boxes waste the least; the
// best few such cuts are fitted for real
bool best_split(Fitter& FT, const std::vector<Vox>& vox, const std::vector<V3>& extra, const Shape& f, std::vector<Vox>& outA,
                std::vector<Vox>& outB) {
    const Grid& g = FT.R->g;
    const size_t nv = vox.size();
    std::vector<V3> cen(nv);
    for (size_t q = 0; q < nv; q++) cen[q] = g.cen(vox[q]);
    const V3 ax = {std::cos(f.yaw), 0, std::sin(f.yaw)}, ay = {0, 1.0, 0}, az = {-std::sin(f.yaw), 0, std::cos(f.yaw)};
    std::vector<V3> dirs, from = {ax, az, V3{1.0, 0, 0}, V3{0, 0, 1.0}};
    int ne = 0;
    for (size_t q = 0; q < extra.size() && q < 4; q++)
        if (std::fabs(extra[q].y) < 0.3 && ne < 2) {
            from.push_back(extra[q]);
            ne++;
        }
    static const double c3 = std::cos(rad(3));
    for (const V3& m0 : from) {
        V3 n = {m0.x, 0.0, m0.z};
        n = n / norm(n);
        bool fresh = true;
        for (const V3& m : dirs) fresh = fresh && std::fabs(dot(n, m)) < c3;
        if (fresh) dirs.push_back(n);
    }
    if (!f.on_floor) dirs.push_back(ay);
    std::vector<std::array<double, 3>> U(nv);
    for (size_t q = 0; q < nv; q++) U[q] = {dot(cen[q], ax), dot(cen[q], ay), dot(cen[q], az)};
    struct Cand {
        double w;
        V3 n;
        double t;
    };
    std::vector<Cand> cands;
    std::vector<double> p(nv), ps(nv), volp(nv), vols(nv);
    std::vector<size_t> order(nv);
    for (const V3& n : dirs) {
        for (size_t q = 0; q < nv; q++) p[q] = dot(cen[q], n);
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return p[a] < p[b]; });
        for (size_t q = 0; q < nv; q++) ps[q] = p[order[q]];
        double mn[3] = {1e300, 1e300, 1e300}, mx[3] = {-1e300, -1e300, -1e300};
        for (size_t q = 0; q < nv; q++) {
            const auto& u = U[order[q]];
            for (int a = 0; a < 3; a++) {
                mn[a] = std::min(mn[a], u[a]);
                mx[a] = std::max(mx[a], u[a]);
            }
            volp[q] = (mx[0] - mn[0] + S) * (mx[1] - mn[1] + S) * (mx[2] - mn[2] + S) / S3;
        }
        for (int a = 0; a < 3; a++) {
            mn[a] = 1e300;
            mx[a] = -1e300;
        }
        for (size_t q = nv; q-- > 0;) {
            const auto& u = U[order[q]];
            for (int a = 0; a < 3; a++) {
                mn[a] = std::min(mn[a], u[a]);
                mx[a] = std::max(mx[a], u[a]);
            }
            vols[q] = (mx[0] - mn[0] + S) * (mx[1] - mn[1] + S) * (mx[2] - mn[2] + S) / S3;
        }
        std::vector<std::pair<double, size_t>> ws;   // (waste, the split after position q)
        for (size_t q = 0; q + 1 < nv; q++) {
            if (!(ps[q + 1] - ps[q] > 1e-6)) continue;
            const double cp = (double)(q + 1), cs = (double)nv - cp;
            const bool ok = cp >= 0.05 * nv && cs >= 0.05 * nv && cp * S3 >= MIN_VOL && cs * S3 >= MIN_VOL;
            ws.push_back({ok ? (volp[q] - cp) + (vols[q + 1] - cs) : 1e300, q});
        }
        if (ws.empty()) continue;
        std::stable_sort(ws.begin(), ws.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t r = 0; r < ws.size() && r < 3; r++)
            if (ws[r].first < 1e299) cands.push_back({ws[r].first, n, (ps[ws[r].second] + ps[ws[r].second + 1]) / 2});
    }
    std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.w < b.w; });
    bool have = false;
    double bs = 0;
    for (size_t r = 0; r < cands.size() && r < 6; r++) {
        std::vector<Vox> va, vb;
        for (size_t q = 0; q < nv; q++) (dot(cen[q], cands[r].n) <= cands[r].t ? va : vb).push_back(vox[q]);
        const Normals na = thing_normals(*FT.R, va), nb = thing_normals(*FT.R, vb);
        Shape fa, fb;
        if (!FT.fit(va, normals_of(na), yaw_candidates(na, va, g), fa)) continue;
        if (!FT.fit(vb, normals_of(nb), yaw_candidates(nb, vb, g), fb)) continue;
        const double sc = fa.eaten + fb.eaten;
        if (!have || sc < bs) {
            have = true;
            bs = sc;
            outA = va;
            outB = vb;
        }
    }
    return have;
}

std::vector<Shape> join_shapes(Fitter& FT, std::vector<Shape> shapes) {
    const Grid& g = FT.R->g;
    for (size_t i = 0; i < shapes.size(); i++) shapes[i].id = (int)i;
    int nid = (int)shapes.size();
    struct Got {
        bool ok = false;
        Shape f;
    };
    std::map<std::pair<int, int>, Got> cache;
    auto bbox = [&](const std::vector<Vox>& vox, double lo[3], double hi[3]) {
        for (int a = 0; a < 3; a++) {
            lo[a] = 1e300;
            hi[a] = -1e300;
        }
        for (const Vox& v : vox)
            for (int a = 0; a < 3; a++) {
                lo[a] = std::min(lo[a], g.cen(a, v[a]));
                hi[a] = std::max(hi[a], g.cen(a, v[a]));
            }
        for (int a = 0; a < 3; a++) {
            lo[a] -= S / 2;
            hi[a] += S / 2;
        }
    };
    auto bb = [](const double lo[3], const double hi[3]) { return fmt("%.0f..%.0f %.0f..%.0f %.0f..%.0f", lo[0], hi[0], lo[2], hi[2], lo[1], hi[1]); };
    while (shapes.size() > 1) {
        const size_t n = shapes.size();
        std::vector<std::array<double, 6>> boxes(n);
        for (size_t i = 0; i < n; i++) bbox(shapes[i].vox, &boxes[i][0], &boxes[i][3]);
        bool have = false;
        double badd = 0;
        size_t bi = 0, bj = 0;
        for (size_t i = 0; i < n; i++)
            for (size_t j = i + 1; j < n; j++) {
                double gap = 0;
                for (int a = 0; a < 3; a++)
                    gap = std::max(gap, std::max(0.0, std::max(boxes[i][a] - boxes[j][3 + a], boxes[j][a] - boxes[i][3 + a])));
                if (gap > 300) continue;
                const std::pair<int, int> key = {std::min(shapes[i].id, shapes[j].id), std::max(shapes[i].id, shapes[j].id)};
                auto it = cache.find(key);
                if (it == cache.end()) {
                    std::vector<Vox> vox = shapes[i].vox;
                    vox.insert(vox.end(), shapes[j].vox.begin(), shapes[j].vox.end());
                    const Normals nrm = thing_normals(*FT.R, vox);
                    Got got;
                    got.ok = FT.fit(vox, normals_of(nrm), yaw_candidates(nrm, vox, g), got.f);
                    it = cache.emplace(key, std::move(got)).first;
                }
                const Got& got = it->second;
                if (!got.ok) continue;
                const double add = (got.f.eaten - shapes[i].eaten - shapes[j].eaten) * S3;
                if (add > std::max(JOIN, JOIN_REL * (double)got.f.vol * S3) || got.f.eaten > 0.3 * (double)got.f.vol) continue;
                if (!have || add < badd) {
                    have = true;
                    badd = add;
                    bi = i;
                    bj = j;
                }
            }
        if (!have) break;
        const std::pair<int, int> key = {std::min(shapes[bi].id, shapes[bj].id), std::max(shapes[bi].id, shapes[bj].id)};
        Shape f = cache[key].f;
        f.vox = shapes[bi].vox;
        f.vox.insert(f.vox.end(), shapes[bj].vox.begin(), shapes[bj].vox.end());
        f.id = nid++;
        double flo[3], fhi[3];
        bbox(f.vox, flo, fhi);
        FT.R->say(fmt("   join [%s] + [%s] -> [%s]: adds %.0f l (eats %.0f l of %.0f l)", bb(&boxes[bi][0], &boxes[bi][3]).c_str(),
                      bb(&boxes[bj][0], &boxes[bj][3]).c_str(), bb(flo, fhi).c_str(), badd / 1e6, f.eaten * S3 / 1e6, (double)f.vol * S3 / 1e6));
        std::vector<Shape> next;
        for (size_t k = 0; k < n; k++)
            if (k != bi && k != bj) next.push_back(std::move(shapes[k]));
        next.push_back(std::move(f));
        shapes = std::move(next);
    }
    return shapes;
}

// ---------------------------------------------------------------- the outline polygon
struct Poly {
    std::vector<V2> V;
    std::vector<uint8_t> open;
    std::vector<std::vector<std::array<double, 4>>> wall;   // each edge's wall rectangles: t0, t1 along it, y0, y1
    int snapped = 0, lines = 0;
};

// the boundary of a 2D mask: loops of grid corners, the mask on the left
std::vector<std::vector<V2>> outline_loops(const B& P, int n0, int n1) {
    const int w = n1 + 1;
    auto at = [&](int i, int k) { return i >= 0 && i < n0 && k >= 0 && k < n1 && P[(size_t)i * n1 + k]; };
    std::unordered_map<int, std::vector<int>> nxt;
    std::vector<int> order;
    auto add = [&](int i0, int k0, int i1, int k1) {
        const int a = i0 * w + k0;
        auto it = nxt.find(a);
        if (it == nxt.end()) {
            order.push_back(a);
            nxt[a] = {i1 * w + k1};
        } else
            it->second.push_back(i1 * w + k1);
    };
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++) {
            if (!P[(size_t)i * n1 + k]) continue;
            if (!at(i, k - 1)) add(i, k, i + 1, k);
            if (!at(i + 1, k)) add(i + 1, k, i + 1, k + 1);
            if (!at(i, k + 1)) add(i + 1, k + 1, i, k + 1);
            if (!at(i - 1, k)) add(i, k + 1, i, k);
        }
    std::vector<std::vector<V2>> loops;
    size_t oi = 0;
    while (true) {
        while (oi < order.size() && !nxt.count(order[oi])) oi++;
        if (oi >= order.size()) break;
        const int start = order[oi];
        std::vector<V2> loop = {{(double)(start / w), (double)(start % w)}};
        int cur = start, pd0 = 0, pd1 = 0;
        bool havepd = false;
        while (true) {
            auto it = nxt.find(cur);
            if (it == nxt.end()) break;   // never for a mask's boundary
            std::vector<int>& outs = it->second;
            size_t bi = 0;
            if (outs.size() > 1 && havepd) {   // a pinch: the left-most turn keeps the parts apart
                long long bv = LLONG_MIN;
                for (size_t q = 0; q < outs.size(); q++) {
                    const long long v = (long long)pd0 * (outs[q] % w - cur % w) - (long long)pd1 * (outs[q] / w - cur / w);
                    if (v > bv) {
                        bv = v;
                        bi = q;
                    }
                }
            }
            const int b = outs[bi];
            outs.erase(outs.begin() + (long)bi);
            if (outs.empty()) nxt.erase(it);
            pd0 = b / w - cur / w;
            pd1 = b % w - cur % w;
            havepd = true;
            cur = b;
            if (cur == start) break;
            loop.push_back({(double)(cur / w), (double)(cur % w)});
        }
        loops.push_back(loop);
    }
    return loops;
}

std::vector<V2> drop_collinear(const std::vector<V2>& P) {
    std::vector<V2> keep;
    const size_t n = P.size();
    for (size_t i = 0; i < n; i++) {
        const V2 a = P[(i + n - 1) % n], b = P[i], c = P[(i + 1) % n];
        if (std::fabs((b.x - a.x) * (c.z - b.z) - (b.z - a.z) * (c.x - b.x)) > 1e-9) keep.push_back(b);
    }
    return keep;
}
double shoelace(const std::vector<V2>& P) {
    double s = 0;
    for (size_t i = 0; i < P.size(); i++) {
        const V2& a = P[i];
        const V2& b = P[(i + 1) % P.size()];
        s += a.x * b.z - b.x * a.z;
    }
    return 0.5 * s;
}
std::vector<V2> dp_open(const std::vector<V2>& P, double tol) {
    if (P.size() <= 2) return P;
    const V2 a = P.front(), b = P.back(), ab = b - a;
    const double L = len2(ab);
    size_t bi = 0;
    double bd = -1;
    for (size_t i = 0; i < P.size(); i++) {
        const double d = L < 1e-9 ? len2(P[i] - a) : std::fabs(ab.x * (P[i].z - a.z) - ab.z * (P[i].x - a.x)) / L;
        if (d > bd) {
            bd = d;
            bi = i;
        }
    }
    if (bd <= tol) return {a, b};
    std::vector<V2> l = dp_open(std::vector<V2>(P.begin(), P.begin() + (long)bi + 1), tol);
    const std::vector<V2> r = dp_open(std::vector<V2>(P.begin() + (long)bi, P.end()), tol);
    l.pop_back();
    l.insert(l.end(), r.begin(), r.end());
    return l;
}
std::vector<V2> dp_closed(const std::vector<V2>& P, double tol) {
    if (P.size() < 5) return P;
    size_t i1 = 0;
    double bd = -1;
    for (size_t i = 0; i < P.size(); i++) {
        const double d = len2(P[i] - P[0]);
        if (d > bd) {
            bd = d;
            i1 = i;
        }
    }
    std::vector<V2> a = dp_open(std::vector<V2>(P.begin(), P.begin() + (long)i1 + 1), tol);
    std::vector<V2> bb(P.begin() + (long)i1, P.end());
    bb.push_back(P[0]);
    std::vector<V2> b = dp_open(bb, tol);
    a.pop_back();
    b.pop_back();
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// the room's biggest upright plane facing ~n (either way round) within SNAP of offset d
void snap_wall(const Planes& pl, const V2& n, double d, V2& no, double& dout, bool& sn) {
    static const double c6 = std::cos(rad(6));
    const V3 n3 = {n.x, 0.0, n.z};
    bool have = false;
    double ba = 0;
    for (int sgn = 1; sgn >= -1; sgn -= 2) {
        int bi = -1;
        for (size_t q = 0; q < pl.n.size(); q++) {
            const double dd = pl.d[q] * sgn;
            if (!(dot(pl.n[q], n3) * sgn > c6) || !(std::fabs(pl.n[q].y) < 0.1) || !(std::fabs(dd - d) <= SNAP) || !(pl.a[q] >= 1.5e5)) continue;
            if (bi < 0 || pl.a[q] > pl.a[(size_t)bi]) bi = (int)q;
        }
        if (bi < 0) continue;
        if (!have || pl.a[(size_t)bi] > ba) {
            const V3 nn = pl.n[(size_t)bi] * sgn;
            const double h = std::hypot(nn.x, nn.z);
            no = {nn.x / h, nn.z / h};
            dout = pl.d[(size_t)bi] * sgn / h;
            ba = pl.a[(size_t)bi];
            have = true;
        }
    }
    if (!have) {
        no = n;
        dout = d;
    }
    sn = have;
}

std::vector<Poly> build_outline(const Room& R, const B& P) {
    const Grid& g = R.g;
    std::vector<Poly> polys;
    static const double c3 = std::cos(rad(3));
    for (const std::vector<V2>& lp : outline_loops(P, g.n[0], g.n[2])) {
        const std::vector<V2> pts = drop_collinear(lp);
        if (pts.size() < 4 || shoelace(pts) <= 0) continue;
        std::vector<V2> q = dp_closed(pts, DP_TOL);
        for (V2& p : q) p = {p.x * S + g.lo[0], p.z * S + g.lo[2]};
        struct Line {
            V2 n;
            double d;
            bool sn;
            V2 a, b;
        };
        std::vector<Line> lines;
        for (size_t i = 0; i < q.size(); i++) {
            const V2 a = q[i], b = q[(i + 1) % q.size()];
            V2 t = b - a;
            const double L = len2(t);
            if (L < 1e-6) continue;
            t = {t.x / L, t.z / L};
            const V2 n = {t.z, -t.x};   // outward: the mask is on the left
            Line l;
            snap_wall(R.pl, n, dot2(n, a), l.n, l.d, l.sn);
            l.a = a;
            l.b = b;
            lines.push_back(l);
        }
        bool changed = true;
        while (changed && lines.size() > 3) {
            changed = false;
            for (size_t i = 0; i < lines.size(); i++) {
                const size_t im = (i + lines.size() - 1) % lines.size();
                const Line l1 = lines[im], l2 = lines[i];
                if (dot2(l1.n, l2.n) > c3 && std::fabs(l1.d - l2.d) < S) {
                    const Line& k = (l1.sn || !l2.sn) ? l1 : l2;
                    lines[im] = {k.n, k.d, k.sn, l1.a, l2.b};
                    lines.erase(lines.begin() + (long)i);
                    changed = true;
                    break;
                }
            }
        }
        std::vector<V2> V;
        for (size_t i = 0; i < lines.size(); i++) {
            const Line& A_ = lines[(i + lines.size() - 1) % lines.size()];
            const Line& B_ = lines[i];
            const double det = A_.n.x * B_.n.z - A_.n.z * B_.n.x;
            if (std::fabs(det) < 0.05) {   // parallel lines with a step between them: the step at the original corner
                const V2 p = B_.a;
                V.push_back(p - A_.n * (dot2(A_.n, p) - A_.d));
                V.push_back(p - B_.n * (dot2(B_.n, p) - B_.d));
            } else
                V.push_back({(A_.d * B_.n.z - A_.n.z * B_.d) / det, (A_.n.x * B_.d - A_.d * B_.n.x) / det});
        }
        for (int rep = 0; rep < 3 && !V.empty(); rep++) {
            std::vector<V2> W;
            for (size_t i = 0; i < V.size(); i++)
                if (len2(V[i] - V[(i + V.size() - 1) % V.size()]) > 20.0) W.push_back(V[i]);
            V.swap(W);
            W.clear();
            const size_t m = V.size();
            for (size_t i = 0; i < m; i++) {
                const V2 a = V[(i + m - 1) % m], b = V[i], c = V[(i + 1) % m];
                const double cr = (b.x - a.x) * (c.z - b.z) - (b.z - a.z) * (c.x - b.x);
                if (std::fabs(cr) > 1e-3 * std::max(1.0, len2(b - a) * len2(c - b))) W.push_back(b);
            }
            V.swap(W);
        }
        // edges on a side where the camera's reach ends: open
        Poly p;
        p.V = V;
        for (size_t i = 0; i < V.size(); i++) {
            const V2 a = V[i], b = V[(i + 1) % V.size()];
            bool o = false;
            for (int qd = 0; qd < 4; qd++) {
                const double va = qd < 2 ? a.x : a.z, vb = qd < 2 ? b.x : b.z;
                if (R.clipped[qd] && std::fabs(va - R.dom[qd]) < 2 * S && std::fabs(vb - R.dom[qd]) < 2 * S) o = true;
            }
            p.open.push_back(o);
        }
        for (const Line& l : lines) p.snapped += l.sn ? 1 : 0;
        p.lines = (int)lines.size();
        polys.push_back(std::move(p));
    }
    return polys;
}

// ---------------------------------------------------------------- shapes against the outline
// nothing of a shape outside the room: the outline's box cuts its corners off (a turned box in a corner)
void clip_box(Shape& s, const std::vector<Poly>& polys) {
    double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
    for (const Poly& p : polys)
        for (const V2& v : p.V) {
            x0 = std::min(x0, v.x);
            x1 = std::max(x1, v.x);
            z0 = std::min(z0, v.z);
            z1 = std::max(z1, v.z);
        }
    if (x0 > x1) return;
    const Plane lim[4] = {{{1.0, 0, 0}, x1}, {{-1.0, 0, 0}, -x0}, {{0, 0, 1.0}, z1}, {{0, 0, -1.0}, -z0}};
    std::vector<V3> pts;
    for (const Face& f : poly_from_planes(s.planes)) pts.insert(pts.end(), f.p.begin(), f.p.end());
    auto same = [](const V3& a, const V3& b) {
        return std::fabs(a.x - b.x) <= 1e-8 + 1e-5 * std::fabs(b.x) && std::fabs(a.y - b.y) <= 1e-8 + 1e-5 * std::fabs(b.y) &&
               std::fabs(a.z - b.z) <= 1e-8 + 1e-5 * std::fabs(b.z);
    };
    for (const Plane& l : lim) {
        double m = -1e300;
        for (const V3& p : pts) m = std::max(m, dot(p, l.n));
        if (!(m > l.d + 10.0)) continue;
        bool had = false;
        for (const Plane& q : s.planes) had = had || same(l.n, q.n);
        if (!had)
            s.planes.push_back(l);
        else
            for (Plane& q : s.planes)
                if (same(l.n, q.n)) q.d = std::min(q.d, l.d);
    }
}

// faces near the outline - to it; a thing on the floor - down to it; a hanging one - up to the ceiling
void reach(Shape& s, const B& P, const Grid& g, double yfloor, double ytop_cap) {
    const std::vector<Face> faces = poly_from_planes(s.planes);
    std::vector<Plane> out;
    for (size_t idx = 0; idx < s.planes.size(); idx++) {
        const V3 n = s.planes[idx].n;
        const double d = s.planes[idx].d;
        double nd = d;
        if (s.on_floor && n.y > 0.999) nd = std::max(d, yfloor);
        if (s.hanging && n.y < -0.999) nd = std::max(d, -ytop_cap);
        if (std::fabs(n.y) < 0.05) {
            const Face* fp = nullptr;
            for (const Face& f : faces) {   // this plane's face: its corners' mean on it
                double m = 0;
                for (const V3& p : f.p) m += dot(p, n);
                if (std::fabs(m / (double)f.p.size() - d) < 1.0) {
                    fp = &f;
                    break;
                }
            }
            if (fp) {
                const std::vector<V3>& pts = fp->p;
                V3 c;
                for (const V3& p : pts) c = c + p;
                c = c / (double)pts.size();
                std::vector<V3> smp;
                for (const V3& p : pts) smp.push_back(p * 0.9 + c * 0.1);
                for (size_t i = 0; i < pts.size(); i++) smp.push_back((pts[i] + pts[(i + 1) % pts.size()]) / 2.0 * 0.9 + c * 0.1);
                smp.push_back(c);
                V3 nh = {n.x, 0.0, n.z};
                nh = nh / norm(nh);
                double need = 0;
                bool all = true;
                for (const V3& p : smp) {
                    bool hit = false;
                    double at = 0;
                    for (double st = 0.0; st < REACH_GAP + 1e-6; st += S / 2) {
                        const V3 q = p + nh * st;
                        const int i = g.vox(0, q.x), k = g.vox(2, q.z);
                        if (!(i >= 0 && i < g.n[0] && k >= 0 && k < g.n[2]) || !P[g.col(i, k)]) {
                            hit = true;
                            at = st;
                            break;
                        }
                    }
                    if (!hit) {
                        all = false;
                        break;
                    }
                    need = std::max(need, at);
                }
                if (all && need > 0) nd = std::max(nd, d + need + S / 2);
            }
        }
        out.push_back({n, nd});
    }
    s.planes = out;
}

// ---------------------------------------------------------------- the generator
struct Space {
    std::vector<double> lev;
    B P;
    std::vector<int> jf2;
    B F;
};
struct Outline {
    std::vector<Poly> polys;
    double y_floor = 0, y_top = 0;
    bool ceiling = false, first = false, fr = false, cr = false;
    std::vector<std::array<double, 4>> floor_rects, ceil_rects;
};
struct Story {
    Outline ol;
    std::vector<Shape> shapes;
    const Space* sp = nullptr;
};

// walkable levels (Y down) -> stories from the lowest, each a list of its levels, its floor first
std::vector<std::vector<double>> stories_of(std::vector<double> levels) {
    std::sort(levels.begin(), levels.end(), std::greater<double>());
    std::vector<std::vector<double>> out;
    for (double y : levels) {
        if (!out.empty() && out.back()[0] - y < STORY_H)
            out.back().push_back(y);
        else
            out.push_back({y});
    }
    return out;
}

// the columns of these floor faces closed over small gaps and holes, the floor voxel of each (its lowest face's; where there is
// no face - the nearest one's), the columns that have a face
bool floor_columns(const Room& R, const std::vector<int>& ids, B& P, std::vector<int>& jf2, B& has) {
    const Grid& g = R.g;
    const int n0 = g.n[0], n2 = g.n[2];
    std::vector<size_t> lins;
    voxelize(g, R.T, ids, &lins, nullptr);
    if (lins.empty()) return false;
    std::vector<int> jf(g.cols(), -1);
    for (size_t l : lins) {
        const int k = (int)(l % (size_t)n2), j = (int)((l / (size_t)n2) % (size_t)g.n[1]), i = (int)(l / ((size_t)n2 * g.n[1]));
        int& e = jf[g.col(i, k)];
        e = std::max(e, j);
    }
    has.assign(g.cols(), 0);
    B hd(g.cols(), 0);
    for (size_t c = 0; c < g.cols(); c++) {
        has[c] = jf[c] >= 0;
        hd[c] = has[c] && R.D2[c];
    }
    P = open2d(fill_holes(close2d(hd, n0, n2, CLOSE_R), n0, n2), n0, n2, OPEN_R);
    for (size_t c = 0; c < g.cols(); c++) P[c] = P[c] && R.D2[c];
    const std::vector<size_t> near = nearest_has(has, n0, n2);
    jf2.assign(g.cols(), 0);
    for (size_t c = 0; c < g.cols(); c++) jf2[c] = jf[near[c]];
    return true;
}

// the walkable floors of these levels: their columns, and their voxels at head height (1.2 m over each floor)
void seeds_of(const Room& R, const std::vector<double>& lev, B& cols, std::vector<Vox>& vs) {
    const Grid& g = R.g;
    cols.assign(g.cols(), 0);
    vs.clear();
    for (const CaFloor& f : R.floors) {
        double md = 1e300;
        for (double y : lev) md = std::min(md, std::fabs((double)f.y - y));
        if (md > 1) continue;
        const int j = (int)std::floor(((double)f.y - 1200.0 - g.lo[1]) / S);
        for (int i = 0; i < g.n[0]; i++)
            for (int k = 0; k < g.n[2]; k++) {
                const size_t c = g.col(i, k);
                if (R.bx[c] >= f.x0 && R.bx[c] <= f.x1 && R.bz[c] >= f.z0 && R.bz[c] <= f.z1) {
                    cols[c] = 1;
                    vs.push_back({i, j, k});
                }
            }
    }
}

// the free space over the floor in these columns that the walkable floors' head height reaches
bool free_space(const Room& R, const B& P, const std::vector<int>& jf2, const std::vector<Vox>& sv, B& F) {
    const Grid& g = R.g;
    B Fz(g.size(), 0);
    for (int i = 0; i < g.n[0]; i++)
        for (int k = 0; k < g.n[2]; k++) {
            const size_t c = g.col(i, k);
            if (!P[c]) continue;
            for (int j = 0; j < g.n[1] && j < jf2[c]; j++) {
                const size_t l = g.lin(i, j, k);
                Fz[l] = !R.surf[l];
            }
        }
    std::vector<int> lab;
    const int nl = label3(Fz, g.n[0], g.n[1], g.n[2], false, lab);
    std::vector<long long> cnt((size_t)nl + 1, 0);
    for (const Vox& v : sv)
        if (v[1] >= 0 && v[1] < g.n[1]) {
            const int l = lab[g.lin(v)];
            if (l > 0) cnt[(size_t)l]++;
        }
    long long topc = 0;
    for (long long c : cnt) topc = std::max(topc, c);
    if (topc == 0) return false;
    std::vector<uint8_t> keep((size_t)nl + 1, 0);
    for (int l = 1; l <= nl; l++) keep[(size_t)l] = cnt[(size_t)l] > 0 && (double)cnt[(size_t)l] >= 0.2 * (double)topc;
    F.assign(g.size(), 0);
    for (size_t l = 0; l < g.size(); l++) F[l] = keep[(size_t)lab[l]];
    return true;
}

// neighbouring columns whose heights differ less than DH make one region; small ones join their neighbour
int height_regions(const std::vector<int>& H, int n0, int n1, std::vector<int>& reg) {
    reg.assign(H.size(), 0);
    int nr = 0;
    const int dh = (int)pyround(DH / S);
    std::vector<size_t> st;
    for (size_t c0 = 0; c0 < H.size(); c0++) {
        if (H[c0] < 0 || reg[c0]) continue;
        reg[c0] = ++nr;
        st.assign(1, c0);
        while (!st.empty()) {
            const size_t c = st.back();
            st.pop_back();
            const int i = (int)(c / n1), k = (int)(c % n1);
            const size_t nb[4] = {i + 1 < n0 ? c + n1 : SIZE_MAX, i > 0 ? c - n1 : SIZE_MAX, k + 1 < n1 ? c + 1 : SIZE_MAX, k > 0 ? c - 1 : SIZE_MAX};
            for (size_t q : nb)
                if (q != SIZE_MAX && H[q] >= 0 && !reg[q] && std::abs(H[q] - H[c]) <= dh) {
                    reg[q] = nr;
                    st.push_back(q);
                }
        }
    }
    while (true) {
        std::vector<long long> area((size_t)nr + 1, 0);
        for (int r : reg) area[(size_t)r]++;
        std::vector<int> small;
        for (int r = 1; r <= nr; r++)
            if (area[(size_t)r] > 0 && (double)area[(size_t)r] * S * S < MIN_AREA) small.push_back(r);
        int moved = 0;
        for (int r : small) {
            B m(reg.size(), 0);
            bool any = false;
            for (size_t c = 0; c < reg.size(); c++) {
                m[c] = reg[c] == r;
                any = any || m[c];
            }
            if (!any) continue;
            const B dm = dilate_cross2(m, n0, n1);
            std::vector<long long> nb((size_t)nr + 1, 0);
            bool ring = false;
            for (size_t c = 0; c < reg.size(); c++)
                if (dm[c] && !m[c] && reg[c] > 0) {
                    nb[(size_t)reg[c]]++;
                    ring = true;
                }
            if (!ring) continue;
            int best = 0;
            for (int q = 1; q <= nr; q++)
                if (nb[(size_t)q] > nb[(size_t)best]) best = q;
            for (size_t c = 0; c < reg.size(); c++)
                if (m[c]) reg[c] = best;
            moved++;
        }
        if (!moved) break;
    }
    return nr;
}

// the ceiling: levels looking down with the story's free space under them, 2.2 m over the floor under them or more, not the
// story's own walkable levels; the lowest first, until together they cover CEIL_FULL of the floor - the last of them is the
// ceiling (what is lower is a thing hanging from it). They never do - the sky: no ceiling
bool ceiling_of(Room& R, const B& F, const B& P, const std::vector<int>& jf2, const std::vector<double>& lev, double& yc) {
    const Grid& g = R.g;
    const int n0 = g.n[0], n2 = g.n[2];
    std::map<double, double> vc;
    const size_t nt = R.A.size();
    for (size_t t = 0; t < nt; t++) {
        if (!R.hz[t] || !(R.A[t] > 1e3)) continue;
        const V3& c = R.C[t];
        const int i = g.vox(0, c.x), j = g.vox(1, c.y), k = g.vox(2, c.z);
        if (i < 0 || i >= n0 || j < 0 || j >= g.n[1] || k < 0 || k >= n2 || j + 1 >= g.n[1]) continue;
        const bool below = F[g.lin(i, j + 1, k)] != 0;
        const double hgt = (double)(jf2[g.col(i, k)] - j) * S;
        const double yl = pyround(c.y / 10) * 10;
        double md = 1e300;
        for (double fl : lev) md = std::min(md, std::fabs(yl - fl));
        if (below && hgt >= 2200 && !(md <= 300)) vc[yl] += R.A[t];
    }
    long long np = 0;
    for (uint8_t v : P) np += v;
    const double foot = (double)np * S * S;
    std::vector<double> cand;
    for (auto it = vc.rbegin(); it != vc.rend(); ++it)
        if (it->second >= 0.05 * foot) cand.push_back(it->first);
    B covered(g.cols(), 0);
    long long ncov = 0;
    std::string used;
    for (double y : cand) {
        std::vector<int> ids;
        for (size_t t = 0; t < nt; t++)
            if (R.hz[t] && R.A[t] > 1e3 && std::fabs(R.C[t].y - y) <= 60) ids.push_back((int)t);
        std::vector<size_t> lins;
        voxelize(g, R.T, ids, &lins, nullptr);
        if (lins.empty()) continue;
        B Cm(g.cols(), 0);
        for (size_t l : lins) {
            const int k = (int)(l % (size_t)n2), j = (int)((l / (size_t)n2) % (size_t)g.n[1]), i = (int)(l / ((size_t)n2 * g.n[1]));
            if (F[g.lin(i, std::min(j + 1, g.n[1] - 1), k)]) Cm[g.col(i, k)] = 1;
        }
        Cm = open2d(fill_holes(close2d(Cm, n0, n2, CLOSE_R), n0, n2), n0, n2, OPEN_R);
        long long nc = 0, fresh = 0;
        for (size_t c = 0; c < g.cols(); c++) {
            Cm[c] = Cm[c] && P[c];
            nc += Cm[c];
            fresh += Cm[c] && !covered[c];
        }
        if ((double)fresh < 0.03 * (double)np) continue;
        for (size_t c = 0; c < g.cols(); c++)
            if (Cm[c] && !covered[c]) {
                covered[c] = 1;
                ncov++;
            }
        used += fmt("%s(%.0f, %d)", used.empty() ? "" : ", ", y, (int)pyround(100.0 * (double)nc / (double)std::max(1LL, np)));
        if ((double)ncov >= CEIL_FULL * (double)np) {
            R.say(fmt("ceiling %.0f (levels, percent of the floor under each: [%s])", y, used.c_str()));
            yc = y;
            return true;
        }
    }
    R.say(fmt("no ceiling - the sky (levels, percent of the floor under each: [%s]; together %.0f percent)", used.c_str(),
              100.0 * (double)ncov / (double)std::max(1LL, np)));
    return false;
}

// a 2D mask -> a few rectangles (i0, i1, k0, k1) covering it: the largest first, until only thin bits are left
std::vector<std::array<int, 4>> mask_rects(const B& M0, int n0, int n1, int min_cells) {
    int i0 = INT_MAX, i1 = -1, k0 = INT_MAX, k1 = -1;
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n1; k++)
            if (M0[(size_t)i * n1 + k]) {
                i0 = std::min(i0, i);
                i1 = std::max(i1, i);
                k0 = std::min(k0, k);
                k1 = std::max(k1, k);
            }
    std::vector<std::array<int, 4>> out;
    if (i1 < 0) return out;
    const int m0 = i1 - i0 + 1, m1 = k1 - k0 + 1;
    B M((size_t)m0 * m1, 0);
    for (int i = 0; i < m0; i++)
        for (int k = 0; k < m1; k++) M[(size_t)i * m1 + k] = M0[(size_t)(i + i0) * n1 + k + k0];
    std::vector<int> h((size_t)m1);
    std::vector<std::pair<int, int>> st;
    while (true) {
        long long ba = 0;
        int b0 = 0, b1 = 0, b2 = 0, b3 = 0;
        std::fill(h.begin(), h.end(), 0);
        for (int i = 0; i < m0; i++) {
            for (int k = 0; k < m1; k++) h[(size_t)k] = M[(size_t)i * m1 + k] ? h[(size_t)k] + 1 : 0;
            st.clear();
            for (int k = 0; k <= m1; k++) {
                const int hk = k < m1 ? h[(size_t)k] : 0;
                int start = k;
                while (!st.empty() && st.back().second >= hk) {
                    const int s0 = st.back().first, hh = st.back().second;
                    st.pop_back();
                    const long long a = (long long)hh * (k - s0);
                    if (a > ba) {
                        ba = a;
                        b0 = i - hh + 1;
                        b1 = i + 1;
                        b2 = s0;
                        b3 = k;
                    }
                    start = s0;
                }
                st.push_back({start, hk});
            }
        }
        if (ba < min_cells) break;
        out.push_back({b0 + i0, b1 + i0, b2 + k0, b3 + k0});
        for (int i = b0; i < b1; i++)
            for (int k = b2; k < b3; k++) M[(size_t)i * m1 + k] = 0;
    }
    return out;
}
std::vector<std::array<double, 4>> rects_xz(const Grid& g, const std::vector<std::array<int, 4>>& rs) {
    std::vector<std::array<double, 4>> out;
    for (const auto& r : rs) out.push_back({g.lo[0] + r[0] * S, g.lo[0] + r[1] * S, g.lo[2] + r[2] * S, g.lo[2] + r[3] * S});
    return out;
}

// each closed edge's wall rectangles (t0, t1 along the edge 0..1, y0, y1: from the story's floor up to its top), with openings
// where just outside the edge another story's free space is (a cliff under an upper terrace: the wall up to the terrace; a
// balcony's or a bridge's edge: no wall) - each opening is its box along the edge and up
void wall_spans(Outline& ol, const Grid& g, const B& Fall, const B& Fown) {
    const double yb = ol.y_floor, yt = ol.y_top;
    const int nh = std::max(0, (int)std::ceil((yt - (yb - S / 2)) / -S));
    std::vector<int> kj((size_t)nh);
    for (int h = 0; h < nh; h++) kj[(size_t)h] = g.vox(1, (yb - S / 2) + h * -S);
    for (Poly& p : ol.polys) {
        const std::vector<V2>& V = p.V;
        p.wall.clear();
        for (size_t i = 0; i < V.size(); i++) {
            const V2 a = V[i], b = V[(i + 1) % V.size()], t = b - a;
            const double L = len2(t);
            if (p.open[i] || L < 1e-6 || nh == 0) {
                p.wall.push_back({});
                continue;
            }
            const V2 n = {t.z / L, -t.x / L};
            const int ns = std::max(3, (int)std::ceil(L / (2 * S)));   // a sample every 100 mm
            B O((size_t)ns * nh, 0);
            for (int c = 0; c < ns; c++) {
                const V2 q = a + t * ((c + 0.5) / ns) + n * (OPEN_OUT * S);
                const int ki = g.vox(0, q.x), kk = g.vox(2, q.z);
                if (ki < 0 || ki >= g.n[0] || kk < 0 || kk >= g.n[2]) continue;
                for (int h = 0; h < nh; h++) {
                    if (kj[(size_t)h] < 0 || kj[(size_t)h] >= g.n[1]) continue;
                    const size_t l = g.lin(ki, kj[(size_t)h], kk);
                    O[(size_t)c * nh + h] = Fall[l] && !Fown[l];
                }
            }
            std::vector<int> lab;
            const int nl = label2(O, ns, nh, lab);
            std::vector<std::array<int, 4>> bx((size_t)nl, {INT_MAX, INT_MIN, INT_MAX, INT_MIN});
            for (int c = 0; c < ns; c++)
                for (int h = 0; h < nh; h++) {
                    const int l = lab[(size_t)c * nh + h];
                    if (!l) continue;
                    auto& e = bx[(size_t)l - 1];
                    e[0] = std::min(e[0], c);
                    e[1] = std::max(e[1], c + 1);
                    e[2] = std::min(e[2], h);
                    e[3] = std::max(e[3], h + 1);
                }
            std::vector<std::array<int, 4>> boxes;   // smaller openings are noise
            for (const auto& e : bx)
                if (e[1] - e[0] >= 3 && e[3] - e[2] >= 3) boxes.push_back(e);
            std::vector<int> cuts = {0, ns};
            for (const auto& e : boxes) {
                cuts.push_back(e[0]);
                cuts.push_back(e[1]);
            }
            std::sort(cuts.begin(), cuts.end());
            cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
            struct Rect {
                int c0, c1;
                std::vector<std::pair<double, double>> ys;
            };
            std::vector<Rect> rects;
            for (size_t q = 0; q + 1 < cuts.size(); q++) {
                const int c0 = cuts[q], c1 = cuts[q + 1];
                std::vector<uint8_t> op((size_t)nh + 1, 0);
                for (const auto& e : boxes)
                    if (e[0] < c1 && e[1] > c0)
                        for (int h = e[2]; h < e[3]; h++) op[(size_t)h] = 1;
                std::vector<std::pair<double, double>> ys;
                int h = 0;
                while (h < nh) {
                    if (op[(size_t)h]) {
                        h++;
                        continue;
                    }
                    int h2 = h;
                    while (!op[(size_t)h2 + 1] && h2 + 1 < nh) h2++;
                    ys.push_back({yb - h * S, h2 + 1 >= nh ? yt : yb - (h2 + 1) * S});
                    h = h2 + 1;
                }
                if (!rects.empty() && rects.back().c1 == c0 && rects.back().ys == ys)
                    rects.back().c1 = c1;
                else
                    rects.push_back({c0, c1, ys});
            }
            std::vector<std::array<double, 4>> w;
            for (const Rect& r : rects)
                for (const auto& y : r.ys) w.push_back({(double)r.c0 / ns, (double)r.c1 / ns, y.first, y.second});
            p.wall.push_back(w);
        }
    }
}

// a story's floor columns (the outline's mask), their floor voxels and the free space over them
bool story_space(Room& R, const std::vector<double>& lev, Space& sp) {
    const Grid& g = R.g;
    const int n0 = g.n[0], n2 = g.n[2];
    std::vector<int> ids;
    for (size_t t = 0; t < R.A.size(); t++) {
        if (!R.hz[t] || !(R.A[t] > 1e3)) continue;
        bool near = false;
        for (double y : lev) near = near || std::fabs(R.C[t].y - y) <= 300;
        if (near) ids.push_back((int)t);
    }
    if (ids.empty()) {
        R.say("no floor faces");
        return false;
    }
    B P, has;
    std::vector<int> jf2;
    bool any = floor_columns(R, ids, P, jf2, has);
    if (any) {
        any = false;
        for (uint8_t v : P) any = any || v;
    }
    if (!any) {
        R.say("no floor");
        return false;
    }
    B seeds2;
    std::vector<Vox> sv;
    seeds_of(R, lev, seeds2, sv);
    std::vector<int> lab2;
    const int nl = label2(P, n0, n2, lab2);
    std::vector<uint8_t> ks((size_t)nl + 1, 0);
    bool anyk = false;
    for (size_t c = 0; c < P.size(); c++)
        if (seeds2[c] && P[c] && lab2[c] > 0) {
            ks[(size_t)lab2[c]] = 1;
            anyk = true;
        }
    if (!anyk) {
        std::vector<long long> cnt((size_t)nl + 1, 0);
        for (int l : lab2) cnt[(size_t)l]++;
        int best = 1;
        for (int l = 1; l <= nl; l++)
            if (cnt[(size_t)l] > cnt[(size_t)best]) best = l;
        ks[(size_t)best] = 1;
    }
    for (size_t c = 0; c < P.size(); c++) P[c] = ks[(size_t)lab2[c]];
    if (sv.empty())
        for (int i = 0; i < n0; i++)
            for (int k = 0; k < n2; k++)
                if (P[g.col(i, k)]) sv.push_back({i, jf2[g.col(i, k)] - (int)pyround(1200 / S), k});
    long long np = 0, nfill = 0;
    for (size_t c = 0; c < P.size(); c++) {
        np += P[c];
        nfill += P[c] && !has[c];
    }
    R.say(fmt("outline: %.1f m2 of floor columns (%lld with no floor face, closed over)", (double)np * S * S / 1e6, nfill));
    B F;
    if (!free_space(R, P, jf2, sv, F)) {
        R.say("no free space");
        return false;
    }
    long long nf = 0;
    for (uint8_t v : F) nf += v;
    R.say(fmt("free space %.1f m3 (%.1f s)", (double)nf * S3 / 1e9, R.secs()));
    sp.lev = lev;
    sp.P = std::move(P);
    sp.jf2 = std::move(jf2);
    sp.F = std::move(F);
    return true;
}

Story story(Room& R, const Space& sp, const std::vector<const Space*>& others, bool first) {
    const Grid& g = R.g;
    const int n0 = g.n[0], n1 = g.n[1], n2 = g.n[2];
    const std::vector<double>& lev = sp.lev;
    const B& P = sp.P;
    const std::vector<int>& jf2 = sp.jf2;
    double yb = -1e300, ytl = 1e300;   // the story's floor (Y down: its lowest level) and its highest level
    for (double y : lev) {
        yb = std::max(yb, y);
        ytl = std::min(ytl, y);
    }
    Story out;
    out.sp = &sp;
    B Fo(g.size(), 0);
    for (const Space* o : others)
        for (size_t l = 0; l < g.size(); l++) Fo[l] = Fo[l] || o->F[l];
    double yc = 0;
    const bool has_c = ceiling_of(R, sp.F, P, jf2, lev, yc);
    const int jtop = g.vox(1, ytl - HMAX);
    const int jc = has_c ? g.vox(1, yc) : -10;
    const int j_lo = std::max(jtop, jc + 2);
    // the zone's top in each column: under an upper story's floor the zone ends on that floor (what stands on it is that story's;
    // the floor's slab and what is under it - this one's)
    std::vector<int> jz(g.cols(), j_lo);
    const int half = (int)(STORY_H / 2 / S);
    for (const Space* o : others)
        for (size_t c = 0; c < g.cols(); c++)
            if (o->P[c] && o->jf2[c] < jf2[c] - half) jz[c] = std::max(jz[c], o->jf2[c]);
    long long nzone = 0;
    for (size_t c = 0; c < g.cols(); c++) nzone += P[c] && jz[c] > j_lo;
    if (nzone) R.say(fmt("zone under an upper story's floor: %.1f m2", (double)nzone * S * S / 1e6));
    // the outline
    std::vector<Poly> polys = build_outline(R, P);
    for (const Poly& p : polys) {
        std::string s = "  corners:";
        for (size_t i = 0; i < p.V.size(); i++) s += fmt(" (%.0f %.0f)%s", p.V[i].x, p.V[i].z, p.open[i] ? "-" : "");
        R.say(s);
        int nopen = 0;
        for (uint8_t o : p.open) nopen += o;
        R.say(fmt("outline polygon: %d corners, %d of %d edges on the room's walls, %d open", (int)p.V.size(), p.snapped, p.lines, nopen));
    }
    // things: what stands on that floor, away from the outline's walls, under the zone's top; no story's free space
    const B Per = erode_sq(P, n0, n2, EDGE_IN);
    B Sol(g.size(), 0);
    long long nsol = 0;
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n2; k++) {
            const size_t c = g.col(i, k);
            if (!Per[c]) continue;
            for (int j = std::max(0, jz[c]); j <= jf2[c] - 2 && j < n1; j++) {
                const size_t l = g.lin(i, j, k);
                if (!sp.F[l] && !Fo[l]) {
                    Sol[l] = 1;
                    nsol++;
                }
            }
        }
    R.say(fmt("solid over the floor in the zone: %.2f m3", (double)nsol * S3 / 1e9));
    // what stands on the floor, column by column: the stack from the floor up (a gap under it up to UNDER, gaps in it up to GAPV
    // are its own) - a heightfield; neighbouring columns of about the same height make one thing
    std::vector<int> Hj(g.cols(), -1);
    B Stack(g.size(), 0);
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n2; k++) {
            const size_t c = g.col(i, k);
            int top = -1, j0 = -1;
            for (int j = n1 - 1; j >= 0; j--) {
                if (!Sol[g.lin(i, j, k)]) continue;
                if (j0 < 0) {
                    j0 = j;
                    if ((jf2[c] - j0) * S > UNDER) break;
                    top = j;
                    continue;
                }
                if ((top - j) * S > GAPV) break;
                top = j;
            }
            if (j0 < 0 || top < 0) continue;
            Hj[c] = top;
            for (int j = top; j < jf2[c] && j < n1; j++) Stack[g.lin(i, j, k)] = 1;
        }
    B F = sp.F;
    for (size_t l = 0; l < g.size(); l++)
        if (Stack[l]) F[l] = 0;
    // raised floors (a ledge, a platform): each stands on the story's floor as a thing, its top walkable
    const int jb = g.vox(1, yb);
    B raised(g.cols(), 0), walk0(g.cols(), 0);
    std::vector<int> Hp(g.cols(), -1);
    long long nraised = 0;
    for (size_t c = 0; c < g.cols(); c++) {
        raised[c] = Per[c] && (jb - jf2[c]) * S >= RAISE_MIN;
        if (raised[c]) {
            Hp[c] = jf2[c];
            nraised++;
        }
        walk0[c] = P[c] && Hj[c] < 0 && !R.blocked[c];
    }
    const B walk2 = open2d(walk0, n0, n2, WALK_R);
    long long nwalk = 0;
    for (uint8_t v : walk2) nwalk += v;
    R.say(fmt("walkable floor %.1f m2, raised floors %.1f m2", (double)nwalk * S * S / 1e6, (double)nraised * S * S / 1e6));
    std::vector<float> Fw(g.size(), 0.0f);
    {
        const B Fc = erode_cross3(F, n0, n1, n2, CAM_R);
        long long nfc = 0, nfr = 0;
        for (int i = 0; i < n0; i++)
            for (int k = 0; k < n2; k++) {
                const size_t c = g.col(i, k);
                const float w = walk2[c] ? 1.0f : OVER_THINGS;
                for (int j = 0; j < n1; j++) {
                    const size_t l = g.lin(i, j, k);
                    nfr += F[l];
                    if (!Fc[l]) continue;
                    nfc++;
                    float v = 1.0f * w;
                    if ((jf2[c] - j) * S > HIGH_H) v *= HIGH_W;
                    if ((jf2[c] - j) * S < LOW_H) v *= LOW_W;
                    Fw[l] = v;
                }
            }
        R.say(fmt("free space the camera centre can be in: %.1f of %.1f m3", (double)nfc * S3 / 1e9, (double)nfr * S3 / 1e9));
    }
    if (!others.empty()) {   // another story's free space counts fully; the void outside the floor a little
        const B FoE = erode_cross3(Fo, n0, n1, n2, CAM_R);
        for (size_t l = 0; l < g.size(); l++)
            if (FoE[l]) Fw[l] = std::max(Fw[l], 1.0f);
    }
    for (int i = 0; i < n0; i++)
        for (int k = 0; k < n2; k++) {
            const size_t c = g.col(i, k);
            if (P[c]) continue;
            for (int j = 0; j < n1; j++) {
                const size_t l = g.lin(i, j, k);
                if (!R.Fall[l]) Fw[l] = VOID_W;
            }
        }
    std::vector<int> reg;
    const int nr = height_regions(Hj, n0, n2, reg);
    std::vector<uint8_t> present((size_t)nr + 1, 0);
    for (int r : reg) present[(size_t)r] = 1;
    std::vector<int> regions;
    for (int r = 1; r <= nr; r++)
        if (present[(size_t)r]) regions.push_back(r);
    long long nstack = 0, nhang = 0;
    for (size_t l = 0; l < g.size(); l++) {
        nstack += Stack[l];
        nhang += Sol[l] && !Stack[l];
    }
    R.say(fmt("standing on the floor: %.2f m3 in %d things from above; hanging: %.2f m3", (double)nstack * S3 / 1e9, (int)regions.size(),
              (double)nhang * S3 / 1e9));
    Fitter FT;
    FT.init(R);
    FT.F = &Fw;
    FT.Fr1 = &F;
    FT.Fr2 = others.empty() ? nullptr : &Fo;
    FT.jf2 = &jf2;
    FT.jz = &jz;
    FT.j_lo = j_lo;
    std::vector<Shape> shapes;
    std::vector<long long> dropped;
    {
        std::vector<std::vector<Vox>> byreg((size_t)nr + 1);
        for (int i = 0; i < n0; i++)
            for (int j = 0; j < n1; j++)
                for (int k = 0; k < n2; k++)
                    if (Stack[g.lin(i, j, k)]) byreg[(size_t)reg[g.col(i, k)]].push_back({i, j, k});
        for (int r : regions) {
            const std::vector<Vox>& vox = byreg[(size_t)r];
            if (vox.empty()) continue;
            int hmax = INT_MIN;
            for (const Vox& v : vox) hmax = std::max(hmax, jf2[g.col(v[0], v[2])] - v[1]);
            const double hgt = (double)hmax * S, vol = (double)vox.size() * S3;
            if (vol < MIN_VOL || (hgt < LOW_DROP_H && vol < LOW_DROP_V)) {
                dropped.push_back((long long)vox.size());
                continue;
            }
            const std::vector<Shape> o = fit_thing(FT, vox, 0);
            shapes.insert(shapes.end(), o.begin(), o.end());
        }
    }
    int nplat = 0;
    if (nraised) {
        std::vector<int> regp;
        const int nrp = height_regions(Hp, n0, n2, regp);
        std::vector<std::vector<Vox>> byreg((size_t)nrp + 1);
        for (int i = 0; i < n0; i++)
            for (int j = 0; j < n1; j++)
                for (int k = 0; k < n2; k++) {
                    const size_t c = g.col(i, k);
                    if (raised[c] && j >= jf2[c] && j < jb) byreg[(size_t)regp[c]].push_back({i, j, k});
                }
        for (int r = 1; r <= nrp; r++) {
            const std::vector<Vox>& vox = byreg[(size_t)r];
            bool present_r = false;
            for (int q : regp) present_r = present_r || q == r;
            if (!present_r) continue;
            if ((double)vox.size() * S3 < MIN_VOL) {
                dropped.push_back((long long)vox.size());
                continue;
            }
            nplat++;
            const std::vector<Shape> o = fit_thing(FT, vox, 0);
            shapes.insert(shapes.end(), o.begin(), o.end());
        }
    }
    // what hangs (over a gap from the floor's stack): parts closer than GAP are one thing
    int nt = 0;
    {
        B Hg(g.size(), 0);
        for (size_t l = 0; l < g.size(); l++) Hg[l] = Sol[l] && !Stack[l];
        const int r = std::max(1, (int)pyround(GAP / S / 2));
        B dil = Hg;
        for (int q = 0; q < r; q++) dil = dilate_cross3(dil, n0, n1, n2);
        std::vector<int> tl;
        nt = label3(dil, n0, n1, n2, true, tl);
        std::vector<std::vector<Vox>> byl((size_t)nt + 1);
        for (int i = 0; i < n0; i++)
            for (int j = 0; j < n1; j++)
                for (int k = 0; k < n2; k++) {
                    const size_t l = g.lin(i, j, k);
                    if (Hg[l]) byl[(size_t)tl[l]].push_back({i, j, k});
                }
        for (int li = 1; li <= nt; li++) {
            const std::vector<Vox>& vox = byl[(size_t)li];
            if (vox.empty()) continue;
            if ((double)vox.size() * S3 < std::max(MIN_VOL, HANG_DROP)) {
                dropped.push_back((long long)vox.size());
                continue;
            }
            const std::vector<Shape> o = fit_thing(FT, vox, 0);
            shapes.insert(shapes.end(), o.begin(), o.end());
        }
    }
    long long ndrop = 0;
    for (long long d : dropped) ndrop += d;
    R.say(fmt("%d things (%d raised floors) -> %d shapes (%d small ones dropped, %.1f l), %.1f s", (int)regions.size() + nplat + nt, nplat,
              (int)shapes.size(), (int)dropped.size(), (double)ndrop * S3 / 1e6, R.secs()));
    const int n0_ = (int)shapes.size();
    shapes = join_shapes(FT, shapes);
    R.say(fmt("joined %d -> %d, %.1f s", n0_, (int)shapes.size(), R.secs()));
    {
        std::vector<std::vector<V3>> vin(shapes.size());
        for (size_t q = 0; q < shapes.size(); q++) FT.box_voxels(shapes[q].planes, nullptr, &vin[q]);
        std::vector<size_t> order(shapes.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return vin[a].size() < vin[b].size(); });
        std::vector<uint8_t> gone(shapes.size(), 0);
        int ngone = 0;
        for (size_t b : order) {
            if (vin[b].empty()) {
                gone[b] = 1;
                ngone++;
                continue;
            }
            for (size_t a = 0; a < shapes.size(); a++) {
                if (a == b || gone[a] || vin[a].size() < vin[b].size()) continue;
                size_t in = 0;
                for (const V3& c : vin[b]) in += inside(c, shapes[a].planes);
                if ((double)in / (double)vin[b].size() >= 0.9) {
                    gone[b] = 1;
                    ngone++;
                    break;
                }
            }
        }
        if (ngone) R.say(fmt("%d shapes inside others - gone", ngone));
        std::vector<Shape> keep;
        for (size_t q = 0; q < shapes.size(); q++)
            if (!gone[q]) keep.push_back(std::move(shapes[q]));
        shapes = std::move(keep);
    }
    const double ytop = has_c ? yc : ytl - HMAX - 300.0;
    for (Shape& s : shapes) {
        int jmax = INT_MIN, jzs = INT_MIN;
        for (const Vox& v : s.vox) {
            jmax = std::max(jmax, jf2[g.col(v[0], v[2])]);
            jzs = std::max(jzs, jz[g.col(v[0], v[2])]);
        }
        const double ys = g.lo[1] + (jmax + 0.5) * S;
        double yfl = lev[0];
        for (double y : lev)
            if (std::fabs(y - ys) < std::fabs(yfl - ys)) yfl = y;
        reach(s, P, g, yfl, jzs > j_lo ? g.lo[1] + jzs * S : ytop);   // a hanging thing up to the ceiling, not into an upper story
        clip_box(s, polys);
    }
    // the free space the shapes eat (each with its own cover)
    double eat = 0;
    for (Shape& s : shapes) {
        FT.set_cover(s.vox);
        std::vector<Vox> ijk;
        s.eaten_final = 0;
        if (FT.box_voxels(s.planes, &ijk, nullptr))
            for (const Vox& v : ijk)
                if (!FT.covered(v)) s.eaten_final += Fw[g.lin(v)];
        eat += s.eaten_final;
    }
    R.say(fmt("free space eaten (weighted): %.1f l", eat * S3 / 1e6));
    // an upper story's floor: where no other story's free space is right under it (a bridge's deck over a lower story is that
    // story's shape); a ceiling with openings to an upper story: round them
    Outline& OL = out.ol;
    if (!first) {
        B OB(g.cols(), 0), M(g.cols(), 0);
        long long nob = 0;
        for (int i = 0; i < n0; i++)
            for (int k = 0; k < n2; k++) {
                const size_t c = g.col(i, k);
                for (const Space* o : others)
                    for (int j = jb + 1; j < jb + 5 && j < n1; j++)
                        if (j >= 0 && o->F[g.lin(i, j, k)]) OB[c] = 1;
                M[c] = P[c] && !OB[c];
                nob += P[c] && OB[c];
            }
        OL.fr = true;
        OL.floor_rects = rects_xz(g, mask_rects(open2d(M, n0, n2, 2), n0, n2, 100));
        R.say(fmt("floor: %d rectangles, %.1f m2 over another story left open", (int)OL.floor_rects.size(), (double)nob * S * S / 1e6));
    }
    if (has_c && !others.empty()) {
        B CA(g.cols(), 0), M(g.cols(), 0);
        long long nca = 0;
        for (int i = 0; i < n0; i++)
            for (int k = 0; k < n2; k++) {
                const size_t c = g.col(i, k);
                for (const Space* o : others)
                    for (int j = std::max(0, jc - 4); j < std::max(0, jc) && j < n1; j++)
                        if (o->F[g.lin(i, j, k)]) CA[c] = 1;
                M[c] = P[c] && !CA[c];
                nca += P[c] && CA[c];
            }
        if ((double)nca * S * S > 0.5e6) {
            OL.cr = true;
            OL.ceil_rects = rects_xz(g, mask_rects(open2d(M, n0, n2, 2), n0, n2, 100));
            R.say(fmt("ceiling: %d rectangles round %.1f m2 open to an upper story", (int)OL.ceil_rects.size(), (double)nca * S * S / 1e6));
        }
    }
    OL.polys = std::move(polys);
    OL.y_floor = yb;
    OL.y_top = has_c ? yc : R.y_sky;
    OL.ceiling = has_c;
    OL.first = first;
    out.shapes = std::move(shapes);
    return out;
}

// the walls' rectangles; the floor (the lowest story's: the outline's box; an upper one's: rectangles where no other story's free
// space is right under it); the ceiling (the box, or rectangles round the openings to an upper story)
std::vector<std::vector<V3>> outline_faces(const Outline& OL) {
    std::vector<std::vector<V3>> fs;
    const double yb = OL.y_floor, yt = OL.y_top;
    auto P3 = [](const V2& p, double y) { return V3{p.x, y, p.z}; };
    auto R4 = [](double x0, double x1, double z0, double z1) { return std::vector<V2>{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}; };
    for (const Poly& poly : OL.polys) {
        const std::vector<V2>& V = poly.V;
        for (size_t i = 0; i < V.size(); i++) {
            const V2 a = V[i], b = V[(i + 1) % V.size()];
            const std::vector<std::array<double, 4>> full = {{0.0, 1.0, yb, yt}};
            const std::vector<std::array<double, 4>>& ws = i < poly.wall.size() ? poly.wall[i] : full;
            for (const auto& w : ws) {
                const V2 pa = a + (b - a) * w[0], pb = a + (b - a) * w[1];
                fs.push_back({P3(pa, w[2]), P3(pb, w[2]), P3(pb, w[3]), P3(pa, w[3])});
            }
        }
        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (const V2& v : V) {
            x0 = std::min(x0, v.x);
            x1 = std::max(x1, v.x);
            z0 = std::min(z0, v.z);
            z1 = std::max(z1, v.z);
        }
        if (V.empty()) continue;
        if (OL.first) {
            std::vector<V3> f;
            for (const V2& p : R4(x0, x1, z0, z1)) f.push_back(P3(p, yb));
            fs.push_back(f);
        }
        if (OL.ceiling && !OL.cr) {
            std::vector<V2> r = R4(x0, x1, z0, z1);
            std::reverse(r.begin(), r.end());
            std::vector<V3> f;
            for (const V2& p : r) f.push_back(P3(p, yt));
            fs.push_back(f);
        }
    }
    for (const auto& r : OL.floor_rects) {
        std::vector<V3> f;
        for (const V2& p : R4(r[0], r[1], r[2], r[3])) f.push_back(P3(p, yb));
        fs.push_back(f);
    }
    for (const auto& r : OL.ceil_rects) {
        std::vector<V2> q = R4(r[0], r[1], r[2], r[3]);
        std::reverse(q.begin(), q.end());
        std::vector<V3> f;
        for (const V2& p : q) f.push_back(P3(p, yt));
        fs.push_back(f);
    }
    return fs;
}

// (S86, the studio: a story's floor may be a piece the script shows at times - ST201's lower one) the pieces a shape holds alone:
// the triangles through its thing's voxels by their tags, the story's own floor and ceiling (flat, within 2 voxels of a level of
// it or of its ceiling) left out - the outline holds them. The room's own ones over a tenth, or more than 8 pieces - none (always on)
std::vector<uint32_t> shape_groups(const Room& R, const Story& st, const Shape& s, const std::vector<uint32_t>& tags) {
    std::vector<size_t> lv;
    lv.reserve(s.vox.size());
    for (const Vox& v : s.vox) lv.push_back(R.g.lin(v));
    std::sort(lv.begin(), lv.end());
    lv.erase(std::unique(lv.begin(), lv.end()), lv.end());
    std::map<uint32_t, long long> by;
    long long own = 0, all = 0;
    for (size_t l : lv) {
        auto it = std::lower_bound(R.TV.begin(), R.TV.end(), std::make_pair((int64_t)l, INT_MIN));
        for (; it != R.TV.end() && it->first == (int64_t)l; ++it) {
            const size_t t = (size_t)it->second;
            if (R.hz[t]) {
                bool flat = st.ol.ceiling && std::fabs(R.C[t].y - st.ol.y_top) <= 2 * S;
                for (double y : st.sp->lev) flat = flat || std::fabs(R.C[t].y - y) <= 2 * S;
                if (flat) continue;
            }
            const uint32_t a = t < tags.size() ? tags[t] : 0;
            all++;
            if (a) by[a]++;
            else own++;
        }
    }
    std::vector<uint32_t> gr;
    if (by.empty() || own * 10 > all || by.size() > 8) return gr;
    for (const auto& kv : by) gr.push_back(kv.first);
    return gr;
}

}  // namespace

bool ca_auto(const std::vector<float>& tris, const std::vector<CaFloor>& floors, const std::vector<CaWall>& walls, std::vector<CaPart>& out,
             CaAutoReport* rep, std::string* err, const std::vector<uint32_t>* tags) {
    out.clear();
    Room R;
    R.t0 = std::chrono::steady_clock::now();
    R.floors = floors;
    auto fail = [&](const std::string& why) {
        if (err) *err = why;
        if (rep) rep->log = R.L;
        return false;
    };
    const size_t nt = tris.size() / 9;
    if (nt == 0) return fail("the room has no faces");
    std::vector<V3> T0(nt * 3);
    for (size_t q = 0; q < nt * 3; q++) T0[q] = {tris[3 * q], tris[3 * q + 1], tris[3 * q + 2]};
    const double yaw = room_yaw(T0), cy = std::cos(yaw), sy = std::sin(yaw);
    R.T.resize(T0.size());
    for (size_t q = 0; q < T0.size(); q++) R.T[q] = {cy * T0[q].x + sy * T0[q].z, T0[q].y, -sy * T0[q].x + cy * T0[q].z};
    R.N.resize(nt);
    R.C.resize(nt);
    R.A.resize(nt);
    R.hz.resize(nt);
    for (size_t t = 0; t < nt; t++) {
        const V3 c = cross(R.T[3 * t + 1] - R.T[3 * t], R.T[3 * t + 2] - R.T[3 * t]);
        R.A[t] = norm(c) / 2;
        R.N[t] = c / std::max(2 * R.A[t], 1e-9);
        R.C[t] = (R.T[3 * t] + R.T[3 * t + 1] + R.T[3 * t + 2]) / 3.0;
        R.hz[t] = std::fabs(R.N[t].y) > 0.95;
    }
    R.say(fmt("yaw %.2f deg, %d triangles", yaw * 180.0 / kPi, (int)nt));
    std::vector<double> levels;
    if (!floors.empty()) {
        for (const CaFloor& f : floors) levels.push_back(f.y);
        std::sort(levels.begin(), levels.end());
        levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
    } else {   // no DAT: the most floor at one height
        std::map<double, double> lv;
        for (size_t t = 0; t < nt; t++)
            if (R.hz[t]) lv[pyround(R.C[t].y / 10) * 10] += R.A[t];
        double best = -1, by = 0;
        for (const auto& kv : lv)
            if (kv.second > best) {
                best = kv.second;
                by = kv.first;
            }
        if (best < 0) return fail("the room has no floor faces");
        levels = {by};
    }
    const std::vector<std::vector<double>> stories = stories_of(levels);
    double dom[4] = {1e300, -1e300, 1e300, -1e300};
    for (size_t t = 0; t < nt; t++) {
        if (!R.hz[t] || !(R.A[t] > 1e3)) continue;
        bool near = false;
        for (double y : levels) near = near || std::fabs(R.C[t].y - y) <= 300;
        if (!near) continue;
        for (int q = 0; q < 3; q++) {
            const V3& p = R.T[3 * t + q];
            dom[0] = std::min(dom[0], p.x);
            dom[1] = std::max(dom[1], p.x);
            dom[2] = std::min(dom[2], p.z);
            dom[3] = std::max(dom[3], p.z);
        }
    }
    if (dom[0] > dom[1]) return fail("no floor faces at the walkable levels");
    bool clipped[4] = {false, false, false, false};
    if (!floors.empty()) {
        double lim[4] = {1e300, -1e300, 1e300, -1e300};
        for (const CaFloor& f : floors)
            for (float x : {f.x0, f.x1})
                for (float z : {f.z0, f.z1}) {
                    const double rx = cy * x + sy * z, rz = -sy * x + cy * z;
                    lim[0] = std::min(lim[0], rx);
                    lim[1] = std::max(lim[1], rx);
                    lim[2] = std::min(lim[2], rz);
                    lim[3] = std::max(lim[3], rz);
                }
        lim[0] -= REACH;
        lim[1] += REACH;
        lim[2] -= REACH;
        lim[3] += REACH;
        for (int q = 0; q < 4; q++)
            if ((q % 2 == 0 && lim[q] > dom[q]) || (q % 2 == 1 && lim[q] < dom[q])) {
                dom[q] = lim[q];
                clipped[q] = true;
            }
    }
    double ymin = 1e300;
    for (const V3& p : R.T) ymin = std::min(ymin, p.y);
    const double lvmin = *std::min_element(levels.begin(), levels.end()), lvmax = *std::max_element(levels.begin(), levels.end());
    const double ylo = std::max(lvmin - 8000.0, ymin);
    const double lo[3] = {dom[0] - 2 * S, ylo - 2 * S, dom[2] - 2 * S}, hi[3] = {dom[1] + 2 * S, lvmax + 600.0 + 2 * S, dom[3] + 2 * S};
    Grid& g = R.g;
    for (int a = 0; a < 3; a++) {
        g.lo[a] = lo[a];
        g.n[a] = (int)std::ceil((hi[a] - lo[a]) / S);
    }
    if ((double)g.n[0] * g.n[1] * g.n[2] > 120.0e6) return fail(fmt("the room is too big for 50 mm voxels (%d x %d x %d)", g.n[0], g.n[1], g.n[2]));
    for (int q = 0; q < 4; q++) {
        R.dom[q] = dom[q];
        R.clipped[q] = clipped[q];
    }
    {
        std::string ls, ss;
        for (double y : levels) ls += fmt("%s%.1f", ls.empty() ? "" : ", ", y);
        for (const auto& st : stories) {
            std::string s1;
            for (double y : st) s1 += fmt("%s%.1f", s1.empty() ? "" : ", ", y);
            ss += fmt("%s[%s]", ss.empty() ? "" : ", ", s1.c_str());
        }
        R.say(fmt("levels [%s] -> stories [%s]; the room from above x %.0f..%.0f z %.0f..%.0f, clipped [%d %d %d %d]; grid [%d %d %d]", ls.c_str(),
                  ss.c_str(), dom[0], dom[1], dom[2], dom[3], clipped[0], clipped[1], clipped[2], clipped[3], g.n[0], g.n[1], g.n[2]));
    }
    {
        std::vector<int> all(nt);
        std::iota(all.begin(), all.end(), 0);
        std::vector<size_t> lins;
        voxelize(g, R.T, all, &lins, &R.TV);
        R.surf.assign(g.size(), 0);
        for (size_t l : lins) R.surf[l] = 1;
        std::sort(R.TV.begin(), R.TV.end());
    }
    R.pl.build(R.T);
    R.D2.assign(g.cols(), 0);
    R.blocked.assign(g.cols(), 0);
    R.bx.assign(g.cols(), 0);
    R.bz.assign(g.cols(), 0);
    for (int i = 0; i < g.n[0]; i++)
        for (int k = 0; k < g.n[2]; k++) {
            const size_t c = g.col(i, k);
            const double x = g.cen(0, i), z = g.cen(2, k);
            R.D2[c] = x >= dom[0] - 1 && x <= dom[1] + 1 && z >= dom[2] - 1 && z <= dom[3] + 1;
            R.bx[c] = cy * x - sy * z;
            R.bz[c] = sy * x + cy * z;
            for (const CaWall& w : walls)   // the actors' walls: Regina is never there
                if (w.type == 0 && R.bx[c] >= w.x0 && R.bx[c] <= w.x1 && R.bz[c] >= w.z0 && R.bz[c] <= w.z1) R.blocked[c] = 1;
        }
    // every story's floor columns and free space first: a story's shapes must not eat another story's free space
    std::vector<Space> sps;
    sps.reserve(stories.size());
    for (size_t si = 0; si < stories.size(); si++) {
        std::string s1;
        for (double y : stories[si]) s1 += fmt("%s%.1f", s1.empty() ? "" : ", ", y);
        R.say(fmt("---- story %d: levels [%s]", (int)si + 1, s1.c_str()));
        Space sp;
        if (story_space(R, stories[si], sp)) sps.push_back(std::move(sp));
    }
    if (sps.empty()) return fail("no story with a floor and free space over it");
    R.Fall.assign(g.size(), 0);
    for (const Space& sp : sps)
        for (size_t l = 0; l < g.size(); l++) R.Fall[l] = R.Fall[l] || sp.F[l];
    R.y_sky = lvmin - SKY_WALL;   // with no ceiling every story's walls go this high (the highest story's top)
    std::vector<Story> res;
    for (size_t si = 0; si < sps.size(); si++) {
        R.say(fmt("---- story %d: shapes", (int)si + 1));
        std::vector<const Space*> others;
        for (size_t q = 0; q < sps.size(); q++)
            if (q != si) others.push_back(&sps[q]);
        res.push_back(story(R, sps[si], others, res.empty()));
    }
    // the walls: none where, just outside an edge, another story's free space goes on
    for (size_t si = 0; si < res.size(); si++) {
        Outline& OL = res[si].ol;
        wall_spans(OL, g, R.Fall, res[si].sp->F);
        for (const Poly& p : OL.polys) {
            std::string s = fmt("story %d walls (full %.0f..%.0f, or t0-t1:y0..y1 along the edge):", (int)si + 1, OL.y_floor, OL.y_top);
            for (const auto& w : p.wall) {
                if (w.empty())
                    s += " -";
                else if (w.size() == 1 && w[0][0] == 0.0 && w[0][1] == 1.0 && w[0][2] == OL.y_floor && w[0][3] == OL.y_top)
                    s += " full";
                else {
                    s += " [";
                    for (size_t q = 0; q < w.size(); q++) s += fmt("%s%.2f-%.2f:%.0f..%.0f", q ? " " : "", w[q][0], w[q][1], w[q][2], w[q][3]);
                    s += "]";
                }
            }
            R.say(s);
        }
    }
    R.say(fmt("done in %.1f s", R.secs()));
    // the parts, back in the game's frame
    auto unrot = [&](const V3& p) { return std::array<float, 3>{(float)(cy * p.x - sy * p.z), (float)p.y, (float)(sy * p.x + cy * p.z)}; };
    int k = 0, nfaces = 0, nshapes = 0;
    for (size_t si = 0; si < res.size(); si++) {
        CaPart op;
        op.name = si == 0 ? std::string("auto shape outline") : fmt("auto shape outline %d", (int)si + 1);
        for (const auto& f : outline_faces(res[si].ol)) {
            std::vector<std::array<float, 3>> q;
            for (const V3& p : f) q.push_back(unrot(p));
            op.faces.push_back(q);
        }
        nfaces += (int)op.faces.size();
        out.push_back(std::move(op));
        for (const Shape& s : res[si].shapes) {
            CaPart sp;
            sp.name = fmt("auto shape %d", ++k);
            double mn[3] = {1e300, 1e300, 1e300}, mx[3] = {-1e300, -1e300, -1e300};
            for (const Face& f : poly_from_planes(s.planes)) {
                std::vector<std::array<float, 3>> q;
                for (const V3& p : f.p) {
                    q.push_back(unrot(p));
                    for (int a = 0; a < 3; a++) {
                        mn[a] = std::min(mn[a], (double)q.back()[(size_t)a]);
                        mx[a] = std::max(mx[a], (double)q.back()[(size_t)a]);
                    }
                }
                sp.faces.push_back(q);
            }
            nfaces += (int)sp.faces.size();
            nshapes++;
            R.say(fmt("%2d  x %6.0f..%6.0f  z %6.0f..%6.0f  y %5.0f..%5.0f  st %d planes %d cuts %d yaw %.1f floor %d hang %d thing_l %.1f eaten_l %.1f vol_l %.1f",
                      k, mn[0], mx[0], mn[2], mx[2], mx[1], mn[1], (int)si + 1, (int)s.planes.size(), s.cuts, s.yaw * 180.0 / kPi, (int)s.on_floor,
                      (int)s.hanging, (double)s.vox.size() * S3 / 1e6, s.eaten_final * S3 / 1e6, (double)s.vol * S3 / 1e6));
            if (tags) {
                sp.groups = shape_groups(R, res[si], s, *tags);
                if (!sp.groups.empty()) {
                    std::string gs;
                    for (uint32_t a : sp.groups) gs += fmt(" %06X", (unsigned)a);
                    R.say(fmt("    of pieces alone - on while the game shows one of:%s", gs.c_str()));
                }
            }
            out.push_back(std::move(sp));
        }
    }
    R.say(fmt("parts %d, faces %d", (int)out.size(), nfaces));
    if (rep) {
        rep->yaw = (float)yaw;
        rep->stories = (int)res.size();
        rep->sky = 0;
        for (const Story& st : res) rep->sky += st.ol.ceiling ? 0 : 1;
        rep->shapes = nshapes;
        rep->faces = nfaces;
        rep->log = R.L;
    }
    return true;
}

// ---------------------------------------------------------------- 21.11.2026 (S89): an edge's chamfer, an object's shape
namespace {
double hull_volume(const std::vector<Face>& fs, const std::vector<Plane>& pl) {   // (1/3) the sum of d x area
    double v = 0;
    for (const Face& f : fs) {
        V3 s{0, 0, 0};
        for (size_t i = 0; i < f.p.size(); i++) s = s + cross(f.p[i], f.p[(i + 1) % f.p.size()]);
        v += pl[(size_t)f.plane].d * 0.5 * dot(s, pl[(size_t)f.plane].n);
    }
    return v / 3.0;
}
std::vector<std::vector<std::array<float, 3>>> hull_faces(const std::vector<Face>& fs) {
    std::vector<std::vector<std::array<float, 3>>> out;
    for (const Face& f : fs) {
        std::vector<std::array<float, 3>> q;
        for (const V3& p : f.p) q.push_back({(float)p.x, (float)p.y, (float)p.z});
        out.push_back(q);
    }
    return out;
}
}  // namespace

bool ca_chamfer(const std::vector<std::vector<std::array<float, 3>>>& faces, const std::vector<CaEdgeAt>& edges, float size,
                std::vector<std::vector<std::array<float, 3>>>& out, int* done, std::string* why) {
    out.clear();
    if (done) *done = 0;
    auto fail = [&](const char* s) {
        out.clear();
        if (why) *why = s;
        return false;
    };
    if (!(size > 0)) return fail("the size is not over 0");
    std::vector<V3> vp;   // the corners, one vertex each place (within 0.05 mm)
    auto vid = [&](const std::array<float, 3>& q) {
        const V3 p{q[0], q[1], q[2]};
        for (size_t i = 0; i < vp.size(); i++)
            if (norm(vp[i] - p) <= 0.05) return (int)i;
        vp.push_back(p);
        return (int)vp.size() - 1;
    };
    std::vector<std::vector<int>> F;
    for (const auto& f : faces) {
        std::vector<int> c;
        for (const auto& q : f) {
            const int v = vid(q);
            if (c.empty() || c.back() != v) c.push_back(v);
        }
        while (c.size() > 1 && c.front() == c.back()) c.pop_back();
        if (c.size() >= 3) F.push_back(c);
    }
    if (F.size() < 4) return fail("not a closed shape");
    std::map<std::pair<int, int>, std::vector<int>> side;   // each side (its lower vertex first) - its faces
    for (size_t f = 0; f < F.size(); f++)
        for (size_t k = 0; k < F[f].size(); k++) {
            const int a = F[f][k], b = F[f][(k + 1) % F[f].size()];
            side[{std::min(a, b), std::max(a, b)}].push_back((int)f);
        }
    for (const auto& kv : side)
        if (kv.second.size() != 2) return fail("not a closed shape: a side of one face, or of three");
    V3 mid{0, 0, 0};
    for (const V3& p : vp) mid = mid + p;
    mid = mid / (double)vp.size();
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (const V3& p : vp) {
        const double c[3] = {p.x, p.y, p.z};
        for (int a = 0; a < 3; a++) {
            lo[a] = std::min(lo[a], c[a]);
            hi[a] = std::max(hi[a], c[a]);
        }
    }
    std::vector<Plane> fpl(F.size());   // each face's plane, outward; the shape on the inner side of each (convex)
    std::vector<V3> fmid(F.size());
    for (size_t f = 0; f < F.size(); f++) {
        V3 n{0, 0, 0}, c{0, 0, 0};
        for (size_t k = 0; k < F[f].size(); k++) {
            n = n + cross(vp[(size_t)F[f][k]], vp[(size_t)F[f][(k + 1) % F[f].size()]]);
            c = c + vp[(size_t)F[f][k]];
        }
        const double len = norm(n);
        if (len < 2.0) return fail("a face of no area");
        n = n / len;
        c = c / (double)F[f].size();
        double d = dot(n, c);
        if (dot(n, mid) > d) {
            n = -n;
            d = -d;
        }
        for (int v : F[f])
            if (std::fabs(dot(n, vp[(size_t)v]) - d) > 2.0) return fail("a face is bent off its plane");
        for (const V3& p : vp)
            if (dot(n, p) > d + 2.0) return fail("not convex");
        fpl[f] = {n, d};
        fmid[f] = c;
    }
    std::vector<Plane> pl;
    for (const Plane& p : fpl) {
        bool dup = false;
        for (const Plane& q : pl) dup = dup || (dot(p.n, q.n) > std::cos(rad(0.5)) && std::fabs(p.d - q.d) <= 1.0);
        if (!dup) pl.push_back(p);
    }
    const size_t own = pl.size();
    auto near_v = [&](const std::array<float, 3>& q) {
        const V3 p{q[0], q[1], q[2]};
        int best = -1;
        double bd = 0.5;
        for (size_t i = 0; i < vp.size(); i++)
            if (norm(vp[i] - p) <= bd) {
                bd = norm(vp[i] - p);
                best = (int)i;
            }
        return best;
    };
    int n_done = 0;
    for (const CaEdgeAt& e : edges) {
        const int a = near_v(e.a), b = near_v(e.b);
        if (a < 0 || b < 0 || a == b) continue;
        const auto it = side.find({std::min(a, b), std::max(a, b)});
        if (it == side.end()) continue;
        const int f1 = it->second[0], f2 = it->second[1];
        const Plane& p1 = fpl[(size_t)f1];
        const Plane& p2 = fpl[(size_t)f2];
        if (dot(p1.n, p2.n) > std::cos(rad(10.0))) continue;   // flat there
        const V3 A = vp[(size_t)a];
        V3 t = vp[(size_t)b] - A;
        t = t / norm(t);
        auto inward = [&](int f, const Plane& p) {   // in the face's plane, square to the edge, into the face
            V3 u = cross(p.n, t);
            u = u / norm(u);
            if (dot(u, fmid[(size_t)f] - A) < 0) u = -u;
            return u;
        };
        const V3 u1 = inward(f1, p1), u2 = inward(f2, p2);
        V3 m = -(u1 + u2);
        if (norm(m) < 1e-6) continue;
        m = m / norm(m);
        pl.push_back({m, dot(m, A + u1 * (double)size)});
        n_done++;
    }
    if (!n_done) return fail("none of the picked edges is a corner of this shape");
    const std::vector<Face> fs = poly_from_planes(pl);
    bool chamfered = false;
    for (const Face& f : fs) chamfered = chamfered || f.plane >= (int)own;
    if (fs.size() < 4 || !chamfered || hull_volume(fs, pl) < 1000.0) return fail("the chamfer is too big for the shape");
    for (const Face& f : fs)
        for (const V3& p : f.p) {
            const double c[3] = {p.x, p.y, p.z};
            for (int k = 0; k < 3; k++)
                if (c[k] < lo[k] - 5.0 || c[k] > hi[k] + 5.0) return fail("the chamfer is too big for the shape");   // (S89) 5 mm: a bent face's planes
        }
    out = hull_faces(fs);
    if (done) *done = n_done;
    return true;
}

double ca_room_yaw(const std::vector<float>& tris) {
    std::vector<V3> T0;
    T0.reserve(tris.size() / 3);
    for (size_t i = 0; i + 2 < tris.size(); i += 3) T0.push_back({tris[i], tris[i + 1], tris[i + 2]});
    T0.resize(T0.size() / 3 * 3);
    return T0.empty() ? 0.0 : room_yaw(T0);
}

bool ca_fit_object(const std::vector<float>& tris, std::vector<std::vector<std::array<float, 3>>>& out, CaObject* rep, std::string* err,
                   float room) {
    out.clear();
    auto fail = [&](const char* s) {
        out.clear();
        if (err) *err = s;
        return false;
    };
    const size_t nt = tris.size() / 9;
    if (!nt) return fail("no faces");
    struct Dir {
        V3 n;
        double a = 0;
    };
    std::vector<V3> P;
    std::vector<Dir> tn;
    double area = 0;
    for (size_t i = 0; i < nt; i++) {
        const float* t = &tris[i * 9];
        const V3 a{t[0], t[1], t[2]}, b{t[3], t[4], t[5]}, c{t[6], t[7], t[8]};
        P.push_back(a);
        P.push_back(b);
        P.push_back(c);
        const V3 x = cross(b - a, c - a);
        const double l = norm(x);
        if (l < 1e-6) continue;
        tn.push_back({x / l, l * 0.5});
        area += l * 0.5;
    }
    // its main directions: the triangles' normals within 4 degrees of each other (either way) merged, by area
    std::vector<Dir> dirs;
    for (const Dir& t : tn) {
        bool got = false;
        for (Dir& d : dirs) {
            const double c = dot(d.n, t.n);
            if (std::fabs(c) < std::cos(rad(4.0))) continue;
            const V3 s = d.n * d.a + (c < 0 ? -t.n : t.n) * t.a;
            if (norm(s) > 1e-9) d.n = s / norm(s);
            d.a += t.a;
            got = true;
            break;
        }
        if (!got) dirs.push_back(t);
    }
    std::stable_sort(dirs.begin(), dirs.end(), [](const Dir& a, const Dir& b) { return a.a > b.a; });
    const double amin = std::max(1000.0, 0.02 * area);
    while (!dirs.empty() && (dirs.size() > 12 || dirs.back().a < amin)) dirs.pop_back();
    // the turns to try round Y (each mod 90 degrees): the room's square, its upright faces, the sides of its outline from above
    const double sq = pymod((double)room, kPi / 2);   // (S89b) the room's square (it was the world's: 0)
    std::vector<double> yaws = {sq};
    auto try_yaw = [&](double a) {
        a = pymod(a, kPi / 2);
        for (double y : yaws)
            if (std::fabs(pymod(a - y + kPi / 4, kPi / 2) - kPi / 4) <= rad(3.0)) return;
        yaws.push_back(a);
    };
    double up_area = 0;
    for (const Dir& d : dirs) up_area += std::fabs(d.n.y) <= 0.7 ? d.a : 0.0;
    for (const Dir& d : dirs)
        if (std::fabs(d.n.y) <= 0.7 && d.a >= 0.1 * up_area) try_yaw(std::atan2(d.n.z, d.n.x));
    {
        std::vector<V2> q;
        for (const V3& p : P) q.push_back({p.x, p.z});
        std::sort(q.begin(), q.end(), [](const V2& a, const V2& b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
        q.erase(std::unique(q.begin(), q.end(), [](const V2& a, const V2& b) { return a.x == b.x && a.z == b.z; }), q.end());
        if (q.size() >= 3) {   // Andrew's monotone chain
            auto crs = [](const V2& o, const V2& a, const V2& b) { return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x); };
            std::vector<V2> H(2 * q.size());
            size_t k = 0;
            for (size_t i = 0; i < q.size(); i++) {
                while (k >= 2 && crs(H[k - 2], H[k - 1], q[i]) <= 0) k--;
                H[k++] = q[i];
            }
            for (size_t i = q.size() - 1, t = k + 1; i > 0; i--) {
                while (k >= t && crs(H[k - 2], H[k - 1], q[i - 1]) <= 0) k--;
                H[k++] = q[i - 1];
            }
            H.resize(k > 0 ? k - 1 : 0);
            for (size_t i = 0; i < H.size() && yaws.size() < 64; i++) {
                const V2 e = H[(i + 1) % H.size()] - H[i];
                if (len2(e) > 1.0) try_yaw(std::atan2(e.z, e.x));
            }
        }
    }
    auto frame = [](double a, V3& ex, V3& ez) {
        ex = {std::cos(a), 0, std::sin(a)};
        ez = {-std::sin(a), 0, std::cos(a)};
    };
    auto box_of = [&](double a, double* lo, double* hi) {   // along ex, y, ez; each side 20 mm at least
        V3 ex, ez;
        frame(a, ex, ez);
        const V3 ax[3] = {ex, {0, 1, 0}, ez};
        double v = 1;
        for (int k = 0; k < 3; k++) {
            lo[k] = 1e300;
            hi[k] = -1e300;
            for (const V3& p : P) {
                const double s = dot(ax[k], p);
                lo[k] = std::min(lo[k], s);
                hi[k] = std::max(hi[k], s);
            }
            if (hi[k] - lo[k] < 20.0) {
                const double c = (lo[k] + hi[k]) * 0.5;
                lo[k] = c - 10.0;
                hi[k] = c + 10.0;
            }
            v *= hi[k] - lo[k];
        }
        return v;
    };
    double best = 0, bv = 1e300, lo[3], hi[3];
    for (double a : yaws) {
        const double v = box_of(a, lo, hi);
        if (v < bv) {
            bv = v;
            best = a;
        }
    }
    if (box_of(sq, lo, hi) <= bv * 1.03) best = sq;
    box_of(best, lo, hi);
    V3 ex, ez;
    frame(best, ex, ez);
    const V3 ey{0, 1, 0};
    std::vector<Plane> pl = {{ex, hi[0]}, {-ex, -lo[0]}, {ey, hi[1]}, {-ey, -lo[1]}, {ez, hi[2]}, {-ez, -lo[2]}};
    // the cuts to try: its own directions (not within 8 degrees of the box's sides), the box's edges at 45 degrees
    std::vector<V3> cand;
    auto add_cand = [&](const V3& n) {
        for (const V3& ax : {ex, -ex, ey, -ey, ez, -ez})
            if (dot(n, ax) > std::cos(rad(8.0))) return;
        for (const V3& c : cand)
            if (dot(n, c) > std::cos(rad(2.0))) return;
        cand.push_back(n);
    };
    for (const Dir& d : dirs) {
        add_cand(d.n);
        add_cand(-d.n);
    }
    const V3 axs[3] = {ex, ey, ez};
    for (int i = 0; i < 3; i++)
        for (int j = i + 1; j < 3; j++)
            for (int si = -1; si <= 1; si += 2)
                for (int sj = -1; sj <= 1; sj += 2) {
                    const V3 n = axs[i] * (double)si + axs[j] * (double)sj;
                    add_cand(n / norm(n));
                }
    auto support_of = [&](const V3& n) {
        double s = -1e300;
        for (const V3& p : P) s = std::max(s, dot(n, p));
        return s;
    };
    // (S89) a plate at a slant (a board, a ramp's top: under 20 mm across along its own face) - a 20 mm slab round it, not the half
    // of its box on one side of it (which side - by its triangles' winding)
    for (const Dir& d : dirs) {
        bool side = false;
        for (const V3& a : {ex, ey, ez}) side = side || std::fabs(dot(d.n, a)) > std::cos(rad(8.0));
        const double sp = support_of(d.n), sm = support_of(-d.n);
        if (side || sp + sm >= 20.0) continue;
        const double mid = (sp - sm) * 0.5;
        pl.push_back({d.n, mid + 10.0});
        pl.push_back({-d.n, 10.0 - mid});
        break;
    }
    double vol = hull_volume(poly_from_planes(pl), pl);
    const double box_vol = vol, need = std::max(0.04 * box_vol, 0.5e6);
    int cuts = 0;
    std::vector<char> used(cand.size(), 0);
    while (cuts < 4) {
        int bi = -1;
        double bgain = 0, bvol = 0, bs = 0;
        for (size_t i = 0; i < cand.size(); i++) {
            if (used[i]) continue;
            const double s = support_of(cand[i]);
            std::vector<Plane> q = pl;
            q.push_back({cand[i], s});
            const std::vector<Face> fs = poly_from_planes(q);
            if (fs.size() < 4) continue;
            const double v = hull_volume(fs, q);
            if (vol - v > bgain) {
                bgain = vol - v;
                bi = (int)i;
                bvol = v;
                bs = s;
            }
        }
        if (bi < 0 || bgain < need) break;
        used[(size_t)bi] = 1;
        pl.push_back({cand[(size_t)bi], bs});
        vol = bvol;
        cuts++;
    }
    const std::vector<Face> fs = poly_from_planes(pl);
    if (fs.size() < 4) return fail("no shape round it");
    out = hull_faces(fs);
    if (rep) {
        rep->yaw = (float)best;
        rep->cuts = cuts;
        rep->box_vol = box_vol;
        rep->vol = vol;
    }
    return true;
}

}  // namespace dc
