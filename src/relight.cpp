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
#include <fstream>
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
    float dirp[2][4] = {};     // (S170) RelightJob::dirp
    float dirz[2][8] = {};     // (S173) RelightJob::dirz
    int room = -1, tot = 0, nb = 0, W = 0, H = 0, TH = 0, npatch = 0, nocc = 0, thr = 1;
    unsigned msig = 0, dsig = 0;
    float sg = 1.f, lstr = 1.f, tau = 48.f;
    long long ntex = 0, nray = 0;
    double ms = 0.0;
    LmFix fx[LM_FIXMAX];
    std::vector<float> v12;
    std::vector<unsigned char> meta;
    std::vector<int> own;      // (S182) RelightJob::own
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
    int nsurf = 0, nsurfPoly = 0;   // (S163) the tone's surfaces of two polygons or more, the polygons in them (rl_tone_surfaces)
    std::vector<RlSeamEnd> seam;   // (S164) the texture seams' edge ends (rl_seams; empty - none)
    int nseam = 0;                 // (S164) the polygons whose light took a factor (rl_finish)
    std::vector<float> sn;   // (S154) 12 a polygon: its corners' normals of the bake's "smooth" (zeros - none; empty - no such thing)
    std::vector<float> dens;   // (S160) a polygon's texel is tau / this (the edges of shadows finer; empty - all tau)
    long long texmax = 0;      // (S160) the map's limit of texels (0 - the game's LM_TEX_MAX)
    int nfine = 0;             // (S160) the polygons baked finer
    long long ntex1 = 0;       // (S160) the first map's texels
    float falloff = 0.f;       // (S161) the lamps' falloff: 0 the game's straight line, 1 physical (rl_fall)
    int samp = 0;              // (S161) a texel's rays a lamp at most (0 - rl_samp_env: 64)
    std::vector<unsigned char> notone;   // (S167) RelightJob::notone (empty - none)
    int nnotone = 0;                     // (S167) the polygons of it taken out of an emissive area (rl_finish)
    std::vector<unsigned char> ntlow;    // (S167) a taken-out polygon toned down to the room (rl_finish; empty - none)
    int nntlow = 0;                      // (S167) how many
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

// 19.12.2026 (S172, the game's glow self: gpu.c texlist_roomed): the line that matched (the same search as rl_tc_val) is bound to
// a room - its window is one colour or shared by different textures (make_cfg.py), not a texture of its own: 1; a line of no
// room (the library's "#N"): 0; none: -1
static int rl_tc_roomed(const TcKV* a, size_t n, uint64_t h, unsigned rc) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        const size_t m = (lo + hi) >> 1;
        if (a[m].h < h) lo = m + 1;
        else hi = m;
    }
    for (size_t i = lo; i < n && a[i].h == h; i++)
        if (!rc || !a[i].room || a[i].room == rc) return a[i].room != 0;
    return -1;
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
    struct Dir { int slot = 0, on = 1, from = 0, zone = 0; float col[3] = {0, 0, 0}, dir[3] = {0, 0, 0}, pos[3] = {0, 0, 0}, zb[6] = {}; };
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
                D.pos[q] = (float)l.pos[q];   // (S170)
            }
            D.from = l.from_place ? 1 : 0;
            D.zone = l.zone == 1 || l.zone == 2 ? l.zone : 0;   // (S173) its area
            for (int q = 0; q < 6; q++) D.zb[q] = D.zone == 1 ? (float)l.zbox[q] : D.zone == 2 && q < 4 ? (float)l.zsph[q] : 0.f;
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
        for (int q = 0; q < 3; q++) J.dirp[nd][q] = ds[(size_t)k].pos[q];   // (S170) its place; from there or from far off
        J.dirp[nd][3] = ds[(size_t)k].from ? 1.f : 0.f;
        J.dirz[nd][0] = (float)ds[(size_t)k].zone;   // (S173) its area
        for (int q = 0; q < 6; q++) J.dirz[nd][1 + q] = ds[(size_t)k].zb[q];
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

// 17.12.2026 (S164, the studio; the player of ST10E: "on this road, on the floor, visible seams between the textures ... in the
// original ... none of these visible seams ... Globally I mean fixing such things"; "you found the cause - will you fix these
// seams?"): the game's textures have light painted in them (a lamp's pool on a road's tile, a light strip across the road), and
// the texture steps where the next polygon begins. The game hides much of that with the corners' painted colour (ST10E's strip
// across the road: its texture 2.5 times the road's, its corners painted 33 by the road's 75). My light leaves the painted colour
// out (Painted shading 0), so the texture's steps showed. rl_seams measures them: on an edge two polygons share (meeting at up to
// 45 degrees, on its two sides; both textured, neither raw nor see-through nor two-sided, no glowing fixture or screen), at each
// of its ends t - the step of the texture's brightness across the edge (its texels up to 5.5 in from the edge, along the edge's
// half by that end; transparent texels left out), v - the step of the corners' painted brightness there; rl_finish sets the light
// by them. DCME_SEAM=0 - none; DCME_SEAM_DUMP=<folder> - seam_STxxx.txt (the checks)
struct RlSeamIn { int u[4] = {0, 0, 0, 0}, v[4] = {0, 0, 0, 0}; uint16_t tp = 0, clut = 0; bool ok = false; };

// the texture's mean brightness (0..248) by the edge a-b inside the polygon: along the edge's half by a (nearA) or by b, its texels
// 0.5 to 5.5 in from the edge, no deeper than half the polygon's depth across the edge in the texture (a strip's rim and its middle
// both; the nearer to the end, the more weight); -1 - none (transparent texels only, or no edge)
static float rl_seam_tex(const Vram& vr, const RlSeamIn& q, int nv, int a, int b, bool nearA) {
    const float ua = (float)q.u[a], va = (float)q.v[a], ub = (float)q.u[b], vb = (float)q.v[b];
    const float du = ub - ua, dv = vb - va, dl = std::sqrt(du * du + dv * dv);
    if (dl < 0.5f) return -1.f;
    float cu = 0.f, cv = 0.f;
    for (int k = 0; k < nv; k++) {
        cu += (float)q.u[k] / (float)nv;
        cv += (float)q.v[k] / (float)nv;
    }
    float nu = -dv / dl, nw = du / dl;   // across the edge in the texture, inward
    if (nu * (cu - ua) + nw * (cv - va) < 0.f) {
        nu = -nu;
        nw = -nw;
    }
    float deep = 0.f;   // the polygon's depth across the edge in the texture
    for (int k = 0; k < nv; k++) deep = std::max(deep, nu * ((float)q.u[k] - ua) + nw * ((float)q.v[k] - va));
    const int nd = std::max(1, std::min(6, (int)std::floor(deep * 0.5f + 0.5f)));
    const int cx = (q.clut & 0x3F) * 16, cy = (q.clut >> 6) & 0x1FF;
    double sl = 0.0, sw = 0.0;
    for (int i = 0; i < 6; i++) {
        const float s = 0.04f + 0.08f * (float)i, w = 1.f - 2.f * s, f = nearA ? s : 1.f - s;
        for (int d = 0; d < nd; d++) {
            const float in = 0.5f + (float)d;
            float rgb[3];
            const int tu = (int)std::floor(ua + du * f + nu * in), tv = (int)std::floor(va + dv * f + nw * in);
            if (!rl_texel_rgb(vr, q.tp, cx, cy, tu, tv, rgb)) continue;
            sl += (double)w * (0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]);
            sw += (double)w;
        }
    }
    return sw > 0.0 ? (float)(sl / sw) : -1.f;
}

