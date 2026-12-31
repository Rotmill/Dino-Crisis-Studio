// 25.12.2026 (S197): roomtwin.h - one room before and after: its groups, polygons and textures in the other's numbers
#include "roomtwin.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

#include "roombake.h"

namespace dc {

namespace {

struct Poly {
    GlowPoly key;
    int nv = 0, group = 0;
    std::array<std::array<int, 3>, 4> v{};      // its corners, a quad's as its record has them (0 1 2, 1 3 2)
    std::array<std::array<int, 2>, 4> uv{};
    uint16_t tpage = 0, clut = 0;
    std::array<int, 12> at{};                   // the corners in order: what tells it
};

const MeshPart* mesh_of(const FileContent& c) {
    for (const MeshPart& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}

std::vector<Poly> polys_of(const FileContent& c, const std::vector<BakeGroup>& G) {
    std::vector<Poly> out;
    const MeshPart* mp = mesh_of(c);
    if (!mp) return out;
    const MTri* half = nullptr;
    for (const MTri& t : mp->tris) {
        PolyKey k;
        if (!poly_of(G, t, k)) continue;
        if (t.part == 1) {
            half = &t;
            continue;
        }
        Poly p;
        p.key = GlowPoly{k.gp, k.tq, k.i};
        p.group = t.group;
        p.tpage = t.tpage;
        p.clut = t.clut;
        const MVert* q[4] = {&t.v[0], &t.v[1], &t.v[2], nullptr};
        p.nv = 3;
        if (t.part == 2) {
            if (!half || half->rec != t.rec) continue;
            q[0] = &half->v[0];
            q[1] = &half->v[1];
            q[2] = &half->v[2];
            q[3] = &t.v[1];
            p.nv = 4;
            half = nullptr;
        }
        std::vector<std::array<int, 3>> s;
        for (int e = 0; e < p.nv; e++) {
            p.v[(size_t)e] = {q[e]->x, q[e]->y, q[e]->z};
            p.uv[(size_t)e] = {q[e]->u, q[e]->v};
            s.push_back(p.v[(size_t)e]);
        }
        std::sort(s.begin(), s.end());
        p.at.fill(0x7FFFFFFF);
        for (int e = 0; e < p.nv; e++)
            for (int j = 0; j < 3; j++) p.at[(size_t)(e * 3 + j)] = s[(size_t)e][(size_t)j];
        out.push_back(p);
    }
    return out;
}

// how the texels of b go from a's: one move for all of their corners (a corner by its place)
bool uv_move(const Poly& a, const Poly& b, int& du, int& dv) {
    bool have = false;
    for (int i = 0; i < a.nv; i++) {
        bool hit = false;
        for (int j = 0; j < b.nv && !hit; j++) {
            if (a.v[(size_t)i] != b.v[(size_t)j]) continue;
            const int x = b.uv[(size_t)j][0] - a.uv[(size_t)i][0], y = b.uv[(size_t)j][1] - a.uv[(size_t)i][1];
            if (have && (x != du || y != dv)) continue;
            du = x;
            dv = y;
            have = hit = true;
        }
        if (!hit) return false;
    }
    return have;
}

// the share of the area's texels that are the same colours in both rooms
float same_texels(const FileContent& a, const TexGlow& g, const FileContent& b, const RoomTwin::Tex& t) {
    const int u0 = std::clamp((int)std::floor(g.rect[0]), 0, 255), v0 = std::clamp((int)std::floor(g.rect[1]), 0, 255);
    const int u1 = std::clamp((int)std::ceil(g.rect[2]) - 1, u0, 255), v1 = std::clamp((int)std::ceil(g.rect[3]) - 1, v0, 255);
    if (u0 + t.du < 0 || v0 + t.dv < 0 || u1 + t.du > 255 || v1 + t.dv > 255) return 0.f;
    const int w = u1 - u0 + 1, h = v1 - v0 + 1;
    std::vector<uint32_t> x, y;
    a.vram.decode_rect(g.tpage, clut_x(g.clut), clut_y(g.clut), u0, v0, w, h, x);
    b.vram.decode_rect(t.tpage, clut_x(t.clut), clut_y(t.clut), u0 + t.du, v0 + t.dv, w, h, y);
    if (x.size() != y.size() || x.empty()) return 0.f;
    size_t n = 0;
    for (size_t i = 0; i < x.size(); i++) n += x[i] == y[i];
    return (float)n / (float)x.size();
}

}  // namespace

RoomTwin room_twin(const FileContent& from, const FileContent& to) {
    RoomTwin out;
    const std::vector<BakeGroup> A = bake_groups(from), B = bake_groups(to);
    const std::vector<Poly> P = polys_of(from, A), Q = polys_of(to, B);
    out.polys = (int)P.size();
    std::map<std::array<int, 12>, std::vector<int>> at;   // the corners -> the polygons there
    for (int i = 0; i < (int)Q.size(); i++) at[Q[(size_t)i].at].push_back(i);
    // the groups: the ones with the most polygons alike, one to one; as many - of one size, then in the order of the block
    std::map<std::pair<int, int>, int> alike;
    for (const Poly& p : P) {
        const auto it = at.find(p.at);
        if (it == at.end()) continue;
        std::set<int> g;
        for (int i : it->second) g.insert(Q[(size_t)i].group);
        for (int x : g) alike[{p.group, x}]++;
    }
    std::vector<int> na(A.size(), 0), nb(B.size(), 0), to_b(A.size(), -1), to_a(B.size(), -1);
    for (const Poly& p : P) na[(size_t)p.group]++;
    for (const Poly& p : Q) nb[(size_t)p.group]++;
    struct Cand { int n, d, a, b; };
    std::vector<Cand> C;
    for (const auto& kv : alike) C.push_back(Cand{kv.second, std::abs(na[(size_t)kv.first.first] - nb[(size_t)kv.first.second]), kv.first.first, kv.first.second});
    std::sort(C.begin(), C.end(), [](const Cand& x, const Cand& y) { return x.n != y.n ? x.n > y.n : x.d != y.d ? x.d < y.d : x.a != y.a ? x.a < y.a : x.b < y.b; });
    for (const Cand& c : C) {
        if (to_b[(size_t)c.a] >= 0 || to_a[(size_t)c.b] >= 0 || c.n * 2 < na[(size_t)c.a]) continue;
        to_b[(size_t)c.a] = c.b;
        to_a[(size_t)c.b] = c.a;
        out.gp[A[(size_t)c.a].gp] = B[(size_t)c.b].gp;
    }
    // the polygons: the same corners in the same group, else in a group of no other; of several there (two on one place) the one whose
    // texels go as one, then in their order, each once
    std::vector<char> used(Q.size(), 0);
    for (int pass = 0; pass < 2; pass++)
        for (const Poly& p : P) {
            if (out.poly.count(p.key)) continue;
            const auto it = at.find(p.at);
            if (it == at.end()) continue;
            int best = -1, bk = -1, bu = 0, bv = 0;
            for (int i : it->second) {
                const Poly& q = Q[(size_t)i];
                if (used[(size_t)i] || q.nv != p.nv) continue;
                const bool home = to_b[(size_t)p.group] == q.group;
                if (!home && (pass == 0 || (to_b[(size_t)p.group] >= 0 && to_a[(size_t)q.group] >= 0 && to_a[(size_t)q.group] != p.group))) continue;
                int du = 0, dv = 0;
                const bool one = uv_move(p, q, du, dv);
                const int k = (one ? 2 : 0) + (one && !du && !dv ? 1 : 0);
                if (k > bk) {
                    bk = k;
                    best = i;
                    bu = du;
                    bv = dv;
                }
            }
            if (best < 0) continue;
            const Poly& q = Q[(size_t)best];
            used[(size_t)best] = 1;
            out.poly[p.key] = q.key;
            RoomTwin::Pair r;
            r.a = p.key;
            r.b = q.key;
            r.tpage = p.tpage;
            r.clut = p.clut;
            r.u0 = r.v0 = 255;
            for (int e = 0; e < p.nv; e++) {
                r.u0 = std::min(r.u0, p.uv[(size_t)e][0]);
                r.u1 = std::max(r.u1, p.uv[(size_t)e][0]);
                r.v0 = std::min(r.v0, p.uv[(size_t)e][1]);
                r.v1 = std::max(r.v1, p.uv[(size_t)e][1]);
            }
            r.same_uv = bk >= 2;
            r.to = RoomTwin::Tex{q.tpage, q.clut, bu, bv};
            out.pairs.push_back(r);
        }
    return out;
}

TwinMoved twin_move(const RoomTwin& t, const FileContent& from, const FileContent& to, RoomLook& look, std::vector<RoomLight>& lights) {
    TwinMoved out;
    // the textures of the polygons of that room: where an area may be with no polygon of its own there
    std::set<std::pair<uint16_t, uint16_t>> texs;
    if (const MeshPart* mp = mesh_of(to))
        for (const MTri& q : mp->tris) texs.insert({q.tpage, q.clut});
    std::vector<TexGlow> glow;
    for (const TexGlow& g : look.glow) {
        std::map<RoomTwin::Tex, int> on, any;   // by the polygons it glows on; by every one of its texture
        auto tex = [](RoomTwin::Tex q) {        // one texture for an area (glow_tex): the page's place and depth, a 15-bit page's palette is none
            q.tpage &= 0x19F;
            if (((q.tpage >> 7) & 3) == 2) q.clut = 0;
            return q;
        };
        for (const RoomTwin::Pair& p : t.pairs) {
            if (!p.same_uv || !glow_tex(g, p.tpage, p.clut)) continue;
            any[tex(p.to)]++;
            if (g.rect[0] < (float)(p.u1 + 1) && g.rect[2] > (float)p.u0 && g.rect[1] < (float)(p.v1 + 1) && g.rect[3] > (float)p.v0 && (!g.only || glow_on(g, p.a))) on[tex(p.to)]++;
        }
        std::vector<std::pair<RoomTwin::Tex, int>> go;   // the textures it goes to: of the same texels, else the one most of its polygons have
        const std::map<RoomTwin::Tex, int>& m = !on.empty() ? on : any;
        for (const auto& kv : m)
            if (same_texels(from, g, to, kv.first) > 0.98f) go.push_back(kv);
        if (go.empty())   // the polygons say nothing: its texels, where they are on a page of that room
            for (const auto& x : texs) {
                const RoomTwin::Tex q = tex(RoomTwin::Tex{x.first, x.second, 0, 0});
                bool have = false;
                for (const auto& o : go) have = have || (!(o.first < q) && !(q < o.first));
                if (!have && same_texels(from, g, to, q) > 0.98f) go.push_back({q, 1});
            }
        if (go.empty() && !m.empty()) {
            const auto best = std::max_element(m.begin(), m.end(), [](const auto& x, const auto& y) { return x.second < y.second; });
            go.push_back(*best);
        }
        if (go.empty()) {
            out.lost.push_back(strfmt("page %d, palette %d, %.0f,%.0f..%.0f,%.0f", (int)g.tpage, (int)g.clut, g.rect[0], g.rect[1], g.rect[2], g.rect[3]));
            continue;
        }
        std::sort(go.begin(), go.end(), [](const auto& x, const auto& y) { return x.second != y.second ? x.second > y.second : x.first < y.first; });
        std::vector<GlowPoly> ps;
        for (const GlowPoly& p : g.polys) {
            const auto it = t.poly.find(p);
            if (it != t.poly.end()) ps.push_back(it->second);
            else out.lost_polys++;
        }
        std::sort(ps.begin(), ps.end());
        ps.erase(std::unique(ps.begin(), ps.end()), ps.end());
        out.polys += (int)ps.size();
        for (const auto& kv : go) {
            TexGlow n = g;
            if (!glow_tex(g, kv.first.tpage, kv.first.clut)) {   // the same page and palette there: written as it was
                n.tpage = kv.first.tpage;
                n.clut = kv.first.clut;
            }
            n.rect[0] += (float)kv.first.du;
            n.rect[2] += (float)kv.first.du;
            n.rect[1] += (float)kv.first.dv;
            n.rect[3] += (float)kv.first.dv;
            n.polys = ps;
            bool have = false;
            for (const TexGlow& q : glow) have = have || q == n;
            if (!have && (int)glow.size() < kGlowsRoom) {
                glow.push_back(n);
                out.areas++;
            }
        }
    }
    look.glow = glow;
    std::vector<GlowPoly> dyn;
    for (const GlowPoly& p : look.dyn) {
        const auto it = t.poly.find(p);
        if (it != t.poly.end()) dyn.push_back(it->second);
        else out.lost_polys++;
    }
    std::sort(dyn.begin(), dyn.end());
    dyn.erase(std::unique(dyn.begin(), dyn.end()), dyn.end());
    out.dyn = (int)dyn.size();
    look.dyn = dyn;
    for (RoomLight& l : lights) {
        if (l.ride != 2) continue;
        const auto it = t.gp.find(l.ride_gp & 0x1FFFFFu);
        if (it != t.gp.end()) {
            l.ride_gp = it->second;
            out.rides++;
        } else l.ride = 0;   // no such piece there: by the rule
    }
    return out;
}

}  // namespace dc
