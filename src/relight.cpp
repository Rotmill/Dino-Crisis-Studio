// relight.cpp - a room's own light as the game bakes it (relight.h)
#include "relight.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <thread>
#include <vector>

#include "lights.h"

namespace dc {

namespace {

// ---- what the game's code takes from around it (gpu_vk_raster.cpp) ----
thread_local const char* t_bake_dir = nullptr;   // the job's RoomBake\display (the tone file - ..\tint)
const char* dc_room_bake_dir(void) { return t_bake_dir; }
inline float gl_max3(const float* v) { return v[0] > v[1] ? (v[0] > v[2] ? v[0] : v[2]) : (v[1] > v[2] ? v[1] : v[2]); }

#define RELIGHT_PART 1
#include "relight_game.inc"
#undef RELIGHT_PART

// the game's LmMap: what its bake reads and fills (the Vulkan and the disk's parts are not here)
struct LmMap {
    int relight = 1;
    float amb[3] = {0.f, 0.f, 0.f}, dir[2][6] = {};
    int ndir = 0;
    int room = -1, tot = 0, nb = 0, W = 0, H = 0, TH = 0, npatch = 0, nocc = 0, thr = 1;
    unsigned msig = 0, dsig = 0;
    float sg = 1.f, lstr = 1.f, tau = 48.f;
    long long ntex = 0, nray = 0;
    double ms = 0.0;
    LmFix fx[LM_FIXMAX];
    std::vector<float> v12;
    std::vector<unsigned char> meta;
    std::vector<unsigned> mat;
    std::vector<unsigned char> col;
    int src = 0;
    float bounce = 0.f;
    int nbounce = 0, bcache = 0;
    int brays = 0, ngath = 0, tint = 0, ntint = 0, ntintFile = 0, ntintHere = 0;
    long long nbray = 0;
    float tintNorm = 0.f;
    double msBounce = 0.0, msB1 = 0.0;
    float gin = 0.f;   // (S37l) the bounce's gather points that far inside the polygon's edges (0 - on the edges, as before 10.11 night)
    int nbad = 0;      // (S37l) gather points inside other geometry (they took their neighbours' light)
    float shadow = 1.f;   // (S38h) the room's look: the shadows' strength (1 as before)
    float painted = 0.f;  // (S38h) the painted shading the tone keeps (0 as before)
    float smooth = 0.f;   // (S38h) the light smooth across edges meeting at up to this angle, degrees (0 as before)
    int nstitch = 0;      // (S38h) the polygon edges stitched (rl_stitch)
    int ntonev = 0;       // (S38j) the polygons whose material tone runs across their flat neighbours' corners (rl_tone_verts)
    std::vector<uint16_t> E;
    std::vector<uint32_t> M;
    std::vector<float> T;
    const std::atomic<int>* cancel = nullptr;
};

#define RELIGHT_PART 2
#include "relight_game.inc"
#undef RELIGHT_PART

// a texel of a page as gpu.c reads the video memory (4 / 8 / 15 bits, the palette's place from the CLUT word)
uint16_t rl_texel_vram(const Vram& vr, uint16_t tpage, int cx, int cy, int uu, int vv) {
    const int depth = (tpage >> 7) & 3;
    const int tpx = (tpage & 0xF) * 64, tpy = ((tpage >> 4) & 1) * 256;
    if (depth == 0) {
        const uint16_t w = vr.px[(size_t)(((tpy + vv) & 511) << 10) + (size_t)((tpx + (uu >> 2)) & 1023)];
        return vr.px[(size_t)((cy & 511) << 10) + (size_t)((cx + ((w >> ((uu & 3) * 4)) & 0xF)) & 1023)];
    }
    if (depth == 1) {
        const uint16_t w = vr.px[(size_t)(((tpy + vv) & 511) << 10) + (size_t)((tpx + (uu >> 1)) & 1023)];
        return vr.px[(size_t)((cy & 511) << 10) + (size_t)((cx + ((w >> ((uu & 1) * 8)) & 0xFF)) & 1023)];
    }
    return vr.px[(size_t)(((tpy + vv) & 511) << 10) + (size_t)((tpx + uu) & 1023)];
}

// gpu.c dc_tex_has_alpha: a transparent texel (0x0000) in the window of the polygon's UV (every du-th across, dv-th down)
bool rl_has_alpha(const Vram& vr, uint16_t tpage, uint16_t clut, const int* u, const int* v, int n) {
    int u0 = u[0], u1 = u[0], v0 = v[0], v1 = v[0];
    for (int i = 1; i < n; i++) {
        u0 = std::min(u0, u[i]);
        u1 = std::max(u1, u[i]);
        v0 = std::min(v0, v[i]);
        v1 = std::max(v1, v[i]);
    }
    if (u1 < u0 || v1 < v0) return true;
    const int cx = (clut & 0x3F) * 16, cy = (clut >> 6) & 0x1FF;
    const int du = ((u1 - u0) >> 5) + 1, dv = ((v1 - v0) >> 5) + 1;
    for (int vv = v0; vv <= v1; vv += dv)
        for (int uu = u0; uu <= u1; uu += du)
            if (!rl_texel_vram(vr, tpage, cx, cy, uu, vv)) return true;
    return false;
}

int64_t rl_corner(const MVert& a) { return ((int64_t)(uint16_t)a.x << 32) | ((int64_t)(uint16_t)a.y << 16) | (int64_t)(uint16_t)a.z; }

// the game's lists of texture windows (texclass_list.inc, texclass_inc.py): "glows" whole, the materials - the windows of a screen
struct TcKV { uint64_t h; uint16_t room; uint8_t v; };
const TcKV kGlow[] = {
#define TC_GLOW_LIST
#include "texclass_list.inc"
#undef TC_GLOW_LIST
};
const TcKV kScreen[] = {
#define TC_SCREEN_LIST
#include "texclass_list.inc"
#undef TC_SCREEN_LIST
};

// gpu.c texlist_val: the first line of the window that fits the room (a line of no room - any room)
int rl_tc_val(const TcKV* a, size_t n, uint64_t h, unsigned rc) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        const size_t m = (lo + hi) >> 1;
        if (a[m].h < h) lo = m + 1;
        else hi = m;
    }
    for (size_t i = lo; i < n && a[i].h == h; i++)
        if (!rc || !a[i].room || a[i].room == rc) return a[i].v;
    return 0;
}