// J.seam from the model's polygons (Q - their textures, as J.meta): the shared edges' ends, sorted by their places; the result -
// how many
static int rl_seams(const Vram& vr, const std::vector<RlSeamIn>& Q, RelightJob& J, int room) {
    const size_t np = J.meta.size();
    J.seam.clear();
    if (!rl_seam_env() || vr.px.size() < (size_t)1024 * 512 || Q.size() < np || J.col.size() < np * 12u || J.v12.size() < np * 12u)
        return 0;
    auto key = [&](size_t i, int k) -> uint64_t {   // a corner's place (the room's whole units)
        const float* p = &J.v12[i * 12u + (size_t)k * 3u];
        return ((uint64_t)(uint16_t)(int16_t)std::lround(p[0]) << 32) | ((uint64_t)(uint16_t)(int16_t)std::lround(p[1]) << 16) |
               (uint64_t)(uint16_t)(int16_t)std::lround(p[2]);
    };
    auto lum = [&](size_t i, int k) {   // a corner's painted brightness (a black one as 2)
        const uint8_t* c = &J.col[i * 12u + (size_t)k * 3u];
        return std::max(2.f, 0.299f * (float)c[0] + 0.587f * (float)c[1] + 0.114f * (float)c[2]);
    };
    std::vector<float> N(np * 3u, 0.f), Cm(np * 3u, 0.f);   // a polygon's normal and middle
    for (size_t i = 0; i < np; i++) {
        const float* v = &J.v12[i * 12u];
        const int nv = (J.meta[i] & 4u) ? 4 : 3;
        const float a[3] = {v[3] - v[0], v[4] - v[1], v[5] - v[2]}, b[3] = {v[6] - v[0], v[7] - v[1], v[8] - v[2]};
        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int c = 0; c < 3; c++) {
            N[i * 3u + (size_t)c] = l > 1e-6f ? n[c] / l : 0.f;
            for (int k = 0; k < nv; k++) Cm[i * 3u + (size_t)c] += v[k * 3 + c] / (float)nv;
        }
    }
    struct Ek { uint64_t k0, k1; int id, a, b; };
    std::vector<Ek> K;
    const int ring4[4] = {0, 1, 3, 2}, ring3[3] = {0, 1, 2};
    for (size_t i = 0; i < np; i++) {
        if (!Q[i].ok) continue;
        const int nv = (J.meta[i] & 4u) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        for (int e = 0; e < nv; e++) {
            const int a = rg[e], b = rg[(e + 1) % nv];
            const uint64_t ka = key(i, a), kb = key(i, b);
            if (ka != kb) K.push_back(Ek{std::min(ka, kb), std::max(ka, kb), (int)i, a, b});
        }
    }
    std::sort(K.begin(), K.end(), [](const Ek& p, const Ek& q) {
        return p.k0 != q.k0 ? p.k0 < q.k0 : (p.k1 != q.k1 ? p.k1 < q.k1 : p.id < q.id);
    });
    struct Rec { uint64_t at; RlSeamEnd r; };
    std::vector<Rec> R;
    FILE* dump = nullptr;
    if (const char* dd = std::getenv("DCME_SEAM_DUMP")) {
        if (*dd) {
            char nm[700];
            snprintf(nm, sizeof nm, "%s\\seam_ST%03X.txt", dd, (unsigned)room & 0xFFFu);
            dump = fopen(nm, "wb");
        }
    }
    int nagainst = 0;
    for (size_t s = 0; s < K.size();) {
        size_t e = s + 1;
        while (e < K.size() && K[e].k0 == K[s].k0 && K[e].k1 == K[s].k1) e++;
        for (size_t x = s; x < e; x++)
            for (size_t y = x + 1; y < e; y++) {
                const Ek &A = K[x], &Bq = K[y];
                if (A.id == Bq.id) continue;
                const size_t ia = (size_t)A.id, ib = (size_t)Bq.id;
                const float *na = &N[ia * 3u], *nb = &N[ib * 3u];
                if (na[0] * nb[0] + na[1] * nb[1] + na[2] * nb[2] < 0.7071f) continue;   // meeting at up to 45 degrees
                const float *p0 = &J.v12[ia * 12u + (size_t)A.a * 3u], *p1 = &J.v12[ia * 12u + (size_t)A.b * 3u];
                const float d[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
                const float m[3] = {d[1] * na[2] - d[2] * na[1], d[2] * na[0] - d[0] * na[2], d[0] * na[1] - d[1] * na[0]};
                float sa = 0.f, sb = 0.f;   // on the edge's two sides, not one over the other
                for (int c = 0; c < 3; c++) {
                    sa += m[c] * (Cm[ia * 3u + (size_t)c] - p0[c]);
                    sb += m[c] * (Cm[ib * 3u + (size_t)c] - p0[c]);
                }
                if (!(sa * sb < 0.f)) continue;
                const bool same = key(ib, Bq.a) == key(ia, A.a);
                const int ba = same ? Bq.a : Bq.b, bb = same ? Bq.b : Bq.a;   // B's corners at A's a and b
                const int nva = (J.meta[ia] & 4u) ? 4 : 3, nvb = (J.meta[ib] & 4u) ? 4 : 3;
                for (int end = 0; end < 2; end++) {
                    const float ta = rl_seam_tex(vr, Q[ia], nva, A.a, A.b, end == 0), tb = rl_seam_tex(vr, Q[ib], nvb, ba, bb, end == 0);
                    if (ta < 0.f || tb < 0.f) continue;
                    const int ka = end ? A.b : A.a, kb = end ? bb : ba;
                    const float la = lum(ia, ka), lb = lum(ib, kb);
                    const float t = std::log(std::max(ta, 4.f) / std::max(tb, 4.f)), v = std::log(la / lb);
                    if (v * t < 0.f) nagainst++;
                    Rec r;
                    r.at = key(ia, ka);
                    r.r.na = (int)(ia * 4u) + ka;
                    r.r.nb = (int)(ib * 4u) + kb;
                    r.r.t = t;
                    r.r.v = v;
                    R.push_back(r);
                    if (dump) {
                        const float* w = &J.v12[ia * 12u + (size_t)ka * 3u];
                        fprintf(dump, "E %d %d %d %d la %.1f lb %.1f ta %.1f tb %.1f v %.4f t %.4f at %.0f %.0f %.0f\r\n", A.id + 1, ka, Bq.id + 1, kb,
                                la, lb, ta, tb, v, t, w[0], w[1], w[2]);
                    }
                }
            }
        s = e;
    }
    std::stable_sort(R.begin(), R.end(), [](const Rec& p, const Rec& q) { return p.at < q.at; });
    int at = -1;
    uint64_t last = ~0ull;
    J.seam.reserve(R.size());
    for (Rec& x : R) {
        if (x.at != last) {
            at++;
            last = x.at;
        }
        x.r.at = at;
        J.seam.push_back(x.r);
    }
    if (dump) fclose(dump);
    std::fprintf(stderr, "relight: ST%03X - the texture seams: %d edge ends measured, at %d of them the painted colour steps against the texture%c",
                 (unsigned)room & 0xFFFu, (int)J.seam.size(), nagainst, 10);
    return (int)J.seam.size();
}

