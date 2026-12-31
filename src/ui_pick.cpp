// ui_pick.cpp - one pick of the room's polygons for every page of a room (22.12.2026, S185; the audit: "the polygons are picked in four
// places, four picks and two sets of keys, and none goes along to another page"; the player: "what to merge - I agree with all you
// propose"). Edit Mesh keeps its pick by the polygons' keys (disp_sel_), Light sources and Camera collision - as the triangles of
// their view (g_rpick: the items' models are in it too). The page that changes its pick gives it (ppick_: the keys and a number that
// grows), the others take it when they are on. Polygon texture follows it on all three (ui_polyuv.cpp poly_pick_sync).
//
// The keys are Edit Mesh's; on a page where a click picks something of its own - the same with Ctrl held:
//   click - the polygon alone (on nothing - none); Shift - one more, or out; Alt - its object (Shift - added, or out);
//   double click - its object, added to what was picked before its first click; with Alt - its group;
//   drag - a box, every polygon under it, behind others too (Shift as the button goes up - added); Esc - none
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "core.h"
#include "roombake.h"
#include "ui.h"
#include "ui_pick.h"

namespace dc {

float dbl_click_time();   // ui_camcoll.cpp: as slow as Windows takes one

std::vector<RoomPickTri> g_rpick;
const DiscFile* g_rpick_f = nullptr;

namespace {
std::vector<RoomPickTri> r_was, r_then;   // the pick before the last click (a double click adds to that), and as that click left it
std::vector<RoomPickTri> r_seen;          // as given to the other pages or taken from them last
double r_click_t = -10.0;                 // the last click on a polygon: when, where
float r_click_at[2] = {0, 0};
int r_box = 0;                            // the box: 1 the button down, 2 dragged
float r_box0[2] = {0, 0};

using Key9 = std::array<int, 9>;   // its corners to a tenth of a mm: the view gives the same triangle the same numbers
struct Key9Hash {
    size_t operator()(const Key9& k) const {
        uint64_t h = 1469598103934665603ull;
        for (int v : k) h = (h ^ (uint32_t)v) * 1099511628211ull;
        return (size_t)(h ^ (h >> 32));
    }
};
Key9 key9(const float* v) {
    Key9 k;
    for (int i = 0; i < 9; i++) k[(size_t)i] = (int)std::lround(v[i] * 10.0f);
    return k;
}
using Set9 = std::unordered_set<Key9, Key9Hash>;

template <class P>
void corners(const P& q, float* v) {   // of a triangle of App's pick_tris_
    for (int r = 0; r < 3; r++) {
        v[r] = q.a[r];
        v[3 + r] = q.a[r] + q.e1[r];
        v[6 + r] = q.a[r] + q.e2[r];
    }
}

bool pt_in_tri2(float px, float py, float x0, float y0, float x1, float y1, float x2, float y2) {
    const float d1 = (px - x1) * (y0 - y1) - (x0 - x1) * (py - y1);
    const float d2 = (px - x2) * (y1 - y2) - (x1 - x2) * (py - y2);
    const float d3 = (px - x0) * (y2 - y0) - (x2 - x0) * (py - y0);
    return !((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0));
}

bool seg_hits_box(float ax, float ay, float bx, float by, float x0, float y0, float x1, float y1) {   // Liang-Barsky
    float t0 = 0, t1 = 1;
    const float dx = bx - ax, dy = by - ay;
    const float p[4] = {-dx, dx, -dy, dy}, q[4] = {ax - x0, x1 - ax, ay - y0, y1 - ay};
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0) return false;
            continue;
        }
        const float r = q[i] / p[i];
        if (p[i] < 0) t0 = std::max(t0, r);
        else t1 = std::min(t1, r);
        if (t0 > t1) return false;
    }
    return true;
}
}  // namespace

bool box_hits_poly(const float* x, const float* y, int n, float x0, float y0, float x1, float y1) {
    for (int k = 0; k < n; k++)
        if (x[k] >= x0 && x[k] <= x1 && y[k] >= y0 && y[k] <= y1) return true;
    for (int k = 0; k < n; k++)
        if (seg_hits_box(x[k], y[k], x[(k + 1) % n], y[(k + 1) % n], x0, y0, x1, y1)) return true;
    for (int k = 1; k + 1 < n; k++)   // the box inside it (a fan of triangles)
        if (pt_in_tri2(x0, y0, x[0], y[0], x[k], y[k], x[k + 1], y[k + 1])) return true;
    return false;
}

bool rpick_same(const RoomPickTri& a, const RoomPickTri& b) {
    for (int k = 0; k < 9; k++)
        if (std::fabs(a.v[k] - b.v[k]) > 0.01f) return false;
    return true;
}