// gpu.c dc_tex_class: the window of the polygon's UV - FNV-1a 64 of its size and of every du-th texel across, dv-th down
bool rl_win_hash(const Vram& vr, uint16_t tpage, uint16_t clut, const int* u, const int* v, int n, uint64_t& out) {
    int u0 = u[0], u1 = u[0], v0 = v[0], v1 = v[0];
    for (int i = 1; i < n; i++) {
        u0 = std::min(u0, u[i]);
        u1 = std::max(u1, u[i]);
        v0 = std::min(v0, v[i]);
        v1 = std::max(v1, v[i]);
    }
    if (u1 < u0 || v1 < v0) return false;
    const int cx = (clut & 0x3F) * 16, cy = (clut >> 6) & 0x1FF;
    const int du = ((u1 - u0) >> 5) + 1, dv = ((v1 - v0) >> 5) + 1;
    const int ww = u1 - u0, hh = v1 - v0;
    uint64_t h = 0xCBF29CE484222325ull;
    auto fnv = [&h](int b) { h = (h ^ (uint64_t)(uint8_t)b) * 1099511628211ull; };
    fnv(ww);
    fnv(ww >> 8);
    fnv(hh);
    fnv(hh >> 8);
    for (int vv = v0; vv <= v1; vv += dv)
        for (int uu = u0; uu <= u1; uu += du) {
            const uint16_t t = rl_texel_vram(vr, tpage, cx, cy, uu, vv);
            fnv(t);
            fnv(t >> 8);
        }
    out = h;
    return true;
}

// a quad's halves (0 1 2) and (1 3 2): the same record, page, palette and group; the second's corners 0 and 2 - the first's 1, 2
// (skip - both halves skipped or both not)
std::vector<int> rl_partners(const std::vector<MTri>& tris, const std::vector<uint8_t>& skip) {
    const size_t n = tris.size();
    auto skipped = [&](size_t i) { return i < skip.size() && skip[i] != 0; };
    using Key = std::array<int64_t, 5>;
    auto key = [&](const MTri& t, int a, int b) -> Key {
        return {(int64_t)t.rec, ((int64_t)t.tpage << 16) | t.clut, (int64_t)t.group, rl_corner(t.v[a]), rl_corner(t.v[b])};
    };
    std::map<Key, size_t> firsts;
    for (size_t i = 0; i < n; i++)
        if (tris[i].part == 1) firsts.emplace(key(tris[i], 1, 2), i);
    std::vector<int> partner(n, -1);
    for (size_t i = 0; i < n; i++) {
        if (tris[i].part != 2) continue;
        auto it = firsts.find(key(tris[i], 0, 2));
        if (it == firsts.end() || partner[it->second] >= 0 || skipped(i) != skipped(it->second)) continue;
        partner[it->second] = (int)i;
        partner[i] = (int)it->second;
    }
    return partner;
}

// gpu_vk_raster.cpp gl_texel_rgb: a texel's colour (0..248); false - transparent (0x0000)
bool rl_texel_rgb(const Vram& vr, int tp, int cx, int cy, int u, int v, float* rgb) {
    const uint16_t tx = rl_texel_vram(vr, (uint16_t)tp, cx, cy, u & 255, v & 255);
    if (!tx) return false;
    rgb[0] = (float)(tx & 31) * 8.f;
    rgb[1] = (float)((tx >> 5) & 31) * 8.f;
    rgb[2] = (float)((tx >> 10) & 31) * 8.f;
    return true;
}

