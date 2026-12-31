// ui_polyuv.cpp - Polygon texture (10.11.2026, S37; the player: "there are, very rarely, polygons with no texture - I would like to
// put textures on them: a polygon, when clicked, shows where it is and its UV unwrap, so that I pick the texture I need and drag the
// unwrapped polygon over it to the right place; or just assign the texture picked"). The right button's Polygon texture... on a
// polygon of the room mesh (the room, a piece, an item's model) opens this window: the polygon outlined yellow in the room view, the
// room's textures (a click puts that one on it, spread over it), the texture with the polygon's corners over it (drag a corner or
// all of it), Fill, Fit, Rotate, Flip, As in the game. The edits are RoomEdit::polys (polyuv.h): in the history, saved by Save into
// polygon_uv.json; the build writes them into the polygons' records (convert.cpp). 10.11.2026 (S37k): several polygons as one
// piece - the right button's Add to Polygon texture, + Around: their unwrap laid out unfolded over their shared edges, moved,
// scaled, fitted as one. 11.11.2026 (S37t): Angle - the unwrap turned by any angle (Shift+wheel over the texture: 5 degrees a
// notch, Ctrl+Shift 1). 11.11.2026 (S37x): Glows - its texture as it is, bright, not shaded (the record's raw-texture bit).
// 12.11.2026 (S46): Scale along one axis - the wheel with X or Y held, Scale's boxes X and Y (%) and its wheel's axis; the texture
// zoomed in the window - Ctrl+wheel at the mouse, the middle button pans, Whole; the finer scale - Alt+wheel (was Ctrl).
#include <imgui.h>
#include <imgui_internal.h>   // (S46) the --poly-probe: the window's nav layer after Alt is let go

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "ui.h"
#include "ui_names.h"   // (S37m) floor_hit: the probe's look up
#include "ui_pick.h"

namespace dc {

static const ImU32 kPolyLine = IM_COL32(255, 220, 70, 255), kPolyDark = IM_COL32(10, 11, 14, 220);
static const ImU32 kPolyMod = IM_COL32(232, 128, 48, 255);   // the current texture's frame (as the Textures page marks a mod's)

static bool poly_json_read(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    j = json::parse(b.begin(), b.end(), nullptr, false);
    return !j.is_discarded();
}

// the corners around the polygon in the record's numbers (a quad 0 1 3 2: the game draws 0-1-2 and 1-3-2)
static const int* poly_around(int n) {
    static const int a[2][4] = {{0, 1, 2, 0}, {0, 1, 3, 2}};
    return a[n == 4 ? 1 : 0];
}

static bool poly_flat(const PolyUV& p) {
    for (int k = 1; k < p.n; k++)
        if (p.uv[k * 2] != p.uv[0] || p.uv[k * 2 + 1] != p.uv[1]) return false;
    return true;
}

// the polygon's plane as the eye sees its front: R to the right, D down (the room view culls a face it sees along -(e1 x e2); Y is
// down) - a floor or a ceiling: D along -Z
static void poly_frame(const PolyUV& p, float* R, float* D) {
    float P[4][3];
    for (int k = 0; k < p.n; k++)
        for (int r = 0; r < 3; r++) P[k][r] = p.xyz[k * 3 + r];
    const float e1[3] = {P[1][0] - P[0][0], P[1][1] - P[0][1], P[1][2] - P[0][2]};
    const float e2[3] = {P[2][0] - P[0][0], P[2][1] - P[0][1], P[2][2] - P[0][2]};
    float F[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    float l = sqrtf(F[0] * F[0] + F[1] * F[1] + F[2] * F[2]);
    if (l < 1e-6f) { F[0] = 0; F[1] = 0; F[2] = 1; l = 1; }
    for (float& x : F) x /= l;
    auto on_plane = [&](float x, float y, float z, float* d) {
        const float k = x * F[0] + y * F[1] + z * F[2];
        d[0] = x - k * F[0];
        d[1] = y - k * F[1];
        d[2] = z - k * F[2];
        return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    };
    float dl = on_plane(0, 1, 0, D);   // the world's down
    if (dl < 0.3f) dl = on_plane(0, 0, -1, D);
    for (int r = 0; r < 3; r++) D[r] /= std::max(dl, 1e-6f);
    R[0] = D[1] * F[2] - D[2] * F[1];
    R[1] = D[2] * F[0] - D[0] * F[2];
    R[2] = D[0] * F[1] - D[1] * F[0];
}

// the polygon's own shape: each corner on its plane in mm (poly_frame), s to the right and t down as the eye sees its front
static void poly_shape(const PolyUV& p, float* st) {
    float R[3], D[3];
    poly_frame(p, R, D);
    for (int k = 0; k < p.n; k++) {
        const float d[3] = {(float)(p.xyz[k * 3] - p.xyz[0]), (float)(p.xyz[k * 3 + 1] - p.xyz[1]), (float)(p.xyz[k * 3 + 2] - p.xyz[2])};
        st[k * 2] = d[0] * R[0] + d[1] * R[1] + d[2] * R[2];
        st[k * 2 + 1] = d[0] * D[0] + d[1] * D[1] + d[2] * D[2];
    }
}

static void poly_box(const uint8_t* uv, int n, int* lo, int* hi) {   // the unwrap's box (texels)
    lo[0] = lo[1] = 255;
    hi[0] = hi[1] = 0;
    for (int k = 0; k < n; k++)
        for (int a = 0; a < 2; a++) {
            lo[a] = std::min(lo[a], (int)uv[k * 2 + a]);
            hi[a] = std::max(hi[a], (int)uv[k * 2 + a]);
        }
}

// corners (texels, not rounded yet) onto the texture c: scaled down about their middle where they are bigger than it, moved in
// where they stick out, rounded
static void poly_place(float* f, int n, const TexCrop& c, uint8_t* uv) {
    auto box = [&](float* lo, float* hi) {
        lo[0] = lo[1] = 1e30f;
        hi[0] = hi[1] = -1e30f;
        for (int k = 0; k < n; k++)
            for (int a = 0; a < 2; a++) {
                lo[a] = std::min(lo[a], f[k * 2 + a]);
                hi[a] = std::max(hi[a], f[k * 2 + a]);
            }
    };
    float lo[2], hi[2];
    box(lo, hi);
    const float W = (float)(c.u1 - c.u0), H = (float)(c.v1 - c.v0);
    float k = 1;
    if (hi[0] - lo[0] > W) k = std::min(k, W / (hi[0] - lo[0]));
    if (hi[1] - lo[1] > H) k = std::min(k, H / (hi[1] - lo[1]));
    if (k < 1) {
        const float m[2] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f};
        for (int i = 0; i < n; i++)
            for (int a = 0; a < 2; a++) f[i * 2 + a] = m[a] + (f[i * 2 + a] - m[a]) * k;
        box(lo, hi);
    }
    const float d[2] = {lo[0] < c.u0 ? c.u0 - lo[0] : hi[0] > c.u1 ? c.u1 - hi[0] : 0.0f,
                        lo[1] < c.v0 ? c.v0 - lo[1] : hi[1] > c.v1 ? c.v1 - hi[1] : 0.0f};
    for (int i = 0; i < n; i++) {
        uv[i * 2] = (uint8_t)std::clamp((int)lroundf(f[i * 2] + d[0]), c.u0, c.u1);
        uv[i * 2 + 1] = (uint8_t)std::clamp((int)lroundf(f[i * 2 + 1] + d[1]), c.v0, c.v1);
    }
}

// ---------------------------------------------------------------- a piece of several polygons (S37k)
// 10.11.2026 (S37k, the player: "I picked several polygons - let them all come into Polygon texture as one UV, a piece as I picked
// it; I do not want to fit each one... move, scale and Fit them all at once as one polygon, so that they do not fall apart"): the
// window's polygons - its first one, then the ones taken with it - their corners in a row: the first one's, then the next one's
// (one polygon alone: these do what its own steps did)
static void g_row(const std::vector<PolyUV>& g, std::vector<uint8_t>& uv) {
    uv.clear();
    for (const PolyUV& p : g) uv.insert(uv.end(), p.uv, p.uv + p.n * 2);
}

static void g_put(std::vector<PolyUV>& g, const uint8_t* uv) {   // the row back into them
    for (PolyUV& p : g) {
        memcpy(p.uv, uv, (size_t)p.n * 2);
        uv += p.n * 2;
    }
}

static void g_on(std::vector<PolyUV>& g, const TexCrop& c) {   // all of them on the texture c (its page and palette)
    for (PolyUV& p : g) {
        p.tpage = c.tpage;
        p.clut = c.clut;
    }
}

static bool g_flat(const std::vector<PolyUV>& g) {   // all their corners on one texel
    for (const PolyUV& p : g)
        for (int k = 0; k < p.n; k++)
            if (p.uv[k * 2] != g[0].uv[0] || p.uv[k * 2 + 1] != g[0].uv[1]) return false;
    return true;
}

static const int16_t* g_xyz(const std::vector<PolyUV>& g, int k) {   // the room's point of the row's k-th corner
    for (const PolyUV& p : g) {
        if (k < p.n) return &p.xyz[k * 3];
        k -= p.n;
    }
    return g[0].xyz;
}

// their shape as one piece (mm, as poly_shape has it): the first one as it is, each other one turned about the edge it shares with
// one laid out already, onto the far side of it - as a paper model opens flat: no polygon stretched, the shared corners together;
// one sharing no edge with them: its own shape, its middle where the first one's plane has it
static void g_shape(const std::vector<PolyUV>& g, std::vector<float>& st) {
    const int np = (int)g.size();
    std::vector<int> base((size_t)np);
    int n = 0;
    for (int i = 0; i < np; i++) {
        base[(size_t)i] = n;
        n += g[(size_t)i].n;
    }
    st.assign((size_t)n * 2, 0.0f);
    std::vector<char> done((size_t)np, 0);
    float R0[3], D0[3];
    poly_frame(g[0], R0, D0);
    auto same = [&](int i, int a, int j, int b) { return memcmp(&g[(size_t)i].xyz[a * 3], &g[(size_t)j].xyz[b * 3], 6) == 0; };
    auto at = [&](int i, int k) { return &st[((size_t)base[(size_t)i] + (size_t)k) * 2]; };
    for (int seed = 0; seed < np; seed++) {
        if (done[(size_t)seed]) continue;
        const PolyUV& p = g[(size_t)seed];
        float s[8];
        poly_shape(p, s);
        float m3[3] = {0, 0, 0}, m2[2] = {0, 0};
        for (int k = 0; k < p.n; k++) {
            for (int r = 0; r < 3; r++) m3[r] += (float)(p.xyz[k * 3 + r] - g[0].xyz[r]) / (float)p.n;
            m2[0] += s[k * 2] / (float)p.n;
            m2[1] += s[k * 2 + 1] / (float)p.n;
        }
        const float ms[2] = {seed ? m3[0] * R0[0] + m3[1] * R0[1] + m3[2] * R0[2] : m2[0], seed ? m3[0] * D0[0] + m3[1] * D0[1] + m3[2] * D0[2] : m2[1]};
        for (int k = 0; k < p.n; k++) {
            at(seed, k)[0] = s[k * 2] - m2[0] + ms[0];
            at(seed, k)[1] = s[k * 2 + 1] - m2[1] + ms[1];
        }
        done[(size_t)seed] = 1;
        std::vector<int> q(1, seed);
        for (size_t qi = 0; qi < q.size(); qi++) {
            const int i = q[qi];
            const int* oi = poly_around(g[(size_t)i].n);
            for (int e = 0; e < g[(size_t)i].n; e++) {
                const int a = oi[e], b = oi[(e + 1) % g[(size_t)i].n];
                for (int j = 0; j < np; j++) {
                    if (done[(size_t)j]) continue;
                    const PolyUV& pj = g[(size_t)j];
                    int ja = -1, jb = -1;
                    for (int k = 0; k < pj.n; k++) {
                        if (same(i, a, j, k)) ja = k;
                        if (same(i, b, j, k)) jb = k;
                    }
                    if (ja < 0 || jb < 0 || ja == jb) continue;
                    float s2[8], out[8];
                    poly_shape(pj, s2);
                    const float* A = at(i, a);
                    const float* B = at(i, b);
                    const float ang = atan2f(B[1] - A[1], B[0] - A[0]) - atan2f(s2[jb * 2 + 1] - s2[ja * 2 + 1], s2[jb * 2] - s2[ja * 2]);
                    const float cs = cosf(ang), sn = sinf(ang);
                    for (int k = 0; k < pj.n; k++) {
                        const float x = s2[k * 2] - s2[ja * 2], y = s2[k * 2 + 1] - s2[ja * 2 + 1];
                        out[k * 2] = A[0] + cs * x - sn * y;
                        out[k * 2 + 1] = A[1] + sn * x + cs * y;
                    }
                    // on the far side of the edge from i (a face turned the other way: mirrored across it)
                    auto side = [&](const float* P) { return (B[0] - A[0]) * (P[1] - A[1]) - (B[1] - A[1]) * (P[0] - A[0]); };
                    float si = 0, sj = 0;
                    for (int k = 0; k < g[(size_t)i].n; k++)
                        if (fabsf(side(at(i, k))) > fabsf(si)) si = side(at(i, k));
                    for (int k = 0; k < pj.n; k++)
                        if (fabsf(side(&out[k * 2])) > fabsf(sj)) sj = side(&out[k * 2]);
                    if (si * sj > 0) {
                        const float ex = B[0] - A[0], ey = B[1] - A[1], l2 = std::max(ex * ex + ey * ey, 1e-6f);
                        for (int k = 0; k < pj.n; k++) {
                            const float px = out[k * 2] - A[0], py = out[k * 2 + 1] - A[1], tt = (px * ex + py * ey) / l2;
                            out[k * 2] = A[0] + 2 * tt * ex - px;
                            out[k * 2 + 1] = A[1] + 2 * tt * ey - py;
                        }
                    }
                    for (int k = 0; k < pj.n; k++) {
                        at(j, k)[0] = out[k * 2];
                        at(j, k)[1] = out[k * 2 + 1];
                    }
                    at(j, ja)[0] = A[0];   // the shared corners exactly where i has them (no drift along a strip)
                    at(j, ja)[1] = A[1];
                    at(j, jb)[0] = B[0];
                    at(j, jb)[1] = B[1];
                    done[(size_t)j] = 1;
                    q.push_back(j);
                }
            }
        }
    }
}

// the piece's shape onto the texture c: stretched over all of it (Fill) or with its proportions in its middle (Fit)
static void g_spread(std::vector<PolyUV>& g, const TexCrop& c, bool keep) {
    std::vector<float> st;
    g_shape(g, st);
    const int n = (int)st.size() / 2;
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (int k = 0; k < n; k++)
        for (int a = 0; a < 2; a++) {
            lo[a] = std::min(lo[a], st[(size_t)k * 2 + a]);
            hi[a] = std::max(hi[a], st[(size_t)k * 2 + a]);
        }
    const float ws = std::max(hi[0] - lo[0], 1e-3f), wt = std::max(hi[1] - lo[1], 1e-3f);
    const float W = (float)(c.u1 - c.u0), H = (float)(c.v1 - c.v0);
    float ks = W / ws, kt = H / wt, os = (float)c.u0, ot = (float)c.v0;
    if (keep) {
        const float k = std::min(ks, kt);
        ks = kt = k;
        os += (W - ws * k) * 0.5f;
        ot += (H - wt * k) * 0.5f;
    }
    std::vector<uint8_t> uv((size_t)n * 2);
    for (int k = 0; k < n; k++) {
        uv[(size_t)k * 2] = (uint8_t)std::clamp((int)lroundf(os + (st[(size_t)k * 2] - lo[0]) * ks), c.u0, c.u1);
        uv[(size_t)k * 2 + 1] = (uint8_t)std::clamp((int)lroundf(ot + (st[(size_t)k * 2 + 1] - lo[1]) * kt), c.v0, c.v1);
    }
    g_put(g, uv.data());
}

// the piece moved du, dv texels from `from` (the row): which -2 all of it, else that corner - with every corner of the piece at its
// point of the room (it does not fall apart) - kept on the texture c
static void g_move(std::vector<PolyUV>& g, const std::vector<uint8_t>& from, int which, int du, int dv, const TexCrop& c) {
    const int n = (int)from.size() / 2;
    std::vector<uint8_t> uv = from;
    if (which == -2) {
        int lo[2], hi[2];
        poly_box(from.data(), n, lo, hi);
        const int a0 = c.u0 - lo[0], a1 = c.u1 - hi[0], b0 = c.v0 - lo[1], b1 = c.v1 - hi[1];
        du = a0 > a1 ? 0 : std::clamp(du, a0, a1);
        dv = b0 > b1 ? 0 : std::clamp(dv, b0, b1);
        for (int k = 0; k < n; k++) {
            uv[(size_t)k * 2] = (uint8_t)(from[(size_t)k * 2] + du);
            uv[(size_t)k * 2 + 1] = (uint8_t)(from[(size_t)k * 2 + 1] + dv);
        }
    } else if (which >= 0 && which < n) {
        const int16_t* at = g_xyz(g, which);
        const uint8_t u = (uint8_t)std::clamp(from[(size_t)which * 2] + du, c.u0, c.u1);
        const uint8_t v = (uint8_t)std::clamp(from[(size_t)which * 2 + 1] + dv, c.v0, c.v1);
        for (int k = 0; k < n; k++)
            if (k == which || (g.size() > 1 && memcmp(g_xyz(g, k), at, 6) == 0)) {
                uv[(size_t)k * 2] = u;
                uv[(size_t)k * 2 + 1] = v;
            }
    }
    g_put(g, uv.data());
}

// 10.11.2026 (S37c, the player: "Rotate does not turn it, as you see it"): the unwrap turned 90 degrees clockwise on the texture
// about the middle of its box (until then the corners only took each other's places: the same outline, nothing seen to turn);
// four turns bring the very corners back where it fits the texture; where it does not - kept on it (scaled down, moved in)
static void g_rotate(std::vector<PolyUV>& g, const TexCrop& c) {
    std::vector<uint8_t> row;
    g_row(g, row);
    const int n = (int)row.size() / 2;
    int lo[2], hi[2];
    poly_box(row.data(), n, lo, hi);
    const int w = hi[0] - lo[0], h = hi[1] - lo[1];
    const int nu = lo[0] + (int)lroundf((w - h) * 0.5f), nv = lo[1] + (int)lroundf((h - w) * 0.5f);   // the new box: h wide, w high
    std::vector<float> f((size_t)n * 2);
    for (int k = 0; k < n; k++) {
        f[(size_t)k * 2] = (float)(nu + hi[1] - row[(size_t)k * 2 + 1]);   // its top -> the right, its left -> the top
        f[(size_t)k * 2 + 1] = (float)(nv + row[(size_t)k * 2] - lo[0]);
    }
    poly_place(f.data(), n, c, row.data());
    g_put(g, row.data());
}

// 10.11.2026 (S37c, the player: "scale it evenly with the wheel"): the unwrap of `from` k times about the middle of its box, kept on
// the texture c (k no more than fits it, no less than 2 texels across); the k used
static float g_scale(std::vector<PolyUV>& g, const std::vector<uint8_t>& from, float k, const TexCrop& c) {
    const int n = (int)from.size() / 2;
    int lo[2], hi[2];
    poly_box(from.data(), n, lo, hi);
    const float w = (float)std::max(hi[0] - lo[0], 1), h = (float)std::max(hi[1] - lo[1], 1);
    k = std::min(k, std::min((float)(c.u1 - c.u0) / w, (float)(c.v1 - c.v0) / h));
    k = std::max(k, std::min(1.0f, 2.0f / std::max(w, h)));
    const float m[2] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f};
    std::vector<float> f((size_t)n * 2);
    for (int i = 0; i < n; i++)
        for (int a = 0; a < 2; a++) f[(size_t)i * 2 + a] = m[a] + (from[(size_t)i * 2 + a] - m[a]) * k;
    std::vector<uint8_t> uv((size_t)n * 2);
    poly_place(f.data(), n, c, uv.data());
    g_put(g, uv.data());
    return k;
}

// 12.11.2026 (S46, the player: "in the UV texture editor let me scale along one axis - X, Y... make it narrower"): the unwrap of
// `from` kx times across (u) and ky times down (v) about the middle of its box, kept on the texture c - kx, ky: the scales since the
// scaling began, now step times more along axis: 0 both ways (the shape kept, as g_scale: no more than fits the texture, the larger
// side no less than 2 texels), 1 only across, 2 only down (no more than fits the texture that way, no less than 2 texels); kx, ky
// come back as used
static void g_scale_xy(std::vector<PolyUV>& g, const std::vector<uint8_t>& from, float& kx, float& ky, float step, int axis, const TexCrop& c) {
    const int n = (int)from.size() / 2;
    int lo[2], hi[2];
    poly_box(from.data(), n, lo, hi);
    const float w = (float)std::max(hi[0] - lo[0], 1), h = (float)std::max(hi[1] - lo[1], 1);
    const float mx = (float)(c.u1 - c.u0) / w, my = (float)(c.v1 - c.v0) / h;   // the most each may be: it fits the texture
    if (axis == 1) kx = std::max(std::min(kx * step, mx), std::min(1.0f, 2.0f / w));
    else if (axis == 2) ky = std::max(std::min(ky * step, my), std::min(1.0f, 2.0f / h));
    else {
        float k = std::min(step, std::min(mx / kx, my / ky));
        k = std::max(k, std::min(1.0f, 2.0f / std::max(w * kx, h * ky)));
        kx *= k;
        ky *= k;
    }
    const float m[2] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f}, kk[2] = {kx, ky};
    std::vector<float> f((size_t)n * 2);
    for (int i = 0; i < n; i++)
        for (int a = 0; a < 2; a++) f[(size_t)i * 2 + a] = m[a] + (from[(size_t)i * 2 + a] - m[a]) * kk[a];
    std::vector<uint8_t> uv((size_t)n * 2);
    poly_place(f.data(), n, c, uv.data());
    g_put(g, uv.data());
}