bool rpick_same(const std::vector<RoomPickTri>& a, const std::vector<RoomPickTri>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (!rpick_same(a[i], b[i])) return false;
    return true;
}

RoomPickTri rpick_of(const float* v, const float e[3], uint16_t group, uint8_t kind) {
    RoomPickTri t;
    memcpy(t.v, v, sizeof t.v);
    t.group = group;
    t.kind = kind;
    const double a[3] = {(double)v[3] - v[0], (double)v[4] - v[1], (double)v[5] - v[2]};
    const double b[3] = {(double)v[6] - v[0], (double)v[7] - v[1], (double)v[8] - v[2]};
    const double n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    double to = 0;   // its normal along the way from it to the eye
    for (int k = 0; k < 3; k++) to += n[k] * ((double)e[k] - ((double)v[k] + v[3 + k] + v[6 + k]) / 3.0);
    t.s = to >= 0.0 ? 1.0f : -1.0f;
    return t;
}

void rpick_toggle(const std::vector<RoomPickTri>& s, bool add_only) {
    Set9 have;
    for (const RoomPickTri& p : g_rpick) have.insert(key9(p.v));
    bool all = !add_only && !s.empty();
    for (const RoomPickTri& t : s) all = all && have.count(key9(t.v)) != 0;
    if (all) {
        Set9 out;
        for (const RoomPickTri& t : s) out.insert(key9(t.v));
        g_rpick.erase(std::remove_if(g_rpick.begin(), g_rpick.end(), [&](const RoomPickTri& p) { return out.count(key9(p.v)) != 0; }), g_rpick.end());
        return;
    }
    for (const RoomPickTri& t : s)
        if (have.insert(key9(t.v)).second) g_rpick.push_back(t);
}

bool rpick_has(const RoomPickTri& t) {
    const Key9 k = key9(t.v);
    for (const RoomPickTri& p : g_rpick)
        if (key9(p.v) == k) return true;
    return false;
}

void rpick_none() {
    g_rpick.clear();
    r_was.clear();
    r_then.clear();
    r_click_t = -10.0;
}

double rpick_click_time() { return r_click_t; }

// the polygon of each triangle of the view, by the keys the marks use (roombake.h poly_of); tq 0 - none of the room's mesh: an
// item's model, a box, an enemy, a piece from another room
void App::room_tri_keys(Loaded& L, std::vector<PolyKey>& out) {
    out.assign(pick_tris_.size(), PolyKey());
    if (sel_.k == K_DISPLAY) {   // Edit Mesh's view has them (a placed piece's copy too)
        for (size_t i = 0; i < out.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i].tq) out[i] = disp_keys_[i];
        return;
    }
    const std::vector<BakeGroup> g = bake_groups(L.c);
    const size_t n = std::min(view_tris_.size(), pick_tris_.size());
    for (size_t i = 0; i < n; i++) {
        PolyKey k;
        if (pick_tris_[i].kind <= 1 && poly_of(g, view_tris_[i], k) && k.tq) out[i] = k;
    }
}

// the keys of what Light sources or Camera collision has picked (g_rpick); others - how many of its triangles have none
std::set<PolyKey> App::room_pick_keys(Loaded& L, int* others) {
    std::set<PolyKey> out;
    if (others) *others = 0;
    if (g_rpick_f != L.c.file || pick_f_ != L.c.file || g_rpick.empty()) return out;
    std::vector<PolyKey> k;
    room_tri_keys(L, k);
    std::unordered_map<Key9, int, Key9Hash> at;   // a triangle of the view: the first of the room's mesh at those corners
    for (size_t i = 0; i < pick_tris_.size(); i++) {
        if (pick_tris_[i].kind > 2) continue;
        float v[9];
        corners(pick_tris_[i], v);
        const auto it = at.emplace(key9(v), (int)i);
        if (!it.second && !k[(size_t)it.first->second].tq && k[i].tq) it.first->second = (int)i;
    }
    for (const RoomPickTri& t : g_rpick) {
        const auto it = at.find(key9(t.v));
        if (it != at.end() && k[(size_t)it->second].tq) out.insert(k[(size_t)it->second]);
        else if (others) ++*others;
    }
    return out;
}