// (S189) relight.h
void relight_solid(const std::vector<MTri>& tris, const Vram& vram, std::vector<uint8_t>& solid) {
    solid.assign(tris.size(), 0);
    static const bool off = [] {
        const char* e = std::getenv("DCME_BAKE_STP");
        return e && *e == '0';
    }();
    if (off || vram.px.size() < (size_t)1024 * 512) return;
    std::vector<MTri> S;   // the textured ones with the see-through command
    std::vector<size_t> at;
    for (size_t i = 0; i < tris.size(); i++)
        if ((tris[i].code & 6) == 6) {
            S.push_back(tris[i]);
            at.push_back(i);
        }
    if (S.empty()) return;
    auto look = [&](const MTri& t) {   // its texels: 2 - one the PS1 blends, 1 - drawn solid all, 0 - none drawn
        const int cx = (t.clut & 0x3F) * 16, cy = (t.clut >> 6) & 0x1FF;
        const int u[3] = {t.v[0].u, t.v[1].u, t.v[2].u}, v[3] = {t.v[0].v, t.v[1].v, t.v[2].v};
        const int u0 = std::min({u[0], u[1], u[2]}), u1 = std::max({u[0], u[1], u[2]});
        const int v0 = std::min({v[0], v[1], v[2]}), v1 = std::max({v[0], v[1], v[2]});
        const bool line = (u[1] - u[0]) * (v[2] - v[0]) == (u[2] - u[0]) * (v[1] - v[0]);   // a flat UV: its whole window
        int r = 0;
        for (int y = v0; y <= v1; y++)
            for (int x = u0; x <= u1; x++) {
                if (!line) {
                    bool pos = true, neg = true;
                    for (int k = 0; k < 3; k++) {
                        const int q = (k + 1) % 3, e = (u[q] - u[k]) * (y - v[k]) - (v[q] - v[k]) * (x - u[k]);
                        pos = pos && e >= 0;
                        neg = neg && e <= 0;
                    }
                    if (!pos && !neg) continue;
                }
                const uint16_t c = rl_texel_vram(vram, t.tpage, cx, cy, x, y);
                if ((c & 0x8000u) || (!c && t.opq)) return 2;   // an Opaque one's 0000 is drawn as 8000 (S47): blended
                if (c) r = 1;
            }
        return r;
    };
    const std::vector<int> pr = rl_partners(S, std::vector<uint8_t>());   // a quad by both its halves
    for (size_t i = 0; i < S.size(); i++) {
        if (S[i].part == 2 && pr[i] >= 0) continue;   // with its first half
        const int o = pr[i], r = std::max(look(S[i]), o >= 0 ? look(S[(size_t)o]) : 0);
        if (r != 1) continue;
        solid[at[i]] = 1;
        if (o >= 0) solid[at[(size_t)o]] = 1;
    }
}

// what the shader knows of the texture: per polygon (the game classes the whole quad's window), for every triangle
static void rl_marks(const std::vector<MTri>& tris, const std::vector<int>& partner, const Vram& vram, int room, std::vector<uint8_t>& tri_flag) {
    const size_t n = tris.size();
    const bool vr_ok = vram.px.size() >= (size_t)1024 * 512;
    const unsigned rc = (unsigned)room & 0xFFFu;
    tri_flag.assign(n, 0);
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
                if (rl_tc_val(kGlow, sizeof kGlow / sizeof kGlow[0], h, rc)) {
                    f |= RL_GLOWS;
                    if (rl_tc_roomed(kGlow, sizeof kGlow / sizeof kGlow[0], h, rc) > 0) f |= RL_GLOW_ROOM;   // (S172)
                }
                if ((rl_tc_val(kScreen, sizeof kScreen / sizeof kScreen[0], h, rc) & 7) == 7) f |= RL_SCREEN;
            }
        }
        tri_flag[i] = f;
        if (h2) tri_flag[(size_t)partner[i]] = f;
    }
}

void relight_marks(const std::vector<MTri>& tris, const Vram& vram, int room, std::vector<uint8_t>& tri_flag) {   // 25.12.2026 (S195)
    rl_marks(tris, rl_partners(tris, std::vector<uint8_t>()), vram, room, tri_flag);
}