// 11.11.2026 (S37t, the player: "some UV unwraps need turning by... add a way to turn them by any angle"): the unwrap of `from`
// turned deg degrees clockwise on the texture (its v goes down) about the middle of its box, kept on the texture c (scaled down
// where it no longer fits, moved in), as Rotate keeps it; the corners at one point of the room stay on one texel (each corner
// turns alike). From the corners the turning began with: 0 brings the very corners back
static void g_turn(std::vector<PolyUV>& g, const std::vector<uint8_t>& from, float deg, const TexCrop& c) {
    const int n = (int)from.size() / 2;
    int lo[2], hi[2];
    poly_box(from.data(), n, lo, hi);
    const float m[2] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f};
    const float r = deg * 3.14159265f / 180.0f;
    float cs = cosf(r), sn = sinf(r);
    if (fabsf(cs) < 1e-6f) cs = 0;   // a quarter turn exactly
    if (fabsf(sn) < 1e-6f) sn = 0;
    std::vector<float> f((size_t)n * 2);
    for (int i = 0; i < n; i++) {
        const float x = from[(size_t)i * 2] - m[0], y = from[(size_t)i * 2 + 1] - m[1];
        f[(size_t)i * 2] = m[0] + x * cs - y * sn;
        f[(size_t)i * 2 + 1] = m[1] + x * sn + y * cs;
    }
    std::vector<uint8_t> uv((size_t)n * 2);
    poly_place(f.data(), n, c, uv.data());
    g_put(g, uv.data());
}

static void g_flip(std::vector<PolyUV>& g) {   // mirrored across its middle on the texture
    std::vector<uint8_t> row;
    g_row(g, row);
    int lo = 255, hi = 0;
    for (size_t k = 0; k < row.size(); k += 2) {
        lo = std::min(lo, (int)row[k]);
        hi = std::max(hi, (int)row[k]);
    }
    for (size_t k = 0; k < row.size(); k += 2) row[k] = (uint8_t)(lo + hi - row[k]);
    g_put(g, row.data());
}

// one polygon alone as a piece (the --poly-probe's steps)
static void poly_spread(PolyUV& p, const TexCrop& c, bool keep) {
    std::vector<PolyUV> g(1, p);
    g_spread(g, c, keep);
    p = g[0];
}

static void poly_rotate(PolyUV& p, const TexCrop& c) {
    std::vector<PolyUV> g(1, p);
    g_rotate(g, c);
    p = g[0];
}

static void poly_flip(PolyUV& p) {
    std::vector<PolyUV> g(1, p);
    g_flip(g);
    p = g[0];
}

static float poly_scale(const uint8_t* from, uint8_t* uv, int n, float k, const TexCrop& c) {
    PolyUV p;
    p.n = n;
    memcpy(p.uv, from, 8);
    std::vector<PolyUV> g(1, p);
    const float r = g_scale(g, std::vector<uint8_t>(from, from + n * 2), k, c);
    memcpy(uv, from, 8);
    memcpy(uv, g[0].uv, (size_t)n * 2);
    return r;
}

static void poly_move(const uint8_t* from, uint8_t* uv, int n, int which, int du, int dv, const TexCrop& c) {   // which 4: all of it
    PolyUV p;
    p.n = n;
    memcpy(p.uv, from, 8);
    std::vector<PolyUV> g(1, p);
    g_move(g, std::vector<uint8_t>(from, from + n * 2), which == 4 ? -2 : which, du, dv, c);
    memcpy(uv, from, 8);
    memcpy(uv, g[0].uv, (size_t)n * 2);
}

// the edge of the unwrap that is the polygon's top as the eye sees its front in the room (corners in the record's numbers)
static void poly_top_edge(const PolyUV& p, int& a, int& b) {
    float st[8];
    poly_shape(p, st);
    const int* o = poly_around(p.n);
    float best = 1e30f;
    a = o[0];
    b = o[1];
    for (int k = 0; k < p.n; k++) {
        const int i = o[k], j = o[(k + 1) % p.n];
        const float t = st[i * 2 + 1] + st[j * 2 + 1];
        if (t < best - 1e-3f) {
            best = t;
            a = i;
            b = j;
        }
    }
}

static bool in_tri(ImVec2 p, ImVec2 a, ImVec2 b, ImVec2 c) {
    auto s = [](ImVec2 p1, ImVec2 p2, ImVec2 p3) { return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y); };
    const float d1 = s(p, a, b), d2 = s(p, b, c), d3 = s(p, c, a);
    return !(((d1 < 0) || (d2 < 0) || (d3 < 0)) && ((d1 > 0) || (d2 > 0) || (d3 > 0)));
}

// ---------------------------------------------------------------- the edits
bool App::poly_game(Loaded& L, uint32_t rec, int n, PolyUV& p) {
    if (!L.c.is_room || L.c.room_block < 0 || L.c.room_block >= (int)L.c.blocks.size()) return false;
    return poly_read(L.c.blocks[(size_t)L.c.room_block].data, rec, n, p);
}

PolyUV App::poly_now(Loaded& L, uint32_t rec, int n) {
    for (const PolyUV& e : L.ed.polys)
        if (e.rec == rec && e.n == n) return e;
    PolyUV g;
    poly_game(L, rec, n, g);
    return g;
}

bool App::poly_set(Loaded& L, const PolyUV& p, const char* step) {
    RoomEdit& E = L.ed;
    PolyUV g;
    if (!poly_game(L, p.rec, p.n, g) || memcmp(g.xyz, p.xyz, sizeof g.xyz)) return false;
    auto it = std::find_if(E.polys.begin(), E.polys.end(), [&](const PolyUV& e) { return e.rec == p.rec; });
    if (p == g) {   // as in the game: not in the file
        if (it == E.polys.end()) return false;
        E.polys.erase(it);
    } else if (it != E.polys.end()) {
        if (*it == p) return false;
        *it = p;
    } else {
        E.polys.push_back(p);
        std::sort(E.polys.begin(), E.polys.end(), [](const PolyUV& a, const PolyUV& b) { return a.rec < b.rec; });
    }
    E.hist_next = step;
    return true;
}

bool App::poly_assign(Loaded& L, int crop) {
    const auto& cr = part_crops(L, 10000 + poly_.mesh);
    if (crop < 0 || crop >= (int)cr.size()) return false;
    std::vector<PolyUV> g = poly_all(L, false);   // (S37k) all of its piece, spread over it as one
    if (g.empty()) return false;
    g_spread(g, cr[(size_t)crop], false);
    g_on(g, cr[(size_t)crop]);
    return poly_set_all(L, g, g.size() > 1 ? "Texture of polygons" : "Texture of a polygon");
}

// 10.11.2026 (S37k): the window's polygons as they are now (game: as the disc has them) - its first one, then the ones taken with
// it (one no longer of the room's mesh leaves the piece)
std::vector<PolyUV> App::poly_all(Loaded& L, bool game) {
    std::vector<PolyUV> g;
    PolyUV p;
    if (!poly_game(L, poly_.rec, poly_.n, p)) return g;
    g.push_back(game ? p : poly_now(L, poly_.rec, poly_.n));
    for (size_t i = 0; i < poly_.more.size();) {
        const PolyWin::More m = poly_.more[i];
        if (!poly_game(L, m.rec, m.n, p)) {
            poly_.more.erase(poly_.more.begin() + (std::ptrdiff_t)i);
            continue;
        }
        g.push_back(game ? p : poly_now(L, m.rec, m.n));
        i++;
    }
    return g;
}

bool App::poly_set_all(Loaded& L, const std::vector<PolyUV>& g, const char* step) {
    bool any = false;
    for (const PolyUV& p : g) any = poly_set(L, p, step) || any;
    return any;
}

// + Around: the polygons of its model sharing an edge with the piece that look like its first one as the disc has them (all their
// corners on one texel as it, else its very page and palette) - taken in; how many (one ring: again - the next one)
int App::poly_grow(Loaded& L) {
    const std::vector<PolyUV> g = poly_all(L, true);
    if (g.empty() || pick_f_ != poly_.f) return 0;
    const bool flat0 = poly_flat(g[0]);
    auto pt = [](const int16_t* a) { return (uint64_t)(uint16_t)a[0] << 32 | (uint64_t)(uint16_t)a[1] << 16 | (uint64_t)(uint16_t)a[2]; };
    std::set<std::pair<uint64_t, uint64_t>> edges;
    std::set<uint32_t> tried;
    for (const PolyUV& p : g) {
        tried.insert(p.rec);
        const int* o = poly_around(p.n);
        for (int e = 0; e < p.n; e++) {
            const uint64_t a = pt(&p.xyz[o[e] * 3]), b = pt(&p.xyz[o[(e + 1) % p.n] * 3]);
            edges.insert({std::min(a, b), std::max(a, b)});
        }
    }
    int added = 0;
    for (const PickTri& q : pick_tris_) {
        if (q.kind != poly_.kind || (poly_.kind != 0 && q.owner != poly_.owner) || !q.rec || q.group == 0xFFFF || q.part > 1 || !tried.insert(q.rec).second)
            continue;
        PolyUV c;
        if (!poly_game(L, q.rec, q.part ? 4 : 3, c)) continue;
        if (flat0 ? !poly_flat(c) : poly_flat(c) || c.tpage != g[0].tpage || c.clut != g[0].clut) continue;
        const int* o = poly_around(c.n);
        bool touch = false;
        for (int e = 0; e < c.n && !touch; e++) {
            const uint64_t a = pt(&c.xyz[o[e] * 3]), b = pt(&c.xyz[o[(e + 1) % c.n] * 3]);
            touch = edges.count({std::min(a, b), std::max(a, b)}) > 0;
        }
        if (!touch) continue;
        PolyWin::More m;
        m.rec = q.rec;
        m.n = c.n;
        m.group = q.group;
        poly_.more.push_back(m);
        added++;
    }
    return added;
}

// the polygon of the right button (tex_hit_) to the window's piece: 0 its first one, 1 taken with it, -1 not in it (it can be
// taken), -2 not of its model (another file, a piece or an item other than its first one's, not a polygon of the mesh)
int App::poly_member(const MeshHit& h) const {
    if (!poly_.open || poly_.none || !h.ok || h.f != poly_.f || h.kind > 2 || !h.rec || h.group == 0xFFFF || h.mesh != poly_.mesh) return -2;
    if (h.rec == poly_.rec) return 0;
    for (const PolyWin::More& m : poly_.more)
        if (m.rec == h.rec) return 1;
    return h.kind != poly_.kind || (h.kind != 0 && h.owner != poly_.owner) ? -2 : -1;
}

// (S37k) the view to its piece: the box of their triangles as the view draws them
bool App::poly_focus() {
    if (poly_.none || pick_f_ != poly_.f) return false;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    std::vector<uint32_t> recs(1, poly_.rec);
    for (const PolyWin::More& m : poly_.more) recs.push_back(m.rec);
    std::sort(recs.begin(), recs.end());
    for (const PickTri& q : pick_tris_) {
        if (q.kind != poly_.kind || (poly_.kind != 0 && q.owner != poly_.owner) || !std::binary_search(recs.begin(), recs.end(), q.rec)) continue;
        for (int k = 0; k < 3; k++)
            for (int r = 0; r < 3; r++) {
                const float v = q.a[r] + (k == 1 ? q.e1[r] : k == 2 ? q.e2[r] : 0.0f);
                lo[r] = std::min(lo[r], v);
                hi[r] = std::max(hi[r], v);
            }
    }
    if (lo[0] > hi[0]) return false;
    const float d = sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
    v3d_.focus((lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f, std::max(1500.0f, 2.0f * d));
    return true;
}

// 11.11.2026 (S37z, the player: "on the F key add Zoom and centring on the picked polygon, polygons. The camera centred and
// brought close, there"): F in a room view - Display's picked polygons, else the polygons of Polygon texture (as the view outlines
// them): the view turns about their middle, close enough that they fill about half of its height (fovy 0.8 rad: the eye 2 x their
// box's diagonal away, at least 0.48 m); false - none picked (F: the whole room)
bool App::view_focus_polys() {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    auto take = [&](const PickTri& q) {
        for (int k = 0; k < 3; k++)
            for (int r = 0; r < 3; r++) {
                const float v = q.a[r] + (k == 1 ? q.e1[r] : k == 2 ? q.e2[r] : 0.0f);
                lo[r] = std::min(lo[r], v);
                hi[r] = std::max(hi[r], v);
            }
    };
    if (sel_.k == K_DISPLAY && !disp_sel_.empty() && disp_pick_gen_ == pick_gen_)
        for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i].tq && disp_sel_.count(disp_keys_[i])) take(pick_tris_[i]);
    if (lo[0] > hi[0] && poly_.open && !poly_.none && pick_f_ == poly_.f) {
        std::vector<uint32_t> recs(1, poly_.rec);
        for (const PolyWin::More& m : poly_.more) recs.push_back(m.rec);
        std::sort(recs.begin(), recs.end());
        for (const PickTri& q : pick_tris_)
            if (q.kind == poly_.kind && (poly_.kind == 0 || q.owner == poly_.owner) && std::binary_search(recs.begin(), recs.end(), q.rec)) take(q);
    }
    if (lo[0] > hi[0]) return false;
    const float d = sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
    v3d_.focus((lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f, std::max(300.0f, 1.25f * d));
    view_moved();   // a camera of the game left: the view goes on from its look (S98: Edit Mesh's stays the left view's)
    return true;
}

void App::poly_take() {
    const MeshHit h = tex_hit_;
    const int was = poly_member(h);
    if (was == 1) {
        poly_.more.erase(std::remove_if(poly_.more.begin(), poly_.more.end(), [&](const PolyWin::More& m) { return m.rec == h.rec; }), poly_.more.end());
        poly_.note.clear();
        poly_pick_put();   // (S37m) one pick: the view's too (Display)
        return;
    }
    Loaded* L = was == -1 ? load(h.f) : nullptr;
    int n = 0;
    if (pick_f_ == h.f && h.tri >= 0 && h.tri < (int)pick_tris_.size()) n = pick_tris_[(size_t)h.tri].part ? 4 : 3;
    PolyUV g;
    if (!L || !n || !poly_game(*L, h.rec, n, g)) return;
    PolyWin::More m;
    m.rec = h.rec;
    m.n = n;
    m.group = h.group;
    poly_.more.push_back(m);
    poly_.note.clear();
    poly_pick_put();      // (S37m) one pick: the view's too (Display)
    poly_.front = true;   // the window to the front: the piece seen
}

void App::polys_load(Loaded& L) {
    RoomEdit& E = L.ed;
    E.polys.clear();
    if (!L.c.is_room || !L.c.file) return;
    json j;
    E.bad[9].clear();
    const fs::path pf = room_file(*L.c.file, "polygon_uv.json");   // 13.12.2026 (S124): a game mode - the game's under it
    std::error_code fec;
    if (!fs::is_regular_file(pf, fec)) return;
    std::vector<PolyUV> v;
    std::string err;
    if (!poly_json_read(pf, j) || !polys_from_json(j, v, err)) {
        part_bad(E, 9, "polygon_uv.json", err);
        return;
    }
    int other = 0;
    for (const PolyUV& p : v) {
        PolyUV g;
        if (!poly_game(L, p.rec, p.n, g) || memcmp(g.xyz, p.xyz, sizeof g.xyz)) {
            other++;
            continue;
        }
        PolyUV q = p;   // (S37x) a file of before Glows: as the record has it
        if (q.raw < 0) q.raw = g.raw;
        if (g != q && std::none_of(E.polys.begin(), E.polys.end(), [&](const PolyUV& e) { return e.rec == q.rec; })) E.polys.push_back(q);
    }
    std::sort(E.polys.begin(), E.polys.end(), [](const PolyUV& a, const PolyUV& b) { return a.rec < b.rec; });
    if (other) E.bad[9] = strfmt("polygon_uv.json: %d polygon%s not of this room's mesh - left out. Save keeps that file as polygon_uv.json.bak", other, other == 1 ? " is" : "s are");
}

bool App::polys_save(Loaded& L, const fs::path& dir) {
    RoomEdit& E = L.ed;
    if (E.polys.empty()) return remove_gone(dir / "polygon_uv.json");   // all as in the game: the file leaves mods
    return write_text(dir / "polygon_uv.json", polys_json(L.c.file->stem, E.polys).dump(1), WF_DISK);
}

// ---------------------------------------------------------------- the view
void App::poly_tick() {
    if (!disc_.is_open() || !sel_.f || sel_.f->cat != "rooms" || built_ != sel_) return;
    auto it = cache_.find(sel_.f);
    if (it == cache_.end() || !it->second || !it->second->ed.loaded) return;
    Loaded& L = *it->second;
    if (!room_view_sel(L.c)) return;
    if (poly_shown_f_ != L.c.file) {   // a view just made has them
        poly_shown_f_ = L.c.file;
        poly_shown_ = L.ed.polys;
        return;
    }
    if (poly_shown_ == L.ed.polys) return;
    const double t = ImGui::GetTime();
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && t - poly_view_t_ < 0.12) return;   // a drag: a few times a second
    poly_view_t_ = t;
    poly_shown_ = L.ed.polys;
    if (sel_.k == K_DISPLAY) disp_refresh(L, true);
    else room_mesh(L, true);
}

void App::poly_outline(float x0, float y0, float w, float h) {
    if (!poly_.open || poly_.none || pick_f_ != poly_.f) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
    // the edges around it: a quad's halves leave out their diagonal (corners 1-2 of the record)
    static const int edges[3][3][2] = {{{0, 1}, {1, 2}, {2, 0}}, {{0, 1}, {2, 0}, {-1, -1}}, {{0, 1}, {1, 2}, {-1, -1}}};
    // (S37k) all of its piece: the first one and the ones taken with it
    struct One {
        uint32_t rec;
        int n;
        uint16_t group;
    };
    std::vector<One> all(1, One{poly_.rec, poly_.n, poly_.group});
    for (const PolyWin::More& m : poly_.more) all.push_back(One{m.rec, m.n, m.group});
    std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.rec < b.rec; });
    for (const PickTri& q : pick_tris_) {
        const auto it = std::lower_bound(all.begin(), all.end(), q.rec, [](const One& a, uint32_t r) { return a.rec < r; });
        if (it == all.end() || it->rec != q.rec || q.group != it->group || q.kind > 2 || q.part > 2 || (q.part != 0) != (it->n == 4)) continue;
        ImVec2 s[3];
        bool ok = true;
        for (int k = 0; k < 3 && ok; k++) {
            const float g[3] = {q.a[0] + (k == 1 ? q.e1[0] : k == 2 ? q.e2[0] : 0), q.a[1] + (k == 1 ? q.e1[1] : k == 2 ? q.e2[1] : 0),
                                q.a[2] + (k == 1 ? q.e1[2] : k == 2 ? q.e2[2] : 0)};
            ok = v3d_.project(g[0], g[1], g[2], s[k].x, s[k].y);
            s[k].x += x0;
            s[k].y += y0;
        }
        if (!ok) continue;
        dl->AddTriangleFilled(s[0], s[1], s[2], IM_COL32(255, 220, 70, 24));   // faint: its texture shows through
        for (int pass = 0; pass < 2; pass++)
            for (int e = 0; e < 3; e++) {
                const int a = edges[q.part][e][0], b = edges[q.part][e][1];
                if (a < 0) continue;
                dl->AddLine(s[a], s[b], pass ? kPolyLine : kPolyDark, pass ? 2.0f : 4.0f);
            }
        // a polygon a few px across: a ring round it, so it is found
        const float lo_x = std::min({s[0].x, s[1].x, s[2].x}), hi_x = std::max({s[0].x, s[1].x, s[2].x});
        const float lo_y = std::min({s[0].y, s[1].y, s[2].y}), hi_y = std::max({s[0].y, s[1].y, s[2].y});
        if (q.part != 2 && hi_x - lo_x < 8 && hi_y - lo_y < 8) {
            const ImVec2 m((lo_x + hi_x) * 0.5f, (lo_y + hi_y) * 0.5f);
            dl->AddCircle(m, 11, kPolyDark, 24, 4.0f);
            dl->AddCircle(m, 11, kPolyLine, 24, 2.0f);
        }
    }
    dl->PopClipRect();
}

// ---------------------------------------------------------------- the window
// 11.11.2026 (S37m, the player: "the Polygon texture window - until you close it the polygons picked stay the same... I need to
// pick polygons and see them in this open editor, without closing it and opening it again"; "a double pick, why? I have the
// polygons picked already... the polygons I picked join together and are cut out"): on the Display page the window's piece is the
// view's pick, live - a texture put from the strip goes on all of them as one unwrap (their shared corners together), the others of
// the room stay as they are; nothing picked - the window stays open, empty
bool App::poly_disp(const DiscFile* f) const {
    return f && sel_.k == K_DISPLAY && sel_.f == f && pick_f_ == f && disp_pick_gen_ == pick_gen_ && !pick_tris_.empty();
}

// 22.12.2026 (S185, one pick of the room's polygons for every page): Light sources' and Camera collision's pick is the window's piece too
bool App::poly_room(const DiscFile* f) const {
    return f && (sel_.k == K_LIGHTS || sel_.k == K_CCOLL) && sel_.f == f && pick_f_ == f && g_rpick_f == f && !pick_tris_.empty();
}