// gpu_vk_raster.cpp gl_room_tricol (glow_light_hue 1): the mean of 7 texels of the triangle's UV (its corners, the edges' middles,
// its middle; the transparent ones left out), the page as the game's stream reads it (its float lane rounds an odd page to the
// next one: DC_GLOW_LIGHT_TRUEPAGE=0); a see-through one not raw - the hue of its corners' colour; false - it gives no light
bool rl_fixture_col(const Vram& vr, const MTri& t, float* col) {
    int tp = t.tpage & 0x1FF;
    if (tp & 1) tp = (tp + 1) & 0x1FF;
    const int cx = (t.clut & 0x3F) * 16, cy = (t.clut >> 6) & 0x1FF;
    const float u0 = t.v[0].u, v0 = t.v[0].v, u1 = t.v[1].u, v1 = t.v[1].v, u2 = t.v[2].u, v2 = t.v[2].v;
    const float uvs[7][2] = {{u0, v0}, {u1, v1}, {u2, v2}, {(u0 + u1) * 0.5f, (v0 + v1) * 0.5f}, {(u1 + u2) * 0.5f, (v1 + v2) * 0.5f},
                             {(u0 + u2) * 0.5f, (v0 + v2) * 0.5f}, {(u0 + u1 + u2) / 3.f, (v0 + v1 + v2) / 3.f}};
    col[0] = col[1] = col[2] = 0.f;
    int nn = 0;
    for (int s = 0; s < 7; s++) {
        float c[3];
        if (!rl_texel_rgb(vr, tp, cx, cy, (int)uvs[s][0], (int)uvs[s][1], c)) continue;
        for (int q = 0; q < 3; q++) col[q] += c[q];
        nn++;
    }
    if (!nn) return false;
    for (int q = 0; q < 3; q++) col[q] /= (float)nn;
    if ((t.code & 2) && !(t.code & 1)) {
        float vcm[3], mx = 0.f;
        for (int q = 0; q < 3; q++) {
            vcm[q] = (float)(((t.rgb[0] >> (8 * q)) & 255u) + ((t.rgb[1] >> (8 * q)) & 255u) + ((t.rgb[2] >> (8 * q)) & 255u)) / 3.f;
            mx = std::max(mx, vcm[q]);
        }
        if (mx < 2.f) return false;
        for (int q = 0; q < 3; q++) col[q] = col[q] * vcm[q] / mx;
    }
    return true;
}

}  // namespace

float relight_half(uint16_t h) {
    const uint32_t e = (h >> 10) & 31u, m = h & 1023u;
    float f;
    if (!e) f = (float)m * (1.0f / 16777216.0f);
    else if (e == 31) f = 65504.0f;
    else f = ldexpf(1.0f + (float)m / 1024.0f, (int)e - 15);
    return (h & 0x8000u) ? -f : f;
}

void relight_game_defaults(RelightJob& J) {   // rl_job_new: the game's own readers (its defaults - the dev and the release set none)
    J.bounce = rl_bounce_env();
    J.bounces = rl_bounces_env();
    J.rays = rl_bounce_rays_env();
    J.tint = rl_tint_env();
    J.gin = rl_edge_in_env();   // (S37l) DC_ROOM_RELIGHT_EDGE, _EDGE_IN
    J.tau = 48.f;   // lm_tau_env
}