void relight_model(const std::vector<MTri>& tris, const std::vector<uint8_t>& skip, const std::vector<uint8_t>& two,
                   const std::vector<uint8_t>& late, const Vram& vram, int room, RelightJob& J, std::vector<int>& tri_poly,
                   std::vector<uint8_t>& tri_flag, const std::vector<int>& thing) {
    const size_t n = tris.size();
    std::vector<uint8_t> solid;   // (S189)
    relight_solid(tris, vram, solid);
    tri_poly.assign(n, 0);
    J.v12.clear();
    J.meta.clear();
    J.own.clear();
    J.mat.clear();
    J.col.clear();
    J.seam.clear();
    std::vector<RlSeamIn> Q;   // (S164) each polygon's texture (rl_seams)
    auto skipped = [&](size_t i) { return i < skip.size() && skip[i] != 0; };
    const std::vector<int> partner = rl_partners(tris, skip);
    const bool vr_ok = vram.px.size() >= (size_t)1024 * 512;
    rl_marks(tris, partner, vram, room, tri_flag);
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
        const bool see = (t.code & 2) && !solid[i];   // (S189) see-through in the game too
        if (see) m |= 8u;
        if ((t.code & 4) && vr_ok) {
            int uu[4], vv[4];
            for (int q = 0; q < nv; q++) {
                uu[q] = c[q]->u;
                vv[q] = c[q]->v;
            }
            if (rl_has_alpha(vram, t.tpage, t.clut, uu, vv, nv)) m |= 16u;
        }
        if (i < two.size() && two[i]) m |= 32u;
        if (i < late.size() && late[i] == 1) m |= 64u;    // (S174) a later version of the room: out of the bake, kept in the table
        if (i < late.size() && late[i] == 2) {            // (S182) it moves, comes or goes: its own light, its shadow and bounce on itself alone
            m |= 128u;
            J.own.resize((size_t)id, 0);
            J.own[(size_t)id - 1] = i < thing.size() ? thing[i] : 0;
        }
        J.meta.push_back((uint8_t)m);
        // (S189) a solid one is of its page's material (the page's blend mode, bits 5 and 6, means nothing on it): one tone with it
        J.mat.push_back((t.code & 4) ? ((uint32_t)(solid[i] ? t.tpage & ~0x60u : t.tpage) | ((uint32_t)t.clut << 16)) : 0xFFFFFFFFu);
        {   // (S164) its texture for rl_seams: textured, neither raw nor see-through, not two-sided, not a glowing fixture or a
            // screen (transparent texels are left out where it measures)
            RlSeamIn sq;
            for (int q = 0; q < 4; q++) {
                sq.u[q] = c[q]->u;
                sq.v[q] = c[q]->v;
            }
            sq.tp = t.tpage;
            sq.clut = t.clut;
            sq.ok = (t.code & 4) && !(t.code & 1) && !see && !(m & (32u | 64u)) && !(tri_flag[i] & (RL_GLOWS | RL_SCREEN));
            Q.push_back(sq);
        }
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
    if (!J.own.empty()) J.own.resize(J.meta.size(), 0);   // (S182) none - empty
    rl_seams(vram, Q, J, room);   // (S164)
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

// 16.12.2026 (S152): the checks of the bake outside the studio (DCME_RELIGHT_DUMP=<folder>): <folder>\STxxx_job.bin - what the bake
// took (DCRJOB01: the room, the polygons' corners and marks, the lamps' records, the ambient and directional lights, the texel's
// step; (S154) a room with smoothed things - "SN12" and their corners' normals after it) and a line of <folder>\maps.txt - the
// map's texels, rays and mean light. Nothing of the studio reads them
static void relight_dump(const char* dir, const RelightJob& in, const LmMap& L, double ms) {
    const unsigned room = (unsigned)in.room & 0xFFFu;
    char nm[600];
    snprintf(nm, sizeof nm, "%s\\ST%03X_job.bin", dir, room);
    if (FILE* f = fopen(nm, "wb")) {
        const int tot = (int)in.meta.size(), nl = (int)in.lamps.size();
        fwrite("DCRJOB01", 1, 8, f);
        fwrite(&in.room, 4, 1, f);
        fwrite(&tot, 4, 1, f);
        fwrite(in.v12.data(), 4, (size_t)tot * 12u, f);
        fwrite(in.meta.data(), 1, (size_t)tot, f);
        fwrite(&nl, 4, 1, f);
        for (const auto& o : in.lamps) fwrite(o.data(), 4, 32, f);
        fwrite(in.amb, 4, 3, f);
        fwrite(&in.ndir, 4, 1, f);
        fwrite(in.dir, 4, 12, f);
        fwrite(&L.tau, 4, 1, f);
        if (L.sn.size() >= (size_t)tot * 12u) {   // (S154) "SN12" and 12 floats a polygon (a reader of DCRJOB01 stops before it)
            fwrite("SN12", 1, 4, f);
            fwrite(L.sn.data(), 4, (size_t)tot * 12u, f);
        }
        fclose(f);
    }
    double sum = 0.0;
    long long n = 0;
    for (size_t o = 0; o + 3 < L.E.size(); o += 4)
        if (L.E[o + 3] == 0x3C00u) {
            sum += 0.299 * relight_half(L.E[o]) + 0.587 * relight_half(L.E[o + 1]) + 0.114 * relight_half(L.E[o + 2]);
            n++;
        }
    int ncap = 0;   // (S168) the capsules lit as lines of light
    for (int b = 0; b < L.nb; b++) ncap += rl_cap_line(L.fx[b]);
    snprintf(nm, sizeof nm, "%s\\maps.txt", dir);
    if (FILE* f = fopen(nm, "ab")) {
        fprintf(f, "ST%03X src %d lamps %d polygons %d texels %lld rays %lld mean %.5f ms %.0f bounce %.0f fine %d tex1 %lld tau %.1f surf %d %d seam %d notone %d low %d cap %d dirsh %d\r\n",
                room, in.src, L.nb, L.tot, n, L.nray, n ? sum / (double)n : 0.0, ms, L.msBounce, L.nfine, L.ntex1, L.tau, L.nsurf, L.nsurfPoly,
                L.nseam, L.nnotone, L.nntlow, ncap, rl_dir_shadow_env() ? L.ndir : 0);   // (S164) the texture seams' factor; (S167) taken out of an emissive area, toned down; (S169) the directional lights shadowed
        fclose(f);
    }
}

// 16.12.2026 (S160, the player: "the shadows are baked in too low a resolution ... literally a pixel staircase ... no staircases
// anywhere, all soft and smooth"): how sharp the light runs over a polygon's texels in a map - the largest step between neighbour
// texels against the brighter of the two (from 0.02 up); -1 - not in the map
static float rl_edge_of(const LmMap& L, int id) {
    const size_t at = ((size_t)(id / 256) * LM_TW + (size_t)(id % 256) * 4u) * 4u;
    if (id < 1 || at + 16u > L.T.size()) return -1.f;
    const float* t = &L.T[at];
    if (t[7] == 0.f) return -1.f;
    const int cols = (int)t[3] + 1, rows = (int)fabsf(t[15]) + 1, x0 = (int)(t[7] - 0.5f), y0 = (int)(t[11] - 0.5f);
    if (x0 < 0 || y0 < 0 || x0 + cols > L.W || y0 + rows > L.H) return -1.f;
    std::vector<float> lum((size_t)cols * (size_t)rows);
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            const size_t o = ((size_t)(y0 + y) * (size_t)L.W + (size_t)(x0 + x)) * 4u;
            lum[(size_t)y * (size_t)cols + (size_t)x] = 0.299f * relight_half(L.E[o]) + 0.587f * relight_half(L.E[o + 1]) +
                                                         0.114f * relight_half(L.E[o + 2]);
        }
    float best = 0.f;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            const float a = lum[(size_t)y * (size_t)cols + (size_t)x];
            if (x + 1 < cols) {
                const float b = lum[(size_t)y * (size_t)cols + (size_t)x + 1];
                best = std::max(best, fabsf(a - b) / std::max(std::max(a, b), 0.02f));
            }
            if (y + 1 < rows) {
                const float b = lum[(size_t)(y + 1) * (size_t)cols + (size_t)x];
                best = std::max(best, fabsf(a - b) / std::max(std::max(a, b), 0.02f));
            }
        }
    return best;
}