// the two pages' side of the one pick, each frame of their view: another page's newer pick taken, their own changed one given
void App::room_pick_sync(Loaded& L) {
    const DiscFile* f = L.c.file;
    if (pick_f_ != f) return;   // the view is not of this room yet
    if (g_rpick_f != f) {
        rpick_none();
        r_seen.clear();
        r_box = 0;
        g_rpick_f = f;
        ppick_room_ = 0;
        ppick_rn_ = 0;
    }
    if (ppick_.f == f && ppick_.gen != ppick_room_) {
        std::vector<PolyKey> k;
        room_tri_keys(L, k);
        float e[3];
        v3d_.eye_mm(e);
        rpick_none();
        Set9 have;   // the room's model draws some twice: once here
        for (size_t i = 0; i < pick_tris_.size(); i++) {
            if (!k[i].tq || !ppick_.keys.count(k[i])) continue;
            float v[9];
            corners(pick_tris_[i], v);
            if (have.insert(key9(v)).second) g_rpick.push_back(rpick_of(v, e, pick_tris_[i].group, pick_tris_[i].kind));
        }
        r_seen = g_rpick;
        ppick_room_ = ppick_.gen;
        ppick_rn_ = (int)ppick_.keys.size();
    } else if (!rpick_same(g_rpick, r_seen)) {
        int others = 0;
        ppick_.f = f;
        ppick_.keys = room_pick_keys(L, &others);
        ppick_.gen = ppick_room_ = ++ppick_n_;
        ppick_rn_ = (int)ppick_.keys.size() + others;
        r_seen = g_rpick;
    }
}

// Edit Mesh's side of it
void App::disp_pick_sync(Loaded& L) {
    const DiscFile* f = L.c.file;
    if (disp_.f != f) return;   // its room is not read yet (disp_open)
    if (ppick_.f == f && ppick_.gen != ppick_disp_) {
        disp_sel_ = ppick_.keys;
        disp_twins_.clear();
        if (!disp_sel_.empty()) disp_gsel_ = disp_sel_.begin()->gp;
        ppick_disp_ = ppick_.gen;
        ppick_seen_ = disp_sel_;
    } else if (disp_sel_ != ppick_seen_) {
        ppick_.f = f;
        ppick_.keys = disp_sel_;
        ppick_.gen = ppick_disp_ = ++ppick_n_;
        ppick_seen_ = disp_sel_;
    }
}

// the object of seeds (Light sources, Camera collision), as the view has its triangles; none - why it stays as it is, said
bool App::room_pick_object(Loaded& L, std::vector<RoomPickTri>& s) {
    int why = 0;
    std::vector<RoomPickTri> o = room_object(L, s, why);
    if (!o.empty()) {
        s.swap(o);
        return true;
    }
    if (why == 1) say_no(L.ed, "The room's floor, wall or ceiling, not a thing: Shift adds polygons one by one, a drag with Ctrl - a box");
    else if (why == 2) say_no(L.ed, "Its polygons join much of the room (over 4 m): Shift adds them one by one, a drag with Ctrl - a box");
    return false;
}

void App::room_box_pick(Loaded& L, float x0, float y0, float x1, float y1, bool add) {
    const float a = std::min(x0, x1), b = std::min(y0, y1), c = std::max(x0, x1), d = std::max(y0, y1);
    const int n = (int)pick_tris_.size();
    std::vector<char> in((size_t)n, 0);
    for (int i = 0; i < n; i++) {
        const PickTri& q = pick_tris_[(size_t)i];
        if (q.kind > 2) continue;
        float v[9], g[3][3], x[4], y[4];
        corners(q, v);
        memcpy(g, v, sizeof v);
        const int m = v3d_.project_poly(g, 3, x, y);   // its part before the eye
        if (m >= 3 && box_hits_poly(x, y, m, a, b, c, d)) in[(size_t)i] = 1;
    }
    for (int i = 0; i < n; i++) {   // a quad's other half with it (near in the list, as mesh_pick finds it)
        const PickTri& q = pick_tris_[(size_t)i];
        if (in[(size_t)i] != 1 || (q.part != 1 && q.part != 2)) continue;
        float v[9];
        corners(q, v);
        for (int j = std::max(0, i - 64); j <= std::min(n - 1, i + 64); j++) {
            const PickTri& s = pick_tris_[(size_t)j];
            if (j == i || in[(size_t)j] || s.rec != q.rec || s.part != 3 - q.part || s.tpage != q.tpage || s.clut != q.clut || s.kind != q.kind) continue;
            float w[9];
            corners(s, w);
            const float* a1 = q.part == 1 ? v : w;   // part 1 = corners 0 1 2, part 2 = corners 1 3 2: the shared ones are 1 and 2
            const float* a2 = q.part == 1 ? w : v;
            bool near2 = true;
            for (int r = 0; r < 3; r++) near2 = near2 && std::fabs(a1[3 + r] - a2[r]) < 0.5f && std::fabs(a1[6 + r] - a2[6 + r]) < 0.5f;
            if (!near2) continue;
            in[(size_t)j] = 2;
            break;
        }
    }
    float e[3];
    v3d_.eye_mm(e);
    std::vector<RoomPickTri> got;
    for (int i = 0; i < n; i++)
        if (in[(size_t)i]) {
            float v[9];
            corners(pick_tris_[(size_t)i], v);
            got.push_back(rpick_of(v, e, pick_tris_[(size_t)i].group, pick_tris_[(size_t)i].kind));
        }
    if (!add) g_rpick.clear();
    rpick_toggle(got, true);
    r_was.clear();
    r_then = g_rpick;
    r_click_t = -10.0;
}