void App::poly_pick_sync(Loaded& L) {
    const bool room = (sel_.k == K_LIGHTS || sel_.k == K_CCOLL) && sel_.f == poly_.f;
    if (!room && !(sel_.k == K_DISPLAY && sel_.f == poly_.f)) {   // another page: the piece stays as it was taken
        poly_.sync_on = false;
        poly_.none = false;
        return;
    }
    if (room && (!poly_room(poly_.f) || (!g_rpick.empty() && ppick_.f != poly_.f))) return;
    static const std::set<PolyKey> none;
    const std::set<PolyKey>& want = !room ? disp_sel_ : ppick_.f == poly_.f ? ppick_.keys : none;
    if (poly_.sync_on && poly_.sync_sel == want) return;
    if (!room && !poly_disp(poly_.f)) return;   // the view made again: once it has its pick
    poly_.sync_on = true;
    poly_.sync_sel = want;
    if (poly_.own) {   // opened on an item's model: the pick as it is now is not it
        poly_.own = false;
        return;
    }
    std::vector<PolyKey> keys;
    room_tri_keys(L, keys);
    std::vector<PolyWin::More> got;
    std::set<uint32_t> seen;
    for (size_t i = 0; i < pick_tris_.size() && i < keys.size(); i++) {
        const PickTri& q = pick_tris_[i];
        // 21.12.2026 (S180): not a double Hide doubles hides - one polygon, one UV (the player: "one polygon picked, two UVs")
        if (q.part > 1 || !q.rec || q.group == 0xFFFF || q.kind != 0 || !keys[i].tq || !want.count(keys[i]) || seen.count(q.rec) ||
            (!room && disp_doubles_.count(keys[i])))
            continue;
        PolyUV p;
        if (!poly_game(L, q.rec, q.part ? 4 : 3, p)) continue;
        seen.insert(q.rec);
        PolyWin::More m;
        m.rec = q.rec;
        m.n = p.n;
        m.group = q.group;
        got.push_back(m);
    }
    poly_.more.clear();
    poly_.note.clear();
    poly_.drag = -1;
    poly_.wheel_on = false;
    poly_.pan = false;   // (S46)
    poly_.none = got.empty();
    if (poly_.none) return;
    size_t f0 = 0;   // the first one stays first while it is picked
    for (size_t i = 0; i < got.size(); i++)
        if (got[i].rec == poly_.rec) f0 = i;
    poly_.rec = got[f0].rec;
    poly_.n = got[f0].n;
    poly_.group = got[f0].group;
    poly_.mesh = pick_mesh_;
    poly_.kind = 0;
    poly_.owner = -1;
    poly_.who = "the room";
    for (size_t i = 0; i < got.size(); i++)
        if (i != f0) poly_.more.push_back(got[i]);
}

void App::poly_pick_put() {
    const bool room = poly_room(poly_.f);   // (S185)
    if (!poly_.open || poly_.none || (!room && !poly_disp(poly_.f))) return;
    std::set<uint32_t> recs{poly_.rec};
    for (const PolyWin::More& m : poly_.more) recs.insert(m.rec);
    if (room) {
        Loaded* L = load(poly_.f);
        if (!L) return;
        float e[3];
        v3d_.eye_mm(e);
        std::vector<RoomPickTri> s;
        for (const PickTri& q : pick_tris_) {
            if (q.kind != 0 || !q.rec || !recs.count(q.rec)) continue;
            float v[9];
            for (int r = 0; r < 3; r++) {
                v[r] = q.a[r];
                v[3 + r] = q.a[r] + q.e1[r];
                v[6 + r] = q.a[r] + q.e2[r];
            }
            s.push_back(rpick_of(v, e, q.group, q.kind));
        }
        rpick_none();
        rpick_toggle(s, true);
        room_pick_sync(*L);
        poly_.sync_sel = ppick_.keys;
        poly_.sync_on = true;
        return;
    }
    disp_sel_.clear();
    disp_twins_.clear();
    for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++)
        if (disp_keys_[i].tq && pick_tris_[i].rec && recs.count(pick_tris_[i].rec)) disp_sel_.insert(disp_keys_[i]);
    poly_.sync_sel = disp_sel_;
    poly_.sync_on = true;
}

void App::poly_open() {
    const MeshHit h = tex_hit_;
    const DiscFile* df = h.ok ? h.f : sel_.f;
    const bool room = poly_room(df) && (!h.ok || h.kind == 0);   // (S185) an item's model there: the window on it alone, as before
    if (room || poly_disp(df)) {   // (S37m) Display: the window on the view's pick (nothing picked: the polygon of the right button picked)
        Loaded* LD = load(df);
        if (!LD || !LD->c.is_room) return;
        ensure_edit(*LD);
        if (room) {
            room_pick_sync(*LD);
            if (h.ok && h.fntri > 0) {   // (S187, the review) the right button on a polygon not picked: that one alone, as before S185
                float e[3];
                v3d_.eye_mm(e);
                std::vector<RoomPickTri> s;
                for (int q = 0; q < h.fntri && q < 2; q++) s.push_back(rpick_of(h.ftri + q * 9, e, h.group, (uint8_t)h.kind));
                if (!rpick_has(s[0])) {
                    rpick_none();
                    rpick_toggle(s, true);
                }
            }
            room_pick_sync(*LD);
        } else if (disp_sel_.empty() && h.ok && h.tri >= 0 && h.tri < (int)disp_keys_.size() && disp_keys_[(size_t)h.tri].tq) {
            disp_sel_.insert(disp_keys_[(size_t)h.tri]);
            disp_twins_.clear();
        }
        const PolyWin was = poly_;
        poly_ = PolyWin();
        poly_.strip = was.strip;
        poly_.open = poly_.front = true;
        poly_.f = df;
        poly_.rec = h.ok && h.f == df ? h.rec : was.rec;   // the right button's polygon first, if it is picked
        poly_pick_sync(*LD);
        if (poly_.none) {
            poly_.open = false;
            say_no(LD->ed, "No polygon of this room's mesh is picked");
        }
        return;
    }
    Loaded* L = h.ok ? load(h.f) : nullptr;
    if (!L || !L->c.is_room || h.kind > 2 || h.group == 0xFFFF || !h.rec || h.mesh < 0) return;
    ensure_edit(*L);
    int n = 0;
    if (pick_f_ == h.f && h.tri >= 0 && h.tri < (int)pick_tris_.size()) n = pick_tris_[(size_t)h.tri].part ? 4 : 3;
    PolyUV g;
    if (!n || !poly_game(*L, h.rec, n, g)) {
        say_no(L->ed, "Not a polygon of this room's mesh");
        return;
    }
    const PolyWin was = poly_;   // (S37k) its strip stays as it was
    poly_ = PolyWin();
    poly_.strip = was.strip;
    poly_.open = poly_.front = true;
    poly_.own = true;   // (S185)
    poly_.f = h.f;
    poly_.rec = h.rec;
    poly_.n = n;
    poly_.mesh = h.mesh;
    poly_.kind = h.kind;
    poly_.owner = h.owner;
    poly_.group = h.group;
    poly_.who = "the room";
    if (h.kind == 1 && h.owner >= 0 && h.owner < (int)L->ed.pieces.size()) poly_.who = entry_titles(*L, L->ed.pieces, 2)[(size_t)h.owner];
    else if (h.kind == 2 && h.owner >= 0 && h.owner < (int)L->ed.items.size())
        poly_.who = "item " + entry_titles(*L, L->ed.items, 1)[(size_t)h.owner];
}