static float rl_env_num(const char* name, float def) {   // (S160) the checks' numbers (DCME_RELIGHT_FINE ...); none - def
    const char* s = std::getenv(name);
    if (!s || !*s) return def;
    char* e = nullptr;
    const double v = strtod(s, &e);
    return e != s ? (float)v : def;
}

bool relight_two_tone(const RelightJob& in) {   // (S201)
    const size_t n = in.meta.size();
    if (!in.tint || !rl_tone_surf_env() || !rl_tone_two_env() || in.v12.size() < n * 12 || in.col.size() < n * 12 || in.mat.size() < n) return false;
    const int ring4[4] = {0, 1, 3, 2}, ring3[3] = {0, 1, 2};
    struct Side { float n[3]; int cls; unsigned mat, code; int own; };
    std::vector<RlEdge> G;
    std::vector<Side> S;
    for (size_t k = 0; k < n; k++) {
        const unsigned m = in.meta[k];
        if (!(m & 1u) || !(m & 32u) || (m & (2u | 8u | 64u)) || in.mat[k] == 0xFFFFFFFFu) continue;
        const float* v = &in.v12[k * 12];
        const uint8_t* c = &in.col[k * 12];
        const int nv = (m & 4u) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        double pc[3] = {0, 0, 0}, fe[3];
        int mx = 0;
        for (int j = 0; j < nv; j++)
            for (int q = 0; q < 3; q++) { pc[q] += (double)c[j * 3 + q] / 128.0 / (double)nv; mx = std::max(mx, (int)c[j * 3 + q]); }
        if (mx < 13) continue;
        Side s;
        const float a[3] = {v[3] - v[0], v[4] - v[1], v[5] - v[2]}, b[3] = {v[6] - v[0], v[7] - v[1], v[8] - v[2]};
        s.n[0] = a[1] * b[2] - a[2] * b[1]; s.n[1] = a[2] * b[0] - a[0] * b[2]; s.n[2] = a[0] * b[1] - a[1] * b[0];
        const float l = sqrtf(s.n[0] * s.n[0] + s.n[1] * s.n[1] + s.n[2] * s.n[2]);
        if (!(l > 1e-3f)) continue;
        for (float& q : s.n) q /= l;
        s.cls = fabsf(s.n[1]) > 0.7f ? 3 : 2;
        s.mat = in.mat[k];
        rl_tint_feat(pc, fe);
        s.code = rl_tint_code(fe);
        s.own = in.own.size() == n ? in.own[k] : 0;
        for (int e = 0; e < nv; e++) {
            RlEdge g;
            float d2 = 0.f;
            for (int q = 0; q < 3; q++) {
                g.a[q] = v[rg[e] * 3 + q]; g.b[q] = v[rg[(e + 1) % nv] * 3 + q];
                g.ca[q] = (float)c[rg[e] * 3 + q]; g.cb[q] = (float)c[rg[(e + 1) % nv] * 3 + q];
                d2 += (g.b[q] - g.a[q]) * (g.b[q] - g.a[q]);
            }
            if (d2 < 64.f) continue;
            g.pi = (int)S.size();
            G.push_back(g);
        }
        S.push_back(s);
    }
    const float cth = cosf(std::max(std::max(rl_flat_env(), in.smooth), 1.f) * 0.017453293f) - 1e-4f;
    for (size_t i = 0; i < G.size(); i++)
        for (size_t j = i + 1; j < G.size(); j++) {
            const RlEdge &g = G[i], &h = G[j];
            if (g.pi == h.pi) continue;
            const Side &p = S[(size_t)g.pi], &o = S[(size_t)h.pi];
            if (p.own != o.own || (p.mat == o.mat && p.cls == o.cls && p.code == o.code)) continue;   // one tone already
            bool apart = false;
            for (int q = 0; q < 3 && !apart; q++)
                apart = std::max(g.a[q], g.b[q]) + 3.f < std::min(h.a[q], h.b[q]) || std::max(h.a[q], h.b[q]) + 3.f < std::min(g.a[q], g.b[q]);
            if (apart || fabsf(p.n[0] * o.n[0] + p.n[1] * o.n[1] + p.n[2] * o.n[2]) < cth) continue;
            float s0 = 0.f, s1 = 0.f;
            if (rl_edge_runs(g, h, s0, s1)) return true;
        }
    return false;
}