// pt_renderer.c lj_parse (what the game takes of lights.json) and dc_relight_lights (the bake's records)
void relight_lights(const std::vector<RoomLight>& list, RelightJob& J) {
    struct Pt { int game = -1, on = 1, spot = 0, shp = 0, rect = 0; float pos[3] = {0, 0, 0}, rad = 0, size = 0, len = 0, yaw = 0,
                pitch = 0, roll = 0, col[3] = {0, 0, 0}, str = 2048, ang[2] = {30, 30}, soft = 0, area[2] = {0, 0}; };
    struct Dir { int slot = 0, on = 1; float col[3] = {0, 0, 0}, dir[3] = {0, 0, 0}; };
    std::vector<Pt> pts;
    std::vector<Dir> ds;
    float lja[3] = {0, 0, 0};
    for (const RoomLight& l : list) {
        if (l.type == LT_POINT || l.type == LT_SPOT) {
            if (pts.size() >= 64) continue;   // LJ_MAXP
            Pt P;
            P.spot = l.type == LT_SPOT;
            P.game = l.game >= 0 && l.game < 1000 ? l.game : -1;
            P.on = l.on ? 1 : 0;
            for (int q = 0; q < 3; q++) P.pos[q] = (float)l.pos[q];
            P.rad = (float)l.radius;
            P.size = std::clamp((float)l.size, 0.f, 30000.f);
            P.len = std::clamp((float)l.length, 0.f, 60000.f);
            P.yaw = l.yaw;
            P.pitch = l.pitch;
            P.shp = P.spot ? 0 : (l.shape == 1 && P.len >= 1.f) ? 2 : (P.size >= 1.f) ? 1 : 0;
            for (int q = 0; q < 3; q++) P.col[q] = (float)l.col[q];
            P.str = (float)l.strength;
            if (P.spot) {
                P.roll = l.roll;
                P.rect = l.beam == 1;
                for (int q = 0; q < 2; q++) P.ang[q] = std::clamp(l.angle[q] >= 1.f ? l.angle[q] : 1.f, 1.f, 89.f);
                P.soft = std::clamp(l.soft >= 0.f ? l.soft : 0.f, 0.f, 89.f);
                for (int q = 0; q < 2; q++) P.area[q] = std::clamp((float)l.area[q], 0.f, 65535.f);
            }
            pts.push_back(P);
        } else if (l.type == LT_AMBIENT) {
            if (l.on)
                for (int q = 0; q < 3; q++) lja[q] += l.col[q] < 0 ? 0.f : (l.col[q] > 255 ? 255.f : (float)l.col[q]);
        } else if (l.type == LT_DIR) {
            if (ds.size() >= 8) continue;
            Dir D;
            D.slot = l.game == LG_DIR1 ? 1 : l.game == LG_DIR2 ? 2 : 0;
            D.on = l.on ? 1 : 0;
            for (int q = 0; q < 3; q++) {
                D.col[q] = (float)l.col[q];
                D.dir[q] = (float)l.dir[q];
            }
            ds.push_back(D);
        }
    }
    for (int q = 0; q < 3; q++) J.amb[q] = (lja[q] > 255.f ? 255.f : lja[q]) / 256.f;
    int s0 = -1, s1 = -1;
    for (int k = 0; k < (int)ds.size(); k++) {
        if (ds[(size_t)k].slot == 1 && s0 < 0) s0 = k;
        else if (ds[(size_t)k].slot == 2 && s1 < 0) s1 = k;
    }
    for (int k = 0; k < (int)ds.size(); k++) {
        if (k == s0 || k == s1) continue;
        if (s0 < 0) s0 = k;
        else if (s1 < 0) s1 = k;
    }
    int nd = 0;
    for (int s = 0; s < 2; s++) {
        const int k = s ? s1 : s0;
        if (k < 0 || !ds[(size_t)k].on) continue;
        float* D = J.dir[nd];
        for (int q = 0; q < 3; q++) {
            const float c = std::clamp(roundf(ds[(size_t)k].col[q]), 0.f, 255.f);
            const float v = std::clamp(roundf(ds[(size_t)k].dir[q]), -32768.f, 32767.f);
            D[q] = c / 32.f;
            D[3 + q] = v / 4096.f;
        }
        nd++;
    }
    J.ndir = nd;
    J.lamps.clear();
    int nrec = 0;
    for (const Pt& P : pts)
        if (P.game >= 0) nrec++;
    int nnew = 0;
    const int cap = 32;   // RL_MAX
    for (int pass = 0; pass < 2; pass++)
        for (size_t k = 0; k < pts.size() && (int)J.lamps.size() < cap; k++) {
            const Pt& P = pts[k];
            if ((P.game >= 0) != (pass == 0)) continue;
            if (pass == 1) {
                if (nrec + nnew >= 32) break;
                nnew++;
            }
            if (!P.on) continue;
            std::array<float, 32> o{};
            float R = roundf(P.rad), S = roundf(P.str);
            R = std::clamp(R, 1.f, 20000.f);
            S = std::clamp(S, 0.f, 65535.f);
            for (int q = 0; q < 3; q++) {
                const float p = std::clamp(roundf(P.pos[q]), -32768.f, 32767.f);
                const float c = std::clamp(roundf(P.col[q]), 0.f, 255.f);
                o[(size_t)q] = p;
                o[(size_t)(3 + q)] = c / 32.f * S / 4096.f;
            }
            if (!(o[3] > 0.f || o[4] > 0.f || o[5] > 0.f)) continue;
            o[6] = R;
            const float k1 = 0.017453293f, y = P.yaw * k1, pt = P.pitch * k1, rl = P.roll * k1;
            if (P.spot) {
                const float d[3] = {cosf(pt) * sinf(y), -sinf(pt), cosf(pt) * cosf(y)};
                const float r0[3] = {cosf(y), 0.f, -sinf(y)};
                const float v0[3] = {d[1] * r0[2] - d[2] * r0[1], d[2] * r0[0] - d[0] * r0[2], d[0] * r0[1] - d[1] * r0[0]};
                o[7] = 2.f;
                for (int q = 0; q < 3; q++) {
                    o[(size_t)(13 + q)] = d[q];
                    o[(size_t)(16 + q)] = r0[q] * cosf(rl) + v0[q] * sinf(rl);
                    o[(size_t)(19 + q)] = -r0[q] * sinf(rl) + v0[q] * cosf(rl);
                }
                o[22] = P.ang[0];
                o[23] = P.ang[1];
                o[24] = P.soft;
                o[25] = roundf(P.area[0]);
                o[26] = roundf(P.area[1]);
                o[27] = P.rect ? 1.f : 0.f;
            } else {
                o[7] = P.shp == 2 ? 1.f : 0.f;
                o[8] = P.size;
                if (P.shp == 2) {
                    o[9] = 0.5f * P.len;
                    o[10] = cosf(pt) * sinf(y);
                    o[11] = -sinf(pt);
                    o[12] = cosf(pt) * cosf(y);
                }
            }
            J.lamps.push_back(o);
        }
}