void App::win_poly() {
    if (!poly_.open) return;
    if (!disc_.is_open() || sel_.f != poly_.f) {   // another room or file picked: the window goes
        poly_.open = false;
        return;
    }
    Loaded* L = load(poly_.f);
    if (L && L->ed.loaded) poly_pick_sync(*L);   // (S37m) Display: the piece follows the view's pick
    PolyUV game;
    if (!L || !L->ed.loaded || (!poly_.none && !poly_game(*L, poly_.rec, poly_.n, game))) {
        poly_.open = false;
        return;
    }
    RoomEdit& E = L->ed;
    const PolyUV now = poly_now(*L, poly_.rec, poly_.n);
    // (S37k) its piece: it first, then the polygons taken with it (the right button's Add to Polygon texture, + Around)
    const std::vector<PolyUV> game_g = poly_all(*L, true), now_g = poly_all(*L, false);
    const int np = (int)now_g.size();
    const bool changed = now_g != game_g;
    const int part = 10000 + poly_.mesh;
    const auto& cr = part_crops(*L, part);
    int ci = -1;
    for (size_t k = 0; k < cr.size() && ci < 0; k++)
        if (cr[k].tpage == now.tpage && cr[k].clut == now.clut) ci = (int)k;
    int copies = 0;
    const PickTri* first = nullptr;
    if (pick_f_ == poly_.f)
        for (const PickTri& q : pick_tris_)
            if (q.rec == poly_.rec && q.group == poly_.group && q.kind <= 2 && q.part <= 1) {
                copies++;
                if (!first) first = &q;
            }
    // 15.12.2026 (S140, the player: "these texture editors should come up on the right, built in, as all the other settings of the
    // editors, not as windows of their own; Pop out takes one out if I want, as the others"): a section at the top of the room page's
    // panel (ui_view.cpp view_3d, tool_begin), Close and Pop out at its header's right; out - a window of its own, as big as one likes,
    // on any screen (S37k's Maximize and edges are that window's now). Its strip of textures and its texture take the section's height
    // (its bottom edge drags; in its own window the rest of it), the splitter between them
    const bool opened = poly_.front;   // just opened: the section open, the strip of textures scrolled to its texture
    poly_.front = false;
    if (poly_.flip) {   // (the --poly-probe) Pop out, again - Back
        poly_.flip = false;
        pop_toggle(kPopCat + kCatPoly, !pop_[kPopCat + kCatPoly].on);
    }
    bool closed = false;
    ToolBox box;
    if (!tool_begin(kCatPoly, "Polygon texture###cpoly", "polytex", opened, closed, box)) {
        if (closed) poly_.open = false;
        return;
    }
    if (poly_.none) {   // (S37m) Display, nothing picked: the section waits for a pick
        ImGui::Text("%s: nothing picked", poly_.f->stem.c_str());
        ImGui::TextDisabled("%s", "Pick polygons in the view: they come here as one");
        tool_end(kCatPoly, "polytex", box);
        return;
    }
    const bool disp = poly_disp(poly_.f);   // (S37m) the piece is the view's pick
    if (np > 1) {
        ImGui::Text("%s, %s: %d polygons as one", poly_.f->stem.c_str(), poly_.who.c_str(), np);
        if (ImGui::IsItemHovered()) {
            std::string t = strfmt("%s +%X (the first one)", poly_.n == 4 ? "quad" : "triangle", poly_.rec);
            for (size_t i = 0; i < poly_.more.size() && i < 15; i++) t += strfmt("\n%s +%X", poly_.more[i].n == 4 ? "quad" : "triangle", poly_.more[i].rec);
            if (poly_.more.size() > 15) t += strfmt("\n... %d more", (int)poly_.more.size() - 15);
            ImGui::SetTooltip("%s", t.c_str());
        }
    } else ImGui::Text("%s, %s: %s +%X", poly_.f->stem.c_str(), poly_.who.c_str(), poly_.n == 4 ? "quad" : "triangle", poly_.rec);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", changed ? "changed" : "as in the game");
    if (poly_.kind != 0 || copies > 1) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%d in the view)", copies);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A polygon of its mesh: every copy of this mesh in the room changes with it");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Show") && !(np > 1 && poly_focus()) && first) {   // (S37k) a piece: the view to all of it
        const float c[3] = {first->a[0] + (first->e1[0] + first->e2[0]) / 3, first->a[1] + (first->e1[1] + first->e2[1]) / 3,
                            first->a[2] + (first->e1[2] + first->e2[2]) / 3};
        const float l1 = sqrtf(first->e1[0] * first->e1[0] + first->e1[1] * first->e1[1] + first->e1[2] * first->e1[2]);
        const float l2 = sqrtf(first->e2[0] * first->e2[0] + first->e2[1] * first->e2[1] + first->e2[2] * first->e2[2]);
        v3d_.focus(c[0], c[1], c[2], std::max(1500.0f, 4.0f * std::max(l1, l2)));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", np > 1 ? "The view to them (they are outlined yellow there)" : "The view to it (it is outlined yellow there)");
    // (S140) Maximize / Restore: its section's Pop out (a window of its own), no more a button of this row
    // (S37k, the player: "several polygons... as one UV, a piece as I picked it"): + Around takes in the polygons around the piece
    // that look like its first one; the right button on a polygon in the view: Add to (Remove from) Polygon texture
    if (ImGui::SmallButton("+ Around")) {
        const int k = poly_grow(*L);
        if (k) poly_pick_put();   // (S37m) Display: picked in the view too
        poly_.note = k ? strfmt("+%d", k) : std::string("none like it around");
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s%s", "Takes in the polygons around them that look like the first one (all corners on one texel as it,\n"
                                  "else its very texture): its texture laid over them all as one. Again: the next ring.\n",
                          disp ? "They are picked in the view too: the view's pick is what this window holds"
                               : "The right button on a polygon in the view: Add to (Remove from) Polygon texture");
    ImGui::SameLine();
    if (ImGui::SmallButton("+ All connected")) {   // (S37k) ring after ring until none is left: a whole strip in one click
        int k = 0;
        for (int r = 0, d = 0; r < 200 && (d = poly_grow(*L)) > 0; r++) k += d;
        if (k) poly_pick_put();   // (S37m) Display: picked in the view too
        poly_.note = k ? strfmt("+%d", k) : std::string("none like it around");
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Every polygon joined to them over shared edges that looks like the first one: + Around\n"
                                "ring after ring until none is left");
    if (np > 1) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Only the first")) {
            poly_.more.clear();
            poly_.note.clear();
            poly_pick_put();   // (S37m) Display: the view's pick - it alone
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The others out of the window (their textures stay as they are)");
    }
    if (!poly_.note.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", poly_.note.c_str());
    }

    // (S37k) the room under the header: the strip of textures, the splitter, the texture's line, the texture, the lines under it
    const ImGuiStyle& sty = ImGui::GetStyle();
    const float aw = ImGui::GetContentRegionAvail().x, ah = ImGui::GetContentRegionAvail().y;
    const float below = ImGui::GetTextLineHeightWithSpacing() * 3 + ImGui::GetFrameHeightWithSpacing() * 4 + sty.ItemSpacing.y;   // (S37t) + Angle, (S46) + Scale
    const float split_h = 6;
    const float cell = std::clamp(std::floor((aw - sty.WindowPadding.x * 2) / 10.5f) - sty.ItemSpacing.x, 44.0f, 160.0f);
    const float strip_min = cell + sty.WindowPadding.y * 2 + 2;
    const float body = std::max(1.0f, ah - below - split_h - sty.ItemSpacing.y * 2);
    const float strip_h = std::clamp(body * poly_.strip, strip_min, std::max(strip_min, body - 100));
    const float kW = aw, kH = std::max(60.0f, body - strip_h);

    // the room mesh's textures: a click puts that one on the polygon, spread over it
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    const fs::path dnew = work_root() / u8path(tex_dir(poly_.f, part)), dold = work_root() / "textures" / u8path(poly_.f->stem);
    int budget = 2;
    auto pic_of = [&](const TexCrop& c) -> const TexPic* {   // the mod's picture of it, else the game's
        if (const TexPic* m = can_mods ? tex_mod_pic(dnew, dold, c, &budget) : nullptr) return m;
        const TexPic& g = tex_game_pic(c);
        return g.tex ? &g : nullptr;
    };
    ImGui::BeginChild("##polytex", ImVec2(aw, strip_h), ImGuiChildFlags_Borders);
    {
        const float gap = sty.ItemSpacing.x, room = ImGui::GetContentRegionAvail().x;
        float x = 0;
        for (size_t k = 0; k < cr.size(); k++) {
            const TexCrop& c = cr[k];
            if (c.w() * c.h() < 16 && (int)k != ci) continue;   // a texel or a few (the corners of such polygons): nothing to put
            if (x > 0 && x + cell <= room) ImGui::SameLine();
            else x = 0;
            x += cell + gap;
            ImGui::PushID((int)k);
            const ImVec2 a = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("t", ImVec2(cell, cell))) poly_assign(*L, (int)k);
            if (opened && (int)k == ci) ImGui::SetScrollHereY(0.5f);
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(44, 46, 50, 255));
            if (const TexPic* p = pic_of(c)) {
                const float s = std::min(cell / (float)c.w(), cell / (float)c.h());
                const float w = c.w() * s, h = c.h() * s;
                const ImVec2 i0(a.x + (cell - w) * 0.5f, a.y + (cell - h) * 0.5f);
                dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)p->tex), i0, ImVec2(i0.x + w, i0.y + h));
            }
            if ((int)k == ci) dl->AddRect(a, ImVec2(a.x + cell, a.y + cell), kPolyMod, 0, 0, 2.0f);
            else if (hov) dl->AddRect(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(220, 220, 220, 255));
            if (hov)
                ImGui::SetTooltip("#%02d  %dx%d\n%s\n%s", (int)k, c.w(), c.h(), c.file_name().c_str(),
                                  np > 1 ? "A click puts it on them, spread over them all as one" : "A click puts it on the polygon, spread over it");
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    {   // (S37k) the splitter: the strip taller or lower, the texture under it takes the rest
        ImGui::InvisibleButton("##polysplit", ImVec2(aw, split_h));
        const bool on = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (on) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActive()) poly_.strip = std::clamp((strip_h + ImGui::GetIO().MouseDelta.y) / body, 0.05f, 0.85f);
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        const float y = (r0.y + r1.y) * 0.5f;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(r0.x + aw * 0.42f, y), ImVec2(r0.x + aw * 0.58f, y),
                                            on ? IM_COL32(220, 220, 220, 255) : IM_COL32(110, 114, 120, 255), 2.0f);
    }

    // the texture with the polygon's corners over it: drag a corner, or inside it to move all of it
    if (ci < 0) ImGui::TextDisabled("%s", np > 1 ? "The first one's texture is none of the room's: pick one above" : "Its texture is none of the room's: pick one above");
    else {
        const TexCrop& c = cr[(size_t)ci];
        ImGui::TextDisabled("#%02d  %dx%d  %s", ci, c.w(), c.h(), c.file_name().c_str());
        // 12.11.2026 (S46, the player: "Ctrl and the wheel, or Shift and the wheel - the texture itself larger, still larger in this
        // texture window"): Ctrl+wheel zooms the texture at the mouse (1: all of it seen, as before), the middle button pans it, the
        // view's middle at its texel poly_.at; another texture - all of it again; Whole - so too
        if (poly_.zoom > 1.0f) {
            ImGui::SameLine();
            ImGui::TextDisabled("zoom x%.1f", poly_.zoom);
            ImGui::SameLine();
            if (ImGui::SmallButton("Whole")) poly_.whole_now = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All of the texture seen again (Ctrl+wheel over it: the zoom at the mouse; the middle button: pan)");
        }
        const int ck[4] = {c.u0, c.v0, c.tpage, c.clut};
        if (memcmp(ck, poly_.zoom_crop, sizeof ck) != 0 || poly_.whole_now) {
            memcpy(poly_.zoom_crop, ck, sizeof ck);
            poly_.zoom = 1;
            poly_.zoom_at = poly_.pan = poly_.whole_now = false;
        }
        const float s0 = std::clamp(std::min(kW / (float)c.w(), kH / (float)c.h()), 0.25f, 96.0f);   // all of it seen
        poly_.zoom = std::clamp(poly_.zoom, 1.0f, std::max(1.0f, 128.0f / s0));                        // a texel up to 128 px
        const float s = s0 * poly_.zoom;
        const ImVec2 tsz(c.w() * s, c.h() * s);   // all of the texture
        const ImVec2 sz(std::min(tsz.x, std::max(kW, c.w() * s0)), std::min(tsz.y, std::max(kH, c.h() * s0)));   // what is seen of it
        ImVec2 a = ImGui::GetCursorScreenPos();
        a.x += std::max(0.0f, std::floor((kW - sz.x) * 0.5f));   // (S37k) in the middle of the window's width
        if (poly_.zoom_at) {   // (S46) the texel that was under the mouse - under it again
            poly_.at[0] = poly_.zt[0] + (a.x + sz.x * 0.5f - poly_.zm[0]) / s;
            poly_.at[1] = poly_.zt[1] + (a.y + sz.y * 0.5f - poly_.zm[1]) / s;
            poly_.zoom_at = false;
        }
        for (int k = 0; k < 2; k++) {   // (S46) the view kept on the texture (all of it seen that way: in its middle)
            const float half = (k ? sz.y : sz.x) * 0.5f / s, all = (float)(k ? c.h() : c.w());
            poly_.at[k] = half * 2.0f >= all - 0.001f ? all * 0.5f : std::clamp(poly_.at[k], half, all - half);
        }
        const ImVec2 t0(std::floor(a.x + sz.x * 0.5f - poly_.at[0] * s + 0.5f), std::floor(a.y + sz.y * 0.5f - poly_.at[1] * s + 0.5f));   // its corner
        ImGui::SetCursorScreenPos(a);
        ImGui::InvisibleButton("##polycanvas", sz);
        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        if (hov) {   // (S140) in a panel: the wheel is the texture's here, the panel does not scroll with it
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
        }
        poly_.canvas[0] = a.x;
        poly_.canvas[1] = a.y;
        poly_.canvas[2] = sz.x;
        poly_.canvas[3] = sz.y;
        poly_.view[0] = t0.x;
        poly_.view[1] = t0.y;
        poly_.view[2] = s;
        poly_.fit[0] = kW;
        poly_.fit[1] = kH;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(a, ImVec2(a.x + sz.x, a.y + sz.y), true);   // (S46) zoomed: the texture only in its box
        const float chk = std::max(8.0f, std::floor(s * 4));   // (S37k) the checks: 4 texels each when it is big
        const float cx0 = t0.x + std::floor((a.x - t0.x) / chk) * chk, cy0 = t0.y + std::floor((a.y - t0.y) / chk) * chk;
        for (float y = cy0; y < a.y + sz.y; y += chk)
            for (float x = cx0; x < a.x + sz.x; x += chk)
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + chk, y + chk),
                                  ((int)lroundf((x - t0.x) / chk) + (int)lroundf((y - t0.y) / chk)) & 1 ? IM_COL32(58, 60, 64, 255) : IM_COL32(44, 46, 50, 255));
        if (const TexPic* p = pic_of(c)) dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)p->tex), t0, ImVec2(t0.x + tsz.x, t0.y + tsz.y));
        dl->PopClipRect();
        // (S37k) the corners of all of them in a row: the first one's, then the next one's (one polygon alone: as it was)
        std::vector<uint8_t> row;
        g_row(now_g, row);
        const int nc = (int)row.size() / 2;
        auto px = [&](int k) { return ImVec2(t0.x + (row[(size_t)k * 2] - c.u0 + 0.5f) * s, t0.y + (row[(size_t)k * 2 + 1] - c.v0 + 0.5f) * s); };
        const ImVec2 m = ImGui::GetIO().MousePos;
        int near_k = -1;
        float best = 9.0f * 9.0f;
        for (int k = 0; k < nc; k++) {
            const ImVec2 q = px(k);
            const float d = (q.x - m.x) * (q.x - m.x) + (q.y - m.y) * (q.y - m.y);
            if (d < best) {
                best = d;
                near_k = k;
            }
        }
        bool inside = false;
        for (int i = 0, b = 0; i < np; b += now_g[(size_t)i].n, i++)
            inside = inside || in_tri(m, px(b), px(b + 1), px(b + 2)) || (now_g[(size_t)i].n == 4 && in_tri(m, px(b + 1), px(b + 3), px(b + 2)));
        const bool flat = g_flat(now_g);
        if (ImGui::IsItemActivated()) {
            poly_.drag = flat && near_k >= 0 ? -2 : near_k >= 0 ? near_k : inside ? -2 : -1;
            poly_.grab[0] = m.x;
            poly_.grab[1] = m.y;
            poly_.uv0 = row;
        }
        if (act && poly_.drag != -1 && poly_.uv0.size() == row.size()) {
            std::vector<PolyUV> g = now_g;
            g_move(g, poly_.uv0, poly_.drag, (int)lroundf((m.x - poly_.grab[0]) / s), (int)lroundf((m.y - poly_.grab[1]) / s), c);
            g_on(g, c);
            poly_set_all(*L, g, poly_.drag == -2 ? (np > 1 ? "Move polygons' unwrap" : "Move a polygon's unwrap")
                                                 : (np > 1 ? "Move a corner of polygons' unwrap" : "Move a corner of a polygon's unwrap"));
        }
        if (!act) poly_.drag = -1;
        // 11.11.2026 (S37t): the turn by any angle - from the corners the turning began with (a drag, the wheel's scale, a
        // button, Undo begin it anew), wrapped to -180..180
        auto turn_now = [&]() { return poly_.turn_on && poly_.turn_last == row ? poly_.turn_deg : 0.0f; };
        auto turn_to = [&](float deg) {
            if (!poly_.turn_on || poly_.turn_last != row) {
                poly_.turn_on = true;
                poly_.turn_uv0 = row;
            }
            deg = remainderf(deg, 360.0f);
            std::vector<PolyUV> g = now_g;
            g_turn(g, poly_.turn_uv0, deg, c);
            g_on(g, c);
            poly_.turn_deg = deg;
            poly_set_all(*L, g, np > 1 ? "Turn polygons' unwrap" : "Turn a polygon's unwrap");
            g_row(g, poly_.turn_last);
        };
        // 10.11.2026 (S37c): the wheel over the texture scales the unwrap evenly about its middle, from the corners the wheeling
        // began with - so wheeling back brings the very corners back; a drag, a button, Undo begin it anew. (S37t) Shift+wheel turns
        // it: 5 degrees a notch, clockwise up (Ctrl+Shift: 1). 12.11.2026 (S46, the player: "scale along one axis, X or Y... make it
        // narrower"): with X held - only across, with Y held - only down (else what Scale's Wheel below has picked); Ctrl+wheel - the
        // zoom (above), so the finer scale is Alt+wheel now (1.02 a notch; Alt+Shift - 1 degree too)
        const ImGuiIO& wio = ImGui::GetIO();
        auto scale_now = [&](int k) { return poly_.wheel_on && poly_.wheel_last == row ? (k ? poly_.wheel_ky : poly_.wheel_kx) : 1.0f; };
        auto scale_by = [&](int axis, float step) {   // (S46) axis 0 both ways (the shape kept), 1 across, 2 down
            if (!poly_.wheel_on || poly_.wheel_last != row) {
                poly_.wheel_on = true;
                poly_.wheel_uv0 = row;
                poly_.wheel_kx = poly_.wheel_ky = 1;
            }
            std::vector<PolyUV> g = now_g;
            g_scale_xy(g, poly_.wheel_uv0, poly_.wheel_kx, poly_.wheel_ky, step, axis, c);
            g_on(g, c);
            poly_set_all(*L, g, np > 1 ? "Scale polygons' unwrap" : "Scale a polygon's unwrap");
            g_row(g, poly_.wheel_last);
        };
        const float wheel = wio.MouseWheel != 0 ? wio.MouseWheel : wio.KeyShift ? wio.MouseWheelH : 0.0f;
        if (hov && !act && wheel != 0 && wio.KeyAlt) ImGui::SetItemKeyOwner(ImGuiMod_Alt);   // (S46) Alt let go after it: not the window's menu layer
        if (hov && !act && wheel != 0 && !flat && wio.KeyShift)
            turn_to(turn_now() + wheel * (wio.KeyCtrl || wio.KeyAlt ? 1.0f : 5.0f));
        else if (hov && !act && wheel != 0 && wio.KeyCtrl && !wio.KeyShift) {   // (S46) the zoom at the mouse (laid out the next frame)
            poly_.zt[0] = (m.x - t0.x) / s;
            poly_.zt[1] = (m.y - t0.y) / s;
            poly_.zm[0] = m.x;
            poly_.zm[1] = m.y;
            poly_.zoom = std::clamp(poly_.zoom * powf(1.25f, wheel), 1.0f, std::max(1.0f, 128.0f / s0));
            poly_.zoom_at = true;
        } else if (hov && !act && wheel != 0 && !flat && !wio.KeyShift) {
            const bool keys = !wio.WantTextInput;
            scale_by(keys && ImGui::IsKeyDown(ImGuiKey_X) ? 1 : keys && ImGui::IsKeyDown(ImGuiKey_Y) ? 2 : poly_.wheel_axis, powf(wio.KeyAlt ? 1.02f : 1.1f, wheel));
        }
        if (hov && !act) ImGui::SetMouseCursor(near_k >= 0 ? ImGuiMouseCursor_Hand : inside ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Arrow);
        // (S46) the middle button dragged over the texture: the view with it (zoomed; kept on the texture the next frame)
        if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) poly_.pan = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) poly_.pan = false;
        if (poly_.pan) {
            poly_.at[0] -= wio.MouseDelta.x / s;
            poly_.at[1] -= wio.MouseDelta.y / s;
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
        dl->PushClipRect(ImVec2(a.x - 6, a.y - 6), ImVec2(a.x + sz.x + 6, a.y + sz.y + 6), true);
        for (int pass = 0; pass < 2; pass++)   // (S37k) the dark under all of them first: a shared edge stays yellow
            for (int i = 0, b = 0; i < np; b += now_g[(size_t)i].n, i++) {
                const int* o = poly_around(now_g[(size_t)i].n);
                ImVec2 pts[4];
                for (int k = 0; k < now_g[(size_t)i].n; k++) pts[k] = px(b + o[k]);
                dl->AddPolyline(pts, now_g[(size_t)i].n, pass ? kPolyLine : kPolyDark, ImDrawFlags_Closed, pass ? 2.0f : 4.0f);
            }
        if (!poly_flat(now)) {   // (S37c) its top in the room: cyan - what Rotate and Flip do is seen by it (S37k: the first one's)
            int ta = 0, tb = 1;
            poly_top_edge(now, ta, tb);
            dl->AddLine(px(ta), px(tb), kPolyDark, 6.0f);
            dl->AddLine(px(ta), px(tb), IM_COL32(90, 220, 255, 255), 3.5f);
        }
        // (S37k) a corner of the piece lights with the ones at its point of the room
        const int hk = poly_.drag >= 0 ? poly_.drag : poly_.drag == -1 && hov ? near_k : -1;
        const int16_t* hot_at = hk >= 0 && np > 1 ? g_xyz(now_g, hk) : nullptr;
        for (int k = 0; k < nc; k++) {
            const bool hot = k == hk || (hot_at && memcmp(g_xyz(now_g, k), hot_at, 6) == 0);
            dl->AddCircleFilled(px(k), 5.0f, kPolyDark);
            dl->AddCircleFilled(px(k), 3.5f, hot ? IM_COL32(255, 255, 255, 255) : kPolyLine);
        }
        dl->PopClipRect();
        if (flat)
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.3f, 1), "%s", np > 1 ? "All their corners are on one texel: pick a texture above, or Fill"
                                                                         : "All its corners are on one texel: pick a texture above, or Fill");
        else {   // (S46) the wheel's keys: X / Y held - one axis, Ctrl - the zoom; all of them in its tip
            ImGui::TextDisabled("%s", np > 1 ? "Drag: move (a corner: with theirs). Wheel: scale (X / Y held: one axis); Shift: turn; Ctrl: zoom. Cyan: the first one's top"
                                             : "Drag: move. Wheel: scale (X / Y held: one axis); Shift: turn; Ctrl: zoom. Cyan: its top in the room");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s%s", np > 1 ? "Drag inside: move all of them; a corner: it, with the corners at its point of the room\n" : "Drag inside: move all of it; a corner: it\n",
                                  "Wheel: scale about the middle, both ways; with X held only across, with Y held only down\n"
                                  "(Scale below: the boxes in % and the wheel's own axis); Alt+wheel: finer\n"
                                  "Shift+wheel: turn, 5 degrees a notch (Ctrl+Shift or Alt+Shift: 1)\n"
                                  "Ctrl+wheel: the texture zoomed at the mouse; the middle button dragged: the view moved; Whole: all of it again\n"
                                  "Cyan: its top in the room");
        }
        {   // 11.11.2026 (S37t): Angle - a slider (whole degrees) and a box to type the number in (as typed), then the label
            const float deg = turn_now();
            const float sp = sty.ItemInnerSpacing.x, bw = ImGui::CalcTextSize("-000.0").x + sty.FramePadding.x * 2.0f;
            const char* label = "Angle (°)";
            const std::string tip = std::string(np > 1 ? "Their unwrap turned by any angle about the middle of its box, as one" : "Its unwrap turned by any angle about the middle of its box") +
                                    ", clockwise +, kept on the texture.\n"
                                    "From its corners when the turning began: 0 brings them back. A drag, the wheel, a button or Undo begin it anew.\n"
                                    "Shift+wheel over the texture: 5 degrees a notch (Ctrl+Shift or Alt+Shift: 1)";
            ImGui::BeginDisabled(flat);
            ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - bw - sp * 2 - ImGui::CalcTextSize(label).x));
            float sv = deg;
            if (ImGui::SliderFloat("##polyturn", &sv, -180.0f, 180.0f, "", ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_NoInput)) {
                sv = std::round(sv);
                if (sv != deg) turn_to(sv);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip.c_str());
            ImGui::SameLine(0, sp);
            ImGui::SetNextItemWidth(bw);
            float tv = deg;
            if (ImGui::InputFloat("##polyturnt", &tv, 0.0f, 0.0f, "%.1f")) {
                tv = remainderf(tv, 360.0f);
                if (tv != deg) turn_to(tv);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ImGui::IsItemActive())
                ImGui::SetTooltip("%s", (tip + "\nClick: type the number (Enter: done)").c_str());
            ImGui::SameLine(0, sp);
            ImGui::TextUnformatted(label);
            ImGui::EndDisabled();
        }
        {   // 12.11.2026 (S46, the player: "scale along one axis, X or Y - make it narrower"): Scale - across (X) and down (Y), % of the
            // unwrap when the scaling began (the wheel's too; type the number in), and what the wheel scales by itself: both, X or Y
            const float sp = sty.ItemInnerSpacing.x, bw = ImGui::CalcTextSize("0000").x + sty.FramePadding.x * 2.0f;
            if (poly_.probe_sx > 0) {   // (the --poly-probe) the box X typed
                if (!flat) scale_by(1, poly_.probe_sx / 100.0f / scale_now(0));
                poly_.probe_sx = 0;
            }
            const std::string tip = std::string(np > 1 ? "Their unwrap" : "Its unwrap") +
                                    " scaled about the middle of its box, kept on the texture: X - across, Y - down,\n"
                                    "in % of it when the scaling began (100 brings it back). A drag, a turn, a button or Undo begin it anew.\n"
                                    "Click: type the number (Enter: done). The wheel with X or Y held: the same";
            ImGui::BeginDisabled(flat);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Scale %  X");
            for (int k = 0; k < 2; k++) {
                if (k) {
                    ImGui::SameLine(0, sp * 3);
                    ImGui::TextUnformatted("Y");
                }
                ImGui::SameLine(0, sp);
                ImGui::SetNextItemWidth(bw);
                const float was = scale_now(k) * 100.0f;
                float v = was;
                if (ImGui::InputFloat(k ? "##polysy" : "##polysx", &v, 0.0f, 0.0f, "%.0f") && v > 0.0f && v != was) scale_by(k + 1, v / was);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip.c_str());
            }
            ImGui::SameLine(0, sp * 4);
            ImGui::TextUnformatted("Wheel:");
            static const char* const kAxis[3] = {"both##polyax", "X##polyax", "Y##polyax"};
            for (int k = 0; k < 3; k++) {
                ImGui::SameLine(0, sp);
                ImGui::RadioButton(kAxis[k], &poly_.wheel_axis, k);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", "What the wheel over the texture scales: both ways (the shape kept), only across (X) or only down (Y).\n"
                                            "X or Y held with the wheel: that one at once. Alt+wheel: finer");
            }
            ImGui::EndDisabled();
        }
        auto act_on = [&](int op, const char* one, const char* many) {
            std::vector<PolyUV> g = now_g;
            if (op == 0) g_spread(g, c, false);
            else if (op == 1) g_spread(g, c, true);
            else if (op == 2) g_rotate(g, c);
            else g_flip(g);
            g_on(g, c);
            poly_set_all(*L, g, np > 1 ? many : one);
        };
        if (ImGui::Button("Fill")) act_on(0, "Fill a polygon's texture", "Fill polygons' texture");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", np > 1 ? "Their shape, unfolded over their shared edges, stretched over all of this texture"
                                           : "Its shape stretched over all of this texture");
        ImGui::SameLine();
        if (ImGui::Button("Fit")) act_on(1, "Fit a polygon's texture", "Fit polygons' texture");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", np > 1 ? "Their shape, unfolded over their shared edges, over this texture with its proportions, in the middle"
                                           : "Its shape over this texture with its proportions, in the middle");
        ImGui::SameLine();
        if (ImGui::Button("Rotate")) act_on(2, "Rotate a polygon's texture", "Rotate polygons' texture");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", np > 1 ? "Their unwrap turned 90 degrees clockwise on the texture, as one (the texture on them turns the other way)"
                                           : "Its unwrap turned 90 degrees clockwise on the texture (the texture on it turns the other way)");
        ImGui::SameLine();
        if (ImGui::Button("Flip")) act_on(3, "Flip a polygon's texture", "Flip polygons' texture");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", np > 1 ? "The texture mirrored on them, as one" : "The texture mirrored on it");
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(!changed);
    if (ImGui::Button("Revert###polygame")) poly_set_all(*L, game_g, np > 1 ? "Polygons' texture as in the game" : "Polygon texture as in the game");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", np > 1 ? "These polygons' texture as the disc has it" : "This polygon's texture as the disc has it");
    // 11.11.2026 (S37x, the player: "the texture is right in Display - a white lamp; when I go to something else, set the light, it
    // is lost, no longer white as assigned"): only a polygon with the window of the game's own lamps glows there (and in the game's
    // Room Lighting); Glows - the record's raw-texture bit: the texel as it is, as the game draws such a polygon
    if (np > 0) {
        int on = 0;
        for (const PolyUV& p : now_g) on += p.raw == 1 ? 1 : 0;
        bool glow = on == np;
        ImGui::SameLine();
        if (ImGui::Checkbox(on > 0 && on < np ? strfmt("Unshaded (%d of %d)###polyglow", on, np).c_str() : "Unshaded###polyglow", &glow)) {   // (S187) was Glows
            std::vector<PolyUV> g = now_g;
            for (PolyUV& p : g) p.raw = glow ? 1 : 0;
            poly_set_all(*L, g, glow ? (np > 1 ? "Polygons unshaded" : "A polygon unshaded") : (np > 1 ? "Polygons shaded" : "A polygon shaded"));
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Its texture as it is: bright, not shaded, not lit by the room's lamps (a lamp, a screen, a sign);\n"
                                    "it lights nothing around it - an Emissive area does.\n"
                                    "The game draws it so too (the polygon's raw-texture bit), Room Lighting on or off.");
    }
    // 12.11.2026 (S47, the player: "the textures go black here, but they are not alpha textures - textures with no mask, just such a
    // colour; the mod took it for alpha and made them see-through... an option in the material: this is an opaque material, a
    // colour, not a mask"): Opaque (polyuv.h; polygon_uv.json only): its texels the PS1 leaves see-through (0000) black
    if (np > 0) {
        int on = 0;
        for (const PolyUV& p : now_g) on += p.opq ? 1 : 0;
        bool opq = on == np;
        const std::string lab = on > 0 && on < np ? strfmt("Opaque (%d of %d)###polyopq", on, np) : std::string("Opaque###polyopq");
        const float need = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(lab.c_str(), nullptr, true).x;
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < need) ImGui::NewLine();   // the row too narrow for it: under it
        if (ImGui::Checkbox(lab.c_str(), &opq)) {
            std::vector<PolyUV> g = now_g;
            for (PolyUV& p : g) p.opq = opq ? 1 : 0;
            poly_set_all(*L, g, opq ? (np > 1 ? "Polygons are opaque" : "A polygon is opaque") : (np > 1 ? "Polygons are not opaque" : "A polygon is not opaque"));
        }
        const bool seen = ImGui::IsItemVisible();
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        const float r[4] = {r0.x, r0.y, r1.x, r1.y};
        for (int k = 0; k < 4; k++) poly_.opq_rect[k] = seen ? r[k] : 0.0f;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Black in its texture is a colour, not a mask: the texels the PS1 leaves see-through (0000) are drawn black.\n"
                                    "Saved in polygon_uv.json; the room's file is not changed by it.\n"
                                    "The game reads it at its start and when it takes the mod's files live.\n"
                                    "A piece copied from another room (a record of its own) does not get it in the game.");
    }
    int mine = 0;
    for (int i = 0; i < np; i++) mine += now_g[(size_t)i] != game_g[(size_t)i] ? 1 : 0;
    const int others = (int)E.polys.size() - mine;
    if (others > 0 && ImGui::TreeNode(strfmt("Other polygons changed in %s (%d)###polyall", poly_.f->stem.c_str(), others).c_str())) {
        if (ImGui::Button("All polygons as in the game")) {
            E.polys.clear();
            E.hist_next = "All polygons' textures as in the game";
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Every polygon of this room as the disc has it (Undo brings them back)");
        ImGui::TreePop();
    }
    ImGui::TextDisabled("%s", "Save writes it into the mod; the game shows it after the build");
    tool_end(kCatPoly, "polytex", box);
}