bool relight_bake(const RelightJob& in, RelightMap& out, const std::atomic<int>* cancel) {
    static const std::atomic<int> none{0};
    const int tot = (int)in.meta.size();
    out = RelightMap();
    if (tot <= 0 || in.v12.size() < (size_t)tot * 12u) return false;
    const float tau0 = rl_env_num("DCME_RELIGHT_TEXEL", in.tau);
    const float fine = std::clamp(rl_env_num("DCME_RELIGHT_FINE", in.fine), 1.f, 8.f);
    const float edge = std::clamp(rl_env_num("DCME_RELIGHT_FINE_EDGE", 0.2f), 0.01f, 10.f);
    const long long texmax = std::clamp((long long)rl_env_num("DCME_RELIGHT_TEXMAX", (float)in.texmax), 100000LL, 7000000LL);
    auto setup = [&](LmMap& L) {   // as rl_job_new
    L.cancel = cancel ? cancel : &none;
    L.relight = 1;
    L.room = in.room;
    L.tot = tot;
    L.lstr = 1.f;
    L.tau = std::clamp(tau0, 16.f, 512.f);
    L.texmax = texmax;   // (S160)
    L.sg = 1.f;
    L.v12 = in.v12;
    L.meta.assign(in.meta.begin(), in.meta.end());
    if (in.own.size() == (size_t)tot) L.own = in.own;   // (S182)
    else L.own.clear();
    if (in.sn.size() >= (size_t)tot * 12u) L.sn.assign(in.sn.begin(), in.sn.begin() + (ptrdiff_t)tot * 12);   // (S154)
    L.seam = in.seam;   // (S164) the texture seams' edge ends
    L.src = in.src;
    L.bounce = std::clamp(in.bounce, 0.f, 0.95f);
    L.nbounce = L.bounce > 0.f ? std::max(0, in.bounces) : 0;
    if (!L.nbounce) L.bounce = 0.f;
    L.gin = L.nbounce > 0 ? std::clamp(in.gin, 0.f, 200.f) : 0.f;   // (S37l) the junctions of walls and floors
    L.shadow = std::clamp(in.shadow, 0.f, 10.f);   // 12.11.2026 (S38h): the room's look (rl_job_new)
    L.painted = std::clamp(in.painted, 0.f, 1.f);
    L.smooth = std::clamp(in.smooth, 0.f, 90.f);
    L.falloff = std::clamp(in.falloff, 0.f, 1.f);   // (S161) the room look's Falloff
    L.samp = std::max(0, in.samp);   // (S162) the view's live light: 16 rays a lamp at most (0 - DCME_RELIGHT_SAMP, 64)
    if (in.notone.size() == (size_t)tot) L.notone.assign(in.notone.begin(), in.notone.end());   // (S167)
    else L.notone.clear();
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
    for (int d = 0; d < L.ndir; d++)   // (S170)
        for (int q = 0; q < 4; q++) L.dirp[d][q] = in.dirp[d][q];
    for (int d = 0; d < L.ndir; d++)   // (S173)
        for (int q = 0; q < 8; q++) L.dirz[d][q] = in.dirz[d][q];
    int nb = 0;
    for (size_t i = 0; i < in.lamps.size() && nb < LM_FIXMAX; i++) rl_fix_from(L.fx[nb++], in.lamps[i].data());
    L.nb = nb;
    };
    const std::string bd = in.bake_dir + "\\display";   // rl_tint_path: <RoomBake\display>\..\tint
    t_bake_dir = bd.c_str();
    LARGE_INTEGER qf, q0, q1;
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&q0);
    std::unique_ptr<LmMap> J(new LmMap());
    setup(*J);
    // (S160) the polygons whose shadows' edges run sharp over their texels - their texel tau / fine, the sharpest first, while the
    // map keeps within 0.9 of its limit. Where: a first map of the direct light alone (no bounce, no materials' tone - their texels'
    // pattern is not an edge), then the map baked with them (as before if it does not fit, or none is sharp)
    std::vector<float> dens;
    int nf = 0;
    long long ntex1 = 0;
    if (fine > 1.f) {
        J->samp = 16;   // (S161) the first map only finds the edges: its rays fewer
        J->tint = 0;
        J->bounce = 0.f;
        J->nbounce = 0;
        J->brays = 0;
        J->gin = 0.f;
        if (lm_bake(*J) && !J->cancel->load()) {
            struct Sharp {
                float e;
                int id;
                long long more;
            };
            std::vector<Sharp> sh;
            for (int id = 1; id <= tot; id++) {
                const float e = rl_edge_of(*J, id);
                if (e < edge) continue;
                const float* t = &J->T[((size_t)(id / 256) * LM_TW + (size_t)(id % 256) * 4u) * 4u];
                const long long c = (long long)t[3] + 1, r = (long long)fabsf(t[15]) + 1;
                const long long cf = std::min<long long>(LM_PATCH_MAX, (long long)ceilf((float)(c - 1) * fine) + 1);
                const long long rf = std::min<long long>(LM_PATCH_MAX, (long long)ceilf((float)(r - 1) * fine) + 1);
                if (cf * rf > c * r) sh.push_back({e, id, cf * rf - c * r});
            }
            std::sort(sh.begin(), sh.end(), [](const Sharp& a, const Sharp& b) { return a.e != b.e ? a.e > b.e : a.id < b.id; });
            const long long cap = (long long)((double)texmax * 0.9);
            long long total = J->ntex;
            for (const Sharp& s : sh) {
                if (total + s.more > cap) continue;
                if (dens.empty()) dens.assign((size_t)tot, 1.f);
                dens[(size_t)s.id - 1] = fine;
                total += s.more;
                nf++;
            }
            ntex1 = J->ntex;
        }
        const float tau1 = J->tau;
        J.reset(new LmMap());
        setup(*J);
        if (nf) {
            J->tau = tau1;   // the first map's step (a big room's coarser one)
            J->dens = dens;
        }
    }
    int ok = J->cancel->load() ? 0 : lm_bake(*J);
    if (!ok && nf && !J->cancel->load()) {   // the finer map does not fit: the map as before
        J.reset(new LmMap());
        setup(*J);
        nf = 0;
        ok = lm_bake(*J);
    }
    J->nfine = nf;
    J->ntex1 = ntex1;
    QueryPerformanceCounter(&q1);
    t_bake_dir = nullptr;
    LmMap& L = *J;
    if (!ok || L.cancel->load()) return false;
    // 16.12.2026 (S152): DCME_RELIGHT_DUMP=<folder> - the job and a line of the map's sums there (the checks of the bake)
    if (const char* dd = std::getenv("DCME_RELIGHT_DUMP"))
        relight_dump(dd, in, L, (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart);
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
    out.nsurf = L.nsurf;     // (S163)
    out.nsurfPoly = L.nsurfPoly;
    out.nfine = L.nfine;     // (S160)
    out.ntex1 = L.ntex1;
    out.nnotone = L.nnotone;   // (S167)
    out.nntlow = L.nntlow;
    out.E.swap(L.E);
    out.T.swap(L.T);
    relight_live_row(in, out.E, out.live);   // (S182)
    return true;
}