void relight_model(const std::vector<MTri>& tris, const std::vector<uint8_t>& skip, const std::vector<uint8_t>& two,
                   const Vram& vram, int room, RelightJob& J, std::vector<int>& tri_poly, std::vector<uint8_t>& tri_flag) {
    const size_t n = tris.size();
    tri_poly.assign(n, 0);
    tri_flag.assign(n, 0);
    J.v12.clear();
    J.meta.clear();
    J.mat.clear();
    J.col.clear();
    auto skipped = [&](size_t i) { return i < skip.size() && skip[i] != 0; };
    const std::vector<int> partner = rl_partners(tris, skip);
    const bool vr_ok = vram.px.size() >= (size_t)1024 * 512;
    // what the shader knows of the texture: per polygon (the game classes the whole quad's window), for every triangle
    const unsigned rc = (unsigned)room & 0xFFFu;
    for (size_t i = 0; i < n; i++) {
        const MTri& t = tris[i];
        if (t.part == 2 && partner[i] >= 0) continue;   // with its first half
        const MTri* h2 = (t.part == 1 && partner[i] >= 0) ? &tris[(size_t)partner[i]] : nullptr;
        uint8_t f = 0;
        if (!(t.code & 4)) f |= RL_FLAT;
        else {
            if (t.code & 1) f |= RL_RAW;
            uint64_t h = 0;
            const int nv = h2 ? 4 : 3;
            const int uu[4] = {t.v[0].u, t.v[1].u, t.v[2].u, h2 ? h2->v[1].u : t.v[2].u};
            const int vv[4] = {t.v[0].v, t.v[1].v, t.v[2].v, h2 ? h2->v[1].v : t.v[2].v};
            if (vr_ok && rl_win_hash(vram, t.tpage, t.clut, uu, vv, nv, h)) {
                if (rl_tc_val(kGlow, sizeof kGlow / sizeof kGlow[0], h, rc)) f |= RL_GLOWS;
                if ((rl_tc_val(kScreen, sizeof kScreen / sizeof kScreen[0], h, rc) & 7) == 7) f |= RL_SCREEN;
            }
        }
        tri_flag[i] = f;
        if (h2) tri_flag[(size_t)partner[i]] = f;
    }
    for (size_t i = 0; i < n; i++) {
        if (skipped(i) || tri_poly[i]) continue;
        const MTri& t = tris[i];
        const MTri* h2 = nullptr;   // the second half of a quad
        if (t.part == 1 && partner[i] >= 0) h2 = &tris[(size_t)partner[i]];
        else if (t.part == 2 && partner[i] >= 0) continue;   // with its first half
        const int nv = h2 ? 4 : 3;
        const MVert* c[4] = {&t.v[0], &t.v[1], &t.v[2], h2 ? &h2->v[1] : &t.v[2]};
        const uint32_t rgb[4] = {t.rgb[0], t.rgb[1], t.rgb[2], h2 ? h2->rgb[1] : t.rgb[2]};
        const int id = (int)J.meta.size() + 1;
        tri_poly[i] = id;
        if (h2) tri_poly[(size_t)partner[i]] = id;
        for (int q = 0; q < 4; q++) {
            J.v12.push_back((float)c[q]->x);
            J.v12.push_back((float)c[q]->y);
            J.v12.push_back((float)c[q]->z);
        }
        unsigned m = 1u;
        if (nv == 4) m |= 4u;
        if (t.code & 2) m |= 8u;
        if ((t.code & 4) && vr_ok) {
            int uu[4], vv[4];
            for (int q = 0; q < nv; q++) {
                uu[q] = c[q]->u;
                vv[q] = c[q]->v;
            }
            if (rl_has_alpha(vram, t.tpage, t.clut, uu, vv, nv)) m |= 16u;
        }
        if (i < two.size() && two[i]) m |= 32u;
        J.meta.push_back((uint8_t)m);
        J.mat.push_back((t.code & 4) ? ((uint32_t)t.tpage | ((uint32_t)t.clut << 16)) : 0xFFFFFFFFu);
        for (int q = 0; q < 4; q++) {   // pt_renderer.c rl_blood_red: the blood of ST50C red, as the game draws it
            const uint32_t cc = rgb[q] & 0xFFFFFFu;
            float r = (float)(cc & 255u), g = (float)((cc >> 8) & 255u), b = (float)((cc >> 16) & 255u);
            if (cc == 0x001428u) { r = 76.f; g = 6.f; b = 5.f; }
            else if (cc == 0x000514u) { r = 38.f; g = 3.f; b = 2.5f; }
            J.col.push_back((uint8_t)(r > 255.f ? 255.f : r));
            J.col.push_back((uint8_t)(g > 255.f ? 255.f : g));
            J.col.push_back((uint8_t)(b > 255.f ? 255.f : b));
        }
    }
}