// the mouse of the pick in the view of Light sources and Camera collision (at x0 y0 on the screen): hov - over the view, busy - a thing of
// the page's own is under the mouse or its drag goes on. h, on: the polygon under the mouse with Ctrl (the page outlines it).
// true - the press is the pick's: the view neither turns nor fits the room by it
bool App::room_pick_mouse(Loaded& L, bool hov, bool busy, float x0, float y0, MeshHit& h, bool& on) {
    ImGuiIO& io = ImGui::GetIO();
    RoomEdit& E = L.ed;
    on = false;
    room_pick_sync(L);
    if (r_box) {
        if (r_box == 1 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) r_box = 2;
        if (r_box == 2) {
            const ImVec2 p0(std::min(r_box0[0], io.MousePos.x), std::min(r_box0[1], io.MousePos.y));
            const ImVec2 p1(std::max(r_box0[0], io.MousePos.x), std::max(r_box0[1], io.MousePos.y));
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            dl->AddRectFilled(p0, p1, IM_COL32(110, 160, 255, 36));
            dl->AddRect(p0, p1, IM_COL32(150, 190, 255, 230), 0, 0, 1.5f);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                r_box = 0;
                popup_was_ = true;   // this Esc was the box's: the pick stays
            } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                r_box = 0;
                room_box_pick(L, r_box0[0] - x0, r_box0[1] - y0, io.MousePos.x - x0, io.MousePos.y - y0, io.KeyShift);
                room_pick_sync(L);
            }
            return true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) r_box = 0;   // let go in its place: a click, below
    }
    on = io.KeyCtrl && hov && !busy && mesh_pick(L, io.MousePos.x - x0, io.MousePos.y - y0, h, false) && h.kind <= 2 && h.fntri > 0;
    if (hov && !busy && io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        r_box = 1;
        r_box0[0] = io.MousePos.x;
        r_box0[1] = io.MousePos.y;
    }
    const bool took = r_box != 0 || (on && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left));
    if (!hov || busy || !io.KeyCtrl || !ImGui::IsMouseReleased(ImGuiMouseButton_Left) || io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= 9) return took;
    // a click: a double one is two on the same spot within Windows' time, the pick as the first one left it (ImGui's own is 0.3 s)
    float e[3];
    v3d_.eye_mm(e);
    std::vector<RoomPickTri> s;
    for (int q = 0; on && q < h.fntri && q < 2; q++) s.push_back(rpick_of(h.ftri + q * 9, e, h.group, (uint8_t)h.kind));
    const double ct = io.MouseClickedTime[ImGuiMouseButton_Left];
    const ImVec2 cp = io.MouseClickedPos[ImGuiMouseButton_Left];
    const bool dbl = on && ct - r_click_t <= dbl_click_time() && std::hypot(cp.x - r_click_at[0], cp.y - r_click_at[1]) <= io.MouseDoubleClickMaxDist &&
                     rpick_same(g_rpick, r_then);
    if (dbl) {
        bool more = true;
        if (io.KeyAlt) {   // its group
            s.clear();
            for (const PickTri& q : pick_tris_)
                if (q.kind == h.kind && q.group == h.group && (h.kind != 2 || q.owner == h.owner)) {
                    float v[9];
                    corners(q, v);
                    s.push_back(rpick_of(v, e, q.group, q.kind));
                }
        } else
            more = room_pick_object(L, s);
        g_rpick = r_was;
        const size_t n0 = g_rpick.size();
        rpick_toggle(s, true);
        if (more) E.msg = strfmt("Its %s: %d triangles added, %d picked", io.KeyAlt ? "group" : "object", (int)(g_rpick.size() - n0), (int)g_rpick.size());
    } else {
        r_was = g_rpick;
        if (on && io.KeyAlt) room_pick_object(L, s);
        if (on && io.KeyShift) rpick_toggle(s, false);
        else if (on) {
            g_rpick.clear();
            rpick_toggle(s, true);
        } else if (!io.KeyShift)
            g_rpick.clear();
    }
    r_click_t = on ? ct : -10.0;
    r_click_at[0] = cp.x;
    r_click_at[1] = cp.y;
    r_then = g_rpick;
    room_pick_sync(L);
    return took;
}

}  // namespace dc