// 22.12.2026 (S182): the room's lamps for what is lit live (relight.h) - the game's rl_map_mean, rl_chr_tone and rl_chr_row
void relight_live_row(const RelightJob& in, const std::vector<uint16_t>& E, std::vector<float>& row) {
    row.assign((size_t)LM_TW * 4u, 0.f);
    static const std::vector<float> h2f = [] {
        std::vector<float> v(65536);
        for (int i = 0; i < 65536; i++) v[(size_t)i] = relight_half((uint16_t)i);
        return v;
    }();
    double sm[3] = {0.0, 0.0, 0.0};
    long long n = 0;
    for (size_t i = 0; i + 3 < E.size(); i += 4) {   // the texels with light (rl_map_mean)
        if (!(E[i] | E[i + 1] | E[i + 2])) continue;
        const float r = h2f[E[i]], g = h2f[E[i + 1]], b = h2f[E[i + 2]];
        if (!(r > 0.f || g > 0.f || b > 0.f) || !(r < 64.f && g < 64.f && b < 64.f)) continue;
        sm[0] += r;
        sm[1] += g;
        sm[2] += b;
        n++;
    }
    float K[3] = {1.f, 1.f, 1.f};
    if (in.tint) {   // the room's tone (rl_chr_tone)
        const std::string bd = in.bake_dir + "\\display";
        const char* const was = t_bake_dir;
        t_bake_dir = bd.c_str();
        std::vector<RlTint> v;
        const int ver = rl_tint_load(in.room, v, nullptr, nullptr);
        t_bake_dir = was;
        double sp[3] = {0.0, 0.0, 0.0}, se[3] = {0.0, 0.0, 0.0};
        for (const RlTint& t : v)
            for (int c = 0; c < 3; c++) {
                if (ver == 2) {
                    sp[c] += t.sp[c];
                    se[c] += t.se[c];
                } else {
                    sp[c] += (double)t.k[c] * t.sa;
                    se[c] += t.sa;
                }
            }
        bool ok = ver != 0;
        double k3[3] = {1.0, 1.0, 1.0};
        for (int c = 0; c < 3; c++) {
            k3[c] = se[c] > 1e-9 ? sp[c] / se[c] : 0.0;
            ok = ok && k3[c] > 0.0 && k3[c] < 64.0;
        }
        if (ok)
            for (int c = 0; c < 3; c++) K[c] = (float)k3[c];
    }
    float* const R = row.data();
    const int nb = (int)std::min(in.lamps.size(), (size_t)LM_FIXMAX), nd = std::clamp(in.ndir, 0, 2);
    for (int c = 0; c < 3; c++) {
        R[c] = in.amb[c] * K[c];
        R[4 + c] = n > 0 ? (float)(sm[c] / (double)n) * 0.5f : 0.f;   // DC_ROOM_RELIGHT_CHARS_IND 0.5
    }
    R[3] = (float)nb;
    R[7] = (float)nd;
    for (int d = 0; d < nd; d++) {
        float* t = R + (size_t)(2 + d * 2) * 4;
        for (int q = 0; q < 3; q++) {
            t[q] = in.dir[d][q] * K[q];
            t[4 + q] = in.dir[d][3 + q];
        }
        float* a = R + (size_t)(712 + d * 3) * 4;   // its place and area (S170, S173)
        a[0] = in.dirp[d][3] > 0.5f ? 1.f : 0.f;
        for (int q = 0; q < 3; q++) a[1 + q] = in.dirp[d][q];
        a[4] = in.dirz[d][0];
        for (int q = 0; q < 6; q++) a[5 + q] = in.dirz[d][1 + q];
    }
    for (int b = 0; b < nb; b++) {
        LmFix F;
        rl_fix_from(F, in.lamps[(size_t)b].data());
        float* t = R + (size_t)(8 + b * 8) * 4;
        for (int q = 0; q < 3; q++) {
            t[q] = F.c[q];
            t[4 + q] = F.N[q] * K[q];
            t[8 + q] = F.sd[q];
            t[12 + q] = F.su[q];
            t[16 + q] = F.sv[q];
        }
        t[3] = F.R;
        t[7] = (float)F.kind;
        t[11] = F.ang[0];
        t[15] = F.ang[1];
        t[19] = F.soft;
        t[20] = F.area[0];
        t[21] = F.area[1];
        t[22] = F.rect ? 1.f : 0.f;
        if (F.hl > 0.5f) {   // a capsule: a line of light
            for (int q = 0; q < 3; q++) t[24 + q] = F.ax[q];
            t[27] = F.hl;
        }
    }
    float* tl = R + (size_t)718 * 4;   // the shadows' strength, the knee of the roll-off to white (0.8 of 255), set
    tl[0] = std::clamp(in.shadow, 0.f, 10.f);
    tl[1] = 0.8f * 255.f;
    tl[3] = 1.f;
}

// ---------------------------------------------------------------- the light map ready for the game (S159, relight.h)
namespace {
bool sha_bytes(const std::string& hex, uint8_t* out) {   // 40 hex characters -> 20 bytes; else zeros, false
    memset(out, 0, 20);
    if (hex.size() != 40) return false;
    for (int i = 0; i < 20; i++) {
        unsigned v = 0;
        for (int q = 0; q < 2; q++) {
            const char c = hex[(size_t)(2 * i + q)];
            v = v * 16u + (unsigned)(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0);
        }
        out[i] = (uint8_t)v;
    }
    return true;
}
std::string sha_hex(const uint8_t* b) {   // 20 bytes -> 40 hex characters; all zeros - ""
    bool any = false;
    for (int i = 0; i < 20; i++) any = any || b[i];
    if (!any) return std::string();
    static const char* const k = "0123456789abcdef";
    std::string s(40, '0');
    for (int i = 0; i < 20; i++) {
        s[(size_t)(2 * i)] = k[b[i] >> 4];
        s[(size_t)(2 * i + 1)] = k[b[i] & 15];
    }
    return s;
}
}  // namespace