void relight_fixtures(const std::vector<MTri>& tris, const std::vector<uint8_t>& use, const Vram& vram, int room,
                      std::vector<GlowFixture>& out, float str, float rad) {
    out.clear();
    const size_t n = tris.size();
    if (vram.px.size() < (size_t)1024 * 512 || !n) return;
    enum { GFN = 2048, GLF_MAX = 128, GLF_TILE = 1600 };
    const unsigned rc = (unsigned)room & 0xFFFu;
    // glfix_refresh: the room mesh's 'glows' triangles (each classed by its own 3 UV), of area 0.5 and more
    std::vector<int> ti;
    std::vector<std::array<float, 3>> cen;
    std::vector<float> ar, ext;
    for (size_t i = 0; i < n && (int)ti.size() < GFN; i++) {
        if (i >= use.size() || !use[i]) continue;
        const MTri& t = tris[i];
        const int u[3] = {t.v[0].u, t.v[1].u, t.v[2].u}, v[3] = {t.v[0].v, t.v[1].v, t.v[2].v};
        uint64_t h = 0;
        if (!rl_win_hash(vram, t.tpage, t.clut, u, v, 3, h) || !rl_tc_val(kGlow, sizeof kGlow / sizeof kGlow[0], h, rc)) continue;
        float p[3][3];
        for (int k = 0; k < 3; k++) {
            p[k][0] = t.v[k].x;
            p[k][1] = t.v[k].y;
            p[k][2] = t.v[k].z;
        }
        const float e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
        const float e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
        const float cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2], cz = e1[0] * e2[1] - e1[1] * e2[0];
        const float a = 0.5f * sqrtf(cx * cx + cy * cy + cz * cz);
        if (a < 0.5f) continue;
        std::array<float, 3> c;
        for (int q = 0; q < 3; q++) c[q] = (p[0][q] + p[1][q] + p[2][q]) / 3.f;
        float mx = 0.f;
        for (int k = 0; k < 3; k++) {
            const float dx = p[k][0] - c[0], dy = p[k][1] - c[1], dz = p[k][2] - c[2];
            mx = std::max(mx, sqrtf(dx * dx + dy * dy + dz * dz));
        }
        ti.push_back((int)i);
        cen.push_back(c);
        ar.push_back(a);
        ext.push_back(mx);
    }
    const int ng = (int)ti.size();
    if (!ng) return;
    // joined as the lamps of textures are: the centres nearer than the sum of the reaches + 30
    std::vector<int> par((size_t)ng);
    for (int i = 0; i < ng; i++) par[(size_t)i] = i;
    auto find = [&par](int i) {
        while (par[(size_t)i] != i) {
            par[(size_t)i] = par[(size_t)par[(size_t)i]];
            i = par[(size_t)i];
        }
        return i;
    };
    for (int i = 0; i < ng; i++)
        for (int j = i + 1; j < ng; j++) {
            const float dx = cen[(size_t)i][0] - cen[(size_t)j][0], dy = cen[(size_t)i][1] - cen[(size_t)j][1],
                        dz = cen[(size_t)i][2] - cen[(size_t)j][2];
            const float lim = ext[(size_t)i] + ext[(size_t)j] + 30.f;
            if (dx * dx + dy * dy + dz * dz < lim * lim) {
                const int a = find(i), b = find(j);
                if (a != b) par[(size_t)b] = a;
            }
        }
    // a group's box; wider than GLF_TILE along an axis - equal tiles along it (up to 8), a triangle - into the tile of its centre
    auto corner = [&](int i, int k, int q) -> float {
        const MVert& m = tris[(size_t)ti[(size_t)i]].v[k];
        return q == 0 ? (float)m.x : q == 1 ? (float)m.y : (float)m.z;
    };
    std::vector<std::array<float, 6>> rb((size_t)ng);
    for (int i = 0; i < ng; i++)
        if (find(i) == i)
            for (int q = 0; q < 3; q++) {
                rb[(size_t)i][q] = 1e30f;
                rb[(size_t)i][3 + q] = -1e30f;
            }
    for (int i = 0; i < ng; i++) {
        const int r = find(i);
        for (int k = 0; k < 3; k++)
            for (int q = 0; q < 3; q++) {
                const float x = corner(i, k, q);
                rb[(size_t)r][q] = std::min(rb[(size_t)r][q], x);
                rb[(size_t)r][3 + q] = std::max(rb[(size_t)r][3 + q], x);
            }
    }
    std::vector<int> lab((size_t)ng);
    for (int i = 0; i < ng; i++) {
        const int r = find(i);
        int ix[3];
        for (int q = 0; q < 3; q++) {
            const float e = rb[(size_t)r][3 + q] - rb[(size_t)r][q];
            int nt = (int)ceilf(e / (float)GLF_TILE);
            nt = std::clamp(nt, 1, 8);
            int k = (int)((cen[(size_t)i][q] - rb[(size_t)r][q]) / (e > 1e-3f ? e : 1.f) * (float)nt);
            ix[q] = std::clamp(k, 0, nt - 1);
        }
        lab[(size_t)i] = (r << 9) | (ix[0] << 6) | (ix[1] << 3) | ix[2];
    }
    // the fixtures: area, the centre by area (the order - as the triangles come)
    std::vector<int> fl, gfi((size_t)ng);
    std::vector<float> fa;
    std::vector<std::array<float, 3>> fc;
    for (int i = 0; i < ng; i++) {
        int f = 0;
        while (f < (int)fl.size() && fl[(size_t)f] != lab[(size_t)i]) f++;
        if (f == (int)fl.size()) {
            fl.push_back(lab[(size_t)i]);
            fa.push_back(0.f);
            fc.push_back({0.f, 0.f, 0.f});
        }
        gfi[(size_t)i] = f;
        fa[(size_t)f] += ar[(size_t)i];
        for (int q = 0; q < 3; q++) fc[(size_t)f][q] += cen[(size_t)i][q] * ar[(size_t)i];
    }
    const int nf = (int)fl.size();
    std::vector<int> ord((size_t)nf), f2n((size_t)nf, -1);
    for (int f = 0; f < nf; f++) ord[(size_t)f] = f;
    std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return fa[(size_t)a] > fa[(size_t)b]; });   // the largest first
    std::vector<int> fo;   // the fixture's number -> its fixture of the list
    for (int oi = 0; oi < nf && (int)fo.size() < GLF_MAX; oi++) {
        const int f = ord[(size_t)oi];
        if (fa[(size_t)f] < 1.f) continue;
        f2n[(size_t)f] = (int)fo.size();
        fo.push_back(f);
    }
    const int nk = (int)fo.size();
    // gl_room_mesh: a triangle's colour, its face and which of the 26 sides it faces (both - a see-through one, or one with a
    // transparent texel in the window of its quad); gl_room_out (DC_GLOW_ROOM_FIXED): the fixture's area and colour seen from
    // each side, the side it is largest from gives its colour (the sides of nearly the same area together), power and reach
    float dirs[26][3];
    {
        int k = 0;
        for (int x = -1; x <= 1; x++)
            for (int y = -1; y <= 1; y++)
                for (int z = -1; z <= 1; z++) {
                    if (!x && !y && !z) continue;
                    const float l = sqrtf((float)(x * x + y * y + z * z));
                    dirs[k][0] = (float)x / l;
                    dirs[k][1] = (float)y / l;
                    dirs[k][2] = (float)z / l;
                    k++;
                }
    }
    const std::vector<int> partner = rl_partners(tris, std::vector<uint8_t>());
    std::vector<std::array<float, 26>> fD((size_t)nk);
    std::vector<std::array<float, 78>> fDc((size_t)nk);
    for (int f = 0; f < nk; f++) {
        fD[(size_t)f].fill(0.f);
        fDc[(size_t)f].fill(0.f);
    }
    for (int i = 0; i < ng; i++) {
        const int f = f2n[(size_t)gfi[(size_t)i]];
        if (f < 0) continue;
        const MTri& t = tris[(size_t)ti[(size_t)i]];
        float col[3];
        if (!rl_fixture_col(vram, t, col)) continue;
        bool two = (t.code & 2) != 0;
        if (!two) {
            int u[6], v[6], m = 0;
            for (int k = 0; k < 3; k++) {
                u[m] = t.v[k].u;
                v[m] = t.v[k].v;
                m++;
            }
            const int o = partner[(size_t)ti[(size_t)i]];
            if (o >= 0)
                for (int k = 0; k < 3; k++) {
                    u[m] = tris[(size_t)o].v[k].u;
                    v[m] = tris[(size_t)o].v[k].v;
                    m++;
                }
            two = rl_has_alpha(vram, t.tpage, t.clut, u, v, m);
        }
        const float e1[3] = {(float)(t.v[1].x - t.v[0].x), (float)(t.v[1].y - t.v[0].y), (float)(t.v[1].z - t.v[0].z)};
        const float e2[3] = {(float)(t.v[2].x - t.v[0].x), (float)(t.v[2].y - t.v[0].y), (float)(t.v[2].z - t.v[0].z)};
        const float nn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const float nl = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
        const float a = ar[(size_t)i];
        for (int k = 0; k < 26; k++) {
            const bool faces = two || (nl > 1e-6f && nn[0] * dirs[k][0] + nn[1] * dirs[k][1] + nn[2] * dirs[k][2] > 0.05f * nl);
            if (!faces) continue;
            fD[(size_t)f][k] += a;
            for (int q = 0; q < 3; q++) fDc[(size_t)f][k * 3 + q] += col[q] * a;
        }
    }
    for (int f = 0; f < nk; f++) {
        float ax = 0.f;
        for (int k = 0; k < 26; k++) ax = std::max(ax, fD[(size_t)f][k]);
        if (ax < 1.f) continue;   // none of its triangles gives light
        float sa = 0.f, sc[3] = {0.f, 0.f, 0.f};
        for (int k = 0; k < 26; k++)
            if (fD[(size_t)f][k] >= 0.98f * ax) {
                sa += fD[(size_t)f][k];
                for (int q = 0; q < 3; q++) sc[q] += fDc[(size_t)f][k * 3 + q];
            }
        if (sa <= 0.f) continue;
        const float sz = sqrtf(ax) / 300.f;
        const float ki = std::clamp(sz, 0.35f, 1.5f), kr = std::clamp(sz, 0.6f, 1.6f);
        const int g = fo[(size_t)f];
        GlowFixture G;
        for (int q = 0; q < 3; q++) {
            G.pos[q] = fc[(size_t)g][q] / fa[(size_t)g];
            G.col[q] = sc[q] / sa * ki / 255.f * str;
        }
        G.reach = rad * kr;
        G.area = fa[(size_t)g];
        G.side = ax;
        out.push_back(G);
    }
}