// ---------------------------------------------------------------- --poly-probe (checks)
// With --select ST --item pieces: a polygon of the room as it is with all its corners on one texel (else the largest one) - Polygon
// texture opened on it as the right button opens it; another texture of the room put on it, a corner moved, Rotate, Flip, Fit;
// Undo of each, Redo; Save -> polygon_uv.json; the room built into <dir> and the record read back; As in the game -> the file goes.
// (S37t) Angle: a box turned 30 and back, 90 as Rotate, the piece turned as one; Shift+wheel and Ctrl+Shift+wheel over the
// texture, Undo (3c_turn.png). (S37x) --item lights: Glows (x1-x3 png). (S46) one axis: X / Y held with the wheel, Scale's box X,
// Alt+wheel (finer; Alt let go - not the menu layer), Undo (3d_scale_x.png); the zoom: Ctrl+wheel near the middle (the texel under
// the mouse stays), the middle button's pan, Whole (3e_zoom.png). (S47) Opaque: the polygon on a texel the PS1 leaves see-through
// (0000) - a click and the view's numbers at the view's middle go through it (3f_see_through.png); Opaque's box clicked - they stop on
// it, the middle black (3g_opaque.png); Save, the build (the room's file not changed by it), Undo, As in the game. poly_probe.txt and
// the shots in <dir>
void App::poly_probe() {
    const fs::path dir = u8path(poly_probe_);
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    auto line = [&](const std::string& s) { poly_log_ += s + "\n"; };
    static int fails = 0;
    auto check = [&](bool ok, const std::string& what) {
        line(std::string(ok ? "PASS " : "FAIL ") + what);
        if (!ok) fails++;
    };
    auto finish = [&]() {
        line(strfmt("fails %d", fails));
        if (FILE* t = fopen(path_u8(dir / "poly_probe.txt").c_str(), "w")) {
            fputs(poly_log_.c_str(), t);
            fclose(t);
        }
        poly_probe_n_ = -1000;
    };
    static int n0 = -1;
    const bool ready = L && L->c.is_room && built_ == sel_ && pick_f_ == L->c.file && !pick_tris_.empty() &&
                       (sel_.k != K_DISPLAY || disp_pick_gen_ == pick_gen_);   // (S37m) Display: its own pick
    if (!ready || n0 < 0) {
        ++poly_probe_n_;
        if (ready && poly_probe_n_ > 30) n0 = poly_probe_n_;
        else if (poly_probe_n_ > 7200) {
            line("no room view");
            finish();
        }
        return;
    }
    const int n = ++poly_probe_n_ - n0;
    RoomEdit& E = L->ed;
    static PolyUV game, st[5];
    static int crop = -1;
    auto uvs = [](const PolyUV& p) {
        std::string s;
        for (int k = 0; k < p.n; k++) s += strfmt("%s%d,%d", k ? " " : "", p.uv[k * 2], p.uv[k * 2 + 1]);
        return s + strfmt(" (page %04X palette %04X)", p.tpage, p.clut);
    };
    auto polys_are = [&](const PolyUV* want) { return want ? E.polys.size() == 1 && E.polys[0] == *want : E.polys.empty(); };
    const fs::path file = room_mods_dir(*L->c.file) / "polygon_uv.json";
    // 11.11.2026 (S37u) --item coll: Regina walked by the keys in the view through a camera of the game and the ME camera
    // (ui_cams.cpp view_walk_probe)
    if (sel_.k == K_COLL) {
        if (view_walk_probe(*L, n, dir, line, check)) finish();
        return;
    }
    // 11.11.2026 (S37x, the player: "the texture is right in Display - a white lamp; when I go to something else, set the light, it
    // is lost, no longer white as assigned") --item lights: Lit "As in the game" baked; the window of the largest polygon the game
    // makes glow, a texel smaller all round (not a window of the game's lamps), put on the largest upright polygon lit by the map: lit
    // as a wall (x1_lamp_lit.png); Glows, Lit off: the texel as it is (x2_glows_plain.png); Glows, Lit "As in the game": the same,
    // not lit (x3_glows_lit.png); Save: "glows" in polygon_uv.json; the build: the record's raw-texture bit and colours 128, no other
    // byte of the room block changed but the record's texture; Glows off: its texture stays; As in the game: the file goes
    if (sel_.k == K_LIGHTS) {
        static int stg = 0, at = 0, wall_n = 3;
        static uint32_t wall_rec = 0;
        static PolyUV lamp, wall_g;
        static double c_lit = -1, c_tex = -1, c_glow = -1;
        auto centre = [&]() {   // the middle 9 x 9 pixels of the view's picture: their mean, 0..255
            std::vector<uint32_t> px;
            int w = 0, h = 0;
            if (!v3d_.read_rgba(px, w, h) || w < 9 || h < 9 || px.size() < (size_t)w * (size_t)h) return -1.0;
            double s = 0;
            for (int y = h / 2 - 4; y <= h / 2 + 4; y++)
                for (int x = w / 2 - 4; x <= w / 2 + 4; x++) {
                    const uint32_t p = px[(size_t)y * (size_t)w + (size_t)x];
                    s += ((p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255)) / 3.0;
                }
            return s / 81.0;
        };
        auto baked = [&]() {   // the view's mesh as it is now, its light baked and given to the view
            return gb_ && gb_->done.load() && gb_->ok && gb_mapsig_ == gb_->sig && gb_->sig == gb_want_ && gb_view_gen_ == view_gen_ &&
                   v3d_.mesh_gen() == view_gen_ && gb_flag_.size() == view_tris_.size();
        };
        struct WallNow {
            int tris = 0, raw = 0;
            uint8_t fl = 0;
            bool col80 = true, page = true;
        };
        auto wall_now = [&]() {   // the wall's triangles in the view's list: their flags, raw bits, colours, page
            WallNow r;
            for (size_t i = 0; i < view_tris_.size() && i < pick_tris_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                const MTri& t = view_tris_[i];
                if (q.kind != 0 || q.rec != wall_rec || q.group == 0xFFFF || (q.part != 0) != (wall_n == 4)) continue;
                r.tris++;
                r.raw += t.code & 1;
                if (i < gb_flag_.size()) r.fl |= gb_flag_[i];
                for (int k = 0; k < 3; k++) r.col80 = r.col80 && t.rgb[k] == 0x808080;
                r.page = r.page && t.tpage == lamp.tpage && t.clut == lamp.clut;
            }
            return r;
        };
        auto flags = [](uint8_t f) {
            std::string s;
            if (f & RL_GLOWS) s += " glows";
            if (f & RL_SCREEN) s += " screen";
            if (f & RL_RAW) s += " raw";
            if (f & RL_FLAT) s += " flat";
            return s.empty() ? std::string(" none (lit by the map)") : s;
        };
        auto timed_out = [&]() {
            if (n - at < 60 * 300) return false;
            check(false, strfmt("stage %d: the view or its bake did not come in 300 s", stg));
            finish();
            return true;
        };
        if (stg == 0) {   // Lit "As in the game", its bake of the room as it is
            ensure_edit(*L);
            lights_lit_ = true;
            lights_lit_mode_ = 0;
            if (at == 0) {
                at = n;
                if (!lights_game_src(*L)) {
                    check(false, "a light file for Lit \"As in the game\" (RoomBake lights)");
                    finish();
                    return;
                }
            }
            if (timed_out() || !baked() || n - at < 20) return;
            // the lamp: the largest polygon of the room the game makes glow; the wall: the largest upright one lit by the map
            struct Rec {
                float area = 0;
                float c[3] = {};
                float nrm[3] = {};
                int n = 3;
                uint8_t fl = 0;
            };
            std::map<uint32_t, Rec> by;
            for (size_t i = 0; i < pick_tris_.size() && i < gb_flag_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                if (q.kind != 0 || q.group == 0xFFFF || !q.rec) continue;
                const float nn[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
                const float len = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                if (len < 1e-3f) continue;
                Rec& r = by[q.rec];
                const float a = 0.5f * len;
                for (int k = 0; k < 3; k++) {
                    r.c[k] += a * (q.a[k] + (q.e1[k] + q.e2[k]) / 3);
                    r.nrm[k] += nn[k];
                }
                r.area += a;
                r.n = q.part ? 4 : 3;
                r.fl |= gb_flag_[i];
            }
            uint32_t lr = 0, wr = 0;
            int glow_n = 0, raw_n = 0;
            for (auto& kv : by) {
                const Rec& r = kv.second;
                const float nl = sqrtf(r.nrm[0] * r.nrm[0] + r.nrm[1] * r.nrm[1] + r.nrm[2] * r.nrm[2]);
                glow_n += (r.fl & RL_GLOWS) ? 1 : 0;
                raw_n += (r.fl & RL_RAW) ? 1 : 0;
                if ((r.fl & RL_GLOWS) && (!lr || r.area > by[lr].area)) lr = kv.first;
                if (!r.fl && nl > 1e-3f && fabsf(r.nrm[1] / nl) < 0.3f && (!wr || r.area > by[wr].area)) wr = kv.first;
            }
            line(strfmt("room %s, Lit \"As in the game\" baked: %d polygons of the room as it is, %d of them glow (the windows of the game's "
                        "lamps), %d raw",
                        L->c.file->stem.c_str(), (int)by.size(), glow_n, raw_n));
            if (!lr || !wr || !poly_game(*L, lr, by[lr].n, lamp) || !poly_game(*L, wr, by[wr].n, wall_g)) {
                check(false, strfmt("a lamp (+%X) and a wall (+%X) of the room", lr, wr));
                finish();
                return;
            }
            wall_rec = wr;
            wall_n = by[wr].n;
            int lo[2], hi[2];
            poly_box(lamp.uv, lamp.n, lo, hi);
            TexCrop c;   // the lamp's window a texel smaller all round: its texture, not the window of the game's lamps
            c.tpage = lamp.tpage;
            c.clut = lamp.clut;
            c.u0 = lo[0] + (hi[0] - lo[0] >= 4 ? 1 : 0);
            c.u1 = hi[0] - (hi[0] - lo[0] >= 4 ? 1 : 0);
            c.v0 = lo[1] + (hi[1] - lo[1] >= 4 ? 1 : 0);
            c.v1 = hi[1] - (hi[1] - lo[1] >= 4 ? 1 : 0);
            PolyUV w = wall_g;
            poly_spread(w, c, false);
            w.tpage = c.tpage;
            w.clut = c.clut;
            const bool set = poly_set(*L, w, "Texture of a polygon");
            const Rec& wb = by[wr];
            const float nl = sqrtf(wb.nrm[0] * wb.nrm[0] + wb.nrm[1] * wb.nrm[1] + wb.nrm[2] * wb.nrm[2]);
            float mid[3], eye[3];
            for (int k = 0; k < 3; k++) {
                mid[k] = wb.c[k] / wb.area;
                eye[k] = mid[k] - wb.nrm[k] / nl * 700.0f;   // its drawn side (e1 x e2 along the ray)
            }
            view_cam_ = -1;   // the free view
            v3d_.look_from(eye, mid);
            check(set, strfmt("the lamp +%X (%s, %.0f mm2, window %d,%d-%d,%d page %04X palette %04X); its texture put on the wall +%X (%s, "
                              "%.0f mm2): %s",
                              lr, lamp.n == 4 ? "a quad" : "a triangle", by[lr].area, lo[0], lo[1], hi[0], hi[1], lamp.tpage, lamp.clut, wr,
                              wall_n == 4 ? "a quad" : "a triangle", wb.area, uvs(w).c_str()));
            line(strfmt("  looking at the wall from %.0f %.0f %.0f, its middle %.0f %.0f %.0f", eye[0], eye[1], eye[2], mid[0], mid[1], mid[2]));
            stg = 1;
            at = n;
            return;
        }
        if (stg == 1) {   // the view made again with it, its light baked
            if (timed_out()) return;
            const WallNow wn = wall_now();
            if (n - at < 20 || !wn.tris || !wn.page || !baked()) return;
            stg = 2;
            at = n;
            return;
        }
        if (stg == 2) {
            if (n - at == 10) {
                const WallNow wn = wall_now();
                c_lit = centre();
                line(strfmt("  1. Lit \"As in the game\": the wall's %d triangles:%s, raw %d; the middle of the view %.1f", wn.tris, flags(wn.fl).c_str(),
                            wn.raw, c_lit));
                check(!(wn.fl & (RL_GLOWS | RL_RAW)), "the lamp's texture on the wall is not of the windows of the game's lamps: the map lights it "
                                                      "as a wall (the player's report)");
                snap_path = path_u8(dir / "x1_lamp_lit.png");
            }
            if (n - at == 14) {   // Glows, Lit off
                PolyUV w = poly_now(*L, wall_rec, wall_n);
                w.raw = 1;
                check(poly_set(*L, w, "A polygon glows") && E.polys.size() == 1 && E.polys[0].raw == 1, "Glows: the wall's entry raw 1");
                lights_lit_ = false;
                stg = 3;
                at = n;
            }
            return;
        }
        if (stg == 3) {   // the view made again: the wall's raw bit, its colours 128
            if (timed_out()) return;
            const WallNow wn = wall_now();
            if (n - at < 20 || !wn.tris || wn.raw != wn.tris || !wn.col80) return;
            stg = 4;
            at = n;
            return;
        }
        if (stg == 4) {
            if (n - at == 10) {
                c_tex = centre();
                line(strfmt("  2. Glows, Lit off: the middle of the view %.1f (the texel as it is)", c_tex));
                snap_path = path_u8(dir / "x2_glows_plain.png");
            }
            if (n - at == 14) {
                lights_lit_ = true;
                stg = 5;
                at = n;
            }
            return;
        }
        if (stg == 5) {   // Lit "As in the game" again: the mesh with the bit baked
            if (timed_out()) return;
            const WallNow wn = wall_now();
            if (n - at < 20 || !baked() || !(wn.fl & RL_RAW)) return;
            stg = 6;
            at = n;
            return;
        }
        if (stg == 6) {
            if (n - at == 10) {
                const WallNow wn = wall_now();
                c_glow = centre();
                line(strfmt("  3. Glows, Lit \"As in the game\": the wall's %d triangles:%s, raw %d, colours %s; the middle of the view %.1f", wn.tris,
                            flags(wn.fl).c_str(), wn.raw, wn.col80 ? "128" : "NOT 128", c_glow));
                check(wn.tris > 0 && wn.raw == wn.tris && wn.col80 && (wn.fl & RL_RAW) && !(wn.fl & RL_GLOWS),
                      "Glows: the view's triangles of the wall raw, colours 128; the map leaves them (raw)");
                check(c_tex > 0 && c_glow >= c_tex * 0.97 - 1.0 && c_glow <= c_tex * 1.35 + 8.0,
                      strfmt("Glows, Lit \"As in the game\": the texel as it is - %.1f, Lit off %.1f (before Glows: %.1f)", c_glow, c_tex, c_lit));
                check(c_lit >= 0 && c_lit < c_glow - 6.0, strfmt("before Glows the wall was darker than its texture: %.1f < %.1f (the player's grey lamp)",
                                                                 c_lit, c_glow));
                snap_path = path_u8(dir / "x3_glows_lit.png");
            }
            if (n - at == 14) {   // Save, the build: the record
                const bool saved = save_edit(*L, 9, false);
                json j;
                std::vector<PolyUV> back;
                std::string err;
                const bool read = poly_json_read(file, j) && polys_from_json(j, back, err);
                bool glows = false;
                if (read && j.contains("polygons"))
                    for (const json& x : j["polygons"]) glows = glows || (x.contains("glows") && x["glows"].is_boolean() && x["glows"].get<bool>());
                check(saved && read && back == E.polys && glows && !E.dirty_polys,
                      strfmt("Save: %s - \"glows\": true, %d polygon(s) read back the same", path_u8(file).c_str(), (int)back.size()));
                const fs::path dat = dir / u8path(L->c.file->stem + ".DAT");
                ConvertReport rep;
                const bool built = convert_room(disc_, *L->c.file, room_mods_dir(*L->c.file), dat, rep);
                for (const std::string& s : rep.lines)
                    if (s.find("polygon") != std::string::npos) line("  build: " + s);
                Bytes rawf;
                FileContent fc;
                const bool ok = built && read_file(dat, rawf) && analyze_raw(disc_, *L->c.file, rawf, fc) && fc.is_room;
                PolyUV got;
                const bool rec_ok = ok && poly_read(fc.blocks[(size_t)fc.room_block].data, wall_rec, wall_n, got) && !E.polys.empty() && got == E.polys[0];
                int other = -1, cmd = -1;
                bool col80 = false;
                if (ok) {   // the room block differs from the game's only in the record's u, v, page, palette, colours, command
                    const Bytes& a = L->c.blocks[(size_t)L->c.room_block].data;
                    const Bytes& b = fc.blocks[(size_t)fc.room_block].data;
                    const uint32_t rr = wall_rec, sz = wall_n == 4 ? 52u : 40u;
                    other = a.size() == b.size() ? 0 : 1;
                    for (size_t i = 0; i < std::min(a.size(), b.size()); i++) {
                        if (a[i] == b[i]) continue;
                        bool mine = i >= rr && i < rr + sz;
                        for (int k = 0; k < wall_n && mine; k++) mine = !(i >= rr + k * 8u && i < rr + k * 8u + 6);   // not its corners' xyz
                        if (!mine) other++;
                    }
                    if (b.size() >= (size_t)rr + sz) {
                        cmd = b[rr + (wall_n == 4 ? 39u : 31u)];
                        col80 = true;
                        for (uint32_t k = 0; k < (uint32_t)wall_n; k++)
                            for (uint32_t q = 0; q < 3; q++) col80 = col80 && b[rr + (wall_n == 4 ? 36u : 28u) + k * 4 + q] == 0x80;
                    }
                }
                check(rec_ok && other == 0 && cmd >= 0 && (cmd & 1) && col80,
                      strfmt("the build: %s, errors %d; the record there %s, its command %02X (raw-texture bit %s), its colours %s; other bytes "
                             "of the room block changed: %d",
                             built ? "ok" : "failed", rep.errors, ok ? uvs(got).c_str() : "not read", cmd & 255, cmd >= 0 && (cmd & 1) ? "set" : "NOT set",
                             col80 ? "128" : "NOT 128", other));
                stg = 7;
                at = n;
            }
            return;
        }
        if (stg == 7) {
            if (n - at == 4) {   // Glows off: the wall keeps its texture; As in the game: the file goes
                PolyUV w = poly_now(*L, wall_rec, wall_n);
                w.raw = wall_g.raw;
                const bool off = poly_set(*L, w, "A polygon does not glow") && E.polys.size() == 1 && E.polys[0].raw == wall_g.raw;
                const bool back_game = poly_set(*L, wall_g, "Polygon texture as in the game") && E.polys.empty();
                const bool saved = save_edit(*L, 9, false);
                std::error_code ec;
                check(off && back_game && saved && !fs::exists(file, ec),
                      "Glows off: its texture stays; As in the game, Save: none changed, polygon_uv.json gone");
            }
            if (n - at == 10) finish();
            return;
        }
        return;
    }
    // 11.11.2026 (S37m) --item display: the window's piece is the view's pick, live. Polygon texture with nothing picked (the
    // polygon of the right button picked, it alone), + All connected (picked in the view too); the upper half of them picked with
    // the window open (the window: them), a texture put on them (the lower ones as in the game); the lower half picked, the texture
    // put on them (the upper ones as they were); nothing picked (the window open, empty); + Around into the pick; the right button
    // looking up at a polygon's face from under it (no floor, no ground on the way): the view's menu opens, at the polygon's point.
    // Undo of both textures
    if (sel_.k == K_DISPLAY) {
        static uint32_t r0 = 0, up_rec = 0;
        static std::vector<uint32_t> all_r, up_r, lo_r;
        static std::vector<PolyUV> up_t, lo_t;
        static std::map<uint32_t, int> nof;
        static int dc = -1, menus0 = 0;
        static float eye[3], mid[3];
        auto pick_of = [&](const std::vector<uint32_t>& recs) {   // these polygons picked, as clicks pick them
            disp_sel_.clear();
            disp_twins_.clear();
            for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++)
                if (disp_keys_[i].tq && std::find(recs.begin(), recs.end(), pick_tris_[i].rec) != recs.end()) disp_sel_.insert(disp_keys_[i]);
        };
        auto win_r = [&]() {   // the window's piece
            std::vector<uint32_t> v;
            if (poly_.open && !poly_.none) {
                v.push_back(poly_.rec);
                for (const PolyWin::More& m : poly_.more) v.push_back(m.rec);
            }
            std::sort(v.begin(), v.end());
            return v;
        };
        auto pick_r = [&]() {   // the polygons of the view's pick
            std::set<uint32_t> s;
            for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++)
                if (disp_keys_[i].tq && pick_tris_[i].rec && pick_tris_[i].group != 0xFFFF && disp_sel_.count(disp_keys_[i])) s.insert(pick_tris_[i].rec);
            return std::vector<uint32_t>(s.begin(), s.end());
        };
        auto now_of = [&](const std::vector<uint32_t>& recs) {
            std::vector<PolyUV> v;
            for (uint32_t r : recs) v.push_back(poly_now(*L, r, nof[r]));
            return v;
        };
        auto game_of = [&](const std::vector<uint32_t>& recs) {
            std::vector<PolyUV> v;
            for (uint32_t r : recs) {
                PolyUV g;
                poly_game(*L, r, nof[r], g);
                v.push_back(g);
            }
            return v;
        };
        auto names = [](const std::vector<uint32_t>& v) {
            std::string s;
            for (uint32_t r : v) s += strfmt(" +%X", r);
            return s;
        };
        auto box_on = [](const std::vector<PolyUV>& g, const TexCrop& t) {   // all on its page, inside its box
            for (const PolyUV& p : g) {
                if (p.tpage != t.tpage || p.clut != t.clut) return false;
                for (int k = 0; k < p.n; k++)
                    if (p.uv[k * 2] < t.u0 || p.uv[k * 2] > t.u1 || p.uv[k * 2 + 1] < t.v0 || p.uv[k * 2 + 1] > t.v1) return false;
            }
            return true;
        };
        auto apart_of = [](const std::vector<PolyUV>& a, const std::vector<PolyUV>& b, bool self, int& pairs) {
            int apart = 0;   // the corners at one point of the room apart on the texture (self: within a)
            pairs = 0;
            for (size_t i = 0; i < a.size(); i++)
                for (size_t j = self ? i + 1 : 0; j < (self ? a.size() : b.size()); j++) {
                    const PolyUV& x = a[i];
                    const PolyUV& y = self ? a[j] : b[j];
                    for (int s = 0; s < x.n; s++)
                        for (int t = 0; t < y.n; t++)
                            if (memcmp(&x.xyz[s * 3], &y.xyz[t * 3], 6) == 0) {
                                pairs++;
                                apart += x.uv[s * 2] != y.uv[t * 2] || x.uv[s * 2 + 1] != y.uv[t * 2 + 1] ? 1 : 0;
                            }
                }
            return apart;
        };
        if (n == 1) {
            ensure_edit(*L);
            std::map<uint32_t, float> area;
            std::map<uint32_t, int> at;
            for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                if (q.kind != 0 || q.group == 0xFFFF || !q.rec || !disp_keys_[i].tq) continue;
                const float cx = q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], cy = q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], cz = q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0];
                area[q.rec] += 0.5f * sqrtf(cx * cx + cy * cy + cz * cz);
                if (!at.count(q.rec) && q.part != 2) at[q.rec] = (int)i;
            }
            for (const auto& kv : at)
                if (!r0 || area[kv.first] > area[r0]) r0 = kv.first;
            if (const char* e = getenv("DCME_POLY_REC")) {
                const uint32_t r = (uint32_t)strtoul(e, nullptr, 16);
                if (at.count(r)) r0 = r;
            }
            if (!r0) {
                line("no polygon");
                finish();
                return;
            }
            disp_sel_.clear();
            disp_twins_.clear();
            const PickTri& q = pick_tris_[(size_t)at[r0]];
            MeshHit h;
            h.ok = true;
            h.f = L->c.file;
            h.tri = at[r0];
            h.tpage = q.tpage;
            h.clut = q.clut;
            h.group = q.group;
            h.rec = r0;
            h.mesh = pick_mesh_;
            tex_hit_ = h;
            poly_open();
            check(poly_.open && !poly_.none && poly_.rec == r0 && poly_.more.empty() && pick_r() == std::vector<uint32_t>{r0},
                  strfmt("Display, nothing picked: Polygon texture on +%X (%s) - the window and the view's pick are it alone (%d picked)", r0,
                         poly_.n == 4 ? "a quad" : "a triangle", (int)disp_sel_.size()));
        }
        if (!poly_.open && n > 1 && n < 46) {
            check(false, "the window closed by itself");
            finish();
            return;
        }
        if (n == 4) {   // + All connected, as its button: picked in the view too
            int k = 0;
            for (int r = 0, d = 0; r < 200 && (d = poly_grow(*L)) > 0; r++) k += d;
            if (k) poly_pick_put();
            all_r = win_r();
            nof.clear();
            nof[poly_.rec] = poly_.n;
            for (const PolyWin::More& m : poly_.more) nof[m.rec] = m.n;
            check(k > 0 && pick_r() == all_r, strfmt("+ All connected: +%d, the window %d polygons, the view's pick %d of them:%s", k, (int)all_r.size(),
                                                      (int)pick_r().size(), names(all_r).c_str()));
            poly_focus();
        }
        if (n == 8) snap_path = path_u8(dir / "1_piece.png");
        if (n == 10) {   // the upper half of them picked (by their middles; the game's y grows down)
            std::vector<std::pair<float, uint32_t>> ys;
            for (uint32_t r : all_r) {
                float s = 0;
                int c = 0;
                for (const PickTri& q : pick_tris_)
                    if (q.rec == r && q.kind == 0) {
                        s += q.a[1] + (q.e1[1] + q.e2[1]) / 3;
                        c++;
                    }
                ys.push_back({c ? s / c : 0.0f, r});
            }
            std::sort(ys.begin(), ys.end());
            up_r.clear();
            lo_r.clear();
            for (size_t i = 0; i < ys.size(); i++) (i < ys.size() / 2 ? up_r : lo_r).push_back(ys[i].second);
            std::sort(up_r.begin(), up_r.end());
            std::sort(lo_r.begin(), lo_r.end());
            pick_of(up_r);
            line(strfmt("  the upper ones:%s; the lower ones:%s", names(up_r).c_str(), names(lo_r).c_str()));
        }
        if (n == 12)
            check(!up_r.empty() && win_r() == up_r, strfmt("the upper %d picked with the window open: the window has them (%d), no reopening", (int)up_r.size(),
                                                            (int)win_r().size()));
        if (n == 14) snap_path = path_u8(dir / "2_upper.png");
        const auto& dcr = part_crops(*L, 10000 + std::max(poly_.mesh, 0));
        if (n == 16) {   // the largest texture of the room that is not the first one's, as a click on it in the strip
            const PolyUV f0 = poly_now(*L, poly_.rec, poly_.n);
            for (size_t k = 0; k < dcr.size(); k++)
                if ((dcr[k].tpage != f0.tpage || dcr[k].clut != f0.clut) && (dc < 0 || dcr[k].w() * dcr[k].h() > dcr[(size_t)dc].w() * dcr[(size_t)dc].h()))
                    dc = (int)k;
            const bool ok = poly_assign(*L, dc);
            up_t = now_of(up_r);
            int pairs = 0;
            const int apart = apart_of(up_t, up_t, true, pairs);
            check(ok && dc >= 0 && box_on(up_t, dcr[(size_t)dc]) && apart == 0 && now_of(lo_r) == game_of(lo_r),
                  strfmt("texture #%02d on the upper ones: all on it, in its box, their corners at one point together %d of %d; the lower ones as in the game",
                         dc, pairs - apart, pairs));
        }
        if (n == 20) snap_path = path_u8(dir / "3_upper_texture.png");
        if (n == 22) pick_of(lo_r);
        if (n == 24)
            check(!lo_r.empty() && win_r() == lo_r && now_of(up_r) == up_t,
                  strfmt("the lower %d picked: the window has them (%d); the upper ones keep their texture", (int)lo_r.size(), (int)win_r().size()));
        if (n == 26) snap_path = path_u8(dir / "4_lower.png");
        if (n == 28) {
            const bool ok = poly_assign(*L, dc);
            lo_t = now_of(lo_r);
            int pairs = 0, seam = 0;
            const int apart = apart_of(lo_t, lo_t, true, pairs);
            const int cut = apart_of(up_t, lo_t, false, seam);
            check(ok && dc >= 0 && box_on(lo_t, dcr[(size_t)dc]) && apart == 0 && now_of(up_r) == up_t,
                  strfmt("the texture on the lower ones: all on it, their corners at one point together %d of %d; the upper ones as they were; "
                         "between the two: %d of %d corners apart (the cut)", pairs - apart, pairs, cut, seam));
        }
        if (n == 32) snap_path = path_u8(dir / "5_lower_texture.png");
        if (n == 34) {   // nothing picked (Esc, Unpick)
            disp_sel_.clear();
            disp_twins_.clear();
        }
        if (n == 36) check(poly_.open && poly_.none && win_r().empty() && poly_member(tex_hit_) == -2, "nothing picked: the window stays open, empty");
        if (n == 38) snap_path = path_u8(dir / "6_none.png");
        if (n == 40) pick_of(std::vector<uint32_t>{r0});
        if (n == 42) check(win_r() == std::vector<uint32_t>{r0}, strfmt("+%X picked again: the window has it", r0));
        if (n == 44) {   // + Around, as its button
            const int k = poly_grow(*L);
            if (k) poly_pick_put();
            check(k > 0 && pick_r() == win_r() && (int)win_r().size() == 1 + k,
                  strfmt("+ Around: +%d, the view's pick %d - the window's piece", k, (int)pick_r().size()));
        }
        if (n == 46) poly_.open = false;
        if (n == 48) {   // a face seen from under it: the eye under it, the view up at it - no floor of the game, no ground (y 0) on the way
            up_rec = 0;
            float best = 0;
            for (size_t i = 0; i < pick_tris_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                if (q.kind != 0 || !q.rec || q.group == 0xFFFF) continue;
                float nn[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
                const float len = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                if (len < 1e-3f) continue;
                for (float& v : nn) v /= len;
                if (fabsf(nn[1]) < 0.7f) continue;
                const float m[3] = {q.a[0] + (q.e1[0] + q.e2[0]) / 3, q.a[1] + (q.e1[1] + q.e2[1]) / 3, q.a[2] + (q.e1[2] + q.e2[2]) / 3};
                const float o[3] = {m[0] - nn[0] * 900, m[1] - nn[1] * 900, m[2] - nn[2] * 900};   // its drawn side (e1 x e2 along the ray)
                float p[3];
                if (o[1] * nn[1] <= 0 || floor_hit(L->c.room, o, nn, p)) continue;   // looking down: the ground or a floor is on the way
                const float score = 0.5f * len * (std::binary_search(all_r.begin(), all_r.end(), q.rec) ? 100.0f : 1.0f);
                if (0.5f * len < 3000 || score <= best) continue;
                best = score;
                up_rec = q.rec;
                memcpy(eye, o, sizeof eye);
                memcpy(mid, m, sizeof mid);
            }
            if (up_rec) {
                view_cam_ = -1;   // the free view
                v3d_.look_from(eye, mid);
                line(strfmt("  looking up at +%X from under it: the eye %.0f %.0f %.0f, its middle %.0f %.0f %.0f", up_rec, eye[0], eye[1], eye[2], mid[0], mid[1],
                            mid[2]));
            } else check(false, "no face to look up at");
        }
        if (n == 50 && up_rec) {   // the right button let go over its middle, as the player clicks
            float sx = 0, sy = 0;
            const bool on = v3d_.project(mid[0], mid[1], mid[2], sx, sy);
            menus0 = room_menu_n_;
            ImGui::GetIO().AddMousePosEvent(view_img_[0] + sx, view_img_[1] + sy);
            line(strfmt("  the mouse at %.0f %.0f of the view (%s)", sx, sy, on ? "on the screen" : "OFF the screen"));
        }
        if (n == 51 && up_rec) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        if (n == 52 && up_rec) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, false);
        if (n == 55 && up_rec) {
            const float dd = sqrtf((add_at_[0] - tex_hit_.p[0]) * (add_at_[0] - tex_hit_.p[0]) + (add_at_[1] - tex_hit_.p[1]) * (add_at_[1] - tex_hit_.p[1]) +
                                   (add_at_[2] - tex_hit_.p[2]) * (add_at_[2] - tex_hit_.p[2]));
            check(room_menu_n_ > menus0 && tex_hit_.ok && !add_floor_ && dd < 0.5f,
                  strfmt("the right button looking up at +%X: the view's menu opened %d time(s), at the polygon's point %.0f %.0f %.0f (the hit +%X, "
                         "%.0f mm away; not the game's floor)",
                         up_rec, room_menu_n_ - menus0, add_at_[0], add_at_[1], add_at_[2], tex_hit_.rec, tex_hit_.dist));
        }
        if (n == 56 && up_rec) snap_path = path_u8(dir / "7_menu_up.png");
        if (n == 58) ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        if (n == 59) ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        if (n == 62 || n == 66) hist_undo();
        if (n == 70) {
            check(E.polys.empty(), strfmt("Undo of both textures: the room as in the game (%d polygons changed)", (int)E.polys.size()));
            const std::vector<PolyUV> left = E.polys;
            for (const PolyUV& p : left) {
                PolyUV g;
                if (poly_game(*L, p.rec, p.n, g)) poly_set(*L, g, "Polygon texture as in the game");
            }
        }
        // 11.11.2026 (S37z, the player: "F - zoom and centring on the picked polygons"): the 4 of + All connected picked, the room
        // fitted from afar, the mouse over the view, F: the view about their middle, as close as view_focus_polys puts it
        // (8_f_close.png); none picked, F: the whole room again (farther)
        static float f_mid[3] = {0, 0, 0}, f_size = 0;
        auto eye_dist = [&](float* tg) {
            float e[3], t[3];
            v3d_.eye_mm(e);
            v3d_.target_mm(t);
            if (tg) memcpy(tg, t, sizeof t);
            return sqrtf((e[0] - t[0]) * (e[0] - t[0]) + (e[1] - t[1]) * (e[1] - t[1]) + (e[2] - t[2]) * (e[2] - t[2]));
        };
        if (n == 72) {
            pick_of(all_r);
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            int nt = 0;
            for (size_t i = 0; i < pick_tris_.size() && i < disp_keys_.size(); i++) {
                if (!disp_keys_[i].tq || !disp_sel_.count(disp_keys_[i])) continue;
                const PickTri& q = pick_tris_[i];
                nt++;
                for (int k = 0; k < 3; k++)
                    for (int r = 0; r < 3; r++) {
                        const float v = q.a[r] + (k == 1 ? q.e1[r] : k == 2 ? q.e2[r] : 0.0f);
                        lo[r] = std::min(lo[r], v);
                        hi[r] = std::max(hi[r], v);
                    }
            }
            const float d = nt ? sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])) : 0.0f;
            for (int r = 0; r < 3; r++) f_mid[r] = (lo[r] + hi[r]) * 0.5f;
            f_size = std::max(300.0f, 1.25f * d);
            view_fit(L->c);   // from afar first
            std::vector<uint32_t> px;
            int w = 0, h = 0;
            v3d_.read_rgba(px, w, h);
            ImGui::GetIO().AddMousePosEvent(view_img_[0] + (float)w * 0.5f, view_img_[1] + (float)h * 0.5f);
            line(strfmt("  F: %d polygons picked (%d triangles), their middle %.0f %.0f %.0f, %.0f mm across; the view %dx%d", (int)disp_sel_.size(), nt,
                        f_mid[0], f_mid[1], f_mid[2], d, w, h));
        }
        static float far0 = 0;
        if (n == 74) {
            far0 = eye_dist(nullptr);
            ImGui::GetIO().AddKeyEvent(ImGuiKey_F, true);
        }
        if (n == 75) ImGui::GetIO().AddKeyEvent(ImGuiKey_F, false);
        if (n == 78) {
            float t[3];
            const float dist = eye_dist(t);
            const float off = sqrtf((t[0] - f_mid[0]) * (t[0] - f_mid[0]) + (t[1] - f_mid[1]) * (t[1] - f_mid[1]) + (t[2] - f_mid[2]) * (t[2] - f_mid[2]));
            const float want = 1.6f * f_size;
            check(f_size > 0 && off < 2.0f && fabsf(dist - want) < 0.01f * want + 2.0f && view_cam_ < 0,
                  strfmt("F with them picked: the view about their middle (%.1f mm off), its eye %.0f mm from it (%.0f wanted; before F %.0f)", off, dist,
                         want, far0));
            snap_path = path_u8(dir / "8_f_close.png");
        }
        if (n == 80) {
            disp_sel_.clear();
            disp_twins_.clear();
        }
        if (n == 82) ImGui::GetIO().AddKeyEvent(ImGuiKey_F, true);
        if (n == 83) ImGui::GetIO().AddKeyEvent(ImGuiKey_F, false);
        if (n == 86) {
            const float dist = eye_dist(nullptr);
            check(fabsf(dist - far0) < 2.0f, strfmt("F with none picked: the whole room again, the eye %.0f mm away (the room's fit %.0f)", dist, far0));
        }
        if (n == 88) finish();
        return;
    }
    if (n == 1) {
        ensure_edit(*L);
        struct Cand { int i = -1; float area = 0; bool flat = true; };
        std::map<uint32_t, Cand> by;   // the records of the room as it is: the first triangle of each, its area, its corners on one texel
        for (size_t i = 0; i < pick_tris_.size(); i++) {
            const PickTri& q = pick_tris_[i];
            if (q.kind != 0 || q.group == 0xFFFF || !q.rec) continue;
            const float cx = q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], cy = q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], cz = q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0];
            const bool flat = q.uv[0] == q.uv[2] && q.uv[0] == q.uv[4] && q.uv[1] == q.uv[3] && q.uv[1] == q.uv[5];
            Cand& c = by[q.rec];
            c.area += 0.5f * sqrtf(cx * cx + cy * cy + cz * cz);
            c.flat = c.flat && flat;
            if (c.i < 0 && q.part != 2) c.i = (int)i;
        }
        int flat_n = 0;
        uint32_t fr = 0, br = 0;
        for (auto& kv : by) {
            if (kv.second.i < 0) continue;
            if (kv.second.flat && (!fr || kv.second.area > by[fr].area)) fr = kv.first;
            if (kv.second.flat) flat_n++;
            if (!br || kv.second.area > by[br].area) br = kv.first;
        }
        line(strfmt("room %s: %d polygons of the room as it is, %d of them with all corners on one texel", L->c.file->stem.c_str(), (int)by.size(), flat_n));
        uint32_t rec = fr ? fr : br;
        if (const char* e = getenv("DCME_POLY_REC")) {   // (S37k) another one to begin with: its record (hex), if the room has it
            const uint32_t r = (uint32_t)strtoul(e, nullptr, 16);
            if (by.count(r) && by[r].i >= 0) rec = r;
        }
        if (!rec) {
            line("no polygon");
            finish();
            return;
        }
        const PickTri& q = pick_tris_[(size_t)by[rec].i];
        MeshHit h;
        h.ok = true;
        h.f = L->c.file;
        h.tri = by[rec].i;
        h.kind = q.kind;
        h.owner = q.owner;
        h.tpage = q.tpage;
        h.clut = q.clut;
        h.group = q.group;
        h.rec = q.rec;
        h.mesh = pick_mesh_;
        tex_hit_ = h;
        poly_open();
        check(poly_.open && poly_.rec == rec, strfmt("Polygon texture opened on %s +%X (%s, %.0f mm2): \"%s\"", poly_.n == 4 ? "a quad" : "a triangle", rec,
                                                     fr ? "its corners on one texel" : "the largest", by[rec].area, poly_.who.c_str()));
        poly_game(*L, rec, poly_.n, game);
        line("  the game's: " + uvs(game));
        const float c[3] = {q.a[0] + (q.e1[0] + q.e2[0]) / 3, q.a[1] + (q.e1[1] + q.e2[1]) / 3, q.a[2] + (q.e1[2] + q.e2[2]) / 3};
        v3d_.focus(c[0], c[1], c[2], std::max(2500.0f, sqrtf(by[rec].area) * 5));
    }
    if (!poly_.open && n > 1 && n < 100) {
        check(false, "the window closed by itself");
        finish();
        return;
    }
    if (n == 8) snap_path = path_u8(dir / "1_open.png");
    if (n == 10) {   // the largest texture of the room that is not its own
        const auto& cr = part_crops(*L, 10000 + poly_.mesh);
        for (size_t k = 0; k < cr.size(); k++)
            if ((cr[k].tpage != game.tpage || cr[k].clut != game.clut) && (crop < 0 || cr[k].w() * cr[k].h() > cr[(size_t)crop].w() * cr[(size_t)crop].h()))
                crop = (int)k;
        const bool ok = poly_assign(*L, crop);
        st[0] = poly_now(*L, poly_.rec, poly_.n);
        const TexCrop& t = cr[(size_t)std::max(crop, 0)];
        int lo[2] = {255, 255}, hi[2] = {0, 0};
        for (int k = 0; k < st[0].n; k++)
            for (int a = 0; a < 2; a++) {
                lo[a] = std::min(lo[a], (int)st[0].uv[k * 2 + a]);
                hi[a] = std::max(hi[a], (int)st[0].uv[k * 2 + a]);
            }
        check(ok && st[0].tpage == t.tpage && st[0].clut == t.clut && lo[0] == t.u0 && hi[0] == t.u1 && lo[1] == t.v0 && hi[1] == t.v1 && polys_are(&st[0]),
              strfmt("texture #%02d %dx%d put on it, spread over all of it: %s", crop, t.w(), t.h(), uvs(st[0]).c_str()));
    }
    if (n == 14) {   // the view made again with it: its triangles there have the new corners and page
        static const int ord[3][3] = {{0, 1, 2}, {0, 1, 2}, {1, 3, 2}};
        int seen = 0, right = 0;
        for (const PickTri& q : pick_tris_) {
            if (q.rec != poly_.rec || q.group != poly_.group || q.kind > 2) continue;
            seen++;
            bool ok = q.tpage == st[0].tpage && q.clut == st[0].clut;
            for (int k = 0; k < 3 && ok; k++)
                ok = q.uv[k * 2] == st[0].uv[ord[q.part][k] * 2] && q.uv[k * 2 + 1] == st[0].uv[ord[q.part][k] * 2 + 1];
            right += ok ? 1 : 0;
        }
        check(seen > 0 && right == seen, strfmt("the view: %d of its %d triangles with the new texture", right, seen));
    }
    if (n == 16) snap_path = path_u8(dir / "2_texture.png");
    const auto& cr = part_crops(*L, 10000 + poly_.mesh);
    const TexCrop* tc = crop >= 0 && crop < (int)cr.size() ? &cr[(size_t)crop] : nullptr;
    if (n == 20 && tc) {
        PolyUV p = st[0];
        poly_move(st[0].uv, p.uv, p.n, 0, -(tc->w() / 4), -(tc->h() / 4), *tc);   // corner 0 towards the middle (or out, kept inside)
        if (p == st[0]) poly_move(st[0].uv, p.uv, p.n, 0, tc->w() / 4, tc->h() / 4, *tc);
        const bool ok = poly_set(*L, p, "Move a corner of a polygon's unwrap");
        st[1] = poly_now(*L, poly_.rec, poly_.n);
        check(ok && st[1] == p && polys_are(&st[1]), "corner 0 moved: " + uvs(st[1]));
    }
    if (n == 26 && tc) {
        PolyUV p = st[1];
        poly_rotate(p, *tc);
        const bool ok = poly_set(*L, p, "Rotate a polygon's texture");
        st[2] = poly_now(*L, poly_.rec, poly_.n);
        check(ok && st[2] == p, "Rotate: " + uvs(st[2]));
        // 10.11.2026 (S37c): Rotate turns the outline, the wheel's scale - on a box 20 x 10 in the texture's middle (no history)
        PolyUV t = st[1];
        const int cx = (tc->u0 + tc->u1) / 2, cy = (tc->v0 + tc->v1) / 2;
        const int box[4][2] = {{cx - 10, cy - 5}, {cx + 10, cy - 5}, {cx - 10, cy + 5}, {cx + 10, cy + 5}};
        for (int k = 0; k < t.n; k++) {
            t.uv[k * 2] = (uint8_t)box[k][0];
            t.uv[k * 2 + 1] = (uint8_t)box[k][1];
        }
        auto dims = [&](const PolyUV& q) {
            int lo[2], hi[2];
            poly_box(q.uv, q.n, lo, hi);
            return strfmt("%dx%d at %d,%d", hi[0] - lo[0], hi[1] - lo[1], (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2);
        };
        PolyUV r = t;
        poly_rotate(r, *tc);
        const std::string d1 = dims(r);
        const bool top_right = r.uv[0] == cx + 5 && r.uv[1] == cy - 10;   // its top-left corner now at the top right
        for (int k = 0; k < 3; k++) poly_rotate(r, *tc);
        check(d1 == strfmt("10x20 at %d,%d", cx, cy) && top_right && r == t,
              "Rotate turns the outline clockwise: 20x10 -> " + d1 + (top_right ? ", its top-left corner at the top right" : ", corner 0 elsewhere") +
                  (r == t ? "; four turns: the very corners back" : "; four turns: NOT back"));
        {   // 11.11.2026 (S37t): Angle on the box - 30 degrees (its top-left corner up and to the right), 0 from the same corners, 90
            std::vector<PolyUV> g30(1, t), g0(1, t), g90(1, t);
            std::vector<uint8_t> base;
            g_row(g30, base);
            g_turn(g30, base, 30.0f, *tc);
            g_turn(g0, base, 0.0f, *tc);
            g_turn(g90, base, 90.0f, *tc);
            PolyUV r90 = t;
            poly_rotate(r90, *tc);
            int lo[2], hi[2];
            poly_box(g30[0].uv, g30[0].n, lo, hi);
            const bool in = lo[0] >= tc->u0 && hi[0] <= tc->u1 && lo[1] >= tc->v0 && hi[1] <= tc->v1;
            const bool c0 = g30[0].uv[0] == cx - 6 && g30[0].uv[1] == cy - 9;   // (-10, -5) turned 30 clockwise: (-6.2, -9.3)
            check(c0 && in && abs((lo[0] + hi[0]) - 2 * cx) <= 1 && abs((lo[1] + hi[1]) - 2 * cy) <= 1 && g0[0] == t && g90[0] == r90,
                  strfmt("Angle 30: %s - its top-left corner at %+d,%+d (clockwise: -6,-9), on the texture %s; back to 0 from its corners: %s; 90: %s",
                         dims(g30[0]).c_str(), g30[0].uv[0] - cx, g30[0].uv[1] - cy, in ? "yes" : "NO", g0[0] == t ? "the very corners" : "NOT them",
                         g90[0] == r90 ? "as Rotate" : "NOT as Rotate"));
        }
        PolyUV s2 = t, s5 = t, s1 = t, sb = t;
        const float k2 = poly_scale(t.uv, s2.uv, t.n, 2.0f, *tc), k5 = poly_scale(t.uv, s5.uv, t.n, 0.5f, *tc);
        poly_scale(t.uv, s1.uv, t.n, 1.0f, *tc);
        const float kb = poly_scale(t.uv, sb.uv, t.n, 1000.0f, *tc);
        int lo[2], hi[2];
        poly_box(sb.uv, sb.n, lo, hi);
        check(dims(s2) == strfmt("40x20 at %d,%d", cx, cy) && dims(s5) == strfmt("10x5 at %d,%d", cx, cy) && s1 == t && k2 == 2.0f && k5 == 0.5f &&
                  lo[0] >= tc->u0 && hi[0] <= tc->u1 && lo[1] >= tc->v0 && hi[1] <= tc->v1 && kb < 1000.0f,
              strfmt("scale about its middle: x2 %s, x0.5 %s, x1 the same; x1000 kept to the texture: x%.1f, %s", dims(s2).c_str(), dims(s5).c_str(), kb,
                     dims(sb).c_str()));
    }
    if (n == 32) {
        PolyUV p = st[2];
        poly_flip(p);
        const bool ok = poly_set(*L, p, "Flip a polygon's texture");
        st[3] = poly_now(*L, poly_.rec, poly_.n);
        check(ok && st[3] == p, "Flip: " + uvs(st[3]));
    }
    if (n == 38 && tc) {
        PolyUV p = st[3];
        poly_spread(p, *tc, true);
        const bool ok = poly_set(*L, p, "Fit a polygon's texture");
        st[4] = poly_now(*L, poly_.rec, poly_.n);
        check(ok || st[4] == st[3], "Fit: " + uvs(st[4]) + (ok ? "" : " (the same as before)"));
    }
    if (n == 40) snap_path = path_u8(dir / "3_fit.png");
    if (n >= 44 && n <= 56 && (n - 44) % 3 == 0) {   // Undo of each step: 4 3 2 1 0, then the game's
        const int k = 3 - (n - 44) / 3;
        hist_undo();
        check(k >= 0 ? polys_are(&st[k]) : polys_are(nullptr), strfmt("Undo -> %s (%s)", k >= 0 ? strfmt("step %d", k).c_str() : "as in the game",
                                                                      E.polys.empty() ? "none changed" : uvs(E.polys[0]).c_str()));
    }
    if (n >= 60 && n <= 72 && (n - 60) % 3 == 0) {   // Redo: 0 1 2 3 4
        const int k = (n - 60) / 3;
        hist_redo();
        check(polys_are(&st[k]), strfmt("Redo -> step %d", k));
    }
    // 10.11.2026 (S37c): the wheel over the texture, as the player turns it: 3 notches down (smaller), then 3 up (the very corners back)
    if (n == 73 || n == 78) {   // the mouse over the texture's middle; the wheel the frame after (ImGui takes a move first)
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f, poly_.canvas[1] + poly_.canvas[3] * 0.5f);
        io.AddMouseWheelEvent(0, n == 73 ? -3.0f : 3.0f);
    }
    if (n == 77) {
        int lo[2], hi[2], lo0[2], hi0[2];
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        poly_box(p.uv, p.n, lo, hi);
        poly_box(st[4].uv, st[4].n, lo0, hi0);
        const float want = 1.0f / (1.1f * 1.1f * 1.1f);
        const int w = hi[0] - lo[0], w0 = hi0[0] - lo0[0], h = hi[1] - lo[1], h0 = hi0[1] - lo0[1];
        check(!E.undo.empty() && E.undo.back().what == "Scale a polygon's unwrap" && abs(w - (int)lroundf(w0 * want)) <= 1 && abs(h - (int)lroundf(h0 * want)) <= 1 &&
                  abs((lo[0] + hi[0]) - (lo0[0] + hi0[0])) <= 2 && abs((lo[1] + hi[1]) - (lo0[1] + hi0[1])) <= 2,
              strfmt("the wheel, 3 notches down: %dx%d -> %dx%d (x%.3f), the same middle; the step \"%s\"", w0, h0, w, h, want,
                     E.undo.empty() ? "" : E.undo.back().what.c_str()));
        snap_path = path_u8(dir / "3b_wheel.png");
    }
    if (n == 82) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        check(p == st[4], "the wheel, 3 notches up: the very corners back " + uvs(p));
    }
    if (n == 86) {
        const bool saved = save_edit(*L, 9, false);
        json j;
        std::vector<PolyUV> back;
        std::string err;
        const bool read = poly_json_read(file, j) && polys_from_json(j, back, err);
        check(saved && read && back == E.polys && !E.dirty_polys, strfmt("Save: %s, %d polygon(s) read back the same", path_u8(file).c_str(), (int)back.size()));
        const fs::path dat = dir / u8path(L->c.file->stem + ".DAT");
        ConvertReport rep;
        const bool built = convert_room(disc_, *L->c.file, room_mods_dir(*L->c.file), dat, rep);
        for (const std::string& s : rep.lines)
            if (s.find("polygon") != std::string::npos) line("  build: " + s);
        Bytes raw;
        FileContent fc;
        const bool ok = built && read_file(dat, raw) && analyze_raw(disc_, *L->c.file, raw, fc) && fc.is_room;
        PolyUV got;
        const bool rec_ok = ok && poly_read(fc.blocks[(size_t)fc.room_block].data, poly_.rec, poly_.n, got) && !E.polys.empty() && got == E.polys[0];
        int other = -1;
        if (ok) {   // the room block differs from the game's only in the record's u, v, page and palette
            const Bytes& a = L->c.blocks[(size_t)L->c.room_block].data;
            const Bytes& b = fc.blocks[(size_t)fc.room_block].data;
            other = a.size() == b.size() ? 0 : 1;
            const uint32_t t = poly_.rec + (poly_.n == 4 ? 32u : 24u);
            for (size_t i = 0; i < std::min(a.size(), b.size()); i++) {
                if (a[i] == b[i]) continue;
                bool mine = i >= t && i < t + 4;
                for (int k = 0; k < poly_.n && !mine; k++) mine = i == poly_.rec + k * 8u + 6 || i == poly_.rec + k * 8u + 7;
                if (!mine) other++;
            }
        }
        check(rec_ok && other == 0, strfmt("the build: %s, errors %d; the record there %s; other bytes of the room block changed: %d", built ? "ok" : "failed",
                                           rep.errors, ok ? uvs(got).c_str() : "not read", other));
    }
    if (n == 90) {
        const bool ok = poly_set(*L, game, "Polygon texture as in the game");
        const bool saved = save_edit(*L, 9, false);
        std::error_code ec;
        check(ok && saved && E.polys.empty() && !fs::exists(file, ec), "As in the game, Save: none changed, polygon_uv.json gone");
    }
    if (n == 94) snap_path = path_u8(dir / "4_end.png");
    static float pre[2] = {0, 0};
    if (n == 96) {   // (S37k) Maximize - (S140) its section's Pop out: a window of its own, the texture as big as it fits there; then Back
        pre[0] = poly_.canvas[2];
        pre[1] = poly_.canvas[3];
        poly_.flip = true;
    }
    if (n == 100) {   // 12.11.2026 (S46): "as big as it fits" checked as such
        const PopWin& pw = pop_[kPopCat + kCatPoly];
        const bool fills = fabsf(poly_.canvas[2] - poly_.fit[0]) < 1.5f || fabsf(poly_.canvas[3] - poly_.fit[1]) < 1.5f;
        check(pw.on && fills && poly_.canvas[2] > pre[0] && poly_.canvas[3] > pre[1],
              strfmt("Pop out: the section in a window of its own %.0fx%.0f; the texture %.0fx%.0f px, as big as fits its room %.0fx%.0f "
                     "(in the panel %.0fx%.0f)",
                     pw.size[0], pw.size[1], poly_.canvas[2], poly_.canvas[3], poly_.fit[0], poly_.fit[1], pre[0], pre[1]));
        snap_path = path_u8(dir / "5_max.png");
    }
    if (n == 104) poly_.flip = true;   // Back
    if (n == 108)
        check(!pop_[kPopCat + kCatPoly].on && fabsf(poly_.canvas[2] - pre[0]) < 1.5f && fabsf(poly_.canvas[3] - pre[1]) < 1.5f,
              strfmt("Back: the texture %.0fx%.0f px again (in the panel before %.0fx%.0f)", poly_.canvas[2], poly_.canvas[3], pre[0], pre[1]));
    // 10.11.2026 (S37k): several polygons as one piece - + Around (DCME_POLY_RINGS times, 2; a ring of the ones like it each),
    // Fit on the texture of the steps above: every polygon on it, the corners at one point of the room on one texel, all on the
    // texture; the view to the piece; moved as one; Undo
    static std::vector<PolyUV> before;
    if (n == 106) {
        const char* e = getenv("DCME_POLY_RINGS");
        const int rings = e ? std::clamp(atoi(e), 1, 40) : 2;
        for (int r = 0; r < rings; r++) {
            const int k = poly_grow(*L);
            line(strfmt("+ Around: +%d -> %d polygons in the piece", k, 1 + (int)poly_.more.size()));
            if (!k) break;
        }
        int all = 0;   // + All connected
        for (int r = 0, d = 0; r < 200 && (d = poly_grow(*L)) > 0; r++) all += d;
        line(strfmt("+ All connected: +%d -> %d polygons in the piece", all, 1 + (int)poly_.more.size()));
    }
    if (n == 109 && !poly_.more.empty()) {   // the right button on the last one taken: Remove from Polygon texture, Add to it again
        const PolyWin::More last = poly_.more.back();
        const size_t was = poly_.more.size();
        MeshHit h;
        h.ok = true;
        h.f = L->c.file;
        h.kind = poly_.kind;
        h.owner = poly_.owner;
        h.mesh = poly_.mesh;
        h.group = last.group;
        h.rec = last.rec;
        for (size_t i = 0; i < pick_tris_.size() && h.tri < 0; i++)
            if (pick_tris_[i].rec == last.rec && pick_tris_[i].part != 2) h.tri = (int)i;
        tex_hit_ = h;
        const int m1 = poly_member(h);
        poly_take();
        const int m2 = poly_member(h);
        const size_t out = poly_.more.size();
        poly_take();
        const int m3 = poly_member(h);
        MeshHit h0 = h;
        h0.rec = poly_.rec;
        check(m1 == 1 && m2 == -1 && m3 == 1 && out + 1 == was && poly_.more.size() == was && poly_.more.back().rec == last.rec &&
                  poly_.more.back().n == last.n && poly_member(h0) == 0,
              strfmt("the right button on +%X: taken (%d), Remove from Polygon texture (%d, %d left), Add to it (%d, %d again); the first one: %d",
                     last.rec, m1, m2, (int)out, m3, (int)poly_.more.size(), poly_member(h0)));
    }
    if (n == 111 && !poly_.more.empty()) check(poly_focus(), "Show: the view to the piece");
    auto together = [&](const std::vector<PolyUV>& g, int& pairs) {   // the corners at one point of the room apart on the texture
        int apart = 0;
        pairs = 0;
        for (size_t i = 0; i < g.size(); i++)
            for (size_t j = i + 1; j < g.size(); j++)
                for (int a = 0; a < g[i].n; a++)
                    for (int b = 0; b < g[j].n; b++)
                        if (memcmp(&g[i].xyz[a * 3], &g[j].xyz[b * 3], 6) == 0) {
                            pairs++;
                            apart += g[i].uv[a * 2] != g[j].uv[b * 2] || g[i].uv[a * 2 + 1] != g[j].uv[b * 2 + 1] ? 1 : 0;
                        }
        return apart;
    };
    if (n == 110 && tc && !poly_.more.empty()) {
        before = poly_all(*L, false);
        std::vector<PolyUV> g = before;
        g_spread(g, *tc, true);
        g_on(g, *tc);
        const bool ok = poly_set_all(*L, g, "Fit polygons' texture");
        const std::vector<PolyUV> got = poly_all(*L, false);
        int pairs = 0;
        const int apart = together(got, pairs);
        std::vector<uint8_t> row;
        g_row(got, row);
        int lo[2], hi[2];
        poly_box(row.data(), (int)row.size() / 2, lo, hi);
        bool page = true;
        for (const PolyUV& p : got) page = page && p.tpage == tc->tpage && p.clut == tc->clut;
        check(ok && got == g && page && pairs > 0 && apart == 0 && lo[0] >= tc->u0 && hi[0] <= tc->u1 && lo[1] >= tc->v0 && hi[1] <= tc->v1,
              strfmt("Fit of the piece (%d polygons) on texture #%02d: all on its page %s; the corners at one point together: %d of %d; its box %d,%d - %d,%d",
                     (int)got.size(), crop, page ? "yes" : "NO", pairs - apart, pairs, lo[0], lo[1], hi[0], hi[1]));
    }
    if (n == 114 && !poly_.more.empty()) snap_path = path_u8(dir / "6_piece.png");
    if (n == 116 && tc && !poly_.more.empty()) {
        const std::vector<PolyUV> g0 = poly_all(*L, false);
        std::vector<PolyUV> g = g0;
        std::vector<uint8_t> row;
        g_row(g0, row);
        g_move(g, row, -2, -3, -2, *tc);
        if (g == g0) g_move(g, row, -2, 3, 2, *tc);
        const bool ok = poly_set_all(*L, g, "Move polygons' unwrap");
        int pairs = 0;
        const int apart = together(poly_all(*L, false), pairs);
        check(ok && apart == 0, strfmt("the piece moved as one: the corners at one point together %d of %d", pairs - apart, pairs));
    }
    if (n == 117 && tc && !poly_.more.empty()) {   // 11.11.2026 (S37t): the piece turned 33 degrees as one (no history)
        std::vector<PolyUV> g = poly_all(*L, false);
        std::vector<uint8_t> r0, r1;
        g_row(g, r0);
        g_turn(g, r0, 33.0f, *tc);
        g_row(g, r1);
        int pairs = 0;
        const int apart = together(g, pairs);
        int lo[2], hi[2];
        poly_box(r1.data(), (int)r1.size() / 2, lo, hi);
        check(r1 != r0 && pairs > 0 && apart == 0 && lo[0] >= tc->u0 && hi[0] <= tc->u1 && lo[1] >= tc->v0 && hi[1] <= tc->v1,
              strfmt("Angle 33 on the piece (%d polygons): the corners at one point together %d of %d; its box %d,%d - %d,%d on the texture", (int)g.size(),
                     pairs - apart, pairs, lo[0], lo[1], hi[0], hi[1]));
    }
    if (n == 120 || n == 124) hist_undo();
    if (n == 126 && !poly_.more.empty()) check(poly_all(*L, false) == before, "Undo of the move and the Fit: the piece as before");
    if (n == 128) {
        poly_set_all(*L, poly_all(*L, true), "Polygons' texture as in the game");
        poly_.more.clear();
    }
    // 11.11.2026 (S37t): Angle by the wheel, as the player turns it - the Fit of the steps above again; the mouse over the texture's
    // middle, Shift+wheel 3 notches down (15 degrees anticlockwise), 3 up (the very corners back), Ctrl+Shift 1 notch down (1
    // degree); Undo; the polygon as in the game at the end
    if (n == 131) poly_set(*L, st[4], "Fit a polygon's texture");
    if (n == 132) ImGui::GetIO().AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f, poly_.canvas[1] + poly_.canvas[3] * 0.5f);
    if (n == 133) ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
    if (n == 134 || n == 138) ImGui::GetIO().AddMouseWheelEvent(0, n == 134 ? -3.0f : 3.0f);
    if (n == 137) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        int lo[2], hi[2], lo0[2], hi0[2];
        poly_box(p.uv, p.n, lo, hi);
        poly_box(st[4].uv, st[4].n, lo0, hi0);
        const bool in = tc && lo[0] >= tc->u0 && hi[0] <= tc->u1 && lo[1] >= tc->v0 && hi[1] <= tc->v1;
        check(p != st[4] && poly_.turn_deg == -15.0f && in && !E.undo.empty() && E.undo.back().what == "Turn a polygon's unwrap" &&
                  abs((lo[0] + hi[0]) - (lo0[0] + hi0[0])) <= 2 && abs((lo[1] + hi[1]) - (lo0[1] + hi0[1])) <= 2,
              strfmt("Shift+wheel, 3 notches down: the angle %.1f, %s (was %s), the same middle, on the texture %s; the step \"%s\"", poly_.turn_deg,
                     uvs(p).c_str(), uvs(st[4]).c_str(), in ? "yes" : "NO", E.undo.empty() ? "" : E.undo.back().what.c_str()));
        snap_path = path_u8(dir / "3c_turn.png");
    }
    if (n == 141) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        check(p == st[4] && poly_.turn_deg == 0.0f, strfmt("Shift+wheel, 3 notches up: the angle %.1f, the very corners back %s", poly_.turn_deg, uvs(p).c_str()));
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    }
    if (n == 142) ImGui::GetIO().AddMouseWheelEvent(0, -1.0f);
    if (n == 145) {
        check(poly_.turn_deg == -1.0f, strfmt("Ctrl+Shift+wheel, 1 notch down: the angle %.1f (1 degree a notch)", poly_.turn_deg));
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
        hist_undo();
    }
    if (n == 147) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        check(p == st[4], "Undo: the corners before the turning " + uvs(p));
    }
    // 12.11.2026 (S46): one axis and the zoom, as the player turns the wheel - the Fit of the steps above, the mouse over the texture's
    // middle: X held, 3 notches down (narrower, as tall); Y held, 3 down (lower, as wide), 3 up; X held, 3 up (the very corners back);
    // Scale's box X typed 50 (half as wide); Alt+wheel 1 notch down (1.02 both ways), Alt let go (the window not on its menu layer);
    // Undo (the corners before the scaling); Ctrl+wheel 4 notches up near the middle (x1.25 a notch, the texel under the mouse stays,
    // the corners and the history as they were), the middle button dragged 40, 20 px (the view moved so much), Whole (all of it
    // again); the polygon as in the game at the end
    static int w46 = 0;
    static float z46[6] = {0, 0, 0, 0, 0, 0}, s46 = 0, at46[2] = {0, 0};
    static size_t u46 = 0;
    auto box46 = [&](int* lo, int* hi) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        poly_box(p.uv, p.n, lo, hi);
    };
    int lo0[2], hi0[2];
    poly_box(st[4].uv, st[4].n, lo0, hi0);
    const int w0 = hi0[0] - lo0[0], h0 = hi0[1] - lo0[1];
    const float k3 = 1.0f / (1.1f * 1.1f * 1.1f);
    const std::string last = E.undo.empty() ? std::string() : E.undo.back().what;
    if (n == 150) poly_set(*L, st[4], "Fit a polygon's texture");
    if (n == 152) ImGui::GetIO().AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f, poly_.canvas[1] + poly_.canvas[3] * 0.5f);
    if (n == 153) ImGui::GetIO().AddKeyEvent(ImGuiKey_X, true);
    if (n == 154 || n == 159 || n == 163 || n == 167) ImGui::GetIO().AddMouseWheelEvent(0, n < 160 ? -3.0f : 3.0f);
    if (n == 157) {
        int lo[2], hi[2];
        box46(lo, hi);
        w46 = hi[0] - lo[0];
        check(abs(w46 - (int)lroundf(w0 * k3)) <= 1 && lo[1] == lo0[1] && hi[1] == hi0[1] && abs((lo[0] + hi[0]) - (lo0[0] + hi0[0])) <= 2 &&
                  last == "Scale a polygon's unwrap" && poly_.wheel_kx < 1.0f && fabsf(poly_.wheel_ky - 1.0f) < 1e-4f,
              strfmt("X held, the wheel 3 notches down: %dx%d -> %dx%d (across x%.3f, down x%.3f), the same middle; the step \"%s\"", w0, h0, w46,
                     hi[1] - lo[1], poly_.wheel_kx, poly_.wheel_ky, last.c_str()));
        ImGui::GetIO().AddKeyEvent(ImGuiKey_X, false);
        snap_path = path_u8(dir / "3d_scale_x.png");
    }
    if (n == 158) ImGui::GetIO().AddKeyEvent(ImGuiKey_Y, true);
    if (n == 162) {
        int lo[2], hi[2];
        box46(lo, hi);
        check(hi[0] - lo[0] == w46 && abs((hi[1] - lo[1]) - (int)lroundf(h0 * k3)) <= 1 && abs((lo[1] + hi[1]) - (lo0[1] + hi0[1])) <= 2,
              strfmt("Y held, 3 notches down: %dx%d (down x%.3f), as wide, the same middle", hi[0] - lo[0], hi[1] - lo[1], poly_.wheel_ky));
    }
    if (n == 166) {
        int lo[2], hi[2];
        box46(lo, hi);
        check(hi[0] - lo[0] == w46 && lo[1] == lo0[1] && hi[1] == hi0[1], strfmt("Y held, 3 notches up: %dx%d, as tall as before again", hi[0] - lo[0], hi[1] - lo[1]));
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Y, false);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_X, true);
    }
    if (n == 170) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        check(p == st[4], "X held, 3 notches up: the very corners back " + uvs(p));
        ImGui::GetIO().AddKeyEvent(ImGuiKey_X, false);
        poly_.probe_sx = 50;
    }
    if (n == 174) {
        int lo[2], hi[2];
        box46(lo, hi);
        const float want = std::max(0.5f, std::min(1.0f, 2.0f / (float)std::max(w0, 1)));
        check(abs((hi[0] - lo[0]) - (int)lroundf(w0 * 0.5f)) <= 1 && lo[1] == lo0[1] && hi[1] == hi0[1] && fabsf(poly_.wheel_kx - want) < 0.001f,
              strfmt("Scale's box X 50: %dx%d -> %dx%d (across x%.3f), as tall", w0, h0, hi[0] - lo[0], hi[1] - lo[1], poly_.wheel_kx));
        ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftAlt, true);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
    }
    if (n == 175) ImGui::GetIO().AddMouseWheelEvent(0, -1.0f);
    if (n == 178) {
        int lo[2], hi[2];
        box46(lo, hi);
        check(abs((hi[0] - lo[0]) - (int)lroundf(w0 * poly_.wheel_kx)) <= 1 && abs((hi[1] - lo[1]) - (int)lroundf(h0 / 1.02f)) <= 1 &&
                  fabsf(poly_.wheel_ky - 1.0f / 1.02f) < 0.001f,
              strfmt("Alt+wheel, 1 notch down: %dx%d (across x%.3f, down x%.3f: 1.02 a notch, both ways)", hi[0] - lo[0], hi[1] - lo[1], poly_.wheel_kx,
                     poly_.wheel_ky));
        ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftAlt, false);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, false);
    }
    if (n == 181) {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        check(g.NavLayer == ImGuiNavLayer_Main,
              strfmt("Alt let go after Alt+wheel: the window on its main layer, not the menu one (nav window \"%s\")", g.NavWindow ? g.NavWindow->Name : "none"));
        int k = 0;
        while (k < 20 && !E.undo.empty() && E.undo.back().what == "Scale a polygon's unwrap") {
            hist_undo();
            k++;
        }
        u46 = (size_t)k;
    }
    if (n == 183) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        check(p == st[4] && u46 >= 1, strfmt("Undo (%d step(s) of the scale): the corners before the scaling %s", (int)u46, uvs(p).c_str()));
        // the zoom near the texture's middle (45 %): the texel under the mouse then
        // (S140) a whole pixel: ImGui floors the mouse (AddMousePosEvent), and in the panel the texture's place need not be whole
        z46[0] = std::floor(poly_.canvas[0] + poly_.canvas[2] * 0.45f);
        z46[1] = std::floor(poly_.canvas[1] + poly_.canvas[3] * 0.45f);
        z46[2] = (z46[0] - poly_.view[0]) / poly_.view[2];
        z46[3] = (z46[1] - poly_.view[1]) / poly_.view[2];
        z46[4] = poly_.canvas[2];
        z46[5] = poly_.canvas[3];
        ImGui::GetIO().AddMousePosEvent(z46[0], z46[1]);
    }
    if (n == 184) {
        s46 = poly_.view[2];
        u46 = E.undo.size();
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    }
    if (n == 185) ImGui::GetIO().AddMouseWheelEvent(0, 4.0f);
    if (n == 189) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        const float want = 1.25f * 1.25f * 1.25f * 1.25f, s = poly_.view[2];
        bool ok = tc && fabsf(poly_.zoom - want) < 0.01f && fabsf(s - s46 * want) < 0.01f * s && p == st[4] && E.undo.size() == u46;
        std::string how;
        for (int k = 0; k < 2 && tc; k++) {   // each way: the texture larger than its box - the texel under the mouse stays; else in the middle
            const float all = (float)(k ? tc->h() : tc->w()) * s, box = poly_.canvas[2 + k], under = (z46[k] - poly_.view[k]) / s;
            if (all > box + 0.5f) {
                ok = ok && fabsf(under - z46[2 + k]) * s <= 1.5f;
                how += strfmt("%s the texel under the mouse %.2f (was %.2f)", k ? "; down:" : "across:", under, z46[2 + k]);
            } else {
                ok = ok && fabsf(poly_.view[k] + all * 0.5f - (poly_.canvas[k] + box * 0.5f)) <= 1.0f;
                how += strfmt("%s all of it seen, in the middle", k ? "; down:" : "across:");
            }
        }
        check(ok, strfmt("Ctrl+wheel, 4 notches up: the zoom x%.2f (x%.2f wanted), a texel %.2f px (was %.2f); %s; the box %.0fx%.0f; the corners and the "
                         "history as they were",
                         poly_.zoom, want, s, s46, how.c_str(), poly_.canvas[2], poly_.canvas[3]));
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        snap_path = path_u8(dir / "3e_zoom.png");
    }
    if (n == 191) {
        at46[0] = poly_.at[0];
        at46[1] = poly_.at[1];
        ImGui::GetIO().AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f, poly_.canvas[1] + poly_.canvas[3] * 0.5f);
    }
    if (n == 192) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Middle, true);
    if (n == 194) ImGui::GetIO().AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f + 40.0f, poly_.canvas[1] + poly_.canvas[3] * 0.5f + 20.0f);
    if (n == 196) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Middle, false);
    if (n == 199) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        const float s = poly_.view[2], d[2] = {40.0f, 20.0f};
        bool ok = tc && p == st[4] && !poly_.pan;
        float want[2] = {0, 0};
        for (int k = 0; k < 2 && tc; k++) {   // the texture larger than its box that way: moved so much (kept on it); else in the middle
            const float all = (float)(k ? tc->h() : tc->w()), half = poly_.canvas[2 + k] * 0.5f / s;
            want[k] = half * 2.0f >= all - 0.001f ? all * 0.5f : std::clamp(at46[k] - d[k] / s, half, all - half);
            ok = ok && fabsf(poly_.at[k] - want[k]) < 0.05f;
        }
        check(ok, strfmt("the middle button dragged 40, 20 px: the view's middle at the texel %.2f, %.2f (was %.2f, %.2f; %.2f, %.2f wanted), the corners "
                         "as they were",
                         poly_.at[0], poly_.at[1], at46[0], at46[1], want[0], want[1]));
        poly_.whole_now = true;
    }
    if (n == 202) {
        check(poly_.zoom == 1.0f && fabsf(poly_.canvas[2] - z46[4]) < 1.5f && fabsf(poly_.canvas[3] - z46[5]) < 1.5f,
              strfmt("Whole: the zoom x%.2f, the texture %.0fx%.0f px again (before the zoom %.0fx%.0f)", poly_.zoom, poly_.canvas[2], poly_.canvas[3],
                     z46[4], z46[5]));
        poly_set(*L, game, "Polygon texture as in the game");
    }
    // 12.11.2026 (S47, the player: "the textures go black here, but they are not alpha textures - no mask, just such a colour; the mod
    // took it for alpha and made them see-through... an option in the material, that this is an opaque material, a colour, not a
    // mask"): Opaque - the polygon with all its corners on a texel of the room's textures the PS1 leaves see-through (0000), seen from
    // its drawn side; Opaque's box clicked; Save, the build, Undo, As in the game
    static PolyUV p47;
    static double m47[2] = {-1, -1};
    auto mid47 = [&]() {   // the middle 9 x 9 pixels of the view's picture: their mean, 0..255
        std::vector<uint32_t> px;
        int pw = 0, ph = 0;
        if (!v3d_.read_rgba(px, pw, ph) || pw < 9 || ph < 9 || px.size() < (size_t)pw * (size_t)ph) return -1.0;
        double s = 0;
        for (int y = ph / 2 - 4; y <= ph / 2 + 4; y++)
            for (int x = pw / 2 - 4; x <= pw / 2 + 4; x++) {
                const uint32_t p = px[(size_t)y * (size_t)pw + (size_t)x];
                s += ((p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255)) / 3.0;
            }
        return s / 81.0;
    };
    auto at47 = [&](std::string& how) {   // the view's middle: 1 - a click stops on it (mesh_pick), 2 - the view's numbers have it (ids_in_box)
        const float cx = v3d_.view_w() * 0.5f, cy = v3d_.view_h() * 0.5f;
        MeshHit hh;
        const bool ok = mesh_pick(*L, cx, cy, hh, false);
        const bool hit = ok && hh.kind == 0 && hh.rec == poly_.rec;
        const std::vector<int> ids = v3d_.ids_in_box((int)cx - 2, (int)cy - 2, (int)cx + 3, (int)cy + 3);
        int mine = 0;
        for (int i : ids)
            if (i >= 0 && (size_t)i < pick_tris_.size() && pick_tris_[(size_t)i].kind == 0 && pick_tris_[(size_t)i].rec == poly_.rec) mine++;
        how = strfmt("a click %s (%s), the view's numbers: %d of %d its", hit ? "stops on it" : "goes through it",
                     ok ? strfmt("+%X, kind %d, %.0f mm off", hh.rec, hh.kind, hh.dist).c_str() : "nothing", mine, (int)ids.size());
        return (hit ? 1 : 0) | (mine > 0 ? 2 : 0);
    };
    // the ray o + d t through the view's triangles as mesh_pick goes (a back the view culls - none, one behind by depth - kZBack times
    // farther): the nearest t of its own triangles (mine) and of any other (other, its record); 0 - none
    auto ray47 = [&](const float o[3], const float d[3], float& mine, float& other, uint32_t& other_rec) {
        mine = other = 0;
        other_rec = 0;
        for (const PickTri& q : pick_tris_) {
            const float p0 = d[1] * q.e2[2] - d[2] * q.e2[1], p1 = d[2] * q.e2[0] - d[0] * q.e2[2], p2 = d[0] * q.e2[1] - d[1] * q.e2[0];
            const float det = q.e1[0] * p0 + q.e1[1] * p1 + q.e1[2] * p2;
            if (det == 0.0f) continue;
            const float inv = 1.0f / det, s0 = o[0] - q.a[0], s1 = o[1] - q.a[1], s2 = o[2] - q.a[2];
            const float b1 = (s0 * p0 + s1 * p1 + s2 * p2) * inv;
            if (b1 < 0.0f || b1 > 1.0f) continue;
            const float c0 = s1 * q.e1[2] - s2 * q.e1[1], c1 = s2 * q.e1[0] - s0 * q.e1[2], c2 = s0 * q.e1[1] - s1 * q.e1[0];
            const float b2 = (d[0] * c0 + d[1] * c1 + d[2] * c2) * inv;
            if (b2 < 0.0f || b1 + b2 > 1.0f) continue;
            float t = (q.e2[0] * c0 + q.e2[1] * c1 + q.e2[2] * c2) * inv;
            if (t <= 0.0f) continue;
            if (v3d_.culls() && det > 0.0f && !(v3d_.backs_on() && (q.two == 1 || (q.two == 2 && !v3d_.gamecam_cull)))) continue;
            if (q.zb) t *= View3D::kZBack;
            if (q.kind == 0 && q.rec == poly_.rec && q.group == poly_.group) {
                if (mine == 0 || t < mine) mine = t;
            } else if (other == 0 || t < other) {
                other = t;
                other_rec = q.rec;
            }
        }
    };
    auto tris47 = [&](int& seen, int& on_texel, int& opq) {   // its triangles in the view's pick: on p47's texel, opaque
        seen = on_texel = opq = 0;
        for (const PickTri& q : pick_tris_) {
            if (q.kind != 0 || q.rec != poly_.rec || q.group != poly_.group) continue;
            seen++;
            bool same = q.tpage == p47.tpage && q.clut == p47.clut;
            for (int k = 0; k < 3 && same; k++) same = q.uv[k * 2] == p47.uv[0] && q.uv[k * 2 + 1] == p47.uv[1];
            on_texel += same ? 1 : 0;
            opq += q.opq ? 1 : 0;
        }
    };
    if (n == 206) {   // a texel the PS1 leaves see-through in the room's textures (the texture with the most of them), all its corners on it
        const Vram& vr = room_vram(*L);
        std::vector<uint32_t> px;
        int c47 = -1, most = 0, tu = -1, tv = -1;
        for (size_t k = 0; k < cr.size(); k++) {
            const TexCrop& tx = cr[k];
            if (tx.w() <= 0 || tx.h() <= 0) continue;
            vr.decode_rect(tx.tpage, clut_x(tx.clut), clut_y(tx.clut), tx.u0, tx.v0, tx.w(), tx.h(), px);
            int clear = 0, fu = -1, fv = -1;
            for (int y = 0; y < tx.h(); y++)
                for (int x = 0; x < tx.w(); x++)
                    if ((px[(size_t)y * (size_t)tx.w() + (size_t)x] >> 24) == 0 && !clear++) {
                        fu = tx.u0 + x;
                        fv = tx.v0 + y;
                    }
            if (clear > most) {
                most = clear;
                c47 = (int)k;
                tu = fu;
                tv = fv;
            }
        }
        p47 = game;
        if (c47 >= 0) {
            p47.tpage = cr[(size_t)c47].tpage;
            p47.clut = cr[(size_t)c47].clut;
            for (int k = 0; k < p47.n; k++) {
                p47.uv[k * 2] = (uint8_t)tu;
                p47.uv[k * 2 + 1] = (uint8_t)tv;
            }
        }
        p47.opq = 0;
        const bool set = c47 >= 0 && poly_set(*L, p47, "Texture of a polygon");
        float area = 0, cen[3] = {0, 0, 0}, nrm[3] = {0, 0, 0};   // its middle and its drawn side
        for (const PickTri& q : pick_tris_) {
            if (q.kind != 0 || q.rec != poly_.rec || q.group != poly_.group) continue;
            const float nn[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
            const float a = 0.5f * sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
            for (int k = 0; k < 3; k++) {
                cen[k] += a * (q.a[k] + (q.e1[k] + q.e2[k]) / 3);
                nrm[k] += nn[k];
            }
            area += a;
        }
        const float nl = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
        // the eye: on its drawn side (e1 x e2 along the ray), at the first place from which the ray to the aim meets it before any other
        // triangle of the view (the first run looked from 600 mm off its middle - through another polygon, +DEFC): the aim its middle,
        // then the middles of its triangles; 600 mm off, then nearer, down to 60 mm
        float aim[3] = {0, 0, 0}, eye[3] = {0, 0, 0}, dist = 0, block_t = 0;
        uint32_t block = 0;
        int aim_k = -1;
        if (area > 0 && nl > 0) {
            const float dn[3] = {nrm[0] / nl, nrm[1] / nl, nrm[2] / nl};
            std::vector<std::array<float, 3>> aims = {{cen[0] / area, cen[1] / area, cen[2] / area}};
            for (const PickTri& q : pick_tris_)
                if (q.kind == 0 && q.rec == poly_.rec && q.group == poly_.group)
                    aims.push_back({q.a[0] + (q.e1[0] + q.e2[0]) / 3, q.a[1] + (q.e1[1] + q.e2[1]) / 3, q.a[2] + (q.e1[2] + q.e2[2]) / 3});
            for (size_t ai = 0; ai < aims.size() && dist == 0; ai++)
                for (const float D : {600.0f, 400.0f, 250.0f, 150.0f, 100.0f, 60.0f}) {
                    float o[3], mine = 0, other = 0;
                    uint32_t orec = 0;
                    for (int k = 0; k < 3; k++) o[k] = aims[ai][k] - dn[k] * D;
                    ray47(o, dn, mine, other, orec);
                    if (mine > 0 && (other == 0 || mine + 1.0f < other)) {
                        dist = D;
                        aim_k = (int)ai;
                        for (int k = 0; k < 3; k++) {
                            eye[k] = o[k];
                            aim[k] = aims[ai][k];
                        }
                        break;
                    }
                    if (!block && other > 0) {
                        block = orec;
                        block_t = other;
                    }
                }
            if (dist > 0) {
                view_cam_ = -1;   // the free view
                v3d_.look_from(eye, aim);
            }
        }
        const std::string from = dist > 0 ? strfmt("%.0f mm off %s (%.0f %.0f %.0f)", dist, aim_k == 0 ? "its middle" : "the middle of a triangle of it",
                                                  aim[0], aim[1], aim[2])
                                          : strfmt("no place: +%X stands before it (%.0f mm off the eye)", block, block_t);
        check(set && dist > 0, strfmt("the texel %d,%d of texture #%02d (page %04X palette %04X; %d of its texels see-through) under all its "
                                      "corners; the view from its drawn side, %s", tu, tv, c47, p47.tpage, p47.clut, most, from.c_str()));
    }
    if (n == 212) {   // see-through: a click and the view's numbers at the view's middle go through it
        int seen = 0, on_texel = 0, opq = 0;
        tris47(seen, on_texel, opq);
        std::string how;
        const int on = at47(how);
        m47[0] = mid47();
        check(seen > 0 && on_texel == seen && opq == 0 && on == 0,
              strfmt("see-through: %d of its %d triangles on the texel, %d opaque; at the view's middle %s; the middle's mean %.1f", on_texel, seen, opq,
                     how.c_str(), m47[0]));
        snap_path = path_u8(dir / "3f_see_through.png");
    }
    if (n == 214) {   // the mouse on Opaque's box (its square); the left button pressed and let go
        const float* r = poly_.opq_rect;
        check(r[2] > r[0] && r[3] > r[1], strfmt("Opaque's box on the screen: %.0f,%.0f - %.0f,%.0f", r[0], r[1], r[2], r[3]));
        ImGui::GetIO().AddMousePosEvent(r[0] + (r[3] - r[1]) * 0.5f, (r[1] + r[3]) * 0.5f);
    }
    if (n == 216) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 218) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 220) ImGui::GetIO().AddMousePosEvent(poly_.canvas[0] + poly_.canvas[2] * 0.5f, poly_.canvas[1] + poly_.canvas[3] * 0.5f);   // off the box
    if (n == 222) {
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        PolyUV want = p47;
        want.opq = 1;
        check(p == want && polys_are(&want) && !E.undo.empty() && E.undo.back().what == "A polygon is opaque",
              strfmt("Opaque's box clicked: %s, the rest as it was; the history's last step \"%s\"", p.opq ? "opaque" : "NOT opaque",
                     E.undo.empty() ? "" : E.undo.back().what.c_str()));
    }
    if (n == 226) {   // opaque: a click and the view's numbers stop on it, the middle black
        int seen = 0, on_texel = 0, opq = 0;
        tris47(seen, on_texel, opq);
        std::string how;
        const int on = at47(how);
        m47[1] = mid47();
        check(seen > 0 && on_texel == seen && opq == seen && on == 3 && m47[1] >= 0 && m47[1] < 12.0,
              strfmt("opaque: %d of its %d triangles; at the view's middle %s; the middle's mean %.1f (see-through: %.1f)", opq, seen, how.c_str(),
                     m47[1], m47[0]));
        snap_path = path_u8(dir / "3g_opaque.png");
    }
    if (n == 230) {   // Save: "opaque" in polygon_uv.json, read back the same; the build: the record as the edit, Opaque changes no byte
        const bool saved = save_edit(*L, 9, false);
        json j;
        std::vector<PolyUV> back;
        std::string err;
        const bool read = poly_json_read(file, j) && polys_from_json(j, back, err);
        int marked = 0;
        if (read)
            for (const json& x : j.at("polygons")) marked += x.value("opaque", false) ? 1 : 0;
        check(saved && read && marked == 1 && back == E.polys && !E.dirty_polys,
              strfmt("Save: \"opaque\": true at %d polygon(s) of polygon_uv.json, %d read back the same", marked, (int)back.size()));
        const fs::path dat = dir / u8path(L->c.file->stem + "_opaque.DAT");
        ConvertReport rep;
        const bool built = convert_room(disc_, *L->c.file, room_mods_dir(*L->c.file), dat, rep);
        Bytes raw;
        FileContent fc;
        const bool ok = built && read_file(dat, raw) && analyze_raw(disc_, *L->c.file, raw, fc) && fc.is_room;
        PolyUV got, bare = E.polys.empty() ? PolyUV() : E.polys[0];
        bare.opq = 0;   // a record carries no Opaque (polyuv.h): the built one is the edit without it
        const bool rec_ok = ok && poly_read(fc.blocks[(size_t)fc.room_block].data, poly_.rec, poly_.n, got) && !E.polys.empty() && got == bare;
        int other = -1;
        if (ok) {   // the room block differs from the game's only in the record's u, v, page and palette (Opaque changes no byte)
            const Bytes& a = L->c.blocks[(size_t)L->c.room_block].data;
            const Bytes& b = fc.blocks[(size_t)fc.room_block].data;
            other = a.size() == b.size() ? 0 : 1;
            const uint32_t t = poly_.rec + (poly_.n == 4 ? 32u : 24u);
            for (size_t i = 0; i < std::min(a.size(), b.size()); i++) {
                if (a[i] == b[i]) continue;
                bool mine = i >= t && i < t + 4;
                for (int k = 0; k < poly_.n && !mine; k++) mine = i == poly_.rec + k * 8u + 6 || i == poly_.rec + k * 8u + 7;
                if (!mine) other++;
            }
        }
        check(rec_ok && other == 0,
              strfmt("the build: %s, errors %d; the record there %s, %s; other bytes of the room block changed: %d", built ? "ok" : "failed",
                     rep.errors, ok ? uvs(got).c_str() : "not read", rec_ok ? "the edit without Opaque" : "NOT the edit", other));
    }
    if (n == 234) hist_undo();
    if (n == 240) {   // Undo: see-through again
        const PolyUV p = poly_now(*L, poly_.rec, poly_.n);
        std::string how;
        const int on = at47(how);
        check(p == p47 && on == 0, strfmt("Undo: %s, on the texel %d,%d; at the view's middle %s", p.opq ? "still opaque" : "not opaque", p.uv[0], p.uv[1],
                                          how.c_str()));
    }
    if (n == 244) {
        const bool ok = poly_set(*L, game, "Polygon texture as in the game");
        const bool saved = save_edit(*L, 9, false);
        std::error_code ec;
        check(ok && saved && E.polys.empty() && !fs::exists(file, ec), "As in the game, Save: none changed, polygon_uv.json gone");
    }
    if (n == 248) finish();
}

}  // namespace dc