bool lightmap_write(const fs::path& p, const RelightJob& J, const std::vector<LightMapPoly>& id, int W, int H, int TH, float tau,
                    const std::vector<uint16_t>& E, const std::vector<float>& T, const LightMapKey& k, std::string& err) {
    const uint32_t tot = (uint32_t)J.meta.size();
    if (!tot || tot > 65534u) {
        err = strfmt("%u polygons (the game takes 1..65534)", tot);
        return false;
    }
    if (id.size() != tot || J.v12.size() != (size_t)tot * 12u || W <= 0 || H <= 0 || TH != (int)((tot + 1u + 255u) / 256u) ||
        E.size() != (size_t)W * (size_t)H * 4u || T.size() != (size_t)1024 * (size_t)TH * 4u) {
        err = "the map is not whole";
        return false;
    }
    Bytes out;
    out.reserve(96 + (size_t)tot * 56u + T.size() * 4u + (size_t)W * (size_t)H * 6u);
    auto put = [&out](const void* q, size_t n) {
        const uint8_t* b = (const uint8_t*)q;
        out.insert(out.end(), b, b + n);
    };
    put("DCSTLM01", 8);
    const uint32_t h[6] = {1u, (uint32_t)J.room, tot, (uint32_t)W, (uint32_t)H, (uint32_t)TH};
    put(h, sizeof h);
    put(&tau, 4);
    uint8_t sh[20];
    sha_bytes(k.lights_sha1, sh);
    put(sh, 20);
    sha_bytes(k.base_sha1, sh);
    put(sh, 20);
    const uint32_t h2[5] = {k.sig, (uint32_t)k.npatch, 0u, 0u, 0u};
    put(h2, sizeof h2);
    for (uint32_t i = 0; i < tot; i++) {
        put(&J.v12[(size_t)i * 12u], 48);
        put(&id[i].rec, 4);
        // (S182) what comes or goes (128, the studio's own mark) - hidden to the game's rays (64) too, its patch stays in the table
        const uint8_t m[4] = {(uint8_t)((J.meta[i] & 128u) ? (J.meta[i] & 127u) | 64u : J.meta[i]), id[i].half, id[i].live, 0};
        put(m, 4);
    }
    put(T.data(), T.size() * 4u);
    std::vector<uint16_t> e3((size_t)W * (size_t)H * 3u);
    for (size_t i = 0, n = (size_t)W * (size_t)H; i < n; i++)
        for (int q = 0; q < 3; q++) e3[i * 3u + (size_t)q] = E[i * 4u + (size_t)q];
    put(e3.data(), e3.size() * 2u);
    if (!write_file(p, out.data(), out.size(), WF_WHOLE)) {   // whole or none: the game never reads half
        err = "cannot write " + path_u8(p);
        return false;
    }
    return true;
}

bool lightmap_key(const fs::path& p, LightMapKey& k) {
    std::ifstream f(p, std::ios::binary);
    uint8_t head[96];
    if (!f.read((char*)head, sizeof head) || memcmp(head, "DCSTLM01", 8) != 0) return false;
    uint32_t v = 0;
    memcpy(&v, head + 8, 4);
    if (v != 1) return false;
    k.lights_sha1 = sha_hex(head + 36);
    k.base_sha1 = sha_hex(head + 56);
    memcpy(&k.sig, head + 76, 4);
    memcpy(&v, head + 80, 4);
    k.npatch = (int)v;
    return true;
}

bool lightmap_rekey(const fs::path& p, const LightMapKey& k) {
    LightMapKey was;
    if (!lightmap_key(p, was)) return false;
    uint8_t h[44];   // from byte 36: the lights' SHA-1, the base's, the signature
    sha_bytes(k.lights_sha1, h);
    sha_bytes(k.base_sha1, h + 20);
    memcpy(h + 40, &k.sig, 4);
    std::fstream f(p, std::ios::in | std::ios::out | std::ios::binary);
    if (!f || !f.seekp(36)) return false;
    f.write((const char*)h, sizeof h);
    f.close();
    return !f.fail();
}

// 16.12.2026 (S161): the bake's own mark in the maps' signature (its points: another number - the maps written again)
std::string relight_bake_tag() {   // (S163) and the tone by surfaces (DCME_TONE_SURF=0: as S161)
    const std::string s = rl_tone_surf_env() ? strfmt("|S163 samp %d tone %d", rl_samp_env(), rl_tone_surf_mat_env()) : strfmt("|S161 samp %d", rl_samp_env());
    return rl_seam_env() ? s + "|S164 seam 1" : s;   // (S164) and the texture seams kept (DCME_SEAM=0: as S163)
}

// 16.12.2026 (S161): a map file's light back into the view (the room shown again: the map beside its saved lights read, not baked);
// tot - the polygons the view's bake has (the file must have as many)
bool lightmap_read(const fs::path& p, int tot, int& W, int& H, int& TH, float& tau, std::vector<uint16_t>& E, std::vector<float>& T,
                   std::string& err, std::vector<float>* v12, std::vector<uint32_t>* rec) {
    Bytes b;
    if (!read_file(p, b) || b.size() < 96 || memcmp(b.data(), "DCSTLM01", 8) != 0) {
        err = "not a light map";
        return false;
    }
    uint32_t h[6];
    memcpy(h, b.data() + 8, sizeof h);
    memcpy(&tau, b.data() + 32, 4);
    if (tot <= 0) tot = (int)std::min(h[2], 65535u);   // (S195) as many as the file has
    if (h[0] != 1u || tot <= 0 || h[2] != (uint32_t)tot || h[3] == 0u || h[4] == 0u || h[3] > 4096u || h[4] > 4096u ||
        h[5] != (h[2] + 1u + 255u) / 256u) {
        err = "another map";
        return false;
    }
    W = (int)h[3];
    H = (int)h[4];
    TH = (int)h[5];
    const size_t nt = (size_t)1024 * (size_t)TH * 4u, ne = (size_t)W * (size_t)H, at = 96u + (size_t)tot * 56u;
    if (b.size() != at + nt * 4u + ne * 6u) {
        err = "the map is not whole";
        return false;
    }
    T.resize(nt);
    memcpy(T.data(), b.data() + at, nt * 4u);
    E.assign(ne * 4u, 0x3C00u);
    const uint8_t* e = b.data() + at + nt * 4u;
    for (size_t i = 0; i < ne; i++) memcpy(&E[i * 4u], e + i * 6u, 6);
    if (v12 && rec) {   // (S195) each polygon's corners and its record of the room
        v12->resize((size_t)tot * 12u);
        rec->resize((size_t)tot);
        for (size_t i = 0; i < (size_t)tot; i++) {
            memcpy(&(*v12)[i * 12u], b.data() + 96u + i * 56u, 48);
            memcpy(&(*rec)[i], b.data() + 96u + i * 56u + 48u, 4);
        }
    }
    return true;
}

}  // namespace dc