bool relight_bake(const RelightJob& in, RelightMap& out, const std::atomic<int>* cancel) {
    static const std::atomic<int> none{0};
    const int tot = (int)in.meta.size();
    out = RelightMap();
    if (tot <= 0 || in.v12.size() < (size_t)tot * 12u) return false;
    std::unique_ptr<LmMap> J(new LmMap());   // as rl_job_new
    LmMap& L = *J;
    L.cancel = cancel ? cancel : &none;
    L.relight = 1;
    L.room = in.room;
    L.tot = tot;
    L.lstr = 1.f;
    L.tau = std::clamp(in.tau, 16.f, 512.f);
    L.sg = 1.f;
    L.v12 = in.v12;
    L.meta.assign(in.meta.begin(), in.meta.end());
    L.src = in.src;
    L.bounce = std::clamp(in.bounce, 0.f, 0.95f);
    L.nbounce = L.bounce > 0.f ? std::max(0, in.bounces) : 0;
    if (!L.nbounce) L.bounce = 0.f;
    L.gin = L.nbounce > 0 ? std::clamp(in.gin, 0.f, 200.f) : 0.f;   // (S37l) the junctions of walls and floors
    L.shadow = std::clamp(in.shadow, 0.f, 10.f);   // 12.11.2026 (S38h): the room's look (rl_job_new)
    L.painted = std::clamp(in.painted, 0.f, 1.f);
    L.smooth = std::clamp(in.smooth, 0.f, 90.f);
    L.brays = L.bounce > 0.f ? std::clamp(in.rays, 8, 512) : 0;
    L.tint = in.tint && in.mat.size() >= (size_t)tot && in.col.size() >= (size_t)tot * 12u ? 1 : 0;
    if (L.tint) {
        L.mat.assign(in.mat.begin(), in.mat.begin() + tot);
        L.col.assign(in.col.begin(), in.col.begin() + (size_t)tot * 12u);
    }
    for (int q = 0; q < 3; q++) L.amb[q] = in.amb[q];
    L.ndir = std::clamp(in.ndir, 0, 2);
    for (int d = 0; d < L.ndir; d++)
        for (int q = 0; q < 6; q++) L.dir[d][q] = in.dir[d][q];
    int nb = 0;
    for (size_t i = 0; i < in.lamps.size() && nb < LM_FIXMAX; i++) rl_fix_from(L.fx[nb++], in.lamps[i].data());
    L.nb = nb;
    const std::string bd = in.bake_dir + "\\display";   // rl_tint_path: <RoomBake\display>\..\tint
    t_bake_dir = bd.c_str();
    LARGE_INTEGER qf, q0, q1;
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&q0);
    const int ok = lm_bake(L);
    QueryPerformanceCounter(&q1);
    t_bake_dir = nullptr;
    if (!ok || L.cancel->load()) return false;
    out.W = L.W;
    out.H = L.H;
    out.TH = L.TH;
    out.tot = L.tot;
    out.npatch = L.npatch;
    out.nocc = L.nocc;
    out.nlamps = L.nb;
    out.bounces = L.nbounce;
    out.rays = L.brays;
    out.threads = L.thr;
    out.ntint = L.ntint;
    out.ntintFile = L.ntintFile;
    out.ntintHere = L.ntintHere;
    out.src = L.src;
    out.tau = L.tau;
    out.tintNorm = L.tintNorm;
    out.ntex = L.ntex;
    out.nray = L.nray;
    out.nbray = L.nbray;
    out.ms = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart;
    out.msBounce = L.msBounce;
    out.gin = L.gin;
    out.nbad = L.nbad;
    out.shadow = L.shadow;   // (S38h)
    out.painted = L.painted;
    out.smooth = L.smooth;
    out.nstitch = L.nstitch;
    out.ntonev = L.ntonev;   // (S38j)
    out.E.swap(L.E);
    out.T.swap(L.T);
    return true;
}

}  // namespace dc
