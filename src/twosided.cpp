// twosided.cpp - which polygons the game draws from both sides (twosided.h)
#include "twosided.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>

namespace dc {

namespace {

struct TsKV {
    uint64_t h;
    uint16_t room;
};
const TsKV kList[] = {
#include "twosided_list.inc"
};
const size_t kListN = sizeof kList / sizeof kList[0];

// a texel of the window as gpu.c reads the video memory (4 / 8 / 15 bits, the palette's place from the CLUT word)
uint16_t texel(const Vram& vr, uint16_t tpage, int cx, int cy, int uu, int vv) {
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

// TS_ALPHA, TS_HAZARD, TS_LIST of a window (gpu.c's samples: every du-th texel across, dv-th down, the edges in)
uint8_t window_rule(const Vram& vr, uint16_t tpage, uint16_t clut, int u0, int v0, int u1, int v1, unsigned rc) {
    const int cx = (clut & 0x3F) * 16, cy = (clut >> 6) & 0x1FF;
    const int du = ((u1 - u0) >> 5) + 1, dv = ((v1 - v0) >> 5) + 1;
    const int ww = u1 - u0, hh = v1 - v0;
    uint64_t h = 0xCBF29CE484222325ull;
    auto fnv = [&h](int b) { h = (h ^ (uint64_t)(uint8_t)b) * 1099511628211ull; };
    fnv(ww);
    fnv(ww >> 8);
    fnv(hh);
    fnv(hh >> 8);
    uint8_t why = 0;
    int tot = 0, yel = 0, drk = 0;
    for (int vv = v0; vv <= v1; vv += dv)
        for (int uu = u0; uu <= u1; uu += du) {
            const uint16_t t = texel(vr, tpage, cx, cy, uu, vv);
            if (!t) why |= TS_ALPHA;
            const int r = (t & 31) * 255 / 31, g = ((t >> 5) & 31) * 255 / 31, b = ((t >> 10) & 31) * 255 / 31;
            tot++;
            if (r >= 120 && g >= 80 && b * 10 <= r * 6) yel++;   // a bright yellow stripe
            else if (r <= 80 && g <= 80 && b <= 80) drk++;       // a dark one
            fnv(t);
            fnv(t >> 8);
        }
    if (tot >= 16 && yel * 100 >= tot * 30 && drk * 100 >= tot * 20) why |= TS_HAZARD;
    const TsKV* e = kList + kListN;
    const TsKV* it = std::lower_bound(kList, e, h, [](const TsKV& a, uint64_t x) { return a.h < x; });
    for (; it != e && it->h == h; ++it)
        if (!rc || !it->room || it->room == rc) {
            why |= TS_LIST;
            break;
        }
    return why;
}

int64_t corner_key(const MVert& a) { return ((int64_t)(uint16_t)a.x << 32) | ((int64_t)(uint16_t)a.y << 16) | (int64_t)(uint16_t)a.z; }

}  // namespace

int two_sided_list_size() { return (int)kListN; }

int two_sided_room_code(const std::string& stem) {
    if (stem.size() < 5 || stem[0] != 'S' || stem[1] != 'T') return 0;
    int c = 0;
    for (int i = 2; i < 5; i++) {
        const char ch = stem[(size_t)i];
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
        if (d < 0) return 0;
        c = c * 16 + d;
    }
    return c;
}

std::vector<uint8_t> two_sided_rule(const std::vector<MTri>& tris, const Vram& vr, int room_code, TsCache* cache) {
    const size_t n = tris.size();
    std::vector<uint8_t> out(n, 0);
    if (vr.px.size() < 1024 * 512) return out;
    TsCache local;
    TsCache& tc = cache ? *cache : local;
    {   // the video memory's signature (a quarter of a millisecond): another picture - the windows read again
        uint64_t sig = 0xCBF29CE484222325ull;
        const uint16_t* p = vr.px.data();
        for (size_t i = 0; i + 4 <= (size_t)1024 * 512; i += 4) {
            uint64_t w;
            memcpy(&w, p + i, sizeof w);
            sig = (sig ^ w) * 1099511628211ull;
        }
        if (sig != tc.sig || room_code != tc.room) {
            tc.wins.clear();
            tc.sig = sig;
            tc.room = room_code;
        }
    }
    // the polygons: a quad's halves (0 1 2) and (1 3 2) share its record, page, palette and its corners 1 and 2
    struct Poly {
        int u0 = 255, v0 = 255, u1 = 0, v1 = 0;
        uint16_t tpage = 0, clut = 0, group = 0;
        std::vector<int64_t> c;   // its corners
        float nrm[3] = {0, 0, 0};
        uint8_t why = 0;
        // the corners in the record's order (a quad: 0 1 2 of its first half, 3 - the second's middle one): a blank one
        int nv = 3, got = 0;
        uint8_t cu[4] = {0, 0, 0, 0}, cv[4] = {0, 0, 0, 0};
        uint32_t crgb[4] = {0, 0, 0, 0};
    };
    // uvn_is_blank: the full 64 x 64 tile, the colours ffffff / 808080 - a polygon never given a material; no pair of it
    auto blank = [](const Poly& p) {
        static const uint8_t bu[4] = {0, 63, 0, 63}, bv[4] = {0, 0, 63, 63};
        if (p.got != (1 << p.nv) - 1) return false;
        for (int k = 0; k < p.nv; k++)
            if (p.cu[k] != bu[k] || p.cv[k] != bv[k] || (p.crgb[k] & 0xFFFFFFu) != (k ? 0x808080u : 0xFFFFFFu)) return false;
        return true;
    };
    std::vector<Poly> P;
    std::vector<int> of(n, -1);
    std::map<std::array<int64_t, 4>, int> quads;
    for (size_t i = 0; i < n; i++) {
        const MTri& t = tris[i];
        int pi = -1;
        if (t.part == 1 || t.part == 2) {
            const std::array<int64_t, 4> k = {(int64_t)t.rec, ((int64_t)t.tpage << 16) | t.clut, corner_key(t.part == 1 ? t.v[1] : t.v[0]), corner_key(t.v[2])};
            auto it = quads.find(k);
            if (it != quads.end()) pi = it->second;
            else {
                pi = (int)P.size();
                quads[k] = pi;
            }
        } else pi = (int)P.size();
        if (pi == (int)P.size()) {
            P.emplace_back();
            Poly& p = P.back();
            p.tpage = t.tpage;
            p.clut = t.clut;
            p.group = t.group;
            const float e1[3] = {(float)(t.v[1].x - t.v[0].x), (float)(t.v[1].y - t.v[0].y), (float)(t.v[1].z - t.v[0].z)};
            const float e2[3] = {(float)(t.v[2].x - t.v[0].x), (float)(t.v[2].y - t.v[0].y), (float)(t.v[2].z - t.v[0].z)};
            p.nrm[0] = e1[1] * e2[2] - e1[2] * e2[1];
            p.nrm[1] = e1[2] * e2[0] - e1[0] * e2[2];
            p.nrm[2] = e1[0] * e2[1] - e1[1] * e2[0];
        }
        Poly& p = P[(size_t)pi];
        {
            static const int ord[3][3] = {{0, 1, 2}, {0, 1, 2}, {1, 3, 2}};   // a triangle, a quad's halves
            const int part = t.part == 1 || t.part == 2 ? t.part : 0;
            if (part) p.nv = 4;
            for (int k = 0; k < 3; k++) {
                const int c = ord[part][k];
                p.cu[c] = t.v[k].u;
                p.cv[c] = t.v[k].v;
                p.crgb[c] = t.rgb[k];
                p.got |= 1 << c;
            }
        }
        for (int k = 0; k < 3; k++) {
            p.u0 = std::min<int>(p.u0, t.v[k].u);
            p.u1 = std::max<int>(p.u1, t.v[k].u);
            p.v0 = std::min<int>(p.v0, t.v[k].v);
            p.v1 = std::max<int>(p.v1, t.v[k].v);
            const int64_t ck = corner_key(t.v[k]);
            if (std::find(p.c.begin(), p.c.end(), ck) == p.c.end()) p.c.push_back(ck);
        }
        of[i] = pi;
    }
    // each window once
    std::map<std::array<int, 6>, uint8_t>& wins = tc.wins;
    for (Poly& p : P) {
        if (p.u1 < p.u0 || p.v1 < p.v0) continue;
        const std::array<int, 6> k = {p.tpage, p.clut, p.u0, p.v0, p.u1, p.v1};
        auto it = wins.find(k);
        if (it == wins.end()) it = wins.emplace(k, window_rule(vr, p.tpage, p.clut, p.u0, p.v0, p.u1, p.v1, (unsigned)room_code)).first;
        p.why = it->second;
    }
    // pairs back to back: the same corners, page and palette, other groups, one's UV inside the other's, facing away
    std::map<std::vector<int64_t>, std::vector<int>> same;
    for (size_t i = 0; i < P.size(); i++) {
        std::vector<int64_t> k = P[i].c;
        std::sort(k.begin(), k.end());
        k.push_back(((int64_t)P[i].tpage << 16) | P[i].clut);
        same[k].push_back((int)i);
    }
    auto inside = [](const Poly& a, const Poly& b) { return a.u0 >= b.u0 && a.v0 >= b.v0 && a.u1 <= b.u1 && a.v1 <= b.v1; };
    for (auto& kv : same) {
        const std::vector<int>& g = kv.second;
        for (size_t a = 0; a < g.size(); a++)
            for (size_t b = a + 1; b < g.size(); b++) {
                Poly& x = P[(size_t)g[a]];
                Poly& y = P[(size_t)g[b]];
                if (x.group == y.group || !(inside(x, y) || inside(y, x)) || blank(x) || blank(y)) continue;
                if (x.nrm[0] * y.nrm[0] + x.nrm[1] * y.nrm[1] + x.nrm[2] * y.nrm[2] >= 0) continue;
                x.why |= TS_PAIR;
                y.why |= TS_PAIR;
            }
    }
    for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(P[(size_t)of[i]].why | ((tris[i].code & 2) ? TS_SEMI : 0));
    return out;
}

}  // namespace dc
