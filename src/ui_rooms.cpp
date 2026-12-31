// The Display view of a room (06.11.2026, ROOM_DISPLAY_PLAN.md R1-R4, R7). Player: "in you there will be all these fixes I can
// switch, and their default settings as they stand in the game now... I only have to finish it, fix it and save the state I
// made. Of every room. And then it is all baked into the mod"; "not two instances, one etalon... whatever mode it is in, it
// stays the same"; "for the original mode settings are needed so that there are no extra polygons in front of the camera, so
// that there is a cut, as in the original game... the cut radius, the cut depth, picking single polygons that must not show
// in the shot of a particular camera".
// One room for both modes: which pieces it draws, the player's marks on polygons (Hide, Keep, Pull, Push,
// Two-sided), the game's rules turned on or off for it (the game's value by default; each acts as in the game). Original and
// Modern only look at it; Original through a camera of the game (the 4:3 frame) with the cut in front of that camera: the
// depth (the console's H/2 by default), the radius, the polygons the player cuts or keeps in the shot, the game's cut rules.
// The bake for the game: RoomBake/display/STxxx.json (roombake.h). The game's export RoomBake/export/STxxx.json gives the
// rules of the room ("data": "settings" - the rules only, read without the game running) and, from the game's calculation,
// the shots, the sets and what the rules do to polygons; until then the room is what the studio puts together and a save is
// a draft.
#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <tuple>
#include <unordered_map>

#include "editmesh.h"   // 10.12.2026 (S118): a mod's edits of a room over his bake
#include "pieces.h"
#include "smooth.h"     // 09.12.2026 (S113): the bake key "smooth"
#include "twosided.h"
#include "ui.h"
#include "ui_pick.h"

namespace dc {

namespace {

// the act of a mark or a decision -> its colour in the view (R3: drop red, push yellow, twin purple, keep green; Original's cut
// orange; 06.11.2026: two-sided blue, as the game's F8 its backs)
enum { A_NONE, A_HIDE, A_SHIFT, A_SIDE, A_TWIN, A_OTHER, A_KEEP, A_CUT };
int act_code(const std::string& m) {
    if (m == "home") return A_NONE;   // 08.11.2026: Original position - as the disc has it, no colour of its own
    if (m == "hide" || m == "drop") return A_HIDE;
    if (m == "push" || m == "pull") return A_SHIFT;
    if (m == "two_sided" || m == "one_sided" || m == "side" || m == "side_only") return A_SIDE;
    if (m == "twin_lose") return A_TWIN;
    if (m == "keep") return A_KEEP;
    return A_OTHER;
}
const float kActCol[8][3] = {{1, 1, 1},          {1.0f, 0.32f, 0.26f}, {1.0f, 0.85f, 0.2f},  {0.36f, 0.6f, 1.0f},
                             {0.8f, 0.45f, 1.0f}, {0.35f, 0.9f, 0.5f},  {0.35f, 0.9f, 0.5f}, {1.0f, 0.55f, 0.1f}};
const float kOtherCol[3] = {0.66f, 0.66f, 0.78f};   // 06.11.2026: Other pieces - what the room's set does not draw
// 13.11.2026 (S50): the pieces the game changes - their outline in the views, their kind in the Story column
const float kDynCol[3] = {1.0f, 0.3f, 0.8f};
const ImVec4 kDynCol4(1.0f, 0.3f, 0.8f, 1.0f);
// 06.11.2026: a polygon with several marks - the colour of the strongest (hide, shift, twin, two-sided, keep)
int act_rank(int a) {
    static const int r[8] = {0, 6, 5, 3, 4, 1, 2, 0};
    return a >= 0 && a < 8 ? r[a] : 0;
}
// the kind of a mark: a polygon has one of each (a new one of its kind replaces the old)
int mark_kind(const std::string& m) {
    if (m == "hide" || m == "drop" || m == "keep") return 0;
    if (m == "pull" || m == "push") return 1;
    if (m == "twin_lose") return 2;
    if (m == "two_sided" || m == "one_sided" || m == "side" || m == "side_only") return 3;   // (S77) one_sided - of its kind
    if (m == "home") return 5;
    return 4;
}

const json& empty_arr() { static const json a = json::array(); return a; }
const json& arr_of(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_array() ? o[k] : empty_arr();
}
std::string sval(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}
int ival(const json& o, const char* k, int d) {
    return o.is_object() && o.contains(k) && o[k].is_number_integer() ? o[k].get<int>() : d;
}
bool has_str(const json& arr, const std::string& s) {
    if (arr.is_array())
        for (const json& x : arr) if (x.is_string() && x.get<std::string>() == s) return true;
    return false;
}
bool cut_true(const json& c) {   // a cut entry: "cut": false - drawn in the shot, else not drawn
    return !(c.contains("cut") && c["cut"].is_boolean() && !c["cut"].get<bool>());
}
// 02.12.2026 (S96, the player: "for a given camera... to say that in this view these polygons are hidden or one-sided. As I can do
// now with the cutscenes"): a side in one shot of Original - "shot_sides": [{"shot": rec, "gp", "t", "i", "side": "one" | "two"}];
// 1 one-sided, 2 two-sided, 0 none
int shot_side_of(const json& c) {
    const std::string s = sval(c, "side");
    return s == "one" ? 1 : s == "two" ? 2 : 0;
}
// 06.12.2026 (S105, the main session for the player: "show and edit the rules of a camera as one whole: a change in In camera N goes
// to all the records of that camera, the rules already written on different records shown as their union by the same laws"): a
// camera of the room is all its records of the same view and level (+2, +3) and the same target, eye and projection (+44..+67); the
// game applies the rules of all of them wherever Regina came into the view from (pt_renderer.c g4_oc_of_rec_m,
// DC_ROOM_BAKE_OCUT_CAMERA, 05.12). The studio shows them so and writes a change to all of them (right with that switch off too); the
// bake's format as it was
bool same_cam(const CameraRec& a, const CameraRec& b) {
    return a.raw[2] == b.raw[2] && a.raw[3] == b.raw[3] && memcmp(a.raw + 44, b.raw + 44, 24) == 0;
}
bool rec_in(const std::vector<int>& recs, const json& c) {   // an entry ("shot": rec) of one of the records
    return std::find(recs.begin(), recs.end(), ival(c, "shot", -9)) != recs.end();
}
std::string recs_text(const std::vector<int>& recs) {
    std::string s;
    for (int r : recs) s += (s.empty() ? "" : ", ") + std::to_string(r);
    return s;
}
// the rules of a camera's records together, as the game: Hide here of any record (its polygon or its whole group) - cut, Draw here
// although cut of any - drawn; the depth - the greatest set, the radius - the greatest; a side - of the first record (the bake's
// order) with one for the polygon or its whole group, one-sided where that record has both
struct CamRules {
    std::set<PolyKey> cut, keep;
    std::map<PolyKey, std::array<int, 2>> side;   // the first of the records (its place in recs) with one, with two
    bool has_depth = false;
    int depth = 0, radius = 0;
    static constexpr int kNone = 1 << 30;
    // 1 one-sided, 2 two-sided, 0 none; group: its whole group's too (the game sets a group's side on each of its polygons)
    int side_of(const PolyKey& k, bool group = true) const {
        int f1 = kNone, f2 = kNone;
        auto take = [&](const PolyKey& q) {
            auto it = side.find(q);
            if (it == side.end()) return;
            f1 = std::min(f1, it->second[0]);
            f2 = std::min(f2, it->second[1]);
        };
        take(k);
        if (group && k.tq) take(PolyKey{k.gp, 0, -1});
        return f1 < kNone && f1 <= f2 ? 1 : f2 < kNone ? 2 : 0;
    }
    bool hidden(const PolyKey& k) const {   // Hide here (its own or its whole group's), no Draw here although cut
        const PolyKey g{k.gp, 0, -1};
        return (cut.count(k) || (k.tq && cut.count(g))) && !keep.count(k) && !(k.tq && keep.count(g));
    }
    bool empty() const { return cut.empty() && keep.empty() && side.empty() && !has_depth && !radius; }
};
CamRules cam_rules_of(const json& D, const std::vector<int>& recs) {
    CamRules r;
    auto at = [&](const json& c) {
        const auto it = std::find(recs.begin(), recs.end(), ival(c, "shot", -9));
        return it == recs.end() ? -1 : (int)(it - recs.begin());
    };
    for (const json& c : arr_of(D, "cut")) {
        PolyKey k;
        if (at(c) >= 0 && poly_from(c, k)) (cut_true(c) ? r.cut : r.keep).insert(k);
    }
    for (const json& c : arr_of(D, "shot_sides")) {
        PolyKey k;
        const int i = at(c), s = shot_side_of(c);
        if (i < 0 || !s || !poly_from(c, k)) continue;
        auto it = r.side.find(k);
        if (it == r.side.end()) it = r.side.emplace(k, std::array<int, 2>{CamRules::kNone, CamRules::kNone}).first;
        it->second[s - 1] = std::min(it->second[s - 1], i);
    }
    if (D.is_object() && D.contains("shot_cut") && D["shot_cut"].is_object())
        for (int q : recs) {
            const std::string rk = std::to_string(q);
            if (!D["shot_cut"].contains(rk) || !D["shot_cut"][rk].is_object()) continue;
            const json& x = D["shot_cut"][rk];
            if (x.contains("near") && x["near"].is_number_integer() && x["near"].get<int>() > 0) {   // (the review) the game: has_near = near > 0
                const int v = x["near"].get<int>();
                r.depth = r.has_depth ? std::max(r.depth, v) : v;
                r.has_depth = true;
            }
            r.radius = std::max(r.radius, ival(x, "radius", 0));
        }
    return r;
}
const json* shot_shape(const json& D, int rec) {   // the cut shape written on the record rec, else none
    const std::string rk = std::to_string(rec);
    if (!D.is_object() || !D.contains("shot_cut") || !D["shot_cut"].is_object() || !D["shot_cut"].contains(rk)) return nullptr;
    const json& x = D["shot_cut"][rk];
    return x.is_object() && x.contains("shape") && x["shape"].is_object() ? &x["shape"] : nullptr;
}
std::string recs_note(const std::vector<int>& recs, int cam_no) {   // a tooltip's line on a camera of several records
    if (recs.size() < 2) return std::string();
    return strfmt("\nCamera %d is the records %s of the room: the game applies their rules together\n"
                  "(wherever Regina comes into its view from); a change here goes to all of them", cam_no, recs_text(recs).c_str());
}

// 06.11.2026 (player: "why does Two-sided not work, why do push pull do nothing... I must see my change"; then: "I do not need
// a shift of the depth, I need a real shift of the geometry... really move these elements in 3D in the studio, and so it is
// baked"): what a mark does to its polygon - Pull / Push: its move (mm in its group's own coordinates, "move" [x, y, z] added to
// each corner of its record, as the bake moves it in the game) or, a mark with none (the rules', older ones), the value along its
// own front; a twin that loses: 2 mm back along its front; Two-sided:
// its back drawn. 08.11.2026 (player: "an option to put a polygon at its original position... not to suffer with push and
// pull"): Original position ("home") - no move at all (the rules', his own), its other fixes stay
// 12.11.2026 (S45, player: "the Twins rule moves the polygons a little... they must stay at their original position"): a twin
// that loses (the rules' twin_lose) is not moved - zb: at its place, drawn behind by depth as the game's own
// rule of twins pushes it (View3D::TriFx::zback); its "move" in the bake is for the game's bake reader of now
// 20.11.2026 (S77): One-sided ("one_sided") - only its front, whatever makes it two-sided
struct MarkFx { float move[3] = {0, 0, 0}; float along = 0; bool two = false, home = false, zb = false, one = false; };
double num_of(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_number() ? o[k].get<double>() : 0.0;
}
bool vec3_of(const json& o, const char* k, float v[3]) {
    if (!o.is_object() || !o.contains(k) || !o[k].is_array() || o[k].size() != 3) return false;
    for (int i = 0; i < 3; i++) {
        if (!o[k][i].is_number()) return false;
        v[i] = o[k][i].get<float>();
    }
    return true;
}
bool is_move(const std::string& m) { return m == "pull" || m == "push" || m == "twin_lose"; }
void fx_add(MarkFx& f, const std::string& m, double value, const json* mk) {
    float mv[3];
    if (m == "twin_lose") f.zb = true;   // (S45) in place, behind by depth: its "move" (the bake's, older marks) is not taken
    else if (is_move(m) && mk && vec3_of(*mk, "move", mv))
        for (int i = 0; i < 3; i++) f.move[i] += mv[i];
    else if (m == "pull") f.along += (float)(value != 0 ? value : 2.0);
    else if (m == "push") f.along -= (float)(value != 0 ? value : 2.0);
    else if (m == "two_sided") f.two = true;
    else if (m == "one_sided") f.one = true;   // (S77)
    else if (m == "home") f.home = true;
}
// a triangle's front in game coordinates (mm, Y down): e2 x e1 of its corners (the face the view draws with culling: the ray
// meets it against this), its length - the doubled area
bool front_of(const MTri& t, float n[3], float* area2 = nullptr) {
    const float e1[3] = {(float)t.v[1].x - t.v[0].x, (float)t.v[1].y - t.v[0].y, (float)t.v[1].z - t.v[0].z};
    const float e2[3] = {(float)t.v[2].x - t.v[0].x, (float)t.v[2].y - t.v[0].y, (float)t.v[2].z - t.v[0].z};
    n[0] = e2[1] * e1[2] - e2[2] * e1[1];
    n[1] = e2[2] * e1[0] - e2[0] * e1[2];
    n[2] = e2[0] * e1[1] - e2[1] * e1[0];
    const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (area2) *area2 = l;
    if (l < 1e-4f) return false;
    for (int i = 0; i < 3; i++) n[i] /= l;
    return true;
}
// the turn of a piece's place: world = R model (+ the place) from one of its triangles in both - their frames (the longest
// edge, the front, their cross) one onto the other; near a whole axis - exactly it (the rounding of the corners)
bool frame_of(const MTri& t, int a, int b, float F[9]) {
    float e[3] = {(float)t.v[b].x - t.v[a].x, (float)t.v[b].y - t.v[a].y, (float)t.v[b].z - t.v[a].z}, n[3];
    const float l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    if (l < 1e-3f || !front_of(t, n)) return false;
    for (float& c : e) c /= l;
    const float s[3] = {n[1] * e[2] - n[2] * e[1], n[2] * e[0] - n[0] * e[2], n[0] * e[1] - n[1] * e[0]};
    for (int r = 0; r < 3; r++) { F[r * 3] = e[r]; F[r * 3 + 1] = n[r]; F[r * 3 + 2] = s[r]; }   // columns
    return true;
}
bool turn_of(const MTri& m, const MTri& w, float R[9]) {
    int a = 0, b = 1;
    float best = -1;
    for (int k = 0; k < 3; k++) {
        const int j = (k + 1) % 3;
        const float dx = (float)m.v[j].x - m.v[k].x, dy = (float)m.v[j].y - m.v[k].y, dz = (float)m.v[j].z - m.v[k].z;
        const float l = dx * dx + dy * dy + dz * dz;
        if (l > best) { best = l; a = k; b = j; }
    }
    float Fm[9], Fw[9];
    if (!frame_of(m, a, b, Fm) || !frame_of(w, a, b, Fw)) return false;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            float s = 0;
            for (int k = 0; k < 3; k++) s += Fw[i * 3 + k] * Fm[j * 3 + k];
            if (fabsf(s) < 0.02f) s = 0;
            else if (fabsf(s - 1) < 0.02f) s = 1;
            else if (fabsf(s + 1) < 0.02f) s = -1;
            R[i * 3 + j] = s;
        }
    return true;
}
const float kTurnI[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
void turn_mul(const float* R, const float v[3], float o[3]) {   // R v
    for (int i = 0; i < 3; i++) o[i] = R[i * 3] * v[0] + R[i * 3 + 1] * v[1] + R[i * 3 + 2] * v[2];
}
void turn_back(const float* R, const float v[3], float o[3]) {   // R^T v (world -> the model)
    for (int i = 0; i < 3; i++) o[i] = R[i] * v[0] + R[3 + i] * v[1] + R[6 + i] * v[2];
}
const MeshPart* room_mesh(const FileContent& c) {   // as pieces.cpp room_part: the room's own triangles, in their groups'
    for (auto& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}
uint64_t tri_id(const MTri& t) { return ((uint64_t)t.group << 40) | ((uint64_t)t.rec << 8) | t.part; }
// a point over a triangle (its plane's projection inside it, a hair of slack)
bool over_tri(const MTri& t, const float p[3]) {
    const float a[3] = {(float)t.v[0].x, (float)t.v[0].y, (float)t.v[0].z};
    const float e0[3] = {t.v[1].x - a[0], t.v[1].y - a[1], t.v[1].z - a[2]};
    const float e1[3] = {t.v[2].x - a[0], t.v[2].y - a[1], t.v[2].z - a[2]};
    const float e2[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    const float d00 = dot(e0, e0), d01 = dot(e0, e1), d11 = dot(e1, e1), d20 = dot(e2, e0), d21 = dot(e2, e1);
    const float den = d00 * d11 - d01 * d01;
    if (fabsf(den) < 1e-6f) return false;
    const float v = (d11 * d20 - d01 * d21) / den, w = (d00 * d21 - d01 * d20) / den;
    return v >= -0.01f && w >= -0.01f && v + w <= 1.01f;
}
// twins: the other's corners within 4 units of this one's plane (the game's DC_ZF_TOL) and one's middle over the other
bool twin_of(const MTri& a, const MTri& b) {
    const float p0[3] = {(float)a.v[0].x, (float)a.v[0].y, (float)a.v[0].z};
    const float e1[3] = {a.v[1].x - p0[0], a.v[1].y - p0[1], a.v[1].z - p0[2]}, e2[3] = {a.v[2].x - p0[0], a.v[2].y - p0[1], a.v[2].z - p0[2]};
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-6f) return false;
    for (float& c : n) c /= l;
    const float d = n[0] * p0[0] + n[1] * p0[1] + n[2] * p0[2];
    for (int k = 0; k < 3; k++)
        if (fabsf(n[0] * b.v[k].x + n[1] * b.v[k].y + n[2] * b.v[k].z - d) > 4.0f) return false;
    auto mid = [](const MTri& t, float m[3]) {
        m[0] = (t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f; m[1] = (t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f; m[2] = (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f;
    };
    float ma[3], mb[3];
    mid(a, ma);
    mid(b, mb);
    return over_tri(a, mb) || over_tri(b, ma);
}
void tri_box(const MTri& t, float lo[3], float hi[3]) {
    for (int e = 0; e < 3; e++) {
        auto c = [&](int v) { return (float)(e == 0 ? t.v[v].x : e == 1 ? t.v[v].y : t.v[v].z); };
        lo[e] = std::min({c(0), c(1), c(2)});
        hi[e] = std::max({c(0), c(1), c(2)});
    }
}
// 15.11.2026 (S64, the player in ST50C: "of the glowing plate three polygons were picked, the fourth, the top right one, not" - on
// both lock boxes): the plate's four quads lie on the box's face, the top right one stands over the face's edge - neither one's
// middle over the other, though they share 162 x 350 mm of it (r56\s64_report_st50b\st50c). Two triangles of one plane (the
// other's corners within 4 of its plane) sharing a part of their insides: over 25 mm2 and 5% of the smaller one (an edge in
// common - the plate's quads side by side, polygons of a wall - is none)
bool twin_overlap(const MTri& a, const MTri& b) {
    float nf[3], nbf[3], aa = 0, ab = 0;
    if (!front_of(a, nf, &aa) || !front_of(b, nbf, &ab)) return false;
    const double n[3] = {nf[0], nf[1], nf[2]};
    const double o[3] = {(double)a.v[0].x, (double)a.v[0].y, (double)a.v[0].z};
    auto rel = [&](const MVert& v, int c) { return (double)(c == 0 ? v.x : c == 1 ? v.y : v.z) - o[c]; };
    for (int k = 0; k < 3; k++)
        if (fabs(n[0] * rel(b.v[k], 0) + n[1] * rel(b.v[k], 1) + n[2] * rel(b.v[k], 2)) > 4.0) return false;
    int ax = 0;   // both in 2D: the plane's axes but its steepest
    for (int k = 1; k < 3; k++)
        if (fabs(n[k]) > fabs(n[ax])) ax = k;
    const int cu = ax == 0 ? 1 : 0, cw = ax == 2 ? 1 : 2;
    double A[3][2];
    std::vector<std::array<double, 2>> poly, next;
    for (int k = 0; k < 3; k++) {
        A[k][0] = rel(a.v[k], cu);
        A[k][1] = rel(a.v[k], cw);
        poly.push_back({rel(b.v[k], cu), rel(b.v[k], cw)});
    }
    const double s = (A[1][0] - A[0][0]) * (A[2][1] - A[0][1]) - (A[1][1] - A[0][1]) * (A[2][0] - A[0][0]);
    if (fabs(s) < 1e-6) return false;
    const double sg = s > 0 ? 1.0 : -1.0;
    for (int e = 0; e < 3 && poly.size() >= 3; e++) {   // b cut by each of a's edges
        const double* p = A[e];
        const double* q = A[(e + 1) % 3];
        auto side = [&](const std::array<double, 2>& c) { return sg * ((q[0] - p[0]) * (c[1] - p[1]) - (q[1] - p[1]) * (c[0] - p[0])); };
        next.clear();
        for (size_t i = 0; i < poly.size(); i++) {
            const std::array<double, 2>& c0 = poly[i];
            const std::array<double, 2>& c1 = poly[(i + 1) % poly.size()];
            const double f0 = side(c0), f1 = side(c1);
            if (f0 >= 0) next.push_back(c0);
            if ((f0 >= 0) != (f1 >= 0)) {
                const double t = f0 / (f0 - f1);
                next.push_back({c0[0] + (c1[0] - c0[0]) * t, c0[1] + (c1[1] - c0[1]) * t});
            }
        }
        poly.swap(next);
    }
    double ar = 0;
    for (size_t i = 0; i < poly.size(); i++) {
        const std::array<double, 2>& c0 = poly[i];
        const std::array<double, 2>& c1 = poly[(i + 1) % poly.size()];
        ar += c0[0] * c1[1] - c1[0] * c0[1];
    }
    ar = fabs(ar) * 0.5 / fabs(n[ax]);   // in its plane, mm2
    return ar > 25.0 && ar > 0.025 * std::min(aa, ab);   // aa, ab: the doubled areas
}
// 07.11.2026: two triangles at one place - their boxes within 4 mm, facing one way, twins (either one over the other)
bool twin_same(const MTri& a, const MTri& b) {
    float alo[3], ahi[3], blo[3], bhi[3], na[3], nb[3];
    tri_box(a, alo, ahi);
    tri_box(b, blo, bhi);
    for (int e = 0; e < 3; e++)
        if (bhi[e] < alo[e] - 4 || blo[e] > ahi[e] + 4) return false;
    if (!front_of(a, na) || !front_of(b, nb) || na[0] * nb[0] + na[1] * nb[1] + na[2] * nb[2] < 0.2f) return false;
    return twin_of(a, b) || twin_of(b, a) || twin_overlap(a, b);   // (S64) or a common part of their insides
}
// why a polygon is not drawn (disp_res_)
// 29.11.2026 (S91): R_BODY, R_BODY_GAME - a group of the room's body the game does not draw at the room's zero (disp_body_out)
// 02.12.2026 (S96): R_CAM_HIDE - his Hide in this camera (In camera N of the Marks), R_CAM_HIDE_GRP - its whole group's there (the
// Cut column of Mesh groups)
// 21.12.2026 (S180): R_DOUBLE - a double under one of its own group drawn over it (Hide doubles, doubles_of)
// 25.12.2026 (S195): R_PAINTED - in a scene: another version of its place is painted over it at the tick (scr_painted)
enum { R_DRAWN, R_HIDE_MINE, R_HIDE_RULE, R_UNSET, R_NEVER, R_SCRIPT, R_CUT, R_GAME, R_BACK_ORIG, R_SHAPE, R_KEY, R_LAYER, R_BODY, R_BODY_GAME,
       R_CAM_HIDE, R_CAM_HIDE_GRP, R_DOUBLE, R_PAINTED };

// 06.11.2026 (a real shift of the geometry): the moves of the room's polygons by the marks (fx: of a polygon, or of a whole
// piece - PolyKey{gp, 0, -1}). all - the room as drawn (game coordinates, mm), keys - their polygons. mv: each polygon's move in
// its group's own coordinates (its marks', its piece's); front - each polygon's front there (its record's corners 0 1 2) and doubled area; rot - each triangle's
// turn (world = rot model); moved - all moved: a polygon's triangles in one place by one rounding
struct RoomMoves {
    std::map<PolyKey, std::array<float, 3>> mv;
    std::map<PolyKey, std::array<float, 4>> front;
    std::vector<std::array<float, 9>> rot;
    std::vector<MTri> moved;
    std::set<PolyKey> home;        // (08.11.2026) Original position - not moved
    std::set<PolyKey> zb;          // (S45) twins that lose (theirs, their piece's): in place, behind by depth
};
int16_t c16(float f) { return (int16_t)std::max(-32768.0f, std::min(32767.0f, f)); }
void room_moves(const FileContent& c, const std::vector<MTri>& all, const std::vector<PolyKey>& keys, const std::map<PolyKey, MarkFx>& fx,
                RoomMoves& r) {
    r = RoomMoves();
    std::unordered_map<uint64_t, const MTri*> mdl;
    if (const MeshPart* mp = room_mesh(c))
        for (const MTri& t : mp->tris) mdl.emplace(tri_id(t), &t);
    const size_t n = std::min(all.size(), keys.size());
    r.rot.resize(all.size());
    std::vector<const MTri*> of(all.size(), nullptr);
    for (size_t i = 0; i < all.size(); i++) {
        std::copy(kTurnI, kTurnI + 9, r.rot[i].begin());
        auto it = mdl.find(tri_id(all[i]));
        if (it == mdl.end()) continue;
        of[i] = it->second;
        float R[9];
        if (turn_of(*it->second, all[i], R)) std::copy(R, R + 9, r.rot[i].begin());
    }
    for (int pass = 0; pass < 2; pass++)   // the first triangle of a record (a quad's other half if that one is a line)
        for (size_t i = 0; i < n; i++) {
            const PolyKey& k = keys[i];
            if (!k.tq || (pass == 0 && all[i].part == 2) || r.front.count(k)) continue;
            float f[3], a = 0;
            if (of[i] ? !front_of(*of[i], f, &a) : !front_of(all[i], f, &a)) continue;
            if (!of[i]) { float m[3]; turn_back(r.rot[i].data(), f, m); std::copy(m, m + 3, f); }
            r.front[k] = {f[0], f[1], f[2], a};
        }
    std::set<PolyKey> done;
    for (size_t i = 0; i < n; i++) {
        const PolyKey& k = keys[i];
        if (!k.tq || piece_copy_key(k.gp) || !done.insert(k).second) continue;   // (S104) a piece's copy: no move, no twin
        MarkFx s;
        bool any = false;
        for (const PolyKey& q : {k, PolyKey{k.gp, 0, -1}}) {
            auto it = fx.find(q);
            if (it == fx.end()) continue;
            any = true;
            for (int e = 0; e < 3; e++) s.move[e] += it->second.move[e];
            s.along += it->second.along;
            s.home = s.home || it->second.home;
            s.zb = s.zb || it->second.zb;
        }
        if (!any) continue;
        if (s.home) {
            r.home.insert(k);
            continue;
        }
        if (s.zb) r.zb.insert(k);
        auto fr = r.front.find(k);
        if (s.along != 0 && fr != r.front.end())
            for (int e = 0; e < 3; e++) s.move[e] += s.along * fr->second[e];
        if (fabsf(s.move[0]) + fabsf(s.move[1]) + fabsf(s.move[2]) > 1e-4f) r.mv[k] = {s.move[0], s.move[1], s.move[2]};
    }
    auto place = [&](std::vector<MTri>& out) {
        out = all;
        std::map<PolyKey, std::vector<std::array<float, 6>>> made;   // a polygon's world moves: as computed, as rounded
        for (size_t i = 0; i < n; i++) {
            auto it = r.mv.find(keys[i]);
            if (it == r.mv.end()) continue;
            float d[3];
            turn_mul(r.rot[i].data(), it->second.data(), d);
            std::array<float, 6> e = {d[0], d[1], d[2], roundf(d[0]), roundf(d[1]), roundf(d[2])};
            auto& l = made[keys[i]];
            bool again = false;
            for (const auto& x : l)
                if (fabsf(x[0] - d[0]) < 0.6f && fabsf(x[1] - d[1]) < 0.6f && fabsf(x[2] - d[2]) < 0.6f) { e = x; again = true; break; }
            if (!again) l.push_back(e);
            for (MVert& v : out[i].v) {
                v.x = c16(v.x + e[3]);
                v.y = c16(v.y + e[4]);
                v.z = c16(v.z + e[5]);
            }
        }
    };
    place(r.moved);
}

// the player's move of a polygon by its mark (pull / push): its "move", an older one with none - the value along its front
void own_move(const json& mk, const PolyKey& k, const std::map<PolyKey, std::array<float, 4>>& front, float mv[3]) {
    mv[0] = mv[1] = mv[2] = 0;
    if (vec3_of(mk, "move", mv)) return;
    auto f = front.find(k);
    const float v = (float)(mk.contains("value") && num_of(mk, "value") != 0 ? num_of(mk, "value") : 2.0) * (sval(mk, "mark") == "push" ? -1.0f : 1.0f);
    if (f != front.end())
        for (int e = 0; e < 3; e++) mv[e] = v * f->second[e];
}
// 08.11.2026 (player: "an option to put a polygon at its original position... by this checkbox, not to suffer with push and
// pull"): Original position of the polygons S on - a mark "home" (its own Pull / Push go with it: as the disc has it) - or off.
// Its "move" of nothing is for the game (pt_renderer.c bk_load adds a polygon's moves up: the bake has no other of it)
void set_home(RoomEdit& E, json& M, const std::set<PolyKey>& S, bool on) {
    auto in_s = [&](const PolyKey& k) { return S.count(k) > 0 || S.count(PolyKey{k.gp, 0, -1}) > 0; };
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        const int kind = mark_kind(sval(mk, "mark"));
        if (poly_from(mk, k) && in_s(k) && (kind == 5 || (on && kind == 1))) continue;
        keep.push_back(mk);
    }
    if (on)
        for (const PolyKey& k : S) {
            if (piece_copy_key(k.gp)) continue;   // 05.12.2026 (S104): a placed piece's polygons stay as its copy has them
            json mk = poly_json(k);
            mk["mark"] = "home";
            mk["move"] = json::array({0, 0, 0});
            keep.push_back(mk);
        }
    M = keep;
    E.hist_next = strfmt(on ? "Edit Mesh: original position, %d polygons" : "Edit Mesh: original position off, %d polygons", (int)S.size());
}
const float* turn_at(const std::vector<std::array<float, 9>>& turns, int i) { return i >= 0 && i < (int)turns.size() ? turns[i].data() : kTurnI; }

// 06.11.2026 (player: "...and so it is baked"): the bake's moves as mm for the game - "move" [x, y, z] added to the corners of the
// mark's record in its group's coordinates, no rule in between: a Pull / Push / twin that loses with none (the rules' decisions,
// older marks) gets it along its own front. all - the room as composed, keys - its polygons. 12.11.2026 (S45): the
// studio draws a twin that loses in place, behind by depth; its "move" here (2 mm back) is for the game's bake reader of now
// (pt_renderer.c bk_load: a real move), until the game takes twin_lose as depth
double round2(double v) { return std::round(v * 100.0) / 100.0; }
void bake_moves(const FileContent& c, const std::vector<MTri>& all, const std::vector<PolyKey>& keys, json& f) {
    RoomMoves base;
    room_moves(c, all, keys, {}, base);   // the fronts of the polygons in their models
    auto fill = [&](json& marks) {
        if (!marks.is_array()) return;
        for (json& mk : marks) {
            const std::string m = sval(mk, "mark");
            PolyKey k;
            if (!is_move(m) || mk.contains("move") || !poly_from(mk, k) || !k.tq) continue;   // a whole piece: each along its own
            auto fr = base.front.find(k);
            if (fr == base.front.end()) continue;
            const double v0 = mk.contains("value") ? num_of(mk, "value") : 0.0;
            const double v = m == "twin_lose" ? -2.0 : (v0 != 0 ? v0 : 2.0) * (m == "push" ? -1.0 : 1.0);
            mk["move"] = json::array({round2(v * fr->second[0]), round2(v * fr->second[1]), round2(v * fr->second[2])});
        }
    };
    if (f.contains("marks")) fill(f["marks"]);
    if (f.contains("scenes") && f["scenes"].is_array())
        for (json& e : f["scenes"])
            if (e.is_object() && e.contains("marks")) fill(e["marks"]);
}
// 12.11.2026 (S39, player: "in Display, where I edit the room's static, new rules that choose which polygon to keep and solve
// the z-fighting between the pieces of the location, the loadable ones... give each piece its layers, its priority... the
// polygons of the piece given layer 1 are in priority... literally a subtraction of all the z-fighting polygons from the piece
// lying lower by layer"; then: "the layers can be switched, not a one-off thing... and a particular polygon, a group of
// polygons, can be given a higher layer"): the pieces' layers. The doc: "layers" {gp: 0-9} (none - 0), "poly_layers"
// [{gp, t, i, layer}] - a polygon's own over its piece's, "layers_on" false - off (the numbers stay), "layers_hide" false - the
// covered go behind, none hidden. Where a polygon of a higher layer z-fights with a lower one's (facing one way, the lower one's
// corners within 4 mm of its plane, overlapping on it), the lower one goes: covered whole (95 % of each of its places) - hidden,
// else 6 mm behind the one over it (past the game's own pairs of 3-4 mm); a hidden one covers nothing lower. The polygons on top
// lose the rules' hides and moves of them, the ones put behind - the rules' moves (the layer places them); the player's marked
// polygons stay his. Of the room as the bake composes it - the room's set and the player's marks, the same in both modes - so
// the view, the other pages and the bake (marks "from": "layer": hide, twin_lose with "move") agree. A piece the script takes
// away (a door): Hide covered off - what is under it is there when it is gone
struct LayerOf {
    std::map<uint32_t, int> g;   // a piece's layer
    std::map<PolyKey, int> p;    // a polygon's own
    int of(const PolyKey& k) const {
        auto a = p.find(k);
        if (a != p.end()) return a->second;
        auto b = g.find(k.gp);
        return b != g.end() ? b->second : 0;
    }
};
int layer_clamp(int v) { return std::max(0, std::min(9, v)); }
bool layers_off(const json& D, const char* k) { return D.is_object() && D.contains(k) && D[k].is_boolean() && !D[k].get<bool>(); }
bool layers_read(const json& D, LayerOf& lo) {   // false - none set, or Layers off
    lo = LayerOf();
    if (!D.is_object() || layers_off(D, "layers_on")) return false;
    if (D.contains("layers") && D["layers"].is_object())
        for (auto& kv : D["layers"].items()) {
            uint32_t gp = 0;
            if (hex_parse(kv.key(), gp) && kv.value().is_number_integer()) lo.g[gp] = layer_clamp(kv.value().get<int>());
        }
    for (const json& e : arr_of(D, "poly_layers")) {
        PolyKey k;
        if (poly_from(e, k) && k.tq && e.contains("layer") && e["layer"].is_number_integer()) lo.p[k] = layer_clamp(e["layer"].get<int>());
    }
    return !lo.g.empty() || !lo.p.empty();
}
bool layers_live(const json& D) {
    LayerOf lo;
    return layers_read(D, lo);
}
// 21.12.2026 (S180, the player in ST502 - one polygon picked, two UVs in Polygon texture; "two polygons are shown at one place... why
// are they shown at all"; on S180's button: "and by default hiding such polygons is set everywhere"): the disc's rooms hold some
// polygons twice - two of one group on the same corners, facing one way (ST502 127, the disc 3558 in 87 rooms; the later one's UV
// often squashed or at its page's corner). The console draws a group's polygons into one slot of its ordering table, the first record
// last (addPrim at the head; pt_renderer.c rl_ot_prio): of such doubles the first one drawn is on top, the others are never seen.
// Hide doubles: the ones under it, when it covers them whole - no see-through command, no transparent texel (0000; an Opaque one's
// are black) under its UV - are out, "by" it: in the view, the other pages (so the light map) and the bake (a hide, the game reads
// it). His Hide on the one on top - the next one drawn is on top; over his Keep, as the layers' hides (two drawn on one place
// z-fight). DCME_DOUBLES=0 - as before; the room's "doubles_hide": false (Mesh groups' Hide doubles) - off in it
bool doubles_env() {
    static int v = -1;
    if (v < 0) {
        const char* e = std::getenv("DCME_DOUBLES");
        v = (e && *e == '0') ? 0 : 1;
    }
    return v != 0;
}
bool doubles_on(const json& D) { return doubles_env() && !layers_off(D, "doubles_hide"); }
// a polygon's triangles (each place of it) over what lies under them on their corners: 0 - they cover it whole, 1 - see-through,
// 2 - a transparent texel under their UV (the view's nearest texel, the corners at texel centres: a texel whose square a UV
// triangle touches)
int doubles_solid(const std::vector<const MTri*>& tris, const Vram& vr) {
    std::vector<uint32_t> px;
    for (const MTri* t : tris) {
        if (t->code & 2) return 1;
        if (!(t->code & 4) || t->opq) continue;   // its colour, no picture; (S47) Opaque - its 0000 black
        double P[3][2];
        int u0 = 255, v0 = 255, u1 = 0, v1 = 0;
        for (int c = 0; c < 3; c++) {
            P[c][0] = t->v[c].u;
            P[c][1] = t->v[c].v;
            u0 = std::min(u0, (int)t->v[c].u);
            v0 = std::min(v0, (int)t->v[c].v);
            u1 = std::max(u1, (int)t->v[c].u);
            v1 = std::max(v1, (int)t->v[c].v);
        }
        const int w = u1 - u0 + 1, h = v1 - v0 + 1;
        vr.decode_rect(t->tpage, clut_x(t->clut), clut_y(t->clut), u0, v0, w, h, px);
        if (px.size() < (size_t)w * (size_t)h) return 2;
        for (int y = v0; y <= v1; y++)
            for (int x = u0; x <= u1; x++) {
                if ((px[(size_t)(y - v0) * (size_t)w + (size_t)(x - u0)] >> 24) != 0) continue;
                bool apart = false;   // the texel's square [x - 0.5, x + 0.5] x [y - 0.5, y + 0.5] apart from the UV triangle: on an edge's normal
                for (int e = 0; e < 3 && !apart; e++) {
                    const double nx = P[(e + 1) % 3][1] - P[e][1], ny = P[e][0] - P[(e + 1) % 3][0];
                    if (nx == 0 && ny == 0) continue;
                    double t0 = 1e30, t1 = -1e30;
                    for (int c = 0; c < 3; c++) {
                        const double d = nx * P[c][0] + ny * P[c][1];
                        t0 = std::min(t0, d);
                        t1 = std::max(t1, d);
                    }
                    const double s = nx * x + ny * y, r = 0.5 * (fabs(nx) + fabs(ny));
                    apart = s + r < t0 - 1e-9 || s - r > t1 + 1e-9;
                }
                if (!apart) return 2;
            }
    }
    return 0;
}
// the counts of doubles_of: the sets with doubles under a drawn one, the doubles out (of another texture than the one over them; with
// a flat UV - a squashed one), the sets kept (the one on top see-through; a transparent texel under it), the sets whose one on top is
// flat and none of those under it is
struct DoublesNote {
    int sets = 0, out = 0, differ = 0, flat_out = 0, see = 0, clear = 0, flat_top = 0;
};
bool doubles_flat(const std::vector<const MTri*>& tris) {   // its UV triangles all under half a texel
    for (const MTri* t : tris) {
        const double a = fabs((double)(t->v[1].u - t->v[0].u) * (double)(t->v[2].v - t->v[0].v) -
                              (double)(t->v[2].u - t->v[0].u) * (double)(t->v[1].v - t->v[0].v));
        if (a >= 1.0) return false;   // the doubled area
    }
    return true;
}
std::string doubles_note_text(const DoublesNote& d) {
    return strfmt("%d sets: %d doubles out (%d of another texture, %d flat); kept: %d sets - the one on top see-through, %d - a transparent "
                  "texel under it; %d sets - the one on top flat, none under it",
                  d.sets, d.out, d.differ, d.flat_out, d.see, d.clear, d.flat_top);
}
// the doubles of the room's triangles all (keys - their polygons; a piece's copy and one with no key - none): the sets of one group's
// polygons of one kind on the same corners (a quad's four, a triangle's three; all its places), facing one way (as the game's key: the
// main axis of its first triangle's front and its sign - a face and its back are no doubles), in their records' order. drawn - a
// polygon drawn otherwise; solid - doubles_solid of its triangles. out: each double out -> the one over it (the first drawn of its
// set, when it covers them whole); note - the counts
void doubles_of(const std::vector<MTri>& all, const std::vector<PolyKey>& keys, const std::function<bool(const PolyKey&)>& drawn,
                const std::function<int(const std::vector<const MTri*>&)>& solid, std::map<PolyKey, PolyKey>& out, DoublesNote* note = nullptr) {
    out.clear();
    const size_t n = std::min(all.size(), keys.size());
    std::map<PolyKey, std::vector<const MTri*>> tri;
    for (size_t i = 0; i < n; i++)
        if (keys[i].tq && !piece_copy_key(keys[i].gp)) tri[keys[i]].push_back(&all[i]);
    using Sig = std::tuple<uint32_t, char, int, std::vector<int64_t>>;
    std::map<Sig, std::vector<PolyKey>> sets;
    for (const auto& [k, ts] : tri) {
        std::vector<int64_t> c;
        for (const MTri* t : ts)
            for (const MVert& v : t->v)
                c.push_back(((int64_t)(uint16_t)v.x << 32) | ((int64_t)(uint16_t)v.y << 16) | (int64_t)(uint16_t)v.z);
        std::sort(c.begin(), c.end());
        c.erase(std::unique(c.begin(), c.end()), c.end());
        const MVert* v = ts[0]->v;
        const double ax = v[1].x - v[0].x, ay = v[1].y - v[0].y, az = v[1].z - v[0].z;
        const double bx = v[2].x - v[0].x, by = v[2].y - v[0].y, bz = v[2].z - v[0].z;
        const double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        const double fx = fabs(nx), fy = fabs(ny), fz = fabs(nz);
        const int side = (fx >= fy && fx >= fz) ? (nx > 0 ? 1 : 2) : (fy >= fz) ? (ny > 0 ? 3 : 4) : (nz > 0 ? 5 : 6);
        sets[Sig{k.gp, k.tq, side, std::move(c)}].push_back(k);
    }
    for (auto& [s, ks] : sets) {
        if (ks.size() < 2) continue;
        std::sort(ks.begin(), ks.end());   // one group, one kind: by the record
        size_t top = ks.size();
        for (size_t a = 0; a < ks.size(); a++)
            if (drawn(ks[a])) {
                top = a;
                break;
            }
        if (top >= ks.size()) continue;
        int nd = 0;
        for (size_t a = top + 1; a < ks.size(); a++) nd += drawn(ks[a]) ? 1 : 0;
        if (!nd) continue;
        if (note) note->sets++;
        const std::vector<const MTri*>& tt = tri[ks[top]];
        const int so = solid(tt);
        if (so) {
            if (note) (so == 1 ? note->see : note->clear)++;
            continue;
        }
        bool any_flat = false;
        for (size_t a = top + 1; a < ks.size(); a++) {
            if (!drawn(ks[a])) continue;
            out[ks[a]] = ks[top];
            if (!note) continue;
            note->out++;
            const std::vector<const MTri*>& ta = tri[ks[a]];
            bool same = ta.size() == tt.size();
            for (size_t q = 0; same && q < ta.size(); q++) {
                same = ta[q]->tpage == tt[q]->tpage && ta[q]->clut == tt[q]->clut;
                for (int c = 0; same && c < 3; c++) same = ta[q]->v[c].u == tt[q]->v[c].u && ta[q]->v[c].v == tt[q]->v[c].v;
            }
            if (!same) note->differ++;
            if (doubles_flat(ta)) {
                note->flat_out++;
                any_flat = true;
            }
        }
        if (note && doubles_flat(tt) && !any_flat) note->flat_top++;
    }
}
struct LayerCut {
    std::set<PolyKey> hide;                         // covered whole: not drawn
    std::map<PolyKey, std::array<float, 3>> push;   // behind: mm in its group's own coordinates
    std::map<PolyKey, PolyKey> by;                  // the higher layer's polygon over it (the largest overlap)
    std::map<PolyKey, PolyKey> own;                 // (S117) hidden, covered whole by its own piece's polygons alone: that one of them
    std::map<PolyKey, std::array<int, 2>> lv;       // its layer, that one's
    std::set<PolyKey> win;                          // over a lower layer's: the rules' hides and moves of them go
    bool on = false;                                // two layers or more among the drawn
};
// a triangle on its own plane: its corner 0, the plane's axes e, f, its front n (front_of), n·x = d; its corners there, their turn
struct LayerTri { float o[3], e[3], f[3], n[3], d = 0, u[3][2], sg = 1, area = 0, lo[3], hi[3]; };
void layer_2d(const LayerTri& U, const float p[3], float q[2]) {
    const float r[3] = {p[0] - U.o[0], p[1] - U.o[1], p[2] - U.o[2]};
    q[0] = r[0] * U.e[0] + r[1] * U.e[1] + r[2] * U.e[2];
    q[1] = r[0] * U.f[0] + r[1] * U.f[1] + r[2] * U.f[2];
}
bool layer_tri(const MTri& t, LayerTri& U) {
    float a2 = 0;
    if (!front_of(t, U.n, &a2) || a2 < 2.0f) return false;
    U.area = a2 * 0.5f;
    U.o[0] = t.v[0].x;
    U.o[1] = t.v[0].y;
    U.o[2] = t.v[0].z;
    const float x[3] = {t.v[1].x - U.o[0], t.v[1].y - U.o[1], t.v[1].z - U.o[2]};
    const float l = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (l < 1e-3f) return false;
    for (int k = 0; k < 3; k++) U.e[k] = x[k] / l;
    U.f[0] = U.n[1] * U.e[2] - U.n[2] * U.e[1];
    U.f[1] = U.n[2] * U.e[0] - U.n[0] * U.e[2];
    U.f[2] = U.n[0] * U.e[1] - U.n[1] * U.e[0];
    U.d = U.n[0] * U.o[0] + U.n[1] * U.o[1] + U.n[2] * U.o[2];
    for (int k = 0; k < 3; k++) {
        const float p[3] = {(float)t.v[k].x, (float)t.v[k].y, (float)t.v[k].z};
        layer_2d(U, p, U.u[k]);
    }
    const float s = (U.u[1][0] - U.u[0][0]) * (U.u[2][1] - U.u[0][1]) - (U.u[1][1] - U.u[0][1]) * (U.u[2][0] - U.u[0][0]);
    U.sg = s >= 0 ? 1.0f : -1.0f;
    tri_box(t, U.lo, U.hi);
    return true;
}
float layer_side(const LayerTri& U, int k, const float q[2]) {   // from its edge k, mm: >= 0 inside
    const float* a = U.u[k];
    const float* b = U.u[(k + 1) % 3];
    const float ex = b[0] - a[0], ey = b[1] - a[1], l = sqrtf(ex * ex + ey * ey);
    return l < 1e-6f ? 0.0f : U.sg * (ex * (q[1] - a[1]) - ey * (q[0] - a[0])) / l;
}
float layer_overlap(const LayerTri& U, const MTri& t) {   // t on U's plane inside U (Sutherland-Hodgman), mm²
    float P[12][2], Q[12][2];
    int np = 3;
    for (int k = 0; k < 3; k++) {
        const float p[3] = {(float)t.v[k].x, (float)t.v[k].y, (float)t.v[k].z};
        layer_2d(U, p, P[k]);
    }
    for (int k = 0; k < 3 && np > 0; k++) {
        int nq = 0;
        for (int i = 0; i < np && nq < 11; i++) {
            const float* c = P[i];
            const float* x = P[(i + 1) % np];
            const float sc = layer_side(U, k, c), sx = layer_side(U, k, x);
            if (sc >= 0) {
                Q[nq][0] = c[0];
                Q[nq][1] = c[1];
                nq++;
            }
            if ((sc >= 0) != (sx >= 0)) {
                const float w = sc / (sc - sx);
                Q[nq][0] = c[0] + w * (x[0] - c[0]);
                Q[nq][1] = c[1] + w * (x[1] - c[1]);
                nq++;
            }
        }
        np = nq;
        for (int i = 0; i < np; i++) {
            P[i][0] = Q[i][0];
            P[i][1] = Q[i][1];
        }
    }
    float a = 0;
    for (int i = 0; i < np; i++) a += P[i][0] * P[(i + 1) % np][1] - P[(i + 1) % np][0] * P[i][1];
    return fabsf(a) * 0.5f;
}
bool layer_over(const LayerTri& U, const float p[3]) {   // p over U (half a mm off its edges in)
    float q[2];
    layer_2d(U, p, q);
    for (int k = 0; k < 3; k++)
        if (layer_side(U, k, q) < -0.5f) return false;
    return true;
}
// test - the room's triangles (the player's moves in), keys, rot - their turns (world = rot model); drawn - in the room's set and
// not hidden by the player; free_ - no mark of the player's (his are his); hide_ok - Hide covered. From the top layer down: a lower
// one under a higher one's goes, the next layer down meets it where it went
void layer_cut(const std::vector<MTri>& test, const std::vector<PolyKey>& keys, const std::vector<std::array<float, 9>>& rot, const LayerOf& lo,
               const std::function<bool(const PolyKey&)>& drawn, const std::function<bool(const PolyKey&)>& free_, bool hide_ok, LayerCut& out) {
    const size_t n = std::min({test.size(), keys.size(), rot.size()});
    std::vector<int> lv(n, -1);
    std::map<PolyKey, std::vector<int>> at_of;
    std::map<PolyKey, bool> dr;
    int lmin = 99, lmax = -1;
    for (size_t i = 0; i < n; i++) {
        const PolyKey& k = keys[i];
        if (!k.tq) continue;
        auto c = dr.find(k);
        if (c == dr.end()) c = dr.emplace(k, drawn(k)).first;
        if (!c->second) continue;
        lv[i] = lo.of(k);
        lmin = std::min(lmin, lv[i]);
        lmax = std::max(lmax, lv[i]);
        at_of[k].push_back((int)i);
    }
    if (lmax <= lmin) return;
    out.on = true;
    std::vector<MTri> at(test.begin(), test.begin() + n);
    std::vector<LayerTri> T(n);
    std::vector<int> stamp(n, -1);
    std::set<PolyKey> gone;
    auto cell = [](int x, int z) { return ((uint64_t)(uint32_t)x << 32) | (uint64_t)(uint32_t)z; };
    auto cells = [](const float lo3[3], const float hi3[3], int& x0, int& x1, int& z0, int& z1) {
        x0 = (int)floorf((lo3[0] - 4) / 1024.0f);
        x1 = (int)floorf((hi3[0] + 4) / 1024.0f);
        z0 = (int)floorf((lo3[2] - 4) / 1024.0f);
        z1 = (int)floorf((hi3[2] + 4) / 1024.0f);
    };
    for (int cur = lmax - 1; cur >= lmin; cur--) {
        std::unordered_map<uint64_t, std::vector<int>> grid;   // the higher layers' triangles by 1 m cells (X, Z)
        for (size_t j = 0; j < n; j++) {
            if (lv[j] <= cur || gone.count(keys[j]) || !layer_tri(at[j], T[j])) continue;
            int x0, x1, z0, z1;
            cells(T[j].lo, T[j].hi, x0, x1, z0, z1);
            for (int x = x0; x <= x1; x++)
                for (int z = z0; z <= z1; z++) grid[cell(x, z)].push_back((int)j);
        }
        if (grid.empty()) continue;
        struct Low {
            int inst = 0, cov = 0, cov_own = 0, wi = -1, up = 0;
            float nd = 0, best = 0, best_own = 0;
            std::array<float, 3> wv{{0, 0, 0}};
            PolyKey by, by_own;
        };
        std::map<PolyKey, Low> low;
        for (auto& [k, idx] : at_of) {
            if (lv[idx[0]] != cur || !free_(k)) continue;
            Low w;
            for (int i : idx) {
                LayerTri A;
                if (!layer_tri(at[i], A)) continue;
                w.inst++;
                std::vector<int> over, mine;   // (S117) mine - the ones of its own piece among them
                float sum = 0;
                int x0, x1, z0, z1;
                cells(A.lo, A.hi, x0, x1, z0, z1);
                for (int x = x0; x <= x1; x++)
                    for (int z = z0; z <= z1; z++) {
                        auto g = grid.find(cell(x, z));
                        if (g == grid.end()) continue;
                        for (int j : g->second) {
                            if (stamp[j] == i) continue;
                            stamp[j] = i;
                            const LayerTri& U = T[j];
                            if (keys[j] == k) continue;
                            bool apart = false;
                            for (int e = 0; e < 3 && !apart; e++) apart = A.hi[e] < U.lo[e] - 4 || A.lo[e] > U.hi[e] + 4;
                            if (apart || A.n[0] * U.n[0] + A.n[1] * U.n[1] + A.n[2] * U.n[2] < 0.5f) continue;
                            float s = -1e30f, s0 = 1e30f;   // its corners from that one's plane
                            for (const MVert& v : at[i].v) {
                                const float dd = U.n[0] * v.x + U.n[1] * v.y + U.n[2] * v.z - U.d;
                                s = std::max(s, dd);
                                s0 = std::min(s0, dd);
                            }
                            if (s > 4.0f || s0 < -4.0f) continue;
                            const float ov = layer_overlap(U, at[i]);
                            if (ov < 16.0f || ov < 0.01f * std::min(A.area, U.area)) continue;
                            over.push_back(j);
                            sum += ov;
                            out.win.insert(keys[j]);
                            if (ov > w.best) {
                                w.best = ov;
                                w.by = keys[j];
                                w.up = lv[j];
                            }
                            if (keys[j].gp == k.gp) {   // (S117) of its own piece
                                mine.push_back(j);
                                if (ov > w.best_own) {
                                    w.best_own = ov;
                                    w.by_own = keys[j];
                                }
                            }
                            const float nd = s + 6.0f;   // all its corners 6 mm behind that one's plane
                            if (nd > w.nd) {
                                w.nd = nd;
                                w.wv = {{-nd * U.n[0], -nd * U.n[1], -nd * U.n[2]}};
                                w.wi = i;
                            }
                        }
                    }
                if (over.empty() || sum < 0.95f * A.area) continue;
                // covered: 95 % of 64 points over it (the middles of its 8 x 8 parts) under the higher ones
                const MTri& t = at[i];
                const float a0[3] = {(float)t.v[0].x, (float)t.v[0].y, (float)t.v[0].z};
                const float e1[3] = {t.v[1].x - a0[0], t.v[1].y - a0[1], t.v[1].z - a0[2]};
                const float e2[3] = {t.v[2].x - a0[0], t.v[2].y - a0[1], t.v[2].z - a0[2]};
                int in = 0, in_own = 0, all = 0;
                for (int a = 0; a < 8; a++)
                    for (int b = 0; a + b < 8; b++)
                        for (int up = 0; up < 2; up++) {
                            if (up && a + b > 6) continue;
                            const float ua = (a + (up ? 2.0f : 1.0f) / 3.0f) / 8.0f, ub = (b + (up ? 2.0f : 1.0f) / 3.0f) / 8.0f;
                            const float p[3] = {a0[0] + e1[0] * ua + e2[0] * ub, a0[1] + e1[1] * ua + e2[1] * ub, a0[2] + e1[2] * ua + e2[2] * ub};
                            all++;
                            for (int j : over)
                                if (layer_over(T[j], p)) {
                                    in++;
                                    break;
                                }
                            for (int j : mine)
                                if (layer_over(T[j], p)) {
                                    in_own++;
                                    break;
                                }
                        }
                if (in * 100 >= all * 95) w.cov++;
                if (!mine.empty() && in_own * 100 >= all * 95) w.cov_own++;   // (S117) its own piece's alone cover it
            }
            if (w.wi >= 0) low[k] = w;
        }
        for (auto& [k, w] : low) {
            out.by[k] = w.by;
            out.lv[k] = {{cur, w.up}};
            if (hide_ok && w.cov == w.inst) {
                out.hide.insert(k);
                gone.insert(k);
                if (w.cov_own == w.inst) out.own[k] = w.by_own;   // (S117) by its own piece alone: in force while the piece is drawn
                continue;
            }
            float mv[3];
            turn_back(rot[w.wi].data(), w.wv.data(), mv);
            out.push[k] = {{mv[0], mv[1], mv[2]}};
            for (int i : at_of[k]) {
                float d[3];
                turn_mul(rot[i].data(), mv, d);
                for (MVert& v : at[i].v) {
                    v.x = c16(v.x + roundf(d[0]));
                    v.y = c16(v.y + roundf(d[1]));
                    v.z = c16(v.z + roundf(d[2]));
                }
            }
        }
    }
}
// the layers of the doc D on the room all (keys - its polygons): its set (the export's Modern, the player's pieces), the player's
// marks and moves - as the bake composes it (no rule, no mode: the view, the other pages and the bake are of one)
void layer_cut_doc(const FileContent& c, const std::vector<MTri>& all, const std::vector<PolyKey>& keys, const json& D, const RoomExport* ex,
                   LayerCut& out) {
    out = LayerCut();
    LayerOf lo;
    if (!layers_read(D, lo)) return;
    std::set<uint32_t> base, always, never;
    const bool have_base = export_has_modern(ex);
    if (have_base)
        for (const json& p : arr_of(ex->j, "modern")) {
            uint32_t gp = 0;
            if (hex_parse(sval(p, "gp"), gp)) base.insert(gp);
        }
    for (const json& p : arr_of(D, "pieces")) {
        uint32_t gp = 0;
        if (!hex_parse(sval(p, "gp"), gp)) continue;
        const std::string s = sval(p, "show");
        if (s == "always" || s == "force") always.insert(gp);
        else if (s == "never") never.insert(gp);
    }
    std::map<PolyKey, int> vis;
    std::set<PolyKey> mine;
    std::map<PolyKey, MarkFx> fx;
    std::map<PolyKey, std::map<int, const json*>> um;   // one mark of each kind a polygon (the bake's "from" ones are made of these)
    for (const json& mk : arr_of(D, "marks")) {
        PolyKey k;
        if (!mk.contains("from") && poly_from(mk, k)) um[k][mark_kind(sval(mk, "mark"))] = &mk;
    }
    for (auto& [k, kinds] : um)
        for (auto& [kind, mk] : kinds) {
            const std::string m = sval(*mk, "mark");
            if (kind == 0 || kind == 1 || kind == 2 || kind == 5) mine.insert(k);
            const int a = act_code(m);
            if (a == A_HIDE || a == A_KEEP) {
                int& v = vis[k];
                if (v != A_HIDE) v = a;
            }
            fx_add(fx[k], m, mk->contains("value") ? num_of(*mk, "value") : 2.0, mk);
        }
    auto drawn = [&](const PolyKey& k) {
        auto v = vis.find(k);
        if (v == vis.end()) v = vis.find(PolyKey{k.gp, 0, -1});
        const int a = v != vis.end() ? v->second : (int)A_NONE;
        if (a == A_KEEP) return true;
        if (a == A_HIDE || never.count(k.gp)) return false;
        return !have_base || base.count(k.gp) > 0 || always.count(k.gp) > 0;
    };
    auto free_ = [&](const PolyKey& k) { return !mine.count(k) && !mine.count(PolyKey{k.gp, 0, -1}); };
    RoomMoves rm;
    room_moves(c, all, keys, fx, rm);
    layer_cut(rm.moved, keys, rm.rot, lo, drawn, free_, !layers_off(D, "layers_hide"), out);
}
// 13.11.2026 (S52, plan 4.9 p.3): as the game (pt_renderer.c bk_layer_lift) - a piece's hides of the layers are in force only while
// a piece of a higher layer than its own (its "layers" number against another piece's highest: its own or a polygon's of it) is
// in the room (here - the groups there now). None - they are off (off): its polygons are drawn, as the game draws them when the
// script takes the piece over them away or swaps it. By the piece, not by the polygon - as the game
// 10.12.2026 (S117, the player on ST30A's door edge, a polygon over its twin of the same piece: "then apply the layer to exactly
// these double polygons of that door piece, since they z-fight with each other"): a hide its own piece's polygons alone cover
// (LayerCut::own) stays in force while the piece is drawn - its cover is drawn with it; no other piece's layer needed. The game the
// same by the mark's "by" (bake_layers)
void layer_lift(const json& D, const std::set<uint32_t>& here, LayerCut& lc, std::set<PolyKey>& off) {
    off.clear();
    if (lc.hide.empty()) return;
    LayerOf lo;
    layers_read(D, lo);
    std::map<uint32_t, int> upper = lo.g;
    for (const auto& [k, v] : lo.p) {
        int& u = upper[k.gp];
        u = std::max(u, v);
    }
    std::map<uint32_t, bool> on;   // a piece's hides in force
    for (const PolyKey& k : lc.hide) {
        auto it = on.find(k.gp);
        if (it == on.end()) {
            auto g = lo.g.find(k.gp);
            const int low = g != lo.g.end() ? g->second : 0;
            bool cov = false;
            for (uint32_t h : here) {
                auto u = upper.find(h);
                if (h != k.gp && u != upper.end() && u->second > low) {
                    cov = true;
                    break;
                }
            }
            it = on.emplace(k.gp, cov).first;
        }
        if (!it->second && !lc.own.count(k)) off.insert(k);   // (S117) its own piece's cover: in force
    }
    for (const PolyKey& k : off) lc.hide.erase(k);
}
// the bake's marks of the layers: "from": "layer" - hide (covered whole) or twin_lose with "move" (behind); the rules' hides and
// moves of the ones on top, the rules' moves of the ones put behind - out (as the view leaves them out). 10.12.2026 (S117): a hide
// its own piece's polygons alone cover - "by" {gp, t, i}: the one of them over it (the largest overlap; its gp the mark's own):
// in force while the piece is drawn, whatever the other pieces (roombake.h)
void bake_layers(const FileContent& c, const std::vector<MTri>& all, const std::vector<PolyKey>& keys, const json& D, const RoomExport* ex, json& f) {
    LayerCut lc;
    layer_cut_doc(c, all, keys, D, ex, lc);
    if (!lc.on || !f.contains("marks") || !f["marks"].is_array()) return;
    json keep = json::array();
    for (const json& mk : f["marks"]) {
        PolyKey k;
        const std::string from = sval(mk, "from"), m = sval(mk, "mark");
        const bool mv = is_move(m) || m == "move";
        if (!from.empty() && from != "layer" && poly_from(mk, k) &&
            ((lc.win.count(k) && (act_code(m) == A_HIDE || mv)) || (lc.push.count(k) && mv)))
            continue;
        keep.push_back(mk);
    }
    for (const PolyKey& k : lc.hide) {
        json mk = poly_json(k);
        mk["mark"] = "hide";
        mk["modes"] = "both";
        mk["from"] = "layer";
        if (const auto o = lc.own.find(k); o != lc.own.end()) mk["by"] = poly_json(o->second);   // (S117) its own piece's
        keep.push_back(mk);
    }
    for (const auto& [k, v] : lc.push) {
        json mk = poly_json(k);
        mk["mark"] = "twin_lose";
        mk["move"] = json::array({round2(v[0]), round2(v[1]), round2(v[2])});
        mk["from"] = "layer";
        keep.push_back(mk);
    }
    f["marks"] = keep;
}
bool fixed_rec(const CameraRec& r) {   // as ui_view.cpp fixed_cam: type 1 with an eye and a target
    const uint8_t* p = r.raw;
    return p[0] == 1 && (s16(p + 52) != s16(p + 44) || s16(p + 54) != s16(p + 46) || s16(p + 56) != s16(p + 48));
}


// 06.11.2026 (player: "120 is far too many, I do not understand what to do with it then... filters are needed and the ones not
// needed must go"; the game's session asked for a field `category` of the catalog: core - at most 10 main rules, the rest by
// what they are about): the groups of the rules - open at first, shown only with All, flipped by "What each rule does here"
struct RuleCat { const char* key; const char* title; bool open; bool extra; bool sweep; };
const RuleCat kRuleCats[] = {{"core", "Main", true, false, true},
                             {"local", "Made for some rooms", false, false, true},
                             {"geometry", "Room geometry", false, false, true},
                             {"view", "Camera and view", false, false, true},
                             {"not_geometry", "Not about the level's geometry", false, true, false},
                             {"remove", "Not needed (debug, unused)", false, true, false}};
constexpr int kRuleCatN = (int)(sizeof kRuleCats / sizeof kRuleCats[0]);
// a rule's category: the catalog's; until the catalog has them - the studio's guess from its kind, scope and verdict
int rule_cat_ix(const json& e) {
    std::string c = sval(e, "category");
    if (c.empty()) {
        const std::string k = sval(e, "kind"), sc = sval(e, "scope"), v = sval(e, "verdict");
        if (sc == "debug" || v == "unused") c = "remove";
        else if (v == "not_room" || k == "perf" || k == "texture_material" || k == "diagnostic" || k == "scene") c = "not_geometry";
        else if (k == "camera" || k == "cull") c = "view";
        else if (sc == "room_list" || sc == "special_case") c = "local";
        else c = "geometry";
    }
    for (int i = 0; i < kRuleCatN; i++)
        if (c == kRuleCats[i].key) return i;
    return 2;   // a category the studio does not know yet: with the room's geometry
}

// a camera of the game: its eye and the unit direction it looks in
struct Cam { float e[3] = {0, 0, 0}, d[3] = {0, 0, 1}; bool ok = false; };
Cam cam_at(const float e[3], const float t[3]) {   // 02.12.2026 (S97): of an eye and a target (a moving camera as it is now)
    Cam c;
    for (int k = 0; k < 3; k++) c.e[k] = e[k];
    const float d[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
    const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l < 1) return c;
    for (int k = 0; k < 3; k++) c.d[k] = d[k] / l;
    c.ok = true;
    return c;
}
Cam cam_of(const CameraRec& r) {   // of its record's eye (+52) and target (+44)
    const uint8_t* p = r.raw;
    const float e[3] = {(float)s16(p + 52), (float)s16(p + 54), (float)s16(p + 56)}, t[3] = {(float)s16(p + 44), (float)s16(p + 46), (float)s16(p + 48)};
    return cam_at(e, t);
}
// Original's cut in front of the camera: a polygon with a corner nearer than near along the camera's view (the console drops
// what comes nearer than H/2) or within radius of the eye
bool cut_by(const Cam& c, const MTri& t, int zn, int radius) {   // zn: the depth ("near" is a macro of windows.h)
    if (!c.ok) return false;
    for (int k = 0; k < 3; k++) {
        const float x = t.v[k].x - c.e[0], y = t.v[k].y - c.e[1], z = t.v[k].z - c.e[2];
        if (zn > 0 && x * c.d[0] + y * c.d[1] + z * c.d[2] < (float)zn) return true;
        if (radius > 0 && x * x + y * y + z * z < (float)radius * (float)radius) return true;
    }
    return false;
}
// 03.12.2026 (S103): the depth and the radius as a test of shape_cut_places - the game drops a polygon whole when a corner of it is
// cut (pt_renderer.c: its orig_cut and the console's depth test the polygon's corners, a quad's four), each of its places on its own
struct NearCut {
    const Cam& c;
    int zn, radius;
    bool cuts(const MTri& t) const { return cut_by(c, t, zn, radius); }
};

// 07.11.2026 (player: "for each camera a shape of a box or a cylinder that hides the polygons at a distance in front of the
// camera and within a width around it"): a cut shape - a box (Width across, Height up and down) or a cylinder (Width - its
// diameter) along the camera's view from its eye to Depth; a polygon with any part in it is cut
struct CutShape { bool on = false, box = true; int depth = 0, width = 0, height = 0; };
CutShape cut_shape_of(const json* s) {
    CutShape c;
    if (!s || !s->is_object()) return c;
    c.on = !s->contains("on") || ((*s)["on"].is_boolean() && (*s)["on"].get<bool>());
    c.box = sval(*s, "kind") != "cylinder";
    c.depth = std::max(0, ival(*s, "depth", 0));
    c.width = std::max(0, ival(*s, "width", 0));
    c.height = std::max(0, ival(*s, "height", 0));
    if (c.depth <= 0 || c.width <= 0 || (c.box && c.height <= 0)) c.on = false;
    return c;
}
struct ShapeTest {
    bool on = false, box = true;
    float e[3] = {0, 0, 0}, ax[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};   // across, up, along the view
    float hw = 0, hh = 0, depth = 0;
    bool make(const CutShape& c, const float* eye, const float* tgt) {
        on = false;
        if (!c.on) return false;
        float d[3] = {tgt[0] - eye[0], tgt[1] - eye[1], tgt[2] - eye[2]};
        const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 1) return false;
        for (float& x : d) x /= l;
        float u[3] = {0, -1, 0};   // up: the game's (Y goes down) square to the view; a view straight up or down - the room's Z
        if (std::fabs(d[1]) > 0.98f) { u[1] = 0; u[2] = 1; }
        const float ud = u[0] * d[0] + u[1] * d[1] + u[2] * d[2];
        for (int k = 0; k < 3; k++) u[k] -= ud * d[k];
        const float lu = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        for (float& x : u) x /= lu;
        const float a[3] = {u[1] * d[2] - u[2] * d[1], u[2] * d[0] - u[0] * d[2], u[0] * d[1] - u[1] * d[0]};
        for (int k = 0; k < 3; k++) {
            e[k] = eye[k];
            ax[0][k] = a[k];
            ax[1][k] = u[k];
            ax[2][k] = d[k];
        }
        box = c.box;
        hw = c.width * 0.5f;
        hh = c.box ? c.height * 0.5f : hw;
        depth = (float)c.depth;
        on = true;
        return true;
    }
    void to_cam(const MVert& v, float* o) const {
        const float p[3] = {v.x - e[0], v.y - e[1], v.z - e[2]};
        for (int j = 0; j < 3; j++) o[j] = ax[j][0] * p[0] + ax[j][1] * p[1] + ax[j][2] * p[2];
    }
    // the triangle in the camera's frame clipped to 0 <= along <= depth (a box: and to its sides) - what is left is in it
    bool cuts(const MTri& t) const {
        if (!on) return false;
        float P[12][3], Q[12][3];
        int n = 3;
        for (int k = 0; k < 3; k++) to_cam(t.v[k], P[k]);
        auto clip = [&](int axis, float sign, float lim) {   // keeps sign * p[axis] <= lim
            int m = 0;
            for (int i = 0; i < n; i++) {
                const float* a = P[i];
                const float* b = P[(i + 1) % n];
                const float da = sign * a[axis] - lim, db = sign * b[axis] - lim;
                if (da <= 0 && m < 12) {
                    for (int j = 0; j < 3; j++) Q[m][j] = a[j];
                    m++;
                }
                if (((da < 0 && db > 0) || (da > 0 && db < 0)) && m < 12) {
                    const float s = da / (da - db);
                    for (int j = 0; j < 3; j++) Q[m][j] = a[j] + s * (b[j] - a[j]);
                    m++;
                }
            }
            n = m;
            memcpy(P, Q, sizeof(float) * 3 * (size_t)m);
            return n > 0;
        };
        if (!clip(2, -1, 0) || !clip(2, 1, depth)) return false;
        if (box) return clip(0, 1, hw) && clip(0, -1, hw) && clip(1, 1, hh) && clip(1, -1, hh);
        const float r2 = hw * hw;   // a cylinder: what is left against the disc of its radius about the view's axis
        for (int i = 0; i < n; i++)
            if (P[i][0] * P[i][0] + P[i][1] * P[i][1] <= r2) return true;   // a corner in it
        bool pos = false, neg = false;   // the axis inside the polygon
        for (int i = 0; i < n; i++) {
            const float* a = P[i];
            const float* b = P[(i + 1) % n];
            const float c = (b[0] - a[0]) * -a[1] - (b[1] - a[1]) * -a[0];
            pos = pos || c > 0;
            neg = neg || c < 0;
        }
        if (pos != neg) return true;
        for (int i = 0; i < n; i++) {   // an edge nearer than the radius
            const float* a = P[i];
            const float* b = P[(i + 1) % n];
            const float dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
            const float s = l2 > 0 ? std::clamp(-(a[0] * dx + a[1] * dy) / l2, 0.0f, 1.0f) : 0.0f;
            const float x = a[0] + s * dx, y = a[1] + s * dy;
            if (x * x + y * y <= r2) return true;
        }
        return false;
    }
    void lines(std::vector<float>& out, float r, float g, float b) const {   // its edges: pairs of points (game mm)
        if (!on) return;
        auto pt = [&](float x, float y, float z) {
            for (int k = 0; k < 3; k++) out.push_back(e[k] + x * ax[0][k] + y * ax[1][k] + z * ax[2][k]);
            out.insert(out.end(), {r, g, b});
        };
        auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
            pt(x0, y0, z0);
            pt(x1, y1, z1);
        };
        if (box) {
            for (float z : {0.0f, depth}) {
                seg(-hw, -hh, z, hw, -hh, z);
                seg(hw, -hh, z, hw, hh, z);
                seg(hw, hh, z, -hw, hh, z);
                seg(-hw, hh, z, -hw, -hh, z);
            }
            for (float x : {-hw, hw})
                for (float y : {-hh, hh}) seg(x, y, 0, x, y, depth);
            return;
        }
        const int N = 24;
        for (float z : {0.0f, depth})
            for (int i = 0; i < N; i++) {
                const float a0 = 6.2831853f * i / N, a1 = 6.2831853f * (i + 1) / N;
                seg(hw * std::cos(a0), hw * std::sin(a0), z, hw * std::cos(a1), hw * std::sin(a1), z);
            }
        for (int i = 0; i < 4; i++) {
            const float a = 1.5707963f * i;
            seg(hw * std::cos(a), hw * std::sin(a), 0, hw * std::cos(a), hw * std::sin(a), depth);
        }
    }
};
// 06.12.2026 (S105): the cut shapes of a camera's records together, as the game (pt_renderer.c g4_oc_set_m: its own, then up to four
// of the others) - a polygon in any of them is cut
struct ShapesTest {
    std::vector<ShapeTest> v;
    bool on = false;
    void add(const CutShape& c, const float* eye, const float* tgt) {
        ShapeTest s;
        if (s.make(c, eye, tgt)) {
            v.push_back(s);
            on = true;
        }
    }
    bool cuts(const MTri& t) const {
        for (const ShapeTest& s : v)
            if (s.cuts(t)) return true;
        return false;
    }
    void lines(std::vector<float>& out, float r, float g, float b) const {
        for (const ShapeTest& s : v) s.lines(out, r, g, b);
    }
};

// 07.11.2026 (4.8, V13 - the main session: "the game cuts each copy of a piece on its own, by its own R, T"): what the shape
// cuts in [from, to) of the view's triangles - a polygon at each of its places on its own, a quad's two triangles at one place
// together. room_tris_placed and room_tris_vm put one triangle at all its places in a row (part 1 at A, B.., then part 2 at
// A, B..): a quad's run of part 1 and the run of part 2 right after it pair one to one. Runs that do not pair (other counts) -
// cut together when one of them is in the shape (the old way, by the key). (S103) Any test with cuts(const MTri&): NearCut too
template <class Test>
void shape_cut_places(const Test& s, const std::vector<MTri>& t, const std::vector<PolyKey>& keys, size_t from, size_t to,
                      std::vector<char>& cut) {
    to = std::min({to, t.size(), keys.size(), cut.size()});
    auto same = [&](size_t a, size_t b) {
        return t[a].rec == t[b].rec && t[a].part == t[b].part && t[a].group == t[b].group && keys[a] == keys[b];
    };
    size_t i = from;
    while (i < to) {
        if (!keys[i].tq) { i++; continue; }
        size_t j = i + 1;   // this triangle at its places
        while (j < to && same(j, i)) j++;
        size_t k = j;       // a quad: its other triangle at the same places
        if (t[i].part == 1)
            while (k < to && t[k].part == 2 && t[k].rec == t[i].rec && t[k].group == t[i].group && keys[k] == keys[i]) k++;
        if (k > j && k - j == j - i) {
            for (size_t q = 0; q < j - i; q++) cut[i + q] = cut[j + q] = s.cuts(t[i + q]) || s.cuts(t[j + q]) ? 1 : 0;
        } else if (k > j) {
            bool c = false;
            for (size_t q = i; q < k && !c; q++) c = s.cuts(t[q]);
            for (size_t q = i; q < k; q++) cut[q] = c ? 1 : 0;
        } else {
            for (size_t q = i; q < j; q++) cut[q] = s.cuts(t[q]) ? 1 : 0;
        }
        i = k;
    }
}

// the export's record number of the studio's camera cam (by the place of its record in the block), else cam
int rec_of(const RoomExport& ex, const FileContent& c, int cam) {
    if (cam < 0 || !ex.ok) return cam;
    const uint32_t off = c.room.cam_off + 4 + (uint32_t)cam * 68u;
    for (const json& s : arr_of(ex.j, "shots")) {
        uint32_t o = 0;
        if (hex_parse(sval(s, "off"), o) && o == off) return ival(s, "rec", cam);
    }
    return cam;
}
int shot_h(const RoomExport& ex, int rec) {   // the projection of the shot (the game's, when it drew it), else the studio's
    for (const json& s : arr_of(ex.j, "shots"))
        if (ival(s, "rec", -2) == rec && ival(s, "h", 0) > 0) return ival(s, "h", 320);
    return 320;   // 53.13 degrees across 4:3 (ui_view.cpp)
}

// 4.6: the game's calculation of a polygon: G_DRAWN it draws it, G_RULE a rule of the game leaves it out, G_CUT the game's
// camera cuts it (nearer than the console draws, out of the 4:3 frame), G_BACK its back is to that camera, G_WALK the game's
// walk does not touch it now (its piece hidden, another version of the place, not in the shot's set)
enum { G_DRAWN, G_RULE, G_CUT, G_BACK, G_WALK };
// 03.12.2026 (S103): what the console's Original does that the game no longer does to a baked polygon on a room camera
// (DC_ORIG_BAKE_AS_MODERN, orig_baked_play): its rules (the depth, the view, the screen, the size), its set (out of the 4:3 picture,
// extra inside it). Not the near plane: the game's camera still clips every triangle at H/2 (rr_clip_near; near_clip - all of a
// polygon's nearer), the view's near plane is there too. 06.12.2026 (S106): nor its back faces - the game culls them in all of
// Original again, a baked room too (DC_CUT_ORIG_ONESIDED: every texture one-sided, only the Studio's marks keep a back)
bool calc_why_console(int w) {
    if (w < 0 || w >= kCalcWhyN) return false;
    static const char* const con[] = {"orig_rule_depth", "orig_rule_view", "orig_rule_screen", "orig_rule_size", "extra_in_4_3_picture",
                                      "extra_inside_4_3"};
    for (const char* c : con)
        if (!strcmp(kCalcWhy[w], c)) return true;
    return false;
}
// baked: a baked polygon on a room camera in play (orig_baked_play) - the console's reasons go; left out by them only - drawn
int calc_class(const CalcAnswer& a, const PolyKey& k, bool baked = false) {
    const CalcPoly* p = a.find(k);
    if (!p) return G_WALK;
    if (p->drawn) return G_DRAWN;
    bool cut = false, back = false, mod = false, con = false;
    for (int w = 0; w < kCalcWhyN; w++) {
        if (!p->drop[w]) continue;
        if (baked && calc_why_console(w)) {
            con = true;
            continue;
        }
        const int kind = calc_why_kind(w);
        if (kind == 0 || kind == 3) return G_RULE;   // a rule of the game, the bake's hide
        if (kind == 2 || kind == 4) mod = true;      // a mod's mesh, the room model's place (08.11, M4)
        else if (!strcmp(kCalcWhy[w], "back_face")) back = true;
        else cut = true;
    }
    // a mod's mesh is not calculated, the room model draws its place's polygons (its copy from the walk is left out): as drawn;
    // (S103) left out by the console's rules only - the game draws it as a baked one
    return cut ? G_CUT : back ? G_BACK : mod || con ? G_DRAWN : G_RULE;
}
// two answers of one save: hid - drawn in off and not in on, shown - the other way
void calc_diff(const CalcAnswer& on, const CalcAnswer& off, std::vector<PolyKey>& hid, std::vector<PolyKey>& shown) {
    hid.clear();
    shown.clear();
    auto drawn = [](const CalcAnswer& a, const PolyKey& k) {
        const CalcPoly* p = a.find(k);
        return p && p->drawn > 0;
    };
    for (const CalcPoly& p : off.polys)
        if (p.drawn && !drawn(on, p.k)) hid.push_back(p.k);
    for (const CalcPoly& p : on.polys)
        if (p.drawn && !drawn(off, p.k)) shown.push_back(p.k);
}

}  // namespace

// 07.11.2026: the check of shape_cut_places (--shot-probe): a box from (0,0,0) along +Z, 2000 deep, 1000 by 1000; one quad
// polygon at two places (A in the box, B 5000 mm aside), a quad with one half out and the other in it, a triangle polygon at
// A and B. "ok ..." or "FAIL ..." with what it met
std::string shape_places_check() {
    ShapeTest s;
    CutShape c;
    c.on = true;
    c.box = true;
    c.depth = 2000;
    c.width = c.height = 1000;
    const float eye[3] = {0, 0, 0}, tgt[3] = {0, 0, 1000};
    if (!s.make(c, eye, tgt)) return "FAIL the box not made";
    auto tri = [](int x0, int y0, int z0, int x1, int y1, int z1, int x2, int y2, int z2, uint32_t rec, uint8_t part) {
        MTri r;
        r.v[0] = MVert{(int16_t)x0, (int16_t)y0, (int16_t)z0, 0, 0};
        r.v[1] = MVert{(int16_t)x1, (int16_t)y1, (int16_t)z1, 0, 0};
        r.v[2] = MVert{(int16_t)x2, (int16_t)y2, (int16_t)z2, 0, 0};
        r.rec = rec;
        r.part = part;
        r.group = 1;
        return r;
    };
    const PolyKey kq{0x101000, 'q', 0}, kc{0x101000, 'q', 1}, kt{0x101000, 't', 0};
    std::vector<MTri> t;
    std::vector<PolyKey> k;
    auto add = [&](const MTri& m, const PolyKey& key) { t.push_back(m); k.push_back(key); };
    // quad 0: part 1 at A, at B, then part 2 at A, at B (as room_tris_placed puts them)
    add(tri(-100, -100, 1000, 100, -100, 1000, -100, 100, 1000, 0x10, 1), kq);
    add(tri(4900, -100, 1000, 5100, -100, 1000, 4900, 100, 1000, 0x10, 1), kq);
    add(tri(100, -100, 1000, 100, 100, 1000, -100, 100, 1000, 0x10, 2), kq);
    add(tri(5100, -100, 1000, 5100, 100, 1000, 4900, 100, 1000, 0x10, 2), kq);
    // quad 1 at one place: part 1 out of the box (aside), part 2 crosses into it
    add(tri(700, -100, 1000, 900, -100, 1000, 700, 100, 1000, 0x20, 1), kc);
    add(tri(900, -100, 1000, 300, 100, 1000, 700, 100, 1000, 0x20, 2), kc);
    // a triangle polygon at A and at B
    add(tri(-50, 0, 500, 50, 0, 500, 0, 50, 500, 0x30, 0), kt);
    add(tri(4950, 0, 500, 5050, 0, 500, 5000, 50, 500, 0x30, 0), kt);
    std::vector<char> cut(t.size(), 0);
    shape_cut_places(s, t, k, 0, t.size(), cut);
    const char want[] = {1, 0, 1, 0, 1, 1, 1, 0};
    std::string got;
    bool ok = true;
    for (size_t i = 0; i < t.size(); i++) {
        got += cut[i] ? '1' : '0';
        ok = ok && cut[i] == want[i];
    }
    return strfmt("%s shape by place: cut %s (quad at A in, at B out; a quad with one half in - both; a triangle at A in, at B out)",
                  ok ? "ok" : "FAIL", got.c_str());
}

fs::path App::bake_dir() {
    if (!bake_over_.empty()) return bake_over_;   // 08.11.2026: a probe's own RoomBake (--coll-bake-probe)
    if (!set_.bake.empty()) return u8path(set_.bake);
    // a RoomBake folder beside the studio or above it (the studio unpacked in the work folder of the mod)
    fs::path p = u8path(exe_dir_);
    for (int i = 0; i < 5 && !p.empty(); i++) {
        std::error_code ec;
        if (fs::is_directory(p / "RoomBake", ec)) return p / "RoomBake";
        const fs::path up = p.parent_path();
        if (up == p) break;
        p = up;
    }
    return fs::path();
}

// 10.12.2026 (S116, the player: "what I do in my studio, these rooms I bake and the rest, it all goes into the mod, into the mod's
// code. It is not a separate mod, I am finishing the mod ... it will all count as the default of my mod. And people will install
// their mods and make their mods, which will keep all their changes in the mods folder"; "the public version of the studio does not
// bake the changes straight into the mod. It bakes the changes it puts into the mods folder ... Over mine. Mine is like the mod's
// default code. It is not in the mods folder"): two ways, by the RoomBake folder. His studio has one (beside it or above it, or
// chosen in Game and folders): Edit Mesh's Save and Bake lights write the rooms' bakes there - the mod's own data, the installer
// builds the game with it - as before S116. A studio with none (the public one: its zip has no RoomBake) writes them into mods - the
// bake of the package it works in, over his. --packbake-probe checks the public way with a RoomBake of its own (the base)
// 13.12.2026 (S124, MODES_SPEC 1: "the mode's bakes lie inside its folder, as a public studio's package's; the mode writes nothing
// into RoomBake"): a game mode worked in takes the public way in his studio too - its base: RoomBake's bake (room_base_key)
bool App::bakes_in_mod() { return pb_public_ || bake_dir().empty() || mode_on(); }

// 10.12.2026 (S118, the main session: "Save in Edit Mesh ... writes into the folder of this room in the package,
// mods\<package>\rooms\STxxx\, beside polygon_uv.json. No bake\ of its own is needed"; "over": the mod keeps only what the modder
// changed, and the game lays it over his room as it is now"; the player: "all my changes ... count as the game's default, as it was in
// the game ... There is my mod, and the mods of it, the players', and that is all. There is no third thing"): the rooms' folder of
// the package the studio works in (work_root: mods itself when it works in none). A check with a RoomBake of its own and no --mods:
// the package beside that RoomBake (never the player's mods)
fs::path App::mod_rooms_dir() {
    if (!bake_over_.empty() && !mods_named_) return bake_over_.parent_path() / "pack" / "rooms";
    if (set_.mods.empty() && set_.base.empty()) return fs::path();
    const fs::path w = work_root();
    return w.empty() || w.is_relative() ? fs::path() : w / "rooms";
}

// (S118) a public studio's edits of a room (its Save): mods\<package>\rooms\STxxx\edit_mesh.json (editmesh.h)
fs::path App::room_edit_mesh(const std::string& st) {
    const fs::path d = mod_rooms_dir();
    return d.empty() || st.empty() ? fs::path() : d / u8path("ST" + st) / kEditMeshFile;
}

// where Save and Bake lights write: his studio - RoomBake's file of the room (the mod's own data); a public one - Edit Mesh's edits
// into the package's edit_mesh.json (S118), no bake of the lights (its lamps: the package's lights.json, Save in Lights)
fs::path App::room_bake_out(const std::string& st, const char* kind) {
    if (bakes_in_mod()) return !strcmp(kind, "display") ? room_edit_mesh(st) : fs::path();
    const fs::path d = bake_dir();
    return d.empty() || st.empty() ? fs::path() : d / kind / u8path("ST" + st + ".json");
}

// RoomBake's file of the room (his bakes; a public studio has no RoomBake - a check's own: the base)
fs::path App::room_bake_in(const std::string& st, const char* kind) {
    const fs::path d = bake_dir();
    return d.empty() || st.empty() ? fs::path() : d / kind / u8path("ST" + st + ".json");
}

// (S118, the main session: "the public studio opens the rooms in his form as the original. The base is all the installer puts ...
// How to give the base - decide yourself"; the player: "in the studio, so that it shows as my original rooms, all fixed by me
// already, as the default and the original, then yes"): the base a public studio lays a room's edits over - his bake of the room as
// the game it mods has it: the one the installer packed into DinoCrisisME.exe beside the mods folder (or in the base folder);
// --base-exe <exe> (checks): that exe's; a check with a RoomBake of its own: that RoomBake's file. The key: which file, its size and
// time (another game, an update of it - read again); "none": no game there (the room as the disc has it)
std::string App::room_base_key(const std::string& st, fs::path* exe, fs::path* file) {
    fs::path x, f;
    if (!base_exe_.empty()) x = base_exe_;
    else if (!bake_over_.empty()) f = bake_over_ / "display" / u8path("ST" + st + ".json");
    else if (mode_on() && !pb_public_ && !bake_dir().empty()) f = bake_dir() / "display" / u8path("ST" + st + ".json");   // (S124) his mode: over his bake
    else {
        fs::path g;
        if (!set_.mods.empty()) g = mods_root().parent_path();
        else if (!set_.base.empty()) g = u8path(set_.base);
        if (!g.empty() && !g.is_relative()) x = g / "DinoCrisisME.exe";
    }
    if (exe) *exe = fs::path();
    if (file) *file = fs::path();
    std::error_code ec;
    const fs::path& p = !x.empty() ? x : f;
    if (p.empty() || !fs::is_regular_file(p, ec)) return "none";
    if (exe) *exe = x;
    if (file) *file = f;
    const auto sz = fs::file_size(p, ec);
    const auto tm = fs::last_write_time(p, ec).time_since_epoch().count();
    return std::string(!x.empty() ? "exe:" : "file:") + path_u8(p) + "|" + std::to_string((unsigned long long)sz) + "|" +
           std::to_string((long long)tm);
}

// (S118) the base of the room (room_base_key): false - none (err: one that is there and does not read)
bool App::room_base_doc(const std::string& st, json& doc, std::string* where, std::string* err) {
    doc = json();
    if (where) where->clear();
    if (err) err->clear();
    fs::path exe, file;
    const std::string key = room_base_key(st, &exe, &file);
    if (!file.empty()) {
        std::string e;
        if (!bake_read(file, doc, e) || !doc.is_object()) {
            if (err) *err = bake_where(file) + ": " + (e.empty() ? std::string("not a bake") : e);
            doc = json();
            return false;
        }
        if (where) *where = bake_where(file);
        return true;
    }
    if (exe.empty()) return false;
    if (key != em_pak_key_) {
        em_pak_key_ = key;
        em_pak_err_.clear();
        if (!cc_pack_files(exe.wstring(), {"roombake/display/"}, em_pak_, &em_pak_err_)) em_pak_.clear();
        if (em_pak_err_ == "no pack in the game's exe") em_pak_err_.clear();   // a game before the packs: no bakes of his in it
    }
    if (!em_pak_err_.empty()) {
        if (err) *err = "DinoCrisisME.exe: " + em_pak_err_;
        return false;
    }
    std::string low = st;
    for (char& c : low) c = (char)tolower((unsigned char)c);
    const auto it = em_pak_.find("roombake/display/st" + low + ".json");
    if (it == em_pak_.end()) return false;   // the game has no bake of the room: the room as the disc has it
    try {
        doc = json::parse(it->second);
    } catch (const std::exception& x) {
        doc = json();
        if (err) *err = std::string("DinoCrisisME.exe, the room's bake: not JSON (") + x.what() + ")";
        return false;
    }
    if (!doc.is_object() || !doc.contains("version")) {
        doc = json();
        if (err) *err = "DinoCrisisME.exe, the room's bake: not a bake";
        return false;
    }
    if (where) *where = "the game's";
    return true;
}

// (S118) what the room's bake is made of now: his studio - RoomBake's file; a public one - the base and the package's edits (their
// size and time) - another (a Save, another package, another game) is read again
std::string App::room_bake_key(const std::string& st) {
    std::error_code ec;
    auto stamp = [&](const fs::path& p) -> std::string {
        if (p.empty() || !fs::is_regular_file(p, ec)) return "-";
        const auto sz = fs::file_size(p, ec);
        const auto tm = fs::last_write_time(p, ec).time_since_epoch().count();
        return path_u8(p) + "|" + std::to_string((unsigned long long)sz) + "|" + std::to_string((long long)tm);
    };
    if (!bakes_in_mod()) return "rb:" + stamp(room_bake_in(st, "display"));
    return "base:" + room_base_key(st) + "|em:" + stamp(room_edit_mesh(st));
}

// (S118) the room's bake as the game lays it: his studio - RoomBake's; a public one - the base with the package's edits over it
// (em_apply). false - none (err: what is there and does not read; an edits' file that does not read - the base alone, err says it)
bool App::room_bake_doc(const std::string& st, json& doc, std::string* err, bool* of_mod, std::string* base_where) {
    doc = json();
    if (err) err->clear();
    if (of_mod) *of_mod = false;
    if (base_where) base_where->clear();
    std::error_code ec;
    if (!bakes_in_mod()) {
        const fs::path f = room_bake_in(st, "display");
        if (f.empty() || !fs::is_regular_file(f, ec)) return false;
        std::string e;
        if (bake_read(f, doc, e) && doc.is_object()) return true;
        if (err) *err = e;
        doc = json();
        return false;
    }
    json base;
    std::string bw, e;
    const bool hb = room_base_doc(st, base, &bw, &e);
    if (base_where) *base_where = hb ? bw : std::string();
    const fs::path m = room_edit_mesh(st);
    json mod;
    bool hm = false;
    if (!m.empty() && fs::is_regular_file(m, ec)) {
        std::string me;
        hm = em_read(m, mod, &me);
        if (!hm) e += (e.empty() ? "" : "; ") + bake_where(m) + ": " + me;
    }
    if (err) *err = e;
    if (!hm) {
        if (!hb) return false;
        doc = std::move(base);
        return true;
    }
    doc = em_apply(hb ? base : em_base_none(st), mod);
    if (of_mod) *of_mod = true;
    return true;
}

// (S118) a public studio's edits of the room: what of its whole bake differs from the base (em_diff; no base - the room with no
// bake). The room's "smooth" (S113) is of the DAT the game reads: with no DAT of the room in the mods the game reads his (the
// installer's) - the base's "smooth" is the room's (the studio reads the disc's DAT); with one, made of it. base: the one taken.
// again (Save's; disp_save_room): the studio's own bake of the base with no change of the modder's - only his changes written (em_own:
// a key both bakes have alike stays the base's - the studio's rules of now over his older bake are no change of the modder's)
bool App::room_edits_of(const std::string& st, json full, json& edits, json* base, std::string& err, const json* again) {
    json b;
    std::string be;
    const bool hb = room_base_doc(st, b, nullptr, &be);
    if (!hb && !be.empty()) {
        err = "the base of the room does not read (" + be + "): nothing written";
        return false;
    }
    const fs::path mods = mods_root();
    const bool his_smooth = hb && (mods.empty() || mods.is_relative() || dat_game_reads(mods, "ST" + st + ".DAT").empty());
    auto smooth_of_base = [&](json& d) {
        if (b.contains("smooth")) d["smooth"] = b["smooth"];
        else d.erase("smooth");
    };
    if (his_smooth) smooth_of_base(full);
    if (!hb) b = em_base_none(st);
    edits = em_diff(full, b, st, now_stamp());
    if (hb && again && again->is_object()) {   // 10.12.2026 (S118b)
        json a = *again;
        if (his_smooth) smooth_of_base(a);
        edits = em_own(edits, full, a, b);
    }
    if (base) *base = std::move(b);
    return true;
}

// (S118) Save's bake of the room: his studio - RoomBake\display\STxxx.json whole (bake_write); a public one - its edits
// (room_edits_of) into the package's edit_mesh.json; no edits - no file (the one there into the Recycle Bin). now: the bake as the
// game lays it; what: a line for the player; again: the studio's own bake of the base with no change (room_edits_of)
bool App::room_bake_put(const std::string& st, json full, std::string& err, json* now, std::string* what, const json* again) {
    if (!bakes_in_mod()) {
        const fs::path out = room_bake_out(st, "display");
        if (out.empty()) {
            err = "no RoomBake folder";
            return false;
        }
        std::string kept;
        if (!bake_write(out, full, err, &kept)) return false;
        if (what) *what = "Saved " + bake_where(out) + (kept.empty() ? std::string() : "; the old file did not read: kept as " + kept);
        if (now) *now = std::move(full);
        return true;
    }
    const fs::path m = room_edit_mesh(st);
    if (m.empty()) {
        err = "no mods folder: the room's edits go into your mod";
        return false;
    }
    std::error_code ec;
    bool was = fs::is_regular_file(m, ec);
    json d, b;
    if (!room_edits_of(st, std::move(full), d, &b, err, again)) return false;
    std::string bak;
    if (was) {
        json old;
        std::string oe;
        if (!em_read(m, old, &oe)) {   // 22.12.2026 (S182, the review): it was "not written over", and the room's Save never went through
            bak = put_aside(m);
            if (bak.empty()) {
                err = bake_where(m) + " does not read (" + oe + ") and cannot be put aside";
                return false;
            }
            was = false;
        }
    }
    if (em_empty(d)) {
        if (was) {
            const bool gone = !pb_probe_.empty() || !emn_probe_.empty() ? fs::remove(m, ec) : rep_bin(m);   // a check: no Recycle Bin
            if (!gone && fs::exists(m, ec)) {
                err = "no edits of the room left, but " + bake_where(m) + " is not taken away";
                return false;
            }
            fs::remove(m.parent_path(), ec);   // the room's folder when nothing else is in it (a folder with files stays)
        }
        if (what) *what = was ? "No edits of the room left: " + bake_where(m) + " taken away" : std::string("No edits of the room: nothing written");
    } else {
        if (!em_write(m, d, err)) {
            put_back(m, bak);
            return false;
        }
        if (what) *what = "Saved " + bake_where(m) + " (" + em_summary(d) + ")";
    }
    if (what && !bak.empty()) *what += "; the old file did not read: kept as " + bak;
    if (now) *now = em_apply(b, d);
    return true;
}

// (S118, the main session: "One room in two packages that are on ..."): the packages that are on whose edits of the room the game
// lays over too - it lays every one's edit_mesh.json in the order of the mods (mods itself, then the packages by load_order.txt), a
// later one over an earlier one. A public studio: the others than the one it works in; his studio: all of them (the dev game lays
// them over RoomBake's)
std::vector<std::string> App::room_mesh_mods(const std::string& st) {
    std::vector<std::string> who;
    if (st.empty() || (set_.mods.empty() && set_.base.empty()) || (!bake_over_.empty() && !mods_named_)) return who;
    const fs::path m = mods_root(), rel = u8path("ST" + st) / kEditMeshFile;
    if (m.empty() || m.is_relative()) return who;
    const bool his = !bakes_in_mod();
    const bool in_pack = work_root() != m;
    std::error_code ec;
    if ((his || in_pack) && fs::is_regular_file(m / "rooms" / rel, ec)) who.push_back("the mods folder itself");
    if (mode_on()) {   // 13.12.2026 (S124): a game mode - the layers under it (packs.cpp mods_layers)
        for (const auto& l : mods_layers(m))
            if (l.first != m && l.first != mode_dir_ && fs::is_regular_file(l.first / "rooms" / rel, ec)) {
                const std::string d = path_u8(l.first.filename());
                const int k = packs_.find(d);
                who.push_back(k >= 0 && packs_.mods == m ? packs_.packs[(size_t)k].name : d);
            }
        return who;
    }
    for (const auto& o : pack_order(m)) {
        if (!o.second) continue;
        if (!his && in_pack && !_stricmp(o.first.c_str(), set_.work.c_str())) continue;
        if (!fs::is_regular_file(m / u8path(o.first) / "rooms" / rel, ec)) continue;
        const int k = packs_.find(o.first);
        who.push_back(k >= 0 && packs_.mods == m ? packs_.packs[(size_t)k].name : o.first);
    }
    return who;
}

std::string App::bake_where(const fs::path& f) {
    if (f.empty()) return std::string();
    const std::pair<fs::path, const char*> roots[2] = {{mods_root(), "mods"}, {bake_dir(), "RoomBake"}};
    for (const auto& r : roots) {
        if (r.first.empty() || r.first.is_relative()) continue;
        const fs::path rel = f.lexically_relative(r.first);
        if (!rel.empty() && *rel.begin() != "..") return std::string(r.second) + "\\" + path_u8(rel);
    }
    return path_u8(f);
}

std::map<std::string, std::string> App::disp_game_rules() {
    std::map<std::string, std::string> r;
    if (disp_cat_.is_array())
        for (const json& e : disp_cat_) {
            const std::string env = sval(e, "env"), st = sval(e, "status"), v = sval(e, "verdict");
            if (env.empty()) continue;
            // a number's value is the export's (the catalog does not have it)
            r[env] = v == "param" || st == "param" ? std::string() : st == "on" ? "1" : "0";
        }
    if (disp_.f && disp_.ex.ok)
        for (auto& kv : disp_.ex.rules) r[kv.first] = kv.second;
    return r;
}

// 13.11.2026 (S49): what the story does to the room's slots and groups, again when the script or the cameras change (an edit of
// the script text, of a piece, of a camera's routine) or the room is read again: the script as edited, else the disc's
const App::StoryNow& App::story_of(Loaded& L) {
    StoryNow& s = story_[L.c.file];
    const RoomEdit& E = L.ed;
    const bool room = L.c.is_room && L.c.room_block >= 0 && L.c.room_block < (int)L.c.blocks.size();
    const Bytes* blk = room ? &L.c.blocks[L.c.room_block].data : nullptr;
    const uint8_t* bp = blk ? blk->data() : nullptr;
    const size_t bn = blk ? blk->size() : 0;
    if (s.made && s.blk == bp && s.blk_n == bn && s.cams == E.cams && s.script == E.script) return s;
    std::map<uint32_t, std::string> kind = std::move(s.kind);   // (S50) read once a room
    std::string kind_file = std::move(s.kind_file);
    std::map<int64_t, std::string> at_kind = std::move(s.at_kind);
    std::map<uint32_t, std::string> gp_ev = std::move(s.gp_ev);
    std::map<uint32_t, std::set<int>> gp_ev_slots = std::move(s.gp_ev_slots);
    std::set<int> ev_show_slots = std::move(s.ev_show_slots);
    const bool kind_read = s.made;
    s = StoryNow();
    if (kind_read) {
        s.kind = std::move(kind);
        s.kind_file = std::move(kind_file);
        s.at_kind = std::move(at_kind);
        s.gp_ev = std::move(gp_ev);
        s.gp_ev_slots = std::move(gp_ev_slots);
        s.ev_show_slots = std::move(ev_show_slots);
    } else if (L.c.file) {
        // 13.11.2026 (S50): the game's kind of each group - the main session's story file of the room (RoomBake\story\STxxx.json)
        const std::string st = room_st(L.c.file->stem);
        const fs::path bd = bake_dir();
        if (!st.empty() && !bd.empty()) {
            std::ifstream in(bd / "story" / ("ST" + st + ".json"), std::ios::binary);
            if (in) try {
                    const json j = json::parse(in);
                    if (j.contains("groups") && j["groups"].is_object())
                        for (auto it = j["groups"].begin(); it != j["groups"].end(); ++it)
                            if (it.value().is_object())
                                s.kind[(uint32_t)std::stoul(it.key(), nullptr, 16) & 0x1FFFFFu] = it.value().value("kind", std::string());
                    // 13.11.2026 (S50): the file calls a group "camera" when a shot makes it, although an event may take it away
                    // later (ST201: the walkway the T-rex breaks). By each slot's ops: a shot's piece is "gone" when an event
                    // destroys the slot and makes nothing there, "swap" when an event makes there a group no shot makes; an
                    // event's piece is "event" when no shot makes its group. An event that makes a shot's group works the camera
                    auto ops_of = [](const json& v) -> const json* {
                        return v.is_object() && v.contains("ops") && v["ops"].is_array() ? &v["ops"] : nullptr;
                    };
                    auto str = [](const json& o, const char* k) { return o.value(k, std::string()); };
                    std::set<std::string> cam;
                    if (j.contains("slots") && j["slots"].is_object()) {
                        for (auto it = j["slots"].begin(); it != j["slots"].end(); ++it)
                            if (const json* ops = ops_of(it.value()))
                                for (const json& o : *ops)
                                    if (o.is_object() && str(o, "op") == "CREATE" && str(o, "kind") != "event") cam.insert(str(o, "gp"));
                        for (auto it = j["slots"].begin(); it != j["slots"].end(); ++it) {
                            const json* ops = ops_of(it.value());
                            if (!ops) continue;
                            std::set<std::string> evc;
                            bool evd = false;
                            for (const json& o : *ops)
                                if (o.is_object() && str(o, "kind") == "event") {
                                    if (str(o, "op") == "CREATE") evc.insert(str(o, "gp"));
                                    else if (str(o, "op") == "DESTROY") evd = true;
                                }
                            for (const json& o : *ops) {
                                if (!o.is_object() || str(o, "op") != "CREATE" || str(o, "at").empty()) continue;
                                const std::string g = str(o, "gp");
                                std::string w;
                                if (str(o, "kind") == "event") {
                                    if (!cam.count(g)) w = "event";
                                } else {
                                    for (const std::string& x : evc)
                                        if (x != g && !cam.count(x)) w = "swap";
                                    if (w.empty() && evd && evc.empty()) w = "gone";
                                }
                                if (w.empty()) continue;
                                s.at_kind[(int64_t)std::stoll(str(o, "at"), nullptr, 16)] = w;
                                const uint32_t gp = (uint32_t)std::stoul(g, nullptr, 16) & 0x1FFFFFu;
                                s.gp_ev.emplace(gp, w);
                                s.gp_ev_slots[gp].insert(std::stoi(it.key()));
                            }
                        }
                        // 13.11.2026 (S53): the slots an event shows (ST204: the cutscene's safe and door, every shot hides them)
                        for (auto it = j["slots"].begin(); it != j["slots"].end(); ++it)
                            if (const json* ops = ops_of(it.value()))
                                for (const json& o : *ops)
                                    if (o.is_object() && str(o, "kind") == "event" && str(o, "op") == "SHOW" && o.value("value", 0) == 1)
                                        s.ev_show_slots.insert(std::stoi(it.key()));
                    }
                    s.kind_file = "ST" + st + ".json";
                } catch (...) {
                    s.kind.clear();
                    s.at_kind.clear();
                    s.gp_ev.clear();
                    s.gp_ev_slots.clear();
                    s.ev_show_slots.clear();
                }
        }
    }
    s.made = true;
    s.blk = bp;
    s.blk_n = bn;
    s.script = E.script;
    s.cams = E.cams;
    if (!blk) {
        s.dyn.err = "not a room";
        return s;
    }
    Bytes sec;
    std::vector<int> roots;
    room_dyn_inputs(*blk, L.c.room, sec, roots);
    if (!E.script.empty()) {
        ScriptImage im;
        std::vector<ScriptAtom> atoms;
        Bytes mine;
        std::string err;
        const bool read = script_decompose(*blk, L.c.room, im, err) && script_from_text(im, E.script, atoms, err);
        if (read) script_keep_pieces(atoms);   // (S200) the player's own pieces stay, as in the game
        if (read && script_assemble(im, atoms, mine, err)) {
            sec = std::move(mine);
            s.edited = true;
        } else s.note = "The script as edited does not read (" + err + "): the disc's is read";
    }
    if (!E.cams.empty() && E.cams.size() == L.c.room.cameras.size() * sizeof(CameraRec)) {
        roots.clear();
        for (size_t i = 0; i + sizeof(CameraRec) <= E.cams.size(); i += sizeof(CameraRec)) roots.push_back(E.cams[i + 2]);
    }
    s.dyn = room_dyn(sec, roots, L.c.room.stage);
    static const char* off = std::getenv("DCME_KIND_START");
    if (!(off && *off == '0')) s.goes = room_start_goes(L.c, s.dyn);   // (S203)
    return s;
}

std::string App::kind_words(const std::string& k) {   // 13.11.2026 (S50): ui.h
    return k == "moves"    ? "moves: the script or an animation moves it"
           : k == "story"  ? "story: the story's flags show or hide it"
           : k == "swap"   ? "swap: another model takes its place"
           : k == "gone"   ? "gone: the game takes it away"
           : k == "event"  ? "event: an event of the room makes it or shows it (a cutscene's own)"
           : k == "entry"  ? "entry: what stands here as you come in depends on the story"
           : k == "item"   ? "item: Regina takes it"
           : k == "camera" ? "camera: a camera's shot makes it - static in that shot"
           : k == "static" ? "static: never changes in the game"
                           : k;
}

// 13.11.2026 (S52): ui.h - the pieces pieces_view_off leaves in by the state and the step (an item model - no group of the room);
// the Dynamic filter aside: it only takes them out of the view, they stay in the room
std::set<uint32_t> App::groups_here(Loaded& L) {
    states_fresh(L);
    const std::set<int64_t>* sh = L.ed.shown_now();
    std::set<uint32_t> out;
    for (const json& p : L.ed.pieces) {
        uint32_t gp = 0;
        if (p.value("item", false) || !hex_parse(sval(p, "group"), gp)) continue;
        if (!sh || sh->count(p.value("at", (int64_t)-1))) {
            if (!sh && only_in_scene(L, p)) continue;   // (S53) not on screen in the game outside its scene (S56: the view draws it)
            out.insert(gp & 0x1FFFFFu);
        }
    }
    return out;
}

// 13.11.2026 (S53): ui.h
bool App::only_in_scene(Loaded& L, const json& p) {
    const std::set<int64_t>* any = L.ed.shown_any();
    const int64_t at = p.value("at", (int64_t)-1);
    if (!any || p.value("item", false) || p.contains("from") || at < 0 || at >= (int64_t)kNewPieceAt || any->count(at)) return false;
    uint32_t gp = 0;
    if (hex_parse(sval(p, "group"), gp) && story_of(L).goes_at(p.value("slot", -1), gp)) return false;   // (S203) the room's start itself puts it there (ST60F's corpses)
    return kind_dynamic(piece_kind(L, p));
}

// 03.12.2026 (S102): ui.h - as the game's room model holds a place (pt_renderer.c md_steady_on), followed by the run tick by tick
// (room_vm.cpp, the end of a tick: VmSection::taken, ::built - only a group md_group_ok lets in the model, model_groups_ok: his
// Always or Force with no Never, 3 to 8000 polygons, none the script hangs on a section); md_dyn and moving pieces left to the script
bool App::scr_holds(Loaded& L, const VmState& st, int k) {
    if (k < 0 || k >= kVmSections) return false;
    const VmSection& q = st.sec[k];
    if (!q.alive || q.type != 0 || q.parent_cat != 0) return false;   // a stage routine moves it, it hangs on a section or an actor: the game's own
    const std::string w = group_dyn_word(L, q.gp);
    if (!(w.empty() || w == "swap" || w == "gone" || w == "entry" || w == "flags")) return false;   // the game changes it
    if (!q.shown && !vm_hid_by_camera(st, k) && scr_hall(L, st)) return false;   // (S202) its hall is not there
    if (!st.model || q.taken) return true;   // no model (the script does not assemble): held; the model took it from the table
    for (int j = 0; j < 3; j++)
        if (q.rest_place[j] != 0 || q.rest_turn[j] != 0) return false;   // placed: only as the model took it
    return q.built;   // at the room's zero: its group in the room build at the tick's flags
}

// 26.12.2026 (S202, the player in ST611, the T-Rex after the cart: "in the studio a piece of the wall is there together with the lift"):
// a scene hides the whole station and lets a running tunnel past in its place; the station's one piece that never moves (11A710) was
// held there by its Always (S102) - a wall going along with the cart. What a scene hides is let go while another hall stands in the
// room's place; a camera's shot that shows another part of the room holds it as before. DCME_HALL=0 (checks) - as before
bool App::scr_hall(Loaded& L, const VmState& st) {
    static const char* off = std::getenv("DCME_HALL");
    if (!scr_.tl || (off && *off == '0')) return false;
    if (scr_.hall_tick != st.tick) {
        scr_.hall_tick = st.tick;
        scr_.hall = ride_hall_taken(L.c, scr_.tl->at(0), st) >= kRideHall;
    }
    return scr_.hall;
}

// 26.12.2026 (S200): ui.h - what the script moves or turns while she is in the room (RoomDyn::moved) is dynamic, whatever the story file
// calls it: its kinds came from runs of the script that did not come to every routine (ST10D's fans "camera", ST407's "static").
// DCME_KIND_MOVED=0 (checks) - by the story file alone, as before
// 26.12.2026 (S203, the player of the big lift, ST60F: "there are corpses baked into its floor that are not there at the moment"): a piece the
// room's start puts up on some of its ways only, with nothing in its place on the others, comes and goes with the story too (the file has it
// as "entry" or, where the way hangs on the room she comes from, "static"). DCME_KIND_START=0 (checks) - as before
std::string App::piece_kind(Loaded& L, const json& p) {
    const std::string k = piece_told(L, p);
    if (k == "item" || kind_in_play(k)) return k;
    static const char* off = std::getenv("DCME_KIND_MOVED");
    if (off && *off == '0') return k;
    const StoryNow& s = story_of(L);
    const int slot = p.value("slot", -1);
    const auto m = s.dyn.moved.find(slot);
    uint32_t gp = 0;
    if (!hex_parse(sval(p, "group"), gp)) return k;
    if (m != s.dyn.moved.end() && m->second.count(gp & 0x1FFFFFu)) return "moves";
    return s.goes_at(slot, gp) ? std::string("story") : k;
}

// 13.11.2026 (S50): ui.h - the disc's commands by the story file (their group), the rest by the studio's reading of the slot
std::string App::piece_told(Loaded& L, const json& p) {
    if (p.value("item", false)) return "item";
    const StoryNow& s = story_of(L);
    const int64_t at = p.value("at", (int64_t)-1);
    uint32_t gp = 0;
    hex_parse(sval(p, "group"), gp);
    gp &= 0x1FFFFFu;
    if (at >= 0 && at < (int64_t)kNewPieceAt && !p.contains("from")) {
        auto it = s.kind.find(gp);
        const std::string k = it != s.kind.end() ? it->second : std::string();
        if (k.empty() || k == "camera" || k == "static") {   // (S50) a camera group's piece an event takes away or swaps
            auto e = s.at_kind.find(at);
            if (e != s.at_kind.end()) return e->second;
            const std::string w = piece_ev_show(L, s, p);   // (S53) or only an event shows
            if (!w.empty()) return w;
        }
        if (!k.empty()) return k;
    }
    const std::string lab = room_dyn_slot_label(s.dyn, p.value("slot", -1));
    return lab.empty() || lab == "never" || lab == "moves" ? "static" : lab == "swap" ? "swap" : lab == "flags" ? "entry" : "story";   // (S200) moves: by its group (piece_kind)
}

// 13.11.2026 (S53): ui.h. ST204: the camera routines hide slots 8 and 9 in every shot (SHOW 3 8 = 0, SHOW 3 9 = 0), event 6
// (the safe's code) shows them for its cutscene - the 3D safe 102BD0 and its door 1028EC; the story file calls them "camera"
std::string App::piece_ev_show(const Loaded& L, const StoryNow& s, const json& p) {
    const int sl = p.value("slot", -1);
    const int64_t at = p.value("at", (int64_t)-1);
    if (sl < 0 || !s.ev_show_slots.count(sl) || p.value("item", false) || p.contains("from") || at < 0 || at >= (int64_t)kNewPieceAt)
        return std::string();
    const RoomStates& st = L.ed.states;   // as the view last walked them (states_fresh)
    return !L.ed.states_ok || st.list.empty() || st.any.count(at) ? std::string() : std::string("event");
}

// 13.11.2026 (S51, the main session's 4.9 T3): the word of a group the game changes, as Mesh groups' Story column has it
// (the story file's kind, a camera group's piece an event takes or swaps, else the studio's reading); "" - static
std::string App::group_dyn_word(Loaded& L, uint32_t gp) {
    const StoryNow& s = story_of(L);
    auto gk = s.kind.find(gp);
    const std::string k = gk != s.kind.end() ? gk->second : std::string();
    if (k.empty() || k == "camera" || k == "static") {
        auto ge = s.gp_ev.find(gp);
        if (ge != s.gp_ev.end()) return ge->second;
        if (!s.ev_show_slots.empty()) for (const json& p : L.ed.pieces) {   // (S53) a piece of it only an event shows (piece_ev_show)
            uint32_t g = 0;
            if (hex_parse(sval(p, "group"), g) && (g & 0x1FFFFFu) == gp && !piece_ev_show(L, s, p).empty()) return "event";
        }
    }
    if (!k.empty()) return kind_dynamic(k) ? k : std::string();
    const std::string d = room_dyn_label(s.dyn, gp);
    return d.empty() || d == "never" ? std::string() : d;
}

uint32_t App::story_tag_color(const std::string& lab) {   // as disp_panel's dyn_col: never warn, hides / swap gold, shows / prop blue
    return lab == "never"                    ? IM_COL32(255, 158, 77, 255)
           : lab == "hides" || lab == "swap" ? IM_COL32(255, 219, 102, 255)
           : lab == "shows" || lab == "prop" ? IM_COL32(140, 204, 255, 255)
                                             : 0;
}

void App::disp_open(Loaded& L) {
    RoomEdit& E = L.ed;
    if (disp_.f != L.c.file) {
        disp_ = DispRoom();
        disp_.f = L.c.file;
        disp_.st = room_st(L.c.file->stem);
        disp_.groups = bake_groups(L.c);
        disp_kept_sync();   // 09.11.2026 (S28): no decisions of the room before (S93: none of its bake either)
        disp_sel_.clear();
        disp_sel_was_.clear();
        disp_gsel_ = 0;
        disp_twins_.clear();
        disp_off_.clear();
        disp_out_.clear();   // (S38a) the pieces taken out: this room's
        disp_out_n_ = 0;
        disp_only_ = false;
        disp_where_ = 0;   // (S186) Where of the Marks: everywhere again
        disp_shot_ = -1;
        disp_msg_.clear();
        disp_t_ = -1;
        // who draws each group as the studio knows it (the export says it better)
        if (!disp_.groups.empty()) disp_.src[disp_.groups[0].gp] = "body";
        for (const json& p : E.pieces) {
            const int gi = p.value("gi", -1);
            if (gi < 0 || gi >= (int)disp_.groups.size() || p.value("deleted", false)) continue;   // 10.11.2026 (S36): a deleted one draws nothing
            std::string& s = disp_.src[disp_.groups[gi].gp];
            if (p.value("anim", 0) != 0) s = "animated";
            else if (s.empty() || s == "script") s = p.value("placed", false) ? "placed" : "script";
        }
        for (const json& p : E.pieces) {   // 10.11.2026 (S36): a mesh no command draws now - its piece deleted or of another mesh
            const int gi = p.value("deleted", false) ? p.value("gi", -1) : p.value("was_gi", -1);
            if (gi < 0 || gi >= (int)disp_.groups.size()) continue;
            std::string& s = disp_.src[disp_.groups[gi].gp];
            if (s.empty()) s = p.value("deleted", false) ? "deleted piece" : "replaced piece";
        }
        for (const json& m : room_item_models(L.c, E.script, E.items)) {
            const int gi = m.value("gi", -1);
            if (gi >= 0 && gi < (int)disp_.groups.size()) disp_.src[disp_.groups[gi].gp] = "item";
        }
    }
    // the catalog, the export and the bake again when their files change
    const double now = ImGui::GetTime();
    if (disp_t_ < 0 || now - disp_t_ > 0.75) {
        disp_t_ = now;
        const fs::path dir = bake_dir();
        std::error_code ec;
        if (!dir.empty()) {
            const fs::path cf = dir / "rules_catalog.json";
            const auto ct = fs::last_write_time(cf, ec);
            if (!ec && ct != disp_cat_t_) {
                disp_cat_t_ = ct;
                Bytes b;
                try {
                    if (read_file(cf, b)) disp_cat_ = json::parse(b.begin(), b.end());
                } catch (...) {
                    disp_cat_ = json();
                }
            }
            const fs::path ef = dir / "export" / ("ST" + disp_.st + ".json");
            const auto et = fs::last_write_time(ef, ec);
            if (!ec && et != disp_.ex_t) {
                disp_.ex_t = et;
                read_export(ef, disp_.ex);
                disp_.kind.clear();
                for (const json& p : arr_of(disp_.ex.j, "pieces")) {
                    uint32_t gp = 0;
                    if (hex_parse(sval(p, "gp"), gp)) disp_.kind[gp] = sval(p, "kind");
                }
                for (const json& p : arr_of(disp_.ex.j, "modern")) {
                    uint32_t gp = 0;
                    if (hex_parse(sval(p, "gp"), gp) && !sval(p, "src").empty()) disp_.src[gp] = sval(p, "src");
                }
                disp_.console.clear();   // the shots the console draws each piece in (for the player to see)
                for (const json& s : arr_of(disp_.ex.j, "shots"))
                    for (const json& c : arr_of(s, "console")) {
                        uint32_t gp = 0;
                        if (!hex_parse(sval(c, "gp"), gp)) continue;
                        std::string& t = disp_.console[gp];
                        const std::string n = std::to_string(ival(s, "shot", ival(s, "rec", -1)));
                        if ((", " + t + ",").find(", " + n + ",") == std::string::npos) t += (t.empty() ? "" : ", ") + n;
                    }
                disp_dec_sync();   // 09.11.2026 (S28): the rules' counts, with the calculation's decisions
            } else if (ec && disp_.ex_t != fs::file_time_type{}) {
                disp_.ex = RoomExport();
                disp_.ex_t = {};
                disp_dec_sync();
            }
        }
        // 10.12.2026 (S118): the room's bake as the game lays it - his studio: RoomBake's; a public one: the base (his bake in the
        // game) with the edits of the package it works in over it. Another file under it (a Save, another package, another game) -
        // read again
        const std::string bk = room_bake_key(disp_.st);
        if (bk != disp_.file_p) {
            disp_.file_p = bk;
            json f;
            std::string err;
            bool of_mod = false;
            std::string bw;
            const bool had = disp_.file.is_object();
            if (room_bake_doc(disp_.st, f, &err, &of_mod, &bw)) {
                disp_.file = std::move(f);
                disp_.places_due = true;   // (S81) checked against the script built, below
            } else disp_.file = json();
            disp_.file_mod = of_mod;
            disp_.file_base = bw;
            disp_.err = err;
            if (had || disp_.file.is_object() || !disp_kept_dec_.empty()) disp_kept_sync();   // 30.11.2026 (S93): the decisions of the calculation's rules it holds
        }
    }
    // 21.11.2026 (S81): a bake read - checked against the script the build makes (not while a build of the package runs - after
    // it, bake_places_built names them). 09.12.2026 (S115): only checked, opening writes nothing (bake_places_check)
    if (disp_.places_due && !job_) {
        disp_.places_due = false;
        std::string m;
        bake_places_check(L, m);
        if (!m.empty()) disp_msg_ = "Edit Mesh: " + m;
    }
    if (!E.disp_on) {   // the player's work on the room: the bake read back, else a new one
        E.disp_on = true;
        E.disp = disp_.file.is_object() ? bake_doc_of_file(disp_.file) : bake_doc_new();
        E.disp_saved = E.disp;
        // reading it is no step of the history: the states recorded before had this display too
        auto fill = [&](EditSnap& s) { if (s.disp.is_null()) s.disp = E.disp; };
        fill(E.hist_now);
        fill(E.saved);
        for (EditSnap& s : E.undo) fill(s);
        for (EditSnap& s : E.redo) fill(s);
    }
    if (!E.disp.is_object()) E.disp = bake_doc_new();
}

int App::disp_rec_of(Loaded& L, int cam) { return rec_of(disp_.ex, L.c, cam); }
// 06.12.2026 (S105): the export's numbers of all the records of the camera of the studio's record cam - the same view, level, target,
// eye and projection (pt_renderer.c g4_oc_of_rec_m), by the number (the bake's order)
std::vector<int> App::cam_recs(Loaded& L, int cam) {
    std::vector<int> v;
    if (cam < 0) return v;
    const std::vector<CameraRec> cams = cams_now(L.c);
    if (cam >= (int)cams.size()) {
        const int r = disp_rec_of(L, cam);
        if (r >= 0) v.push_back(r);
        return v;
    }
    for (int k = 0; k < (int)cams.size(); k++) {
        if (k != cam && !same_cam(cams[k], cams[cam])) continue;
        const int r = disp_rec_of(L, k);
        if (r >= 0 && std::find(v.begin(), v.end(), r) == v.end()) v.push_back(r);
    }
    std::sort(v.begin(), v.end());
    return v;
}

// 03.12.2026 (S103, the player in ST105's camera 4: "why is this slab in front of the camera not in the studio... in the game it is
// not hidden... the studio must show everything exactly as the game now: the static whole, without the loading of polygons"): the
// game draws a baked room on a room camera in Original as in Modern since 20.11 (pt_renderer.c DC_ORIG_BAKE_AS_MODERN; the Save bakes
// every group of the room) - none of the console's rules (the depth H/2, the view, the screen, the size) or its set; only the
// bake's keys (orig_cut's depth and radius when set, the cut shape, Hide and Draw here, the marks). 06.12.2026 (S106): its back
// faces one-sided again, baked or not (DC_CUT_ORIG_ONESIDED; the backs of Modern of 03.12 gone, the views cull them whatever this
// says). Not in a cutscene or a shot of the script's camera (the console's rules there, as before); with Ask the game on and With the
// bake off the game's answer is of no bake - the console's rules, as before (not in Page through: no answer there, the box not shown)
bool App::orig_baked_play() const {
    if (!scr_on_) return !calc_on_ || calc_bake_;
    const int s = scr_shot_of(scr_tick_);
    return s >= 0 && s < (int)scr_.shots.size() && !scr_.shots[s].scripted && scr_scene_id_now().empty();
}

// 15.12.2026 (S140, the player 15.12 with shots of the two sections: "I do not understand what they are for, never opened them";
// then "yes, remove these sections, nothing extra in the studio"): What the game does is not on Edit Mesh, nor the line of the
// rules' decisions; the game's calculation is off (calc_on_: no copy of the game asked in the background), Save keeps the decisions
// the room's bake holds (S93). Shown for the checks only: a probe that turns the calculation on, DCME_DEV_PANELS=1.
// 22.12.2026 (S183, the player: "what to remove? ... rules ... yes"): no Rules of the game and no "Its rules" of the Cut at all - no
// room of his has a rule of its own; a bake or a mod that has them (rules_set) keeps them, the game takes them as before
bool App::dev_panels() const { return calc_on_ || std::getenv("DCME_DEV_PANELS") != nullptr; }

// 03.12.2026 (S103, the review): the game's camera clips every triangle at H/2 of its shot (pt_renderer.c rr_znear, in Original and
// the cutscenes) - the near plane of a view through camera cam (mm)
float App::game_near_mm(Loaded& L, int cam) {
    return cam < 0 ? 0.0f : 0.5f * (float)shot_h(disp_.ex, disp_rec_of(L, cam));
}

void App::disp_look(Loaded& L, int cam) {
    const std::vector<CameraRec> cams = cams_now(L.c);
    if (cam < 0 || cam >= (int)cams.size()) return;
    const uint8_t* p = cams[cam].raw;
    float eye[3] = {(float)s16(p + 52), (float)s16(p + 54), (float)s16(p + 56)};
    float tgt[3] = {(float)s16(p + 44), (float)s16(p + 46), (float)s16(p + 48)};
    // 02.12.2026 (S97): a moving one with Regina at the middle of its zones, as the Cameras page and the view's corner show it
    float at[3];
    const bool moving = cam_kind(p) != CAMK_FIXED && room_cam_at(L.c, cam, nullptr, eye, tgt, at);
    look_game(eye, tgt);   // 02.12.2026 (S98): on Edit Mesh the left view's, the studio's view stays where it is
    scene_free_ = false;   // (the left view turned by the mouse: the camera picked is its view again)
    view_cam_ = cam;
    view_regina_ = false;
    view_cam_reg_on_ = moving;   // her mark there
    if (moving) memcpy(view_cam_reg_, at, sizeof view_cam_reg_);
    view_walk_ = false;   // the keys start her at its spot again
    cam_play_ = false;
}

// 02.12.2026 (S97): the camera of Original's cut - the shot's; in Page through the room's camera of the shot at the tick (a shot
// of the script's camera: none, its cut shape is the scene's); -1: none (Modern)
int App::disp_cut_cam(Loaded& L) {
    if (disp_mode_ != 0 || disp_shot_ < 0) return -1;
    if (scr_on_ && scr_.tl && scr_.f == L.c.file) {
        const int s = scr_shot_of(scr_tick_);
        return s >= 0 && !scr_.shots[s].scripted ? scr_.shots[s].rec : -1;
    }
    return disp_shot_;
}

// its eye and target now: a fixed one - its record's; in Page through the run's at the tick (a moving one after Regina where the run
// has her); walked by the keys or played through it - the view's; looked through - with her mark; else where its view shows her (the
// middle of its zones)
bool App::disp_cam_now(Loaded& L, int cam, float e[3], float t[3]) {
    const std::vector<CameraRec> cams = cams_now(L.c);
    // 29.12.2026 (S205): walked through it by the keys - on its way over (cams_glide_) where it is, a fixed one of type 34 or 35 with
    // its target as far as she took it
    const bool walked = view_cam_ == cam && view_walk_ && cams_reg_cam_ok_ && cams_reg_cam_rec_ == cam && cams_reg_f_ == L.c.file;
    // (the review) a fixed one: its record's wherever she is - the view's may be off it (look_from keeps the pitch off the vertical)
    if (cam >= 0 && cam < (int)cams.size() && cam_kind(cams[cam].raw) == CAMK_FIXED && !(walked && cams_glide_.on)) {
        const uint8_t* p = cams[cam].raw;
        for (int k = 0; k < 3; k++) e[k] = (float)s16(p + 52 + k * 2), t[k] = (float)s16(p + 44 + k * 2) + (walked ? cams_reg_off_[k] : 0.0f);
        return e[0] != t[0] || e[1] != t[1] || e[2] != t[2];
    }
    if (scr_on_ && scr_.tl && scr_.f == L.c.file)
        if (const VmState* st = scr_state(scr_tick_))
            if (!st->cam.scripted && st->cam.rec == cam && scr_room_cam(L, *st, e, t)) return true;
    if (walked) {
        memcpy(e, cams_reg_cam_, 3 * sizeof(float));
        memcpy(t, cams_reg_cam_ + 3, 3 * sizeof(float));
        return true;
    }
    if (view_cam_ == cam && view_cam_reg_on_ && room_cam_at(L.c, cam, view_cam_reg_, e, t)) return true;
    return room_cam_at(L.c, cam, nullptr, e, t);
}

// each frame before the view's key: the cut's camera where it is now - the view is built again when it moved (on the move 10 times a
// second, where it stopped at once; in Page through each tick, as its key)
void App::disp_cut_live(Loaded& L) {
    const int cc = disp_cut_cam(L);
    float e[6];
    if (cc < 0 || !disp_cam_now(L, cc, e, e + 3)) {
        disp_cut_ok_ = false;
        disp_cut_of_ = -1;
        return;
    }
    const bool moving = memcmp(e, disp_cut_prev_, sizeof e) != 0;
    memcpy(disp_cut_prev_, e, sizeof e);
    const bool same = disp_cut_ok_ && disp_cut_of_ == cc && disp_cut_f_ == L.c.file;
    if (same && memcmp(e, disp_cut_e_, sizeof e) == 0) return;
    const double now = ImGui::GetTime();
    if (same && moving && !scr_on_ && now - disp_cut_t_ < 0.1) return;
    memcpy(disp_cut_e_, e, sizeof e);
    disp_cut_ok_ = true;
    disp_cut_of_ = cc;
    disp_cut_f_ = L.c.file;
    disp_cut_t_ = now;
}

// 4.6: the copy of the game, the saves of the room, the view's request and its answer, the sweep's answers as they come
// 08.11.2026: the bake for the calculation With the bake - as Save writes it (disp_save_room into a stage file), then in
// calc/bake/<FNV of it without its time> as ST<room>.json: one folder per content, written once (a calculation running reads
// it); the 12 newest folders stay
void App::calc_bake_make(Loaded& L) {
    calc_bake_dir_.clear();
    calc_bake_err_.clear();
    std::error_code ec;
    const fs::path root = calc_home() / "bake", stage = root / "stage.json";
    fs::create_directories(root, ec);
    std::string err;
    json f;
    if (!disp_save_room(L, err, stage) || !bake_read(stage, f, err)) {
        calc_bake_err_ = err.empty() ? std::string("the bake was not made") : err;
        return;
    }
    f.erase("made");
    const std::string body = f.dump();
    const fs::path d = root / strfmt("%08X", fnv1a32((const uint8_t*)body.data(), body.size()));
    const fs::path to = d / ("ST" + disp_.st + ".json");
    if (!fs::is_regular_file(to, ec)) {
        fs::create_directories(d, ec);
        const fs::path tmp = d / "part.tmp";
        ec.clear();
        fs::copy_file(stage, tmp, fs::copy_options::overwrite_existing, ec);
        if (!ec) fs::rename(tmp, to, ec);
        if (ec) {
            calc_bake_err_ = "cannot write it for the game: " + ec.message();
            return;
        }
    }
    calc_bake_dir_ = d;
    std::vector<std::pair<fs::file_time_type, fs::path>> all;
    for (const auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory(ec)) all.push_back({fs::last_write_time(e.path(), ec), e.path()});
    if (all.size() > 12) {
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 12; i < all.size(); i++)
            if (all[i].second != d) fs::remove_all(all[i].second, ec);
    }
}

void App::calc_tick(Loaded& L) {
    const double now = ImGui::GetTime();
    const fs::path dir = bake_dir();
    if (calc_t_ < 0 || now - calc_t_ > 2.0 || dir != calc_root_ || calc_saves_st_ != disp_.st) {
        calc_t_ = now;
        const CalcSetup cs = calc_setup(dir);
        if (dir != calc_root_ || cs.stamp != calc_stamp_ || cs.ok != calc_.setup().ok || cs.err != calc_.setup().err) {
            calc_root_ = dir;
            calc_stamp_ = cs.stamp;
            calc_.setup(cs, calc_home());
            calc_sig_.clear();   // asked again of the new copy
        }
        if (calc_saves_st_ != disp_.st) {   // another room: the answers of the one before are not this one's
            calc_ans_.reset();
            calc_ans_key_.clear();
            calc_key_.clear();
            calc_base_key_.clear();
            calc_act_.clear();
            calc_sweep_base_.clear();
            calc_mine_key_.clear();
            calc_mine_hid_.clear();
            calc_mine_shown_.clear();
            calc_.drop_sweep();
            calc_sig_.clear();
            calc_pick_.clear();
        }
        calc_saves_ = calc_.setup().ok ? calc_saves(calc_.setup(), disp_.st) : std::vector<CalcSave>();
        calc_saves_st_ = disp_.st;
    }
    calc_dec_tick(L);   // 09.11.2026 (S28): the rules' decisions of a room with none in its export
    if (!calc_on_ || calc_saves_.empty()) return;
    const CalcSave* sv = &calc_saves_[0];   // the chosen save while it is there, else the newest
    for (const CalcSave& c : calc_saves_)
        if (path_u8(c.path) == calc_pick_) sv = &c;
    // the view's request: the save, the mode, the rules set here; asked again when one of them changes and each second (the
    // player may save again)
    const json& D = L.ed.disp;
    std::map<std::string, std::string> env;
    if (D.contains("rules") && D["rules"].is_object())
        for (auto& kv : D["rules"].items())
            if (kv.value().is_string()) env[kv.key()] = kv.value().get<std::string>();
    // 08.11.2026: With the bake - the room as Save would bake it now (the player's marks, moves and pieces, not saved yet too),
    // in a folder of its own by its content; the game's calculation takes it with DC_ROOM_BAKE_CALC=1 (no check against the
    // export: DC_ROOM_BAKE_FRESH=0). Made again at most twice a second while the doc changes (a drag)
    if (calc_bake_ && now - calc_bake_t_ > 0.5) {
        calc_bake_t_ = now;
        const std::string bs = disp_.st + "|" + (disp_.ex.ok ? disp_.ex.fnv : std::string("-")) + "|" +
                               calc_dec_key() + "|" + D.dump();   // S28: the calculation's decisions too (S93: the bake's kept ones)
        if (bs != calc_bake_sig_) {
            calc_bake_sig_ = bs;
            calc_bake_make(L);
        }
    }
    const bool with_bake = calc_bake_ && !calc_bake_dir_.empty();
    if (with_bake) {
        env["DC_ROOM_BAKE_CALC"] = "1";
        env["DC_ROOM_BAKE_DIR"] = path_u8(calc_bake_dir_);
        env["DC_ROOM_BAKE_FRESH"] = "0";
    }
    const std::string mode = disp_mode_ == 0 ? "orig" : "modern";
    std::string sig = path_u8(sv->path) + "|" + mode + "|";
    for (auto& kv : env) sig += kv.first + "=" + kv.second + ";";
    if (sig != calc_sig_ || now - calc_sig_t_ > 1.0) {
        calc_sig_ = sig;
        calc_sig_t_ = now;
        calc_req_ = CalcRequest();
        calc_req_.save = sv->path;
        calc_req_.mode = mode;
        calc_req_.env = env;
        calc_key_ = calc_.ask(calc_req_, RoomCalc::VIEW);
        if (env.empty() || with_bake) calc_base_key_ = calc_key_;   // with the bake: no comparison of the rules (the bake is the result)
        else {
            CalcRequest b = calc_req_;
            b.env.clear();
            calc_base_key_ = calc_.ask(b, RoomCalc::BASE);
        }
    }
    if (auto a = calc_.get(calc_key_)) {
        calc_ans_ = a;
        calc_ans_key_ = calc_key_;
    } else if (calc_ans_ && (calc_ans_->save != path_u8(sv->path) || calc_ans_->mode != mode)) {
        calc_ans_.reset();   // the last answer is of another save or mode: none until this one's comes
        calc_ans_key_.clear();
    }
    // the rules set here against the game's own
    if (calc_base_key_ != calc_key_) {
        const std::string mk = calc_key_ + "#" + calc_base_key_;
        if (mk != calc_mine_key_) {
            const auto B = calc_.get(calc_base_key_), V = calc_.get(calc_key_);
            if (B && V && B->ok && V->ok) {
                calc_diff(*V, *B, calc_mine_hid_, calc_mine_shown_);
                calc_mine_key_ = mk;
            }
        }
    } else if (!calc_mine_key_.empty()) {
        calc_mine_key_.clear();
        calc_mine_hid_.clear();
        calc_mine_shown_.clear();
    }
    // the sweep: what turning each rule on does here, as its answers come
    if (calc_.done_n() != calc_sweep_seen_ && !calc_act_.empty()) {
        calc_sweep_seen_ = calc_.done_n();
        const auto V = calc_.get(calc_sweep_base_);
        for (auto& kv : calc_act_) {
            CalcAct& r = kv.second;
            if (r.done) continue;
            const auto F = calc_.get(r.key);
            if (!F || !V) continue;
            r.done = true;
            if (!F->ok || !V->ok) {
                r.failed = true;
                continue;
            }
            calc_diff(r.flip_on ? *F : *V, r.flip_on ? *V : *F, r.hid, r.shown);
        }
    }
}

// 09.11.2026 (S28, the player's (a) "the calculation on saves"; ui.h calc_dec_*): the rules' decisions of the room when its
// export has none - each of its newest 10 saves asked in Original and Modern with the rules set here (DECIDE: after the view's
// and the base's, before the sweep); when every answer came, calc_decisions makes them as zf_decisions.py would. Asked again
// every 2 s (a new save, a rule set here): the ones made before stay until the new ones are made
void App::calc_dec_tick(Loaded& L) {
    const bool want = calc_on_ && calc_.setup().ok && !calc_saves_.empty() && !disp_ex_dec_ && !disp_.st.empty();
    if (!want) {
        if (!calc_dec_ask_.empty() || !calc_dec_sig_.empty() || !calc_dec_st_.empty()) {
            calc_.drop_decide();
            calc_dec_ask_.clear();
            calc_dec_sig_.clear();
            calc_dec_st_.clear();
            calc_dec_.clear();
            calc_dec_fnv_.clear();
            calc_dec_took_.clear();
            calc_dec_ready_ = false;
            calc_dec_got_ = calc_dec_none_ = calc_dec_saves_ = 0;
            disp_dec_sync();
        }
        return;
    }
    const double now = ImGui::GetTime();
    if (calc_dec_t_ < 0 || now - calc_dec_t_ > 2.0 || calc_dec_st_ != disp_.st || calc_dec_ask_.empty()) {
        calc_dec_t_ = now;
        std::map<std::string, std::string> env;   // the rules set here, as the view's request has them
        const json& D = L.ed.disp;
        if (D.contains("rules") && D["rules"].is_object())
            for (auto& kv : D["rules"].items())
                if (kv.value().is_string()) env[kv.key()] = kv.value().get<std::string>();
        std::vector<CalcRequest> qs;
        std::vector<CalcDecAsk> ask;
        std::string sig = disp_.st + "\n";
        for (size_t i = 0; i < calc_saves_.size() && i < 10; i++)
            for (int m = 0; m < 2; m++) {
                CalcRequest q;
                q.save = calc_saves_[i].path;
                q.mode = m ? "modern" : "orig";
                q.env = env;
                CalcDecAsk a;
                a.key = calc_.key(q);
                a.label = calc_saves_[i].label;
                a.path = path_u8(calc_saves_[i].path);
                a.modern = m == 1;
                sig += a.key + "\n";
                qs.push_back(q);
                ask.push_back(a);
            }
        if (calc_dec_st_ != disp_.st) {   // another room: none of the one before
            calc_dec_.clear();
            calc_dec_fnv_.clear();
            calc_dec_took_.clear();
            calc_dec_saves_ = 0;
            calc_dec_st_ = disp_.st;
            disp_dec_sync();
        }
        if (sig != calc_dec_sig_) {
            calc_.drop_decide();   // what the asks before still wait for
            calc_dec_sig_ = sig;
            calc_dec_ask_ = ask;
            calc_dec_ready_ = false;
            calc_dec_seen_ = -1;
            calc_dec_got_ = calc_dec_none_ = 0;
        }
        for (const CalcRequest& q : qs) calc_.ask(q, RoomCalc::DECIDE);   // nothing asked twice; an answer the cache let go - again
    }
    if (calc_dec_ready_ || calc_.done_n() == calc_dec_seen_) return;
    calc_dec_seen_ = calc_.done_n();
    // an answer of another room (the game went on through a door in its frames) is not this room's (zf_decisions.py: the
    // answer's room); without the game's numbers of the rooms all are taken
    const auto ri = calc_.setup().room_index.find(disp_.st);
    const int idx = ri == calc_.setup().room_index.end() ? -1 : ri->second;
    auto other = [idx](const CalcAnswer& r) { return idx >= 0 && !r.polys.empty() && r.room != idx; };
    std::vector<std::shared_ptr<const CalcAnswer>> got;
    std::vector<CalcDecIn> in;
    int none = 0;
    bool all = true;
    for (const CalcDecAsk& a : calc_dec_ask_) {
        auto r = calc_.get(a.key);
        if (!r) {
            all = false;
            continue;
        }
        if (r->polys.empty() || other(*r)) none++;
        else in.push_back({r.get(), a.modern});
        got.push_back(std::move(r));
    }
    calc_dec_got_ = (int)got.size();
    calc_dec_none_ = none;
    if (!all) return;
    calc_dec_ = calc_decisions(in);
    calc_dec_fnv_ = calc_dec_fnv(calc_dec_);
    calc_dec_took_.clear();
    calc_dec_saves_ = 0;
    for (size_t i = 0; i + 1 < calc_dec_ask_.size(); i += 2) {   // a line a save: its shots in Original and Modern
        std::string s = calc_dec_ask_[i].label + ":";
        bool drawn = false;
        for (size_t m = 0; m < 2; m++) {
            const CalcAnswer& r = *got[i + m];
            s += m ? ", Modern " : " Original ";
            if (r.polys.empty()) s += "none (" + (r.err.empty() ? std::string("no polygons") : r.err) + ")";
            else if (other(r)) s += strfmt("none (the game drew another room, %d)", r.room);
            else {
                s += r.shot >= 0 ? strfmt("shot %d", r.shot) : std::string("drawn");
                drawn = true;
            }
        }
        calc_dec_saves_ += drawn;
        calc_dec_took_.push_back(s);
    }
    calc_dec_ready_ = true;
    disp_dec_sync();
}

bool App::calc_dec_used() const {
    return calc_on_ && !disp_ex_dec_ && !calc_dec_st_.empty() && calc_dec_st_ == disp_.st && !calc_dec_fnv_.empty();
}

// 30.11.2026 (S93): the calculation's own decisions of the room - made on a save the game drew it from (from none: it had
// nothing to decide by, which is not "nothing to decide")
bool App::calc_dec_live() const { return calc_dec_used() && calc_dec_saves_ > 0; }

bool App::calc_dec_kept() const { return !disp_ex_dec_ && !calc_dec_live() && !disp_kept_dec_.empty(); }

std::string App::calc_dec_key() const {
    return calc_dec_live() ? calc_dec_fnv_ : calc_dec_kept() ? "kept " + disp_kept_fnv_ : std::string("-");
}

// 30.11.2026 (S93): the decisions of the calculation's rules a bake holds - its marks "from" one of them (calc_dec_rule) and the
// ones its "calc_decisions" holds back ("held": a Save did not bake them, bake_held) - back as decisions (as bake_file wrote them:
// mark_of_act back - hide to drop, side_only to side; modes, shots and value as written), of the groups the disc has as the bake
// had them (a group that differs now - none of it); cd - its "calc_decisions" (null - none)
static void bake_kept_dec(const json& file, const std::vector<BakeGroup>& g, std::vector<ExpDecision>& dec, json& cd) {
    dec.clear();
    cd = json();
    if (!file.is_object() || !file.contains("groups") || !file["groups"].is_object()) return;
    const json& gs = file["groups"];
    std::set<uint32_t> same;
    for (const BakeGroup& x : g) {
        const std::string k = hex_up(x.gp, 6);
        uint32_t sig = 0;
        if (gs.contains(k) && hex_parse(sval(gs[k], "sig"), sig) && sig == x.sig) same.insert(x.gp);
    }
    auto take = [&](const json& m) {
        const std::string rule = sval(m, "from"), mk = sval(m, "mark");
        ExpDecision d;
        if (!calc_dec_rule(rule) || mk.empty() || !poly_from(m, d.k) || !same.count(d.k.gp)) return;
        d.rule = rule;
        d.act = mk == "hide" ? "drop" : mk == "side_only" ? "side" : mk;
        d.modes = sval(m, "modes").empty() ? std::string("both") : sval(m, "modes");
        for (const json& s : arr_of(m, "shots"))
            if (s.is_number_integer()) d.shots.push_back(s.get<int>());
        d.value = m.contains("value") && m["value"].is_number() ? m["value"].get<double>() : 0;
        dec.push_back(d);
    };
    for (const json& m : arr_of(file, "marks")) take(m);
    const json* cb = file.contains("calc_decisions") && file["calc_decisions"].is_object() ? &file["calc_decisions"] : nullptr;
    if (cb)
        for (const json& m : arr_of(*cb, "held")) take(m);
    if (!dec.empty() && cb) cd = *cb;
}

// 30.11.2026 (S93, the review: a rule set off, a Save, the rule on again - its decisions were gone): the calculation's decisions
// (c) this Save did not bake - a rule set off here, a polygon (or group) the player marked, his "home" under a move, a piece of a
// higher layer over it (bake_layers) - go into "calc_decisions" as "held" (marks as bake_file makes them), so the bake keeps every
// one: undone, the next Save bakes it again, as with the calculation's own. kept - the bake's block when these are its kept ones
// (that block again, n of them now; none - one made while some are held), null - the calculation's own (their block is made)
static void bake_held(json& f, const std::vector<ExpDecision>& c, const json* kept) {
    std::set<std::string> baked, seen;
    for (const json& m : arr_of(f, "marks")) {
        if (!calc_dec_rule(sval(m, "from"))) continue;
        json x = m;
        x.erase("move");   // bake_moves' of its value
        baked.insert(x.dump());
    }
    json held = json::array();
    for (const ExpDecision& d : c) {
        if (!calc_dec_rule(d.rule)) continue;
        json m = poly_json(d.k);
        m["mark"] = mark_of_act(d.act);
        m["modes"] = d.modes.empty() ? std::string("both") : d.modes;
        m["shots"] = d.shots;
        if (d.value != 0) m["value"] = d.value;
        m["from"] = d.rule;
        const std::string s = m.dump();
        if (!baked.count(s) && seen.insert(s).second) held.push_back(m);
    }
    if (kept) {
        if (held.empty() && (baked.empty() || !kept->is_object())) return;
        f["calc_decisions"] = kept->is_object() ? *kept : json{{"by", "DinoCrisisME Studio"}};
        f["calc_decisions"]["n"] = (int)c.size();
    }
    if (!f.contains("calc_decisions") || !f["calc_decisions"].is_object()) return;
    f["calc_decisions"].erase("held");
    if (!held.empty()) f["calc_decisions"]["held"] = held;
}

void App::disp_kept_sync() {
    bake_kept_dec(disp_.file, disp_.groups, disp_kept_dec_, disp_kept_cd_);
    disp_kept_fnv_ = disp_kept_dec_.empty() ? std::string() : calc_dec_fnv(disp_kept_dec_);
    disp_dec_sync();
}

void App::disp_dec_sync() {
    disp_ex_dec_ = calc_dec_has(disp_.ex.dec);
    disp_dec_ = disp_.ex.dec;
    if (calc_dec_live()) disp_dec_.insert(disp_dec_.end(), calc_dec_.begin(), calc_dec_.end());
    else if (calc_dec_kept()) disp_dec_.insert(disp_dec_.end(), disp_kept_dec_.begin(), disp_kept_dec_.end());   // (S93) the bake's
    disp_rule_n_.clear();
    for (const ExpDecision& d : disp_dec_) {
        auto& r = disp_rule_n_[d.rule];
        r.first++;
        if (r.second.empty()) r.second = d.act;
    }
}

const CalcAnswer* App::calc_fit(Loaded& L, std::string* why) {
    const CalcAnswer* a = calc_ans_ && calc_ans_->ok ? calc_ans_.get() : nullptr;
    if (!a) return nullptr;
    if (a->mode != (disp_mode_ == 0 ? "orig" : "modern")) {
        if (why) *why = "asked in the other mode";
        return nullptr;
    }
    // Original: the set and the cut are the camera's - only through the camera it was asked with (the save's)
    if (disp_mode_ == 0 && (disp_shot_ < 0 || disp_rec_of(L, disp_shot_) != a->record)) {
        if (why) *why = strfmt("asked through camera %d, the save's", a->shot);
        return nullptr;
    }
    return a;
}

void App::calc_sweep(const std::map<std::string, std::string>& game) {
    calc_.drop_sweep();
    calc_act_.clear();
    calc_sweep_base_ = calc_key_;
    calc_sweep_seen_ = -1;
    if (!disp_cat_.is_array() || calc_key_.empty()) return;
    for (const json& e : disp_cat_) {   // the switches of the rules of rooms (no numbers, nothing of debugging)
        const std::string env = sval(e, "env"), v = sval(e, "verdict"), st = sval(e, "status"), sc = sval(e, "scope");
        if (env.empty() || sc == "debug" || !(v == "main" || v == "unique" || v == "heuristic")) continue;
        if (sc != "room_list" && st == "param") continue;
        if (!kRuleCats[rule_cat_ix(e)].sweep) continue;   // not about the level's geometry, not needed
        const auto it = calc_req_.env.find(env);
        const std::string cur = it != calc_req_.env.end() ? it->second : game.count(env) ? game.at(env) : std::string();
        const bool on = rule_on(cur);
        if (sc == "room_list" && !on) continue;   // a list of rooms: only turned off (what it lists is the game's)
        CalcRequest f = calc_req_;
        f.env[env] = on ? "0" : "1";
        CalcAct& r = calc_act_[env];
        r.flip_on = !on;
        r.key = calc_.ask(f, RoomCalc::SWEEP);
    }
}

// --disp-probe (checks): the game's answer for the view, through the save's camera in Original, what the view leaves out, the
// sweep - written to <probe>.calc.txt
void App::calc_probe(Loaded& L) {
    const double now = ImGui::GetTime();
    auto line = [&](const std::string& t) { calc_probe_log_ += t + "\n"; };
    auto finish = [&](const char* how) {
        line(std::string("end ") + how);
        FILE* t = fopen((disp_probe_ + ".calc.txt").c_str(), "w");
        if (t) {
            fputs(calc_probe_log_.c_str(), t);
            fclose(t);
        }
        calc_probe_ = 2;
    };
    if (calc_probe_step_ == 0) {
        calc_probe_t_ = now;
        calc_probe_step_ = 1;
        const CalcSetup& cs = calc_.setup();
        line("setup " + (cs.ok ? std::string("ok") : "FAILED " + cs.err) + " | " + cs.note);
        line(strfmt("saves %d", (int)calc_saves_.size()));
        for (const CalcSave& c : calc_saves_) line("  " + c.label + "  " + path_u8(c.path));
        if (!cs.ok || calc_saves_.empty()) {
            finish("no calculation");
            return;
        }
    }
    if (now - calc_probe_t_ > 300) {
        finish("timeout");
        return;
    }
    if (calc_probe_step_ == 1) {   // the view's answer
        if (!calc_ans_ || calc_ans_key_ != calc_key_) return;
        const CalcAnswer& a = *calc_ans_;
        line(strfmt("answer %s mode %s room %d record %d shot %d polys %d drawn %d (%d tris) stable %d from %d, %.2f s, err '%s', save %s",
                    a.ok ? "ok" : "FAILED", a.mode.c_str(), a.room, a.record, a.shot, a.polys_n, a.drawn_polys, a.drawn_tris, (int)a.stable,
                    a.stable_from, a.seconds, a.err.c_str(), a.save.c_str()));
        if (!a.ok) {
            finish("the game did not answer");
            return;
        }
        std::string why;
        if (!calc_fit(L, &why)) {   // Original through another camera: through the save's
            line("fit no: " + why);
            const std::vector<CameraRec> cams = cams_now(L.c);
            for (int k = 0; k < (int)cams.size(); k++)
                if (disp_rec_of(L, k) == a.record) {
                    line(strfmt("look through camera index %d (camera %d)", k, cams[k].raw[2]));
                    disp_shot_ = k;
                    disp_look(L, k);
                    break;
                }
        }
        calc_probe_step_ = 2;
        return;
    }
    if (calc_probe_step_ == 2) {   // the view with it
        std::string why;
        const CalcAnswer* f = calc_fit(L, &why);
        if (!f || disp_key_ != disp_view_key(L)) {
            if (!f && now - calc_probe_t_ > 60) {
                line("fit no: " + why);
                finish("no fit");
            }
            return;
        }
        line(strfmt("fit yes: mode %d shot %d rec %d; view tris all %d drawn %d hidden %d cut %d; room polys %d, the game draws %d, not in its walk %d, "
                    "the save at another moment %d (groups %d)",
                    disp_mode_, disp_shot_, disp_rec_of(L, disp_shot_), (int)disp_all_.size(), (int)disp_vis_.size(), (int)disp_hidden_.size(),
                    (int)disp_cutv_.size(), calc_room_n_, calc_drawn_n_, (int)calc_walk_out_.size(), (int)calc_moment_.size(),
                    (int)calc_moment_gp_.size()));
        int n[kCalcWhyN] = {};
        for (const CalcPoly& p : f->polys)
            for (int w = 0; w < kCalcWhyN; w++) n[w] += p.drop[w] ? 1 : 0;
        std::string t = "why:";
        for (int w = 0; w < kCalcWhyN; w++)
            if (n[w]) t += strfmt(" %s %d", kCalcWhy[w], n[w]);
        line(t);
        int cls[5] = {0, 0, 0, 0, 0};
        std::set<PolyKey> seen;
        for (const PolyKey& k : disp_all_keys_)
            if (k.tq && !piece_copy_key(k.gp) && seen.insert(k).second) cls[calc_class(*f, k)]++;   // (S104) not a copy's
        int known = 0;
        for (const CalcPoly& p : f->polys) known += seen.count(p.k) > 0;
        line(strfmt("room classes: drawn %d rule %d cut %d back %d walk %d; answer polys the studio has %d of %d", cls[G_DRAWN], cls[G_RULE],
                    cls[G_CUT], cls[G_BACK], cls[G_WALK], known, (int)f->polys.size()));
        calc_sweep(disp_game_rules());
        {
            int per[kRuleCatN] = {};
            for (const json& e : disp_cat_)
                if (calc_act_.count(sval(e, "env"))) per[rule_cat_ix(e)]++;
            std::string t;
            for (int i = 0; i < kRuleCatN; i++)
                if (per[i]) t += strfmt(", %s %d", kRuleCats[i].key, per[i]);
            line(strfmt("sweep asked %d rules%s", (int)calc_act_.size(), t.c_str()));
        }
        calc_probe_step_ = 3;
        return;
    }
    if (calc_probe_step_ == 3) {   // the sweep
        int done = 0;
        for (auto& kv : calc_act_) done += kv.second.done ? 1 : 0;
        if (done < (int)calc_act_.size()) return;
        int failed = 0, acting = 0;
        std::vector<std::pair<int, std::string>> rows;
        for (auto& kv : calc_act_) {
            failed += kv.second.failed ? 1 : 0;
            if (kv.second.failed) rows.push_back({100000, strfmt("  %s %s: the game does not draw the room", kv.first.c_str(), kv.second.flip_on ? "turned on" : "turned off")});
            const int m = (int)(kv.second.hid.size() + kv.second.shown.size());
            if (!m) continue;
            acting++;
            std::string ck = "?";
            for (const json& e : disp_cat_)
                if (sval(e, "env") == kv.first) ck = kRuleCats[rule_cat_ix(e)].key;
            rows.push_back({m, strfmt("  %s %s [%s]: on hides %d, shows %d", kv.first.c_str(), kv.second.flip_on ? "(off now)" : "(on now)",
                                      ck.c_str(), (int)kv.second.hid.size(), (int)kv.second.shown.size())});
        }
        std::sort(rows.rbegin(), rows.rend());
        line(strfmt("sweep done %d failed %d acting %d, %.0f s since the start", done, failed, acting, now - calc_probe_t_));
        for (auto& r : rows) line(r.second);
        line(strfmt("mine: rules set here %d, against the game's: hide %d show %d (%s)", (int)calc_req_.env.size(), (int)calc_mine_hid_.size(),
                    (int)calc_mine_shown_.size(), calc_mine_key_.empty() ? "none" : "compared"));
        finish("ok");
    }
}

// 11.11.2026 (S38a, the player: "if I hide a whole group, the picked polygons stay visible... or take them out separately"): the
// eye of the list - a polygon taken out of its group (Take out): its piece's eye; else its group's
bool App::disp_eye_off(const PolyKey& k) const {
    for (const DispOut& p : disp_out_)
        if (p.polys.count(k)) return !p.on;
    return disp_off_.count(k.gp) > 0;
}

// (S38a) Take out: the picked polygons - a piece of their own, its eye on (out of a piece they were in; a piece left empty goes)
void App::disp_take_out() {
    std::set<PolyKey> s;
    for (const PolyKey& q : disp_sel_)
        if (q.tq) s.insert(q);
    if (s.empty()) return;
    for (DispOut& p : disp_out_)
        for (const PolyKey& q : s) p.polys.erase(q);
    disp_out_.erase(std::remove_if(disp_out_.begin(), disp_out_.end(), [](const DispOut& p) { return p.polys.empty(); }), disp_out_.end());
    DispOut p;
    p.name = strfmt("Out %d", ++disp_out_n_);
    p.polys = std::move(s);
    disp_out_.push_back(std::move(p));
}

// 11.11.2026 (S38b): two triangles within tol (mm) of each other - the nearest points of two triangles are a corner and the
// other's face, two edges, or an edge through the other's face (Ericson, Real-Time Collision Detection 5.1.5, 5.1.9)
namespace {
struct OV3 {
    double x, y, z;
};
inline OV3 ov_sub(const OV3& a, const OV3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline double ov_dot(const OV3& a, const OV3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline OV3 ov_cross(const OV3& a, const OV3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline OV3 ov_at(const OV3& a, const OV3& d, double s) { return {a.x + d.x * s, a.y + d.y * s, a.z + d.z * s}; }
inline double ov_d2(const OV3& a, const OV3& b) {
    const OV3 v = ov_sub(a, b);
    return ov_dot(v, v);
}
double ov_pt_tri(const OV3& p, const OV3& a, const OV3& b, const OV3& c) {   // squared, to the triangle's nearest point
    const OV3 ab = ov_sub(b, a), ac = ov_sub(c, a), ap = ov_sub(p, a);
    const double d1 = ov_dot(ab, ap), d2 = ov_dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return ov_d2(p, a);
    const OV3 bp = ov_sub(p, b);
    const double d3 = ov_dot(ab, bp), d4 = ov_dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return ov_d2(p, b);
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return ov_d2(p, ov_at(a, ab, d1 / (d1 - d3)));
    const OV3 cp = ov_sub(p, c);
    const double d5 = ov_dot(ab, cp), d6 = ov_dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return ov_d2(p, c);
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return ov_d2(p, ov_at(a, ac, d2 / (d2 - d6)));
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return ov_d2(p, ov_at(b, ov_sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    const double den = va + vb + vc;
    if (fabs(den) < 1e-12) return ov_d2(p, a);   // no area: its edges tell
    return ov_d2(p, ov_at(ov_at(a, ab, vb / den), ac, vc / den));
}
double ov_seg_seg(const OV3& p1, const OV3& q1, const OV3& p2, const OV3& q2) {   // squared
    const OV3 d1 = ov_sub(q1, p1), d2 = ov_sub(q2, p2), r = ov_sub(p1, p2);
    const double a = ov_dot(d1, d1), e = ov_dot(d2, d2), f = ov_dot(d2, r), eps = 1e-9;
    double s = 0, t = 0;
    if (a <= eps && e <= eps) return ov_dot(r, r);
    if (a <= eps) t = std::clamp(f / e, 0.0, 1.0);
    else {
        const double c = ov_dot(d1, r);
        if (e <= eps) s = std::clamp(-c / a, 0.0, 1.0);
        else {
            const double b = ov_dot(d1, d2), den = a * e - b * b;
            s = den != 0 ? std::clamp((b * f - c * e) / den, 0.0, 1.0) : 0.0;
            t = (b * s + f) / e;
            if (t < 0) {
                t = 0;
                s = std::clamp(-c / a, 0.0, 1.0);
            } else if (t > 1) {
                t = 1;
                s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }
    return ov_d2(ov_at(p1, d1, s), ov_at(p2, d2, t));
}
bool ov_seg_through(const OV3& p, const OV3& q, const OV3& a, const OV3& b, const OV3& c) {   // the edge through the face
    const OV3 d = ov_sub(q, p), e1 = ov_sub(b, a), e2 = ov_sub(c, a), h = ov_cross(d, e2);
    const double det = ov_dot(e1, h);
    if (fabs(det) < 1e-9) return false;   // along its plane: the edges' distances tell
    const OV3 s = ov_sub(p, a);
    const double u = ov_dot(s, h) / det;
    if (u < 0 || u > 1) return false;
    const OV3 qv = ov_cross(s, e1);
    const double v = ov_dot(d, qv) / det, t = ov_dot(e2, qv) / det;
    return v >= 0 && u + v <= 1 && t >= 0 && t <= 1;
}
bool ov_tris_touch(const OV3* A, const OV3* B, double tol) {
    const double t2 = tol * tol;
    for (int i = 0; i < 3; i++) {
        if (ov_pt_tri(A[i], B[0], B[1], B[2]) <= t2 || ov_pt_tri(B[i], A[0], A[1], A[2]) <= t2) return true;
        for (int j = 0; j < 3; j++)
            if (ov_seg_seg(A[i], A[(i + 1) % 3], B[j], B[(j + 1) % 3]) <= t2) return true;
    }
    for (int i = 0; i < 3; i++)
        if (ov_seg_through(A[i], A[(i + 1) % 3], B[0], B[1], B[2]) || ov_seg_through(B[i], B[(i + 1) % 3], A[0], A[1], A[2])) return true;
    return false;
}
}  // namespace

// 21.11.2026 (S89): the same for the camera collision's Object (ui_camcoll.cpp ccx_object_of): A, B - 9 numbers each
bool ov_tris_near(const double* A, const double* B, double tol) {
    const OV3 a[3] = {{A[0], A[1], A[2]}, {A[3], A[4], A[5]}, {A[6], A[7], A[8]}};
    const OV3 b[3] = {{B[0], B[1], B[2]}, {B[3], B[4], B[5]}, {B[6], B[7], B[8]}};
    return ov_tris_touch(a, b, tol);
}

// 11.11.2026 (S38b, the player: "pick by polygons the whole object, a chair say"): a chair of ST109 is a seat, a back, a post and
// five legs that share no corner and do not touch - the back 4.5 mm from the seat, the post 39 mm under it; the desk is 140 mm
// away, the floor 26 mm under the legs (r56\s38b_object). The seeds' parts (polygons sharing a corner, of any group) and the
// parts near them: their boxes within 3 mm and their polygons within 50 mm; none over 1.2 m (the floor, a wall, a desk), the
// whole within 2.5 m. A part over 1.2 m picked - itself alone (a wall, a desk). What the view draws (its eyes on), and the seeds
std::set<PolyKey> App::disp_object_of(const std::set<PolyKey>& seeds, int* parts) {
    const size_t n = std::min(disp_mesh_.size(), disp_keys_.size());
    std::map<PolyKey, int> id;              // a polygon - its node
    std::vector<PolyKey> keys;
    std::vector<std::vector<int>> tris;     // a node's triangles in disp_mesh_
    for (size_t i = 0; i < n; i++) {
        const PolyKey& k = disp_keys_[i];
        if (!k.tq) continue;
        const bool drawn = (i < disp_mesh_cat_.size() ? disp_mesh_cat_[i] == 0 || disp_show_all_ : i < disp_vis_.size()) && !disp_eye_off(k);
        if (!drawn && !seeds.count(k)) continue;
        auto it = id.find(k);
        if (it == id.end()) {
            it = id.emplace(k, (int)keys.size()).first;
            keys.push_back(k);
            tris.emplace_back();
        }
        tris[(size_t)it->second].push_back((int)i);
    }
    std::vector<int> up(keys.size());
    for (size_t i = 0; i < up.size(); i++) up[i] = (int)i;
    auto root = [&](int a) {
        while (up[(size_t)a] != a) {
            up[(size_t)a] = up[(size_t)up[(size_t)a]];
            a = up[(size_t)a];
        }
        return a;
    };
    std::unordered_map<uint64_t, int> corner;   // a corner (its mm) - the first node at it
    for (size_t p = 0; p < keys.size(); p++)
        for (int ti : tris[p])
            for (const MVert& v : disp_mesh_[(size_t)ti].v) {
                const uint64_t c = ((uint64_t)(uint16_t)v.x << 32) | ((uint64_t)(uint16_t)v.y << 16) | (uint64_t)(uint16_t)v.z;
                const auto got = corner.emplace(c, (int)p);
                if (!got.second) up[(size_t)root((int)p)] = root(got.first->second);
            }
    struct Part {
        std::vector<int> nodes;
        int lo[3] = {1 << 30, 1 << 30, 1 << 30}, hi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
        double diag = 0;
    };
    auto diag_of = [](const int* lo, const int* hi) {
        double s = 0;
        for (int a = 0; a < 3; a++) s += (double)(hi[a] - lo[a]) * (hi[a] - lo[a]);
        return sqrt(s);
    };
    std::vector<Part> P;
    std::map<int, int> part_of;   // a root - its part
    for (size_t p = 0; p < keys.size(); p++) {
        const int r = root((int)p);
        auto it = part_of.find(r);
        if (it == part_of.end()) {
            it = part_of.emplace(r, (int)P.size()).first;
            P.emplace_back();
        }
        Part& q = P[(size_t)it->second];
        q.nodes.push_back((int)p);
        for (int ti : tris[p])
            for (const MVert& v : disp_mesh_[(size_t)ti].v) {
                const int c[3] = {v.x, v.y, v.z};
                for (int a = 0; a < 3; a++) {
                    q.lo[a] = std::min(q.lo[a], c[a]);
                    q.hi[a] = std::max(q.hi[a], c[a]);
                }
            }
    }
    for (Part& q : P) q.diag = diag_of(q.lo, q.hi);
    const double part_max = 1200.0, obj_max = 2500.0, box_tol = 3.0, gap = 50.0;
    std::vector<char> in(P.size(), 0);
    std::vector<int> todo;
    double big = 0;
    int olo[3] = {1 << 30, 1 << 30, 1 << 30}, ohi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};   // the object's box
    for (const PolyKey& k : seeds) {
        const auto it = id.find(k);
        if (it == id.end()) continue;
        const int pi = part_of[root(it->second)];
        if (in[(size_t)pi]) continue;
        in[(size_t)pi] = 1;
        todo.push_back(pi);
        big = std::max(big, P[(size_t)pi].diag);
        for (int a = 0; a < 3; a++) {
            olo[a] = std::min(olo[a], P[(size_t)pi].lo[a]);
            ohi[a] = std::max(ohi[a], P[(size_t)pi].hi[a]);
        }
    }
    auto boxes_near = [](const int* alo, const int* ahi, const int* blo, const int* bhi, double t) {
        for (int a = 0; a < 3; a++)
            if (alo[a] > bhi[a] + t || blo[a] > ahi[a] + t) return false;
        return true;
    };
    auto tri_of = [&](int ti, OV3* T, int* lo, int* hi) {
        for (int a = 0; a < 3; a++) {
            lo[a] = 1 << 30;
            hi[a] = -(1 << 30);
        }
        for (int c = 0; c < 3; c++) {
            const MVert& v = disp_mesh_[(size_t)ti].v[c];
            T[c] = {(double)v.x, (double)v.y, (double)v.z};
            const int w[3] = {v.x, v.y, v.z};
            for (int a = 0; a < 3; a++) {
                lo[a] = std::min(lo[a], w[a]);
                hi[a] = std::max(hi[a], w[a]);
            }
        }
    };
    auto near_polys = [&](const Part& a, const Part& b) {   // a polygon of a within gap of one of b
        for (int na : a.nodes)
            for (int ta : tris[(size_t)na]) {
                OV3 A[3];
                int alo[3], ahi[3];
                tri_of(ta, A, alo, ahi);
                if (!boxes_near(alo, ahi, b.lo, b.hi, gap)) continue;
                for (int nb : b.nodes)
                    for (int tb : tris[(size_t)nb]) {
                        OV3 B[3];
                        int blo[3], bhi[3];
                        tri_of(tb, B, blo, bhi);
                        if (boxes_near(alo, ahi, blo, bhi, gap) && ov_tris_touch(A, B, gap)) return true;
                    }
            }
        return false;
    };
    for (size_t h = 0; big <= part_max && h < todo.size(); h++) {   // a part over 1.2 m picked: itself alone
        const Part& a = P[(size_t)todo[h]];
        for (size_t j = 0; j < P.size(); j++) {
            const Part& b = P[j];
            if (in[j] || b.diag > part_max || !boxes_near(a.lo, a.hi, b.lo, b.hi, box_tol)) continue;
            int nlo[3], nhi[3];
            for (int x = 0; x < 3; x++) {
                nlo[x] = std::min(olo[x], b.lo[x]);
                nhi[x] = std::max(ohi[x], b.hi[x]);
            }
            if (diag_of(nlo, nhi) > obj_max || !near_polys(a, b)) continue;
            in[j] = 1;
            todo.push_back((int)j);
            std::copy(nlo, nlo + 3, olo);
            std::copy(nhi, nhi + 3, ohi);
        }
    }
    std::set<PolyKey> out;
    for (size_t j = 0; j < P.size(); j++)
        if (in[j])
            for (int nd : P[j].nodes) out.insert(keys[(size_t)nd]);
    if (parts) *parts = (int)todo.size();
    return out;
}

// (S38b) Delete: the picked hidden (their Hide; a Keep of them goes), the pick none; Ctrl+Z - back
void App::disp_delete(RoomEdit& E, json& M) {
    std::set<PolyKey> s;
    for (const PolyKey& q : disp_sel_)
        if (q.tq) s.insert(q);
    if (s.empty()) return;
    const int kind = mark_kind("hide");
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        if (poly_from(mk, k) && s.count(k) && mark_kind(sval(mk, "mark")) == kind) continue;
        keep.push_back(mk);
    }
    for (const PolyKey& k : s) {
        json mk = poly_json(k);
        mk["mark"] = "hide";
        keep.push_back(mk);
    }
    M = keep;
    E.hist_next = strfmt("Edit Mesh: delete %d polygons (Hide)", (int)s.size());
    disp_sel_.clear();
    disp_twins_.clear();
}

// 11.11.2026 (S38d, the player: "pick by polygons the whole object, a chair say, and delete it, or duplicate it, and move it where
// I want, and how I want"): the picked as a piece of their own (ui_edit.cpp piece_polys_add: a new CREATE and "from ROOM GROUP
// T.. Q.." - the build copies them, the middle of their box at its place) - beside them (Duplicate) or at their place, they hidden
// (Make piece: it turns as a whole). Their own moves go with it as they stand (the mean of their Move, Pull, Push marks; moves that
// differ - their shape before the moves, said). The piece picked on Pieces: its arrows move it, its rings turn it
bool App::disp_dup(Loaded& L, json& M, bool in_place, bool jump) {
    RoomEdit& E = L.ed;
    if (scr_scene_marks_ && scr_on_) {   // Marks for a scene: the piece would be the room's, they hidden in the scene only
        say_no(E, std::string(in_place ? "Not made a piece: " : "Not duplicated: ") + "Where is This cutscene - a piece is of the whole room");
        return false;
    }
    for (const PolyKey& k : disp_sel_)   // 05.12.2026 (S104): a placed piece's polygons - Pieces duplicates the piece itself
        if (piece_copy_key(k.gp)) {
            say_no(E, std::string(in_place ? "Not made a piece: " : "Not duplicated: ") +
                          "polygons of a placed piece are picked (Pieces duplicates the piece)");
            return false;
        }
    std::map<uint32_t, std::vector<std::pair<char, int>>> by;   // group -> its picked polygons
    std::set<PolyKey> S;
    for (const PolyKey& q : disp_sel_)
        if (q.tq) {
            S.insert(q);
            by[q.gp].push_back({q.tq, q.i});
        }
    if (S.empty()) return false;
    std::map<PolyKey, std::array<float, 3>> own;   // their moves (their groups' coordinates)
    for (const json& mk : M) {
        PolyKey k;
        if (!poly_from(mk, k) || !S.count(k) || mark_kind(sval(mk, "mark")) != 1) continue;
        float c[3];
        own_move(mk, k, disp_front_, c);
        own[k] = {c[0], c[1], c[2]};
    }
    float mv[3] = {0, 0, 0}, mx = 0;
    for (auto& kv : own)
        for (int a = 0; a < 3; a++) mv[a] += kv.second[a] / (float)S.size();
    for (const PolyKey& k : S) {
        const auto o = own.find(k);
        for (int a = 0; a < 3; a++) mx = std::max(mx, fabsf((o != own.end() ? o->second[a] : 0.f) - mv[a]));
    }
    int dx = 0;
    std::string why;
    const int idx = piece_polys_add(L, by, mv, in_place, &dx, why);
    if (idx < 0) {
        say_no(E, std::string(in_place ? "Not made a piece: " : "Not duplicated: ") + why);
        return false;
    }
    const int n = (int)S.size();
    if (in_place) {   // they hidden (Hide, as Delete): the piece stands for them
        const int kind = mark_kind("hide");
        json keep = json::array();
        for (const json& mk : M) {
            PolyKey k;
            if (poly_from(mk, k) && S.count(k) && mark_kind(sval(mk, "mark")) == kind) continue;
            keep.push_back(mk);
        }
        for (const PolyKey& k : S) {
            json mk = poly_json(k);
            mk["mark"] = "hide";
            keep.push_back(mk);
        }
        M = keep;
    }
    const std::string note = mx > 1.f ? " (their own moves differ: it has their shape before them)" : "";
    E.hist_next = in_place ? strfmt("Edit Mesh: %d polygons as a piece", n) : strfmt("Edit Mesh: duplicate %d polygons", n);
    E.msg = in_place ? strfmt("%d polygons made a piece in their place, the originals hidden: its arrows move it, its rings turn it%s", n, note.c_str())
                     : strfmt("Copy of %d polygons - a piece %d mm beside them: its arrows move it, its rings turn it%s", n, dx, note.c_str());
    E.msg_seen.clear();
    disp_sel_.clear();
    disp_twins_.clear();
    disp_dup_idx_ = idx;
    if (jump) room_jump(L.c.file, 2, idx);
    return true;
}

std::string App::disp_view_key(Loaded& L) {
    const RoomEdit& E = L.ed;
    // the room is one for both modes: the shot only adds Original's cut in front of its camera
    const int shot = disp_mode_ == 0 ? disp_shot_ : -1;
    std::string k = strfmt("%d|%d%d%d|%d|%X|%s|%d|%zu|", shot, (int)disp_ghost_, (int)disp_other_, (int)disp_show_all_, (int)disp_only_, disp_only_ ? disp_gsel_ : 0u,
                           disp_.ex.ok ? disp_.ex.fnv.c_str() : "-", E.state_view, std::hash<std::string>{}(E.script));
    k += strfmt("d%d|", (int)view_dyn_);   // 13.11.2026 (S50): Dynamic (S65: the scene's step went with the scenes over the view)
    for (uint32_t g : disp_off_) k += strfmt("%X,", g);
    for (const DispOut& p : disp_out_) {   // (S38a) the pieces taken out, their eyes
        k += p.on ? "|o" : "|x";
        for (const PolyKey& q : p.polys) k += strfmt("%X%c%d,", q.gp, q.tq, q.i);
    }
    k += strfmt("|c%d%d%d|", (int)calc_on_, (int)calc_draw_, (int)calc_bake_) + (calc_on_ ? calc_ans_key_ : std::string()) + "|";   // 4.6; (S103) With the bake
    k += calc_dec_key() + "|";   // 09.11.2026 (S28): the calculation's decisions (S93: or the bake's kept ones)
    if (scr_on_) k += strfmt("|s%d|%d|%d|", scr_tick_, (int)scr_set_only_, scr_scene_) + scr_.sig + "|";   // R5: Page through - the tick and what the script ran with
    if (disp_cut_ok_)   // 02.12.2026 (S97): the cut's camera where it is now (a moving one after Regina)
        k += strfmt("|ce%d,%d,%d,%d,%d,%d|", (int)lroundf(disp_cut_e_[0]), (int)lroundf(disp_cut_e_[1]), (int)lroundf(disp_cut_e_[2]),
                    (int)lroundf(disp_cut_e_[3]), (int)lroundf(disp_cut_e_[4]), (int)lroundf(disp_cut_e_[5]));
    // 09.12.2026 (S113): the bake as read - its "smooth" is drawn (smooth_fx): a Save, a build or another program writing it, the
    // view again (the left one too)
    k += "|bk" + disp_.file_p + "|";   // 10.12.2026 (S118): the files it is made of (room_bake_key)
    k += E.disp.dump();
    return k;
}

// 07.11.2026: the cut shape of the shot now - Page through: a shot of the script's camera - its scene's (the camera at the
// tick), a shot of the room's camera - that camera's in Original (in Modern the player's own camera: none); else Original's
// camera picked
App::ShapeRef App::shape_ref(Loaded& L) {
    ShapeRef r;
    const std::vector<CameraRec> cams = cams_now(L.c);
    auto room_cam = [&](int cam) {
        if (cam < 0 || cam >= (int)cams.size()) return;
        const uint8_t* p = cams[cam].raw;
        r.kind = 1;
        r.rec = disp_rec_of(L, cam);
        r.recs = cam_recs(L, cam);   // 06.12.2026 (S105): all the records of its camera
        r.label = strfmt("Camera %d", p[2]);
        // 02.12.2026 (S97): the camera as it is now, as the cut in front of it (a moving one after Regina)
        float e[3], t[3];
        if (disp_cut_ok_ && disp_cut_of_ == cam && disp_cut_f_ == L.c.file) {
            memcpy(e, disp_cut_e_, sizeof e);
            memcpy(t, disp_cut_e_ + 3, sizeof t);
        } else if (!disp_cam_now(L, cam, e, t))
            for (int k = 0; k < 3; k++) {
                e[k] = (float)s16(p + 52 + 2 * k);
                t[k] = (float)s16(p + 44 + 2 * k);
            }
        for (int k = 0; k < 3; k++) {
            r.eye[k] = e[k];
            r.tgt[k] = t[k];
        }
        r.cam_ok = r.eye[0] != r.tgt[0] || r.eye[1] != r.tgt[1] || r.eye[2] != r.tgt[2];
    };
    if (scr_on_ && scr_.tl && scr_.f == L.c.file) {
        const int t = std::clamp(scr_tick_, 0, scr_.tl->end);
        const int s = scr_shot_of(t);
        if (s < 0) return r;
        if (!scr_.shots[s].scripted) {
            if (disp_mode_ == 0) room_cam(scr_.shots[s].rec);
            return r;
        }
        const VmScene* sc = scr_tl_scene();
        if (sc && (t < sc->from || t > sc->to)) sc = nullptr;
        for (const VmScene& x : scr_.tl->scenes)
            if (!sc && t >= x.from && t <= x.to) sc = &x;
        if (!sc) return r;
        r.kind = 2;
        r.scene = sc->id;
        r.cut = scr_shot_key(*sc, s);
        r.label = scr_shot_label(L, s);
        if (t < (int)scr_.tl->cams.size()) {
            const VmCamera& c = scr_.tl->cams[t];
            for (int k = 0; k < 3; k++) {
                r.eye[k] = c.eye[k];
                r.tgt[k] = c.target[k];
            }
            r.cam_ok = r.eye[0] != r.tgt[0] || r.eye[1] != r.tgt[1] || r.eye[2] != r.tgt[2];
        }
        return r;
    }
    if (disp_mode_ == 0 && disp_shot_ >= 0) room_cam(disp_shot_);
    return r;
}

const json* App::shape_get(const json& D, const ShapeRef& r) {
    if (!D.is_object()) return nullptr;
    if (r.kind == 1) {   // 06.12.2026 (S105): its own record's when on, else the first on of its camera's records, else one written
        const json* own = shot_shape(D, r.rec);
        if (cut_shape_of(own).on) return own;
        const json* any = own;
        for (int q : r.recs) {
            const json* s = shot_shape(D, q);
            if (cut_shape_of(s).on) return s;
            if (!any) any = s;
        }
        return any;
    }
    if (r.kind == 2 && D.contains("scenes") && D["scenes"].is_array())
        for (const json& e : D["scenes"])
            if (sval(e, "id") == r.scene)
                for (const json& s : arr_of(e, "shots"))
                    if (sval(s, "cut") == r.cut) return &s;
    return nullptr;
}

json& App::shape_make(json& D, const ShapeRef& r) {
    // a new one: a box half way to the camera's target (300 - 8000 mm, by 50), 1.5 m across, 1.2 m high
    const float d[3] = {r.tgt[0] - r.eye[0], r.tgt[1] - r.eye[1], r.tgt[2] - r.eye[2]};
    const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const int depth = (int)std::lround(std::clamp(l * 0.5f, 300.0f, 8000.0f) / 50.0f) * 50;
    json def = {{"kind", "box"}, {"depth", depth}, {"width", 1500}, {"height", 1200}, {"on", true}};
    if (!D.is_object()) D = bake_doc_new();
    if (r.kind == 1) {   // (S105) its own record's, as the view shows the camera's (shape_spread writes it to all its records)
        const json* shown = shape_get(D, r);
        const json start = shown ? *shown : def;
        if (!D.contains("shot_cut") || !D["shot_cut"].is_object()) D["shot_cut"] = json::object();
        json& x = D["shot_cut"][std::to_string(r.rec)];
        if (!x.is_object()) x = json::object();
        if (!x.contains("shape") || !x["shape"].is_object() || x["shape"] != start) x["shape"] = start;
        return x["shape"];
    }
    if (!D.contains("scenes") || !D["scenes"].is_array()) D["scenes"] = json::array();
    json* e = nullptr;
    for (json& x : D["scenes"])
        if (sval(x, "id") == r.scene) {
            e = &x;
            break;
        }
    if (!e) {
        D["scenes"].push_back(json{{"id", r.scene}});
        e = &D["scenes"].back();
    }
    if (!e->contains("shots") || !(*e)["shots"].is_array()) (*e)["shots"] = json::array();
    for (json& s : (*e)["shots"])
        if (sval(s, "cut") == r.cut) return s;
    def["cut"] = r.cut;
    (*e)["shots"].push_back(def);
    return (*e)["shots"].back();
}

// 06.12.2026 (S105): a room camera's cut shape - its own record's to all the records of its camera (none of its own: nothing)
void App::shape_spread(json& D, const ShapeRef& r) {
    if (r.kind != 1 || r.recs.size() < 2) return;
    const json* own = shot_shape(D, r.rec);
    if (!own) return;
    const json s = *own;
    for (int q : r.recs)
        if (q != r.rec) {
            json& x = D["shot_cut"][std::to_string(q)];
            if (!x.is_object()) x = json::object();
            x["shape"] = s;
        }
}
// the cut shapes that act now: a room camera's - of all its records as the game takes them (its own record's, then the others' in the
// bake's order, five at most; the same one once); else the shot's one
std::vector<const json*> App::shapes_of(const json& D, const ShapeRef& r) {
    std::vector<const json*> v;
    if (r.kind != 1) {
        const json* s = shape_get(D, r);
        if (cut_shape_of(s).on) v.push_back(s);
        return v;
    }
    int n = 0;
    auto take = [&](const json* s) {
        if (n >= 5 || !cut_shape_of(s).on) return;
        n++;   // (the game: one alike takes its place too)
        for (const json* x : v)
            if (*x == *s) return;
        v.push_back(s);
    };
    take(shot_shape(D, r.rec));
    for (int q : r.recs)
        if (q != r.rec) take(shot_shape(D, q));
    return v;
}

// on / off, a box or a cylinder, its sizes (a drag - 10 mm a pixel, a double click - typed): one step of the history a drag
void App::shape_ui(RoomEdit& E, json& D, const ShapeRef& r) {
    if (!r.kind) return;
    const json* s = shape_get(D, r);
    const json x0 = s ? *s : json::object();
    const CutShape c = cut_shape_of(s);
    bool on = s && (!x0.contains("on") || (x0["on"].is_boolean() && x0["on"].get<bool>()));
    ImGui::PushID("dshape");
    if (checkbox("Cut shape###on", &on)) {
        json& x = shape_make(D, r);
        x["on"] = on;
        shape_spread(D, r);   // (S105) all the records of the camera
        E.hist_next = strfmt("Edit Mesh: cut shape of %s %s", r.label.c_str(), on ? "on" : "off");
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Hides what stands in front of the camera of %s: a polygon with any part up to Depth\n"
                          "from its eye along its view and Width across it (a box: and Height up and down).\n"
                          "Orange in the views; it moves with the camera",
                          r.label.c_str());
    if (!r.cam_ok) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.3f, 1), "no camera here");
    }
    if (s) {
        int k = c.box ? 0 : 1;
        int depth = std::max(50, ival(x0, "depth", 1000)), width = std::max(50, ival(x0, "width", 1500)), height = std::max(50, ival(x0, "height", 1200));
        bool ch = false;
        ImGui::SameLine();
        ch |= ImGui::RadioButton("Box###b", &k, 0);
        ImGui::SameLine();
        ch |= ImGui::RadioButton("Cylinder###c", &k, 1);
        const float sp = ImGui::GetStyle().ItemSpacing.x;
        const int n = k == 0 ? 3 : 2;
        const float w = std::max(70.0f, std::floor((ImGui::GetContentRegionAvail().x - sp * (n - 1)) / n));
        ImGui::SetNextItemWidth(w);
        ch |= ImGui::DragInt("###d", &depth, 10.0f, 50, 30000, "Depth %d mm");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("From the camera's eye along its view (drag; double click - type it)");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(w);
        ch |= ImGui::DragInt("###w", &width, 10.0f, 50, 30000, k == 0 ? "Width %d mm" : "Across %d mm");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(k == 0 ? "Across the view, left to right" : "The cylinder's diameter about the view");
        if (k == 0) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(w);
            ch |= ImGui::DragInt("###h", &height, 10.0f, 50, 30000, "Height %d mm");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Up and down about the view");
        }
        if (ch) {
            json& x = shape_make(D, r);
            x["kind"] = k ? "cylinder" : "box";
            x["depth"] = std::clamp(depth, 50, 30000);
            x["width"] = std::clamp(width, 50, 30000);
            x["height"] = std::clamp(height, 50, 30000);
            shape_spread(D, r);   // (S105) all the records of the camera
            E.hist_next = "Edit Mesh: cut shape of " + r.label;   // a drag - one step (the same name)
        }
    }
    if (r.kind == 1) {   // 06.12.2026 (S105): the shapes of a camera's records unlike - all of them act, the game's way
        const size_t n_sh = shapes_of(D, r).size();
        if (n_sh > 1) {
            ImGui::TextDisabled("%zu cut shapes of this camera's records act here; a change makes them one", n_sh);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The game cuts by the shapes of all the records of this camera (five at most).\n"
                                  "The one above is the first of them; a change here goes to all its records");
        }
    }
    ImGui::PopID();
}

void App::disp_refresh(Loaded& L, bool keep_view) {
    RoomEdit& E = L.ed;
    const json D = E.disp.is_object() ? E.disp : bake_doc_new();
    // 06.11.2026 (R5): Page through - the room at the tick of its script (the pieces it has shown there, at their places); then
    // neither the game's set of a save nor its calculation nor Original's cut (they are of another moment and camera)
    // 07.11.2026 (player: "the room vanishes in Page through... though I set it to show"): after what the script shows, what it
    // hides at the tick, where it stands - the whole room in the set (Script's set: only what it shows, these Other pieces)
    std::vector<MTri> scr_hid;
    const bool scr = scr_view(L, disp_all_, &scr_hid, &disp_all_dyn_);   // (S54) over Display's room, its outlines too
    if (!scr) disp_all_ = room_body_tris(L, true, &disp_all_dyn_);   // (S38d) the pieces of other rooms and of picked polygons too (no keys)
    const size_t n_shown = disp_all_.size();
    scr_hid_n_ = (int)scr_hid.size();
    disp_all_.insert(disp_all_.end(), scr_hid.begin(), scr_hid.end());
    disp_all_dyn_.resize(disp_all_.size(), 0);   // (S50) Page through, what it hides: no outline
    polys_apply(E.polys, disp_all_, disp_all_.size());   // 10.11.2026 (S37): the polygons' textures (Page through too)
    disp_all_keys_.assign(disp_all_.size(), PolyKey());
    for (size_t i = 0; i < disp_all_.size(); i++)   // (S104) a piece's copy - its own key (roombake.h piece_copy_gp)
        if (!poly_of(disp_.groups, disp_all_[i], disp_all_keys_[i]) && !copy_key_of(disp_all_[i], disp_all_keys_[i])) disp_all_keys_[i] = PolyKey();
    // the base: the game's one set (the Modern set of the export) - the same in both modes; with none - the whole room
    std::set<uint32_t> base;
    const bool have_base = !scr && export_has_modern(disp_.ex.ok ? &disp_.ex : nullptr);
    if (have_base)
        for (const json& p : arr_of(disp_.ex.j, "modern")) {
            uint32_t gp = 0;
            if (hex_parse(sval(p, "gp"), gp)) base.insert(gp);
        }
    std::set<uint32_t> always, never;   // the player's pieces
    // 08.11.2026 (plan 4.8, item 26): Force - drawn where the script's gate hides it too: all its copies, or the one of slot k
    std::set<uint32_t> force;
    std::set<std::pair<uint32_t, int>> force_k;
    auto take_force = [&](const json& p, uint32_t gp) {
        const int k = ival(p, "k", -1);
        if (k >= 0) force_k.insert({gp, k});
        else force.insert(gp);
    };
    for (const json& p : arr_of(D, "pieces")) {
        uint32_t gp = 0;
        if (!hex_parse(sval(p, "gp"), gp)) continue;
        const std::string s = sval(p, "show");
        if (s == "always") always.insert(gp);
        else if (s == "never") never.insert(gp);
        else if (s == "force") take_force(p, gp);
    }
    // 06.11.2026 (R6): the scenes of the bake in force at the tick of Page through - their pieces and marks over the room's
    const std::vector<const json*> scn = scr ? scr_scene_now(D) : std::vector<const json*>();
    for (const json* e : scn)
        for (const json& p : arr_of(*e, "pieces")) {
            uint32_t gp = 0;
            if (!hex_parse(sval(p, "gp"), gp)) continue;
            const std::string s = sval(p, "show");
            if (s == "always") { always.insert(gp); never.erase(gp); }
            else if (s == "never") { never.insert(gp); always.erase(gp); force.erase(gp); }
            else if (s == "force") { take_force(p, gp); never.erase(gp); }
        }
    // 29.11.2026 (S91, ST504): the room's body the game does not draw at the room's zero (disp_body_out) - out of the set, and a
    // Keep of a polygon of it does not bring it in (a group his marks set up is not in it: any mark of his draws the whole group,
    // as in the game); with Not in the set a ghost
    disp_.body = disp_body_out(L, D);
    const std::map<uint32_t, int>& bo = disp_.body;
    // Original: the shot, its camera and the cut in front of it (the depth - the console's H/2 unless the player set his, his
    // radius, the polygons he cut or kept in the shot). 07.11.2026: in Page through - of the room's camera at the tick (a shot
    // of the script's camera has none of it: its own cut shape and the scene's keys); the rules - of the shot picked, as before.
    // 03.12.2026 (S103): a room camera in play under the bake (orig_baked_play) - the room as the game draws it baked: no depth
    // but his, none of the console's rules in the game's answer (S106: its back faces stay - one-sided in Original again)
    const bool orig = disp_mode_ == 0 && disp_shot_ >= 0;
    int cut_cam = orig && !scr ? disp_shot_ : -1;
    if (orig && scr) {
        const int s = scr_shot_of(scr_tick_);
        if (s >= 0 && !scr_.shots[s].scripted) cut_cam = scr_.shots[s].rec;
    }
    const bool as_baked = cut_cam >= 0 && (scr ? orig_baked_play() : !calc_on_ || calc_bake_);
    disp_as_baked_ = as_baked;
    Cam cam;
    int rec = orig ? disp_rec_of(L, disp_shot_) : -1, zn = 0, radius = 0;
    std::set<PolyKey> cut_p, keep_p;
    CamRules crules;   // (S96) his sides in this shot (In camera N of the Marks); (S105) the rules of all the records of its camera
    if (cut_cam >= 0) {
        const std::vector<CameraRec> cams = cams_now(L.c);
        // 02.12.2026 (S97): the camera as it is now - a moving one after Regina (disp_cut_live), not its record's eye and target
        float ce[6];
        if (disp_cut_ok_ && disp_cut_of_ == cut_cam && disp_cut_f_ == L.c.file) cam = cam_at(disp_cut_e_, disp_cut_e_ + 3);
        else if (disp_cam_now(L, cut_cam, ce, ce + 3)) cam = cam_at(ce, ce + 3);
        else if (cut_cam < (int)cams.size()) cam = cam_of(cams[cut_cam]);
        const int crec = disp_rec_of(L, cut_cam);
        // 06.12.2026 (S105): the rules of all the records of its camera together, as the game applies them (pt_renderer.c g4_oc_of_rec_m)
        crules = cam_rules_of(D, cam_recs(L, cut_cam));
        zn = crules.has_depth ? crules.depth : as_baked ? 0 : shot_h(disp_.ex, crec) / 2;   // (S103) baked: only his (the game: near > 0)
        radius = crules.radius;
        cut_p = crules.cut;
        keep_p = crules.keep;
    }
    auto in = [](const std::set<PolyKey>& s, const PolyKey& k) { return s.count(k) > 0 || s.count(PolyKey{k.gp, 0, -1}) > 0; };
    // the player's marks first (a polygon he marked is his, the rules' decisions of it go), then the decisions of the rules on,
    // as the game makes them: in their modes, in Original - of this shot. 06.11.2026: a polygon's colour - its strongest act
    // (hide, shift, twin, two-sided, keep); hide / keep apart (what is drawn); what the marks do to the picture (fxm)
    disp_act_.clear();
    disp_res_.clear();
    disp_dec_of_.clear();
    disp_back_.clear();
    disp_move_by_.clear();
    disp_zb_by_.clear();
    disp_zb_.clear();
    // home (08.11.2026): his Original position - not his polygon (the rules' decisions of it stay), only their moves go
    std::set<PolyKey> user, home;
    std::map<PolyKey, int> visa;
    std::map<PolyKey, MarkFx> fxm;
    auto note = [&](const PolyKey& k, const std::string& m, double value, const json* mk) {
        const int c = act_code(m);
        int& a = disp_act_[k];
        if (act_rank(c) > act_rank(a)) a = c;
        if (c == A_HIDE || c == A_KEEP) {
            int& v = visa[k];
            if (v != A_HIDE) v = c;   // a hide wins
        }
        fx_add(fxm[k], m, value, mk);
        if (m == "twin_lose") disp_back_.insert(k);
    };
    {   // one mark of each kind a polygon (hide / keep, pull / push, twin, two-sided); a scene's over the room's
        std::map<PolyKey, std::map<int, const json*>> um;
        auto take = [&](const json& mk) {   // (one "from" - the bake's own, made of these)
            PolyKey k;
            if (!mk.contains("from") && poly_from(mk, k)) um[k][mark_kind(sval(mk, "mark"))] = &mk;
        };
        for (const json& mk : arr_of(D, "marks")) take(mk);
        for (const json* e : scn)
            for (const json& mk : arr_of(*e, "marks")) take(mk);
        for (auto& [k, kinds] : um)
            for (auto& [kind, mk] : kinds) {
                (kind == 5 ? home : user).insert(k);
                note(k, sval(*mk, "mark"), mk->contains("value") ? num_of(*mk, "value") : 2.0, mk);
            }
    }
    // 12.11.2026 (S39): the pieces' layers - of the room as the bake composes it (in Page through too: its moment does not change them)
    // 13.11.2026 (S52): of the whole room, as the bake now (not the view's state, step or Dynamic); a piece's hides of them only
    // while a piece of a higher layer is in the room - at the view's state and step (Page through: what the script shows at the
    // tick), as the game (layer_lift)
    // 14.11.2026 (S60): the hides' lift - below, before the view's set is drawn: of what the view draws (room_set)
    LayerCut lc;
    std::set<PolyKey> lc_off;
    const bool lc_live = layers_live(D);
    if (lc_live) {
        const std::vector<MTri> body = room_body_tris(L, false, nullptr, true);
        std::vector<PolyKey> bk(body.size());
        for (size_t i = 0; i < body.size(); i++)
            if (!poly_of(disp_.groups, body[i], bk[i])) bk[i] = PolyKey();
        layer_cut_doc(L.c, body, bk, D, disp_.ex.ok ? &disp_.ex : nullptr, lc);
    }
    const auto game = disp_game_rules();
    const json set = D.value("rules", json::object());
    for (const ExpDecision& d : disp_dec_) {   // 09.11.2026 (S28): the export's and the calculation's
        std::string v;
        if (set.contains(d.rule) && set[d.rule].is_string()) v = set[d.rule].get<std::string>();
        else if (game.count(d.rule)) v = game.at(d.rule);
        else v = d.rule.rfind("user:", 0) == 0 || !d.dry ? "1" : "0";
        if (!rule_on(v)) continue;
        if (orig ? !mode_has(d.modes, 0) || (!d.shots.empty() && std::find(d.shots.begin(), d.shots.end(), rec) == d.shots.end())
                 : !mode_has(d.modes, 1))
            continue;
        if (in(user, d.k) || in(keep_p, d.k)) continue;
        const std::string dm = mark_of_act(d.act);
        if (is_move(dm) && in(home, d.k)) continue;   // his Original position: no rule moves it
        if (lc.win.count(d.k) && (act_code(dm) == A_HIDE || is_move(dm) || dm == "move")) continue;   // (S39) on top by its layer
        if (lc.push.count(d.k) && (is_move(dm) || dm == "move")) continue;   // (S39) behind by its layer: the layer places it
        note(d.k, dm, d.value, nullptr);   // a hide wins over a shift of the same polygon
        if (act_code(dm) == A_HIDE && !disp_dec_of_.count(d.k)) disp_dec_of_[d.k] = d.rule;
        if (dm == "twin_lose") disp_zb_by_[d.k].insert(d.rule);   // (S45) in place, behind by depth
        else if (is_move(dm)) {   // 08.11.2026: who moved it and by how much along its front (At this place, Original position)
            DispMoveBy& b = disp_move_by_[d.k];
            b.along += (float)(d.value != 0 ? d.value : 2.0) * (dm == "push" ? -1.0f : 1.0f);
            b.by.insert(d.rule);
        }
    }
    for (const auto& [k, v] : lc.push) {   // (S39) behind a higher layer's polygon: its move, a twin's colour
        MarkFx& f = fxm[k];
        for (int e = 0; e < 3; e++) f.move[e] += v[e];
        disp_back_.insert(k);
        int& a = disp_act_[k];
        if (act_rank(A_TWIN) > act_rank(a)) a = A_TWIN;
    }
    // 06.11.2026 (player: "a real shift of the geometry... in 3D in the studio, and so it is baked"): the room with the marks'
    // moves - its corners themselves (the cut, the picking, the outlines, the scene's view all of the moved room)
    {
        RoomMoves rm;
        room_moves(L.c, disp_all_, disp_all_keys_, fxm, rm);
        disp_zb_ = rm.zb;
        for (const auto& [k, v] : lc.push) {   // (S39) behind a higher layer's polygon
            DispMoveBy& b = disp_move_by_[k];
            auto f = rm.front.find(k);
            if (f != rm.front.end()) b.along += v[0] * f->second[0] + v[1] * f->second[1] + v[2] * f->second[2];
            b.by.insert("Layer");
        }
        disp_allm_ = std::move(rm.moved);
        disp_turn_ = std::move(rm.rot);
        disp_front_ = std::move(rm.front);
    }
    // 07.11.2026: the cut shape of the shot now (a room camera's in Original, a scene shot's in Page through) - a polygon with
    // a triangle in it; what the scene's groups' keys hide at the tick
    const ShapeRef sref = shape_ref(L);
    ShapesTest shape;   // (S105) a room camera's: the shapes of all its records
    if (sref.kind && sref.cam_ok)
        for (const json* s : shapes_of(D, sref)) shape.add(cut_shape_of(s), sref.eye, sref.tgt);
    // 07.11.2026 (4.8, V13): each place of a polygon on its own, as the game cuts each copy of a piece (what the script shows,
    // then what it hides - lists of their own)
    std::vector<char> shape_cut(disp_all_.size(), 0);
    std::set<PolyKey> key_hid;
    if (shape.on && disp_allm_.size() == disp_all_.size()) {
        shape_cut_places(shape, disp_allm_, disp_all_keys_, 0, n_shown, shape_cut);
        shape_cut_places(shape, disp_allm_, disp_all_keys_, n_shown, disp_allm_.size(), shape_cut);
    }
    // 03.12.2026 (S103): the depth and the radius - a polygon whole at each of its places, as the game drops it (before: each
    // triangle on its own, a quad's half drawn when only the other half had a corner nearer)
    const bool near_places = disp_allm_.size() == disp_all_.size();
    std::vector<char> near_cut(disp_all_.size(), 0);
    if (cut_cam >= 0 && (zn > 0 || radius > 0) && near_places) {
        const NearCut nc{cam, zn, radius};
        shape_cut_places(nc, disp_allm_, disp_all_keys_, 0, n_shown, near_cut);
        shape_cut_places(nc, disp_allm_, disp_all_keys_, n_shown, disp_allm_.size(), near_cut);
    }
    if (scr) scr_hidden_now(D, key_hid);
    auto vis_of = [&](const PolyKey& k) {   // hide / keep
        auto it = visa.find(k);
        if (it != visa.end()) return it->second;
        it = visa.find(PolyKey{k.gp, 0, -1});
        return it != visa.end() ? it->second : (int)A_NONE;
    };
    // 4.6: the game's calculation (calc_tick): the polygons of the room, of them the game draws and its walk does not touch now;
    // with "As the game draws" the view leaves out what the game does not draw (the player's marks, Keep and Always win: the
    // calculation does not know the bake yet)
    calc_room_n_ = calc_drawn_n_ = 0;
    calc_walk_out_.clear();
    calc_moment_.clear();
    calc_moment_gp_.clear();
    {
        const CalcAnswer* ca = calc_on_ && calc_ans_ && calc_ans_->ok ? calc_ans_.get() : nullptr;
        std::set<PolyKey> seen;
        std::map<uint32_t, bool> other;   // (S53) a group the story changes, none of it in the save's walk
        for (const PolyKey& k : disp_all_keys_)
            if (k.tq && !piece_copy_key(k.gp) && seen.insert(k).second) {   // (S104) a copy: no polygon of the room's mesh
                calc_room_n_++;
                if (!ca) continue;
                const int g = calc_class(*ca, k, as_baked);   // (S103)
                if (g == G_DRAWN) calc_drawn_n_++;
                else if (g == G_WALK) {
                    auto o = other.find(k.gp);
                    if (o == other.end()) {
                        auto at = ca->by.lower_bound(PolyKey{k.gp, 0, INT_MIN});
                        const bool none = at == ca->by.end() || at->first.gp != k.gp;
                        o = other.emplace(k.gp, none && !group_dyn_word(L, k.gp).empty()).first;
                        if (o->second) calc_moment_gp_.insert(k.gp);
                    }
                    (o->second ? calc_moment_ : calc_walk_out_).push_back(k);
                }
            }
    }
    const CalcAnswer* gd = !scr && calc_on_ && calc_draw_ ? calc_fit(L) : nullptr;
    // 03.12.2026 (S102, the player in ST10D's cutscene of routine 19: "during the cutscenes pieces of the location hide, though they
    // must not hide at all. And I cannot fix what I am to fix"; "in the game it is right that all the baked static geometry is
    // drawn... in the studio everything must show as fully as in the game"): in Page through a piece of the bake's Always is drawn
    // while it stands in its slot at the tick, whatever hides it there - a camera's shot, an event, a cutscene - as the game's room
    // model draws the baked room (pt_renderer.c md_steady_on, DC_ROOM_MODEL_STEADY: the model holds the place whatever the script
    // shows or hides, only the story takes it away - the script's DESTROY or a CREATE over it, here its slot no longer holds it; the
    // model draws a group of the bake's Always). A group made at the room's zero (no place, no turn) is an assembled place of the
    // model, held with no version rule: ST204's two shells 104FDC and 109560, each shown by its own cameras, are both drawn, as the
    // game draws them (its log of 14.11: "kept room body"). The script still decides a piece the game changes (scr_holds: moves,
    // story, hides, shows, prop, event, a stage routine's or one hanging on another), one the game's model does not have at the
    // tick or never lets in (md_group_ok: an indicator under 3 polygons, a group the script hangs on a section) and one not in
    // Always; (S202) and one whose hall a scene has put another in place of (scr_hall). Force draws it. The run follows the model tick by tick, as the game builds the room at each
    // tick's flags and phase (room_vm.cpp, the end of a tick): VmSection::taken - the table's place the model took (shown two
    // ticks in a row, or a camera's shot shows its slot with it when the room is built anew: md_whole_load), ::built - assembled
    // at the room's zero and kept by the build at the tick's flags (the game's "no camera shows (the story's)", the disc's ST10B
    // slots 1-3; ST600's generator cutscene: SETFLAG 0/208 drops 122DA8 from the build, 0/211 drops 113650 - the model keeps
    // what it took from the table, as the game).
    // Not followed: the versions of a placed piece (two of different groups within 8 that no camera shows together - the game
    // leaves both to the script; no bake of the player has such a pair, 03.12). Before: S55 put back only what a camera's shot
    // hides (13.11) and S56 left out another version of a place drawn (scr_alt_out) - what an event or a cutscene hid stayed out
    // (ST10D's cutscenes of routines 19 and 22, ST204's safe close-up, ST109's event 15)
    const VmState* st_now = scr && scr_set_only_ && scr_.tl ? scr_state(std::clamp(scr_tick_, 0, scr_.tl->end)) : nullptr;
    std::map<int, bool> held_k;
    auto held = [&](size_t i) {
        if (!st_now || i >= scr_src_.size() || scr_src_[i] < 0) return false;
        const int s = scr_src_[i];
        auto it = held_k.find(s);
        if (it == held_k.end()) it = held_k.emplace(s, scr_holds(L, *st_now, s)).first;
        return it->second;
    };
    // 14.11.2026 (S59, the player 13.11: "what the studio shows, what I want shown, is shown in the game too"): a piece only an
    // event shows (ST204's safe) the game does not draw without its scene - in the free view Always does not bring it in, the
    // view draws it a ghost (also with Other pieces off); Force draws it, the game too (dev exe 68BDEDD1, DC_ROOM_BAKE_FORCE)
    std::map<uint32_t, bool> evo_gp;
    auto ev_only = [&](uint32_t gp) {
        auto it = evo_gp.find(gp);
        if (it == evo_gp.end()) it = evo_gp.emplace(gp, group_dyn_word(L, gp) == "event").first;
        return it->second;
    };
    // 14.11.2026 (S60): a piece only a scene shows (only_in_scene, S53: the game changes it, no state of the room shows it -
    // ST204's safe 102BD0 and its door 1028EC) - in the free view at All states (Dynamic on draws it at its place, S56) out of
    // the room's set whatever the export: with no Modern set (ST204's export - the rules only) the whole room was the set and
    // S59's ghost never came there, the safe was drawn whole with the game's show and Always too, though the game does not draw it
    // in play. A ghost (pickable), as S59's; Force brings it in, as the game
    std::set<uint32_t> scene_only;
    if (!scr) {
        states_fresh(L);
        if (!L.ed.shown_now()) {
            std::set<uint32_t> in_play;
            for (const json& p : L.ed.pieces) {
                uint32_t gp = 0;
                if (p.value("item", false) || !hex_parse(sval(p, "group"), gp)) continue;
                (only_in_scene(L, p) ? scene_only : in_play).insert(gp & 0x1FFFFFu);
            }
            for (uint32_t gp : in_play) scene_only.erase(gp);
        }
    }
    auto scene_piece = [&](uint32_t gp) { return scene_only.count(gp & 0x1FFFFFu) > 0; };
    // the room's set of the view: the game's one (with none - the whole room), the player's pieces over it; Script's set - what
    // the script hides at the tick out, Always holds a piece the game's model holds (S102), in the free view not a piece only an
    // event or a scene shows (S59, S60); Force - drawn where the script hides it too; Never - out
    auto room_set = [&](size_t i, const PolyKey& k) {
        const bool by_script = scr && scr_set_only_ && i >= n_shown;
        // 03.12.2026 (S104): a piece's copy - drawn where its CREATE puts it (Script's set: not what the script hides at the tick);
        // no set of the game's, no show of the bake (Always, Never, Force are a group's of the disc)
        if (piece_copy_key(k.gp)) return !by_script;
        bool in_set = (!have_base || base.count(k.gp) > 0) && !scene_piece(k.gp);
        if (by_script) in_set = false;
        if (always.count(k.gp) && (!by_script || held(i)) && (scr || (!ev_only(k.gp) && !scene_piece(k.gp)))) in_set = true;   // (S102), (S59)
        if (force.count(k.gp) || (scr && i < scr_src_.size() && force_k.count({k.gp, scr_src_[i]}))) in_set = true;
        if (never.count(k.gp) || bo.count(k.gp)) in_set = false;   // (S91)
        return in_set;
    };
    // 03.12.2026 (S102): what the last change only hid of a piece the room's set draws at the tick (Always holds it, as the game's
    // model) - not "taken away": its outline goes (scr_view: scr_gone_hid_)
    if (scr && !scr_gone_hid_.empty() && scr_gone_k_.size() == scr_gone_.size()) {
        std::set<int> kept;
        for (size_t i = 0; i < disp_all_.size() && i < scr_src_.size(); i++) {
            const int s = scr_src_[i];
            if (s >= 0 && scr_gone_hid_.count(s) && !kept.count(s) && disp_all_keys_[i].tq && room_set(i, disp_all_keys_[i])) kept.insert(s);
        }
        size_t w = 0;
        for (size_t j = 0; j < scr_gone_.size(); j++)
            if (!kept.count(scr_gone_k_[j])) {
                scr_gone_[w] = scr_gone_[j];
                scr_gone_k_[w] = scr_gone_k_[j];
                w++;
            }
        scr_gone_.resize(w);
        scr_gone_k_.resize(w);
    }
    // 14.11.2026 (S60, the player in ST204, the safe 102BD0 on layer 1 z-fighting with the wall: "I set layer 1. It must replace
    // all the polygons near it in z-fight... the rules must be global"): a piece's hides of the layers are in force while a
    // piece of a higher layer is drawn in this view's room set - whatever its show (the game's, Always, Force) or kind (static,
    // dynamic, only in a scene; S53 / S56 left those out while the view drew them: the wall under the Force safe was drawn
    // through it); none drawn - off, its polygons drawn (S52). As the game (pt_renderer.c bk_layer_lift: on its place - the
    // model, a slot of the table (Force's showall too), the script's CREATE)
    if (lc_live) {
        std::set<uint32_t> here;
        for (size_t i = 0; i < disp_all_.size() && i < disp_all_keys_.size(); i++) {
            const PolyKey& k = disp_all_keys_[i];
            if (k.tq && !here.count(k.gp) && room_set(i, k) && !(scr && !key_hid.empty() && in(key_hid, k))) here.insert(k.gp);
        }
        layer_lift(D, here, lc, lc_off);
    }
    disp_lby_.clear();   // (S39) under a higher layer's polygon: that one, the layers; the counts
    for (const auto& [k, p] : lc.by) {
        DispLayerBy& b = disp_lby_[k];
        b.over = p;
        auto l = lc.lv.find(k);
        if (l != lc.lv.end()) {
            b.low = l->second[0];
            b.up = l->second[1];
        }
        b.hidden = lc.hide.count(k) > 0;
        b.off = lc_off.count(k) > 0;   // (S52) its hide off now: drawn
    }
    disp_lhide_n_ = (int)lc.hide.size();
    disp_lhide_off_ = (int)lc_off.size();
    disp_lback_n_ = (int)lc.push.size();
    disp_layers_on_ = lc.on;
    disp_vis_.clear();
    disp_hidden_.clear();
    disp_cutv_.clear();
    disp_unset_.clear();
    disp_keep_out_.clear();
    disp_keys_.clear();
    // 13.11.2026 (S58): the room's two-sided textures - every textured polygon of that page and palette, keyed or not (the
    // Studio's own pieces, the pieces of other rooms), a Two-sided of its own, as the game's bk_tex_two
    const std::set<std::pair<uint16_t, uint16_t>> ttex = two_sided_tex(D);
    auto tex_two = [&](const MTri& t) { return !ttex.empty() && (t.code & 4) != 0 && ttex.count({t.tpage, t.clut}) > 0; };
    // 06.12.2026 (S106, the review): a back of the Studio's own - the room's Two-sided texture or a decision's Two-sided, no
    // One-sided over it - is kept in Original as the game keeps it: not left out as facing away by an answer of before the mark
    auto studio_two = [&](size_t i, const PolyKey& k) {
        bool one = false, two = false;
        for (const PolyKey& q : {k, PolyKey{k.gp, 0, -1}}) {
            auto it = fxm.find(q);
            if (it == fxm.end()) continue;
            one = one || it->second.one;
            two = two || it->second.two;
        }
        return !one && (two || tex_two(disp_allm_[i]));
    };
    std::vector<MTri> vis;
    // 21.12.2026 (S180): each triangle drawn but for the view's own (the eye, Only picked) - the doubles go by it - and drawn
    std::vector<uint8_t> sh_room(disp_all_.size(), 0), sh_view(disp_all_.size(), 0);
    std::vector<uint64_t> marked_out;   // (S195) in a scene: what the room's marks leave out
    for (size_t i = 0; i < disp_all_.size(); i++) {
        const PolyKey& k = disp_all_keys_[i];
        bool show = true;
        if (k.tq) {
            const int a = vis_of(k);
            const bool by_script = scr && scr_set_only_ && i >= n_shown;   // Script's set: what the script hides at the tick is out
            const bool in_set = room_set(i, k);   // the room's set (S60: the same one the layers' hides go by)
            show = in_set;
            const auto bw = bo.find(k.gp);   // (S91) of the room's body the game does not draw: its why over a Keep or Hide's
            int why = in_set ? R_DRAWN : never.count(k.gp) ? R_NEVER : bw != bo.end() ? bw->second : by_script ? R_SCRIPT : R_UNSET;
            if (a == A_HIDE && bw == bo.end()) {
                if (show) disp_hidden_.push_back((int)i);
                show = false;
                why = in(user, k) ? R_HIDE_MINE : R_HIDE_RULE;
            }
            if (a == A_KEEP && bw == bo.end()) {
                if (!in_set) disp_keep_out_.push_back((int)i);   // (S102)
                show = true;
                why = R_DRAWN;
            }
            if (show && lc.hide.count(k)) {   // (S39) covered whole by a higher layer's polygons (the bake's hide: over a Keep in the game too)
                disp_hidden_.push_back((int)i);
                show = false;
                why = R_LAYER;
            }
            if (!in_set && !show) disp_unset_.push_back((int)i);   // Other pieces
            if (show && cut_cam >= 0 && !in(keep_p, k) &&
                (in(cut_p, k) || (near_places ? near_cut[i] != 0 : cut_by(cam, disp_allm_[i], zn, radius)))) {
                show = false;
                disp_cutv_.push_back((int)i);
                // (S96) his Hide in this camera (its own, else its whole group's), else the game's own cut
                why = cut_p.count(k) ? R_CAM_HIDE : in(cut_p, k) ? R_CAM_HIDE_GRP : R_CUT;
            }
            if (show && shape.on && !in(keep_p, k) && shape_cut[i]) {   // 07.11.2026; Draw here although cut wins over it, as in the game
                show = false;
                disp_cutv_.push_back((int)i);
                why = R_SHAPE;
            }
            if (show && !key_hid.empty() && in(key_hid, k)) {   // its group hidden at the tick
                show = false;
                disp_hidden_.push_back((int)i);
                why = R_KEY;
            }
            if (show && gd && a != A_KEEP && !in(user, k) && !in(keep_p, k) && !always.count(k.gp) && !force.count(k.gp) &&
                !piece_copy_key(k.gp)) {   // 4.6: as the game draws (S104: a copy - none of its answer)
                const int g = calc_class(*gd, k, as_baked);   // (S103) baked: none of the console's cut (S106: its backs stay)
                if (g == G_RULE || (g == G_WALK && !calc_moment_gp_.count(k.gp))) {   // (S53) not a piece the save is past or before
                    show = false;
                    disp_hidden_.push_back((int)i);
                    why = R_GAME;
                } else if (orig && g == G_CUT) {
                    show = false;
                    disp_cutv_.push_back((int)i);
                    why = R_CUT;
                } else if (orig && g == G_BACK && crules.side_of(k) != 2 && (crules.side_of(k) == 1 || !studio_two(i, k))) {
                    // (S96) Two-sided in this camera: its back drawn; (S106, the review) a back of the Studio's own too (the
                    // room's Two-sided texture, a decision's Two-sided), but One-sided in this camera
                    show = false;
                    why = R_BACK_ORIG;
                }
            }
            auto rs = disp_res_.find(k);   // a polygon's triangles (a quad's two, its piece at two places): drawn when one is
            if (rs == disp_res_.end()) disp_res_[k] = why;
            else if (why == R_DRAWN) rs->second = R_DRAWN;
            if (st_now && (why == R_HIDE_MINE || why == R_HIDE_RULE || why == R_NEVER || why == R_BODY || why == R_BODY_GAME || why == R_LAYER)) marked_out.push_back(ride_tri_key(disp_all_[i]));
            sh_room[i] = show ? 1 : 0;   // (S180)
            if (disp_eye_off(k) || (disp_only_ && disp_gsel_ && k.gp != disp_gsel_)) show = false;   // (S38a: taken out - its piece's eye)
        } else if (disp_only_ && disp_gsel_) show = false;
        sh_view[i] = show ? 1 : 0;
    }
    // 25.12.2026 (S195, the player in ST60F's lift scene: "the light goes out in the middle of it, and it stays out though they ride
    // on... the textures change a little"): the script makes the walls of the way anew there, painted yellow, over a dark version of
    // the floor's walls at the same place; the console paints the later one over, the game leaves the other out (DC_ROOM_PAINTED), and
    // the view drew both by depth - the dark one was seen. So of two versions of a place the scene shows the one the game does: all of
    // a version painted over whole; of one painted over in part - what is, of a piece the game moves or changes (the still pieces of a
    // baked room it draws by the bake, all of them)
    if (st_now) {
        std::sort(marked_out.begin(), marked_out.end());
        marked_out.erase(std::unique(marked_out.begin(), marked_out.end()), marked_out.end());
        const RidePainted* pt = scr_painted(L, scr_tick_, marked_out);
        std::map<uint32_t, bool> still;
        std::set<PolyKey> over, seen;
        for (size_t i = 0; pt && i < disp_all_.size() && i < scr_src_.size(); i++) {
            const int s = scr_src_[i];
            const PolyKey& k = disp_all_keys_[i];
            if (!sh_room[i] || !k.tq) continue;
            bool out = s >= 0 && s < kVmSections && !pt->off[s].empty() && std::binary_search(pt->off[s].begin(), pt->off[s].end(), ride_tri_key(disp_all_[i]));
            if (out && !pt->whole[s]) {
                auto it = still.find(k.gp);
                if (it == still.end()) it = still.emplace(k.gp, group_dyn_word(L, k.gp).empty()).first;
                out = !it->second;
            }
            if (!out) {
                seen.insert(k);
                continue;
            }
            sh_room[i] = sh_view[i] = 0;
            disp_hidden_.push_back((int)i);
            over.insert(k);
        }
        for (const PolyKey& k : over)
            if (!seen.count(k)) disp_res_[k] = R_PAINTED;
    }
    // 21.12.2026 (S180): Hide doubles - a double under one of its group drawn over it out (doubles_of: the room's triangles where the
    // pieces stand, the marks' moves not counted)
    disp_doubles_.clear();
    if (doubles_on(D)) {
        std::set<PolyKey> on;
        for (size_t i = 0; i < disp_all_.size(); i++)
            if (sh_room[i] && disp_all_keys_[i].tq) on.insert(disp_all_keys_[i]);
        doubles_of(disp_all_, disp_all_keys_, [&](const PolyKey& q) { return on.count(q) > 0; },
                   [&](const std::vector<const MTri*>& t) { return dbl_solid(L, t); }, disp_doubles_);
        for (size_t i = 0; i < disp_all_.size(); i++) {
            const PolyKey& k = disp_all_keys_[i];
            if (!sh_room[i] || !k.tq || !disp_doubles_.count(k)) continue;
            sh_view[i] = 0;
            disp_hidden_.push_back((int)i);
            disp_res_[k] = R_DOUBLE;
        }
    }
    for (size_t i = 0; i < disp_all_.size(); i++) {
        if (!sh_view[i]) continue;
        disp_vis_.push_back((int)i);
        vis.push_back(disp_allm_[i]);
        disp_keys_.push_back(disp_all_keys_[i]);
    }
    // Two-sided: its back drawn (its polygon's mark or its piece's)
    disp_mesh_ = std::move(vis);
    disp_mesh_src_ = disp_vis_;
    disp_mesh_fx_.assign(disp_mesh_.size(), View3D::TriFx());
    disp_mesh_cat_.assign(disp_mesh_.size(), 0);
    // 13.11.2026 (S52, plan 4.9 p.2): a triangle's move in disp_allm_ (its polygon's: Pull, Push, a rule's, a layer's behind) -
    // the view draws it with the game's depth step of a Studio's depth decision (View3D::TriFx::mv)
    auto mv_of = [&](int i, float* o) {
        o[0] = o[1] = o[2] = 0;
        if (i < 0 || i >= (int)disp_allm_.size() || i >= (int)disp_all_.size()) return;
        const MVert& a = disp_allm_[(size_t)i].v[0];
        const MVert& b = disp_all_[(size_t)i].v[0];
        o[0] = (float)a.x - (float)b.x;
        o[1] = (float)a.y - (float)b.y;
        o[2] = (float)a.z - (float)b.z;
    };
    for (size_t n = 0; n < disp_mesh_.size(); n++) {
        const PolyKey& k = disp_keys_[n];
        if (tex_two(disp_mesh_[n])) disp_mesh_fx_[n].two_sided = true;
        if (!k.tq) continue;
        mv_of(disp_mesh_src_[n], disp_mesh_fx_[n].mv);
        for (const PolyKey& q : {k, PolyKey{k.gp, 0, -1}}) {
            auto it = fxm.find(q);
            if (it != fxm.end() && it->second.two) disp_mesh_fx_[n].two_sided = true;
        }
        disp_mesh_fx_[n].zback = disp_zb_.count(k) > 0;   // (S45) a twin that loses: in place, behind by depth
    }
    // what the view only finds (not drawn; outlined): with Show hidden - what a mark, a rule or the cut leaves out (to keep it),
    // with Other pieces - what the room's set does not draw (to show it); both sides, the eye and Only picked of the list as for
    // the drawn
    // 07.11.2026 (player: "show all the pieces of the room at once"): with Show all they are drawn as the drawn ones are (their
    // own two sides), outlined by what leaves them out
    auto ghost = [&](int i, uint8_t cat) {
        const PolyKey& k = disp_all_keys_[i];
        if (disp_eye_off(k) || (disp_only_ && disp_gsel_ && k.gp != disp_gsel_)) return;
        disp_mesh_.push_back(disp_allm_[i]);
        View3D::TriFx f;
        f.ghost = f.two_sided = true;
        if (disp_show_all_) {
            f.ghost = f.two_sided = false;
            for (const PolyKey& q : {k, PolyKey{k.gp, 0, -1}}) {
                auto it = fxm.find(q);
                if (it != fxm.end() && it->second.two) f.two_sided = true;
            }
            if (tex_two(disp_allm_[i])) f.two_sided = true;   // (S58)
            f.zback = disp_zb_.count(k) > 0;
            mv_of(i, f.mv);   // (S52) as the drawn
        }
        disp_mesh_fx_.push_back(f);
        disp_mesh_cat_.push_back(cat);
        disp_keys_.push_back(k);
        disp_mesh_src_.push_back(i);
    };
    if (disp_ghost_ || disp_show_all_) {
        for (int i : disp_hidden_) ghost(i, 1);
        for (int i : disp_cutv_) ghost(i, 2);
    }
    if (disp_other_ || disp_show_all_)
        for (int i : disp_unset_) ghost(i, 3);
    else if (!scr)   // (S59) a piece only an event shows: a ghost with Other pieces off too - the game does not draw it (S60: or a scene)
        for (int i : disp_unset_)
            if (ev_only(disp_all_keys_[i].gp) || scene_piece(disp_all_keys_[i].gp)) ghost(i, 3);
    // 09.11.2026 (S36): the backs the game's own view draws by the texture (twosided.h) - of what is drawn (a hidden twin does
    // not take its pair's back away: the game does not draw it)
    {
        std::vector<MTri> drawn;
        std::vector<size_t> at;
        for (size_t n = 0; n < disp_mesh_.size(); n++)
            if (!disp_mesh_fx_[n].ghost) { drawn.push_back(disp_mesh_[n]); at.push_back(n); }
        const std::vector<uint8_t> why = two_sided_rule(drawn, room_vram(L), two_sided_room_code(L.c.file->stem), &ts_cache_);
        for (size_t k = 0; k < at.size() && k < why.size(); k++) disp_mesh_fx_[at[k]].tex_two = two_sided_back(why[k]);
    }
    // 19.11.2026 (S76, the player: "to make the texture one-sided on the picked polygons... just during a cutscene"): a group of a
    // cutscene One-sided at the tick - only its front, whatever makes it two-sided (its mark, the room's two-sided texture, the
    // game's own rule): no back in either view (the game: the scene's key "one_sided")
    std::set<PolyKey> key_one;   // (S79: they stay one-sided whatever the cutscene's textures say, below)
    if (scr) {
        scr_hidden_now(D, key_one, 1);
        if (!key_one.empty())
            for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++)
                if (!disp_mesh_fx_[n].ghost && in(key_one, disp_keys_[n])) disp_mesh_fx_[n].two_sided = disp_mesh_fx_[n].tex_two = false;
    }
    // 20.11.2026 (S77, the player: "on the Two-sided button... clicked once - two-sided, clicked again - one-sided"; "such an
    // option is needed in the ordinary editing too"): a polygon's (or its piece's) One-sided mark - only its front, whatever makes
    // it two-sided (the room's two-sided texture, the game's own rule), in both views, under any camera (the game: the mark
    // "one_sided" of the bake)
    for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++) {
        if (disp_mesh_fx_[n].ghost || !disp_keys_[n].tq) continue;
        for (const PolyKey& q : {disp_keys_[n], PolyKey{disp_keys_[n].gp, 0, -1}}) {
            auto it = fxm.find(q);
            if (it == fxm.end() || !it->second.one) continue;
            disp_mesh_fx_[n].one = true;
            disp_mesh_fx_[n].two_sided = disp_mesh_fx_[n].tex_two = false;
        }
    }
    // 20.11.2026 (S78, the player: "the same switch in the textures' editor: two-sided or not, or one-sided"): the room's one-sided
    // textures - every textured polygon of that page and palette (keyed or not) only its front, whatever the game's own rule makes
    // it two-sided; a polygon's own Two-sided mark (or its piece's) still draws its back (the game: "one_sided_tex" of the bake)
    // 20.11.2026 (S79, the player: "to set apart that in the cutscenes a texture, or all the textures in this room, are one-sided or
    // two-sided... a particular cutscene picked"): Page through at a tick of a cutscene - its sides over the room's textures: its
    // texture, its All, every cutscene's texture, their All (roombake.h scene_sides); its group's One-sided key over them.
    // 20.11.2026 (S80, the player: "All one-sided - all become one-sided. It is just a rule, and it acts. And by default my 373
    // marks stand until I change them"): the cutscene's sides over a polygon's own One-sided and Two-sided marks too (the room's
    // default); the room's one-sided texture (S78) under its own Two-sided mark as before
    const std::set<std::pair<uint16_t, uint16_t>> otex = one_sided_tex(D);
    const SceneSides ss = scr ? scene_sides(D, scr_scene_id_now()) : SceneSides();
    if (!otex.empty() || ss.any())
        for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++) {
            const MTri& t = disp_mesh_[n];
            if (disp_mesh_fx_[n].ghost) continue;
            const bool tx = (t.code & 4) != 0;
            int side = ss.side(t.tpage, t.clut, tx);   // (S79)
            const bool scene = side != 0;   // (S80) the cutscene's: over the polygon's own marks
            if (!side && tx && otex.count({t.tpage, t.clut})) side = 1;   // (S78)
            if (!side) continue;
            if (!scene && disp_keys_[n].tq) {   // (S78) the room's one-sided texture: its own Two-sided mark keeps its back
                bool own = false;
                for (const PolyKey& q : {disp_keys_[n], PolyKey{disp_keys_[n].gp, 0, -1}}) {
                    auto it = fxm.find(q);
                    if (it != fxm.end() && it->second.two && !it->second.one) own = true;
                }
                if (own) continue;
            }
            if (side == 1) {
                disp_mesh_fx_[n].one = true;
                disp_mesh_fx_[n].two_sided = disp_mesh_fx_[n].tex_two = false;
            } else if (!in(key_one, disp_keys_[n])) {   // (S79) two-sided in the cutscene: its back (S80: its own One-sided mark too)
                disp_mesh_fx_[n].one = false;
                disp_mesh_fx_[n].two_sided = true;
            }
        }
    // 02.12.2026 (S96): his side in this camera of Original (In camera N of the Marks) - over every other side: One-sided only its
    // front (whatever makes it two-sided), Two-sided its back too (over its One-sided mark, a one-sided texture, a cutscene's side,
    // the game's own rule); the game: "one" / "two" of the camera's entry of "orig_cut"
    if (!crules.side.empty())
        for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++) {
            if (disp_mesh_fx_[n].ghost || !disp_keys_[n].tq) continue;
            const int s = crules.side_of(disp_keys_[n]);
            if (s == 1) {
                disp_mesh_fx_[n].one = true;
                disp_mesh_fx_[n].two_sided = disp_mesh_fx_[n].tex_two = false;
            } else if (s == 2) {
                disp_mesh_fx_[n].one = false;
                disp_mesh_fx_[n].two_sided = true;
            }
        }
    // 09.12.2026 (S113): the bake's smoothing as the game draws it, in either type (smooth_fx); disp_mesh_ keeps the room's colours
    smooth_n_ = smooth_fx(L, disp_mesh_, nullptr, disp_mesh_sm_, disp_mesh_fx_);
    v3d_.set_mesh(disp_mesh_sm_.empty() ? disp_mesh_ : disp_mesh_sm_, room_vram(L), keep_view, &disp_mesh_fx_);
    disp_view_gen_ = v3d_.mesh_gen();   // 14.12.2026 (S130): lights_game lights this list (the Light list over the view)
    // 07.11.2026: the cut shape orange (in the scene's view too); in a shot of the script's camera the free view also has its
    // eye's path through the shot (cyan) and a cross where it is now
    disp_lines_.clear();
    shape.lines(disp_lines_, 1.0f, 0.55f, 0.12f);
    disp_scene_lines_ = disp_lines_;
    if (scr && sref.kind == 2 && scr_.tl) {
        const int s = scr_shot_of(scr_tick_);
        const std::vector<VmCamera>& cs = scr_.tl->cams;
        if (s >= 0)
            for (int t = scr_.shots[s].from; t < scr_.shots[s].to && t + 1 < (int)cs.size(); t++) {
                const float* a = cs[t].eye;
                const float* b = cs[t + 1].eye;
                if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) continue;
                disp_lines_.insert(disp_lines_.end(), {a[0], a[1], a[2], 0.3f, 0.9f, 1.0f, b[0], b[1], b[2], 0.3f, 0.9f, 1.0f});
            }
        const float* e = sref.eye;
        for (int k = 0; k < 3; k++) {
            float p0[3] = {e[0], e[1], e[2]}, p1[3] = {e[0], e[1], e[2]};
            p0[k] -= 120;
            p1[k] += 120;
            disp_lines_.insert(disp_lines_.end(), {p0[0], p0[1], p0[2], 1.0f, 1.0f, 1.0f, p1[0], p1[1], p1[2], 1.0f, 1.0f, 1.0f});
        }
    }
    v3d_.set_lines(disp_lines_);
    pick_fill(L, disp_mesh_, std::vector<int>(), disp_mesh_.size(), disp_mesh_.size(), json::array(), &disp_mesh_fx_);
    disp_pick_gen_ = pick_gen_;
    disp_key_ = disp_view_key(L);
    disp_okey_.clear();
    if (sel_.k == K_SCRIPT) scenario_refresh(L);   // 13.12.2026 (S125): the Script page pages through - its marks over this room
}

// 29.11.2026 (S91, ST504; the player: "this room... with spoilt textures... it is unclear whether it is that room or not. It must
// be checked, so that the studio shows just the room it should"; the main session's note WORK_2026-11-28_SLOTS\FOR_STUDIO.md,
// 3): the studio reads each polygon's palette as the game does - the noise is the room block's group 10001C, a second copy of
// the whole room with crossed palette rows (page 95 on row 506, page 85 on row 505), which no piece of the script names: the
// console never draws it, nor does the game (since 21.11 its room body takes such a group only as the player set it up), but
// both views drew every such group at the room's zero. Now both draw the room's body as the game's md_body_put (roombake.h
// room_body_out): a group no piece names - at the room's zero only as the player set it up (Show, or Game with any mark of his
// on it - of any kind, one that hides a polygon too), never a model the game places itself (around the room's origin); Hide -
// Never, as before. The room's own Show and marks: a scene's do not make the room's body (nor in the game). A rule of the
// game's, no list of rooms
static const char* body_why_text(int why) {
    return why == R_BODY_GAME
               ? "not drawn: a model the game places itself (its polygons around the room's origin, or under 3 of them) -\n"
                 "the game puts it in place or keeps it hidden, it draws no copy of it at the room's zero (Show neither)"
               : "not drawn: no piece of the script places it, and the game does not draw it at the room's zero\n"
                 "(Show draws it there, in the game too; so does Game with any mark of yours on its polygons,\n"
                 "even one that hides a polygon)";
}

std::map<uint32_t, int> App::disp_body_out(Loaded& L, const json& D) {
    std::map<uint32_t, int> out;
    if (!L.c.is_room || disp_.groups.empty()) return out;
    DispRoom& r = disp_;   // its groups - of L's room (disp_open)
    // as room_body_tris names them: the script's pieces and the item models - made again only when one of them changes
    if (!r.body_made || r.body_f != L.c.file || r.body_script != L.ed.script || r.body_pieces != L.ed.pieces || r.body_items != L.ed.items) {
        r.body_names = L.ed.pieces;
        for (auto& m : room_item_models(L.c, L.ed.script, L.ed.items)) r.body_names.push_back(m);
        r.body_f = L.c.file;
        r.body_script = L.ed.script;
        r.body_pieces = L.ed.pieces;
        r.body_items = L.ed.items;
        r.body_made = true;
    }
    for (const auto& [gp, w] : room_body_out(L.c, r.groups, room_unnamed_groups(L.c, r.body_names), D)) out[gp] = w == 2 ? R_BODY_GAME : R_BODY;
    return out;
}

// 10.11.2026 (S37h, player: "in Display I edit the rooms and bake them, but the changes do not show in the other modes... in the
// other modes the room shows as I changed it in Display"): the room's own triangles of the other pages' view (room_view_tris: out
// with its src, in step) as Display's Modern draws them from the same doc, saved or not - the pieces Never leaves out, what the
// marks hide (Keep - drawn), the decisions of the rules on in Modern, the moves for real (Pull / Push; Original position - none),
// two - the marks' Two-sided (1) and, S45, a twin that loses (twin_lose) in place, behind by depth (4).
// Not the game's set: the other pages keep every piece of the room
// (what the script places at another moment too); nor Original's cut, Page through or what only Display's view does (the eye,
// Show hidden, As the game draws). The pieces of other rooms (no group of this room) stay as they are
void App::disp_view_compose(Loaded& L, std::vector<MTri>& out, std::vector<int>& src, std::vector<uint8_t>& two,
                             std::vector<std::array<float, 3>>* mv) {
    two.assign(out.size(), 0);
    if (mv) mv->clear();   // (S52) none - no moves
    if (!L.c.is_room || !L.c.file || out.empty() || room_st(L.c.file->stem).empty()) return;
    disp_open(L);   // the doc as Display edits it (the room's bake read back when Display has not been opened), its groups, export
    const json& D = L.ed.disp;
    if (!D.is_object() || disp_.groups.empty()) return;
    std::set<uint32_t> never;
    for (const json& p : arr_of(D, "pieces")) {
        uint32_t gp = 0;
        if (hex_parse(sval(p, "gp"), gp) && sval(p, "show") == "never") never.insert(gp);
    }
    const std::map<uint32_t, int> bo = disp_body_out(L, D);   // 29.11.2026 (S91): the room's body the game does not draw
    std::set<PolyKey> user, home;
    std::map<PolyKey, int> visa;
    std::map<PolyKey, MarkFx> fxm;
    auto note = [&](const PolyKey& k, const std::string& m, double value, const json* mk) {   // as disp_refresh's
        const int c = act_code(m);
        if (c == A_HIDE || c == A_KEEP) {
            int& v = visa[k];
            if (v != A_HIDE) v = c;   // a hide wins
        }
        fx_add(fxm[k], m, value, mk);
    };
    {   // one mark of each kind a polygon (the bake's own "from" ones are made of these)
        std::map<PolyKey, std::map<int, const json*>> um;
        for (const json& mk : arr_of(D, "marks")) {
            PolyKey k;
            if (!mk.contains("from") && poly_from(mk, k)) um[k][mark_kind(sval(mk, "mark"))] = &mk;
        }
        for (auto& [k, kinds] : um)
            for (auto& [kind, mk] : kinds) {
                (kind == 5 ? home : user).insert(k);
                note(k, sval(*mk, "mark"), mk->contains("value") ? num_of(*mk, "value") : 2.0, mk);
            }
    }
    auto in = [](const std::set<PolyKey>& s, const PolyKey& k) { return s.count(k) > 0 || s.count(PolyKey{k.gp, 0, -1}) > 0; };
    std::vector<PolyKey> keys;   // the room's polygons (made once: the layers, the moves)
    auto keys_of = [&]() {
        if (keys.size() == out.size()) return;
        keys.assign(out.size(), PolyKey());
        for (size_t i = 0; i < out.size(); i++)
            if (!poly_of(disp_.groups, out[i], keys[i]) && !copy_key_of(out[i], keys[i])) keys[i] = PolyKey();   // (S104, review) a copy's too
    };
    LayerCut lc;   // 12.11.2026 (S39): the pieces' layers, as Display's
    if (layers_live(D)) {   // 13.11.2026 (S52): of the whole room; the hides only while a higher layer is here, as Display's
        const std::vector<MTri> body = room_body_tris(L, false, nullptr, true);
        std::vector<PolyKey> bk(body.size());
        for (size_t i = 0; i < body.size(); i++)
            if (!poly_of(disp_.groups, body[i], bk[i])) bk[i] = PolyKey();
        layer_cut_doc(L.c, body, bk, D, disp_.ex.ok ? &disp_.ex : nullptr, lc);
        // 14.11.2026 (S60): in force while a piece of a higher layer is drawn on this page - its pieces at the state and with
        // Dynamic as it shows them, but Never (groups_here left out a piece only a scene shows, drawn here: the wall through
        // ST204's safe of layer 1)
        std::set<uint32_t> here;
        keys_of();
        for (const PolyKey& k : keys)
            if (k.tq && !never.count(k.gp) && !bo.count(k.gp)) here.insert(k.gp);   // (S91) nor the body the game does not draw
        std::set<PolyKey> off;
        layer_lift(D, here, lc, off);
    }
    const auto game = disp_game_rules();
    const json set = D.value("rules", json::object());
    for (const ExpDecision& d : disp_dec_) {   // the export's and the calculation's, the rules on in Modern
        std::string v;
        if (set.contains(d.rule) && set[d.rule].is_string()) v = set[d.rule].get<std::string>();
        else if (game.count(d.rule)) v = game.at(d.rule);
        else v = d.rule.rfind("user:", 0) == 0 || !d.dry ? "1" : "0";
        if (!rule_on(v) || !mode_has(d.modes, 1) || in(user, d.k)) continue;
        const std::string dm = mark_of_act(d.act);
        if (is_move(dm) && in(home, d.k)) continue;
        if (lc.win.count(d.k) && (act_code(dm) == A_HIDE || is_move(dm) || dm == "move")) continue;   // (S39) on top by its layer
        if (lc.push.count(d.k) && (is_move(dm) || dm == "move")) continue;   // (S39) behind by its layer: the layer places it
        note(d.k, dm, d.value, nullptr);
    }
    for (const auto& [k, v] : lc.push) {   // (S39) behind a higher layer's polygon
        MarkFx& f = fxm[k];
        for (int e = 0; e < 3; e++) f.move[e] += v[e];
    }
    // 13.11.2026 (S58): the room's two-sided textures - every textured polygon of that page and palette (the Studio's own pieces
    // too), a Two-sided of its own, as the game's bk_tex_two
    const std::set<std::pair<uint16_t, uint16_t>> ttex = two_sided_tex(D);
    auto tex_two = [&](const MTri& t) { return !ttex.empty() && (t.code & 4) != 0 && ttex.count({t.tpage, t.clut}) > 0; };
    // 20.11.2026 (S78): the room's one-sided textures - only the front, but of a polygon with its own Two-sided mark
    const std::set<std::pair<uint16_t, uint16_t>> otex = one_sided_tex(D);
    auto tex_one = [&](const MTri& t) { return !otex.empty() && (t.code & 4) != 0 && otex.count({t.tpage, t.clut}) > 0; };
    // 20.11.2026 (S79): the room's Textures with Sides for a cutscene (or every cutscene) - the view beside them shows the room as
    // in it (its textures and All over the room's; no tick, so no group keys): ui_textures.cpp tex_scope_
    const SceneSides ss = sel_.k == K_PTEX && tex_scope_f_ == L.c.file && !tex_scope_.empty() ? scene_sides(D, tex_scope_) : SceneSides();
    auto side_of = [&](const MTri& t) { return ss.side(t.tpage, t.clut, (t.code & 4) != 0); };
    // 21.12.2026 (S180): Display's doubles out (Hide doubles; drawn - no Hide of a mark or a rule, its piece not Never, no layer's hide)
    std::map<PolyKey, PolyKey> dbl;
    if (doubles_on(D)) {
        keys_of();
        doubles_of(
            out, keys,
            [&](const PolyKey& k) {
                if (bo.count(k.gp) || lc.hide.count(k)) return false;
                auto v = visa.find(k);
                if (v == visa.end()) v = visa.find(PolyKey{k.gp, 0, -1});
                const int a = v != visa.end() ? v->second : (int)A_NONE;
                return !(a == A_HIDE || (a != A_KEEP && never.count(k.gp)));
            },
            [&](const std::vector<const MTri*>& t) { return dbl_solid(L, t); }, dbl);
    }
    if (never.empty() && fxm.empty() && lc.hide.empty() && dbl.empty()) {   // nothing of Display changes the room (but its two- and one-sided textures)
        // 29.11.2026 (S91): but the room's body the game does not draw - out, nothing moved (as the full way below leaves it with
        // no marks: room_moves maps the whole room for nothing)
        if (!bo.empty()) keys_of();
        const bool st = src.size() == out.size();
        size_t w = 0;
        for (size_t i = 0; i < out.size(); i++) {
            if (!bo.empty() && keys[i].tq && bo.count(keys[i].gp)) continue;
            uint8_t t = 0;
            const int sd = side_of(out[i]);   // (S79)
            if (sd == 2 || (!sd && tex_two(out[i]))) t |= 1;
            if (sd == 1 || (!sd && tex_one(out[i]))) t |= 8;   // (S78)
            if (w != i) {
                out[w] = out[i];
                if (st) src[w] = src[i];
            }
            two[w++] = t;
        }
        out.resize(w);
        if (st) src.resize(w);
        two.resize(w);
        return;
    }
    keys_of();
    RoomMoves rm;
    room_moves(L.c, out, keys, fxm, rm);
    auto pick = [](const auto& m, const PolyKey& k) {
        auto it = m.find(k);
        return it != m.end() ? it : m.find(PolyKey{k.gp, 0, -1});
    };
    const bool step = src.size() == out.size();
    if (mv) mv->assign(out.size(), {0.0f, 0.0f, 0.0f});
    size_t w = 0;
    for (size_t i = 0; i < out.size(); i++) {
        const PolyKey& k = keys[i];
        bool two_i = false, one_i = false;
        if (k.tq) {
            if (bo.count(k.gp)) continue;   // (S91) the game draws no copy of it at the room's zero (a Keep of it does not either)
            auto v = pick(visa, k);
            const int a = v != visa.end() ? v->second : (int)A_NONE;
            if (a == A_HIDE || (a != A_KEEP && never.count(k.gp))) continue;
            if (lc.hide.count(k)) continue;   // (S39) covered whole by a higher layer's polygons
            if (dbl.count(k)) continue;       // (S180) a double under one of its group
            for (const PolyKey& q : {k, PolyKey{k.gp, 0, -1}}) {
                auto f = fxm.find(q);
                if (f != fxm.end() && f->second.two) two_i = true;
                if (f != fxm.end() && f->second.one) one_i = true;   // (S77)
            }
        }
        const bool own_two = two_i && !one_i;   // (S78) its own Two-sided mark (or its piece's)
        const int sd = side_of(out[i]);   // (S79) the cutscene's the Textures show - over the room's textures (S80: over its own marks too)
        if (sd == 2) {
            two_i = true;
            one_i = false;
        } else if (sd == 1)
            one_i = true;
        else {
            if (!two_i && tex_two(out[i])) two_i = true;   // (S58) its texture two-sided in this room
            if (!own_two && tex_one(out[i])) one_i = true;   // (S78) its texture one-sided in this room: its own Two-sided over it
        }
        if (one_i) two_i = false;   // (S77) One-sided: only its front, whatever else
        if (mv && i < rm.moved.size()) {   // (S52) its move: the game's depth step of it (before out[w] takes the moved one)
            const MVert& a = rm.moved[i].v[0];
            const MVert& b = out[i].v[0];
            (*mv)[w] = {(float)a.x - (float)b.x, (float)a.y - (float)b.y, (float)a.z - (float)b.z};
        }
        out[w] = i < rm.moved.size() ? rm.moved[i] : out[i];
        if (step) src[w] = src[i];
        two[w] = (uint8_t)((two_i ? 1 : 0) | (k.tq && rm.zb.count(k) ? 4 : 0) | (one_i ? 8 : 0));   // 4 (S45): a twin that loses - in place, behind by depth; 8 (S77) One-sided
        w++;
    }
    out.resize(w);
    if (step) src.resize(w);
    two.resize(w);
    if (mv) mv->resize(w);
}

void App::disp_outlines() {
    // 13.12.2026 (S125): the Script page pages through - its marks are the script's: the polygons' marks (Edit Mesh's) not outlined
    const bool hl = disp_hl_ && sel_.k != K_SCRIPT;
    std::string key = disp_key_ + strfmt("|%d|", (int)hl) + (disp_twin_hov_.tq ? poly_name(disp_twin_hov_) : std::string()) + "|";
    for (const PolyKey& k : disp_sel_) key += poly_name(k) + ",";
    if (key == disp_okey_ && (v3d_.outlines() > 0 || disp_sel_.empty())) return;
    disp_okey_ = key;
    // 06.11.2026: of the moved room (the marks' moves are in the corners), the hidden, the cut and Other pieces too
    View3D::Outline by[8], sel, other, gone, hov, dyn;
    // (13.11.2026, S52: mv - its polygon's move as the picture draws it, View3D::TriFx::mv: the mask with the same depth step)
    auto put = [](View3D::Outline& o, const MTri& t, const float* mv) {
        for (int k = 0; k < 3; k++) o.tris.insert(o.tris.end(), {(float)t.v[k].x, (float)t.v[k].y, (float)t.v[k].z});
        for (int k = 0; k < 3; k++) o.mv.insert(o.mv.end(), {mv ? mv[0] : 0.0f, mv ? mv[1] : 0.0f, mv ? mv[2] : 0.0f});
    };
    auto fmv = [&](size_t n) -> const float* { return n < disp_mesh_fx_.size() ? disp_mesh_fx_[n].mv : nullptr; };
    // 13.11.2026 (S50, the player: "see and know what is static and what is dynamic"): the pieces the game changes
    for (size_t n = 0; n < disp_mesh_.size() && n < disp_mesh_src_.size(); n++) {
        const int i = disp_mesh_src_[n];
        if (i >= 0 && i < (int)disp_all_dyn_.size() && disp_all_dyn_[(size_t)i]) put(dyn, disp_mesh_[n], fmv(n));
    }
    auto act_of = [&](const PolyKey& k) {
        auto it = disp_act_.find(k);
        if (it != disp_act_.end()) return it->second;
        it = disp_act_.find(PolyKey{k.gp, 0, -1});
        return it != disp_act_.end() ? it->second : (int)A_NONE;
    };
    for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++) {
        const MTri& t = disp_mesh_[n];
        const PolyKey& k = disp_keys_[n];
        const int cat = n < disp_mesh_cat_.size() ? disp_mesh_cat_[n] : 0;
        if (!k.tq) continue;
        const float* m = fmv(n);
        if (disp_sel_.count(k)) put(sel, t, m);
        if (disp_twin_hov_.tq && k == disp_twin_hov_) put(hov, t, m);
        if (cat == 1) put(by[A_HIDE], t, m);
        else if (cat == 2) put(by[A_CUT], t, m);
        else if (cat == 3) put(other, t, m);
        else if (hl) {
            const int a = act_of(k);
            if (a > A_HIDE) put(by[a], t, m);
        }
    }
    // a picked polygon the mesh does not have (Show hidden, Other pieces off; the eye of the list): outlined where it is
    auto meshed = [&](int i, bool on) {
        const uint32_t gp = disp_all_keys_[i].gp;
        return on && !disp_eye_off(disp_all_keys_[i]) && !(disp_only_ && disp_gsel_ && gp != disp_gsel_);
    };
    for (int w = 0; w < 3; w++)
        for (int i : w == 0 ? disp_hidden_ : w == 1 ? disp_cutv_ : disp_unset_)
            if (disp_sel_.count(disp_all_keys_[i]) && !meshed(i, w < 2 ? disp_ghost_ : disp_other_))
                put(sel, i < (int)disp_allm_.size() ? disp_allm_[i] : disp_all_[i], nullptr);
    if (disp_twin_hov_.tq && hov.tris.empty())   // 07.11.2026: the row of At this place under the mouse, where it is
        for (size_t i = 0; i < disp_all_keys_.size(); i++)
            if (disp_all_keys_[i] == disp_twin_hov_) put(hov, i < disp_allm_.size() ? disp_allm_[i] : disp_all_[i], nullptr);
    for (const MTri& t : scr_gone_) put(gone, t, nullptr);   // 06.11.2026 (R5): what the last change of the script took away or moved
    std::vector<View3D::Outline> o;
    auto add = [&](View3D::Outline& s, const float* c, int px) {
        if (s.tris.empty()) return;
        s.col[0] = c[0]; s.col[1] = c[1]; s.col[2] = c[2]; s.col[3] = 1.0f;
        s.px = px;
        o.push_back(std::move(s));
    };
    add(dyn, kDynCol, 1);   // (S50) under the marks' outlines
    for (int a = A_HIDE; a <= A_CUT; a++) add(by[a], kActCol[a], 2);
    add(other, kOtherCol, 2);
    static const float kGone[3] = {0.3f, 0.95f, 1.0f};
    add(gone, kGone, 2);
    add(sel, kActCol[A_NONE], 3);
    static const float kHov[3] = {1.0f, 1.0f, 0.25f};
    add(hov, kHov, 4);
    v3d_.set_outlines(o);
    if (v3d_scene_ok_) v3d_scene_.set_outlines(o);   // R6: the game's camera view shows them too
}

// 07.11.2026 (player: "clicking a polygon that z-fights with another, I pick both"): the polygon of disp_all_[i] (its triangles
// there: a quad's two) and the polygons at its place - in its plane over it (twin_same: as the game's DC_ZF_TOL), facing its
// way, of every piece, drawn or not, where the pieces stand (the marks' moves not counted); it first, the rest in order
std::vector<PolyKey> App::disp_twins_at(int i) {
    std::vector<PolyKey> r;
    const int n = (int)std::min(disp_all_.size(), disp_all_keys_.size());
    if (i < 0 || i >= n || !disp_all_keys_[i].tq) return r;
    const PolyKey k = disp_all_keys_[i];
    if (piece_copy_key(k.gp)) return {k};   // (S104) a piece's copy: no twins (no move of it)
    std::vector<int> mine = {i};
    for (int j = 0; j < n; j++) {   // a quad's other half: its polygon, two corners shared
        if (j == i || !(disp_all_keys_[j] == k)) continue;
        int sh = 0;
        for (const MVert& a : disp_all_[j].v)
            for (const MVert& b : disp_all_[i].v) sh += a.x == b.x && a.y == b.y && a.z == b.z;
        if (sh >= 2) mine.push_back(j);
    }
    std::set<PolyKey> got;
    for (int j = 0; j < n; j++) {
        const PolyKey& q = disp_all_keys_[j];
        if (!q.tq || piece_copy_key(q.gp) || q == k || got.count(q)) continue;
        for (int m : mine)
            if (twin_same(disp_all_[m], disp_all_[j])) {
                got.insert(q);
                break;
            }
    }
    r.push_back(k);
    r.insert(r.end(), got.begin(), got.end());
    return r;
}
bool App::disp_twin_pair(const PolyKey& a, const PolyKey& b) {
    const size_t n = std::min(disp_all_.size(), disp_all_keys_.size());
    std::vector<size_t> ta, tb;
    for (size_t j = 0; j < n; j++) {
        if (disp_all_keys_[j] == a) ta.push_back(j);
        else if (disp_all_keys_[j] == b) tb.push_back(j);
    }
    for (size_t x : ta)
        for (size_t y : tb)
            if (twin_same(disp_all_[x], disp_all_[y])) return true;
    return false;
}
// row drawn at its place (Keep; its piece's others there that do not overlap it - its own, drawn with it), the others hidden;
// -1: their marks of hide / keep and of twins go (as the room and the rules have them)
void App::disp_twin_choose(RoomEdit& E, json& M, int row) {
    const std::set<PolyKey> rows(disp_twins_.begin(), disp_twins_.end());
    std::set<PolyKey> on;
    if (row >= 0 && row < (int)disp_twins_.size()) {
        const PolyKey w = disp_twins_[row];
        on.insert(w);
        for (const PolyKey& q : disp_twins_)
            if (q.gp == w.gp && !(q == w) && !disp_twin_pair(q, w)) on.insert(q);
    } else
        row = -1;
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        const int kind = mark_kind(sval(mk, "mark"));
        if (poly_from(mk, k) && rows.count(k) && (kind == 0 || kind == 2)) continue;
        keep.push_back(mk);
    }
    if (row >= 0)
        for (const PolyKey& q : disp_twins_) {
            json mk = poly_json(q);
            mk["mark"] = on.count(q) ? "keep" : "hide";
            keep.push_back(mk);
        }
    M = keep;
    E.hist_next = row >= 0 ? strfmt("Edit Mesh: %s drawn at its place, %d hidden", poly_name(disp_twins_[row]).c_str(), (int)(rows.size() - on.size()))
                           : strfmt("Edit Mesh: %d polygons at a place as the rules have them", (int)rows.size());
}
// 07.11.2026 (player: "let me pick several polygons at one place that I can draw and keep, and push, pull each one"): a row's
// box - drawn here (Keep) or not (Hide), the others at the place as they are. A polygon the player marked is his: the rules
// leave it (their hide and their move of it go; its order among the others - his Pull / Push)
void App::disp_twin_set(RoomEdit& E, json& M, const PolyKey& q, bool on) {
    // 21.12.2026 (S180): a double Hide doubles takes out, drawn here - the doubles over it hidden (one of them is drawn on one place)
    std::set<PolyKey> over;
    if (on)
        if (const auto d = disp_doubles_.find(q); d != disp_doubles_.end()) {
            over.insert(d->second);
            for (const auto& [c, by] : disp_doubles_)
                if (by == d->second && c.tq == q.tq && c.i < q.i) over.insert(c);
        }
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        if (poly_from(mk, k) && (k == q || over.count(k)) && mark_kind(sval(mk, "mark")) == 0) continue;
        keep.push_back(mk);
    }
    json mk = poly_json(q);
    mk["mark"] = on ? "keep" : "hide";
    keep.push_back(mk);
    for (const PolyKey& o : over) {
        json h = poly_json(o);
        h["mark"] = "hide";
        keep.push_back(h);
    }
    M = keep;
    E.hist_next = strfmt("Edit Mesh: %s %s", poly_name(q).c_str(), on ? "drawn (Keep)" : "not drawn (Hide)") +
                  (over.empty() ? std::string() : strfmt(", %d double(s) over it hidden", (int)over.size()));
}
void App::disp_side_one(RoomEdit& E, json& M, const PolyKey& q) {
    bool had = false;
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        if (poly_from(mk, k) && k == q && mark_kind(sval(mk, "mark")) == 3) {
            had = had || sval(mk, "mark") == "two_sided";
            continue;
        }
        keep.push_back(mk);
    }
    if (!had) {
        json mk = poly_json(q);
        mk["mark"] = "two_sided";
        keep.push_back(mk);
    }
    M = keep;
    E.hist_next = strfmt("Edit Mesh: %s two-sided %s", poly_name(q).c_str(), had ? "off" : "on");
}
// 20.11.2026 (S77, the player: "on the Two-sided button... a switch: clicked once - two-sided, clicked again - one-sided"): the
// picked - Two-sided (their back drawn); when all of them are - One-sided ("one_sided": only their front, whatever makes them
// two-sided); from it Two-sided again. One mark of the kind: either replaces the other (and a rule's "side_only"); the mark off -
// its x in the list or Clear marks
void App::disp_side_toggle(RoomEdit& E, json& M) {
    if (disp_sel_.empty()) return;
    std::set<PolyKey> two;
    for (const json& mk : M) {
        PolyKey k;
        if (poly_from(mk, k) && disp_sel_.count(k) && sval(mk, "mark") == "two_sided") two.insert(k);
    }
    const bool one = two.size() >= disp_sel_.size();
    json keep = json::array();
    for (const json& mk : M) {
        PolyKey k;
        if (poly_from(mk, k) && disp_sel_.count(k) && mark_kind(sval(mk, "mark")) == 3) continue;
        keep.push_back(mk);
    }
    for (const PolyKey& k : disp_sel_) {
        json mk = poly_json(k);
        mk["mark"] = one ? "one_sided" : "two_sided";
        keep.push_back(mk);
    }
    M = keep;
    E.hist_next = strfmt("Edit Mesh: %s, %d polygons", one ? "One-sided" : "Two-sided", (int)disp_sel_.size());
}
// 02.12.2026 (S96, the player: "I cannot, for a particular camera, remove or somehow edit polygons... to say that in this view these
// polygons are hidden or one-sided. As I can do now with the cutscenes"): In camera N of the Marks - the picked in the shot rec of
// Original (cam_no: the camera's number on the screen). Hide here and Draw here although cut - "cut" of the shot (the game: its
// entry of "orig_cut", as Hide in this shot before); the side here - "shot_sides" ("one" / "two" of the entry), a key of the doc
// only while it has one
namespace {
// 06.12.2026 (S105): in the shots of all the records of a camera (recs)
void shot_sides_drop(json& D, const std::vector<int>& recs, const std::set<PolyKey>& sel) {   // the sides of sel in them off
    if (!D.contains("shot_sides") || !D["shot_sides"].is_array()) return;
    json keep = json::array();
    for (const json& c : D["shot_sides"]) {
        PolyKey k;
        if (rec_in(recs, c) && poly_from(c, k) && sel.count(k)) continue;
        keep.push_back(c);
    }
    if (keep.empty()) D.erase(std::string("shot_sides"));
    else D["shot_sides"] = keep;
}
std::set<PolyKey> shot_hidden_of(const json& D, const std::vector<int>& recs, const std::set<PolyKey>& sel) {   // of sel: hidden there
    const CamRules cr = cam_rules_of(D, recs);   // (S105) its Hide here in any of them, no Draw here although cut in any
    std::set<PolyKey> s;
    for (const PolyKey& k : sel)
        if (cr.cut.count(k) && !cr.keep.count(k) && !(k.tq && cr.keep.count(PolyKey{k.gp, 0, -1}))) s.insert(k);
    return s;
}
}  // namespace
// how: 1 Hide here, 0 Draw here although cut (the game's own cut: the depth, the radius, its rules), -1 as the room (their Hide
// and Draw of the shot, their side in it too, off). 06.12.2026 (S105): in all the records of the camera (recs)
void App::disp_cam_cut(RoomEdit& E, const std::vector<int>& recs, int cam_no, int how) {
    if (disp_sel_.empty() || recs.empty()) return;
    json& D = E.disp;
    json keep = json::array();
    for (const json& c : arr_of(D, "cut")) {
        PolyKey k;
        if (rec_in(recs, c) && poly_from(c, k) && disp_sel_.count(k)) continue;
        keep.push_back(c);
    }
    if (how >= 0)
        for (int rec : recs)
            for (const PolyKey& k : disp_sel_) {
                json c = poly_json(k);
                c["shot"] = rec;
                c["cut"] = how == 1;
                keep.push_back(c);
            }
    D["cut"] = keep;
    if (how < 0) shot_sides_drop(D, recs, disp_sel_);
    E.hist_next = strfmt("Edit Mesh: %s in camera %d, %d polygons", how == 1 ? "hide" : how == 0 ? "draw although cut" : "as the room",
                         cam_no, (int)disp_sel_.size());
}
// Hide here; again, when all the picked are hidden here - their Hide here off
void App::disp_cam_hide(RoomEdit& E, const std::vector<int>& recs, int cam_no) {
    if (disp_sel_.empty() || recs.empty()) return;
    json& D = E.disp;
    if (shot_hidden_of(D, recs, disp_sel_).size() < disp_sel_.size()) {
        disp_cam_cut(E, recs, cam_no, 1);
        return;
    }
    json keep = json::array();
    for (const json& c : arr_of(D, "cut")) {
        PolyKey k;
        if (rec_in(recs, c) && cut_true(c) && poly_from(c, k) && disp_sel_.count(k)) continue;
        keep.push_back(c);
    }
    D["cut"] = keep;
    E.hist_next = strfmt("Edit Mesh: hide in camera %d off, %d polygons", cam_no, (int)disp_sel_.size());
}
// 22.12.2026 (S186): Keep in the camera - drawn although its own cut (the depth, the radius, the cut shape, a rule) leaves them out;
// again, when all the picked are kept here - off
void App::disp_cam_keep(RoomEdit& E, const std::vector<int>& recs, int cam_no) {
    if (disp_sel_.empty() || recs.empty()) return;
    json& D = E.disp;
    const CamRules cr = cam_rules_of(D, recs);
    size_t kept = 0;
    for (const PolyKey& k : disp_sel_) kept += cr.keep.count(k);
    if (kept < disp_sel_.size()) {
        disp_cam_cut(E, recs, cam_no, 0);
        return;
    }
    json keep = json::array();
    for (const json& c : arr_of(D, "cut")) {
        PolyKey k;
        if (rec_in(recs, c) && !cut_true(c) && poly_from(c, k) && disp_sel_.count(k)) continue;
        keep.push_back(c);
    }
    D["cut"] = keep;
    E.hist_next = strfmt("Edit Mesh: keep in camera %d off, %d polygons", cam_no, (int)disp_sel_.size());
}
// Two-sided here; again, when all the picked are - One-sided here; again Two-sided (as the room's Two-sided switch). Their side here
// off: As the room or its x in the list. 06.12.2026 (S105): the side as the camera's records together show it; written to all of them
void App::disp_cam_side(RoomEdit& E, const std::vector<int>& recs, int cam_no) {
    if (disp_sel_.empty() || recs.empty()) return;
    json& D = E.disp;
    const CamRules cr = cam_rules_of(D, recs);
    size_t two = 0;
    for (const PolyKey& k : disp_sel_) two += cr.side_of(k) == 2;
    const bool one = two >= disp_sel_.size();
    shot_sides_drop(D, recs, disp_sel_);
    if (!D.contains("shot_sides") || !D["shot_sides"].is_array()) D["shot_sides"] = json::array();
    for (int rec : recs)
        for (const PolyKey& k : disp_sel_) {
            json c = poly_json(k);
            c["shot"] = rec;
            c["side"] = one ? "one" : "two";
            D["shot_sides"].push_back(c);
        }
    E.hist_next = strfmt("Edit Mesh: %s in camera %d, %d polygons", one ? "One-sided" : "Two-sided", cam_no, (int)disp_sel_.size());
}
std::string App::disp_why_text(const PolyKey& k) {
    auto it = disp_res_.find(k);
    if (it == disp_res_.end()) return "not in the view";
    switch (it->second) {
    case R_DRAWN: {
        auto lb = disp_lby_.find(k);   // (S39) behind a higher layer's polygon
        if (lb != disp_lby_.end() && lb->second.off)   // (S52) its hide of the layers off now, as the game
            return strfmt("drawn: under %s (layer %d over %d), its piece's layer hides are off - no piece of a higher layer here now",
                          poly_name(lb->second.over).c_str(), lb->second.up, lb->second.low);
        if (lb != disp_lby_.end() && !lb->second.hidden)
            return strfmt("drawn, behind %s (layer %d over %d)", poly_name(lb->second.over).c_str(), lb->second.up, lb->second.low);
        if (calc_moment_gp_.count(k.gp))   // (S53)
            return "drawn: its piece changes with the story, and the save of What the game does is at another moment for it -\n"
                   "the state or the step here decides it";
        return disp_back_.count(k) ? "drawn, behind the one over it" : "drawn";
    }
    case R_HIDE_MINE: return "hidden: your Hide";
    case R_HIDE_RULE: {
        auto d = disp_dec_of_.find(k);
        return "hidden: " + (d != disp_dec_of_.end() ? d->second : std::string("a rule"));
    }
    case R_UNSET: return "not in the room's set";
    case R_NEVER: return "its piece: Hide";
    case R_SCRIPT: return "the script hides it here: the game changes its piece (Mesh groups' Story; a stage routine moves it, or it hangs "
                          "on another), the game's room model does not hold it here (the game did not show it before, nor does the room "
                          "built at these flags have it, or the game let it go: blinks it, moved or turned it, took its slot), or it is "
                          "not Always (Force draws it)";
    case R_CUT: return "cut in front of the camera";
    case R_CAM_HIDE: return "hidden in this camera: your Hide here";   // 02.12.2026 (S96)
    case R_CAM_HIDE_GRP: return "hidden in this camera: its whole group's Hide here (the Cut column of Mesh groups)";
    case R_GAME: return "the game does not draw it";
    case R_BODY:   // 29.11.2026 (S91)
    case R_BODY_GAME: return body_why_text(it->second);
    case R_SHAPE: return "cut by the shape in front of the camera";
    case R_KEY: return "hidden by its group's key";
    case R_LAYER: {   // 12.11.2026 (S39)
        auto lb = disp_lby_.find(k);
        if (lb != disp_lby_.end()) return strfmt("hidden: under %s (layer %d over %d)", poly_name(lb->second.over).c_str(), lb->second.up, lb->second.low);
        return "hidden: under a higher layer";
    }
    case R_DOUBLE: {   // 21.12.2026 (S180)
        auto d = disp_doubles_.find(k);
        return strfmt("hidden: a double under %s - the same corners in its group, the console draws it below (Hide doubles of Mesh "
                      "groups; draw this one - the one over it is hidden)", d != disp_doubles_.end() ? poly_name(d->second).c_str() : "its double");
    }
    case R_PAINTED: return "not seen at this tick: another version of this place is drawn over it, as in the game";   // 25.12.2026 (S195)
    case R_BACK_ORIG:   // 06.12.2026 (S106)
        return "its back to the camera: one-sided in Original (the game draws every texture one-sided there; Two-sided, or Two-sided "
               "in camera N, draws its back)";
    default: return "behind, in Original";
    }
}

// 06.11.2026 (player: "a real shift of the geometry... really move these elements in 3D"): Pull / Push (step mm, + out of the
// face) - the picked ones of a piece together along their mean front by their areas (each along its own where they face many
// ways: the mean shorter than half); Move (world - mm along the world's axes) - each turned into its piece's own coordinates.
// Each one's move adds to its mark's (pull / push by the side it goes to of its face, "value" - how far); none left - no mark
void App::disp_nudge(RoomEdit& E, json& M, float step, const float* world, const char* what, const std::set<PolyKey>* only) {
    std::set<PolyKey> S;   // 07.11.2026: a row of At this place - that one alone
    for (const PolyKey& k : only ? *only : disp_sel_)   // 05.12.2026 (S104): not a placed piece's polygons (Pieces moves it)
        if (!piece_copy_key(k.gp)) S.insert(k);
    std::map<PolyKey, int> at;   // the picked ones' move marks
    for (int i = 0; i < (int)M.size(); i++) {
        PolyKey q;
        if (poly_from(M[i], q) && S.count(q) && mark_kind(sval(M[i], "mark")) == 1) at[q] = i;
    }
    std::map<uint32_t, std::array<float, 4>> mean;
    std::map<uint32_t, int> picked;              // how many of each piece are picked
    std::map<uint32_t, PolyKey> big;             // each piece's largest picked face
    for (const PolyKey& k : S) {
        auto f = disp_front_.find(k);
        if (f == disp_front_.end()) continue;
        std::array<float, 4>& m = mean[k.gp];
        for (int e = 0; e < 3; e++) m[e] += f->second[e] * f->second[3];
        m[3] += f->second[3];
        picked[k.gp]++;
        auto b = big.find(k.gp);
        if (b == big.end() || f->second[3] > disp_front_[b->second][3]) big[k.gp] = k;
    }
    // 08.11.2026 (06.11 plan: "a whole piece by one move along the normal of the chosen face" - each along its own front took
    // a box apart): all of a piece picked - one move for it, along the face double clicked on it, else their mean front if they
    // face one way, else its largest face's
    std::map<uint32_t, std::array<float, 3>> whole;
    if (!world)
        for (const BakeGroup& g : disp_.groups) {
            auto p = picked.find(g.gp);
            if (p == picked.end() || p->second < g.nt + g.nq || g.nt + g.nq < 2) continue;
            const std::array<float, 4>& m = mean[g.gp];
            const float l = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            auto ff = disp_face_.gp == g.gp ? disp_front_.find(disp_face_) : disp_front_.end();
            std::array<float, 3> d{0, 0, 0};
            if (ff != disp_front_.end()) d = {ff->second[0], ff->second[1], ff->second[2]};
            else if (m[3] > 0 && l >= 0.5f * m[3]) d = {m[0] / l, m[1] / l, m[2] / l};
            else {
                const std::array<float, 4>& bf = disp_front_[big[g.gp]];
                d = {bf[0], bf[1], bf[2]};
            }
            whole[g.gp] = d;
        }
    std::map<PolyKey, int> tri;   // Move: each one's turn (of its first triangle)
    if (world)
        for (size_t i = 0; i < disp_all_keys_.size() && tri.size() < S.size(); i++)
            if (S.count(disp_all_keys_[i])) tri.emplace(disp_all_keys_[i], (int)i);
    std::vector<int> drop;
    std::set<PolyKey> went;   // 08.11.2026: a move of his own takes its Original position off
    int n = 0;
    for (const PolyKey& k : S) {
        if (!k.tq) continue;
        auto f = disp_front_.find(k);
        float cur[3] = {0, 0, 0}, d[3] = {0, 0, 0};
        auto a = at.find(k);
        if (a != at.end()) own_move(M[a->second], k, disp_front_, cur);
        if (world) {
            auto t = tri.find(k);
            turn_back(turn_at(disp_turn_, t != tri.end() ? t->second : -1), world, d);
        } else {
            if (f == disp_front_.end()) continue;
            auto w = whole.find(k.gp);
            const std::array<float, 4>& m = mean[k.gp];
            const float l = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            const bool one = m[3] > 0 && l >= 0.5f * m[3];
            for (int e = 0; e < 3; e++) d[e] = step * (w != whole.end() ? w->second[e] : one ? m[e] / l : f->second[e]);
        }
        double r[3], len = 0, along = 0;
        for (int e = 0; e < 3; e++) {
            r[e] = std::round((double)(cur[e] + d[e]) * 100.0) / 100.0;
            len += r[e] * r[e];
            if (f != disp_front_.end()) along += r[e] * f->second[e];
        }
        len = std::sqrt(len);
        n++;
        if (len < 0.005) {
            if (a != at.end()) drop.push_back(a->second);
            continue;
        }
        json mk = poly_json(k);
        mk["mark"] = along >= 0 ? "pull" : "push";
        mk["move"] = json::array({r[0], r[1], r[2]});
        mk["value"] = std::round(len * 100.0) / 100.0;
        if (a != at.end()) M[a->second] = mk;
        else M.push_back(mk);
        went.insert(k);
    }
    std::sort(drop.rbegin(), drop.rend());
    for (int i : drop) M.erase(M.begin() + i);
    if (!went.empty()) {
        json keep = json::array();
        for (const json& mk : M) {
            PolyKey q;
            if (poly_from(mk, q) && went.count(q) && mark_kind(sval(mk, "mark")) == 5) continue;
            keep.push_back(mk);
        }
        M = keep;
    }
    E.hist_next = strfmt("Edit Mesh: %s, %d polygons", what, n);
}

static float g_disp_img[2] = {-1, -1};   // --fx-probe: where the free view's picture is (its mouse)
extern float g_scene_img[4];             // (S98) --camsplit-probe: the view on the left's picture and its size (ui_script_vm.cpp)

// --obj-probe (S38c): a drag of ImGui's own mouse (obj_feed, from input_probe) - the press at x, y, a move by dx, dy, the release
struct ObjGesture {
    bool on = false;
    int f = 0;
    float x = 0, y = 0, dx = 0, dy = 0;
};
static ObjGesture g_objg;

void App::obj_feed() {
    if (obj_probe_.empty() || !g_objg.on) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = ++g_objg.f;
    io.AddMouseViewportEvent(ImGui::GetMainViewport()->ID);
    if (f <= 3) io.AddMousePosEvent(g_objg.x, g_objg.y);
    else if (f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    else if (f <= 12) {
        const float k = (f - 4) / 8.0f;
        io.AddMousePosEvent(g_objg.x + g_objg.dx * k, g_objg.y + g_objg.dy * k);
    } else if (f == 13) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    else if (f >= 16) g_objg.on = false;
}

// (S38c) the picked polygons' middle as the view draws them (their moves in)
bool App::disp_pivot(float* at) {
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    bool any = false;
    for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size(); i++) {
        if (!disp_sel_.count(disp_keys_[i])) continue;
        for (const MVert& v : disp_mesh_[i].v) {
            const float c[3] = {(float)v.x, (float)v.y, (float)v.z};
            for (int a = 0; a < 3; a++) {
                lo[a] = std::min(lo[a], c[a]);
                hi[a] = std::max(hi[a], c[a]);
            }
        }
        any = true;
    }
    if (any)
        for (int a = 0; a < 3; a++) at[a] = (lo[a] + hi[a]) * 0.5f;
    return any;
}

void App::disp_box_pick(View3D& V, float x0, float y0, float x1, float y1, bool add) {
    const float a = std::min(x0, x1), b = std::min(y0, y1), c = std::max(x0, x1), d = std::max(y0, y1);
    std::set<PolyKey> got;
    if (!disp_box_through_) {   // what the picture shows in the box (View3D::ids_in_box: culling, transparent texels, depth)
        for (int i : V.ids_in_box((int)floorf(a), (int)floorf(b), (int)ceilf(c) + 1, (int)ceilf(d) + 1))
            if (i >= 0 && i < (int)disp_keys_.size() && disp_keys_[i].tq) got.insert(disp_keys_[i]);
    } else   // every polygon of the view's mesh the box covers a part of: its back to the eye, behind others, past the eye too
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size(); i++) {
            if (!disp_keys_[i].tq || got.count(disp_keys_[i])) continue;
            const MTri& t = disp_mesh_[i];
            float g[3][3], x[4], y[4];
            for (int k = 0; k < 3; k++) {
                g[k][0] = (float)t.v[k].x;
                g[k][1] = (float)t.v[k].y;
                g[k][2] = (float)t.v[k].z;
            }
            const int m = V.project_poly(g, 3, x, y);   // (S53) its part before the eye, not all of it or none
            if (m >= 3 && box_hits_poly(x, y, m, a, b, c, d)) got.insert(disp_keys_[i]);
        }
    if (!add) {
        disp_sel_.clear();
        disp_twins_.clear();
    }
    disp_sel_.insert(got.begin(), got.end());
    disp_box_n_ = (int)got.size();
    if (!got.empty()) disp_gsel_ = got.begin()->gp;
}

// (S185) every polygon of k's group; of a placed piece - of its copy in the view (S104)
std::set<PolyKey> App::disp_group_of(const PolyKey& k) const {
    std::set<PolyKey> o{k};
    for (const BakeGroup& g : disp_.groups)
        if (g.gp == k.gp) {
            for (int i = 0; i < g.nt; i++) o.insert(PolyKey{g.gp, 't', i});
            for (int i = 0; i < g.nq; i++) o.insert(PolyKey{g.gp, 'q', i});
        }
    if (piece_copy_key(k.gp))
        for (const PolyKey& q : disp_all_keys_)
            if (q.tq && q.gp == k.gp) o.insert(q);
    return o;
}

bool App::disp_viewport(Loaded& L, bool hov, float img_x, float img_y, View3D* view) {
    outline_seen_ = true;   // the view's outlines are this view's
    disp_outlines();
    ImGuiIO& io = ImGui::GetIO();
    View3D& V = view ? *view : v3d_;
    if (!view) {
        g_disp_img[0] = img_x;
        g_disp_img[1] = img_y;
    }
    bool took = false;
    if (disp_dbl_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) disp_dbl_ = false;   // (S98, below)
    // 06.11.2026 (player: "pick with a box, everything under it... with a key held or from an empty place"): the box drawn - a
    // drag of the left button with Ctrl; let go - what it covers is picked (Shift - more), Esc - none. 07.11.2026 (player: "why
    // the hell can't I turn it with the mouse in the viewport... let me turn the scene in the viewport"): no box from an empty
    // place any more - a drag without Ctrl turns the view from anywhere, the scene's view too (scr_scene_view)
    if (disp_box_ && disp_box_view_ == &V) {
        if (disp_box_ == 1 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) disp_box_ = 2;
        if (disp_box_ == 2) {
            const ImVec2 p0(std::min(disp_box0_[0], io.MousePos.x), std::min(disp_box0_[1], io.MousePos.y));
            const ImVec2 p1(std::max(disp_box0_[0], io.MousePos.x), std::max(disp_box0_[1], io.MousePos.y));
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            dl->AddRectFilled(p0, p1, IM_COL32(110, 160, 255, 36));
            dl->AddRect(p0, p1, IM_COL32(150, 190, 255, 230), 0, 0, 1.5f);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) disp_box_ = 0;
            else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                disp_box_ = 0;
                disp_box_pick(V, disp_box0_[0] - disp_box_img_[0], disp_box0_[1] - disp_box_img_[1], io.MousePos.x - disp_box_img_[0],
                              io.MousePos.y - disp_box_img_[1], io.KeyShift);
            }
            return true;   // (its release is not a click)
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) disp_box_ = 0;   // a click: picked as a click below
        else took = true;                                               // the view does not turn meanwhile
    }
    // 11.11.2026 (S38c, the player: "...and move it where I want, and how I want"): the arrows at the picked polygons' middle - a
    // drag moves them (disp_panel writes their Move marks this frame); a press of the arrows is not a pick, a box or the view's turn
    bool held = false;
    // 22.12.2026 (S187, the review): what a double click with Ctrl adds to - the pick as its first press finds it (the arrows took that
    // press: the one before the last ordinary click came back)
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) disp_sel_was_ = disp_sel_;
    if (!view) {
        ManipSpec spec;
        // 05.12.2026 (S104): no arrows on a placed piece's polygons (Pieces moves the piece)
        spec.pivot = !disp_sel_.empty() &&
                     std::none_of(disp_sel_.begin(), disp_sel_.end(), [](const PolyKey& q) { return piece_copy_key(q.gp); }) &&
                     disp_pivot(spec.at);
        for (int a = 0; a < 3; a++) spec.spin[a] = spec.at[a];
        spec.turn = -1;   // no ring: the game's bake moves polygons, it does not turn them
        spec.lift = true;
        // 03.12.2026 (S99, the player: "merge Cameras with Edit Mesh"): the picked fixed camera's eye and target - handles of the same
        // tool, in the studio's view while the view on the left looks through it (a drag: ui_cams.cpp disp_cam_drag)
        if (!manip_.busy()) cams_back_.clear();   // (a drag's start only)
        if (cam_pane_ && pane_shown_ && !scr_on_) disp_cam_handles(L, spec);
        // 22.12.2026 (S183, the audit: a double click picked the whole group only far from the polygon's middle - after the first click the
        // arrows stand there and took the second one; on small polygons nearly always): the second press of a double click is no press of
        // the arrows
        const bool dbl = hov && !manip_.busy() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const ManipEnv env = manip_env(hov && !disp_box_ && !dbl, img_x, img_y);
        if (spec.pivot || !spec.handles.empty() || manip_.busy()) {
            const ManipOut mo = manip_.frame(env, spec, true);
            if (mo.phase != MP_NONE) {
                if (mo.handle >= MH_EXTRA) disp_cam_drag(L, mo);   // a camera's: no polygon moved
                else {
                    disp_mo_ = mo;
                    disp_mo_frame_ = frame_no;
                }
            }
            held = manip_.holds() || mo.handle != MH_NONE;
            manip_.draw(ImGui::GetWindowDrawList(), env, spec);   // (no pivot: the camera's handles only)
            const std::string ctip = disp_cam_tip(L);
            if (!ctip.empty()) {
                if (manip_.busy() || hov) ImGui::SetTooltip("%s", ctip.c_str());
            } else if (manip_.busy() && !mo.tip.empty())
                ImGui::SetTooltip("%s", mo.tip.c_str());
            else if (hov && manip_.hot() != MH_NONE)
                ImGui::SetTooltip("Move the picked: drag (their Move marks - in the game too, by the bake).\n"
                                  "The square: along the floor, Shift - up / down. Esc or the right button - back");
        } else
            manip_.no_hot();
        if (held) took = true;
    }
    if (!view && hov && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) {   // O, as the game's own key
        if (view_cam_ >= 0) view_cam_ = -1;                    // Modern: the free view
        else if (disp_shot_ >= 0) disp_look(L, disp_shot_);   // Original: through the camera of the shot
    }
    // 03.12.2026 (S99): the picked camera From view (the studio's view's eye and target), as the Cameras page had it; (the review)
    // only while the camera's view is beside the studio's (a view too narrow for two is the camera's own)
    if (!view && cam_pane_ && pane_shown_ && (hov || panel_hov_) && !io.WantTextInput && io.KeyCtrl && io.KeyShift &&
        ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        const int cf = disp_cam_first(L);
        if (cf >= 0) cams_from_view(L, cf);
    }
    if (hov && !held && !io.WantTextInput && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {   // (S38c: Esc in a drag - the drag back)
        disp_sel_.clear();
        disp_twins_.clear();
    }
    auto pick = [&](PolyKey& k, int* at = nullptr) {   // at: its triangle in disp_all_
        MeshHit h;
        if (!mesh_pick(L, io.MousePos.x - img_x, io.MousePos.y - img_y, h, false, &V) || h.tri < 0 || h.tri >= (int)disp_keys_.size()) return false;
        k = disp_keys_[h.tri];
        if (at) *at = h.tri < (int)disp_mesh_src_.size() ? disp_mesh_src_[h.tri] : -1;
        return k.tq != 0;
    };
    if (hov && !held && !disp_box_ && io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        disp_box_ = 1;
        disp_box_view_ = &V;
        disp_box0_[0] = io.MousePos.x;
        disp_box0_[1] = io.MousePos.y;
        disp_box_img_[0] = img_x;
        disp_box_img_[1] = img_y;
        took = true;
    }
    // 22.12.2026 (S185, one set of keys for every page): a double click - its whole object, as on Light sources and Camera collision (it
    // was its group: that one with Alt now); with Shift - added, with Ctrl - added to what was picked before its first click
    if (hov && !held && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        PolyKey k;
        int at = -1;
        if (pick(k, &at)) {
            disp_copy_ = at >= 0 && at < (int)scr_src_.size() ? scr_src_[at] : -1;   // 08.11.2026: the copy clicked (Page through)
            if (io.KeyCtrl) disp_sel_ = disp_sel_was_;
            else if (!io.KeyShift) disp_sel_.clear();
            disp_twins_.clear();
            const std::set<PolyKey> o = io.KeyAlt ? disp_group_of(k) : disp_object_of({k});
            disp_sel_.insert(o.begin(), o.end());
            disp_gsel_ = k.gp;
            disp_face_ = k;
        }
        disp_dbl_ = true;
        disp_dbl_view_ = &V;
        took = true;
    } else if (hov && !held && !disp_dbl_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16) {
        PolyKey k;
        int at = -1;
        if (pick(k, &at)) {
            disp_copy_ = at >= 0 && at < (int)scr_src_.size() ? scr_src_[at] : -1;
            if (io.KeyAlt) {   // 11.11.2026 (S38b, the player: "pick the whole object, a chair say"): its whole object; Shift - one more or out
                const std::set<PolyKey> o = disp_object_of({k});
                if (!io.KeyShift) disp_sel_ = o;
                else if (disp_sel_.count(k))
                    for (const PolyKey& q : o) disp_sel_.erase(q);
                else
                    disp_sel_.insert(o.begin(), o.end());
                disp_twins_.clear();
            } else if (io.KeyShift) {
                if (!disp_sel_.erase(k)) disp_sel_.insert(k);
                disp_twins_.clear();
            } else {   // 07.11.2026 (player: "clicking a polygon that z-fights with another I pick both"): it and the ones at its place
                disp_sel_.clear();
                disp_twins_ = disp_twins_at(at);
                if (disp_twins_.size() < 2) disp_twins_.clear();
                disp_sel_.insert(k);
                disp_sel_.insert(disp_twins_.begin(), disp_twins_.end());
            }
            disp_gsel_ = k.gp;
        } else if (!io.KeyShift) {
            disp_sel_.clear();
            disp_twins_.clear();
        }
        took = true;
    }
    // 02.12.2026 (S98, the review): its release ends it in the view it was in - Edit Mesh's other view, drawn first, let it go and the
    // release picked one polygon of the group; the button up since (the view not drawn then) - over anyway
    if (disp_dbl_view_ == &V && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) disp_dbl_ = false;
    return took;
}

// 21.11.2026 (S81): the room's commands by the studio's names -> their places in the script the build makes of the work folder's
// edits: a build of a copy of them (its .json and .txt) into the settings' calc\places, so the package's folder is not written
// (the build puts kinds\ there); no edits of the room there - the disc's script as it is. While a build of the package runs -
// the places known last (the disc is not read by two at once)
bool App::bake_places_of(Loaded& L, ScriptPlaces& pl, std::string& err) {
    pl.clear();
    if (!L.c.is_room || !L.c.file) return true;
    const std::string stem = L.c.file->stem;
    if (job_) {
        const auto it = places_cache_.find(stem);
        if (it == places_cache_.end()) {
            err = "a build runs";
            return false;
        }
        pl = it->second;
        return true;
    }
    std::error_code ec;
    bool done = false;
    bool any_dir = false;   // 13.12.2026 (S124): the room's folders - in a game mode the ones under it too (room_dirs)
    for (const fs::path& d : room_dirs(*L.c.file)) any_dir = any_dir || fs::is_directory(d, ec);
    if (any_dir) {
        const fs::path tmp = calc_home() / "places", pd = tmp / u8path(stem), dat = tmp / u8path(stem + ".DAT");
        fs::remove_all(pd, ec);
        fs::create_directories(pd, ec);
        room_patch_copy(*L.c.file, pd);   // (S124) the room's .json and .txt as the game has them (a game mode: with the ones under it)
        ConvertReport rep;
        const bool ok = convert_room(disc_, *L.c.file, pd, dat, rep);
        fs::remove_all(pd, ec);
        fs::remove(dat, ec);
        if (!ok) {
            err = "the room does not build" + (rep.lines.empty() ? std::string() : ": " + rep.lines.back());
            return false;
        }
        const auto it = rep.places.find(stem);
        if (it != rep.places.end()) {
            pl = it->second;
            done = true;
        }
    }
    if (!done && L.c.room.script_size && L.c.room_block >= 0 && L.c.room_block < (int)L.c.blocks.size()) {   // the disc's script
        ScriptImage im;
        if (!script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, im, err)) return false;
        for (const ScriptAtom& a : im.atoms)
            if (a.old >= 0) pl[strfmt("%04X", (unsigned)a.old)] = strfmt("%04X", (unsigned)a.old);
    }
    places_cache_[stem] = pl;
    return true;
}

// 09.12.2026 (S115, the main session from the player: "every time I open it, it must not change in any way what I already
// fixed, and reset it"): a bake read is only checked - its cutscenes named by the script built (as S81 names them on Save) or
// not; another build's names are said (msg, true), nothing written: the next Save of the room (disp_save_room) or Rebuild mod
// (bake_places_built) names them so
bool App::bake_places_check(Loaded& L, std::string& msg) {
    msg.clear();
    const std::string st = L.c.file ? room_st(L.c.file->stem) : std::string();
    if (st.empty() || disp_.f != L.c.file) return false;
    const json& f = disp_.file;
    if (!f.is_object() || !f.contains("scenes") || !f.at("scenes").is_array() || f.at("scenes").empty()) return false;
    ScriptPlaces pl;
    std::string err;
    if (!bake_places_of(L, pl, err)) {
        msg = "the names of the bake's cutscenes are not checked against the script built (" + err + ")";
        return false;
    }
    json g = f;
    bake_places_in(g);
    bake_places_out(g, pl);
    if (g == f) return false;
    msg = "ST" + st + ".json names its cutscenes by another build of the room's script: the next Save of the room or Rebuild mod "
          "names them by this one (opening writes nothing)";
    return true;
}

// 10.12.2026 (S118): the room's bake as the game lays it (room_bake_doc: his studio - RoomBake's; a public one - the base with the
// package's edits), its names by the script built; changed - written as Save writes it (room_bake_put: a public studio's - what
// differs from the base, into the package's edit_mesh.json). Names that are the build's already: nothing written
void App::bake_places_built(const std::map<std::string, ScriptPlaces>& built) {
    for (const auto& kv : built) {
        places_cache_[kv.first] = kv.second;
        const std::string st = room_st(kv.first);
        if (st.empty()) continue;
        json f;
        std::string err;
        if (!room_bake_doc(st, f, &err) || !err.empty() || !f.contains("scenes") || !f["scenes"].is_array() || f["scenes"].empty()) continue;
        json now = f, put;
        bake_places_in(now);
        bake_places_out(now, kv.second);
        std::string what;
        if (now == f || !room_bake_put(st, now, err, &put, &what)) continue;
        yours_dirty_ = true;
        if (disp_.f && room_st(disp_.f->stem) == st) {
            std::error_code ec;
            disp_.file = put;
            disp_.file_p = room_bake_key(st);
            disp_.file_mod = bakes_in_mod() && fs::is_regular_file(room_edit_mesh(st), ec);
            disp_msg_ = "Edit Mesh: the room's cutscenes named by the script built now - " + what;
        }
    }
}

// 05.12.2026 (S104): the copies of placed pieces ("from" lines under their CREATE) the build makes of the room's work folder -
// each one's place (the room's block, else the memory for mods), its counts and sig. Known by the folder's files (names, sizes,
// times): the package's build of them as they are (Convert all, with the animations it puts in: bake_copies_built), else a build
// of a copy of them into the settings' calc\pieces (as bake_places_of). While a build of the package runs - the ones known last.
// (review) Then looked up in the room's DAT the game reads (copies_as_game_reads): known by its stamp too
static std::string copies_key(const fs::path& md) {
    std::error_code ec;
    std::vector<std::string> fl;
    if (fs::is_directory(md, ec))
        for (const fs::directory_entry& e : fs::directory_iterator(md, ec)) {
            const std::string x = path_u8(e.path().extension());
            if (!e.is_regular_file(ec) || (x != ".json" && x != ".txt")) continue;
            fl.push_back(path_u8(e.path().filename()) + strfmt(" %llu %lld", (unsigned long long)e.file_size(ec),
                                                                 (long long)e.last_write_time(ec).time_since_epoch().count()));
        }
    std::sort(fl.begin(), fl.end());
    std::string k = path_u8(md);
    for (const std::string& s : fl) k += "\n" + s;
    return k;
}

// 13.12.2026 (S124): the key of the room's files such a build reads - the work folder's, in a game mode the layers' under it too
std::string App::room_patch_key(const DiscFile& f) const {
    std::string k;
    for (const fs::path& d : room_dirs(f)) k += copies_key(d) + "\n|";
    return k;
}

// 05.12.2026 (S104, review): the room's DAT the game reads as a part of the key (none - the disc's room)
static std::string dat_stamp(const fs::path& won) {
    if (won.empty()) return "\nthe disc's room";
    std::error_code ec;
    return "\n" + path_u8(won) + strfmt(" %llu %lld", (unsigned long long)fs::file_size(won, ec),
                                        (long long)fs::last_write_time(won, ec).time_since_epoch().count());
}

// the build's copies as the bake's groups: the room's block - its group there (the game's 2 MB), the memory for mods - none (held)
static std::map<uint32_t, CopyOut> copies_out_of(const std::map<std::string, PieceCopyPut>& put) {
    std::map<uint32_t, CopyOut> co;
    for (const auto& kv : put) {
        CopyOut& c = co[piece_copy_gp(upper(kv.first))];
        c.from = upper(kv.first);
        c.gp = kv.second.in_room ? kv.second.addr & 0x1FFFFFu : 0;
        c.sig = kv.second.sig;
        c.unbuilt = kv.second.unbuilt;   // (review) not in the room the game reads
    }
    return co;
}

// the marks of placed pieces' polygons held (keys - the copies they are of) and why: Edit Mesh says it under its view
static std::string copies_held_note(int held, const std::set<uint32_t>& keys, const std::map<uint32_t, CopyOut>& co,
                                    const std::string& err) {
    int gone = 0, mem = 0, unb = 0;
    for (uint32_t k : keys) {
        const auto c = co.find(k);
        if (c == co.end()) gone++;
        else if (c->second.unbuilt) unb++;   // (review) the room the game reads is built without it
        else if (!c->second.gp) mem++;
    }
    std::string why = err;
    if (why.empty()) {
        auto add = [&](int n, const char* s) {
            if (n) why += (why.empty() ? "" : "; ") + std::string(s);
        };
        add(gone, "their piece is not in the script saved (deleted, or other polygons picked)");
        add(unb, "the room's DAT the game reads has no such copy yet - Convert all builds it");
        add(mem, "their copy went into the memory for mods (the room's block is full)");
    }
    return strfmt("Held: %d mark%s of placed pieces' polygons - %s", held, held == 1 ? "" : "s", why.c_str());
}

// 05.12.2026 (S104, review): the room's DAT the game reads (as Test in game's doors: the own files of mods, then the packages that
// are on, in the game's order - the last one wins); none - the game reads the disc's room
// 09.12.2026 (S113): its steps are dat_game_reads (smooth.h; the CLI's smooth and smoothbake take the same)
fs::path App::room_dat_won(const DiscFile& f) const { return dat_game_reads(mods_root(), f.name); }

// 09.12.2026 (S113, the main session relaying the player: "Показывать сглаживание в видах студии так же, как игра (оба типа
// игры)"): the room's bake "smooth" on a view's triangles as the game draws them in either type - the smoothed corner colours
// (shown), the corners' normals (fx: the moon and the fixtures by them, no relight map); a polygon whose colours are not the ones
// it was smoothed from ("org") as it is, as the game. The bake of the room Display has open (disp_.file), else its bake as the game
// lays it (S118 room_bake_doc: his studio - RoomBake's; a public one - the base with the package's edits)
int App::smooth_fx(Loaded& L, const std::vector<MTri>& tris, const std::vector<uint8_t>* use, std::vector<MTri>& shown,
                   std::vector<View3D::TriFx>& fx) {
    shown.clear();
    if (!L.c.is_room || !L.c.file || tris.empty()) return 0;
    const std::string st = room_st(L.c.file->stem);
    if (st.empty()) return 0;
    json bf;
    const json* b = nullptr;
    if (disp_.f == L.c.file) {
        if (disp_.file.is_object()) b = &disp_.file;
    } else if (room_bake_doc(st, bf)) b = &bf;
    if (!b || !b->contains("smooth")) return 0;
    const std::map<PolyKey, SmoothRec> sm = smooth_read(*b);
    if (sm.empty()) return 0;
    std::vector<MTri> base;   // the room mesh where it rests: a piece's copy at its place turns its normals as it is turned
    for (const MeshPart& m : L.c.meshes)
        if (m.kind == "room") base.insert(base.end(), m.tris.begin(), m.tris.end());
    shown = tris;
    std::vector<SmoothTri> nt;
    const int n = smooth_view(sm, bake_groups(L.c), base, shown, nt, use);
    if (!n) {
        shown.clear();
        return 0;
    }
    if (fx.size() < shown.size()) fx.resize(shown.size());
    for (size_t i = 0; i < nt.size(); i++)
        if (nt[i].on) {
            fx[i].sn = true;
            memcpy(fx[i].n, nt[i].n, sizeof fx[i].n);
        }
    return n;
}

// 09.12.2026 (S113): --smooth-probe <dir> (checks; <dir>\RoomBake - its own copy, the room's bake with "smooth" by the CLI's
// smoothbake): the bake's smoothing in the studio's views as the game draws it - Display's mesh in Modern and through each fixed
// camera in Original (the left view takes Display's mesh: disp_mesh_sm_), the bake without the key - none smoothed, a polygon whose
// colours are not its "org" - as the room colours it (the game's bk_smooth_of), the Rooms view (room_mesh), Save into a check's
// copy - "smooth" by the rule (smooth.h) as the bake has it
void App::smooth_probe(Loaded& L) {
    const fs::path dir = u8path(sm_probe_);
    auto line = [&](const std::string& s) { sm_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S113: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        view_cam_ = -1;   // Modern, as the run began
        if (FILE* f = fopen(path_u8(dir / "smooth_probe.txt").c_str(), "w")) {
            fputs(sm_log_.c_str(), f);
            fclose(f);
        }
        sm_probe_n_ = -1000;
    };
    const int raw = ++sm_probe_n_;
    static std::map<PolyKey, SmoothRec> sm;   // the bake's records as read
    static json keep;                          // the bake as read (the checks change it in memory only)
    static int n_mod = 0, cam_b = -1, n_b = 0;
    static PolyKey k0;
    struct Seen {
        int tris = 0, smoothed = 0, sn = 0, semi = 0, flat = 0, rgb_bad = 0, nrm_bad = 0, other_bad = 0, org_off = 0;
        std::set<PolyKey> in_view, keys_sm;
    };
    auto col = [](const uint8_t (*c)[3], int i) { return (uint32_t)c[i][0] | (uint32_t)c[i][1] << 8 | (uint32_t)c[i][2] << 16; };
    // Display's mesh now by the records R: disp_mesh_ - the room's colours, disp_mesh_sm_ - as the views draw it, disp_mesh_fx_ - sn
    // and the corners' normals
    auto seen = [&](const std::map<PolyKey, SmoothRec>& R) {
        Seen s;
        const bool smv = !disp_mesh_sm_.empty();
        std::set<PolyKey> off;   // a triangle of it not with its "org" in the room: the game takes none of the polygon
        for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++) {
            const auto it = disp_keys_[n].tq ? R.find(disp_keys_[n]) : R.end();
            if (it == R.end()) continue;
            for (int j = 0; j < 3; j++)
                if ((disp_mesh_[n].rgb[j] & 0xFFFFFFu) != col(it->second.org, smooth_corner(disp_mesh_[n].part, j))) off.insert(disp_keys_[n]);
        }
        for (size_t n = 0; n < disp_mesh_.size(); n++) {
            const MTri& t = disp_mesh_[n];
            const MTri& d = smv && n < disp_mesh_sm_.size() ? disp_mesh_sm_[n] : t;
            const PolyKey k = n < disp_keys_.size() ? disp_keys_[n] : PolyKey();
            const bool sn = n < disp_mesh_fx_.size() && disp_mesh_fx_[n].sn;
            bool same = true;
            for (int j = 0; j < 3; j++) same = same && (d.rgb[j] & 0xFFFFFFu) == (t.rgb[j] & 0xFFFFFFu);
            s.tris++;
            const auto it = k.tq ? R.find(k) : R.end();
            if (it == R.end() || off.count(k)) {   // not smoothed: as the room colours it, its face's normal
                if (it != R.end()) {
                    s.in_view.insert(k);
                    s.org_off++;
                }
                if (!same || sn) s.other_bad++;
                continue;
            }
            s.in_view.insert(k);
            s.keys_sm.insert(k);
            s.smoothed++;
            for (int j = 0; j < 3; j++)
                if ((d.rgb[j] & 0xFFFFFFu) != col(it->second.rgb, smooth_corner(t.part, j))) {
                    s.rgb_bad++;
                    break;
                }
            if (t.code & 2) {   // see-through: the colours only
                s.semi++;
                if (sn) s.nrm_bad++;
                continue;
            }
            if (!sn) {
                s.flat++;   // a degenerate polygon's (no normal): its face's
                continue;
            }
            s.sn++;
            for (int j = 0; j < 3; j++) {
                const float* v = disp_mesh_fx_[n].n[j];
                if (std::fabs(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) - 1.0f) > 1e-3f) {
                    s.nrm_bad++;
                    break;
                }
            }
        }
        return s;
    };
    auto say = [&](const Seen& s, const std::string& what) {
        line(strfmt("%s: the room's triangles %d; smoothed %d (smooth_n_ %d), of %zu polygons of the bake in the view (of its %zu) - "
                    "with the corners' normals %d, see-through (colours only) %d, a degenerate polygon's (its face's normal) %d; "
                    "triangles of the bake not with its \"org\" in the room %d", what.c_str(), s.tris, s.smoothed, smooth_n_,
                    s.in_view.size(), sm.size(), s.sn, s.semi, s.flat, s.org_off));
    };
    auto checks = [&](const Seen& s, const std::string& what) {
        check(s.smoothed == smooth_n_, what + ": the triangles smoothed - smooth_fx's number");
        check(s.rgb_bad == 0, what + ": each smoothed triangle drawn with the bake's \"rgb\" at its corners");
        check(s.nrm_bad == 0, what + ": the corners' normals of length 1 (see-through ones: none)");
        check(s.other_bad == 0, what + ": every other triangle as the room colours it, its face's normal");
        check(s.org_off == 0 && s.keys_sm.size() == s.in_view.size(), what + ": every polygon of the bake in the view has its \"org\" in the room - all smoothed");
    };
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        const bool have = disp_.f == L.c.file && disp_.file.is_object();
        line(strfmt("room ST%s: the bake %s (%s)", disp_.st.c_str(), have ? "read" : "NONE", path_u8(bake_dir()).c_str()));
        int bad = 0;
        sm = have ? smooth_read(disp_.file, &bad) : std::map<PolyKey, SmoothRec>();
        keep = disp_.file;
        line(strfmt("its \"smooth\": %zu polygons (entries not read: %d)", sm.size(), bad));
        check(!sm.empty() && bad == 0, "the bake's \"smooth\" read");
        if (sm.empty()) {
            finish();
            return;
        }
        view_cam_ = -1;   // Modern
        return;
    }
    if (raw == 60) {
        check(disp_mode_ == 1, "Modern");
        disp_refresh(L, true);
        const Seen s = seen(sm);
        say(s, "Modern");
        checks(s, "Modern");
        check(smooth_n_ > 0, "Modern: the bake's smoothing drawn");
        n_mod = smooth_n_;
        k0 = s.keys_sm.empty() ? PolyKey() : *s.keys_sm.begin();
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};   // the studio's view on the smoothed polygons
        for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size(); n++)
            if (s.keys_sm.count(disp_keys_[n]))
                for (int j = 0; j < 3; j++) {
                    const float p[3] = {(float)disp_mesh_[n].v[j].x, (float)disp_mesh_[n].v[j].y, (float)disp_mesh_[n].v[j].z};
                    for (int e = 0; e < 3; e++) {
                        mn[e] = std::min(mn[e], p[e]);
                        mx[e] = std::max(mx[e], p[e]);
                    }
                }
        if (mn[0] <= mx[0]) {
            const float size = std::max({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]});
            v3d_.focus((mn[0] + mx[0]) / 2, (mn[1] + mx[1]) / 2, (mn[2] + mx[2]) / 2, size * 1.5f + 200.f);
            line(strfmt("  the smoothed polygons in x %.0f..%.0f, y %.0f..%.0f, z %.0f..%.0f (the studio's view looks at them)", mn[0], mx[0],
                        mn[1], mx[1], mn[2], mx[2]));
        }
        return;
    }
    // (a picture a frame or more after a change: the view is drawn in a frame before the page's code)
    static bool tex0 = true;
    if (raw == 64) {
        snap_path = path_u8(dir / "smooth_1_modern.png");
        return;
    }
    if (raw == 66) {   // without the textures: the light by the corners' normals alone
        tex0 = v3d_.textured;
        v3d_.textured = false;
        return;
    }
    if (raw == 69) {
        snap_path = path_u8(dir / "smooth_1c_modern_plain.png");
        return;
    }
    if (raw == 71) {   // the bake without the key: none smoothed
        disp_.file.erase("smooth");
        disp_refresh(L, true);
        int sn = 0;
        for (const View3D::TriFx& f : disp_mesh_fx_) sn += f.sn ? 1 : 0;
        check(smooth_n_ == 0 && disp_mesh_sm_.empty() && sn == 0, "the bake without \"smooth\": none smoothed - the room's colours, the faces' normals");
        return;
    }
    if (raw == 74) {
        snap_path = path_u8(dir / "smooth_1d_modern_plain_without.png");
        return;
    }
    if (raw == 76) {
        v3d_.textured = tex0;
        return;
    }
    if (raw == 79) {
        snap_path = path_u8(dir / "smooth_1b_modern_without.png");
        return;
    }
    if (raw == 82) {
        disp_.file = keep;
        disp_refresh(L, true);
        check(smooth_n_ == n_mod, strfmt("the key back: the same %d triangles smoothed", n_mod));
        // a polygon whose colours in the room are not its "org": as the room colours it (the game: bk_smooth_of)
        int tk = 0, idx = -1;
        for (size_t n = 0; n < disp_keys_.size() && n < disp_mesh_.size(); n++) tk += disp_keys_[n] == k0 ? 1 : 0;
        if (k0.tq && disp_.file.contains("smooth") && disp_.file["smooth"].is_array())
            for (size_t q = 0; q < disp_.file["smooth"].size() && idx < 0; q++) {
                const json& e = disp_.file["smooth"][q];
                if (e.is_object() && e.value("gp", std::string()) == hex_up(k0.gp, 6) && e.value("t", std::string()) == std::string(1, k0.tq) &&
                    e.contains("i") && e["i"].is_number_integer() && e["i"].get<int>() == k0.i)
                    idx = (int)q;
            }
        if (idx < 0) check(false, "a polygon of the bake in the view to change its \"org\"");
        else {
            json& o = disp_.file["smooth"][(size_t)idx]["org"][0][0];
            o = (o.get<int>() + 1) & 255;
            disp_refresh(L, true);
            const Seen s = seen(smooth_read(disp_.file));
            line(strfmt("polygon %s (%d triangles in the view): its \"org\" changed in memory - smoothed now %d of %d", poly_name(k0).c_str(),
                        tk, smooth_n_, n_mod));
            check(smooth_n_ == n_mod - tk && s.org_off == tk && !s.keys_sm.count(k0) && s.other_bad == 0 && s.rgb_bad == 0,
                  "a polygon whose colours in the room are not its \"org\": as the room colours it, the rest smoothed (the game's bk_smooth_of)");
        }
        disp_.file = keep;
        disp_refresh(L, true);
        check(smooth_n_ == n_mod, "the bake as read again: the same triangles smoothed");
        return;
    }
    if (raw == 86) {   // Original through each fixed camera of the room (the page's shot and mode)
        const std::vector<CameraRec> cams = cams_now(L.c);
        const int m0 = disp_mode_, s0 = disp_shot_;
        std::string cl;
        int bad = 0;
        cam_b = -1;
        n_b = 0;
        for (int k = 0; k < (int)cams.size(); k++) {
            if (!fixed_rec(cams[k])) continue;
            disp_mode_ = 0;
            disp_shot_ = k;
            disp_refresh(L, true);
            const Seen s = seen(sm);
            bad += s.rgb_bad + s.nrm_bad + s.other_bad + s.org_off + (s.smoothed != smooth_n_ ? 1 : 0);
            cl += strfmt("%s%d (no. %d): %d", cl.empty() ? "" : ", ", k, cams[k].raw[2], smooth_n_);
            if (smooth_n_ > n_b) {
                n_b = smooth_n_;
                cam_b = k;
            }
        }
        disp_mode_ = m0;
        disp_shot_ = s0;
        disp_refresh(L, true);
        line("Original through each fixed camera (index (no.): triangles smoothed): " + (cl.empty() ? std::string("none") : cl));
        check(bad == 0, "Original through each fixed camera: the smoothed triangles with the bake's colours and normals, the rest as the room colours them");
        check(cam_b >= 0, "Original: a camera that shows the smoothed polygons");
        if (cam_b < 0) {
            finish();
            return;
        }
        disp_look(L, cam_b);
        return;
    }
    if (raw == 140) {
        const std::vector<CameraRec> cams = cams_now(L.c);
        const int no = cam_b < (int)cams.size() ? cams[cam_b].raw[2] : -1;
        check(disp_mode_ == 0 && view_cam_ == cam_b && disp_shot_ == cam_b, strfmt("Original through camera no. %d (the page's mode and shot)", no));
        const Seen s = seen(sm);
        say(s, strfmt("Original through camera no. %d", no));
        checks(s, "Original");
        check(smooth_n_ == n_b, "Original: as the cameras' pass found");
        check(pane_shown_ && v3d_scene_ok_ && scr_mesh_key_ == disp_key_, "the left view through the camera: Display's mesh as drawn now (disp_mesh_sm_)");
        snap_path = path_u8(dir / "smooth_2_original.png");
        return;
    }
    if (raw == 146) {   // the Rooms view (room_mesh): the room's polygons and its pieces smoothed, its own colours kept (Lit "As in the game")
        room_mesh(L, true);
        const std::vector<BakeGroup> g = bake_groups(L.c);
        int sn = 0, org_bad = 0, no_rec = 0;
        for (size_t i = 0; i < view_fx_.size() && i < view_tris_.size(); i++) {
            if (!view_fx_[i].sn) continue;
            sn++;
            PolyKey k;
            const auto it = poly_of(g, view_tris_[i], k) ? sm.find(k) : sm.end();
            if (it == sm.end()) {
                no_rec++;
                continue;
            }
            for (int j = 0; j < 3; j++)
                if ((view_tris_[i].rgb[j] & 0xFFFFFFu) != col(it->second.org, smooth_corner(view_tris_[i].part, j))) {
                    org_bad++;
                    break;
                }
        }
        line(strfmt("the Rooms view (With the bake %s): triangles %zu, smoothed %d, with the corners' normals %d", view_bake_ ? "on" : "off",
                    view_tris_.size(), smooth_n_, sn));
        check(smooth_n_ > 0 && sn > 0 && no_rec == 0 && org_bad == 0,
              "the Rooms view: the bake's smoothing drawn, its triangles' own colours kept (Lit \"As in the game\" bakes from them)");
        disp_refresh(L, true);   // Display's mesh in the view again
        return;
    }
    if (raw == 150) {   // Save into a check's copy: "smooth" by the rule, as the bake has it
        std::string err, e2;
        const fs::path sc = dir / "save_check.json";
        const bool ok = disp_save_room(L, err, sc);
        json f;
        const bool rd = ok && bake_read(sc, f, e2);
        const bool same = rd && f.contains("smooth") && keep.contains("smooth") && f["smooth"] == keep["smooth"];
        line(strfmt("Save into %s: %s%s; its \"smooth\" %zu entries, the bake's %zu", path_u8(sc).c_str(), ok ? "written" : "NOT written: ",
                    ok ? "" : err.c_str(), rd && f.contains("smooth") ? f["smooth"].size() : (size_t)0,
                    keep.contains("smooth") ? keep["smooth"].size() : (size_t)0));
        check(same, "Save: \"smooth\" by the rule (the room the game reads) - as the bake has it");
        finish();
        return;
    }
}

// 09.12.2026 (S116): --packbake-probe <dir> (checks; <dir>\RoomBake - its own copy, the base; --mods <dir>\mods with the packages
// A, B, C - mod.json each, all on in load_order.txt in that order - and --work A; a room with a bake and lights in that RoomBake).
// 10.12.2026 (S118): the public studio's way (pb_public_) - Save in Edit Mesh writes only what differs from the base (the probe's
// RoomBake's file of the room, as his bake in the game) into the package worked in: mods\A\rooms\STxxx\edit_mesh.json (editmesh.h),
// RoomBake not written, no Bake lights; B opens the room with the base (not A's edits), its own Save does not touch A's; back in A
// its edits are there, B after it is named (the game lays B's too), Mod packages see no conflict in two packages' edits; C (nothing)
// opens with the base and gets no file; Edit Mesh's changes not saved go on where the same room is under them (mods itself here), not
// over a package's own edits (B); saved in mods itself, a package with none (C) opens with the base, not mods itself's, and a change
// not saved over mods itself's edits is not put over it (Edit Mesh says why); A's edits taken back and saved - its file goes (none
// left). Then his studio's (a RoomBake beside it, the mod's own data): it opens RoomBake's, not the edits in mods, the label says
// the dev game lays B's over it; Save and Bake lights write the probe's RoomBake, nothing in mods. packbake_probe.txt in <dir>
void App::packbake_probe(Loaded& L) {
    const fs::path dir = u8path(pb_probe_), rb = dir / "RoomBake", md = dir / "mods";
    auto line = [&](const std::string& s) { pb_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        line(std::string(ok ? "ok   " : "FAIL ") + what);
        if (!ok) pb_fail_++;
    };
    auto finish = [&]() {
        line(strfmt("\n%s: %d FAIL", pb_fail_ ? "BAD" : "OK", pb_fail_));
        write_text(dir / "packbake_probe.txt", pb_log_);
        pb_probe_n_ = -1000;
    };
    // every file of the probe's RoomBake: its size and FNV-1a (RoomBake is never written by a public studio)
    auto base_sig = [&]() {
        std::map<std::string, std::string> m;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(rb, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            Bytes b;
            read_file(it->path(), b);
            uint64_t h = 1469598103934665603ull;
            for (uint8_t c : b) h = (h ^ c) * 1099511628211ull;
            m[path_u8(it->path().lexically_relative(rb))] = strfmt("%zu %016llx", b.size(), (unsigned long long)h);
        }
        return m;
    };
    static double t0 = 0;
    static std::map<std::string, std::string> base0;
    static Bytes a_em, b_em, m_em;
    static std::string st, base_file;
    const double now = ImGui::GetTime();
    int& n = pb_probe_n_;
    RoomEdit& E = L.ed;
    const uint16_t TA = 0x0A01, CA = 0x0B01, TB = 0x0A02, CB = 0x0B02, TC = 0x0A03, CC = 0x0B03, TD = 0x0A04, CD = 0x0B04;   // a two-sided texture each: a fix
    const uint16_t TE = 0x0A05, CE = 0x0B05;   // his studio's fix (RoomBake)
    auto has = [](const json& doc, uint16_t t, uint16_t c) { return doc.is_object() && two_sided_tex_has(doc, t, c); };
    auto same_p = [](const fs::path& x, const fs::path& y) { return !x.empty() && x.lexically_normal() == y.lexically_normal(); };
    // a package's edits of the room (mods itself's: pk "")
    auto em_file = [&](const char* pk) { return (*pk ? md / pk : md) / "rooms" / u8path("ST" + st) / kEditMeshFile; };
    auto em_doc = [&](const char* pk) {
        json j;
        return em_read(em_file(pk), j) ? j : json();
    };
    // the edits hold only the probe's fix t, c: the file's top keys and "two_sided_tex" with that one record (nothing else of the
    // room written: what the base has already is not in the edits)
    auto only_fix = [&](const json& m, uint16_t t, uint16_t c, std::string& why) {
        if (!m.is_object()) {
            why = "no edits read";
            return false;
        }
        for (auto it = m.begin(); it != m.end(); ++it) {
            const std::string& k = it.key();
            if (k != "format" && k != "room" && k != "made_by" && k != "made" && k != "base_made" && k != "two_sided_tex") {
                why = "a section more: " + k + " (" + em_summary(m) + ")";
                return false;
            }
        }
        const json* tw = m.contains("two_sided_tex") ? &m["two_sided_tex"] : nullptr;
        if (!tw || !tw->is_array() || tw->size() != 1) {
            why = "two_sided_tex: " + (tw ? tw->dump() : std::string("none"));
            return false;
        }
        json one = {{"two_sided_tex", *tw}};
        if (!two_sided_tex_has(one, t, c)) {
            why = "two_sided_tex not the fix: " + tw->dump();
            return false;
        }
        why = em_summary(m);
        return m.value("made_by", std::string()) == "DinoCrisisME Studio" && m.value("format", std::string()) == kEditMeshFormat &&
               m.value("room", std::string()) == st && !m.value("made", std::string()).empty();
    };
    auto names = [](const std::vector<std::string>& v) {
        std::string s;
        for (const std::string& x : v) s += (s.empty() ? "" : ", ") + x;
        return s.empty() ? std::string("none") : s;
    };
    auto in = [](const std::vector<std::string>& v, const char* x) { return std::find(v.begin(), v.end(), std::string(x)) != v.end(); };
    auto to_work = [&](const char* pk, int next) {
        set_.work = pk;
        work_changed();
        line(std::string("-- the package worked in: ") + (*pk ? pk : "mods itself"));
        n = next;
        t0 = now;
    };
    // Edit Mesh of the room again after a change of the package (its bake read again)
    auto ready = [&]() { return disp_.f == L.c.file && E.disp_on && !disp_.st.empty() && !job_ && now - t0 > 1.0; };
    auto late = [&](const char* what) {
        if (now - t0 < 60) return false;
        check(false, std::string(what) + ": Edit Mesh of the room again within 60 s");
        finish();
        return true;
    };
    std::error_code ec;
    if (n == 0) {
        if (t0 == 0) t0 = now;
        if (!(ready() && now - t0 > 2.0)) {
            if (now - t0 > 120) {
                check(false, "the room's Edit Mesh within 120 s");
                finish();
            }
            return;
        }
        st = disp_.st;
        fs::create_directories(dir, ec);
        packs_rescan();   // the packages' names (mod.json) for room_mesh_mods and the conflicts
        line("packbake probe (S118): room ST" + st + ", the package worked in: " + set_.work);
        line("RoomBake " + path_u8(bake_dir()) + "; the package's rooms " + path_u8(mod_rooms_dir()) + "; the base " + room_base_key(st));
        check(bake_dir() == rb, "the probe's own RoomBake (never the real one)");
        check(bakes_in_mod(), "first the public studio's way: the edits into the mod");
        check(mods_named_ && same_p(mod_rooms_dir(), md / "A" / "rooms"), "Save's edits: <dir>\\mods\\A\\rooms (the package worked in)");
        if (bake_dir() != rb || !same_p(mod_rooms_dir(), md / "A" / "rooms")) {
            finish();
            return;
        }
        base0 = base_sig();
        base_file = path_u8(rb / "display" / u8path("ST" + st + ".json"));
        line(strfmt("the probe's RoomBake: %d files", (int)base0.size()));
        check(fs::is_regular_file(u8path(base_file), ec), "the room has a bake in RoomBake (the probe's base): " + base_file);
        fs::path bf;
        room_base_key(st, nullptr, &bf);
        check(same_p(bf, u8path(base_file)), "the base of the room: the probe's RoomBake's file (" + path_u8(bf) + ")");
        check(disp_.file.is_object() && !disp_.file_mod && disp_.file_p == room_bake_key(st) && !fs::exists(em_file("A"), ec),
              "A has no edits of the room: Edit Mesh opened with the base (" + disp_.file_p + ", " + disp_.file_base + ")");
        check(!has(E.disp, TA, CA) && !has(E.disp, TB, CB) && !has(E.disp, TC, CC), "the room's doc: none of the probe's fixes yet");
        if (E.lights_disc.empty()) lights_load(L);
        check(lights_bake_file(L, true).empty(), "a public studio: no Bake lights (its lamps - the mod's lights.json)");
        two_sided_tex_set(E.disp, TA, CA, true);   // A's fix
        E.hist_next = "Probe: A's fix";
        const int r = save_all(false);
        line(strfmt("Save in A: %d (%s; %s)", r, status_.c_str(), disp_msg_.c_str()));
        n = 1;
        t0 = now;
        return;
    }
    if (n == 1) {
        if (now - t0 < 0.5) return;
        const fs::path fa = em_file("A");
        std::string why;
        const bool only = only_fix(em_doc("A"), TA, CA, why);   // (why: before the line is made)
        check(only, "Save in A: only A's fix in " + path_u8(fa) + " (" + why + ")");
        check(E.disp == E.disp_saved, "Edit Mesh: nothing unsaved after Save");
        check(disp_.file_mod && disp_.file_p == room_bake_key(st) && has(disp_.file, TA, CA),
              "Edit Mesh takes the base with A's edits now (" + disp_.file_p + ")");
        check(base_sig() == base0, "RoomBake: no file of it written or changed by Save");
        read_file(fa, a_em);
        const YourBake* yb = yours_of("ST" + st);
        check(yb && yb->kind[0] == 1 && yb->where[0] == "mods\\A\\rooms\\ST" + st + "\\edit_mesh.json",
              "the room's mark: edited by you, " + (yb ? yb->where[0] : std::string("none")));
        check(!fs::exists(md / "A" / "bake", ec), "A: no bake folder (the edits are in the room's folder)");
        to_work("B", 2);
        return;
    }
    if (n == 2) {
        if (!ready()) {
            late("B");
            return;
        }
        check(same_p(mod_rooms_dir(), md / "B" / "rooms"), "in B: the package's rooms " + path_u8(mod_rooms_dir()));
        check(!disp_.file_mod && !has(E.disp, TA, CA) && E.disp == E.disp_saved, "B has no edits of the room: it opens with the base, not A's (" +
                                                                                     disp_.file_p + ")");
        const std::vector<std::string> who = room_mesh_mods(st);
        check(who.size() == 1 && in(who, "Probe A"), "B: the game lays A's edits too - named (" + names(who) + ")");
        two_sided_tex_set(E.disp, TB, CB, true);   // B's own fix
        E.hist_next = "Probe: B's fix";
        const int r = save_all(false);
        line(strfmt("Save in B: %d (%s; %s)", r, status_.c_str(), disp_msg_.c_str()));
        n = 3;
        t0 = now;
        return;
    }
    if (n == 3) {
        if (now - t0 < 0.5) return;
        const fs::path fb = em_file("B");
        std::string why;
        const bool only = only_fix(em_doc("B"), TB, CB, why);
        check(only, "Save in B: only B's fix in its edits, nothing of A's (" + why + ")");
        Bytes a_now;
        check(read_file(em_file("A"), a_now) && a_now == a_em, "A's edits not touched by B's Save");
        check(base_sig() == base0, "RoomBake: no file of it written or changed");
        read_file(fb, b_em);
        packs_rescan();
        const int ia = packs_.find("A"), ib = packs_.find("B");
        bool conflict = false;
        for (int k : {ia, ib}) {
            if (k < 0) continue;
            for (const std::vector<std::string>* v : {&packs_.packs[(size_t)k].loses, &packs_.packs[(size_t)k].wins})
                for (const std::string& s : *v) {
                    line("  " + packs_.packs[(size_t)k].name + "'s conflict: " + s);
                    std::string ls = s;
                    for (char& c : ls) c = (char)tolower((unsigned char)c);
                    conflict = conflict || ls.find("edit_mesh") != std::string::npos;
                }
        }
        check(ia >= 0 && ib >= 0 && !conflict, "Mod packages: A's and B's edits of the room are no conflict (the game lays both)");
        to_work("A", 4);
        return;
    }
    if (n == 4) {
        if (!ready()) {
            late("back in A");
            return;
        }
        check(disp_.file_mod && has(E.disp, TA, CA) && !has(E.disp, TB, CB) && E.disp == E.disp_saved,
              "back in A: its own edits, A's fix in place, nothing unsaved (" + disp_.file_p + ")");
        const std::vector<std::string> who = room_mesh_mods(st);
        check(who.size() == 1 && in(who, "Probe B"), "A: B after it has edits of the room - named (" + names(who) + ")");
        to_work("C", 5);
        return;
    }
    if (n == 5) {
        if (!ready()) {
            late("C");
            return;
        }
        check(!disp_.file_mod && !has(E.disp, TA, CA) && !has(E.disp, TB, CB), "C (an empty package): it opens with the base");
        const std::vector<std::string> who = room_mesh_mods(st);
        check(who.size() == 2 && in(who, "Probe A") && in(who, "Probe B"), "C: A's and B's edits named (" + names(who) + ")");
        check(!fs::exists(md / "C" / "rooms", ec), "C: opening wrote nothing (no rooms folder)");
        two_sided_tex_set(E.disp, TC, CC, true);   // a change not saved
        E.hist_next = "Probe: a change not saved";
        to_work("B", 6);
        return;
    }
    if (n == 6) {
        if (!ready()) {
            late("B again");
            return;
        }
        check(disp_.file_mod && has(E.disp, TB, CB) && has(E.disp, TC, CC) && E.disp != E.disp_saved,   // (S182) laid over, by records
              "B has edits of its own: they stay, C's change not saved is laid over them, not saved yet");
        check(disp_msg_.find("are laid over the room of") != std::string::npos, "Edit Mesh says so: " + disp_msg_);
        to_work("C", 7);
        return;
    }
    if (n == 7) {
        if (!ready()) {
            late("C again");
            return;
        }
        check(!disp_.file_mod && has(E.disp, TC, CC) && !has(E.disp, TB, CB) && E.disp != E.disp_saved,
              "C again: the change not saved is back with it, nothing of B's own came along");
        to_work("", 8);
        return;
    }
    if (n == 8) {
        if (!ready()) {
            late("mods itself");
            return;
        }
        check(same_p(mod_rooms_dir(), md / "rooms"), "mods itself: the rooms " + path_u8(mod_rooms_dir()));
        check(!disp_.file_mod && has(E.disp, TC, CC) && E.disp != E.disp_saved,
              "mods itself has no edits of the room either: the change not saved goes on there (Save writes it)");
        check(!fs::exists(md / "C" / "rooms", ec) && !fs::exists(md / "rooms", ec), "C and mods itself: nothing written yet");
        E.hist_next = "Probe: mods itself's fix";
        const int r = save_all(false);   // as "Save without a mod": into mods itself's rooms
        line(strfmt("Save in mods itself: %d (%s; %s)", r, status_.c_str(), disp_msg_.c_str()));
        n = 9;
        t0 = now;
        return;
    }
    if (n == 9) {
        if (now - t0 < 0.5) return;
        std::string why;
        const bool only = only_fix(em_doc(""), TC, CC, why);
        check(only, "Save in mods itself: only its fix in " + path_u8(em_file("")) + " (" + why + ")");
        check(E.disp == E.disp_saved && disp_.file_mod, "Edit Mesh takes mods itself's edits now (" + disp_.file_p + ")");
        read_file(em_file(""), m_em);
        two_sided_tex_set(E.disp, TD, CD, true);   // a change not saved over mods itself's edits
        E.hist_next = "Probe: a change not saved";
        to_work("C", 10);
        return;
    }
    if (n == 10) {
        if (!ready()) {
            late("C after mods itself");
            return;
        }
        check(!disp_.file_mod && !has(E.disp, TC, CC) && has(E.disp, TD, CD) && E.disp != E.disp_saved,
              "C (a mod from the game): the base, not mods itself's edits; the change not saved is laid over it");
        check(disp_msg_.find("are laid over the room of") != std::string::npos, "Edit Mesh says so: " + disp_msg_);
        const std::vector<std::string> who = room_mesh_mods(st);
        check(who.size() == 3 && in(who, "the mods folder itself"), "C: A's, B's and mods itself's edits named (" + names(who) + ")");
        check(base_sig() == base0, "RoomBake: no file of it written or changed");
        Bytes a_now, b_now;
        check(read_file(em_file("A"), a_now) && a_now == a_em && read_file(em_file("B"), b_now) && b_now == b_em,
              "A's and B's edits as their own Saves wrote them");
        check(!fs::exists(md / "C" / "rooms", ec), "C: nothing written");
        to_work("A", 11);
        return;
    }
    if (n == 11) {
        if (!ready()) {
            late("A, its fix taken back");
            return;
        }
        check(has(E.disp, TA, CA) && has(E.disp, TD, CD) && E.disp != E.disp_saved, "A: its edits, the change not saved over them");
        two_sided_tex_set(E.disp, TD, CD, false);   // the change taken back, then A's fix: A as the base
        two_sided_tex_set(E.disp, TA, CA, false);
        E.hist_next = "Probe: A's fix taken back";
        const int r = save_all(false);
        line(strfmt("Save in A with no fix: %d (%s; %s)", r, status_.c_str(), disp_msg_.c_str()));
        n = 12;
        t0 = now;
        return;
    }
    if (n == 12) {
        if (now - t0 < 0.5) return;
        check(!fs::exists(em_file("A"), ec) && !fs::exists(md / "A" / "rooms" / u8path("ST" + st), ec),
              "Save with no edits left: A's file and the room's folder in A gone (" + disp_msg_ + ")");
        check(!disp_.file_mod && !has(disp_.file, TA, CA) && E.disp == E.disp_saved, "Edit Mesh: the base, nothing unsaved");
        check(base_sig() == base0, "RoomBake at the end of the public studio's way: no file of it written or changed");
        // 10.12.2026: his studio's way - a RoomBake beside it, the mod's own data: the bakes into it, the edits in mods not his
        pb_public_ = false;
        line("-- his studio (a RoomBake beside it): the bakes into RoomBake, the mod's own data");
        to_work("A", 13);
        return;
    }
    const fs::path rf = rb / "display" / u8path("ST" + st + ".json"), rl = rb / "lights" / u8path("ST" + st + ".json");
    if (n == 13) {
        if (!ready()) {
            late("his studio, in A");
            return;
        }
        check(!bakes_in_mod(), "his studio: the bakes not into mods");
        check(same_p(room_bake_out(st, "display"), rf), "Save's bake: <dir>\\RoomBake\\display (" + path_u8(room_bake_out(st, "display")) + ")");
        check(!disp_.file_mod && disp_.file_p == room_bake_key(st) && !has(E.disp, TB, CB) && !has(E.disp, TC, CC) && E.disp == E.disp_saved,
              "B and mods itself have edits of the room: his studio opens RoomBake's all the same, nothing unsaved (" + disp_.file_p + ")");
        const std::vector<std::string> who = room_mesh_mods(st);
        check(who.size() == 2 && in(who, "Probe B") && in(who, "the mods folder itself"),
              "the label: the dev game lays the edits in mods over RoomBake's - B's and mods itself's (" + names(who) + ")");
        if (E.lights_disc.empty()) lights_load(L);
        check(same_p(lights_bake_file(L, true), rl) && same_p(lights_bake_file(L), rl),
              "the lights' bake: RoomBake's read and written (" + path_u8(lights_bake_file(L, true)) + ")");
        two_sided_tex_set(E.disp, TE, CE, true);   // his fix
        E.hist_next = "Probe: his fix";
        const int r = save_all(false);
        line(strfmt("Save in his studio: %d (%s; %s)", r, status_.c_str(), disp_msg_.c_str()));
        n = 14;
        t0 = now;
        return;
    }
    if (n == 14) {
        if (now - t0 < 0.5) return;
        json fj;
        std::string err;
        const bool rd = bake_read(rf, fj, err) && fj.is_object();
        const json rd_doc = rd ? bake_doc_of_file(fj) : json();
        check(rd && fj.value("made_by", std::string()) == "DinoCrisisME Studio" && has(rd_doc, TE, CE) && !has(rd_doc, TA, CA) && !has(rd_doc, TB, CB) &&
                  !has(rd_doc, TC, CC),
              "Save: RoomBake's bake of the room with his fix, made by the studio, nothing of the edits in mods (" + path_u8(rf) +
                  (err.empty() ? std::string() : ", " + err) + ")");
        check(!fj.contains("format") && !fj.contains("base_made"), "RoomBake's file: the whole bake, not edits");
        check(E.disp == E.disp_saved && disp_.file_p == room_bake_key(st) && has(disp_.file, TE, CE), "Edit Mesh: nothing unsaved, RoomBake's taken (" +
                                                                                                          disp_.file_p + ")");
        const YourBake* yb = yours_of("ST" + st);
        check(yb && yb->kind[0] == 1 && yb->where[0] == "RoomBake\\display\\ST" + st + ".json",
              "the room's mark: baked by you, " + (yb ? yb->where[0] : std::string("none")));
        lights_bake_write(L);
        Bytes lb;
        json lj;
        bool lok = read_file(rl, lb);
        if (lok) try {
                lj = json::parse(lb.begin(), lb.end());
            } catch (...) {
                lok = false;
            }
        check(lok && lj.is_object() && lj.value("made_by", std::string()) == "DinoCrisisME Studio" && lj.contains("lights"),
              "Bake lights: RoomBake's lights of the room written by the studio (" + E.msg + ")");
        auto sig = base_sig(), was = base0;
        for (auto* m : {&sig, &was}) {
            m->erase(path_u8(fs::path("display") / u8path("ST" + st + ".json")));
            m->erase(path_u8(fs::path("lights") / u8path("ST" + st + ".json")));
        }
        check(sig == was, "RoomBake: only the room's display and lights written, the rest as it was");
        Bytes b_now, m_now;
        check(read_file(em_file("B"), b_now) && b_now == b_em && read_file(em_file(""), m_now) && m_now == m_em && !fs::exists(em_file("A"), ec),
              "the edits in mods (B's, mods itself's) not touched, A's none");
        check(!fs::exists(md / "C" / "rooms", ec) && !fs::exists(md / "A" / "bake", ec) && !fs::exists(md / "B" / "bake", ec) &&
                  !fs::exists(md / "bake", ec) && !fs::exists(md / "B" / "rooms" / u8path("ST" + st) / "lights.json", ec),
              "nothing more written in mods");
        finish();
        return;
    }
}

// 10.12.2026 (S118): --emnoise-probe <dir> (checks; --base-exe <the game's exe>: its pack's bakes of the rooms - the base, only
// read; --mods <an empty folder>; --select <a room> --item display): every room with his bake in that pack opened in Edit Mesh -
// the bake Save would make of it with no change into <dir>\full\STxxx.json, all that differs from the base (room_edits_of with no
// again) into <dir>\edits\STxxx.json, each section's records counted: what the studio bakes otherwise than his bake has it (its
// rules of now over his older bake; S119 takes his rooms' data from that pack). On each room: (S118b) what a public studio's Save
// with no change writes - only what differs from its own bake of the base (em_own): nothing; a Hide on a polygon with no mark, no
// layer and no piece's setting - only it (<dir>\change\STxxx.edits.json); the format: the edits laid over the base give that bake
// (em_apply; the top keys and "smooth" aside), the edits of that are the same edits (em_diff), a file written and read back is the
// same (em_write, em_read); on the first - no change, no edits (em_empty), two packages' edits one over the other (em_compose) and
// em_own on a made-up room. Nothing of the mods or a RoomBake written. emnoise_probe.txt in <dir> (written after each room)
void App::emnoise_probe(Loaded& L) {
    const fs::path dir = u8path(emn_probe_);
    static std::vector<std::string> rooms;
    static std::set<std::string> his_dat;                    // the rooms with his own data in the pack (roomedit/rooms)
    static std::map<std::string, std::array<int, 4>> secs;   // a section: the rooms with records of it, the records, the rooms with
                                                             // removed ones, the removed
    static std::map<std::string, std::array<int, 2>> chk;    // a check: ok, fail
    static int clean[2] = {0, 0}, with[2] = {0, 0}, lost = 0;
    static const DiscFile* want = nullptr;
    static double t0 = 0;
    static bool composed = false;
    const double now = ImGui::GetTime();
    int& n = emn_n_;
    RoomEdit& E = L.ed;
    auto line = [&](const std::string& s) { emn_log_ += s + "\n"; };
    auto check = [&](const char* what, bool ok, const std::string& why) {
        chk[what][ok ? 0 : 1]++;
        if (!ok) {
            emn_fail_++;
            line(std::string("FAIL ") + what + ": " + why);
        }
        return ok;
    };
    auto report = [&](bool end) {
        std::string s = emn_log_;
        s += strfmt("\n-- %d of %zu rooms: the studio bakes as his bake %d (his data %d), otherwise %d (his data %d) - not written,"
                    " not opened %d\n", emn_room_, rooms.size(), clean[0] + clean[1], clean[1], with[0] + with[1], with[1], lost);
        s += "the sections the studio bakes otherwise (rooms with records, records; rooms with removed ones, removed):\n";
        for (const auto& kv : secs)
            s += strfmt("  %-18s %4d %6d   %4d %6d\n", kv.first.c_str(), kv.second[0], kv.second[1], kv.second[2], kv.second[3]);
        s += "the checks (ok, FAIL):\n";
        for (const auto& kv : chk) s += strfmt("  %-34s %5d %5d\n", kv.first.c_str(), kv.second[0], kv.second[1]);
        if (end) s += strfmt("\n%s: %d FAIL\n", emn_fail_ ? "BAD" : "OK", emn_fail_);
        write_text(dir / "emnoise_probe.txt", s);
    };
    auto finish = [&]() {
        report(true);
        n = -1000;
    };
    // a section as compared: none for an empty one, else its records in one order
    auto sec = [](const json& d, const std::string& k) {
        if (!d.is_object() || !d.contains(k)) return json();
        const json& v = d[k];
        if (v.is_null() || ((v.is_array() || v.is_object()) && v.empty())) return json();
        return em_canon(v);
    };
    auto top = [](const std::string& k) {
        static const std::set<std::string> t = {"version", "room", "base", "made_by", "made", "rules", "rules_set", "from_data",
                                                "from_export", "export_fnv", "format", "base_made", "removed"};
        return t.count(k) > 0;
    };
    // the sections that differ (the top keys and "smooth" aside)
    auto differ = [&](const json& a, const json& b) {
        std::set<std::string> ks;
        for (const json* d : {&a, &b})
            if (d->is_object())
                for (auto it = d->begin(); it != d->end(); ++it)
                    if (!top(it.key()) && it.key() != "smooth") ks.insert(it.key());
        std::string s;
        for (const std::string& k : ks)
            if (sec(a, k) != sec(b, k)) s += (s.empty() ? "" : ", ") + k;
        return s;
    };
    auto next = [&]() {
        emn_room_++;
        n = 1;
        report(false);
    };
    std::error_code ec;
    if (n == 0) {
        if (t0 == 0) t0 = now;
        if (!(disp_.f == L.c.file && E.disp_on && !job_ && now - t0 > 2.0)) {
            if (now - t0 > 120) {
                line("FAIL the first room's Edit Mesh within 120 s");
                emn_fail_++;
                finish();
            }
            return;
        }
        fs::create_directories(dir / "full", ec);
        fs::create_directories(dir / "edits", ec);
        fs::path exe;
        room_base_key(disp_.st, &exe);
        line("emnoise probe (S118): the base " + path_u8(exe) + "; mods " + path_u8(mods_root()) + "; RoomBake " + path_u8(bake_dir()));
        std::map<std::string, std::string> files;
        std::string err;
        if (exe.empty() || !bakes_in_mod() || !cc_pack_files(exe.wstring(), {"roombake/display/", "roomedit/rooms/"}, files, &err)) {
            line("FAIL no pack to read (" + (exe.empty() ? std::string("no --base-exe") : !bakes_in_mod() ? std::string("not a public studio") : err) + ")");
            emn_fail_++;
            finish();
            return;
        }
        for (const auto& kv : files) {
            const std::string& f = kv.first;
            if (f.rfind("roombake/display/st", 0) == 0 && f.size() > 24 && f.compare(f.size() - 5, 5, ".json") == 0)
                rooms.push_back(upper(f.substr(19, f.size() - 24)));
            else if (f.rfind("roomedit/rooms/st", 0) == 0 && f.size() > 21 && f.compare(f.size() - 4, 4, ".dat") == 0)
                his_dat.insert(upper(f.substr(17, f.size() - 21)));
        }
        line(strfmt("the pack: %zu bakes of rooms, %zu rooms with his data (roomedit/rooms)\n", rooms.size(), his_dat.size()));
        n = 1;
        emn_room_ = 0;
        return;
    }
    if (n == 1) {
        if (emn_room_ >= (int)rooms.size()) {
            finish();
            return;
        }
        const std::string& st = rooms[(size_t)emn_room_];
        want = disc_.find("ST" + st + ".DAT");
        if (!want) {
            line("ST" + st + ": no such room on the disc");
            lost++;
            next();
            return;
        }
        if (!(sel_.f == want && sel_.k == K_DISPLAY)) select(Sel{want, K_DISPLAY, -1, -1});
        t0 = now;
        n = 2;
        return;
    }
    if (n != 2 || emn_room_ >= (int)rooms.size()) return;
    const std::string st = rooms[(size_t)emn_room_];
    const bool here = L.c.file == want && disp_.f == L.c.file && E.disp_on && disp_.st == st && !job_ && disp_.file_p == room_bake_key(st);
    if (!here || now - t0 < 0.5) {
        if (now - t0 > 60) {
            line("FAIL ST" + st + ": Edit Mesh of the room within 60 s");
            emn_fail_++;
            lost++;
            next();
        }
        return;
    }
    const bool his = his_dat.count(st) > 0;
    const fs::path ff = dir / "full" / u8path("ST" + st + ".json");
    std::string err;
    json full, edits, base, own, again_bake;
    if (!disp_save_room(L, err, ff, nullptr, &again_bake) || !bake_read(ff, full, err) || !full.is_object()) {
        check("the bake made", false, "ST" + st + ": " + err);
        lost++;
        next();
        return;
    }
    const bool made = room_edits_of(st, full, edits, &base, err);   // (err: before the line is made)
    if (!check("the edits made", made, "ST" + st + ": " + err)) {
        lost++;
        next();
        return;
    }
    check("a base of his", !(base.size() == 3 && base.value("base", std::string()) == "room" && !base.contains("made_by")),
          "ST" + st + ": the pack's bake not read (" + disp_.err + ")");
    check("the studio's own bake of the base", again_bake.is_object(), "ST" + st + ": none made");
    // (S118b) what a public studio's Save with no change writes: only what differs from its own bake of the base - nothing
    std::string oe;
    const bool own_made = room_edits_of(st, full, own, nullptr, oe, &again_bake);
    check("a Save with no change writes nothing", own_made && em_empty(own), "ST" + st + ": " + (own_made ? em_summary(own) : oe));
    const fs::path ef = dir / "edits" / u8path("ST" + st + ".json");
    std::string we;
    const bool wrote = em_write(ef, edits, we);
    if (em_empty(edits)) {
        clean[his ? 1 : 0]++;
        line("ST" + st + (his ? " (his data)" : "") + ": the studio bakes it as his bake");
    } else {
        with[his ? 1 : 0]++;
        line("ST" + st + (his ? " (his data)" : "") + ": the studio bakes otherwise (not written): " + em_summary(edits));
        for (auto it = edits.begin(); it != edits.end(); ++it) {
            const std::string& k = it.key();
            if (k == "removed") {
                if (it->is_object())
                    for (auto r = it->begin(); r != it->end(); ++r) {
                        secs[r.key()][2]++;
                        secs[r.key()][3] += r->is_array() ? (int)r->size() : 1;
                    }
                continue;
            }
            if (top(k)) continue;
            secs[k][0]++;
            secs[k][1] += it->is_array() || it->is_object() ? (int)it->size() : 1;
        }
    }
    // the format on the room (the edits of all that differs from the base)
    const json applied = em_apply(base, edits);
    const std::string d1 = differ(full, applied);
    check("em_apply(base, edits) = the bake", d1.empty(), "ST" + st + ": differ in " + d1);
    json re_d = em_diff(applied, base, st, "x"), e1 = edits;
    re_d.erase("made");
    e1.erase("made");
    check("em_diff(that, base) = the edits", em_canon(re_d) == em_canon(e1), "ST" + st + ": " + em_summary(re_d) + " / " + em_summary(e1));
    json back;
    std::string re;
    const bool same = wrote && em_read(ef, back, &re) && back == edits;
    check("em_write, em_read: the same", same, "ST" + st + ": " + we + re);
    // (S118b) a change of the modder's: a Hide on a polygon of the room with no mark, no layer and no piece's setting - only it
    // written, whatever the studio bakes otherwise
    {
        std::set<uint32_t> busy;   // the groups with a layer, a polygon's layer or a piece's setting
        if (full.contains("layers") && full["layers"].is_object())
            for (auto it = full["layers"].begin(); it != full["layers"].end(); ++it) {
                uint32_t v = 0;
                if (hex_parse(it.key(), v)) busy.insert(v);
            }
        for (const char* s : {"poly_layers", "pieces"})
            for (const json& r : arr_of(full, s)) {
                uint32_t v = 0;
                if (hex_parse(sval(r, "gp"), v)) busy.insert(v);
            }
        std::set<PolyKey> marked;
        std::set<uint32_t> whole;
        for (const json& r : arr_of(full, "marks")) {
            PolyKey q;
            if (!poly_from(r, q)) continue;
            if (q.tq) marked.insert(q);
            else whole.insert(q.gp);
        }
        PolyKey k;
        for (const BakeGroup& bg : bake_groups(L.c)) {
            if (busy.count(bg.gp) || whole.count(bg.gp)) continue;
            for (int i = 0; i < (int)bg.nq + (int)bg.nt && !k.tq; i++) {
                const PolyKey q{bg.gp, i < (int)bg.nq ? 'q' : 't', i < (int)bg.nq ? i : i - (int)bg.nq};
                if (!marked.count(q)) k = q;
            }
            if (k.tq) break;
        }
        if (!k.tq) line("  (no polygon with no mark for a change)");
        else {
            const json keep_d = E.disp;
            json m = poly_json(k);
            m["mark"] = "hide";
            if (!E.disp.contains("marks") || !E.disp["marks"].is_array()) E.disp["marks"] = json::array();
            E.disp["marks"].push_back(m);
            fs::create_directories(dir / "change", ec);
            const fs::path cf = dir / "change" / u8path("ST" + st + ".json");
            json full2, again2, own2;
            std::string ce;
            const bool baked = disp_save_room(L, ce, cf, nullptr, &again2) && bake_read(cf, full2, ce) && full2.is_object();
            E.disp = keep_d;
            fs::remove(cf, ec);
            const bool own2_made = baked && room_edits_of(st, full2, own2, nullptr, ce, &again2);
            bool only = own2_made && own2.is_object() && !own2.contains("removed");
            int hides = 0;
            std::string others;
            if (own2_made)
                for (auto it = own2.begin(); it != own2.end(); ++it) {
                    if (top(it.key())) continue;
                    if (it.key() != "marks" || !it->is_array()) {
                        only = false;
                        others += " " + it.key();
                        continue;
                    }
                    for (const json& r : *it) {
                        PolyKey q;
                        if (poly_from(r, q) && q == k) {
                            if (sval(r, "mark") == "hide") hides++;
                        } else {
                            only = false;
                            others += " " + r.dump();
                        }
                    }
                }
            if (own2_made) em_write(dir / "change" / u8path("ST" + st + ".edits.json"), own2, ce);
            check("a change: only it written", only && hides == 1,
                  "ST" + st + " " + poly_json(k).dump() + ": " + (own2_made ? em_summary(own2) + (others.empty() ? std::string() : "; others:" + others.substr(0, 600)) : ce));
        }
    }
    if (!composed) {   // once: no change - no edits; two packages' edits one over the other; em_own on a made-up room
        composed = true;
        check("em_empty(no change)", em_empty(em_diff(applied, applied, st, "x")), "ST" + st + ": " + em_summary(em_diff(applied, applied, st, "x")));
        json d1x = applied;
        two_sided_tex_set(d1x, 0x0A01, 0x0B01, true);
        const json a = em_diff(d1x, applied, st, "a");
        json d2x = d1x;
        two_sided_tex_set(d2x, 0x0A02, 0x0B02, true);
        two_sided_tex_set(d2x, 0x0A01, 0x0B01, false);
        const auto had = two_sided_tex(applied);
        if (!had.empty()) two_sided_tex_set(d2x, had.begin()->first, had.begin()->second, false);   // one of the base's taken away
        const json b = em_diff(d2x, d1x, st, "b");
        const std::string s1 = differ(em_apply(em_apply(applied, a), b), d2x), s2 = differ(em_apply(applied, em_compose(a, b)), d2x);
        check("em_apply(em_apply(base, a), b)", s1.empty(), "ST" + st + ": differ in " + s1 + " (a " + em_summary(a) + ", b " + em_summary(b) + ")");
        check("em_apply(base, em_compose(a, b))", s2.empty(), "ST" + st + ": differ in " + s2 + " (" + em_summary(em_compose(a, b)) + ")");
        line(strfmt("  (compose: a %s; b %s; the base had %zu two-sided textures)", em_summary(a).c_str(), em_summary(b).c_str(), had.size()));
        // em_own: the base - a hide of q1, a rule's twin of q2, a pull of group 200's q1, a rule's twin on group 300 (in no one's
        // "groups": ST109, ST204 of his); the studio's own bake of it - the twin moved, 300's gone, one more of its own (q3), group
        // 200 of another geometry (its pull moved there); the Save - q1's hide taken off, q4 hidden. Only the Save's own: q4, q1
        // taken out, group 200 (its sig, its pull)
        auto mk = [](const char* gp, const char* t, int i, const char* mark) {
            return json{{"gp", gp}, {"t", t}, {"i", i}, {"mark", mark}};
        };
        json B = {{"version", 1}, {"room", st}, {"made", "base"}, {"groups", {{"100", "AAAA"}, {"200", "BBBB"}}}};
        B["marks"] = json::array({mk("100", "q", 1, "hide"), mk("100", "q", 2, "twin_lose"), mk("200", "q", 1, "pull"),
                                  mk("300", "q", 1, "twin_lose")});
        B["marks"][1]["from"] = "DC_ROOM_DUP_ORDER";
        B["marks"][3]["from"] = "DC_ROOM_DUP_ORDER";
        json A = B;
        A["made"] = "again";
        A["groups"]["200"] = "CCCC";
        A["marks"][1]["move"] = json::array({0.0, 2.0, 0.0});
        A["marks"][2]["move"] = json::array({1.0, 0.0, 0.0});
        A["marks"].erase(3);
        json m3 = mk("100", "q", 3, "twin_lose");
        m3["from"] = "layer";
        A["marks"].push_back(m3);
        json F = A;
        F["made"] = "full";
        F["marks"].erase(0);
        F["marks"].push_back(mk("0100", "q", 4, "hide"));
        const json all_d = em_diff(F, B, st, "x");
        const json o = em_own(all_d, F, A, B);
        std::set<std::string> got;
        for (const json& r : arr_of(o, "marks")) got.insert(sval(r, "gp") + " " + sval(r, "t") + std::to_string(ival(r, "i", -1)));
        const json* orm = o.contains("removed") && o["removed"].contains("marks") ? &o["removed"]["marks"] : nullptr;
        const bool own_ok = em_summary(o) == "groups 1, marks 2; removed: marks 1" &&
                            got == std::set<std::string>{"0100 q4", "200 q1"} && orm && orm->size() == 1 &&
                            sval((*orm)[0], "gp") == "100" && ival((*orm)[0], "i", -1) == 1 && o["groups"].value("200", std::string()) == "CCCC";
        check("em_own(a made-up room)", own_ok, em_summary(all_d) + " -> " + em_summary(o) + " " + o.dump().substr(0, 600));
        const json laid = em_apply(B, o);
        int q2_his = 0;
        for (const json& r : arr_of(laid, "marks"))
            if (sval(r, "gp") == "100" && ival(r, "i", -1) == 2 && !r.contains("move")) q2_his++;
        check("em_apply(base, em_own): his twin stays", q2_his == 1, laid.dump().substr(0, 600));
    }
    next();
}

// 05.12.2026 (S104, review): the copies as the room the game reads has them (convert.h copies_in_block). A build of the room's files
// alone, or the package's build with the animations it puts in, may put a copy elsewhere than that room has it (another package
// after the work package, the merged rooms, a build of the package made before the piece): a copy there at another place - that
// place; one not there - held (unbuilt; Convert all builds it, bake_copies_built puts its marks)
void App::copies_as_game_reads(const DiscFile& f, const fs::path& won, std::map<std::string, PieceCopyPut>& put) {
    if (put.empty()) return;
    Bytes raw;
    FileContent fc;
    if (!won.empty() && read_file(won, raw) && analyze_raw(disc_, f, std::move(raw), fc) && fc.is_room && fc.room_block >= 0 &&
        fc.room_block < (int)fc.blocks.size()) {
        copies_in_block(fc.blocks[fc.room_block].data, fc.blocks[fc.room_block].dest, put);
        return;
    }
    for (auto& kv : put)   // the game reads the disc's room (or one that does not read as a room): none of them there
        if (kv.second.in_room) {
            kv.second.in_room = false;
            kv.second.unbuilt = true;
        }
}

bool App::piece_copies_of(Loaded& L, std::map<std::string, PieceCopyPut>& put, std::string& err) {
    put.clear();
    if (!L.c.is_room || !L.c.file) return true;
    const std::string stem = L.c.file->stem;
    const auto it = copies_cache_.find(stem);
    if (job_) {   // the disc is not read by two at once
        if (it == copies_cache_.end()) {
            err = "a build runs";
            return false;
        }
        put = it->second.put;
        return true;
    }
    const fs::path won = room_dat_won(*L.c.file);   // (review) the room the game reads: the copies as it has them
    const std::string key = room_patch_key(*L.c.file) + dat_stamp(won);   // 13.12.2026 (S124): in a game mode its layers' files too
    if (it != copies_cache_.end() && it->second.key == key) {
        put = it->second.put;
        return true;
    }
    std::error_code ec;
    bool any_dir = false;   // (S124)
    for (const fs::path& d : room_dirs(*L.c.file)) any_dir = any_dir || fs::is_directory(d, ec);
    if (any_dir) {
        const fs::path tmp = calc_home() / "pieces", pd = tmp / u8path(stem), dat = tmp / u8path(stem + ".DAT");
        fs::remove_all(pd, ec);
        fs::create_directories(pd, ec);
        room_patch_copy(*L.c.file, pd);   // (S124) the room's .json and .txt as the game has them (a game mode: with the ones under it)
        ConvertReport rep;
        const bool ok = convert_room(disc_, *L.c.file, pd, dat, rep);
        fs::remove_all(pd, ec);
        fs::remove(dat, ec);
        fs::remove(tmp / ".dcme" / u8path(stem + ".DAT.json"), ec);   // the build's mark of its output (convert.cpp built_marker)
        if (!ok) {
            err = "the room does not build" + (rep.lines.empty() ? std::string() : ": " + rep.lines.back());
            return false;
        }
        const auto p = rep.pieces.find(stem);
        if (p != rep.pieces.end()) put = p->second;
    }
    copies_as_game_reads(*L.c.file, won, put);
    copies_cache_[stem] = {key, put};
    return true;
}

// 05.12.2026 (S104): the package's build put the copies of placed pieces where the game finds them: the bakes of the rooms built
// have the marks of their polygons on those groups (held ones in force again, ones with no copy built held); the copies known
// by the folder's files as they are now - piece_copies_of takes them while they stay so. (review) The build's places as the room
// the game reads has them (copies_as_game_reads: another package after this one, the merged rooms)
// 09.12.2026 (S113): every room built with a bake - its "smooth" by the rule (smooth.h) of the room the game reads now (the bake's
// made_by and the rest as they were, an auto-bake's too); written where it changed
// 10.12.2026 (S118): the room's bake as the game lays it (room_bake_doc: his studio - RoomBake's; a public one - the base with the
// package's edits), what changed written as Save writes it (room_bake_put: a public studio's - what differs from the base, into
// the package's edit_mesh.json)
void App::bake_copies_built(const std::map<std::string, std::map<std::string, PieceCopyPut>>& built) {
    for (const auto& kv : built) {
        copies_cache_.erase(kv.first);   // (review) known again: here for a bake with marks of copies, else by piece_copies_of
        const DiscFile* df = disc_.find(kv.first + ".DAT");
        const std::string st = room_st(kv.first);
        if (!df || st.empty()) continue;
        if (room_bake_out(st, "display").empty()) continue;   // no RoomBake (his studio), no mods folder (a public one)
        json f;
        std::string err;
        if (!room_bake_doc(st, f, &err) || !err.empty() || !f.is_object()) continue;
        const json was = f;
        std::vector<SmoothRec> sm;   // (S113)
        if (smooth_room_read(disc_, *df, mods_root(), sm, nullptr, nullptr, nullptr)) smooth_put(f, sm);
        const bool sm_new = f != was;
        int held = -1;
        std::set<uint32_t> keys;
        std::map<uint32_t, CopyOut> co;
        if (f.contains("piece_copies") || f.contains("piece_copies_held")) {
            std::map<std::string, PieceCopyPut> put = kv.second;
            const fs::path won = room_dat_won(*df);
            copies_as_game_reads(*df, won, put);
            copies_cache_[kv.first] = {room_patch_key(*df) + dat_stamp(won), put};
            const json before = f;
            bake_copies_in(f);
            keys = bake_copy_keys(f);
            co = copies_out_of(put);
            held = bake_copies_out(f, co);
            if (f == before) held = -1;   // its marks as they were
        }
        json put;
        std::string what;
        if (f == was || !room_bake_put(st, f, err, &put, &what)) continue;
        yours_dirty_ = true;
        if (held > 0) disp_held_[st] = copies_held_note(held, keys, co, std::string());
        else if (held == 0) disp_held_.erase(st);
        if (disp_.f && room_st(disp_.f->stem) == st) {
            std::error_code ec;
            disp_.file = put;
            disp_.file_p = room_bake_key(st);
            disp_.file_mod = bakes_in_mod() && fs::is_regular_file(room_edit_mesh(st), ec);
            disp_msg_ = "Edit Mesh: the room's bake has " +
                        (held >= 0 ? std::string("its marks of placed pieces' polygons on the copies built now") : std::string()) +
                        (held >= 0 && sm_new ? " and " : "") +
                        (sm_new ? std::string("the smoothing of its faceted round objects by the room built now") : std::string()) + " - " + what;
        }
    }
}

// 05.12.2026 (S104): Pieces' Pick its polygons - Edit Mesh of the room with the polygons of the piece's copy picked (disp_panel,
// once the view has them)
void App::piece_pick_polys(Loaded& L, const std::string& from) {
    if (!L.c.file) return;
    if (!(sel_.f == L.c.file && sel_.k == K_DISPLAY)) {
        if (sel_.f == L.c.file) keep_view_next_ = true;   // the same room: the studio's view stays where it looks
        select(Sel{L.c.file, K_DISPLAY, -1, -1});
    }
    disp_pick_req_ = piece_copy_gp(from);
    disp_pick_at_ = frame_no;
}

bool App::disp_save_room(Loaded& L, std::string& err, const fs::path& to, std::string* what, json* again_out) {
    const fs::path dir = bake_dir();   // 10.12.2026 (S116): a public studio has none - no export of the game, the bake into the mod
    if (dir.empty() && !bakes_in_mod()) { err = "no RoomBake folder"; return false; }
    const std::string st = room_st(L.c.file->stem);
    if (st.empty()) { err = "not a room"; return false; }
    // this room's groups, its export and the game's rules as they are now (not the ones of the room the view shows)
    const std::vector<BakeGroup> g = bake_groups(L.c);
    RoomExport ex;
    const bool have = !dir.empty() && read_export(dir / "export" / ("ST" + st + ".json"), ex);
    std::map<std::string, std::string> rules;
    if (disp_cat_.is_array())
        for (const json& e : disp_cat_) {
            const std::string env = sval(e, "env"), s = sval(e, "status"), v = sval(e, "verdict");
            if (!env.empty()) rules[env] = v == "param" || s == "param" ? std::string() : s == "on" ? "1" : "0";
        }
    if (have) for (auto& kv : ex.rules) rules[kv.first] = kv.second;
    const std::vector<CameraRec> cams = cams_now(L.c);
    // 09.11.2026 (S28): the rules' decisions the calculation made on the room's saves when its export has none of them
    // 30.11.2026 (S93): with none of the calculation's own for the room (no save of it, none of them drew it, Ask the game off, no
    // copy of the game, its answers not all come yet; a room the view does not show), the ones its bake holds - Save keeps them
    // all: the ones it does not bake (a rule set off here, a polygon of the player's) are held in its "calc_decisions" (bake_held)
    const bool ex_calc = have && calc_dec_has(ex.dec);
    const bool cdec = st == disp_.st && calc_dec_live() && !ex_calc;
    std::vector<ExpDecision> kept;
    json kept_cd;
    if (!cdec && !ex_calc) {
        if (disp_.f == L.c.file) {
            kept = disp_kept_dec_;
            kept_cd = disp_kept_cd_;
        } else {
            json bf;
            std::string be;
            if (room_bake_doc(st, bf, &be)) bake_kept_dec(bf, g, kept, kept_cd);   // (S118) as the game lays it
        }
    }
    std::vector<ExpDecision> dec;
    if (cdec || !kept.empty()) {
        if (have) dec = ex.dec;
        const std::vector<ExpDecision>& c = cdec ? calc_dec_ : kept;
        dec.insert(dec.end(), c.begin(), c.end());
    }
    // 10.12.2026 (S118b): the room's whole bake of a doc - Save's of the player's (the view's) and, in a public studio, its own of the
    // base with no change of the modder's (em_own); what both share (the room as composed, the script's places, the copies of
    // pieces, the smoothing) made once
    std::vector<MTri> all;
    std::vector<PolyKey> keys;
    bool body = false;
    int places = -1, copies = -1, smo = -1;
    ScriptPlaces pl;
    std::map<uint32_t, CopyOut> co;
    bool built = false;
    std::string ce;
    std::vector<SmoothRec> sm;
    auto bake_of = [&](const json& D, std::string* held_note) -> json {
        // Original's cut of the shots the player set, with the place of the camera record the game finds the shot by
        std::map<int, json> by;
        auto entry = [&](int rec) -> json& {
            json& x = by[rec];
            if (x.is_null()) {
                x = json::object();
                x["shot"] = rec;
                for (int k = 0; k < (int)cams.size(); k++)
                    if (rec_of(ex, L.c, k) == rec) { x["off"] = hex_up(L.c.room.cam_off + 4 + (uint32_t)k * 68u, 4); break; }
            }
            return x;
        };
        if (D.contains("shot_cut") && D["shot_cut"].is_object())
            for (auto& kv : D["shot_cut"].items()) {
                json& x = entry(atoi(kv.key().c_str()));
                for (const char* w : {"near", "radius", "shape"})   // 07.11.2026: its cut shape too
                    if (kv.value().is_object() && kv.value().contains(w)) x[w] = kv.value()[w];
            }
        for (const json& c : arr_of(D, "cut")) {
            PolyKey k;
            const int rec = ival(c, "shot", -1);
            if (rec < 0 || !poly_from(c, k)) continue;
            entry(rec)[cut_true(c) ? "cut" : "keep"].push_back(poly_json(k));
        }
        // 02.12.2026 (S96): his sides in a shot (In camera N of the Marks) - "one" / "two" of its entry (roombake.h)
        for (const json& c : arr_of(D, "shot_sides")) {
            PolyKey k;
            const int rec = ival(c, "shot", -1), s = shot_side_of(c);
            if (rec < 0 || !s || !poly_from(c, k)) continue;
            entry(rec)[s == 1 ? "one" : "two"].push_back(poly_json(k));
        }
        json oc = json::array();
        for (auto& kv : by) oc.push_back(kv.second);
        json f = bake_file(D, st, g, have ? &ex : nullptr, rules, oc, now_stamp(), cdec || !kept.empty() ? &dec : nullptr);
        if (cdec && !calc_dec_.empty()) {
            json took = json::array();
            for (const std::string& s : calc_dec_took_) took.push_back(s);
            f["calc_decisions"] = {{"by", "DinoCrisisME Studio"}, {"fnv", calc_dec_fnv_}, {"n", (int)calc_dec_.size()}, {"took", took}};
        }
        // 06.11.2026: the moves as mm (bake_moves) - of this room as composed
        // 13.11.2026 (S52): of the whole room - every piece at each of its places, whatever state, step or Dynamic the view shows
        if (!body) {
            body = true;
            all = room_body_tris(L, false, nullptr, true);
            keys.assign(all.size(), PolyKey());
            for (size_t i = 0; i < all.size(); i++)
                if (!poly_of(g, all[i], keys[i])) keys[i] = PolyKey();
        }
        bake_moves(L.c, all, keys, f);
        bake_layers(L.c, all, keys, D, have ? &ex : nullptr, f);   // 12.11.2026 (S39): the pieces' layers - marks "from" layer
        if (cdec || !kept.empty()) bake_held(f, cdec ? calc_dec_ : kept, cdec ? nullptr : &kept_cd);   // 30.11.2026 (S93)
        // 21.11.2026 (S81): the cutscenes named by the script the build makes (bake_places_of; a room that does not build - by the
        // studio's names, as before)
        if (f.contains("scenes") && f["scenes"].is_array() && !f["scenes"].empty()) {
            if (places < 0) {
                std::string pe;
                places = bake_places_of(L, pl, pe) ? 1 : 0;
            }
            if (places == 1) bake_places_out(f, pl);
        }
        // 05.12.2026 (S104): the marks of placed pieces' polygons (the doc's keys of their copies) - on the group the build puts
        // there (piece_copies_of), its sig in "groups"; the ones it does not put into the room's block are held (bake_copies_out)
        if (const std::set<uint32_t> ck = bake_copy_keys(f); !ck.empty()) {
            if (copies < 0) {
                std::map<std::string, PieceCopyPut> put;
                built = piece_copies_of(L, put, ce);
                co = copies_out_of(put);
                copies = 1;
            }
            if (const int held = bake_copies_out(f, co))
                if (held_note) *held_note = copies_held_note(held, ck, co, built ? std::string() : ce);
        }
        // 09.12.2026 (S113, the player: "все это не должно быть локальным. Это общие изменения, которые ты применяешь ко всей игре. И
        // по необходимости передаешь это в студии, чтобы оно запеклось там на все эти комнаты, где надо"): the faceted round objects
        // smoothed by the one rule (smooth.h) of the room the game reads (the disc's when no mod has it) - its key "smooth"
        if (smo < 0) smo = smooth_room_read(disc_, *L.c.file, mods_root(), sm, nullptr, nullptr, nullptr) ? 1 : 0;
        if (smo == 1) smooth_put(f, sm);
        bake_doubles(L, f);   // 21.12.2026 (S180): Hide doubles - each a hide "from" double, "by" the one over it
        return f;
    };
    std::string held_note;
    json f = bake_of(L.ed.disp, &held_note);
    // (S118b) a public studio: its own bake of the base (his bake in the game) with no change of the modder's - Save writes only
    // what differs from it (em_own); a room the game has no bake of: all of it (no base to bake)
    json again;
    if (bakes_in_mod() && (to.empty() || again_out)) {
        json b;
        if (room_base_doc(st, b) && b.is_object()) again = bake_of(bake_doc_of_file(b), nullptr);
    }
    if (again_out) *again_out = again;
    // 10.12.2026 (S118): his studio - RoomBake\display\STxxx.json (the mod's own data); a public one - what differs from the base
    // (his bake in the game) into the package's rooms\STxxx\edit_mesh.json (room_bake_put). to: a check's copy of the whole bake
    // (the room's own stays as it was)
    if (!to.empty()) return bake_write(to, f, err);
    json now;
    std::string w;
    if (!room_bake_put(st, std::move(f), err, &now, &w, again.is_object() ? &again : nullptr)) return false;
    if (what) *what = w;
    if (held_note.empty()) disp_held_.erase(st);   // (S104)
    else disp_held_[st] = held_note;
    L.ed.disp_saved = L.ed.disp;
    if (disp_.f == L.c.file) {
        std::error_code ec;
        disp_.file = std::move(now);
        disp_.file_p = room_bake_key(st);
        disp_.file_mod = bakes_in_mod() && fs::is_regular_file(room_edit_mesh(st), ec);
        disp_kept_sync();   // 30.11.2026 (S93): the decisions of the calculation's rules it holds now
    }
    return true;
}

// 21.12.2026 (S180): a polygon's texture and UV of the room -> doubles_solid (the view's, made again on each change of the room)
int App::dbl_solid(Loaded& L, const std::vector<const MTri*>& t) {
    std::string k = strfmt("%p", (const void*)L.c.file);
    for (const MTri* m : t)
        k += strfmt("|%04X %04X %02X %d %02X%02X %02X%02X %02X%02X", m->tpage, m->clut, m->code & 6, (int)m->opq, m->v[0].u, m->v[0].v,
                    m->v[1].u, m->v[1].v, m->v[2].u, m->v[2].v);
    if (const auto it = dbl_solid_.find(k); it != dbl_solid_.end()) return it->second;
    if (dbl_solid_.size() > 200000) dbl_solid_.clear();
    const int r = doubles_solid(t, room_vram(L));
    dbl_solid_[k] = r;
    return r;
}

// 21.12.2026 (S180): the bake f's marks of the doubles (Hide doubles; its "doubles_hide": false, DCME_DOUBLES=0 - none) - each a hide
// "from" double, "by" the one over it; its old ones made again. Of the room's mesh as the disc has it (each group's own polygons, his
// textures on them: polygon_uv.json), drawn as the bake has it: no hide of it on them (his, a rule's, a layer's) or on their group,
// their group not Never. Save's and --doubles-bake's the same. Returns the doubles out; note - the counts (doubles_note_text)
int App::bake_doubles(Loaded& L, json& f, std::string* note) {
    if (note) *note = "off";
    if (!f.is_object()) return 0;
    if (f.contains("marks") && f["marks"].is_array()) {
        json keep = json::array();
        for (const json& mk : f["marks"])
            if (sval(mk, "from") != "double") keep.push_back(mk);
        if (keep.size() != f["marks"].size()) f["marks"] = std::move(keep);
    }
    if (!doubles_on(f)) return 0;
    const MeshPart* mp = nullptr;
    for (const MeshPart& m : L.c.meshes)
        if (m.kind == "room" && m.block >= 0) {
            mp = &m;
            break;
        }
    if (!mp) {
        if (note) *note = "no room mesh";
        return 0;
    }
    std::vector<MTri> tris = mp->tris;
    polys_apply(L.ed.polys, tris, tris.size());
    const std::vector<BakeGroup> g = bake_groups(L.c);
    std::vector<PolyKey> keys(tris.size());
    for (size_t i = 0; i < tris.size(); i++)
        if (!poly_of(g, tris[i], keys[i])) keys[i] = PolyKey();
    std::set<PolyKey> hid;
    std::set<uint32_t> never;
    for (const json& mk : arr_of(f, "marks")) {
        PolyKey k;
        if (sval(mk, "mark") == "hide" && poly_from(mk, k)) hid.insert(k);
    }
    for (const json& p : arr_of(f, "pieces")) {
        uint32_t gp = 0;
        if (hex_parse(sval(p, "gp"), gp) && sval(p, "show") == "never") never.insert(gp);
    }
    const Vram& vr = room_vram(L);
    DoublesNote dn;
    std::map<PolyKey, PolyKey> out;
    doubles_of(tris, keys, [&](const PolyKey& k) { return !never.count(k.gp) && !hid.count(k) && !hid.count(PolyKey{k.gp, 0, -1}); },
               [&](const std::vector<const MTri*>& t) { return doubles_solid(t, vr); }, out, &dn);
    if (!out.empty()) {
        if (!f.contains("marks") || !f["marks"].is_array()) f["marks"] = json::array();
        for (const auto& [k, by] : out) {
            json mk = poly_json(k);
            mk["mark"] = "hide";
            mk["modes"] = "both";
            mk["from"] = "double";
            mk["by"] = poly_json(by);
            f["marks"].push_back(mk);
        }
    }
    if (note) *note = doubles_note_text(dn);
    return (int)out.size();
}

// 21.12.2026 (S180): --doubles-bake <dir> (--select <a room> --item display, --bake-over <a copy of RoomBake>; never the real one):
// Hide doubles into every bake of that RoomBake's display\ (bake_doubles: its old ones made again, the rest as it was - made_by,
// made); a line a room into <dir>\doubles_bake.txt. --doubles-dry: none written
void App::doubles_bake_all(Loaded& L) {
    const fs::path dir = u8path(dbl_bake_);
    static double t0 = 0;
    const double now = ImGui::GetTime();
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (bake_over_.empty()) {
        write_text(dir / "doubles_bake.txt", "FAIL --doubles-bake only with --bake-over (a copy of RoomBake)\n");
        dbl_bake_n_ = -1000;
        return;
    }
    if (t0 == 0) t0 = now;
    if (!(disp_.f == L.c.file && L.ed.disp_on && !job_ && now - t0 > 2.0)) {
        if (now - t0 > 120) {
            write_text(dir / "doubles_bake.txt", "FAIL no Edit Mesh within 120 s\n");
            dbl_bake_n_ = -1000;
        }
        return;
    }
    std::string log = "doubles bake (S180): RoomBake " + path_u8(bake_dir()) + "; mods " + path_u8(mods_root()) +
                      (dbl_dry_ ? "; dry - nothing written" : "") + "\n";
    std::vector<std::string> rooms;
    const fs::path bd = bake_dir() / "display";
    for (fs::directory_iterator it(bd, ec), e; !ec && it != e; it.increment(ec)) {
        const std::string nm = path_u8(it->path().filename());
        if (nm.size() == 10 && nm.compare(0, 2, "ST") == 0 && nm.compare(5, 5, ".json") == 0) rooms.push_back(nm.substr(2, 3));
    }
    std::sort(rooms.begin(), rooms.end());
    int nr = 0, with = 0, wrote = 0, failed = 0, tot = 0;
    for (const std::string& st : rooms) {
        const DiscFile* df = disc_.find("ST" + st + ".DAT");
        Loaded* R = df ? load(df) : nullptr;
        if (!R || !R->c.is_room) {
            log += "ST" + st + ": no such room on the disc\n";
            failed++;
            continue;
        }
        ensure_edit(*R);
        json f;
        std::string err;
        if (!room_bake_doc(st, f, &err) || !f.is_object()) {
            log += "ST" + st + ": its bake does not read (" + err + ")\n";
            failed++;
            continue;
        }
        nr++;
        const json was = f;
        std::string note;
        const int out = bake_doubles(*R, f, &note);
        tot += out;
        with += out > 0 ? 1 : 0;
        std::string w = "the bake as it was";
        if (f != was) {
            if (dbl_dry_) w = "the bake would change";
            else {
                json put;
                std::string what;
                if (room_bake_put(st, f, err, &put, &what)) {
                    w = "written";
                    wrote++;
                } else {
                    w = "NOT WRITTEN: " + err;
                    failed++;
                }
            }
        }
        log += strfmt("ST%s: %s - %s\n", st.c_str(), note.c_str(), w.c_str());
        write_text(dir / "doubles_bake.txt", log);
    }
    log += strfmt("\n%d bakes read: %d rooms with doubles out (%d in all), %d written, %d failed\n", nr, with, tot, wrote, failed);
    write_text(dir / "doubles_bake.txt", log);
    dbl_bake_n_ = -1000;
}

bool write_png(const fs::path& p, int w, int h, const uint32_t* rgba);   // export.cpp

// 10.11.2026 (S37h): --bake-view-probe <dir> (checks; --select STxxx --item zones, or another page of the room): the room of that
// page against Display's Modern of the same doc (its own view's things off) - each polygon of the room the same on both (gone on
// both, drawn at the same corners: the moves), not in the game's set - drawn on the page; the marks' Two-sided the same; the view
// at a polygon the player hid (as Display, then the whole room, as before); a Hide and a Pull 300 put in the doc unsaved - the page
// at once (a polygon drawn with no mark or rule on it, not moved), the whole page against Display with them, then the doc as it
// was. bake_view_probe.txt and the view's shots in <dir>; nothing written elsewhere
void App::bv_probe() {
    const fs::path dir = u8path(bv_probe_);
    const int n = ++bv_probe_n_;
    auto line = [&](const std::string& s) { bv_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "bake_view_probe.txt").c_str(), "w")) {
            fputs(bv_log_.c_str(), t);
            fclose(t);
        }
        bv_probe_n_ = -1000;
    };
    using Tri9 = std::array<int, 9>;
    using ByKey = std::map<PolyKey, std::vector<Tri9>>;
    auto tri9 = [](const MTri& t) {
        return Tri9{t.v[0].x, t.v[0].y, t.v[0].z, t.v[1].x, t.v[1].y, t.v[1].z, t.v[2].x, t.v[2].y, t.v[2].z};
    };
    static std::vector<uint32_t> px1;
    static int w1 = 0, h1 = 0;
    static ByKey got_s;
    static std::set<PolyKey> clean_s;   // drawn, no mark, no decision of a rule, not moved
    static int nr_s = 0;
    auto shot = [&](const char* name, std::vector<uint32_t>& px, int& w, int& h) {
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("shot %s %dx%d", name, w, h));
        } else line(strfmt("shot %s FAILED", name));
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n < 40) return;
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (!L || !L->c.is_room || sel_.k == K_DISPLAY) {
        line("no page of a room picked (--select STxxx --item zones)");
        finish();
        return;
    }
    // the room part of a view the page draws (room_view_tris, its click list in step): the triangles of each polygon, its Two-sided
    auto keyed = [&](const std::vector<MTri>& v, ByKey& by, std::map<PolyKey, int>* two, int& nroom) {
        nroom = 0;
        const bool whose = pick_f_ == L->c.file && pick_tris_.size() >= v.size();
        for (size_t i = 0; i < v.size(); i++) {
            const int kind = whose ? pick_tris_[i].kind : 0;
            if (kind == 3 || kind == 4) continue;   // an item box, an enemy
            nroom++;
            PolyKey k;
            if (!poly_of(disp_.groups, v[i], k) && !copy_key_of(v[i], k)) continue;   // (S104, review) a copy's polygon too
            by[k].push_back(tri9(v[i]));
            if (two && whose && pick_tris_[i].two == 1) (*two)[k]++;
        }
    };
    // Display's Modern of the doc as it is, its view's own things off (the eye, Only picked, Show hidden / all, Other pieces, As the
    // game draws, Page through): each polygon's corners drawn, why not drawn, moved, Two-sided, a mark or a rule's decision on it;
    // then the page's own view again
    struct Oracle {
        ByKey want;
        std::set<PolyKey> all, moved, acted;
        std::map<PolyKey, int> res;
        std::map<PolyKey, bool> two;
    };
    auto oracle = [&](Oracle& o) {
        const int m0 = disp_mode_, s0 = disp_shot_;
        const bool cd0 = calc_draw_, g0 = disp_ghost_, o0 = disp_other_, a0 = disp_show_all_, on0 = disp_only_, sc0 = scr_on_;
        const std::set<uint32_t> off0 = disp_off_;
        const std::vector<DispOut> out0 = disp_out_;
        disp_mode_ = 1;
        disp_shot_ = -1;
        calc_draw_ = disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = scr_on_ = false;
        disp_off_.clear();
        disp_out_.clear();
        disp_refresh(*L, true);
        for (size_t i = 0; i < disp_all_.size() && i < disp_all_keys_.size() && i < disp_allm_.size(); i++) {
            const PolyKey& k = disp_all_keys_[i];
            if (!k.tq) continue;
            o.all.insert(k);
            auto r = disp_res_.find(k);
            const int y = r != disp_res_.end() ? r->second : (int)R_DRAWN;
            o.res[k] = y;
            if (tri9(disp_allm_[i]) != tri9(disp_all_[i])) o.moved.insert(k);
            if (y == R_HIDE_MINE || y == R_HIDE_RULE || y == R_NEVER || y == R_BODY || y == R_BODY_GAME || y == R_DOUBLE) continue;   // (S91) the body: gone on both; (S180)
            o.want[k].push_back(tri9(disp_allm_[i]));
        }
        for (size_t q = 0; q < disp_vis_.size() && q < disp_keys_.size() && q < disp_mesh_fx_.size(); q++)
            if (disp_keys_[q].tq) o.two[disp_keys_[q]] = o.two[disp_keys_[q]] || disp_mesh_fx_[q].two_sided;
        for (auto& [k, a] : disp_act_)
            if (a != A_NONE) o.acted.insert(k);
        disp_mode_ = m0;
        disp_shot_ = s0;
        calc_draw_ = cd0;
        disp_ghost_ = g0;
        disp_other_ = o0;
        disp_show_all_ = a0;
        disp_only_ = on0;
        scr_on_ = sc0;
        disp_off_ = off0;
        disp_out_ = out0;
        disp_key_.clear();
        room_mesh(*L, true);   // the page's own view again
    };
    auto compare = [&](const char* what, Oracle& o, ByKey& got, std::map<PolyKey, int>& got_two) {
        int same = 0, bad = 0, gone = 0, mv = 0, uns = 0, extra = 0;
        std::string bs;
        for (const PolyKey& k : o.all) {
            std::vector<Tri9> a, b;
            if (auto it = o.want.find(k); it != o.want.end()) a = it->second;
            if (auto it = got.find(k); it != got.end()) b = it->second;
            std::sort(a.begin(), a.end());
            std::sort(b.begin(), b.end());
            if (a == b) {
                same++;
                gone += a.empty() ? 1 : 0;
                mv += !a.empty() && o.moved.count(k) ? 1 : 0;
                uns += !a.empty() && o.res[k] == R_UNSET ? 1 : 0;
            } else if (++bad <= 8) bs += strfmt(" %s (Display %d, the page %d, why %d)", poly_name(k).c_str(), (int)a.size(), (int)b.size(), o.res[k]);
        }
        for (auto& [k, v] : got) extra += o.all.count(k) ? 0 : 1;
        line(strfmt("%s: polygons the same on the page as in Display %d of %d (gone on both %d, moved the same %d, not in the game's set - drawn %d)"
                    "; BAD %d%s; the page's own %d", what, same, (int)o.all.size(), gone, mv, uns, bad, bs.c_str(), extra));
        int ts = 0, tb = 0, on = 0;
        for (auto& [k, t] : o.two) {
            const int gt = got_two.count(k) ? got_two[k] : 0, gn = got.count(k) ? (int)got[k].size() : 0;
            on += t ? 1 : 0;
            if (t ? gt == gn && gn > 0 : gt == 0) ts++;
            else tb++;
        }
        line(strfmt("%s: Two-sided the same %d of %d polygons Display draws (on %d); BAD %d", what, ts, (int)o.two.size(), on, tb));
    };
    if (n == 40) {
        disp_open(*L);
        const json& D = L->ed.disp;
        int nev = 0;
        for (const json& p : arr_of(D, "pieces")) nev += sval(p, "show") == "never" ? 1 : 0;
        line(strfmt("room ST%s on the page %d: its doc - pieces %d (Never %d), marks %d, rules set %d; the bake file %s", disp_.st.c_str(), (int)sel_.k,
                    (int)arr_of(D, "pieces").size(), nev, (int)arr_of(D, "marks").size(), D.contains("rules") && D["rules"].is_object() ? (int)D["rules"].size() : 0,
                    disp_.file.is_object() ? "read" : "none"));
        ByKey got, whole;
        std::map<PolyKey, int> got_two;
        int nr = 0, nw = 0;
        keyed(room_view_tris(*L), got, &got_two, nr);
        view_bake_ = false;
        keyed(room_view_tris(*L), whole, nullptr, nw);
        view_bake_ = true;
        Oracle o;
        oracle(o);
        int hm = 0, hr = 0, hn = 0, un = 0, two_on = 0, bd = 0, bg = 0;
        for (auto& [k, y] : o.res) {
            hm += y == R_HIDE_MINE;
            hr += y == R_HIDE_RULE;
            hn += y == R_NEVER;
            un += y == R_UNSET;
            bd += y == R_BODY;        // (S91)
            bg += y == R_BODY_GAME;
        }
        for (auto& [k, t] : o.two) two_on += t ? 1 : 0;
        line(strfmt("Display's Modern: polygons %d - hidden by the player's marks %d, by the rules %d, Never %d; not in the game's set %d; moved %d; "
                    "Two-sided %d", (int)o.all.size(), hm, hr, hn, un, (int)o.moved.size(), two_on));
        {   // 29.11.2026 (S91): the room's body the game does not draw at the room's zero, by group
            std::string gs;
            for (const auto& [gp, w] : disp_.body) gs += strfmt(" %s:%s", hex_up(gp, 6).c_str(), w == R_BODY_GAME ? "game" : "body");
            line(strfmt("the room's body the game does not draw: polygons %d (%d no piece places, %d models the game places itself); groups%s",
                        bd + bg, bd, bg, gs.empty() ? " none" : gs.c_str()));
        }
        line(strfmt("the page's room: %d triangles, the whole room (as before) %d: %d fewer", nr, nw, nw - nr));
        compare("as saved", o, got, got_two);
        got_s = got;
        nr_s = nr;
        clean_s.clear();
        for (const PolyKey& k : o.all)
            if (o.res[k] == R_DRAWN && !o.moved.count(k) && !o.acted.count(k) && got.count(k)) clean_s.insert(k);
        // the view at the first polygon the player hid (else one moved): its middle, 3 m around
        PolyKey f;
        for (auto& [k, y] : o.res)
            if (y == R_HIDE_MINE && whole.count(k)) { f = k; break; }
        if (!f.tq)
            for (const PolyKey& k : o.moved) { f = k; break; }
        if (f.tq) {
            const std::vector<Tri9>& t = whole.count(f) ? whole[f] : got[f];
            float c[3] = {0, 0, 0};
            for (const Tri9& q : t)
                for (int e = 0; e < 9; e++) c[e % 3] += (float)q[e] / (3.0f * std::max<size_t>(1, t.size()));
            v3d_.focus(c[0], c[1], c[2], 3000);
            line(strfmt("the view at %s (%s), its middle %.0f %.0f %.0f", poly_name(f).c_str(), o.res[f] == R_HIDE_MINE ? "hidden by a mark" : "moved", c[0], c[1], c[2]));
        }
    }
    if (n == 44) {
        shot("1_page_as_display.png", px1, w1, h1);
        view_bake_ = false;
        room_mesh(*L, true);
    }
    if (n == 48) {
        std::vector<uint32_t> px2;
        int w2 = 0, h2 = 0;
        shot("2_page_whole_room.png", px2, w2, h2);
        int diff = 0;
        if (w2 == w1 && h2 == h1)
            for (size_t i = 0; i < px1.size() && i < px2.size(); i++) diff += px1[i] != px2[i];
        line(strfmt("the two shots differ in %d pixels of %d", diff, w1 * h1));
        view_bake_ = true;
        room_mesh(*L, true);
    }
    if (n == 50) {   // the player's change in Display, not saved: the page shows it at once
        RoomEdit& E = L->ed;
        const json doc0 = E.disp;
        PolyKey kh, kp;
        for (const PolyKey& k : clean_s) {
            if (!kh.tq) kh = k;
            else if (k.gp != kh.gp) { kp = k; break; }
        }
        if (!kh.tq || !kp.tq) line(strfmt("no two polygons drawn with no mark or rule on them for the live check (%d)", (int)clean_s.size()));
        else {
            if (!E.disp.contains("marks") || !E.disp["marks"].is_array()) E.disp["marks"] = json::array();
            json m1 = poly_json(kh);
            m1["mark"] = "hide";
            json m2 = poly_json(kp);
            m2["mark"] = "pull";
            m2["value"] = 300;
            E.disp["marks"].push_back(m1);
            E.disp["marks"].push_back(m2);
            ByKey g2;
            std::map<PolyKey, int> t2;
            int nr2 = 0;
            keyed(room_view_tris(*L), g2, &t2, nr2);
            auto mid = [](const std::vector<Tri9>& t, float c[3]) {
                c[0] = c[1] = c[2] = 0;
                for (const Tri9& q : t)
                    for (int e = 0; e < 9; e++) c[e % 3] += (float)q[e] / (3.0f * std::max<size_t>(1, t.size()));
            };
            float c0[3], c1[3];
            mid(got_s[kp], c0);
            mid(g2.count(kp) ? g2[kp] : std::vector<Tri9>(), c1);
            const float d = sqrtf((c1[0] - c0[0]) * (c1[0] - c0[0]) + (c1[1] - c0[1]) * (c1[1] - c0[1]) + (c1[2] - c0[2]) * (c1[2] - c0[2]));
            line(strfmt("Hide on %s (unsaved): the page has %d of its %d triangles (%s)", poly_name(kh).c_str(), g2.count(kh) ? (int)g2[kh].size() : 0,
                        (int)got_s[kh].size(), g2.count(kh) ? "BAD" : "ok"));
            // each of its triangles on the page: moved whole (its 3 corners by one step) by 300 mm - along its own front, so a polygon
            // placed twice turned (one piece of the model at two places) moves two ways and its middle less
            auto ia = [](int x) { return x < 0 ? -x : x; };
            int t300 = 0, tall = 0;
            float dlo = 1e9f, dhi = 0;
            std::set<std::array<int, 3>> ways;
            const std::vector<Tri9>& A0 = got_s[kp];
            const std::vector<Tri9> B0 = g2.count(kp) ? g2[kp] : std::vector<Tri9>();
            for (const Tri9& b : B0) {
                tall++;
                float best = -1;
                std::array<int, 3> bw = {0, 0, 0};
                for (const Tri9& a : A0) {
                    const int dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
                    bool one = true;
                    for (int v = 1; v < 3 && one; v++)
                        one = ia(b[v * 3] - a[v * 3] - dx) <= 1 && ia(b[v * 3 + 1] - a[v * 3 + 1] - dy) <= 1 && ia(b[v * 3 + 2] - a[v * 3 + 2] - dz) <= 1;
                    if (!one) continue;
                    const float l = sqrtf((float)dx * dx + (float)dy * dy + (float)dz * dz);
                    if (best < 0 || fabsf(l - 300) < fabsf(best - 300)) { best = l; bw = {dx, dy, dz}; }
                }
                if (best < 0) continue;
                dlo = std::min(dlo, best);
                dhi = std::max(dhi, best);
                t300 += fabsf(best - 300) <= 2 ? 1 : 0;
                ways.insert(bw);
            }
            line(strfmt("Pull 300 on %s (unsaved): %d of its %d triangles moved whole by 300 mm along their fronts (%.1f-%.1f mm, %d ways) (%s); "
                        "its middle %.1f mm", poly_name(kp).c_str(), t300, tall, tall ? dlo : 0.0f, dhi, (int)ways.size(),
                        t300 == tall && tall > 0 ? "ok" : "BAD", d));
            Oracle o2;
            oracle(o2);
            compare("with them", o2, g2, t2);
            E.disp = doc0;
            ByKey g3;
            int nr3 = 0;
            keyed(room_view_tris(*L), g3, nullptr, nr3);
            line(strfmt("the doc as it was: the page's room %d triangles (%s)", nr3, nr3 == nr_s ? "as at first, ok" : "BAD"));
            room_mesh(*L, true);
        }
    }
    if (n == 52) finish();
}

// --fx-probe <dir> (checks; --select STxx --item display): the marks' moves for real, in Modern's free view - Pull 150, Push 300,
// Move up 200 of the polygon in the middle (its drawn corners against the front of its face, the eye nearer), Two-sided from
// behind (the pick through the middle), a box (as the picture shows, through), a Twin winner's twin 2 mm behind it, the bake's
// "move"; the shots and fx_probe.txt in <dir>; the room's doc as it was after
void App::fx_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(fx_probe_);
    auto line = [&](const std::string& s) { fx_log_ += s + "\n"; };
    auto shot = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("shot %s %dx%d", name, w, h));
        } else line(strfmt("shot %s FAILED", name));
    };
    static std::vector<std::array<int, 3>> c0;
    static float eye0[3], tgt0[3], mid0[3], fr0[3];
    auto corners = [&](const PolyKey& k) {
        std::vector<std::array<int, 3>> o;
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i] == k && (i >= disp_mesh_cat_.size() || disp_mesh_cat_[i] == 0))
                for (const MVert& v : disp_mesh_[i].v) o.push_back({v.x, v.y, v.z});
        return o;
    };
    auto mid_of = [](const std::vector<std::array<int, 3>>& c, float m[3]) {
        m[0] = m[1] = m[2] = 0;
        for (auto& p : c) for (int e = 0; e < 3; e++) m[e] += (float)p[e] / std::max<size_t>(1, c.size());
    };
    auto delta = [&](const char* what, const float* want) {   // each drawn corner of the polygon against the start
        const auto c = corners(fx_p_);
        float worst = 0;
        for (size_t i = 0; i < c.size() && i < c0.size(); i++)
            for (int e = 0; e < 3; e++) worst = std::max(worst, fabsf((float)(c[i][e] - c0[i][e]) - want[e]));
        float m[3], e0[3];
        mid_of(c, m);
        v3d_.eye_mm(e0);
        auto dist = [&](const float* p) { return sqrtf((p[0] - e0[0]) * (p[0] - e0[0]) + (p[1] - e0[1]) * (p[1] - e0[1]) + (p[2] - e0[2]) * (p[2] - e0[2])); };
        line(strfmt("%s: corners %d, want (%.1f %.1f %.1f), the worst corner off by %.2f mm (%s); the middle %.1f mm %s the eye",
                    what, (int)c.size(), want[0], want[1], want[2], worst, worst <= 1.01f ? "ok" : "BAD", fabsf(dist(m) - dist(mid0)),
                    dist(m) < dist(mid0) ? "nearer" : "farther from"));
    };
    const int raw = ++fx_probe_n_;
    static int base = 0, same = 0;
    static size_t last_vis = (size_t)-1;
    int n = raw - base;
    if (n == 10) {   // first the room as it settles (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: drawn %zu, the calculation %s", raw, disp_vis_.size(), calc_ans_ ? "answered" : "none"));
    }
    static unsigned gen0 = 0;   // the click lists made: one per change of the marks, not per frame
    if (n == 3) gen0 = pick_gen_;
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        fx_doc0_ = D;
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = false;
        disp_box_through_ = true;   // (S53) as the box always is
        disp_sel_.clear();
        if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
        D["marks"] = json::array();
    }
    json& M = D["marks"];
    if (n == 10) {   // the polygon in the middle of the view
        MeshHit h;
        const bool ok = mesh_pick(L, v3d_.view_w() / 2.0f, v3d_.view_h() / 2.0f, h, false, &v3d_) && h.tri >= 0 && h.tri < (int)disp_keys_.size();
        fx_p_ = ok ? disp_keys_[h.tri] : PolyKey();
        c0 = corners(fx_p_);
        mid_of(c0, mid0);
        v3d_.eye_mm(eye0);
        v3d_.target_mm(tgt0);
        auto f = disp_front_.find(fx_p_);
        fr0[0] = fr0[1] = fr0[2] = 0;
        int t0 = -1;
        for (size_t i = 0; i < disp_all_keys_.size() && t0 < 0; i++)
            if (disp_all_keys_[i] == fx_p_) t0 = (int)i;
        if (f != disp_front_.end()) turn_mul(turn_at(disp_turn_, t0), f->second.data(), fr0);   // its front in the world
        const float* R = turn_at(disp_turn_, t0);
        line(strfmt("room ST%s: all %d drawn %d mesh %d; view %dx%d, cull %d", disp_.st.c_str(), (int)disp_all_.size(), (int)disp_vis_.size(),
                    (int)disp_mesh_.size(), v3d_.view_w(), v3d_.view_h(), (int)v3d_.cull));
        line(strfmt("picked %s (%s): corners %d, front in its model %s, in the world (%.3f %.3f %.3f), turn [%.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f]",
                    poly_name(fx_p_).c_str(), ok ? "ok" : "NONE", (int)c0.size(), f != disp_front_.end() ? "found" : "NONE", fr0[0], fr0[1], fr0[2],
                    R[0], R[1], R[2], R[3], R[4], R[5], R[6], R[7], R[8]));
        float e0[3];
        v3d_.eye_mm(e0);
        line(strfmt("  the click list %zu, the mesh %zu, the view's triangles %d, gen %u / %u", pick_tris_.size(), disp_mesh_.size(), v3d_.tris(),
                    pick_gen_, disp_pick_gen_));
        line(strfmt("  the click: dist %.0f front %d back %d clear %d semi %d; the eye to its middle %.0f", h.dist, h.front, h.back, h.clear,
                    h.semi_before, sqrtf((e0[0] - mid0[0]) * (e0[0] - mid0[0]) + (e0[1] - mid0[1]) * (e0[1] - mid0[1]) + (e0[2] - mid0[2]) * (e0[2] - mid0[2]))));
        const float to_eye[3] = {e0[0] - mid0[0], e0[1] - mid0[1], e0[2] - mid0[2]};
        line(strfmt("its front looks %s the eye (dot %.3f)", fr0[0] * to_eye[0] + fr0[1] * to_eye[1] + fr0[2] * to_eye[2] > 0 ? "at" : "AWAY FROM",
                    fr0[0] * to_eye[0] + fr0[1] * to_eye[1] + fr0[2] * to_eye[2]));
        shot("0_base.png");
        disp_sel_ = {fx_p_};
        disp_nudge(E, M, 150, nullptr, "pull");
    }
    if (n == 16) {
        const float w[3] = {150 * fr0[0], 150 * fr0[1], 150 * fr0[2]};
        delta("Pull 150", w);
        line("its mark: " + (M.empty() ? std::string("NONE") : M[0].dump()));
        shot("1_pull150.png");
        disp_nudge(E, M, -300, nullptr, "push");
    }
    if (n == 22) {
        const float w[3] = {-150 * fr0[0], -150 * fr0[1], -150 * fr0[2]};
        delta("then Push 300", w);
        line("its mark: " + (M.empty() ? std::string("NONE") : M[0].dump()));
        shot("2_push300.png");
        M = json::array();
        const float up[3] = {0, -200, 0};
        disp_nudge(E, M, 0, up, "move");
    }
    if (n == 28) {
        const float w[3] = {0, -200, 0};
        delta("Move Y -200 (up)", w);
        line("its mark: " + (M.empty() ? std::string("NONE") : M[0].dump()));
        shot("3_move_up200.png");
        M = json::array();
        const float eye[3] = {mid0[0] - 900 * fr0[0], mid0[1] - 900 * fr0[1], mid0[2] - 900 * fr0[2]};   // behind its face
        v3d_.look_from(eye, mid0);
    }
    auto pick_mid = [&]() {
        float sx = 0, sy = 0;
        MeshHit h;
        if (!v3d_.project(mid0[0], mid0[1], mid0[2], sx, sy)) return std::string("behind the eye");
        if (!mesh_pick(L, sx, sy, h, false, &v3d_) || h.tri < 0 || h.tri >= (int)disp_keys_.size()) return std::string("nothing");
        return poly_name(disp_keys_[h.tri]) + (disp_keys_[h.tri] == fx_p_ ? " (it)" : " (another)");
    };
    if (n == 34) {
        line("from behind, plain: the pick at its middle - " + pick_mid());
        shot("4_behind_plain.png");
        json mk = poly_json(fx_p_);
        mk["mark"] = "two_sided";
        M.push_back(mk);
    }
    static json tt0;   // (S77) the room's two-sided textures before
    if (n == 40) {
        line("from behind, Two-sided: the pick at its middle - " + pick_mid());
        shot("5_behind_two_sided.png");
        // 20.11.2026 (S77): the Two-sided button a switch - Two-sided, again One-sided, again Two-sided; then One-sided over the
        // room's two-sided texture of it (S58): from behind the pick goes through it, no back of it in the view
        M = json::array();
        disp_sel_ = {fx_p_};
        std::string seq;
        for (int c = 0; c < 3; c++) {
            disp_side_toggle(E, M);
            seq += " " + (M.size() == 1 ? sval(M[0], "mark") : strfmt("%d marks", (int)M.size()));
        }
        disp_side_toggle(E, M);
        const std::string last = M.size() == 1 ? sval(M[0], "mark") : std::string("?");
        line(strfmt("S77: the Two-sided button, three clicks:%s; a fourth: %s (%s)", seq.c_str(), last.c_str(),
                    seq == " two_sided one_sided two_sided" && last == "one_sided" ? "ok" : "BAD"));
        tt0 = D.contains("two_sided_tex") ? D["two_sided_tex"] : json();
        int tp = -1, cl = -1;
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i] == fx_p_ && (disp_mesh_[i].code & 4)) {
                tp = disp_mesh_[i].tpage;
                cl = disp_mesh_[i].clut;
                break;
            }
        if (tp >= 0) two_sided_tex_set(D, (uint16_t)tp, (uint16_t)cl, true);
        line(strfmt("  its texture %04X %04X two-sided in the room too: %s", tp & 0xFFFF, cl & 0xFFFF, tp >= 0 ? "yes" : "no texture"));
        disp_sel_.clear();
    }
    if (n == 43) {
        int tri = 0, one = 0, bk = 0;
        for (size_t i = 0; i < disp_mesh_fx_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i] == fx_p_ && !disp_mesh_fx_[i].ghost) {
                tri++;
                one += disp_mesh_fx_[i].one ? 1 : 0;
                bk += disp_mesh_fx_[i].two_sided || disp_mesh_fx_[i].tex_two ? 1 : 0;
            }
        const std::string p = pick_mid();
        line(strfmt("from behind, One-sided: the pick at its middle - %s; its triangles %d, one-sided %d, with a back %d (%s)", p.c_str(), tri, one, bk,
                    tri > 0 && one == tri && bk == 0 && p.find("(it)") == std::string::npos ? "ok" : "BAD"));
        shot("5b_behind_one_sided.png");
        M = json::array();
        if (tt0.is_null()) D.erase("two_sided_tex");
        else D["two_sided_tex"] = tt0;
        v3d_.look_from(eye0, tgt0);
    }
    // 20.11.2026 (S78, the player: "the same switch in the textures' editor: two-sided or not, or one-sided"): a texture the game's
    // own rule draws two-sided (see-through, transparent texels...) One-sided in the room - no back on its polygons but one with its
    // own Two-sided mark; a texture in one of the two lists at most (the probe's frame n sets, the panel's end of it remakes the
    // view, n + 1 looks; after the whole piece's checks: the room's own view takes its clicks two frames after a change, 46's box
    // must not see it)
    static int ot_tp = -1, ot_cl = -1;
    static PolyKey ot_k;
    static json ot0, ot_t0;
    if (n == 161) {
        ot_tp = ot_cl = -1;
        std::map<std::pair<int, int>, int> cnt;   // the texture with the most such triangles
        for (size_t i = 0; i < disp_mesh_fx_.size() && i < disp_keys_.size() && i < disp_mesh_.size(); i++)
            if (!disp_mesh_fx_[i].ghost && disp_mesh_fx_[i].tex_two && (disp_mesh_[i].code & 4) && disp_keys_[i].tq)
                cnt[{(int)disp_mesh_[i].tpage, (int)disp_mesh_[i].clut}]++;
        int best = 0;
        for (const auto& [tc, c] : cnt)
            if (c > best) {
                best = c;
                ot_tp = tc.first;
                ot_cl = tc.second;
            }
        for (size_t i = 0; ot_tp >= 0 && i < disp_mesh_.size() && i < disp_keys_.size(); i++)
            if ((disp_mesh_[i].code & 4) && disp_mesh_[i].tpage == ot_tp && disp_mesh_[i].clut == ot_cl && disp_keys_[i].tq) {
                ot_k = disp_keys_[i];
                break;
            }
        ot0 = D.contains("one_sided_tex") ? D["one_sided_tex"] : json();
        ot_t0 = D.contains("two_sided_tex") ? D["two_sided_tex"] : json();
        if (ot_tp >= 0) {
            one_sided_tex_set(D, (uint16_t)ot_tp, (uint16_t)ot_cl, true);
            json mk = poly_json(ot_k);
            mk["mark"] = "two_sided";
            M.push_back(mk);
        } else line("S78: no polygon drawn two-sided by the game's own rule here (BAD)");
    }
    if (n == 162 && ot_tp >= 0) {
        int tri = 0, one = 0, back = 0, own = 0, own_back = 0;
        for (size_t i = 0; i < disp_mesh_fx_.size() && i < disp_keys_.size() && i < disp_mesh_.size(); i++) {
            const MTri& t = disp_mesh_[i];
            if (disp_mesh_fx_[i].ghost || !(t.code & 4) || t.tpage != ot_tp || t.clut != ot_cl) continue;
            if (disp_keys_[i] == ot_k) {
                own++;
                own_back += disp_mesh_fx_[i].two_sided && !disp_mesh_fx_[i].one ? 1 : 0;
                continue;
            }
            tri++;
            one += disp_mesh_fx_[i].one ? 1 : 0;
            back += disp_mesh_fx_[i].tex_two || disp_mesh_fx_[i].two_sided ? 1 : 0;
        }
        line(strfmt("S78: texture %04X %04X One-sided in the room: its other triangles %d, one-sided %d, with a back %d; %s with its own Two-sided: "
                    "triangles %d, with a back %d (%s)", ot_tp, ot_cl, tri, one, back, poly_name(ot_k).c_str(), own, own_back,
                    tri > 0 && one == tri && back == 0 && own > 0 && own_back == own ? "ok" : "BAD"));
        const uint16_t tp = (uint16_t)ot_tp, cl = (uint16_t)ot_cl;
        two_sided_tex_set(D, tp, cl, true);
        const bool sw2 = two_sided_tex(D).count({tp, cl}) > 0 && !one_sided_tex(D).count({tp, cl});
        one_sided_tex_set(D, tp, cl, true);
        const bool sw1 = one_sided_tex(D).count({tp, cl}) > 0 && !two_sided_tex(D).count({tp, cl});
        one_sided_tex_set(D, tp, cl, false);
        const bool off = !one_sided_tex(D).count({tp, cl}) && !two_sided_tex(D).count({tp, cl});
        line(strfmt("  Two-sided, then One-sided, then off: in one list %s, %s; in none %s (%s)", sw2 ? "yes" : "NO", sw1 ? "yes" : "NO",
                    off ? "yes" : "NO", sw2 && sw1 && off ? "ok" : "BAD"));
        M = json::array();
        if (ot0.is_null()) D.erase("one_sided_tex");
        else D["one_sided_tex"] = ot0;
        if (ot_t0.is_null()) D.erase("two_sided_tex");
        else D["two_sided_tex"] = ot_t0;
    }
    if (n == 46) {
        const float cx = v3d_.view_w() / 2.0f, cy = v3d_.view_h() / 2.0f;
        disp_box_through_ = false;
        disp_box_pick(v3d_, cx - 90, cy - 70, cx + 90, cy + 70, false);
        const int seen = disp_box_n_;
        std::set<PolyKey> s1 = disp_sel_;
        disp_box_through_ = true;
        disp_box_pick(v3d_, cx - 90, cy - 70, cx + 90, cy + 70, false);
        bool sub = true;
        for (const PolyKey& k : s1) sub = sub && disp_sel_.count(k) > 0;
        line(strfmt("box 180x140 in the middle: as the picture %d polygons, through %d (%s), it among them %s, through %s", seen, disp_box_n_,
                    sub && disp_box_n_ >= seen ? "ok" : "BAD", s1.count(fx_p_) ? "yes" : "NO", disp_sel_.count(fx_p_) ? "yes" : "NO"));
        line(strfmt("  the click list %zu, the mesh %zu, the view's triangles %d, gen %u / %u", pick_tris_.size(), disp_mesh_.size(), v3d_.tris(),
                    pick_gen_, disp_pick_gen_));
        std::string s;   // the middle pixel: the box's numbers and the click
        for (int i : v3d_.ids_in_box((int)cx - 1, (int)cy - 1, (int)cx + 2, (int)cy + 2))
            s += " " + (i < (int)disp_keys_.size() ? poly_name(disp_keys_[i]) : std::string("?")) + strfmt("[#%d tpage %04X code %d]", i,
                 i < (int)disp_mesh_.size() ? disp_mesh_[i].tpage : 0, i < (int)disp_mesh_.size() ? disp_mesh_[i].code : 0);
        MeshHit h;
        const bool hit = mesh_pick(L, cx, cy, h, false, &v3d_) && h.tri >= 0 && h.tri < (int)disp_keys_.size();
        line("  the middle 3x3 as the picture:" + s + strfmt("; the click: %s [#%d tpage %04X code %d] front %d back %d clear %d semi %d dist %.0f",
             hit ? poly_name(disp_keys_[h.tri]).c_str() : "none", h.tri, hit ? disp_mesh_[h.tri].tpage : 0, hit ? disp_mesh_[h.tri].code : 0,
             h.front, h.back, h.clear, h.semi_before, h.dist));
        float e1[3], t1[3], sx = 0, sy = 0;
        v3d_.eye_mm(e1);
        v3d_.target_mm(t1);
        const bool on = v3d_.project(mid0[0], mid0[1], mid0[2], sx, sy);
        MeshHit h2;
        const bool hit2 = on && mesh_pick(L, sx, sy, h2, false, &v3d_) && h2.tri >= 0 && h2.tri < (int)disp_keys_.size();
        line(strfmt("  eye (%.0f %.0f %.0f) was (%.0f %.0f %.0f), target (%.0f %.0f %.0f) was (%.0f %.0f %.0f); its middle at (%.1f %.1f): %s dist %.0f, "
                    "the eye to its middle %.0f", e1[0], e1[1], e1[2], eye0[0], eye0[1], eye0[2], t1[0], t1[1], t1[2], tgt0[0], tgt0[1], tgt0[2], sx, sy,
                    hit2 ? poly_name(disp_keys_[h2.tri]).c_str() : "none", h2.dist,
                    sqrtf((e1[0] - mid0[0]) * (e1[0] - mid0[0]) + (e1[1] - mid0[1]) * (e1[1] - mid0[1]) + (e1[2] - mid0[2]) * (e1[2] - mid0[2]))));
        disp_box_through_ = true;
        disp_sel_ = s1;
    }
    if (n == 50) shot("6_box.png");
    if (n == 56) {
        disp_sel_ = {fx_p_};   // a Pull on the picked one, in the bake
        disp_nudge(E, M, 40, nullptr, "pull");
    }
    if (n == 58) {   // the bake: its moves as mm
        std::string err;
        const fs::path out = dir / "bake_probe.json";
        const bool ok = disp_save_room(L, err, out);
        json f;
        std::string e2;
        int moves = 0, legacy = 0;
        if (ok && bake_read(out, f, e2))
            for (const json& mk : arr_of(f, "marks")) {
                if (is_move(sval(mk, "mark"))) (mk.contains("move") ? moves : legacy)++;
                if (!mk.contains("from")) line("  the player's: " + mk.dump());
            }
        line(strfmt("bake %s %s: moving marks with \"move\" %d, without %d", ok ? "ok" : "FAILED", err.c_str(), moves, legacy));
        json back = bake_doc_of_file(f);
        line(strfmt("read back: the player's marks %d (the bake's own left out)", (int)arr_of(back, "marks").size()));
    }
    // the mouse as the player uses it (ImGui's events in the studio's own window): a drag from an empty place turns the view (no
    // box, 07.11), a drag from a polygon turns it too, Ctrl and a drag from a polygon - a box; each press away from the one before
    // (no double click)
    ImGuiIO& io = ImGui::GetIO();
    static float ex = -1, ey = -1, eyeA[3];
    static size_t selA = 0;
    const float ix = g_disp_img[0], iy = g_disp_img[1], mx = v3d_.view_w() / 2.0f, my = v3d_.view_h() / 2.0f;
    auto eye_moved = [&](const float* from) {
        float e[3];
        v3d_.eye_mm(e);
        return sqrtf((e[0] - from[0]) * (e[0] - from[0]) + (e[1] - from[1]) * (e[1] - from[1]) + (e[2] - from[2]) * (e[2] - from[2]));
    };
    auto on_poly = [&](float x, float y) {
        MeshHit h;
        return mesh_pick(L, x, y, h, false, &v3d_);
    };
    if (n == 60) {
        M = json::array();
        disp_sel_.clear();
        ex = ey = -1;
        for (int y = 8; y < (int)my && ex < 0; y += 8)   // an empty place above the middle (the sky)
            if (!on_poly(mx, (float)y)) {
                ex = mx;
                ey = (float)y;
            }
        line(strfmt("mouse: the view's picture at (%.0f %.0f), an empty place at (%.0f %.0f)", ix, iy, ex, ey));
        v3d_.eye_mm(eyeA);
        io.AddMousePosEvent(ix + ex, iy + ey);
    }
    if (n == 63) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 66) {
        line(strfmt("  pressed on the empty place: the box %d (0 - none, it turns)", disp_box_));
        io.AddMousePosEvent(ix + mx + 90, iy + my + 70);
    }
    if (n == 69) {
        line(strfmt("  dragged: the box %d (0)", disp_box_));
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (n == 72) {
        selA = disp_sel_.size();
        const float moved = eye_moved(eyeA);
        line(strfmt("  let go: the eye moved %.0f mm, the box %d, picked %zu (%s)", moved, disp_box_, selA,
                    moved > 100 && disp_box_ == 0 && selA == 0 ? "a drag from an empty place turns the view, ok" : "BAD"));
    }
    if (n == 73) shot("7_turn_from_empty.png");
    if (n == 74) v3d_.look_from(eye0, tgt0);
    if (n == 76) {
        v3d_.eye_mm(eyeA);
        line(strfmt("  the middle on a polygon: %s", on_poly(mx, my) ? "yes" : "NO"));
        io.AddMousePosEvent(ix + mx, iy + my);
    }
    if (n == 79) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 82) io.AddMousePosEvent(ix + mx + 40, iy + my);
    if (n == 85) io.AddMousePosEvent(ix + mx + 80, iy + my);
    if (n == 88) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 91) {
        const float moved = eye_moved(eyeA);
        line(strfmt("  a drag from a polygon: the eye moved %.0f mm, the box %d, picked %zu (%s)", moved, disp_box_, disp_sel_.size(),
                    moved > 100 && disp_box_ == 0 && disp_sel_.size() == selA ? "turns the view, ok" : "BAD"));
        v3d_.look_from(eye0, tgt0);
        line(strfmt("  (-30 -20) from the middle on a polygon: %s", on_poly(mx - 30, my - 20) ? "yes" : "NO"));
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddMousePosEvent(ix + mx - 30, iy + my - 20);
    }
    if (n == 94) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 97) io.AddMousePosEvent(ix + mx + 60, iy + my + 40);
    if (n == 100) {
        line(strfmt("  Ctrl and a drag from a polygon: the box %d (2 - drawn)", disp_box_));
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (n == 103) {
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        const float moved = eye_moved(eye0);
        line(strfmt("  let go: the box %d, picked %zu, the eye moved %.1f mm (%s)", disp_box_, disp_sel_.size(), moved,
                    disp_box_ == 0 && disp_sel_.size() > 0 && moved < 1 ? "ok" : "BAD"));
    }
    if (n == 104) shot("8_box_ctrl.png");
    if (n == 106) {
        line(strfmt("the click lists made from the 3rd frame on: %u (the room's own view put in: %s)", pick_gen_ - gen0,
                    pick_gen_ == disp_pick_gen_ ? "no" : "YES"));
        M = json::array();
        disp_sel_.clear();
    }
    // 08.11.2026 (player: "an option to put a polygon at its original position... not to suffer with push and pull"): Original
    // position of a drawn polygon a rule moves - its corners as the disc has them, drawn as before, the bake with no move of it
    // and the rules' other decisions of it as before; a Pull takes it off (out of its face from the disc), on again - home
    static PolyKey hk, hk2;          // hk2: one a rule moves and another rule hides - hidden still, not moved
    static int hres0 = -1, hres2 = -1;
    static std::array<int, 4> hb0, hb2;   // the bake before: its marks of the rules - moves, others; home
    auto off_disc = [&](const PolyKey& k) {   // the worst corner of its triangles off the disc's place, mm (-1 - none drawn)
        int w = -1;
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_allm_.size(); i++) {
            if (!(disp_all_keys_[i] == k)) continue;
            w = std::max(w, 0);
            for (int v = 0; v < 3; v++)
                w = std::max({w, abs(disp_allm_[i].v[v].x - disp_all_[i].v[v].x), abs(disp_allm_[i].v[v].y - disp_all_[i].v[v].y),
                              abs(disp_allm_[i].v[v].z - disp_all_[i].v[v].z)});
        }
        return w;
    };
    auto bake_of = [&](const char* name, const PolyKey& k) {   // its marks in a bake written now
        std::array<int, 4> c = {-1, -1, -1, -1};
        std::string err, e2;
        json f;
        if (!disp_save_room(L, err, dir / name) || !bake_read(dir / name, f, e2)) return c;
        c = {0, 0, 0, 0};
        for (const json& mk : arr_of(f, "marks")) {
            PolyKey q;
            if (!poly_from(mk, q) || !(q == k)) continue;
            const std::string m = sval(mk, "mark"), from = sval(mk, "from");
            float mv[3] = {1, 1, 1};
            if (m == "home") c[2] += vec3_of(mk, "move", mv) && mv[0] == 0 && mv[1] == 0 && mv[2] == 0 ? 1 : 100;
            else if (!from.empty()) c[is_move(m) ? 0 : 1]++;
        }
        return c;
    };
    auto own_kinds = [&](const PolyKey& k, int kind) {
        int c = 0;
        for (const json& mk : M) {
            PolyKey q;
            if (poly_from(mk, q) && q == k && mark_kind(sval(mk, "mark")) == kind) c++;
        }
        return c;
    };
    if (n == 112) {
        hk = PolyKey();
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_allm_.size() && !hk.tq; i++) {
            const PolyKey& k = disp_all_keys_[i];
            auto rs = disp_res_.find(k);
            if (k.tq && disp_move_by_.count(k) && (rs == disp_res_.end() || rs->second == R_DRAWN) && off_disc(k) > 0) hk = k;
        }
        if (hk.tq) {
            auto rs = disp_res_.find(hk);
            hres0 = rs == disp_res_.end() ? R_DRAWN : rs->second;
            const DispMoveBy& b = disp_move_by_[hk];
            std::string by;
            for (const std::string& s : b.by) by += (by.empty() ? "" : ", ") + s;
            hb0 = bake_of("bake_home0.json", hk);
            line(strfmt("original position: %s, a rule moves it %+.1f mm by %s, its corners off the disc's place up to %d mm; the bake: "
                        "its rules' moves %d, other decisions %d", poly_name(hk).c_str(), b.along, by.c_str(), off_disc(hk), hb0[0], hb0[1]));
            set_home(E, M, {hk}, true);
        } else line("original position: no drawn polygon a rule moves in this room");
        hk2 = PolyKey();
        for (size_t i = 0; i < disp_all_keys_.size() && !hk2.tq; i++) {
            const PolyKey& k = disp_all_keys_[i];
            auto rs = disp_res_.find(k);
            if (k.tq && !(k == hk) && disp_move_by_.count(k) && rs != disp_res_.end() && rs->second == R_HIDE_RULE) hk2 = k;
        }
        if (hk2.tq) {
            hres2 = disp_res_[hk2];
            hb2 = bake_of("bake_home0b.json", hk2);
            line(strfmt("original position of one a rule moves (%+.1f mm) and another hides: %s; the bake: its rules' moves %d, other decisions %d",
                        disp_move_by_[hk2].along, poly_name(hk2).c_str(), hb2[0], hb2[1]));
            set_home(E, M, {hk2}, true);
        }
    }
    if (n == 118 && hk2.tq) {
        auto rs = disp_res_.find(hk2);
        const int res = rs == disp_res_.end() ? R_DRAWN : rs->second, off = off_disc(hk2);
        const std::array<int, 4> b = bake_of("bake_home1b.json", hk2);
        line(strfmt("  on: off the disc's place %d mm, %s, moved by a rule %s; the bake: its rules' moves %d, other decisions %d (were %d), its home %d - %s",
                    off, res == hres2 ? "hidden by the rule as before" : "NOT HIDDEN AS BEFORE", disp_move_by_.count(hk2) ? "YES" : "no", b[0], b[1],
                    hb2[1], b[2], off == 0 && res == hres2 && !disp_move_by_.count(hk2) && b[0] == 0 && b[1] == hb2[1] && hb2[1] > 0 && b[2] == 1 ? "ok" : "BAD"));
    }
    if (n == 118 && hk.tq) {
        auto rs = disp_res_.find(hk);
        const int res = rs == disp_res_.end() ? R_DRAWN : rs->second, off = off_disc(hk);
        auto ac = disp_act_.find(hk);
        const int act = ac == disp_act_.end() ? (int)A_NONE : ac->second;
        const std::array<int, 4> b = bake_of("bake_home1.json", hk);
        const bool ok = off == 0 && res == hres0 && !disp_move_by_.count(hk) && act != A_SHIFT && act != A_TWIN && b[0] == 0 &&
                        b[1] == hb0[1] && b[2] == 1 && own_kinds(hk, 5) == 1;
        line(strfmt("  on: off the disc's place %d mm, %s, colour %d, moved by a rule %s; the bake: its rules' moves %d, other decisions %d "
                    "(were %d), its home %d (move of nothing) - %s", off, res == hres0 ? "drawn as before" : "DRAWN OTHERWISE", act,
                    disp_move_by_.count(hk) ? "YES" : "no", b[0], b[1], hb0[1], b[2], ok ? "ok" : "BAD"));
        shot("9_original_position.png");
        disp_sel_ = {hk};
        disp_nudge(E, M, 2.0f, nullptr, "pull");
    }
    if (n == 124 && hk.tq) {
        float along = 0;
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_allm_.size(); i++)
            if (disp_all_keys_[i] == hk) {
                float nf[3];
                if (front_of(disp_all_[i], nf))
                    along = nf[0] * (disp_allm_[i].v[0].x - disp_all_[i].v[0].x) + nf[1] * (disp_allm_[i].v[0].y - disp_all_[i].v[0].y) +
                            nf[2] * (disp_allm_[i].v[0].z - disp_all_[i].v[0].z);
                break;
            }
        const int h = own_kinds(hk, 5), p = own_kinds(hk, 1);
        line(strfmt("  then Pull 2: its home %d, its Pull %d, %+.1f mm along its front from the disc's place - %s", h, p, along,
                    h == 0 && p == 1 && fabsf(along - 2.0f) <= 1.0f ? "ok" : "BAD"));
        set_home(E, M, {hk}, true);
    }
    if (n == 130 && hk.tq) {
        const int off = off_disc(hk), h = own_kinds(hk, 5), p = own_kinds(hk, 1);
        line(strfmt("  on again: off the disc's place %d mm, its home %d, its Pull %d - %s", off, h, p, off == 0 && h == 1 && p == 0 ? "ok" : "BAD"));
        M = json::array();
    }
    // 08.11.2026: a whole piece (double click) by Pull goes as one - every polygon of it the same move: along the face double
    // clicked, without one along the mean front (one way) or the largest face's; its corners in the view all go the same way
    static PolyKey wp_face;
    static uint32_t wp_gp = 0;
    static int wp_n = 0;
    auto whole_check = [&](const char* what, const float* want) {
        int n_all = 0, n_ok = 0;
        float worst = 0;
        for (const json& m : M) {
            PolyKey q;
            if (!poly_from(m, q) || q.gp != wp_gp || !m.contains("move") || !m["move"].is_array() || m["move"].size() != 3) continue;
            n_all++;
            float off = 0;
            for (int e = 0; e < 3; e++) off = std::max(off, fabsf(m["move"][e].get<float>() - want[e]));
            worst = std::max(worst, off);
            n_ok += off <= 0.02f;
        }
        line(strfmt("%s: marks %d of %d polygons, %d move by (%.2f %.2f %.2f), the worst off by %.3f mm - %s", what, n_all, wp_n, n_ok, want[0],
                    want[1], want[2], worst, n_all == wp_n && n_ok == wp_n ? "ok" : "BAD"));
    };
    auto whole_view = [&](const char* what) {   // the piece's drawn corners: one shift for all
        int cnt = 0;
        float d0[3] = {0, 0, 0}, worst = 0;
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_allm_.size() && i < disp_all_.size(); i++) {
            if (disp_all_keys_[i].gp != wp_gp) continue;
            for (int c = 0; c < 3; c++) {   // MTri: three corners
                const float d[3] = {(float)(disp_allm_[i].v[c].x - disp_all_[i].v[c].x), (float)(disp_allm_[i].v[c].y - disp_all_[i].v[c].y),
                                    (float)(disp_allm_[i].v[c].z - disp_all_[i].v[c].z)};
                if (!cnt++) memcpy(d0, d, sizeof d0);
                for (int e = 0; e < 3; e++) worst = std::max(worst, fabsf(d[e] - d0[e]));
            }
        }
        line(strfmt("  %s: %d corners of the piece in the view moved by (%.0f %.0f %.0f), the farthest from that %.1f mm - %s", what, cnt, d0[0], d0[1],
                    d0[2], worst, cnt > 0 && worst <= 1.5f && fabsf(d0[0]) + fabsf(d0[1]) + fabsf(d0[2]) > 50 ? "ok" : "BAD"));
    };
    if (n == 148) {
        M = json::array();
        wp_gp = 0;
        wp_n = 0;
        wp_face = PolyKey();
        float best = -1;
        for (const BakeGroup& g : disp_.groups) {   // a piece of 4 or more, all in the view, facing the most ways (a box)
            if (g.nt + g.nq < 4) continue;
            int have = 0;
            float m[3] = {0, 0, 0}, area = 0, big = 0;
            PolyKey bk;
            for (const auto& f : disp_front_)
                if (f.first.gp == g.gp) {
                    have++;
                    for (int e = 0; e < 3; e++) m[e] += f.second[e] * f.second[3];
                    area += f.second[3];
                    if (f.second[3] > big) big = f.second[3], bk = f.first;
                }
            if (have != g.nt + g.nq || area <= 0) continue;
            const float spread = 1 - sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) / area;
            if (spread > best) best = spread, wp_gp = g.gp, wp_n = have, wp_face = bk;
        }
        if (wp_gp) {
            disp_sel_.clear();
            const std::array<float, 4> lf = disp_front_[wp_face];   // the largest; the face double clicked - the most other way
            float lo = 2;
            for (const auto& f : disp_front_)
                if (f.first.gp == wp_gp) {
                    disp_sel_.insert(f.first);
                    const float d = f.second[0] * lf[0] + f.second[1] * lf[1] + f.second[2] * lf[2];
                    if (d < lo - 0.01f) lo = d, wp_face = f.first;
                }
            disp_face_ = wp_face;
            line(strfmt("a whole piece %08X: %d polygons, facing many ways %.2f (0 - one way); the face double clicked %s", wp_gp, wp_n, best,
                        poly_name(wp_face).c_str()));
            disp_nudge(E, M, 100, nullptr, "pull");
        } else line("a whole piece: none of 4 polygons or more in the view");
    }
    if (n == 154 && wp_gp) {
        const std::array<float, 4> f = disp_front_[wp_face];
        const float w[3] = {100 * f[0], 100 * f[1], 100 * f[2]};
        whole_check("  Pull 100 of the whole piece, along the face double clicked", w);
        whole_view("along the face");
        shot("10_whole_piece_pull.png");
        M = json::array();
        disp_face_ = PolyKey();   // no face double clicked on it: the mean front, or the largest face's
        disp_nudge(E, M, 100, nullptr, "pull");
    }
    if (n == 160 && wp_gp) {
        float m[3] = {0, 0, 0}, area = 0, big = 0;
        std::array<float, 4> bf{0, 0, 0, 0};
        for (const auto& f : disp_front_)
            if (f.first.gp == wp_gp) {
                for (int e = 0; e < 3; e++) m[e] += f.second[e] * f.second[3];
                area += f.second[3];
                if (f.second[3] > big) big = f.second[3], bf = f.second;
            }
        const float l = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        const bool one = l >= 0.5f * area;
        const float w[3] = {100 * (one ? m[0] / l : bf[0]), 100 * (one ? m[1] / l : bf[1]), 100 * (one ? m[2] / l : bf[2])};
        whole_check(one ? "  then without the double click: along the mean front" : "  then without the double click: along the largest face", w);
        whole_view("without the double click");
        M = json::array();
    }
    if (n == 166) {
        D = fx_doc0_;   // the picked stay: the shot after shows the panel as with them
        if (FILE* t = fopen(path_u8(dir / "fx_probe.txt").c_str(), "w")) {
            fputs(fx_log_.c_str(), t);
            fclose(t);
        }
        fx_probe_n_ = -1000;
    }
}

// --lift-probe <dir> (checks, S60, 14.11.2026; --select STxxx --item display; <dir>\RoomBake - the probe's own copy of a RoomBake):
// the layers' hides of the room's own doc in Modern's free view (Dynamic on) once the room settles - by the group under them:
// hidden, off now (drawn, S52), behind - and the triangles drawn of each piece above layer 0; then with these pieces' show Force,
// Always and the game's (none) in turn, the doc back (in memory only); lift_probe.txt in <dir>. 10.12.2026 (S117): the polygons
// of a layer of their own, the hides their own piece's polygons alone cover - in force with only their pieces in the room
// (layer_lift); at the end Save into <dir>\STxxx.bake.json (Ask the game's folder <dir>\calc): its marks "from" layer as
// computed, "by" on those hides only
void App::lift_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(lift_probe_);
    auto line = [&](const std::string& s) { lift_log_ += s + "\n"; };
    auto room_lc = [&](LayerCut& lc) {   // (S117) the room's layers as the bake composes them
        const std::vector<MTri> body = room_body_tris(L, false, nullptr, true);
        std::vector<PolyKey> bk(body.size());
        for (size_t i = 0; i < body.size(); i++)
            if (!poly_of(disp_.groups, body[i], bk[i])) bk[i] = PolyKey();
        layer_cut_doc(L.c, body, bk, D, disp_.ex.ok ? &disp_.ex : nullptr, lc);
    };
    const int raw = ++lift_probe_n_;
    static int same = 0, step = 0, wait = 0;
    static size_t last_vis = (size_t)-1;
    static json doc0;
    static std::vector<uint32_t> tops;
    if (raw == 2) {
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        doc0 = D;
    }
    if (raw < 10) return;
    if (step == 0) {   // the room as it settles (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) return;
        line(strfmt("room ST%s settled on frame %d: drawn %zu of %zu, the export %s, the calculation %s, Dynamic %s", disp_.st.c_str(), raw,
                    disp_vis_.size(), disp_all_.size(), disp_.ex.ok ? "read" : "none", calc_ans_ ? "answered" : "none", view_dyn_ ? "on" : "off"));
        LayerOf lo;
        layers_read(D, lo);
        std::string s;
        for (const auto& [gp, v] : lo.g)
            if (v > 0) {
                tops.push_back(gp);
                s += strfmt(" %s (layer %d)", hex_up(gp, 6).c_str(), v);
            }
        line("pieces above layer 0:" + (s.empty() ? std::string(" none") : s));
        {   // (S117) a polygon's own layer; the hides of their own piece's alone - with only their pieces in the room in force
            std::string ps;
            for (const auto& [k, v] : lo.p) ps += strfmt(" %s (layer %d)", poly_name(k).c_str(), v);
            line("polygons of a layer of their own:" + (ps.empty() ? std::string(" none") : ps));
            LayerCut lc;
            room_lc(lc);
            std::string os;
            std::set<uint32_t> only;
            for (const auto& [k, o] : lc.own) {
                os += strfmt(" %s under %s;", poly_name(k).c_str(), poly_name(o).c_str());
                only.insert(k.gp);
            }
            line(strfmt("the room's layers as the bake composes them: hidden %zu, behind %zu; hidden by their own piece's polygons alone %zu:%s",
                        lc.hide.size(), lc.push.size(), lc.own.size(), os.empty() ? " none" : os.c_str()));
            if (!lc.own.empty()) {
                LayerCut l2 = lc;
                std::set<PolyKey> off;
                layer_lift(D, only, l2, off);
                int kept = 0;
                for (const auto& [k, o] : lc.own) kept += l2.hide.count(k) ? 1 : 0;
                line(strfmt("S117: only their pieces in the room - their own piece's hides in force %d of %zu (the other hides off %zu) - %s", kept,
                            lc.own.size(), off.size(), kept == (int)lc.own.size() ? "ok" : "BAD"));
            }
        }
        const std::set<uint32_t> old_here = groups_here(L);   // S52-S59's "in the room" of the free view
        std::set<uint32_t> modern;
        if (export_has_modern(disp_.ex.ok ? &disp_.ex : nullptr))
            for (const json& p : arr_of(disp_.ex.j, "modern")) {
                uint32_t gp = 0;
                if (hex_parse(sval(p, "gp"), gp)) modern.insert(gp);
            }
        for (uint32_t gp : tops)
            line(strfmt("  %s: the game changes it - \"%s\"; in the export's Modern set %s; in groups_here (S52-S59's \"in the room\", their "
                        "hides off without it) %s", hex_up(gp, 6).c_str(), group_dyn_word(L, gp).c_str(), modern.count(gp) ? "yes" : "no",
                        old_here.count(gp & 0x1FFFFFu) ? "yes" : "NO"));
        std::map<uint32_t, std::array<int, 2>> sc;   // (S60) the pieces only a scene shows: triangles drawn, ghosts
        for (const json& p : L.ed.pieces) {
            uint32_t gp = 0;
            if (!p.value("item", false) && hex_parse(sval(p, "group"), gp) && only_in_scene(L, p)) sc[gp & 0x1FFFFFu];
        }
        for (size_t n = 0; n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++) {
            auto it = sc.find(disp_keys_[n].gp & 0x1FFFFFu);
            if (disp_keys_[n].tq && it != sc.end()) it->second[disp_mesh_fx_[n].ghost ? 1 : 0]++;
        }
        for (const auto& [gp, c] : sc) {
            std::string sh = "game";
            for (const json& p : arr_of(D, "pieces")) {
                uint32_t g = 0;
                if (hex_parse(sval(p, "gp"), g) && g == gp && !sval(p, "show").empty()) sh = sval(p, "show");
            }
            line(strfmt("  only a scene shows %s (\"%s\", show %s, in groups_here %s): triangles drawn %d, ghosts %d", hex_up(gp, 6).c_str(),
                        group_dyn_word(L, gp).c_str(), sh.c_str(), old_here.count(gp) ? "yes" : "no", c[0], c[1]));
        }
        step = 1;
    }
    if (wait > 0) {
        wait--;
        return;
    }
    auto show_of = [&](uint32_t gp) {
        for (const json& p : arr_of(D, "pieces")) {
            uint32_t g = 0;
            if (hex_parse(sval(p, "gp"), g) && g == gp && !sval(p, "show").empty()) return sval(p, "show");
        }
        return std::string("game");
    };
    auto report = [&](const std::string& what) {
        std::map<uint32_t, std::array<int, 3>> by;   // the group under them: hidden, off now (drawn), behind
        for (const auto& [k, b] : disp_lby_) {
            std::array<int, 3>& c = by[k.gp];
            if (b.off) c[1]++;
            else if (b.hidden) c[0]++;
            else c[2]++;
        }
        std::map<uint32_t, int> drawn, ghosts;
        for (size_t n = 0; n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++)
            if (disp_keys_[n].tq) (disp_mesh_fx_[n].ghost ? ghosts : drawn)[disp_keys_[n].gp]++;
        std::string t;
        for (uint32_t gp : tops)
            t += strfmt(" %s %s %d (ghost %d)", hex_up(gp, 6).c_str(), show_of(gp).c_str(), drawn.count(gp) ? drawn[gp] : 0, ghosts.count(gp) ? ghosts[gp] : 0);
        line(strfmt("%s: the pieces above (show, triangles drawn):%s; hidden %d, off now (drawn) %d, behind %d", what.c_str(), t.c_str(),
                    disp_lhide_n_, disp_lhide_off_, disp_lback_n_));
        for (const auto& [gp, c] : by) line(strfmt("  under them %s: hidden %d, off now %d, behind %d", hex_up(gp, 6).c_str(), c[0], c[1], c[2]));
    };
    auto set_show = [&](const char* s) {   // the pieces above layer 0: this show ("" - none, the game's)
        json P = json::array();
        for (const json& p : arr_of(D, "pieces")) {
            uint32_t g = 0;
            if (hex_parse(sval(p, "gp"), g) && std::find(tops.begin(), tops.end(), g) != tops.end()) continue;
            P.push_back(p);
        }
        if (*s)
            for (uint32_t gp : tops) P.push_back(json{{"gp", hex_up(gp, 6)}, {"show", s}});
        D["pieces"] = P;
    };
    static const char* const kShow[3] = {"force", "always", ""};
    if (step == 1) {
        report("the doc as it is");
        step = 2;
        set_show(kShow[0]);
        wait = 20;
        return;
    }
    if (step >= 2 && step <= 4) {
        report(std::string("show ") + (*kShow[step - 2] ? kShow[step - 2] : "the game's (none)"));
        step++;
        if (step <= 4) set_show(kShow[step - 2]);
        else D = doc0;   // back as it was
        wait = 20;
        return;
    }
    if (step == 5) {
        report("the doc back");
        {   // (S117) Save into the probe's folder: the marks "from" layer as computed, "by" on the hides of their own piece's alone
            std::string err, e2;
            json f;
            const bool ok = disp_save_room(L, err, dir / ("ST" + disp_.st + ".bake.json")) && bake_read(dir / ("ST" + disp_.st + ".bake.json"), f, e2);
            LayerCut lc;
            room_lc(lc);
            int hid = 0, by = 0, beh = 0, odd = 0;
            for (const json& mk : arr_of(f, "marks")) {
                PolyKey k;
                if (sval(mk, "from") != "layer" || !poly_from(mk, k)) continue;
                const std::string m = sval(mk, "mark");
                if (m == "hide") {
                    hid++;
                    by += mk.contains("by") ? 1 : 0;
                    const auto o = lc.own.find(k);
                    const bool by_ok = o != lc.own.end() ? mk.contains("by") && mk["by"] == poly_json(o->second) : !mk.contains("by");
                    odd += lc.hide.count(k) && by_ok ? 0 : 1;
                } else if (m == "twin_lose") {
                    beh++;
                    odd += lc.push.count(k) ? 0 : 1;
                } else odd++;
            }
            line(strfmt("S117: Save into the probe's folder %s%s: marks \"from\" layer - hidden %d (want %zu), with \"by\" %d (want %zu), behind %d "
                        "(want %zu), not as computed %d - %s", ok ? "ok" : "FAILED", (err + e2).c_str(), hid, lc.hide.size(), by, lc.own.size(), beh,
                        lc.push.size(), odd, ok && hid == (int)lc.hide.size() && by == (int)lc.own.size() && beh == (int)lc.push.size() && odd == 0 ? "ok" : "BAD"));
        }
        if (FILE* t = fopen(path_u8(dir / "lift_probe.txt").c_str(), "w")) {
            fputs(lift_log_.c_str(), t);
            fclose(t);
        }
        lift_probe_n_ = -1000;
    }
}

// --bakeview-probe <dir> (checks, S103, 03.12.2026; --select ST105 --item display; <dir>\RoomBake - the probe's own copy of a
// RoomBake): Original through the room's camera numbered 4 (--bakeview-cam n: n, fixed or moving; else the first fixed one; a
// moving one after Regina at --bakeview-reg x,y,z, as in his save) as the game draws a baked room since 20.11 (orig_baked_play): no
// depth but his, none of the console's cut in the view or the game's answer; (S106) its backs one-sided again, the view through the
// camera culls so (the game in Original since 06.12: every texture one-sided, only the Studio's marks keep a back), his One-sided
// here facing away not in the camera's picture (View3D::ids_in_box), the near plane the game's H/2 (rr_clip_near: no
// triangle all nearer in the picture); then his Hide of that camera taken out (in memory) - the polygons it hid drawn, as the game
// draws them without it; then With the bake off - the console's rules as before (the depth H/2 cuts). Ask the game and As the game
// draws on for the run, the calculation in <dir>\calc. bakeview_probe.txt in <dir> (its lines "S103: ... - ok / BAD"), pictures of
// the studio (bakeview_1..3_*.png); the doc, With the bake, Ask the game and As the game draws back as they were
void App::bview_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(bview_probe_);
    static bool bake0 = true, calc0 = false, draw0 = false;   // With the bake, Ask the game and As the game draws as they were
    auto line = [&](const std::string& s) { bview_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S103: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        D = bview_doc0_;   // back as it was
        calc_bake_ = bake0;
        calc_on_ = calc0;
        calc_draw_ = draw0;
        disp_sel_.clear();
        if (FILE* f = fopen(path_u8(dir / "bakeview_probe.txt").c_str(), "w")) {
            fputs(bview_log_.c_str(), f);
            fclose(f);
        }
        bview_probe_n_ = -1000;
    };
    const int raw = ++bview_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam_a = -1, rec_a = -1, no_a = -1, cut1 = -1;
    static size_t last_vis = (size_t)-1;
    static std::vector<PolyKey> H;   // the polygons his Hide of camera A hides
    static std::set<PolyKey> seen1;   // the polygons in the camera's picture with the bake (his marks as they are)
    auto next = [&](int s) {
        step = s;
        wait = 8;
        same = settle_n = 0;
        last_vis = (size_t)-1;
    };
    auto key_of = [&](const char* w) {   // his key of camera A's shot, -1 none; (S105) the greatest of its camera's records
        int v = -1;
        if (D.contains("shot_cut") && D["shot_cut"].is_object())
            for (int q : cam_recs(L, cam_a)) {
                const std::string rk = std::to_string(q);
                if (!D["shot_cut"].contains(rk)) continue;
                const int x = ival(D["shot_cut"][rk], w, -1);
                if (x > 0) v = std::max(v, x);   // (the review) 0 - none, as the game (has_near)
            }
        return v;
    };
    auto n_of = [&](int why) {   // the room's polygons with this why now
        int n = 0;
        for (const auto& kv : disp_res_) n += kv.first.tq && kv.second == why;
        return n;
    };
    auto say = [&](const std::string& what) {
        const int nk = key_of("near"), rk = key_of("radius");
        const int depth = nk >= 0 ? nk : disp_as_baked_ ? 0 : shot_h(disp_.ex, rec_a) / 2;
        line(strfmt("%s: as the game draws a baked room %s; the depth %d (%s), the radius %d; polygons drawn %d, cut in front of the camera %d, "
                    "his Hide here %d, the game's rules %d, Original's backs %d, the cut shape %d; the view through the camera culls as the "
                    "console %s; the room's triangles drawn %zu of %zu", what.c_str(), disp_as_baked_ ? "yes" : "no", depth,
                    nk >= 0 ? "his" : "none set", rk > 0 ? rk : 0, n_of(R_DRAWN), n_of(R_CUT), n_of(R_CAM_HIDE) + n_of(R_CAM_HIDE_GRP),
                    n_of(R_GAME), n_of(R_BACK_ORIG), n_of(R_SHAPE), game_view3d().gamecam_cull ? "yes" : "no", disp_vis_.size(), disp_all_.size()));
    };
    auto of_h = [&](int& drawn, int& cut, int& back, std::string& other) {   // H now
        std::map<std::string, int> o;
        drawn = cut = back = 0;
        for (const PolyKey& k : H) {
            auto it = disp_res_.find(k);
            const int why = it == disp_res_.end() ? -1 : it->second;
            if (why == R_DRAWN) drawn++;
            else if (why == R_CUT) cut++;
            else if (why == R_BACK_ORIG) back++;
            else o[why < 0 ? std::string("not in the view") : disp_why_text(k)]++;
        }
        other.clear();
        for (const auto& [w, n] : o) other += strfmt("%s%s %d", other.empty() ? "" : ", ", w.c_str(), n);
    };
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        bview_doc0_ = D;
        bake0 = calc_bake_;
        calc_bake_ = true;
        // (the review) Ask the game and As the game draws on for the run: With the bake off is the console's rules only under them,
        // and the game's answer under the bake is checked; its calculation in <dir>\calc (calc_home_, set with --bakeview-probe
        // before the room was read: the player's calc folder is not touched)
        calc0 = calc_on_;
        draw0 = calc_draw_;
        calc_on_ = calc_draw_ = true;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        H.clear();
        seen1.clear();
        {   // calc_class on an answer made here (the review): left out by the console's reasons only - drawn under the bake, as
            // before without it; all of it nearer than H/2 (near_clip, the game's near plane) - cut either way; a rule of the game
            // stays a rule
            CalcAnswer a;
            int i = 0;
            auto put = [&](std::initializer_list<const char*> ws) {
                CalcPoly p;
                p.k = PolyKey{0xABCDEu, 'q', i++};
                for (const char* n : ws)
                    if (calc_why_index(n) >= 0) p.drop[calc_why_index(n)] = 1;
                a.by[p.k] = (int)a.polys.size();
                a.polys.push_back(p);
                return p.k;
            };
            const PolyKey kd = put({"orig_rule_depth"}), kb = put({"back_face"}), kn = put({"near_clip"}), kr = put({"zf_hide"}),
                          kx = put({"orig_rule_view", "back_face", "extra_inside_4_3"}), km = put({"orig_rule_size", "zf_hide"});
            const bool names = calc_why_index("orig_rule_depth") >= 0 && calc_why_index("back_face") >= 0 &&
                               calc_why_index("near_clip") >= 0 && calc_why_index("zf_hide") >= 0;
            check(names && calc_class(a, kd, true) == G_DRAWN && calc_class(a, kd, false) == G_RULE && calc_class(a, kb, true) == G_BACK &&
                      calc_class(a, kb, false) == G_BACK && calc_class(a, kn, true) == G_CUT && calc_class(a, kn, false) == G_CUT &&
                      calc_class(a, kr, true) == G_RULE && calc_class(a, kx, true) == G_BACK && calc_class(a, km, true) == G_RULE,
                  "the game's answer under the bake (calc_class): the console's reasons go, its backs stay (S106: one-sided in Original "
                  "again), near_clip and the game's rules stay");
        }
        const std::vector<CameraRec> cams = cams_now(L.c);
        static const char* const kn[] = {"none", "fixed", "follow", "turn", "rail", "hold", "unknown"};
        std::string cl;   // the room's cameras: the number asked for (fixed or moving), else the first fixed one
        for (int k = 0; k < (int)cams.size(); k++) {
            const int kd = cam_kind(cams[k].raw);
            cl += strfmt("%s%d: no. %d %s", cl.empty() ? "" : ", ", k, cams[k].raw[2], kd >= 0 && kd <= CAMK_UNKNOWN ? kn[kd] : "?");
            if (cam_a < 0 && kd != CAMK_NONE && cams[k].raw[2] == bview_cam_) cam_a = k;
        }
        for (int k = 0; k < (int)cams.size() && cam_a < 0; k++)
            if (fixed_rec(cams[k])) cam_a = k;
        line("the room's cameras (index: number, kind): " + (cl.empty() ? std::string("none") : cl));
        if (cam_a >= 0) {
            disp_look(L, cam_a);
            float e[3], t[3];   // a moving one after Regina where --bakeview-reg puts her (a save of his)
            if (bview_reg_ok_ && cam_kind(cams[cam_a].raw) != CAMK_FIXED && room_cam_at(L.c, cam_a, bview_reg_, e, t)) {
                look_game(e, t);
                view_cam_reg_on_ = true;
                memcpy(view_cam_reg_, bview_reg_, sizeof view_cam_reg_);
            }
        }
        next(1);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    // the game's answer to this very request (the review: not one of With the bake as it was); a room with no save of it - none comes
    const bool no_save = calc_saves_st_ == disp_.st && calc_saves_.empty();
    const bool answered = !calc_on_ || !calc_.setup().ok || no_save || (calc_ans_ && calc_ans_key_ == calc_key_);
    {   // the drawn set the same 20 frames (30 the first time; the game's export, its calculation's answer)
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
        if (settle_n >= 900)
            line(strfmt("  (step %d: not settled in 900 frames - %s; taken as it is)", step, answered ? "the drawn set still changing" : "no answer of the game yet"));
    }
    // the polygons the game's answer leaves out as all of them nearer than H/2 (near_clip: its camera's near plane, not the console's)
    const int w_near = calc_why_index("near_clip");
    const CalcAnswer* gd = calc_on_ && calc_draw_ && answered && calc_ans_ ? calc_fit(L) : nullptr;
    auto near_ans = [&](const PolyKey& k) {
        const CalcPoly* p = gd ? gd->find(k) : nullptr;
        return p && !p->drawn && w_near >= 0 && p->drop[w_near];
    };
    auto cut_by_console = [&]() {   // cut in front of the camera, not by the game's near plane
        int n = 0;
        for (const auto& kv : disp_res_) n += kv.first.tq && kv.second == R_CUT && !near_ans(kv.first);
        return n;
    };
    if (step == 1) {
        line(strfmt("the camera asked for: %d (--bakeview-cam)", bview_cam_));
        line(strfmt("room ST%s settled on frame %d: drawn %zu of %zu, the export %s, Ask the game %s (its folder %s), the calculation %s, With the bake %s",
                    disp_.st.c_str(), raw, disp_vis_.size(), disp_all_.size(), disp_.ex.ok ? "read" : "none", calc_on_ ? "on" : "off",
                    calc_home_.empty() ? "the player's" : "the probe's", !calc_.setup().ok ? "no copy of the game" : no_save ? "no save of this room"
                    : calc_ans_ && calc_ans_key_ == calc_key_ ? "answered" : "none yet", calc_bake_ ? "on" : "off"));
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cam_a < 0 || cam_a >= (int)cams.size() || disp_mode_ != 0 || view_cam_ != cam_a || disp_shot_ != cam_a) {
            check(false, strfmt("Original through a camera of the room (camera index %d, mode %d, the view's %d, the shot %d)", cam_a,
                                disp_mode_, view_cam_, disp_shot_));
            finish();
            return;
        }
        rec_a = disp_rec_of(L, cam_a);
        no_a = cams[cam_a].raw[2];
        line(strfmt("Original through camera %d (record %d, H %d)%s", no_a, rec_a, shot_h(disp_.ex, rec_a),
                    !gd ? "; no answer of the game for this camera (the checks of its answer skipped)"
                        : "; the game's answer fits this camera (As the game draws)"));
        line("  (S105) its camera's records: " + recs_text(cam_recs(L, cam_a)) + " (the rules of all of them act here)");
        {   // the camera as the probe has it (a moving one: after Regina, --bakeview-reg) and the game's answer under the bake
            const Cam c = disp_cut_ok_ && disp_cut_of_ == cam_a && disp_cut_f_ == L.c.file ? cam_at(disp_cut_e_, disp_cut_e_ + 3) : cam_of(cams[cam_a]);
            line(strfmt("  its eye %.0f, %.0f, %.0f, looking along %.4f, %.4f, %.4f%s", c.e[0], c.e[1], c.e[2], c.d[0], c.d[1], c.d[2],
                        view_cam_reg_on_ ? strfmt(" (Regina at %.0f, %.0f, %.0f)", view_cam_reg_[0], view_cam_reg_[1], view_cam_reg_[2]).c_str() : ""));
            if (gd) {
                int con = 0, nr = 0;
                for (const CalcPoly& p : gd->polys) {
                    con += calc_class(*gd, p.k, true) == G_DRAWN && calc_class(*gd, p.k, false) != G_DRAWN;
                    nr += !p.drawn && w_near >= 0 && p.drop[w_near];
                }
                line(strfmt("  the game's answer: %zu polygons, drawn %d; left out by the console's reasons only (drawn under the bake) %d, "
                            "all nearer than H/2 %d", gd->polys.size(), gd->drawn_polys, con, nr));
            }
        }
        say("with the bake, his marks as they are");
        const bool keys = key_of("near") > 0 || key_of("radius") > 0;
        check(disp_as_baked_, "Original through a room camera with the bake: as the game draws a baked room");
        if (!keys) check(cut_by_console() == 0, "no cut in front of the camera without his depth and radius, but the game's near plane (the console's H/2 cut is not the game's here)");
        else line("  (his depth or radius is set in this camera: the cut by them stays)");
        // 06.12.2026 (S106): the game culls the backs in all of Original again (DC_CUT_ORIG_ONESIDED), a baked room too
        if (gd) line(strfmt("  left out as Original's backs by the game's answer: %d polygons (before S106 the studio left none out under "
                            "the bake: its back_face was the console's reason)", n_of(R_BACK_ORIG)));
        check(game_view3d().gamecam_cull, "the view through the camera culls one-sided, only the Studio's marks keep a back (S106: the game "
                                          "in Original since 06.12, a baked room too)");
        {   // what the camera's picture shows (View3D::ids_in_box: the culling, the depth); his One-sided here (In camera N of the
            // Marks): only its front, a polygon facing away from the camera not in the picture, as the game ("one" of orig_cut)
            View3D& GV = game_view3d();
            const std::vector<int> ids = GV.ids_in_box(0, 0, GV.view_w(), GV.view_h());
            const std::set<int> shown(ids.begin(), ids.end());
            seen1.clear();
            for (int n : ids)
                if (n >= 0 && n < (int)disp_keys_.size() && n < (int)disp_mesh_fx_.size() && !disp_mesh_fx_[n].ghost && disp_keys_[n].tq)
                    seen1.insert(disp_keys_[n]);
            line(strfmt("the camera's picture (%dx%d, culling %s): %zu polygons of the room in it", GV.view_w(), GV.view_h(),
                        GV.culls() ? "on" : "off", seen1.size()));
            const CamRules sides = cam_rules_of(D, cam_recs(L, cam_a));   // (S105) of all the records of its camera
            const Cam c = disp_cut_ok_ && disp_cut_of_ == cam_a && disp_cut_f_ == L.c.file ? cam_at(disp_cut_e_, disp_cut_e_ + 3) : cam_of(cams[cam_a]);
            std::map<PolyKey, int> bits;   // 1 a triangle ahead of the eye facing it, 2 one facing away, 4 in the picture facing it, 8 facing away
            int not_one = 0;
            for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++) {
                const PolyKey& k = disp_keys_[n];
                if (!k.tq || disp_mesh_fx_[n].ghost || sides.side_of(k) != 1) continue;
                int& b = bits[k];
                if (!disp_mesh_fx_[n].one || disp_mesh_fx_[n].two_sided) not_one++;
                const MTri& t = disp_mesh_[n];
                float p[3][3];
                bool ahead = false;
                for (int j = 0; j < 3; j++) {
                    p[j][0] = (float)t.v[j].x - c.e[0];
                    p[j][1] = (float)t.v[j].y - c.e[1];
                    p[j][2] = (float)t.v[j].z - c.e[2];
                    ahead = ahead || p[j][0] * c.d[0] + p[j][1] * c.d[1] + p[j][2] * c.d[2] > 0.f;
                }
                if (!ahead) continue;
                const float e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                const float e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                const float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
                const bool front = p[0][0] * nx + p[0][1] * ny + p[0][2] * nz > 0.f;   // as mesh_pick: e1 x e2 along the ray - its front
                b |= front ? 1 : 2;
                if (shown.count((int)n)) b |= front ? 4 : 8;
            }
            int fr = 0, fr_seen = 0, aw = 0, aw_seen = 0, mixed = 0, behind = 0;
            std::string aw_names;
            for (const auto& [k, b] : bits) {
                if (!(b & 3)) behind++;
                else if ((b & 3) == 3) mixed++;
                else if (b & 1) {
                    fr++;
                    fr_seen += (b & 4) ? 1 : 0;
                } else {
                    aw++;
                    aw_seen += (b & 8) ? 1 : 0;
                    aw_names += (aw_names.empty() ? "" : ", ") + poly_name(k);
                }
            }
            line(strfmt("his One-sided here in camera %d: %zu polygons - facing the camera %d (in the picture %d), facing away %d (in the "
                        "picture %d)%s%s, both sides %d, behind the eye %d", no_a, bits.size(), fr, fr_seen, aw, aw_seen,
                        aw ? ": " : "", aw_names.c_str(), mixed, behind));
            if (!bits.empty()) {
                check(not_one == 0, "his One-sided here: its triangles drawn one-sided in the view (no back of a two-sided texture or mark)");
                if (GV.culls()) check(aw_seen == 0, "his One-sided here facing away from the camera: not in the camera's picture, as the game");
                else line("  (the view's culling is off: that check skipped)");
            }
            {   // the near plane (the review): the view clips at H/2 of the shot as the game's camera - nothing all of it nearer in the
                // picture, a polygon partly nearer drawn beyond it (ST100 camera 1: the wall on the right, 10001C q22 and q23)
                const float h2 = game_near_mm(L, cam_a);
                check(h2 > 0 && fabsf(GV.near_mm - h2) < 0.5f,
                      strfmt("the view through the camera clips at the game's near plane (H/2 %.0f, the view's %.0f)", h2, GV.near_mm));
                std::map<PolyKey, int> nb;   // 1 a triangle all nearer, 2 one partly, 4 an all-nearer one in the picture, 8 a partly nearer one
                for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++) {
                    const PolyKey& k = disp_keys_[n];
                    if (!k.tq || disp_mesh_fx_[n].ghost) continue;
                    const MTri& t = disp_mesh_[n];
                    float lo = 1e30f, hi = -1e30f;
                    for (int j = 0; j < 3; j++) {
                        const float z = ((float)t.v[j].x - c.e[0]) * c.d[0] + ((float)t.v[j].y - c.e[1]) * c.d[1] + ((float)t.v[j].z - c.e[2]) * c.d[2];
                        lo = std::min(lo, z);
                        hi = std::max(hi, z);
                    }
                    if (lo >= h2) continue;
                    const bool all = hi < h2, inp = shown.count((int)n) > 0;
                    int& b = nb[k];
                    b |= all ? 1 : 2;
                    if (inp) b |= all ? 4 : 8;
                }
                int all_in = 0, part = 0, part_in = 0;
                std::string pn;
                for (const auto& [k, b] : nb) {
                    all_in += (b & 4) ? 1 : 0;
                    if (!(b & 2)) continue;
                    part++;
                    if (!(b & 8)) continue;
                    if (part_in < 16) pn += (pn.empty() ? "" : ", ") + poly_name(k);
                    part_in++;
                }
                line(strfmt("  nearer than H/2 in places: %zu polygons of the view; partly %d, in the picture beyond H/2 %d%s%s%s", nb.size(), part,
                            part_in, part_in ? ": " : "", pn.c_str(), part_in > 16 ? ", ..." : ""));
                check(all_in == 0, "no triangle all of it nearer than H/2 in the camera's picture (the game's near plane clips it)");
            }
        }
        for (const auto& kv : disp_res_)
            if (kv.first.tq && (kv.second == R_CAM_HIDE || kv.second == R_CAM_HIDE_GRP)) H.push_back(kv.first);
        json keep = json::array();
        int out = 0;
        const std::vector<int> recs_a = cam_recs(L, cam_a);   // (S105) his Hide of all the records of its camera
        for (const json& c : arr_of(D, "cut")) {
            if (rec_in(recs_a, c) && cut_true(c)) {
                out++;
                continue;
            }
            keep.push_back(c);
        }
        D["cut"] = keep;
        line(strfmt("his Hide of camera %d: %d entries, %zu polygons - taken out of the doc (in memory)", no_a, out, H.size()));
        snap_path = path_u8(dir / "bakeview_1_baked_his_marks.png");
        next(2);
        return;
    }
    if (step == 2) {
        say("with the bake, his Hide of this camera taken out");
        int dr = 0, cu = 0, bk = 0, nh = 0;
        std::string other;
        of_h(dr, cu, bk, other);
        for (const PolyKey& k : H) {   // of them cut by the game's near plane only (all of it nearer than H/2): the game too
            auto it = disp_res_.find(k);
            nh += it != disp_res_.end() && it->second == R_CUT && near_ans(k);
        }
        cu -= nh;
        line(strfmt("  the polygons his Hide hid: drawn %d, cut in front of the camera %d, all nearer than H/2 %d, Original's backs %d%s%s", dr,
                    cu, nh, bk, other.empty() ? "" : ", else ", other.c_str()));
        int sh = 0;   // 06.12.2026 (S105): of them cut by his cut shape - the game's rule too (the shapes of all the camera's records act)
        for (const PolyKey& k : H) {
            auto it = disp_res_.find(k);
            sh += it != disp_res_.end() && it->second == R_SHAPE;
        }
        if (!H.empty())   // (S106) or its back to the camera: one-sided in Original, the game's answer too
            check((dr > 0 || sh > 0 || bk > 0) && cu == 0,
                  "his Hide taken out: what it hid is drawn as the game draws it (or cut by his cut shape, or its back to the camera - "
                  "one-sided, as the game), none cut by the console");
        else line("  (no Hide of his in this camera: that check skipped)");
        if (key_of("near") <= 0 && key_of("radius") <= 0) check(cut_by_console() == 0, "still no cut in front of the camera but the game's near plane");
        snap_path = path_u8(dir / "bakeview_2_baked_no_hide.png");
        calc_bake_ = false;   // With the bake off: the game's answer of no bake - the console's rules
        next(3);
        return;
    }
    if (step == 3) {
        say("With the bake off (his Hide still out)");
        int dr = 0, cu = 0, bk = 0;
        std::string other;
        of_h(dr, cu, bk, other);
        line(strfmt("  the polygons his Hide hid: drawn %d, cut in front of the camera %d, Original's backs %d%s%s", dr, cu, bk,
                    other.empty() ? "" : ", else ", other.c_str()));
        cut1 = n_of(R_CUT);
        check(!disp_as_baked_, "With the bake off: not as a baked room");
        if (key_of("near") < 0) check(cut1 > 0, strfmt("With the bake off: the console's depth H/2 cuts as before (%d not drawn)", cut1));
        check(game_view3d().gamecam_cull, "With the bake off: the view through the camera culls as the console, as before");
        {   // what the console's depth cuts here that the camera's picture showed with the bake (ST105 camera 4: the slab, ST100
            // camera 1: the wall on the right, 10001C q22 and q23)
            int n = 0;
            std::string names;
            for (const auto& kv : disp_res_)
                if (kv.first.tq && kv.second == R_CUT && seen1.count(kv.first)) {
                    if (n < 24) names += (names.empty() ? "" : ", ") + poly_name(kv.first);
                    n++;
                }
            line(strfmt("  cut by the console's depth here and in the camera's picture with the bake: %d polygons%s%s%s", n, n ? ": " : "",
                        names.c_str(), n > 24 ? ", ..." : ""));
        }
        snap_path = path_u8(dir / "bakeview_3_no_bake.png");
        next(4);
        return;
    }
    if (step == 4) {
        calc_bake_ = bake0;
        calc_on_ = calc0;
        calc_draw_ = draw0;
        D = bview_doc0_;
        next(5);
        return;
    }
    if (step == 5) {
        say("back: the doc, With the bake and Ask the game as they were");
        check(disp_as_baked_ == (bake0 || !calc_on_) && calc_on_ == calc0 && calc_draw_ == draw0 && D == bview_doc0_,
              "the doc, With the bake and Ask the game back as they were");
        finish();
    }
}

// --cutside-probe <dir> (checks, S106, 06.12.2026; --select ST10D --item display; <dir>\RoomBake - the probe's own copy of a
// RoomBake): the game since 06.12 (DC_CUT_ORIG_ONESIDED; the player: "in all the cutscenes one-sidedness to all the textures... and
// when the game is in the original mode, all the textures one-sided... in Modern nothing to touch, in play I mean") - every texture
// one-sided in Original (a baked room too) and in a cutscene with the bars, only the Studio's marks keep a back. Ask the game off
// (Original through a room camera as a baked room, orig_baked_play), the views culling and solid: Original through the first camera
// of the panel's list - the camera's view one-sided (no back of the game's own rule drawn, View3D::back_states; none of them facing
// away in the camera's picture, ids_in_box), the backs of the Studio's marks drawn, the studio's view on the right as in Modern; his
// Two-sided mark (in memory) on a polygon of the rule - its back drawn there; then Page through with that mark: Modern at a tick with
// the bars - one-sided, at a tick without them - the backs of Modern as before; Original at both - one-sided; his mark's back drawn
// at each. cutside_probe.txt in <dir> (its lines "S106: ... - ok / BAD"), pictures of the studio (cutside_1..6_*.png); the doc, Ask
// the game, the view's culling and look, Page through, the mode and the list's switches back as they were
void App::cutside_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(cside_probe_);
    static bool calc0 = false, cull0 = false, scr0 = false, play0 = false, set0 = true, ghost0 = false, other0 = false, all0 = false,
                only0 = false;
    static int look0 = 0, view0 = -1, tick0 = 0, start0 = 0;
    static uint32_t gsel0 = 0;
    auto line = [&](const std::string& s) { cside_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S106: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto restore = [&]() {   // (S106, the review) each as it was, Page through's and the list's switches too
        scr_on_ = scr0;
        scr_play_ = play0;
        scr_set_only_ = set0;
        scr_start_ = start0;
        scr_tick_ = tick0;
        scr_.sig.clear();
        D = cside_doc0_;   // back as it was
        calc_on_ = calc0;
        v3d_.cull = cull0;
        v3d_.look_mode = look0;
        if (view0 >= 0) disp_look(L, view0);
        else view_cam_ = -1;
        disp_ghost_ = ghost0;
        disp_other_ = other0;
        disp_show_all_ = all0;
        disp_only_ = only0;
        disp_gsel_ = gsel0;
        disp_sel_.clear();
    };
    auto finish = [&]() {
        restore();
        if (FILE* f = fopen(path_u8(dir / "cutside_probe.txt").c_str(), "w")) {
            fputs(cside_log_.c_str(), f);
            fclose(f);
        }
        cside_probe_n_ = -1000;
    };
    const int raw = ++cside_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam = -1, held = 0, tb = -1, tn = -1;
    static size_t last_vis = (size_t)-1;
    static PolyKey Q;   // a polygon of the game's own rule: his Two-sided mark put on it (in memory)
    static bool q_ok = false;
    auto next = [&](int s, int w) {
        step = s;
        wait = w;
        same = settle_n = 0;
        last_vis = (size_t)-1;
    };
    // the backs in view V now: of the game's own rule (tex_two, no side of the Studio), of the Studio's marks (two_sided); with pic,
    // the rule's triangles facing away from the view's eye and those of them in its picture (only a back drawn shows one there)
    struct Backs { int rule = 0, rule_on = 0, mark = 0, mark_on = 0, away = 0, away_in = 0; };
    auto backs_of = [&](View3D& V, bool pic) {
        Backs b;
        const size_t n = std::min(disp_mesh_.size(), disp_mesh_fx_.size());
        const std::vector<int8_t> bs = V.back_states(n);
        std::set<int> shown;
        float e[3] = {0, 0, 0};
        if (pic) {
            const std::vector<int> ids = V.ids_in_box(0, 0, V.view_w(), V.view_h());
            shown.insert(ids.begin(), ids.end());
            V.eye_mm(e);
        }
        for (size_t i = 0; i < n; i++) {
            const View3D::TriFx& f = disp_mesh_fx_[i];
            if (f.ghost || f.one || !(f.two_sided || f.tex_two)) continue;
            const bool on = bs[i] == 1;
            if (f.two_sided) {
                b.mark++;
                b.mark_on += on ? 1 : 0;
                continue;
            }
            b.rule++;
            b.rule_on += on ? 1 : 0;
            if (!pic) continue;
            const MTri& t = disp_mesh_[i];
            float nn[3];
            if (!front_of(t, nn)) continue;
            const float d[3] = {e[0] - (float)t.v[0].x, e[1] - (float)t.v[0].y, e[2] - (float)t.v[0].z};
            const float ln = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]), ld = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float c = ln > 0 && ld > 0 ? (nn[0] * d[0] + nn[1] * d[1] + nn[2] * d[2]) / (ln * ld) : 0.f;
            if (!V.front_cw) c = -c;
            if (c > -0.02f) continue;   // facing the eye, or edge on
            b.away++;
            b.away_in += shown.count((int)i) ? 1 : 0;
        }
        return b;
    };
    auto say = [&](const char* what, View3D& V, const Backs& b) {
        line(strfmt("%s: culling %s, culls one-sided %s; backs of the game's own rule %d (drawn %d), of the Studio's marks %d (drawn %d); "
                    "the rule's triangles facing away from the eye %d, in the picture %d", what, V.culls() ? "on" : "off",
                    V.gamecam_cull ? "yes" : "no", b.rule, b.rule_on, b.mark, b.mark_on, b.away, b.away_in));
    };
    auto bars_now = [&]() {
        const VmState* s = scr_state(scr_tick_);
        return s && s->letterbox;
    };
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        cside_doc0_ = D;
        calc0 = calc_on_;
        scr0 = scr_on_;
        play0 = scr_play_;
        set0 = scr_set_only_;
        start0 = scr_start_;
        tick0 = scr_tick_;
        ghost0 = disp_ghost_;
        other0 = disp_other_;
        all0 = disp_show_all_;
        only0 = disp_only_;
        gsel0 = disp_gsel_;
        calc_on_ = false;   // Original through a room camera as a baked room (orig_baked_play): S103 drew the backs of Modern there
        cull0 = v3d_.cull;
        look0 = v3d_.look_mode;
        view0 = view_cam_;
        v3d_.cull = true;   // the backs as the views draw them while they cull (the scene's view takes it from the studio's)
        v3d_.look_mode = View3D::LOOK_SOLID;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        scr_on_ = false;
        q_ok = false;
        const std::vector<GameCam> views = game_cams(L.c);
        for (const GameCam& g : views)
            if (cam < 0 && g.ok && !g.recs.empty()) cam = g.recs[0];
        line(strfmt("room ST%s: %zu cameras of the game, the first to look through: record index %d", disp_.st.c_str(), views.size(), cam));
        if (cam < 0) {
            check(false, "a camera of the room to look through");
            finish();
            return;
        }
        disp_look(L, cam);   // as the panel's list does
        next(1, 8);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    {   // the drawn set the same 20 frames (30 the first time)
        same = disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
        if (settle_n == 900) line(strfmt("  (step %d: not settled in 900 frames; taken as it is)", step));   // (S106, the review) once
    }
    if (step == 1) {   // Original through the camera, Ask the game off
        View3D& G = game_view3d();
        const std::vector<CameraRec> cams = cams_now(L.c);
        line(strfmt("Original through camera %d (record index %d) settled on frame %d: drawn %zu of %zu; Ask the game %s, as a baked room "
                    "(orig_baked_play) %s; the camera's view %s", cam < (int)cams.size() ? (int)cams[cam].raw[2] : -1, cam, raw, disp_vis_.size(),
                    disp_all_.size(), calc_on_ ? "on" : "off", orig_baked_play() ? "yes" : "no",
                    &G == &v3d_scene_ ? "on the left (the studio's own on the right)" : "the studio's view"));
        check(disp_mode_ == 0 && view_cam_ == cam, "Original through the camera");
        const Backs b = backs_of(G, true);
        say("  the camera's view", G, b);
        check(G.gamecam_cull, "the camera's view culls one-sided as the game in Original, a baked room too (S103 drew the backs of Modern here)");
        check(b.rule > 0, "the room has polygons of the game's own rule (see-through, transparent texels, the marking, the list)");
        check(b.rule_on == 0, "no back of the game's own rule drawn in the camera's view");
        check(b.away_in == 0, "none of the game's own rule facing away from the camera in its picture");
        if (b.mark) check(b.mark_on == b.mark, "the backs of the Studio's marks drawn there");
        else line("  (no Two-sided of the Studio's in the room: his mark is put on below)");
        if (&G != &v3d_) {
            const Backs f = backs_of(v3d_, false);
            say("  the studio's view on the right", v3d_, f);
            check(!v3d_.gamecam_cull && f.rule > 0 && f.rule_on == f.rule, "the studio's view on the right: the backs of Modern, to pick by (as before)");
        } else
            line("  (one view here: the camera's own, no studio's view on the right to check)");
        snap_path = path_u8(dir / "cutside_1_original.png");
        next(2, 3);
        return;
    }
    if (step == 2) {   // a polygon of the game's own rule, facing away and ahead of the eye when one is: his Two-sided mark on it
        View3D& G = game_view3d();
        float e[3], tg[3];
        G.eye_mm(e);
        G.target_mm(tg);
        const float dv[3] = {tg[0] - e[0], tg[1] - e[1], tg[2] - e[2]};
        int best = 0;   // 2 facing away ahead of the eye, 1 any
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_mesh_fx_.size() && i < disp_keys_.size() && best < 2; i++) {
            const View3D::TriFx& f = disp_mesh_fx_[i];
            if (f.ghost || f.one || f.two_sided || !f.tex_two || !disp_keys_[i].tq) continue;
            const MTri& t = disp_mesh_[i];
            float nn[3];
            bool away = false, ahead = false;
            if (front_of(t, nn)) {
                const float d[3] = {e[0] - (float)t.v[0].x, e[1] - (float)t.v[0].y, e[2] - (float)t.v[0].z};
                away = (nn[0] * d[0] + nn[1] * d[1] + nn[2] * d[2]) * (G.front_cw ? 1.f : -1.f) < 0.f;
            }
            for (int j = 0; j < 3; j++)
                ahead = ahead || ((float)t.v[j].x - e[0]) * dv[0] + ((float)t.v[j].y - e[1]) * dv[1] + ((float)t.v[j].z - e[2]) * dv[2] > 0.f;
            const int s = away && ahead ? 2 : 1;
            if (s > best) {
                best = s;
                Q = disp_keys_[i];
            }
        }
        q_ok = best > 0;
        if (q_ok) {
            if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
            json mk = poly_json(Q);
            mk["mark"] = "two_sided";
            D["marks"].push_back(mk);
            line("his Two-sided mark put on " + poly_name(Q) + (best == 2 ? " (facing away, ahead of the eye)" : "") + " - the game's own rule; in memory");
            next(3, 8);
        } else {
            check(false, "a polygon of the game's own rule to put his Two-sided mark on");
            next(4, 0);
        }
        return;
    }
    if (step == 3) {   // his Two-sided mark on Q
        View3D& G = game_view3d();
        const size_t n = std::min(disp_mesh_.size(), disp_mesh_fx_.size());
        const std::vector<int8_t> bs = G.back_states(n);
        int nq = 0, nq_two = 0, nq_on = 0, q_in = 0;
        for (size_t i = 0; i < n && i < disp_keys_.size(); i++) {
            if (!(disp_keys_[i] == Q) || disp_mesh_fx_[i].ghost) continue;
            nq++;
            nq_two += disp_mesh_fx_[i].two_sided ? 1 : 0;
            nq_on += bs[i] == 1 ? 1 : 0;
        }
        for (int id : G.ids_in_box(0, 0, G.view_w(), G.view_h())) q_in += id >= 0 && id < (int)disp_keys_.size() && disp_keys_[(size_t)id] == Q ? 1 : 0;
        const Backs b = backs_of(G, true);
        line(strfmt("  %s with his Two-sided mark: %d triangles, two-sided %d, their back drawn %d; in the camera's picture %d of them",
                    poly_name(Q).c_str(), nq, nq_two, nq_on, q_in));
        say("  the camera's view", G, b);
        check(nq > 0 && nq_two == nq && nq_on == nq, "his Two-sided mark on a polygon of the game's own rule: its back drawn in the camera's view "
                                                     "(the Studio's marks keep a back in Original)");
        check(b.rule_on == 0 && b.mark_on == b.mark, "the other backs of the rule still not drawn, the marks' drawn");
        snap_path = path_u8(dir / "cutside_2_original_his_mark.png");
        next(4, 3);
        return;
    }
    if (step == 4) {   // Page through, Modern; his mark stays on (S106, the review: the marks' checks at the ticks not empty)
        view_cam_ = -1;
        scr_on_ = true;
        scr_play_ = false;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_set_only_ = false;
        scr_.sig.clear();
        held = 0;
        next(5, 8);
        return;
    }
    if (step == 5) {   // the run: a tick well inside the first bars, one after them (play, its camera settled)
        if (!(scr_.tl && scr_.f == L.c.file) && ++held < 1800) return;
        if (!scr_.tl || scr_.f != L.c.file) {
            check(false, "Page through: the run made");
            next(13, 0);
            return;
        }
        const auto& lk = scr_.tl->looks;
        int b0 = -1, b1 = -1;
        for (int t = 0; t < (int)lk.size(); t++) {
            if (lk[(size_t)t].bars && b0 < 0) b0 = t;
            if (b0 >= 0 && !lk[(size_t)t].bars) {
                b1 = t;
                break;
            }
        }
        auto nobars = [&](int from) {
            for (int t = std::max(0, from); t < (int)lk.size(); t++)
                if (!lk[(size_t)t].bars) return t;
            return -1;
        };
        tb = b0 < 0 ? -1 : b1 < 0 ? std::min((int)lk.size() - 1, b0 + 60) : b0 + std::min(60, (b1 - b0) / 2);
        tn = b1 >= 0 ? nobars(b1 + 30) : -1;
        if (tn < 0) tn = nobars(b1 >= 0 ? b1 : 0);
        line(strfmt("Page through: the run made, %zu shots, ticks 0..%d; the first bars from tick %d to %d; a tick with them %d, one "
                    "without them %d", scr_.shots.size(), scr_.tl->end, b0, b1 < 0 ? -1 : b1 - 1, tb, tn));
        if (tb < 0 || tn < 0) {
            check(false, "a tick of a cutscene with the bars and one without them in the run");
            next(13, 0);
            return;
        }
        scr_tick_ = tb;
        next(6, 8);
        return;
    }
    if (step == 6 || step == 8 || step == 10 || step == 12) {   // the scene's view at tb or tn, Modern or Original
        const bool bars = bars_now(), orig = step >= 10;
        const Backs b = backs_of(v3d_scene_, true);
        const std::string at = strfmt("%s, Page through at tick %d (the bars %s)", orig ? "Original" : "Modern", scr_tick_, bars ? "on" : "off");
        say(("  " + at + ", the scene's view").c_str(), v3d_scene_, b);
        check(disp_mode_ == (orig ? 0 : 1) && pane_shown_ && v3d_scene_ok_ && bars == (step == 6 || step == 12),
              at + ": the scene's view on the left" + (orig ? strfmt(" (as a baked room, orig_baked_play: %s)", orig_baked_play() ? "yes" : "no") : ""));
        int nq = 0, nq_on = 0;   // (S106, the review) his mark's polygon Q here: its back drawn at every tick
        {
            const size_t n = std::min(disp_mesh_.size(), disp_mesh_fx_.size());
            const std::vector<int8_t> bs = v3d_scene_.back_states(n);
            for (size_t i = 0; i < n && i < disp_keys_.size(); i++)
                if (q_ok && disp_keys_[i] == Q && !disp_mesh_fx_[i].ghost) {
                    nq++;
                    nq_on += bs[i] == 1 ? 1 : 0;
                }
        }
        line(strfmt("  his Two-sided mark's %s here: %d triangles, their back drawn %d", q_ok ? poly_name(Q).c_str() : "polygon (none)", nq, nq_on));
        if (orig || bars)
            check(v3d_scene_.gamecam_cull && b.rule > 0 && b.rule_on == 0 && b.away_in == 0,
                  at + ": every texture one-sided (no back of the game's own rule drawn, none of it facing away in the picture)");
        else
            check(!v3d_scene_.gamecam_cull && b.rule > 0 && b.rule_on == b.rule,
                  at + ": the backs of Modern as before (the game's own rule drawn: see-through, transparent texels, the marking, the list)");
        check(q_ok && nq > 0 && nq_on == nq && b.mark_on == b.mark, at + ": the Studio's marks keep their backs (his mark's too)");
        snap_path = path_u8(dir / strfmt("cutside_%d_%s_%s.png", step / 2, orig ? "original" : "modern", bars ? "bars" : "no_bars"));
        next(step + 1, 3);
        return;
    }
    if (step == 7) {   // Modern, the tick without the bars
        scr_tick_ = tn;
        next(8, 8);
        return;
    }
    if (step == 9) {   // Original at that tick
        disp_look(L, cam);
        next(10, 8);
        return;
    }
    if (step == 11) {   // Original, the tick with the bars
        scr_tick_ = tb;
        next(12, 8);
        return;
    }
    if (step == 13) {
        restore();
        next(14, 8);
        return;
    }
    if (step == 14) {
        check(D == cside_doc0_ && calc_on_ == calc0 && v3d_.cull == cull0 && v3d_.look_mode == look0 && scr_on_ == scr0 &&
              scr_play_ == play0 && scr_set_only_ == set0 && scr_tick_ == tick0 && scr_start_ == start0 && view_cam_ == view0 &&
              disp_ghost_ == ghost0 && disp_other_ == other0 && disp_show_all_ == all0 && disp_only_ == only0 && disp_gsel_ == gsel0,
              "the doc, Ask the game, the view's culling and look, Page through, the mode and the list's switches back as they were");
        finish();
    }
}

// --piecepolys-probe <dir> (checks, S104, 05.12.2026; --select ST103 --item display; <dir>\RoomBake - the probe's own copy of a
// RoomBake, <dir>\calc - its build of the copies): the room's placed pieces of picked polygons ("from") - each copy's polygons in the
// view keyed by the copy, every record of it once; Pieces' Pick its polygons (piece_pick_polys) of the copy most pieces share - all of
// them picked, none else; Two-sided on them (disp_side_toggle); Save to a check's copy (disp_save_room): the marks on the group the
// build puts the copy at, its sig in "groups", "piece_copies" naming it, nothing held, no key of a copy left; the file read back
// (bake_doc_of_file) - the doc's marks again. piecepolys_probe.txt in <dir> (its lines "S104: ... - ok / BAD"); the doc back (in
// memory only), the room's own bake not written
void App::ppoly_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(ppoly_probe_);
    auto line = [&](const std::string& s) { ppoly_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S104: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        D = ppoly_doc0_;   // back as it was
        disp_sel_.clear();
        disp_gsel_ = 0;
        if (FILE* t = fopen(path_u8(dir / "piecepolys_probe.txt").c_str(), "w")) {
            fputs(ppoly_log_.c_str(), t);
            fclose(t);
        }
        ppoly_probe_n_ = -1000;
    };
    const int raw = ++ppoly_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0;
    static size_t last_vis = (size_t)-1;
    static std::string F;          // the copy most pieces share
    static uint32_t K = 0;         // its key
    static PieceCopyPut at_f;      // where the build puts it
    static bool bake_had = false;
    static fs::file_time_type bake_t0;
    auto next = [&](int s) {
        step = s;
        wait = 8;
        same = settle_n = 0;
        last_vis = (size_t)-1;
    };
    auto keys_of = [&](uint32_t gp) {   // the copy's polygons in the view (each once)
        std::set<PolyKey> s;
        for (const PolyKey& q : disp_all_keys_)
            if (q.tq && q.gp == gp) s.insert(q);
        return s;
    };
    const fs::path bake_f = room_bake_out(disp_.st, "display");   // (S118) the file Save writes: RoomBake's, a public studio's edits
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        ppoly_doc0_ = D;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        next(1);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    {   // the drawn set the same 20 frames (30 the first time)
        same = disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
    }
    if (step == 1) {
        line(strfmt("room ST%s settled on frame %d: drawn %zu of %zu", disp_.st.c_str(), raw, disp_vis_.size(), disp_all_.size()));
        std::error_code ec;
        bake_had = fs::is_regular_file(bake_f, ec);
        if (bake_had) bake_t0 = fs::last_write_time(bake_f, ec);
        std::map<std::string, std::set<int>> froms;   // a copy ("from") -> the slots of its pieces
        if (L.ed.pieces.is_array())
            for (const json& p : L.ed.pieces)
                if (const std::string f = p.value("from", std::string()); !f.empty() && !p.value("deleted", false))
                    froms[upper(f)].insert(p.value("slot", -1));
        std::map<std::string, PieceCopyPut> put;
        std::string pe;
        const bool built = piece_copies_of(L, put, pe);
        check(built, "the room's copies built (piece_copies_of)" + (built ? std::string() : ": " + pe));
        const fs::path won = room_dat_won(*L.c.file);   // (review) the copies as the room the game reads has them
        line("the room the game reads: " + (won.empty() ? std::string("none (the disc's)") : path_u8(won)));
        size_t most = 0;
        for (const auto& kv : froms) {
            std::string sl;
            for (int s : kv.second) sl += (sl.empty() ? "" : ", ") + std::to_string(s);
            const uint32_t k = piece_copy_gp(kv.first);
            const std::set<PolyKey> in = keys_of(k);
            const PieceCopyPut* pc = nullptr;
            for (const auto& pk : put)
                if (upper(pk.first) == kv.first) pc = &pk.second;
            line(strfmt("a copy: %s; pieces %s; key %08X; in the view %zu polygons; the build: %s", kv.first.c_str(), sl.c_str(), k, in.size(),
                        pc ? strfmt("at %08X (%s), tris %u, quads %u, sig %08X", pc->addr, pc->in_room ? "the room block" : pc->unbuilt ? "not in the room the game reads" : "the memory for mods",
                                    (unsigned)pc->nt, (unsigned)pc->nq, pc->sig).c_str()
                           : "none"));
            if (!pc) continue;
            int bad = 0;
            for (const PolyKey& q : in) bad += q.i < 0 || q.i >= (q.tq == 't' ? (int)pc->nt : (int)pc->nq);
            check(in.size() == (size_t)pc->nt + pc->nq && !bad,
                  strfmt("its polygons in the view keyed by the copy's records, each once (%zu of %u, out of its records %d)", in.size(),
                         (unsigned)(pc->nt + pc->nq), bad));
            check(!pc->unbuilt, "the room the game reads has it (copies_in_block)");
            if (kv.second.size() > most) {
                most = kv.second.size();
                F = kv.first;
                at_f = *pc;
            }
        }
        if (F.empty()) {
            check(false, "a placed piece of picked polygons the build copies");
            finish();
            return;
        }
        K = piece_copy_gp(F);
        piece_pick_polys(L, F);
        line("Pieces' Pick its polygons: " + F);
        next(2);
        return;
    }
    if (step == 2) {
        const std::set<PolyKey> in = keys_of(K);
        int other = 0;
        for (const PolyKey& q : disp_sel_) other += q.gp != K;
        check(disp_pick_req_ == 0 && !in.empty() && disp_sel_ == in && disp_sel_.size() == (size_t)at_f.nt + at_f.nq && !other,
              strfmt("Pick its polygons: the copy's %zu polygons picked, none else (picked %zu, others %d)", in.size(), disp_sel_.size(), other));
        check(disp_gsel_ == K, "its group lit in the list");
        if (!disp_sel_.empty()) line("its first polygon's name: " + poly_name(*disp_sel_.begin()));
        disp_side_toggle(E, D["marks"]);
        int two = 0;
        for (const json& mk : arr_of(D, "marks")) {
            PolyKey k;
            if (poly_from(mk, k) && k.gp == K && sval(mk, "mark") == "two_sided") two++;
        }
        check(two > 0 && two == (int)disp_sel_.size(), strfmt("Two-sided on them in the doc (%d marks)", two));
        {   // (review) the other pages' view of the room (room_view_tris - disp_view_compose): the copy's polygons keyed there, the
            // Two-sided put on them drawn two-sided as on Display
            const bool vb0 = view_bake_;
            view_bake_ = true;
            const std::vector<MTri> v = room_view_tris(L);
            view_bake_ = vb0;
            const bool whose = pick_f_ == L.c.file && pick_tris_.size() >= v.size();
            int of = 0, tw = 0;
            std::set<PolyKey> seen;
            for (size_t i = 0; i < v.size(); i++) {
                PolyKey k;
                if (!copy_key_of(v[i], k) || k.gp != K) continue;
                of++;
                seen.insert(k);
                tw += whose && pick_tris_[i].two == 1;
            }
            check(whose && of > 0 && tw == of && seen == in,
                  strfmt("the other pages' view: the copy's %zu polygons (%d triangles), Two-sided drawn on %d", seen.size(), of, tw));
        }
        const fs::path chk = dir / ("ST" + disp_.st + "_check.json");
        std::string err;
        const bool saved = disp_save_room(L, err, chk);
        check(saved, "Save to a check's copy" + (saved ? std::string() : ": " + err));
        json f;
        std::string re;
        if (saved && bake_read(chk, f, re)) {
            const uint32_t at = at_f.addr & 0x1FFFFFu;
            const std::string h6 = hex_up(at, 6);
            int on = 0, left = 0;
            for (const json& mk : arr_of(f, "marks")) {
                PolyKey k;
                if (!poly_from(mk, k)) continue;
                if (piece_copy_key(k.gp)) left++;
                else if (k.gp == at && sval(mk, "mark") == "two_sided") on++;
            }
            check(at_f.in_room && on == two && !left,
                  strfmt("the file: the marks on group %s, where the build puts the copy (%d), no key of a copy left (%d)", h6.c_str(), on, left));
            const std::string sig = f.contains("groups") && f["groups"].is_object() && f["groups"].contains(h6) ? sval(f["groups"][h6], "sig") : std::string();
            check(sig == hex_up(at_f.sig, 8), "its group's sig in \"groups\": " + sig + " (the build's " + hex_up(at_f.sig, 8) + ")");
            const std::string nm = f.contains("piece_copies") && f["piece_copies"].is_object() ? sval(f["piece_copies"], h6.c_str()) : std::string();
            check(nm == F, "\"piece_copies\" names it: " + nm);
            check(!f.contains("piece_copies_held") && bake_copy_keys(f).empty(), "nothing held, no key of a copy in the file");
            const json back = bake_doc_of_file(f);
            int two_b = 0;
            for (const json& mk : arr_of(back, "marks")) {
                PolyKey k;
                if (poly_from(mk, k) && k.gp == K && sval(mk, "mark") == "two_sided") two_b++;
            }
            check(two_b == two, strfmt("the file read back: the doc's marks on the copy again (%d)", two_b));
        } else
            check(false, "the check's copy read: " + re);
        std::error_code ec;
        const bool had = fs::is_regular_file(bake_f, ec);
        check(had == bake_had && (!had || fs::last_write_time(bake_f, ec) == bake_t0), "the room's own bake not written");
        finish();
    }
}

// --incam-probe <dir> (checks, S96, 02.12.2026; --select STxxx --item display; <dir>\RoomBake - the probe's own copy of a RoomBake):
// In camera N of the Marks with the functions its buttons call, on a drawn polygon in the middle of a shot of Original (the camera
// numbered 5 when the room has one): Hide here, again (off), Two-sided here, again (One-sided here), Hide over One-sided - its why
// and its triangles' sides in the view; the bake ("orig_cut" of the shot with "cut" and "one"; the doc read back the same); another
// camera and Modern as they were; As the room; Draw here although cut; the doc back (in memory only). incam_probe.txt in <dir> (its
// lines "S96: ... - ok / BAD"), a picture of the studio with the row lit (studio_cam.png). 06.12.2026 (S105): --incam-cam <n> - camera n
// (a record of it without rules of its own first); In camera N writes to all the records of the camera: their union in the view
// before, Hide through another record of it, the bake's entry of each, the whole group's Hide on another record, the cut shape in all
// of them and two unlike acting (lines "S105: ... - ok / BAD")
void App::incam_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(incam_probe_);
    auto line = [&](const std::string& s) { incam_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S96: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto check98 = [&](bool ok, const std::string& what) { line(strfmt("S98: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        D = incam_doc0_;   // back as it was
        disp_sel_.clear();
        if (FILE* t = fopen(path_u8(dir / "incam_probe.txt").c_str(), "w")) {
            fputs(incam_log_.c_str(), t);
            fclose(t);
        }
        incam_probe_n_ = -1000;
    };
    const int raw = ++incam_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam_a = -1, cam_b = -1, rec_a = -1, no_a = -1, no_b = -1;
    static int cam_a2 = -1;            // (S105) another record of camera A's camera, -1 none
    static std::vector<int> recs_a;    // (S105) all the records of camera A's camera
    static size_t last_vis = (size_t)-1;
    static PolyKey P, Q;   // Q: a polygon of the game's own cut in camera A (its why stays that)
    static std::string q_why0;
    struct Look {
        std::string why;
        int tris = 0, two = 0, one = 0, tex2 = 0;
    };
    static Look a0, b0, m0;
    auto look = [&]() {   // P in the view now: its why, its triangles drawn and their sides
        Look o;
        o.why = disp_why_text(P);
        for (size_t n = 0; n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++) {
            if (!(disp_keys_[n] == P) || disp_mesh_fx_[n].ghost) continue;
            o.tris++;
            o.two += disp_mesh_fx_[n].two_sided ? 1 : 0;
            o.one += disp_mesh_fx_[n].one ? 1 : 0;
            o.tex2 += disp_mesh_fx_[n].tex_two ? 1 : 0;
        }
        return o;
    };
    auto say = [&](const std::string& what, const Look& o) {
        line(strfmt("%s: %s; triangles drawn %d, with the back %d (by the texture %d), one-sided %d; the room drawn %zu of %zu", what.c_str(),
                    o.why.c_str(), o.tris, o.two, o.tex2, o.one, disp_vis_.size(), disp_all_.size()));
    };
    auto same_look = [](const Look& x, const Look& y) { return x.why == y.why && x.tris == y.tris && x.two == y.two && x.one == y.one && x.tex2 == y.tex2; };
    auto mine = [&](const json& d, const char* key) {   // P's entries of the shot rec_a in d[key]
        std::vector<json> v;
        for (const json& c : arr_of(d, key)) {
            PolyKey k;
            if (ival(c, "shot", -9) == rec_a && poly_from(c, k) && k == P) v.push_back(c);
        }
        return v;
    };
    auto mine_cam = [&](const json& d, const char* key) {   // (S105) P's entries of all the records of its camera in d[key]
        std::vector<json> v;
        for (const json& c : arr_of(d, key)) {
            PolyKey k;
            if (rec_in(recs_a, c) && poly_from(c, k) && k == P) v.push_back(c);
        }
        return v;
    };
    auto check105 = [&](bool ok, const std::string& what) { line(strfmt("S105: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto dumps = [&](const json& d, const char* key) {   // every entry of d[key], as text
        std::multiset<std::string> s;
        for (const json& c : arr_of(d, key)) s.insert(c.dump());
        return s;
    };
    auto next = [&](int s) {
        step = s;
        wait = 8;
        same = settle_n = 0;
        last_vis = (size_t)-1;
    };
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        incam_doc0_ = D;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (incam_cam_ >= 0) {   // 06.12.2026 (S105): --incam-cam <n> - a record of camera n, one without Hide, sides, depth of its own first
            bool own_a = true;
            int first = -1;   // (the review) camera n: the records of the same camera as its first one (same_cam), not another level or eye
            for (int k = 0; k < (int)cams.size(); k++) {
                if (cams[k].raw[2] != incam_cam_ || cam_kind(cams[k].raw) == CAMK_NONE) continue;
                if (first < 0) first = k;
                else if (!same_cam(cams[k], cams[first])) continue;
                const int r = disp_rec_of(L, k);
                const bool own = !cam_rules_of(D, std::vector<int>{r}).empty();   // (its cut shape not counted)
                if (cam_a < 0 || (!own && own_a)) {
                    cam_a = k;
                    own_a = own;
                }
            }
        } else
            for (int k = 0; k < (int)cams.size(); k++)
                if (fixed_rec(cams[k]) && (cam_a < 0 || (cams[k].raw[2] == 5 && cams[cam_a].raw[2] != 5))) cam_a = k;
        if (cam_a >= 0) disp_look(L, cam_a);
        next(1);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    {   // the drawn set the same 20 frames (30 the first time; the game's export, its calculation's answer)
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
    }
    if (step == 1) {
        line(strfmt("room ST%s settled on frame %d: drawn %zu of %zu, the export %s, the calculation %s", disp_.st.c_str(), raw, disp_vis_.size(),
                    disp_all_.size(), disp_.ex.ok ? "read" : "none", calc_ans_ ? "answered" : "none"));
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cam_a < 0 || cam_a >= (int)cams.size() || disp_mode_ != 0 || view_cam_ != cam_a) {
            check(false, strfmt("Original through a camera of the room (camera index %d, mode %d)", cam_a, disp_mode_));
            finish();
            return;
        }
        rec_a = disp_rec_of(L, cam_a);
        no_a = cams[cam_a].raw[2];
        recs_a = cam_recs(L, cam_a);   // 06.12.2026 (S105): all the records of its camera - In camera N writes to all of them
        for (int k = 0; k < (int)cams.size() && cam_a2 < 0; k++)
            if (k != cam_a && same_cam(cams[k], cams[cam_a]) && disp_rec_of(L, k) != rec_a) cam_a2 = k;
        for (int k = 0; k < (int)cams.size() && cam_b < 0; k++)
            if (k != cam_a && fixed_rec(cams[k]) && !same_cam(cams[k], cams[cam_a])) cam_b = k;
        no_b = cam_b >= 0 ? cams[cam_b].raw[2] : -1;
        line(strfmt("Original through camera %d (record %d); another camera: %d (record %d)", no_a, rec_a, no_b, cam_b >= 0 ? disp_rec_of(L, cam_b) : -1));
        line(strfmt("S105: camera %d is the records %s of the room; another record of it to look through: %d", no_a, recs_text(recs_a).c_str(),
                    cam_a2 >= 0 ? disp_rec_of(L, cam_a2) : -1));
        {   // (S105) what the rules of the camera's records do in the view now - their union, as the game
            const CamRules cr = cam_rules_of(D, recs_a), ca = cam_rules_of(D, std::vector<int>{rec_a});
            int hid = 0, bad_drawn = 0, bad_why = 0, n_other = 0;
            for (const auto& kv : disp_res_) {
                const PolyKey& k = kv.first;
                if (!k.tq) continue;
                const bool h = cr.hidden(k);
                hid += h;
                n_other += h && !ca.hidden(k);
                bad_drawn += h && kv.second == R_DRAWN;
                bad_why += !h && (kv.second == R_CAM_HIDE || kv.second == R_CAM_HIDE_GRP);
            }
            int sides = 0, bad_side = 0;
            for (size_t n = 0; n < disp_mesh_.size() && n < disp_keys_.size() && n < disp_mesh_fx_.size(); n++) {
                const PolyKey& k = disp_keys_[n];
                if (!k.tq || disp_mesh_fx_[n].ghost) continue;
                const int s = cr.side_of(k);
                if (!s) continue;
                sides++;
                const auto& fx = disp_mesh_fx_[n];
                bad_side += s == 1 ? (!fx.one || fx.two_sided) : (!fx.two_sided || fx.one);
            }
            line(strfmt("  his Hide here on the camera's records: %d polygons (%d by its other records only); triangles with his side here %d",
                        hid, n_other, sides));
            check105(bad_drawn == 0 && bad_why == 0,
                     strfmt("the union of its records' Hide here: none of them drawn (%d), none else said hidden here (%d)", bad_drawn, bad_why));
            check105(bad_side == 0, strfmt("the union of its records' sides here: drawn as it says (%d of %d not)", bad_side, sides));
            const ShapeRef sr = shape_ref(L);
            const std::vector<const json*> shs = shapes_of(D, sr);
            size_t want = 0;
            for (const json* s : shs) want += 6 * (cut_shape_of(s).box ? 24 : 104);
            line(strfmt("  the cut shapes of its records acting here: %zu; their lines %zu numbers (the view's %zu)", shs.size(), want,
                        disp_scene_lines_.size()));
            check105(sr.kind == 1 && sr.recs == recs_a && disp_scene_lines_.size() == want, "the cut shapes of all its records in the view");
        }
        // a drawn polygon of the room in the middle of the shot (else near it) with nothing of its own in it yet
        static const int kAt[13][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-2, 0}, {2, 0}, {0, -2}, {0, 2}};
        View3D& GV = game_view3d();   // 02.12.2026 (S98): the view through the camera - the left one on Edit Mesh
        const float W = (float)GV.view_w(), H = (float)GV.view_h();
        P = PolyKey();
        const CamRules cr0 = cam_rules_of(D, recs_a);   // (S105) none of the camera's own rules on it or on its group
        for (int pass = 0; pass < 2 && !P.tq; pass++)   // (the review) one-sided as the room first: else Two-sided here shows nothing new
            for (int t = 0; t < 13 && !P.tq; t++) {
                MeshHit h;
                if (!mesh_pick(L, W * (0.5f + 0.15f * kAt[t][0]), H * (0.5f + 0.15f * kAt[t][1]), h, false, &GV) || h.tri < 0 ||
                    h.tri >= (int)disp_keys_.size() || h.tri >= (int)disp_mesh_fx_.size() || disp_mesh_fx_[h.tri].ghost ||
                    (pass == 0 && (disp_mesh_fx_[h.tri].two_sided || disp_mesh_fx_[h.tri].tex_two)))
                    continue;
                const PolyKey k = disp_keys_[h.tri];
                const PolyKey p0 = P;
                P = k;
                if (!k.tq || disp_why_text(k).rfind("drawn", 0) != 0 || !mine_cam(D, "cut").empty() || !mine_cam(D, "shot_sides").empty() ||
                    cr0.side_of(k) != 0 || cr0.hidden(k))
                    P = p0;
            }
        check98(pane_shown_ && cam_pane_ && &GV == &v3d_scene_, "the polygon picked in the camera's view on the left");   // (the review)
        if (!P.tq) {
            check(false, "a drawn polygon picked in the middle of the shot");
            finish();
            return;
        }
        a0 = look();
        say("picked " + poly_name(P) + ", camera " + std::to_string(no_a) + " as the room", a0);
        if (a0.two) line("  (it is two-sided as the room already: the Two-sided check is weaker)");
        Q = PolyKey();
        for (const auto& kv : disp_res_)
            if (!Q.tq && kv.first.tq && kv.second == R_CUT) Q = kv.first;
        q_why0 = Q.tq ? disp_why_text(Q) : std::string();
        line(Q.tq ? "a polygon of the game's own cut here: " + poly_name(Q) + " (" + q_why0 + ")"
                  : std::string("no polygon of the game's own cut here: that check skipped"));
        if (cam_b >= 0) {
            disp_look(L, cam_b);
            next(2);
        } else {
            line("no other camera of another record: that check skipped");
            view_cam_ = -1;
            next(3);
        }
        return;
    }
    if (step == 2) {
        b0 = look();
        say("camera " + std::to_string(no_b) + " as the room", b0);
        if (b0.tris == 0) {   // P not drawn there: another camera of another record where it is (else this one, the check weaker)
            const std::vector<CameraRec> cams = cams_now(L.c);
            int nb = -1;
            for (int k = cam_b + 1; k < (int)cams.size() && nb < 0; k++)
                if (k != cam_a && fixed_rec(cams[k]) && !same_cam(cams[k], cams[cam_a])) nb = k;   // (S105) another camera
            if (nb >= 0) {
                cam_b = nb;
                no_b = cams[nb].raw[2];
                disp_look(L, cam_b);
                next(2);
                return;
            }
            line("  (it is drawn in no other camera of another record: the other camera's check sees its why only)");
        }
        view_cam_ = -1;   // Modern
        next(3);
        return;
    }
    if (step == 3) {
        m0 = look();
        say("Modern as the room", m0);
        disp_look(L, cam_a);
        next(4);
        return;
    }
    if (step == 4) {
        const Look o = look();
        check(same_look(o, a0), "camera " + std::to_string(no_a) + " again: as before");
        disp_sel_ = {P};
        disp_cam_hide(E, recs_a, no_a);   // Hide (S105: on all the records of its camera)
        next(5);
        return;
    }
    if (step == 5) {
        const Look o = look();
        say("Hide", o);
        const std::vector<json> c = mine(D, "cut");
        check(o.why == "hidden in this camera: your Hide here" && o.tris == 0, "Hide: not drawn in this camera, its why");
        check(c.size() == 1 && cut_true(c[0]), "Hide: its entry of the shot in cut");
        if (Q.tq) check(disp_why_text(Q) == q_why0, "Hide: " + poly_name(Q) + " still says the game's own cut");
        {
            const std::vector<json> cc = mine_cam(D, "cut");
            bool all = cc.size() == recs_a.size();
            for (const json& x : cc) all = all && cut_true(x);
            check105(all, strfmt("Hide: its entry in each record of the camera (%zu of %zu)", cc.size(), recs_a.size()));
        }
        if (cam_a2 >= 0) {   // (S105) the same camera through another of its records: hidden there too
            disp_look(L, cam_a2);
            next(17);
            return;
        }
        disp_cam_hide(E, recs_a, no_a);   // Hide again: off
        next(6);
        return;
    }
    if (step == 17) {   // (S105) through another record of the same camera
        const Look o = look();
        say("Hide, through record " + std::to_string(disp_rec_of(L, cam_a2)) + " of the same camera", o);
        check105(o.why == "hidden in this camera: your Hide here" && o.tris == 0, "Hide: not drawn through another record of the camera either");
        disp_look(L, cam_a);
        next(18);
        return;
    }
    if (step == 18) {
        const Look o = look();
        check105(o.why == "hidden in this camera: your Hide here" && o.tris == 0, "Hide: through its record again, still hidden");
        disp_cam_hide(E, recs_a, no_a);   // Hide again: off
        next(6);
        return;
    }
    if (step == 6) {
        const Look o = look();
        say("Hide again", o);
        check(same_look(o, a0) && mine(D, "cut").empty(), "Hide again: drawn as the room, its entry gone");
        check105(mine_cam(D, "cut").empty(), "Hide again: its entries gone from all the records of the camera");
        disp_cam_side(E, recs_a, no_a);   // Two-sided
        next(7);
        return;
    }
    if (step == 7) {
        const Look o = look();
        say("Two-sided", o);
        const std::vector<json> s = mine(D, "shot_sides");
        check(o.tris > 0 && o.two == o.tris && o.one == 0, "Two-sided: drawn with its back in this camera");
        check(s.size() == 1 && sval(s[0], "side") == "two", "Two-sided: its entry of the shot in shot_sides");
        {
            const std::vector<json> ss = mine_cam(D, "shot_sides");
            bool all = ss.size() == recs_a.size();
            for (const json& x : ss) all = all && sval(x, "side") == "two";
            check105(all, strfmt("Two-sided: its entry in each record of the camera (%zu of %zu)", ss.size(), recs_a.size()));
        }
        disp_cam_side(E, recs_a, no_a);   // again: One-sided
        next(8);
        return;
    }
    if (step == 8) {
        const Look o = look();
        say("Two-sided again (One-sided)", o);
        const std::vector<json> s = mine(D, "shot_sides");
        check(o.tris > 0 && o.one == o.tris && o.two == 0 && o.tex2 == 0, "One-sided: only its front in this camera");
        check(s.size() == 1 && sval(s[0], "side") == "one", "One-sided: its entry is one");
        disp_cam_hide(E, recs_a, no_a);   // Hide over it
        next(9);
        return;
    }
    if (step == 9) {
        const Look o = look();
        say("Hide over One-sided", o);
        check(o.why == "hidden in this camera: your Hide here" && o.tris == 0, "Hide over One-sided: not drawn");
        snap_path = path_u8(dir / "studio_cam.png");   // the row lit: Hide and One-sided
        std::string err, e2;
        const fs::path out = dir / "bake_probe.json";
        const bool ok = disp_save_room(L, err, out);
        json f;
        const bool rd = ok && bake_read(out, f, e2);
        json ent;
        for (const json& x : arr_of(f, "orig_cut"))
            if (ival(x, "shot", -9) == rec_a) ent = x;
        auto has = [&](const char* k) {
            for (const json& p : arr_of(ent, k)) {
                PolyKey q;
                if (poly_from(p, q) && q == P) return true;
            }
            return false;
        };
        line(strfmt("the bake %s %s, read %s %s; orig_cut of record %d: off %s, cut %zu, keep %zu, one %zu, two %zu", ok ? "ok" : "FAILED", err.c_str(),
                    rd ? "ok" : "FAILED", e2.c_str(), rec_a, sval(ent, "off").c_str(), arr_of(ent, "cut").size(), arr_of(ent, "keep").size(),
                    arr_of(ent, "one").size(), arr_of(ent, "two").size()));
        check(rd && has("cut") && has("one") && !has("two") && !has("keep") && !sval(ent, "off").empty(),
              "the bake: the shot's entry of orig_cut has it in cut and in one, the place of its camera");
        {   // (S105) the entry of each record of the camera
            int n_ok = 0;
            for (int q : recs_a)
                for (const json& x : arr_of(f, "orig_cut")) {
                    if (ival(x, "shot", -9) != q) continue;
                    auto in_k = [&](const char* k) {
                        for (const json& p : arr_of(x, k)) {
                            PolyKey pk;
                            if (poly_from(p, pk) && pk == P) return true;
                        }
                        return false;
                    };
                    n_ok += in_k("cut") && in_k("one") && !sval(x, "off").empty();
                }
            check105(rd && n_ok == (int)recs_a.size(),
                     strfmt("the bake: the entry of each record of the camera has it in cut and in one, its place (%d of %zu)", n_ok, recs_a.size()));
        }
        const json back = rd ? bake_doc_of_file(f) : json();
        check(rd && dumps(back, "shot_sides") == dumps(D, "shot_sides") && mine(back, "cut") == mine(D, "cut"),
              "read back: shot_sides the same, its Hide in the shot the same");
        check105(rd && mine_cam(back, "cut") == mine_cam(D, "cut"), "read back: its Hide in all the records of the camera the same");
        next(15);   // the picture first (taken at the end of this frame, camera 5 still), the other camera after it
        return;
    }
    if (step == 15) {   // after studio_cam.png: the other camera (else Modern)
        if (cam_b >= 0) {
            disp_look(L, cam_b);
            next(10);
        } else {
            view_cam_ = -1;
            next(11);
        }
        return;
    }
    if (step == 10) {
        const Look o = look();
        say("camera " + std::to_string(no_b) + " now", o);
        check(same_look(o, b0), "camera " + std::to_string(no_b) + ": as before (Hide and One-sided only in camera " + std::to_string(no_a) + ")");
        view_cam_ = -1;
        next(11);
        return;
    }
    if (step == 11) {
        const Look o = look();
        say("Modern now", o);
        check(same_look(o, m0), "Modern: as before");
        disp_look(L, cam_a);
        next(12);
        return;
    }
    if (step == 12) {
        const Look o = look();
        check(o.why == "hidden in this camera: your Hide here", "camera " + std::to_string(no_a) + " again: still hidden");
        disp_cam_cut(E, recs_a, no_a, -1);   // As the room
        next(13);
        return;
    }
    if (step == 13) {
        const Look o = look();
        say("As the room", o);
        check(same_look(o, a0) && mine(D, "cut").empty() && mine(D, "shot_sides").empty(), "As the room: as before, its Hide and side here gone");
        check(D.contains("shot_sides") == incam_doc0_.contains("shot_sides"), "the doc's shot_sides only while it has one");
        check105(mine_cam(D, "cut").empty() && mine_cam(D, "shot_sides").empty(), "As the room: its entries gone from all the records of the camera");
        disp_cam_cut(E, recs_a, no_a, 0);   // Draw here although cut
        next(14);
        return;
    }
    if (step == 14) {
        const Look o = look();
        say("Draw here although cut", o);
        const std::vector<json> c = mine(D, "cut");
        check(c.size() == 1 && !cut_true(c[0]) && o.tris > 0, "Draw here although cut: its entry, drawn");
        {
            const std::vector<json> cc = mine_cam(D, "cut");
            bool all = cc.size() == recs_a.size();
            for (const json& x : cc) all = all && !cut_true(x);
            check105(all, strfmt("Draw here although cut: its entry in each record of the camera (%zu of %zu)", cc.size(), recs_a.size()));
        }
        disp_cam_cut(E, recs_a, no_a, -1);   // as the room again, then its whole group hidden here (as the Cut column of Mesh groups)
        json g = poly_json(PolyKey{P.gp, 0, -1});
        // (S105) on another record of the camera than the one looked through, when it has one: their union hides it here too
        g["shot"] = recs_a.size() > 1 ? (recs_a[0] != rec_a ? recs_a[0] : recs_a[1]) : rec_a;
        g["cut"] = true;
        D["cut"].push_back(g);
        next(16);
        return;
    }
    if (step == 16) {
        const Look o = look();
        say("its whole group hidden here", o);
        check(o.why == "hidden in this camera: its whole group's Hide here (the Cut column of Mesh groups)" && o.tris == 0,
              "its whole group hidden here: not drawn, the group's why");
        if (recs_a.size() > 1)
            check105(o.why == "hidden in this camera: its whole group's Hide here (the Cut column of Mesh groups)" && o.tris == 0,
                     "the whole group's Hide here written on another record of the camera hides it here too");
        {   // (S105) the cut shape: one for the camera - in all its records; two of them unlike - both act
            const ShapeRef r = shape_ref(L);
            json& s = shape_make(D, r);
            s["on"] = true;
            shape_spread(D, r);
            const json one = s;
            int same_n = 0;
            for (int q : recs_a) same_n += shot_shape(D, q) && *shot_shape(D, q) == one;
            check105(r.kind == 1 && r.recs == recs_a && same_n == (int)recs_a.size() && shapes_of(D, r).size() == 1,
                     strfmt("the cut shape: the same in each record of the camera (%d of %zu), one acts", same_n, recs_a.size()));
            if (recs_a.size() > 1) {
                const int q = recs_a[0] != rec_a ? recs_a[0] : recs_a[1];
                json& o2 = D["shot_cut"][std::to_string(q)]["shape"];
                o2["depth"] = ival(o2, "depth", 1000) + 500;
                ShapesTest t;
                for (const json* x : shapes_of(D, r)) t.add(cut_shape_of(x), r.eye, r.tgt);
                check105(shapes_of(D, r).size() == 2 && t.v.size() == (r.cam_ok ? 2u : 0u),
                         "another record's shape unlike it: both act (the game: its own, then the others)");
            }
        }
        finish();
    }
}

// --movecam-probe <dir> (checks, S97, 02.12.2026; --select STxxx --item display; <dir>/RoomBake - the probe's own copy of a RoomBake):
// Original of Edit Mesh through a moving camera of the room (a following one first, else a sliding, turning, holding one) - the view
// and the cut in front of it are its camera with Regina at the middle of its zones, not its record's eye and target; Play: she walks
// to and fro through its zone, the view and the cut go after her (the cut built again 10 times a second at most); its cut shape goes
// with the camera; Hide here on a polygon of the middle of the shot holds while she walks, the bake has it in the shot's orig_cut;
// W takes her over (Play off, she walks on, the cut after her); Page through: the cut in front of the room's moving camera of a shot
// of the run, after Regina where the run has her; a fixed camera as before; Modern: no cut. movecam_probe.txt in <dir> (its lines
// "S97: ... - ok / BAD"), pictures of the studio through it (studio_move.png) and in Play (studio_play.png)
void App::mcam_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(mcam_probe_);
    auto line = [&](const std::string& s) { mcam_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S97: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto check98 = [&](bool ok, const std::string& what) { line(strfmt("S98: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        cam_play_ = false;
        scr_on_ = false;
        D = mcam_doc0_;   // back as it was
        disp_sel_.clear();
        if (FILE* t = fopen(path_u8(dir / "movecam_probe.txt").c_str(), "w")) {
            fputs(mcam_log_.c_str(), t);
            fclose(t);
        }
        mcam_probe_n_ = -1000;
    };
    const int raw = ++mcam_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam_m = -1, cam_f = -1, rec_m = -1, no_m = -1, fr = 0, builds = 0, held = 0;
    static bool settle = false;
    static size_t last_vis = (size_t)-1;
    static std::string last_key;
    static float R0[3], Rp[3], C0[6], K0[6], K1[6], F0[6], yaw0 = 0, walked = 0;
    static double dt_sum = 0, dt_max = 0;
    static std::set<PolyKey> sh0;
    static PolyKey P;
    auto flat = [](const float* a, const float* b) { return hypotf(a[0] - b[0], a[2] - b[2]); };
    auto dist3 = [](const float* a, const float* b) {
        return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    };
    auto cam_dist = [&](const float* a, const float* b) { return std::max(dist3(a, b), dist3(a + 3, b + 3)); };   // eye and target
    auto view_now = [&](float v[6]) { game_view_eye(v, v + 3); };   // (S98) the camera's view: the left one on Edit Mesh
    auto free_now = [&](float v[6]) {   // (S98) the studio's own view, right of it
        v3d_.eye_mm(v);
        v3d_.target_mm(v + 3);
    };
    auto drawn = [&]() {   // P's triangles in the view
        int n = 0;
        for (size_t i = 0; i < disp_keys_.size() && i < disp_mesh_fx_.size(); i++) n += disp_keys_[i] == P && !disp_mesh_fx_[i].ghost ? 1 : 0;
        return n;
    };
    auto shaped = [&]() {   // the polygons the cut shape cuts now
        std::set<PolyKey> s;
        for (const auto& kv : disp_res_)
            if (kv.second == R_SHAPE) s.insert(kv.first);
        return s;
    };
    auto fmt6 = [](const float* v) { return strfmt("%.0f %.0f %.0f -> %.0f %.0f %.0f", v[0], v[1], v[2], v[3], v[4], v[5]); };
    auto walk_on = [&]() {   // her path (mm) since the last call
        walked += flat(cams_reg_, Rp);
        memcpy(Rp, cams_reg_, sizeof Rp);
    };
    auto next = [&](int s, int w, bool st) {
        step = s;
        wait = w;
        settle = st;
        same = settle_n = 0;
        last_vis = (size_t)-1;
    };
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        mcam_doc0_ = D;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        const std::vector<GameCam> views = game_cams(L.c);
        std::string names;
        for (const GameCam& g : views)
            names += (names.empty() ? "" : "; ") + game_cam_name(g, true) + strfmt(" [record index %d]", g.recs.empty() ? -1 : g.recs[0]) +
                     (g.ok ? "" : " (none to look through)");
        line(strfmt("%zu cameras of the game: %s", views.size(), names.c_str()));
        {   // (the review) Play's line: of each moving view the longest of all its zones' lines; none for one too small to walk
            const std::vector<CameraRec> cs = cams_now(L.c);
            int multi = 0, tiny = 0, bad = 0;
            std::string ex;
            for (const GameCam& g : views) {
                if (!g.ok || g.kind == CAMK_FIXED || g.recs.empty()) continue;
                float best = 0, first = 0;
                for (size_t i = 0; i < g.recs.size(); i++) {
                    const uint8_t* p = cs[(size_t)g.recs[i]].raw;
                    auto x = [&](int a) { return (float)s16(p + 4 + a * 4); };
                    auto z = [&](int a) { return (float)s16(p + 6 + a * 4); };
                    const float la = hypotf((x(2) + x(3) - x(0) - x(1)) / 2, (z(2) + z(3) - z(0) - z(1)) / 2);
                    const float lb = hypotf((x(3) + x(0) - x(1) - x(2)) / 2, (z(3) + z(0) - z(1) - z(2)) / 2);
                    best = std::max({best, la, lb});
                    if (i == 0) first = std::max(la, lb);
                }
                float u0[2], u1[2];
                const bool can = cam_play_line(L.c, g.recs[0], u0, u1);
                const float len = can ? hypotf(u1[0] - u0[0], u1[1] - u0[1]) : 0;
                tiny += can ? 0 : 1;
                bad += (can ? fabsf(len - best) > 0.5f : best >= 200) ? 1 : 0;
                if (g.recs.size() > 1 && multi++ == 0)
                    ex = strfmt(" (%s: %zu zones, the line %.0f mm, its first zone's %.0f)", game_cam_name(g, false).c_str(), g.recs.size(), len, first);
            }
            line(strfmt("Play's lines: %d moving camera(s) of 2 zones or more%s; %d too small to walk (Play off)", multi, ex.c_str(), tiny));
            check(bad == 0, "Play's line: the longest of all the zones of its camera, none for one too small to walk");
        }
        static const int kPref[4] = {CAMK_FOLLOW, CAMK_RAIL, CAMK_TURN, CAMK_HOLD};
        for (int k = 0; k < 4 && cam_m < 0; k++)
            for (const GameCam& g : views)
                if (cam_m < 0 && g.ok && g.kind == kPref[k] && !g.recs.empty()) cam_m = g.recs[0];
        for (const GameCam& g : views)
            if (cam_f < 0 && g.ok && g.kind == CAMK_FIXED && !g.recs.empty()) cam_f = g.recs[0];
        if (cam_m < 0) {
            check(false, "a moving camera of the room to look through");
            finish();
            return;
        }
        disp_look(L, cam_m);
        next(1, 8, true);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    if (settle) {   // the drawn set the same 20 frames (30 the first time; the game's export, its calculation's answer)
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
        settle = false;
    }
    if (step == 1) {
        line(strfmt("room ST%s settled on frame %d: drawn %zu of %zu, the export %s, the calculation %s", disp_.st.c_str(), raw, disp_vis_.size(),
                    disp_all_.size(), disp_.ex.ok ? "read" : "none", calc_ans_ ? "answered" : "none"));
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cam_m >= (int)cams.size() || disp_mode_ != 0 || view_cam_ != cam_m || disp_shot_ != cam_m) {
            check(false, strfmt("Original through the moving camera (record index %d; the view's %d, the shot %d, mode %d)", cam_m, view_cam_,
                                disp_shot_, disp_mode_));
            finish();
            return;
        }
        rec_m = disp_rec_of(L, cam_m);
        no_m = cams[cam_m].raw[2];
        const uint8_t* p = cams[cam_m].raw;
        const float rc[6] = {(float)s16(p + 52), (float)s16(p + 54), (float)s16(p + 56), (float)s16(p + 44), (float)s16(p + 46), (float)s16(p + 48)};
        float want[6] = {0, 0, 0, 0, 0, 0}, at[3] = {0, 0, 0}, v[6];
        const bool ok = room_cam_at(L.c, cam_m, nullptr, want, want + 3, at);
        view_now(v);
        line(strfmt("Original through camera %d (record %d, kind %d): Regina at %.0f %.0f %.0f, the camera there %s; its record's eye and "
                    "target %s (%.0f mm off)",
                    no_m, rec_m, cam_kind(p), at[0], at[1], at[2], fmt6(want).c_str(), fmt6(rc).c_str(), cam_dist(want, rc)));
        check(ok && cam_dist(v, want) < 2, "the view: the camera with Regina at the middle of its zones");
        check(view_cam_reg_on_ && dist3(view_cam_reg_, at) < 1, "her mark there");
        check(disp_cut_ok_ && disp_cut_of_ == cam_m && cam_dist(disp_cut_e_, want) < 1,
              strfmt("the cut in front of it: that camera, not its record's eye and target (%s)", disp_cut_ok_ ? fmt6(disp_cut_e_).c_str() : "none"));
        // 02.12.2026 (S98): the camera's view left of the studio's, which stays where it was
        free_now(F0);
        check98(pane_shown_ && cam_pane_, "the camera's view on the left of the studio's view");
        // a drawn polygon of the room in the middle of the shot (else near it): Hide here on it later
        static const int kAt[9][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        View3D& GV = game_view3d();   // (S98) the left one
        const float W = (float)GV.view_w(), H = (float)GV.view_h();
        P = PolyKey();
        for (int t = 0; t < 9 && !P.tq; t++) {
            MeshHit h;
            if (!mesh_pick(L, W * (0.5f + 0.2f * kAt[t][0]), H * (0.5f + 0.2f * kAt[t][1]), h, false, &GV) || h.tri < 0 ||
                h.tri >= (int)disp_keys_.size() || h.tri >= (int)disp_mesh_fx_.size() || disp_mesh_fx_[h.tri].ghost)
                continue;
            const PolyKey k = disp_keys_[h.tri];
            if (k.tq && disp_why_text(k).rfind("drawn", 0) == 0) P = k;
        }
        line(P.tq ? "picked " + poly_name(P) + " in the middle of the shot (" + disp_why_text(P) + ")"
                  : std::string("no drawn polygon in the middle of the shot: the Hide here checks skipped"));
        snap_path = path_u8(dir / "studio_move.png");
        next(2, 2, false);
        return;
    }
    if (step == 2) {   // Play
        cam_play_set(L, cam_m, true);
        fr = builds = 0;
        dt_sum = dt_max = 0;
        walked = 0;
        last_key = disp_key_;
        next(3, 0, false);
        return;
    }
    if (step == 3) {   // a second of it
        fr++;
        if (disp_key_ != last_key) {
            builds++;
            last_key = disp_key_;
        }
        if (fr < 3) return;
        if (fr == 3) {   // she is on her way: from here
            memcpy(R0, cams_reg_, sizeof R0);
            memcpy(Rp, cams_reg_, sizeof Rp);
            memcpy(C0, cams_reg_cam_, sizeof C0);
            memcpy(K0, disp_cut_e_, sizeof K0);
            dt_sum = dt_max = 0;
            builds = 0;
            walked = 0;
            return;
        }
        dt_sum += io.DeltaTime;
        dt_max = std::max(dt_max, (double)io.DeltaTime);
        walk_on();
        if (dt_sum < 1.0 && fr < 20000) return;
        float v[6];
        view_now(v);
        const double want = 54.0 * 30.0 * dt_sum;   // her pace (frames longer than 0.1 s: less)
        line(strfmt("Play %.2f s, %d frames (%.1f ms a frame on average, %.1f at most): she walked %.0f mm (%.0f at her pace) from %.0f %.0f %.0f "
                    "to %.0f %.0f %.0f; the camera %s; the cut built again %d times (%.1f a second)",
                    dt_sum, fr - 3, 1000 * dt_sum / std::max(1, fr - 3), 1000 * dt_max, walked, want, R0[0], R0[1], R0[2], cams_reg_[0], cams_reg_[1],
                    cams_reg_[2], fmt6(cams_reg_cam_).c_str(), builds, builds / std::max(0.001, dt_sum)));
        line(strfmt("  her model: %s (motion %d)", cams_fig_shown_ ? "shown" : "the marker", cams_fig_m_));
        check(cam_play_ && cam_play_rec_ == cam_m && view_cam_ == cam_m && view_walk_ && cams_reg_f_ == L.c.file, "Play: on, through the same camera, she walks");
        {
            float u0[2], u1[2], off = 1e9f;
            if (cam_play_line(L.c, cam_m, u0, u1)) {
                const float lx = u1[0] - u0[0], lz = u1[1] - u0[1];
                off = fabsf((cams_reg_[0] - u0[0]) * lz - (cams_reg_[2] - u0[1]) * lx) / std::max(1.0f, hypotf(lx, lz));
            }
            check(off < 2, strfmt("Play: she walks the line of its zones (%.1f mm off it)", off));
        }
        check(walked > 0.6 * want && walked < 1.1 * want, "Play: she walks at her pace");
        check(cam_dist(cams_reg_cam_, C0) > 50 && cam_dist(v, cams_reg_cam_) < 2,
              strfmt("Play: the camera goes after her (%.0f mm), the view through it", cam_dist(cams_reg_cam_, C0)));
        check(disp_cut_ok_ && disp_cut_of_ == cam_m && cam_dist(disp_cut_e_, K0) > 20 && cam_dist(disp_cut_e_, cams_reg_cam_) < 400,
              strfmt("Play: the cut in front of the camera goes with it (%.0f mm behind it)", cam_dist(disp_cut_e_, cams_reg_cam_)));
        check(builds >= 2 && builds <= 12.5 * dt_sum + 1, "Play: the cut built again 10 times a second at most");
        check(unsaved_rooms() == 0 && D == mcam_doc0_, "Play: the room not changed (nothing to save)");
        {
            float f[6];
            free_now(f);
            check98(pane_shown_ && cam_dist(f, F0) < 0.5f, strfmt("Play: the camera's view on the left goes after her, the studio's stays (%.1f mm)", cam_dist(f, F0)));
        }
        snap_path = path_u8(dir / "studio_play.png");
        // a cut shape of the camera as its Cut shape box makes one, past her: the floor about her in it
        const ShapeRef r = shape_ref(L);
        json& s = shape_make(D, r);
        s["depth"] = (int)std::lround((dist3(r.eye, r.tgt) + 3000) / 50) * 50;
        s["width"] = 3000;
        s["height"] = 3000;
        shape_spread(D, r);   // 06.12.2026 (S105): all the records of its camera
        next(4, 12, false);
        return;
    }
    if (step == 4) {
        const ShapeRef r = shape_ref(L);
        const float re[6] = {r.eye[0], r.eye[1], r.eye[2], r.tgt[0], r.tgt[1], r.tgt[2]};
        const json* sj = shape_get(D, r);
        sh0 = shaped();
        memcpy(K1, disp_cut_e_, sizeof K1);
        line(strfmt("the cut shape of camera %d: a box %d mm deep, it cuts %zu polygons now", no_m, sj ? ival(*sj, "depth", 0) : -1, sh0.size()));
        check(r.kind == 1 && r.rec == rec_m && disp_cut_ok_ && cam_dist(re, disp_cut_e_) < 0.5f, "the cut shape: of that camera, where the cut has it now");
        check(!sh0.empty(), "the cut shape cuts");
        dt_sum = 0;
        next(5, 0, false);
        return;
    }
    if (step == 5) {   // 0.6 s on
        dt_sum += io.DeltaTime;
        if (dt_sum < 0.6) return;
        const std::set<PolyKey> sh1 = shaped();
        size_t nw = 0;
        for (const PolyKey& k : sh1) nw += sh0.count(k) ? 0 : 1;
        const float moved = cam_dist(disp_cut_e_, K1);
        line(strfmt("0.6 s on: the camera %.0f mm on, the shape cuts %zu polygons (%zu of them new)", moved, sh1.size(), nw));
        if (moved > 100) check(sh1 != sh0, "the cut shape goes with the camera: it cuts other polygons");
        else line("  (the camera came back near where it was: that check skipped)");
        for (int q : cam_recs(L, cam_m)) {   // (S105) the shape of all the records of its camera off
            const std::string rk = std::to_string(q);
            if (D.contains("shot_cut") && D["shot_cut"].is_object() && D["shot_cut"].contains(rk) && D["shot_cut"][rk].is_object())
                D["shot_cut"][rk].erase("shape");
        }
        if (P.tq) {
            disp_sel_ = {P};
            disp_cam_hide(E, cam_recs(L, cam_m), no_m);   // Hide here
        }
        dt_sum = 0;
        next(6, 0, false);
        return;
    }
    if (step == 6) {   // 0.3 s on
        dt_sum += io.DeltaTime;
        if (dt_sum < 0.3) return;
        if (P.tq) {
            const std::string why = disp_why_text(P);
            line("Hide here on " + poly_name(P) + ": " + why + strfmt("; its triangles drawn %d", drawn()));
            check(why == "hidden in this camera: your Hide here" && drawn() == 0, "Hide here in Play: not drawn, its why");
        }
        memcpy(Rp, cams_reg_, sizeof Rp);
        walked = 0;
        dt_sum = 0;
        next(7, 0, false);
        return;
    }
    if (step == 7) {   // 0.6 s on: still hidden; the bake
        dt_sum += io.DeltaTime;
        walk_on();
        if (dt_sum < 0.6) return;
        if (P.tq) {
            check(disp_why_text(P) == "hidden in this camera: your Hide here" && drawn() == 0 && walked > 200,
                  strfmt("Hide here holds as the camera goes after her (she walked %.0f mm)", walked));
            std::string err, e2;
            const fs::path out = dir / "bake_probe.json";
            const bool ok = disp_save_room(L, err, out);
            json f;
            const bool rd = ok && bake_read(out, f, e2);
            json ent;
            for (const json& x : arr_of(f, "orig_cut"))
                if (ival(x, "shot", -9) == rec_m) ent = x;
            bool has = false;
            for (const json& q : arr_of(ent, "cut")) {
                PolyKey k;
                if (poly_from(q, k) && k == P) has = true;
            }
            line(strfmt("the bake %s %s, read %s %s; orig_cut of record %d: off %s, cut %zu", ok ? "ok" : "FAILED", err.c_str(), rd ? "ok" : "FAILED",
                        e2.c_str(), rec_m, sval(ent, "off").c_str(), arr_of(ent, "cut").size()));
            check(rd && has && !sval(ent, "off").empty(), "the bake: the shot's entry of orig_cut has it in cut, the place of its camera");
        }
        io.AddKeyEvent(ImGuiKey_W, true);   // W: she is the keys' from where Play left her
        next(8, 2, false);
        return;
    }
    if (step == 8) {   // W down: her way toward the farthest middle of its zone's sides (she walks on inside it)
        check(!cam_play_, "W: Play stops");
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cam_m < (int)cams.size()) {
            const uint8_t* p = cams[cam_m].raw;
            float best = -1;
            for (int k = 0; k < 4; k++) {
                const int j = (k + 1) & 3;
                const float mx = (s16(p + 4 + k * 4) + s16(p + 4 + j * 4)) / 2.0f, mz = (s16(p + 6 + k * 4) + s16(p + 6 + j * 4)) / 2.0f;
                const float d = hypotf(mx - cams_reg_[0], mz - cams_reg_[2]);
                if (d > best) {
                    best = d;
                    yaw0 = atan2f(mx - cams_reg_[0], mz - cams_reg_[2]);
                }
            }
        }
        cams_reg_yaw_ = yaw0;
        memcpy(R0, cams_reg_, sizeof R0);
        dt_sum = 0;
        next(9, 0, false);
        return;
    }
    if (step == 9) {   // W held 0.3 s
        dt_sum += io.DeltaTime;
        if (dt_sum < 0.3) return;
        io.AddKeyEvent(ImGuiKey_W, false);
        next(10, 3, false);
        return;
    }
    if (step == 10) {
        const float d = flat(cams_reg_, R0);
        const float along = d > 0 ? ((cams_reg_[0] - R0[0]) * sinf(yaw0) + (cams_reg_[2] - R0[2]) * cosf(yaw0)) / d : 0.0f;
        line(strfmt("W 0.3 s: she went %.0f mm (along her way %.2f) to %.0f %.0f %.0f; the view through record index %d (%s), the cut in front of %d (%s)",
                    d, along, cams_reg_[0], cams_reg_[1], cams_reg_[2], view_cam_, fmt6(cams_reg_cam_).c_str(), disp_cut_of_,
                    disp_cut_ok_ ? fmt6(disp_cut_e_).c_str() : "none"));
        check(!cam_play_ && view_walk_ && d > 20 && along > 0.9f, "W: she walks on from where Play left her, Play stays off");
        check(disp_cut_ok_ && disp_cut_of_ == view_cam_ && view_cam_ == cams_reg_cam_rec_ && cam_dist(disp_cut_e_, cams_reg_cam_) < 1,
              "W: the cut in front of her camera where she stopped");
        {
            float f[6], v[6];
            free_now(f);
            view_now(v);
            check98(cam_dist(f, F0) < 0.5f && cam_dist(v, cams_reg_cam_) < 2, "W: the camera's view on the left after her, the studio's stays");
        }
        disp_look(L, cam_m);   // Page through from its camera
        scr_on_ = true;
        scr_play_ = false;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_set_only_ = false;
        scr_.sig.clear();
        held = 0;
        next(11, 8, false);
        return;
    }
    if (step == 11) {   // the run; a shot of it through a moving camera of the room
        if (!(scr_.tl && scr_.f == L.c.file) && ++held < 1800) return;
        const std::vector<CameraRec> cams = cams_now(L.c);
        int s = -1;
        for (int i = 0; i < (int)scr_.shots.size() && s < 0; i++) {
            const int r = scr_.shots[i].rec;
            if (!scr_.shots[i].scripted && r >= 0 && r < (int)cams.size() && cam_kind(cams[r].raw) != CAMK_FIXED && cam_kind(cams[r].raw) != CAMK_NONE)
                s = i;
        }
        line(strfmt("Page through: the run %s, %zu shots; a shot through a moving camera of the room: %d", scr_.tl ? "made" : "NONE", scr_.shots.size(), s));
        if (s >= 0) scr_tick_ = scr_.shots[s].from;
        next(12, 8, true);
        return;
    }
    if (step == 12) {
        const VmState* st = scr_state(scr_tick_);
        const int s = scr_shot_of(scr_tick_);
        const int sr = s >= 0 ? scr_.shots[s].rec : -1;
        const bool scripted = s >= 0 && scr_.shots[s].scripted;
        const std::vector<CameraRec> cams = cams_now(L.c);
        const int k = sr >= 0 && sr < (int)cams.size() ? cam_kind(cams[sr].raw) : (int)CAMK_NONE;
        const VmActor* her = st && st->act[10].live ? &st->act[10] : nullptr;
        line(strfmt("Page through at tick %d: shot %d of record index %d (%s, kind %d); Regina %s; mode %d", scr_tick_, s, sr,
                    scripted ? "the script's camera" : "the room's", k,
                    her ? strfmt("at %.0f %.0f %.0f", her->pos[0], her->pos[1], her->pos[2]).c_str() : "not there", disp_mode_));
        float e[6];
        if (st && s >= 0 && !scripted && k != CAMK_NONE && k != CAMK_FIXED && scr_room_cam(L, *st, e, e + 3)) {
            const float rc[6] = {st->cam.eye[0], st->cam.eye[1], st->cam.eye[2], st->cam.target[0], st->cam.target[1], st->cam.target[2]};
            line(strfmt("  the room's camera after her: %s (the run's own %s, %.0f mm off)", fmt6(e).c_str(), fmt6(rc).c_str(), cam_dist(e, rc)));
            check(disp_cut_cam(L) == sr && disp_cut_ok_ && disp_cut_of_ == sr && cam_dist(disp_cut_e_, e) < 1,
                  "Page through: the cut in front of the room's moving camera of the shot, after Regina where the run has her");
        } else
            line("  no shot of the run through a moving camera of the room: that check skipped");
        scr_on_ = false;
        if (cam_f >= 0) {
            disp_look(L, cam_f);
            next(13, 8, true);
        } else {
            line("no fixed camera in the room: that check skipped");
            view_cam_ = -1;   // Modern
            next(14, 8, true);
        }
        return;
    }
    if (step == 13) {   // a fixed camera as before
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cam_f < (int)cams.size()) {
            const uint8_t* p = cams[cam_f].raw;
            const float rc[6] = {(float)s16(p + 52), (float)s16(p + 54), (float)s16(p + 56), (float)s16(p + 44), (float)s16(p + 46), (float)s16(p + 48)};
            float v[6];
            view_now(v);
            check(view_cam_ == cam_f && !view_cam_reg_on_ && cam_dist(v, rc) < 2 && disp_cut_ok_ && disp_cut_of_ == cam_f && cam_dist(disp_cut_e_, rc) < 0.5f,
                  strfmt("a fixed camera (camera %d): the view and the cut its record's eye and target, as before", (int)p[2]));
        }
        view_cam_ = -1;   // Modern
        next(14, 8, true);
        return;
    }
    if (step == 14) {
        check(disp_mode_ == 1 && !disp_cut_ok_ && !cam_play_, "Modern: no cut in front of a camera, no Play");
        finish();
    }
}

// 02.12.2026 (S98, the player: "I would like to pick a camera, and on the left the view from the camera, on the right the studio's
// view, in which I pick the polygons"): --camsplit-probe <dir> (checks; --select STxxx --item display): Modern - the studio's view
// alone; Original through a camera of the panel's list - its view on the left (one-sided there as the game, baked or not - S106), the studio's own
// on the right where it was; a drag there turns it alone, Fit too; a double click there picks the whole group (its release not one
// polygon of it), a click one; In camera N's Hide on it - of that camera, drawn in neither view; a drag in the view on the left turns
// it alone; Page through - the run's camera on the left again, the studio's stays, W walks no one; Modern - the studio's view
// alone, where it was; camsplit_probe.txt and the shots in <dir>; the room's doc as it was after
void App::csplit_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(csplit_probe_);
    auto line = [&](const std::string& s) { csplit_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S98: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        scr_on_ = false;
        D = csplit_doc0_;   // back as it was
        disp_sel_.clear();
        disp_twins_.clear();
        if (FILE* t = fopen(path_u8(dir / "camsplit_probe.txt").c_str(), "w")) {
            fputs(csplit_log_.c_str(), t);
            fclose(t);
        }
        csplit_probe_n_ = -1000;
    };
    const int raw = ++csplit_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam = -1, held = 0, mf = 0;
    static bool settle = false;
    static size_t last_vis = (size_t)-1;
    static float F0[6], F1[6], P0[6], R0[3], px = -1, py = -1;
    static double dt_sum = 0;
    static PolyKey P;
    auto dist3 = [](const float* a, const float* b) {
        return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    };
    auto cam_dist = [&](const float* a, const float* b) { return std::max(dist3(a, b), dist3(a + 3, b + 3)); };   // eye and target
    auto free_now = [&](float v[6]) {   // the studio's own view (the right one)
        v3d_.eye_mm(v);
        v3d_.target_mm(v + 3);
    };
    auto drawn = [&]() {   // P's triangles in the views (one mesh)
        int n = 0;
        for (size_t i = 0; i < disp_keys_.size() && i < disp_mesh_fx_.size(); i++) n += disp_keys_[i] == P && !disp_mesh_fx_[i].ghost ? 1 : 0;
        return n;
    };
    auto fmt6 = [](const float* v) { return strfmt("%.0f %.0f %.0f -> %.0f %.0f %.0f", v[0], v[1], v[2], v[3], v[4], v[5]); };
    auto next = [&](int s, int w, bool st) {
        step = s;
        wait = w;
        settle = st;
        same = settle_n = 0;
        mf = 0;
        dt_sum = 0;
        last_vis = (size_t)-1;
    };
    // (S99) a point of the studio's view clear of the picked camera's eye and target there (their handles: a press takes them)
    auto clear_of_cam = [&](float x, float y) {
        const int cf = disp_cam_first(L);
        const std::vector<CameraRec> cs = cams_now(L.c);
        if (cf < 0 || cf >= (int)cs.size()) return true;
        for (int off : {52, 44}) {
            float sx, sy;
            const uint8_t* p = cs[cf].raw + off;
            if (v3d_.project((float)s16(p), (float)s16(p + 2), (float)s16(p + 4), sx, sy) && hypotf(sx - x, sy - y) < 28) return false;
        }
        return true;
    };
    const float ix = g_disp_img[0], iy = g_disp_img[1], mx = v3d_.view_w() / 2.0f, my = v3d_.view_h() / 2.0f;
    static float d0[2] = {0, 0};   // (S99) step 3's drag from the middle, clear of the camera's handles
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        csplit_doc0_ = D;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_twins_.clear();
        disp_gsel_ = 0;
        scr_on_ = false;
        const std::vector<GameCam> views = game_cams(L.c);
        std::string names;
        for (const GameCam& g : views) {
            names += (names.empty() ? "" : "; ") + game_cam_name(g, true) + strfmt(" [record index %d]", g.recs.empty() ? -1 : g.recs[0]) +
                     (g.ok ? "" : " (none to look through)");
            if (cam < 0 && g.ok && !g.recs.empty()) cam = g.recs[0];
        }
        line(strfmt("%zu cameras of the game: %s", views.size(), names.c_str()));
        if (cam < 0) {
            check(false, "a camera of the room to look through");
            finish();
            return;
        }
        view_cam_ = -1;   // Modern first
        next(1, 8, true);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    if (settle) {   // the drawn set the same 20 frames (30 the first time; the game's export, its calculation's answer)
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
        settle = false;
    }
    if (step == 1) {
        line(strfmt("room ST%s settled on frame %d in Modern: drawn %zu of %zu; the studio's view at (%.0f %.0f), %d x %d", disp_.st.c_str(), raw,
                    disp_vis_.size(), disp_all_.size(), ix, iy, v3d_.view_w(), v3d_.view_h()));
        check(disp_mode_ == 1 && view_cam_ < 0 && !pane_shown_, "Modern: the studio's view alone");
        free_now(F0);
        disp_look(L, cam);   // as the panel's list does
        next(2, 8, true);
        return;
    }
    if (step == 2) {
        const std::vector<CameraRec> cams = cams_now(L.c);
        const int k = cam < (int)cams.size() ? cam_kind(cams[cam].raw) : (int)CAMK_NONE;
        float want[6] = {0, 0, 0, 0, 0, 0}, f[6], s[6] = {0, 0, 0, 0, 0, 0};
        const bool ok = disp_cam_now(L, cam, want, want + 3);
        free_now(f);
        if (v3d_scene_ok_) {
            v3d_scene_.eye_mm(s);
            v3d_scene_.target_mm(s + 3);
        }
        line(strfmt("Original through camera %d (record index %d, kind %d): the camera %s; the left view %s; the studio's view %s (was %s)",
                    cam < (int)cams.size() ? (int)cams[cam].raw[2] : -1, cam, k, fmt6(want).c_str(), fmt6(s).c_str(), fmt6(f).c_str(), fmt6(F0).c_str()));
        check(disp_mode_ == 0 && view_cam_ == cam && disp_shot_ == cam, "the panel's list: Original through the camera picked");
        check(cam_pane_ && pane_shown_ && pane_cam_ok_ && ok && cam_dist(pane_cam_, want) < 1 && &game_view3d() == &v3d_scene_ && dist3(s, want) < 2,
              "the camera's view on the left: that camera");
        check(cam_dist(f, F0) < 0.5f, "the studio's view on the right: where it was (the camera picked does not move it)");
        // 06.12.2026 (S106): one-sided on the left, baked or not (the game in Original since 06.12: every texture, only the Studio's
        // marks keep a back; S103's backs of Modern under the bake gone); the near plane on the left the game's, H/2 of the shot
        check(!v3d_.gamecam_cull && v3d_scene_.gamecam_cull && v3d_scene_.near_mm > 0 && v3d_.near_mm == 0,
              "the view on the left one-sided as the game in Original (baked or not), the game's near plane there (the studio's view "
              "as in Modern, its own near plane)");
        check(disp_cut_ok_ && disp_cut_of_ == cam && cam_dist(disp_cut_e_, want) < 1, "the cut in front of the camera on the left");
        memcpy(P0, pane_cam_, sizeof P0);
        snap_path = path_u8(dir / "camsplit_1_original.png");
        next(3, 2, false);
        return;
    }
    if (step == 3) {   // a drag of the left button in the studio's view (from anywhere: it turns, 07.11)
        if (mf == 0) {
            d0[0] = clear_of_cam(mx, my) ? mx : mx - 90;
            d0[1] = my;
            io.AddMousePosEvent(ix + d0[0], iy + d0[1]);
        }
        if (mf == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 6) io.AddMousePosEvent(ix + d0[0] + 90, iy + d0[1] + 70);
        if (mf == 9) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 12) return;
        float f[6];
        free_now(f);
        line(strfmt("a drag in the studio's view: its eye and target %.0f mm off where they were; Original %d, the camera record index %d, picked %zu",
                    cam_dist(f, F0), disp_mode_ == 0 ? 1 : 0, view_cam_, disp_sel_.size()));
        check(cam_dist(f, F0) > 100 && disp_mode_ == 0 && view_cam_ == cam && pane_shown_ && cam_dist(pane_cam_, P0) < 0.5f && disp_sel_.empty(),
              "a drag in the studio's view turns it alone: Original through the camera and its view on the left stay");
        disp_sel_.clear();
        disp_twins_.clear();
        view_fit(L.c);   // F
        next(4, 4, false);
        return;
    }
    if (step == 4) {
        free_now(F1);
        check(disp_mode_ == 0 && view_cam_ == cam && pane_shown_ && cam_dist(pane_cam_, P0) < 0.5f,
              "Fit (F) in the studio's view: Original through the camera and its view on the left stay");
        line("  Fit: the studio's view " + fmt6(F1));
        // a drawn polygon of the room near the middle of the studio's view (clear of its corners' buttons): a click there
        static const float kOff[5] = {0, -0.1f, 0.1f, -0.2f, 0.2f};
        const float W = (float)v3d_.view_w(), H = (float)v3d_.view_h();
        P = PolyKey();
        for (int a = 0; a < 5 && !P.tq; a++)
            for (int b = 0; b < 5 && !P.tq; b++) {
                const float x = W * (0.5f + kOff[b]), y = H * (0.5f + kOff[a]);
                MeshHit h;
                if (!clear_of_cam(x, y) || !mesh_pick(L, x, y, h, false, &v3d_) || h.tri < 0 || h.tri >= (int)disp_keys_.size() ||
                    h.tri >= (int)disp_mesh_fx_.size() || disp_mesh_fx_[h.tri].ghost)
                    continue;
                const PolyKey q = disp_keys_[h.tri];
                if (q.tq && disp_why_text(q).rfind("drawn", 0) == 0) {
                    P = q;
                    px = x;
                    py = y;
                }
            }
        if (!P.tq) {
            line("no drawn polygon near the middle of the studio's view: the clicks and Hide checks skipped");
            next(8, 0, false);
            return;
        }
        line(strfmt("  in the studio's view at (%.0f %.0f): %s (%s)", px, py, poly_name(P).c_str(), disp_why_text(P).c_str()));
        io.AddMousePosEvent(ix + px, iy + py);
        next(5, 0, false);
        return;
    }
    if (step == 5) {   // a double click there 0.6 s after the drag: its whole object (S185; it was its group); its release picks no one polygon of it -
                       // the view on the left, drawn first, let the double click go and the release picked the one under the mouse
        dt_sum += io.DeltaTime;
        if (mf == 0 && dt_sum < 0.6) return;
        if (mf == 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 6) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 10) return;
        const std::set<PolyKey> grp = disp_object_of({P});   // its object, as the double click picks it
        line(strfmt("a double click in the studio's view on %s: picked %zu, its object %zu", poly_name(P).c_str(), disp_sel_.size(), grp.size()));
        check(disp_sel_ == grp && disp_gsel_ == P.gp && disp_mode_ == 0 && view_cam_ == cam && pane_shown_,
              grp.size() > 1 ? "a double click in the studio's view picks its whole object, its release no one polygon of it"
                             : "a double click in the studio's view picks its object (of one polygon here)");
        snap_path = path_u8(dir / "camsplit_1b_group.png");
        next(6, 2, false);
        return;
    }
    if (step == 6) {   // a click there 0.6 s after the double click (not a third click of it); (S99) the pick dropped first - the picked
                       // group's arrows stand at its middle, maybe under the mouse (S98's run: the press took them, no pick)
        dt_sum += io.DeltaTime;
        if (mf == 0 && dt_sum < 0.6) return;
        if (mf == 0) {
            disp_sel_.clear();
            disp_twins_.clear();
        }
        if (mf == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 8) return;
        std::set<PolyKey> want{P};   // it and the ones at its place (a click picks them together)
        want.insert(disp_twins_.begin(), disp_twins_.end());
        line(strfmt("a click in the studio's view on %s: picked %zu (%s; at its place %zu)", poly_name(P).c_str(), disp_sel_.size(),
                    disp_sel_.count(P) ? "it among them" : "NOT it", disp_twins_.size()));
        check(disp_sel_ == want && disp_mode_ == 0 && view_cam_ == cam && pane_shown_,
              "a click in the studio's view picks it (and the ones at its place): Original through the camera stays");
        // In camera N's Hide, as its button: the camera of the cut - the one on the left
        const int cc = disp_cut_cam(L);
        const std::vector<CameraRec> cams = cams_now(L.c);
        check(cc == cam, "In camera N: the camera picked in the panel's list");
        if (cc >= 0 && cc < (int)cams.size()) disp_cam_hide(E, cam_recs(L, cc), cams[cc].raw[2]);
        next(7, 2, true);
        return;
    }
    if (step == 7) {
        const std::string why = disp_why_text(P);
        const int rec = disp_rec_of(L, cam);
        const bool marked = shot_hidden_of(D, cam_recs(L, cam), std::set<PolyKey>{P}).count(P) == 1;
        line(strfmt("In camera N's Hide on %s: %s; its triangles drawn %d; the mark of the shot (record %d) %s; the left view's mesh %s", poly_name(P).c_str(),
                    why.c_str(), drawn(), rec, marked ? "there" : "NONE", scr_mesh_key_ == disp_key_ ? "the right one's" : "OLD"));
        check(marked && why == "hidden in this camera: your Hide here", "In camera N's Hide: the mark of that camera's shot");
        check(drawn() == 0 && pane_shown_ && scr_mesh_key_ == disp_key_, "In camera N's Hide: drawn in neither view (the left one's mesh is the right one's)");
        snap_path = path_u8(dir / "camsplit_2_hide.png");
        next(8, 2, false);
        return;
    }
    if (step == 8) {   // a drag of the left button in the view on the left: it turns alone (until Game camera, O, another camera, Page through)
        const float sx = g_scene_img[0] + g_scene_img[2] / 2, sy = g_scene_img[1] + g_scene_img[3] / 2;
        if (mf == 0) {
            free_now(F1);
            io.AddMousePosEvent(sx, sy);
        }
        if (mf == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 6) io.AddMousePosEvent(sx + 80, sy + 50);
        if (mf == 9) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 12) return;
        float s[6] = {0, 0, 0, 0, 0, 0}, f[6];
        if (v3d_scene_ok_) {
            v3d_scene_.eye_mm(s);
            v3d_scene_.target_mm(s + 3);
        }
        free_now(f);
        line(strfmt("a drag in the view on the left: its eye and target %.0f mm off the camera's, turned %d; the studio's view %.1f mm off; Original %d",
                    cam_dist(s, pane_cam_), (int)scene_free_, cam_dist(f, F1), disp_mode_ == 0 ? 1 : 0));
        check(scene_free_ && cam_dist(s, pane_cam_) > 100 && disp_mode_ == 0 && view_cam_ == cam && cam_dist(f, F1) < 0.5f,
              "a drag in the view on the left turns it alone: Original through the camera and the studio's view stay");
        snap_path = path_u8(dir / "camsplit_2b_left_turned.png");
        next(9, 2, false);
        return;
    }
    if (step == 9) {   // Page through
        free_now(F1);
        memcpy(R0, cams_reg_, sizeof R0);
        scr_on_ = true;
        scr_play_ = false;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_set_only_ = false;
        scr_.sig.clear();
        held = 0;
        next(10, 8, false);
        return;
    }
    if (step == 10) {   // the run
        if (!(scr_.tl && scr_.f == L.c.file) && ++held < 1800) return;
        line(strfmt("Page through: the run %s, %zu shots", scr_.tl ? "made" : "NONE", scr_.shots.size()));
        next(11, 8, true);
        return;
    }
    if (step == 11) {
        const VmState* st = scr_state(scr_tick_);
        float e[6] = {0, 0, 0, 0, 0, 0}, s[6] = {0, 0, 0, 0, 0, 0}, f[6];
        bool have = st && scr_room_cam(L, *st, e, e + 3);
        if (!have && st)
            for (int k = 0; k < 3; k++) {
                e[k] = st->cam.eye[k];
                e[3 + k] = st->cam.target[k];
                have = have || e[k] != e[3 + k];
            }
        if (v3d_scene_ok_) {
            v3d_scene_.eye_mm(s);
            v3d_scene_.target_mm(s + 3);
        }
        free_now(f);
        line(strfmt("Page through at tick %d: the run's camera %s; the left view %s; the studio's view %s", scr_tick_, have ? fmt6(e).c_str() : "none",
                    fmt6(s).c_str(), fmt6(f).c_str()));
        if (have) check(pane_shown_ && !scene_free_ && dist3(s, e) < 2, "Page through: the run's camera on the left (turned there before: its camera again)");
        else line("  no camera of the run at the tick: that check skipped");
        check(cam_dist(f, F1) < 0.5f && !view_walk_, "Page through: the studio's view on the right where it was, no walk");
        snap_path = path_u8(dir / "camsplit_3_page_through.png");
        io.AddKeyEvent(ImGuiKey_W, true);
        next(12, 0, false);
        return;
    }
    if (step == 12) {   // W held 0.3 s
        dt_sum += io.DeltaTime;
        if (dt_sum < 0.3) return;
        io.AddKeyEvent(ImGuiKey_W, false);
        next(13, 3, false);
        return;
    }
    if (step == 13) {
        float f[6];
        free_now(f);
        line(strfmt("W 0.3 s in Page through: her mark %.0f mm off, the walk %s, the studio's view %.1f mm off", hypotf(cams_reg_[0] - R0[0], cams_reg_[2] - R0[2]),
                    view_walk_ ? "ON" : "off", cam_dist(f, F1)));
        check(!view_walk_ && hypotf(cams_reg_[0] - R0[0], cams_reg_[2] - R0[2]) < 1 && cam_dist(f, F1) < 0.5f, "Page through: W walks no one, the views stay");
        scr_on_ = false;
        view_cam_ = -1;   // Modern
        next(14, 8, true);
        return;
    }
    if (step == 14) {
        float f[6];
        free_now(f);
        check(disp_mode_ == 1 && !pane_shown_ && cam_dist(f, F1) < 0.5f, "Modern: the studio's view alone, where it was");
        snap_path = path_u8(dir / "camsplit_4_modern.png");
        next(15, 2, false);
        return;
    }
    if (step == 15) finish();
}

// 03.12.2026 (S99, the player on Edit Mesh in Modern: "I see nothing where I can, first, pick a camera from a list in this mode,
// and second, adjust it... just merge Cameras with Edit Mesh"): --cammerge-probe <dir> (checks; --select STxxx --item display; its
// own copy of a RoomBake in <dir>): Modern - Edit Mesh's Cameras list every camera of the room, no camera's handles or zones; a
// real click on a fixed one's row - Original through it on the left, the studio's view on the right where it was, the cut and In
// camera N its, its eye and target as handles there, its zones; a drag of its eye's dot there - its eye alone (every record of its
// view), the view on the left and the cut with it, the studio's view still, one step of the history; Ctrl+Z - back;
// Ctrl+Shift+F - its eye and target the studio's view's; Ctrl+Z - the cameras as at the start; from another page a camera of the
// Room tab - Edit Mesh through it; the room's Cameras page - Edit Mesh with its Cameras; Modern - the list stays, no handles or
// zones; cammerge_probe.txt and the shots in <dir>; the room's doc and cameras as they were after
void App::cmerge_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(cmerge_probe_);
    auto line = [&](const std::string& s) { cmerge_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S99: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto finish = [&]() {
        scr_on_ = false;
        D = cmerge_doc0_;   // back as they were
        if (!cmerge_cams0_.empty()) E.cams = cmerge_cams0_;
        disp_sel_.clear();
        disp_twins_.clear();
        if (FILE* t = fopen(path_u8(dir / "cammerge_probe.txt").c_str(), "w")) {
            fputs(cmerge_log_.c_str(), t);
            fclose(t);
        }
        cmerge_probe_n_ = -1000;
    };
    const int raw = ++cmerge_probe_n_;
    static int step = 0, same = 0, wait = 0, settle_n = 0, cam = -1, cam2 = -1, num = 0, mf = 0, looked = 0;
    static bool settle = false, fixed_cam = false;   // cam: a fixed one (moved there), else a moving one (looked through only)
    static size_t last_vis = (size_t)-1;
    static float F0[6], E0[3], T0[3], hx = -1, hy = -1;
    static std::vector<int> recs;   // every record of cam's view
    static std::string name;        // its name ("Camera 4")
    auto dist3 = [](const float* a, const float* b) {
        return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    };
    auto cam_dist = [&](const float* a, const float* b) { return std::max(dist3(a, b), dist3(a + 3, b + 3)); };   // eye and target
    auto free_now = [&](float v[6]) {   // the studio's own view (the right one)
        v3d_.eye_mm(v);
        v3d_.target_mm(v + 3);
    };
    auto fmt6 = [](const float* v) { return strfmt("%.0f %.0f %.0f -> %.0f %.0f %.0f", v[0], v[1], v[2], v[3], v[4], v[5]); };
    auto eye_tgt = [&](int r, float e[3], float t[3]) {   // a record's eye and target now (the edited cameras)
        const std::vector<CameraRec> cs = cams_now(L.c);
        if (r < 0 || r >= (int)cs.size()) return false;
        for (int k = 0; k < 3; k++) e[k] = (float)s16(cs[r].raw + 52 + k * 2), t[k] = (float)s16(cs[r].raw + 44 + k * 2);
        return true;
    };
    auto shown = [&](int f) { return f >= frame_no - 2; };   // drawn this frame or the one before
    auto next = [&](int s, int w, bool st) {
        step = s;
        wait = w;
        settle = st;
        same = settle_n = 0;
        mf = 0;
        last_vis = (size_t)-1;
    };
    auto chord = [&](bool shift, ImGuiKey k) {   // Ctrl (+Shift) + k as the keyboard sends it; true once let go
        if (mf == 0) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (mf == 0 && shift) io.AddKeyEvent(ImGuiMod_Shift, true);
        if (mf == 2) io.AddKeyEvent(k, true);
        if (mf == 3) io.AddKeyEvent(k, false);
        if (mf == 4 && shift) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (mf == 4) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        return mf++ >= 8;
    };
    auto step_now = [&]() {   // the newest step of the room's history
        hist_flush();
        return E.undo.empty() ? std::string("NONE") : E.undo.back().what;
    };
    const float ix = g_disp_img[0], iy = g_disp_img[1];
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        ensure_edit(L);
        cmerge_doc0_ = D;
        cmerge_cams0_ = E.cams;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_twins_.clear();
        disp_gsel_ = 0;
        scr_on_ = false;
        const std::vector<GameCam> views = game_cams(L.c);
        std::string names;
        int moving = -1;
        for (const GameCam& g : views) {
            names += (names.empty() ? "" : "; ") + game_cam_name(g, true) +
                     strfmt(" [record index %d%s]", g.recs.empty() ? -1 : g.recs[0], g.edit ? ", fixed" : "");
            if (g.recs.empty() || !g.ok) continue;
            if (!g.edit) {
                if (moving < 0) moving = g.recs[0];
                continue;
            }
            if (cam < 0) {
                cam = g.recs[0];
                recs = g.recs;
                num = g.num;
                name = game_cam_name(g, false);
                fixed_cam = true;
            } else if (cam2 < 0)
                cam2 = g.recs[0];
        }
        if (cam2 < 0 && fixed_cam) cam2 = cam;   // the Room tab's rows: the fixed ones' views
        if (cam < 0) cam = moving;               // none fixed: a moving one, looked through only
        line(strfmt("%zu cameras of the game: %s", views.size(), names.c_str()));
        line("the probe's own RoomBake: " + path_u8(bake_over_));
        if (cam < 0) {
            check(false, "a camera of the room to look through");
            finish();
            return;
        }
        if (!fixed_cam) {
            for (const GameCam& g : views)
                if (!g.recs.empty() && g.recs[0] == cam) name = game_cam_name(g, false);
            line("  no fixed camera here: " + name + " (moving) looked through; its moves, Undo, From view and the Room tab's row skipped");
        }
        view_cam_ = -1;   // Modern first
        next(1, 8, true);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    if (settle) {   // the drawn set the same 20 frames (30 the first time; the game's export, its calculation's answer)
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < (step == 1 ? 30 : 20) && ++settle_n < 900) return;
        settle = false;
    }
    if (step == 1) {
        const int nviews = (int)game_cams(L.c).size();
        line(strfmt("room ST%s settled on frame %d in Modern: drawn %zu of %zu; the studio's view at (%.0f %.0f), %d x %d", disp_.st.c_str(), raw,
                    disp_vis_.size(), disp_all_.size(), ix, iy, v3d_.view_w(), v3d_.view_h()));
        check(disp_mode_ == 1 && view_cam_ < 0 && !pane_shown_, "Modern: the studio's view alone");
        check(shown(disp_cams_frame_) && disp_cams_rows_ == nviews && disp_cams_rect_.count(cam) == 1,
              strfmt("Modern: Edit Mesh's Cameras list every camera of the room (%d rows of %d)", disp_cams_rows_, nviews));
        check(!shown(disp_cam_hand_frame_) && !shown(disp_cam_zone_frame_), "Modern: no camera's handles or zones in the studio's view");
        free_now(F0);
        snap_path = path_u8(dir / "cammerge_1_modern.png");
        next(2, 2, false);
        return;
    }
    if (step == 2) {   // a real click on its row of Edit Mesh's Cameras
        const auto it = disp_cams_rect_.find(cam);
        if (it == disp_cams_rect_.end()) {
            check(false, "its row in Edit Mesh's Cameras to click");
            finish();
            return;
        }
        const float cx = (it->second[0] + it->second[2]) / 2, cy = (it->second[1] + it->second[3]) / 2;
        if (mf == 0) io.AddMousePosEvent(cx, cy);
        if (mf == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (mf == 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 8) return;
        line(strfmt("a click on its row (%s, record index %d) at (%.0f %.0f)", name.c_str(), cam, cx, cy));
        next(3, 4, true);
        return;
    }
    if (step == 3) {
        float want[6] = {0, 0, 0, 0, 0, 0}, f[6];
        const bool ok = disp_cam_now(L, cam, want, want + 3);
        free_now(f);
        line(strfmt("Original through it: the camera %s; the left view's %s; the studio's view %s (was %s)", fmt6(want).c_str(), fmt6(pane_cam_).c_str(),
                    fmt6(f).c_str(), fmt6(F0).c_str()));
        check(disp_mode_ == 0 && view_cam_ == cam && disp_shot_ == cam && sel_.k == K_DISPLAY, "a click on its row in Modern: Original through it, no other page or switch");
        check(cam_pane_ && pane_shown_ && pane_cam_ok_ && ok && cam_dist(pane_cam_, want) < 1, "its view on the left");
        check(cam_dist(f, F0) < 0.5f, "the studio's view on the right where it was");
        check(disp_cut_ok_ && disp_cut_of_ == cam && cam_dist(disp_cut_e_, want) < 1 && disp_cut_cam(L) == cam, "the cut in front of it, In camera N of the Marks its");
        if (fixed_cam) check(shown(disp_cam_hand_frame_) && disp_cam_first(L) == cam, "its eye and target as handles in the studio's view");
        else check(!shown(disp_cam_hand_frame_) && disp_cam_first(L) < 0, "a moving one: no handles to drag (it goes after Regina)");
        const bool zon = !(set_.ui.is_object() && set_.ui.contains("cams") && set_.ui["cams"].is_object() && set_.ui["cams"].value("zones_off", 0) != 0);
        if (zon) check(shown(disp_cam_zone_frame_) && disp_cam_zone_n_ > 0, strfmt("its zones in the studio's view (%d drawn)", disp_cam_zone_n_));
        else line("  Zones off in the settings: the zones' check skipped");
        if (fixed_cam) check(layer_sel(L, 7, cam), "its row of the Room tab lit");
        eye_tgt(cam, E0, T0);
        snap_path = path_u8(dir / "cammerge_2_picked.png");
        next(fixed_cam ? 4 : 10, 2, false);
        return;
    }
    if (step == 4) {   // its eye's dot in the studio's view, clear of its target's ring and the view's edges (else the view looks at it once)
        float ex = 0, ey = 0, tx = 0, ty = 0;
        const bool pe = v3d_.project(E0[0], E0[1], E0[2], ex, ey), pt = v3d_.project(T0[0], T0[1], T0[2], tx, ty);
        const float W = (float)v3d_.view_w(), H = (float)v3d_.view_h();
        const bool fine = pe && ex > 60 && ey > 60 && ex < W - 160 && ey < H - 110 && (!pt || hypotf(ex - tx, ey - ty) > 30);
        if (!fine && looked == 0) {   // beside it and over it: its target off to a side (behind it the target hid under its dot)
            const float dx = E0[0] - T0[0], dz = E0[2] - T0[2], dl = std::max(1.0f, hypotf(dx, dz));
            const float e2[3] = {E0[0] - dz / dl * 4000, E0[1] - 2500, E0[2] + dx / dl * 4000};
            v3d_.look_from(e2, E0);
            looked = 1;
            line("  its eye not clear in the studio's view: the studio's view looks at it");
            next(4, 4, false);
            return;
        }
        if (!fine) {
            check(false, "its eye's dot clear in the studio's view (to drag)");
            next(8, 0, false);   // From view
            return;
        }
        free_now(F0);
        hx = ix + ex;
        hy = iy + ey;
        line(strfmt("  its eye's dot at (%.0f %.0f) of the studio's view, its target's ring %s", ex, ey,
                    pt ? strfmt("at (%.0f %.0f)", tx, ty).c_str() : "off it"));
        next(5, 0, false);
        return;
    }
    if (step == 5) {   // a press on its eye's dot, a drag of 80 px, let go
        if (mf == 0) io.AddMousePosEvent(hx, hy);
        if (mf == 3) {
            line(strfmt("  under the mouse: handle %d (its eye's %d)", manip_.hot(), MH_EXTRA + cam * 2));
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        }
        if (mf == 5) io.AddMousePosEvent(hx + 20, hy + 10);
        if (mf == 7) io.AddMousePosEvent(hx + 50, hy + 25);
        if (mf == 9) io.AddMousePosEvent(hx + 70, hy + 40);
        if (mf == 12) {   // in the drag: the view on the left with it already
            float e[3], t[3];
            eye_tgt(cam, e, t);
            line(strfmt("  in the drag: its eye %.0f mm off where it was, the left view's eye %.1f mm off it; the tool %s", dist3(e, E0), dist3(pane_cam_, e),
                        manip_.busy() ? "busy" : "IDLE"));
            check(manip_.busy() && dist3(e, E0) > 20 && dist3(pane_cam_, e) < 1, "in the drag the view on the left goes with its eye");
        }
        if (mf == 13) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (mf++ < 17) return;
        next(6, 4, true);
        return;
    }
    if (step == 6) {
        float e[3], t[3], want[6] = {0, 0, 0, 0, 0, 0}, f[6];
        eye_tgt(cam, e, t);
        disp_cam_now(L, cam, want, want + 3);
        free_now(f);
        bool all = true;   // every record of its view
        for (int r : recs) {
            float er[3], tr[3];
            all = all && eye_tgt(r, er, tr) && dist3(er, e) < 0.5f && dist3(tr, t) < 0.5f;
        }
        const std::string sn = step_now();
        line(strfmt("a drag of its eye's dot: its eye %.0f %.0f %.0f (was %.0f %.0f %.0f), its target %.1f mm off; %zu records of its view %s; "
                    "the history's step \"%s\"",
                    e[0], e[1], e[2], E0[0], E0[1], E0[2], dist3(t, T0), recs.size(), all ? "the same" : "NOT the same", sn.c_str()));
        check(dist3(e, E0) > 50 && fabsf(e[1] - E0[1]) < 0.5f && dist3(t, T0) < 0.5f && all,
              "a drag of its eye (the dot) in the studio's view: its eye alone, at its height, every record of its view");
        check(view_cam_ == cam && disp_mode_ == 0 && pane_shown_ && cam_dist(pane_cam_, want) < 1, "the view on the left through it from there (Original stays)");
        check(disp_cut_ok_ && disp_cut_of_ == cam && cam_dist(disp_cut_e_, want) < 1, "the cut in front of it moved with it");
        check(cam_dist(f, F0) < 0.5f && disp_sel_.empty(), "the press took the dot: the studio's view did not turn, no polygon picked");
        check(sn == "Move " + name + " eye" && !E.undo.empty() && E.undo.back().k == K_DISPLAY, "one step of the history, Move " + name + " eye, of Edit Mesh");
        snap_path = path_u8(dir / "cammerge_3_eye_dragged.png");
        next(7, 2, false);
        return;
    }
    if (step == 7) {   // Ctrl+Z
        if (!chord(false, ImGuiKey_Z)) return;
        float e[3], t[3];
        eye_tgt(cam, e, t);
        line(strfmt("Ctrl+Z: its eye %.1f mm off where it was, its target %.1f mm; the page %s, Original through record %d", dist3(e, E0), dist3(t, T0),
                    sel_.k == K_DISPLAY ? "Edit Mesh" : "ANOTHER", view_cam_));
        check(dist3(e, E0) < 0.5f && dist3(t, T0) < 0.5f && sel_.k == K_DISPLAY && view_cam_ == cam, "Ctrl+Z: its eye back, on Edit Mesh through it still");
        next(8, 4, false);
        return;
    }
    if (step == 8) {   // Ctrl+Shift+F: From view (the mouse over the studio's view or the panel)
        if (mf == 0) free_now(F0);
        if (!chord(true, ImGuiKey_F)) return;
        float e[3], t[3], f[6], want[6] = {0, 0, 0, 0, 0, 0};
        eye_tgt(cam, e, t);
        free_now(f);
        disp_cam_now(L, cam, want, want + 3);
        const std::string sn = step_now(), sw = strfmt("Camera %d from the view", num), sw_ru = strfmt("По виду: Камера %d", num);   // (the language)
        line(strfmt("Ctrl+Shift+F: its eye %.0f %.0f %.0f, its target %.0f %.0f %.0f; the studio's view %s; the history's step \"%s\"", e[0], e[1], e[2], t[0],
                    t[1], t[2], fmt6(f).c_str(), sn.c_str()));
        check(dist3(e, f) < 1.5f && dist3(t, f + 3) < 1.5f && cam_dist(f, F0) < 0.5f, "Ctrl+Shift+F (From view): its eye and target the studio's view's, that view stays");
        check(view_cam_ == cam && pane_shown_ && cam_dist(pane_cam_, want) < 1, "the view on the left through it from there");
        check(sn == sw || sn == sw_ru, "one step of the history, " + sw);
        snap_path = path_u8(dir / "cammerge_4_from_view.png");
        next(9, 2, false);
        return;
    }
    if (step == 9) {   // Ctrl+Z
        if (!chord(false, ImGuiKey_Z)) return;
        float e[3], t[3];
        eye_tgt(cam, e, t);
        check(dist3(e, E0) < 0.5f && dist3(t, T0) < 0.5f && E.cams == cmerge_cams0_ && view_cam_ == cam, "Ctrl+Z: the room's cameras as at the start");
        next(10, 4, false);
        return;
    }
    if (step == 10 && cam2 < 0) {   // no fixed camera: no row of the Room tab to pick
        line("no fixed camera: the Room tab's row from another page skipped");
        next(13, 0, false);
        return;
    }
    if (step == 10) {   // another page of the room (Enemies), as its tab: the view stays
        free_now(F0);
        keep_view_next_ = true;
        select(Sel{L.c.file, K_ENEMIES, -1, -1});
        next(11, 6, false);   // (run by ui.cpp's tick there)
        return;
    }
    if (step == 11) {
        line(strfmt("on %s: Original through record %d; a camera of the Room tab picked there (record index %d)", sel_.k == K_ENEMIES ? "Enemies" : "ANOTHER page",
                    view_cam_, cam2));
        check(sel_.k == K_ENEMIES, "another page of the room (Enemies)");
        layer_pick(L, 7, cam2);   // as its row of the Room tab
        next(12, 6, true);
        return;
    }
    if (step == 12) {
        float want[6] = {0, 0, 0, 0, 0, 0}, f[6];
        const bool ok = disp_cam_now(L, cam2, want, want + 3);
        free_now(f);
        line(strfmt("then: the page %s, Original through record %d; the left view's %s (the camera %s); the studio's view %s (was %s)",
                    sel_.k == K_DISPLAY ? "Edit Mesh" : "ANOTHER", view_cam_, fmt6(pane_cam_).c_str(), fmt6(want).c_str(), fmt6(f).c_str(), fmt6(F0).c_str()));
        check(sel_.k == K_DISPLAY && disp_mode_ == 0 && view_cam_ == cam2 && disp_shot_ == cam2, "a camera of the Room tab from another page: Edit Mesh, Original through it");
        check(pane_shown_ && ok && cam_dist(pane_cam_, want) < 1, "its view on the left");
        check(cam_dist(f, F0) < 1, "the studio's view on the right where it was");
        check(shown(disp_cams_frame_) && layer_sel(L, 7, cam2), "Edit Mesh's Cameras open, its row of the Room tab lit");
        snap_path = path_u8(dir / "cammerge_5_room_tab.png");
        next(13, 2, false);
        return;
    }
    if (step == 13) {   // the room's Cameras page (as its tab, a step of the history, Find): Edit Mesh with its Cameras
        select(Sel{L.c.file, K_CAMS, -1, -1});
        check(sel_.k == K_DISPLAY && disp_cams_open_, "the room's Cameras page: Edit Mesh with its Cameras unfolded");
        next(14, 6, false);
        return;
    }
    if (step == 14) {
        check(sel_.k == K_DISPLAY && view_cam_ == (cam2 >= 0 ? cam2 : cam) && pane_shown_ && shown(disp_cams_frame_),
              "the room's Cameras page: Original through the camera stays");
        view_cam_ = -1;   // Modern (the panel's Modern, O)
        next(15, 8, true);
        return;
    }
    if (step == 15) {
        check(disp_mode_ == 1 && !pane_shown_ && shown(disp_cams_frame_) && disp_cams_rows_ > 0 && !shown(disp_cam_hand_frame_) && !shown(disp_cam_zone_frame_),
              "Modern again: the list stays, no camera's handles or zones");
        snap_path = path_u8(dir / "cammerge_6_modern.png");
        next(16, 2, false);
        return;
    }
    if (step == 16) finish();
}

// --layer-probe <dir> (checks, S39, 12.11.2026; --select STxxx --item display): the pieces' layers in Modern's free view - each
// group alone on layer 1 (what it takes from the others: hidden, behind; how long), the one taking most on 1 (the view in front of
// the largest polygon it takes; Display's counts, the bake's marks "from" layer, the rules' marks left on the ones on top or
// behind), Layers off (nothing), the other way round (the lower one on 1), a polygon's own layer over its piece's, Hide covered off
// (all behind); the shots and layer_probe.txt in <dir>; the room's doc as it was after. 10.12.2026 (S117): <dir>\RoomBake - the
// probe's own copy of a RoomBake, <dir>\calc - Ask the game's; the bakes' "by" checked (on the hides of their own piece's alone)
void App::layer_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(layer_probe_);
    auto line = [&](const std::string& s) { layer_log_ += s + "\n"; };
    auto shot = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("shot %s %dx%d", name, w, h));
        } else line(strfmt("shot %s FAILED", name));
    };
    static const char* const kLayerKeys[4] = {"layers", "poly_layers", "layers_on", "layers_hide"};
    static uint32_t top_gp = 0, low_gp = 0;
    static int h1 = 0, b1 = 0;
    static bool none = false;
    static PolyKey own_p;
    static LayerCut lc1;
    auto ex = [&]() { return disp_.ex.ok ? &disp_.ex : nullptr; };
    auto counts = [&](const char* what) {
        int lay = 0;
        for (const auto& kv : disp_res_) lay += kv.second == R_LAYER ? 1 : 0;
        line(strfmt("%s: %s, hidden %d (the view's why: %d), behind %d; drawn %zu of %zu", what,
                    disp_layers_on_ ? "two layers or more" : "no layers in force", disp_lhide_n_, lay, disp_lback_n_, disp_vis_.size(), disp_all_.size()));
    };
    auto bake = [&](const char* name, int want_h, int want_b) {
        std::string err, e2;
        const fs::path out = dir / name;
        const bool ok = disp_save_room(L, err, out);
        json f;
        const bool rd = ok && bake_read(out, f, e2);
        LayerCut lc;   // of the room as the bake composes it
        {
            const std::vector<MTri> all = room_body_tris(L, false, nullptr, true);   // (S52) the whole room, as the bake
            std::vector<PolyKey> keys(all.size());
            for (size_t i = 0; i < all.size(); i++)
                if (!poly_of(disp_.groups, all[i], keys[i])) keys[i] = PolyKey();
            layer_cut_doc(L.c, all, keys, D, ex(), lc);
        }
        int hid = 0, beh = 0, odd = 0, rules = 0, left = 0;
        for (const json& mk : arr_of(f, "marks")) {
            PolyKey k;
            const std::string from = sval(mk, "from"), m = sval(mk, "mark");
            if (!poly_from(mk, k)) continue;
            if (from == "layer") {
                if (m == "hide") {
                    hid++;
                    const auto o = lc.own.find(k);   // (S117) "by" - its own piece's over it, on these only
                    const bool by_ok = o != lc.own.end() ? mk.contains("by") && mk["by"] == poly_json(o->second) : !mk.contains("by");
                    odd += lc.hide.count(k) && by_ok ? 0 : 1;
                } else if (m == "twin_lose") {
                    beh++;
                    float mv[3];
                    auto p = lc.push.find(k);
                    bool same_mv = p != lc.push.end() && vec3_of(mk, "move", mv);
                    for (int e = 0; e < 3 && same_mv; e++) same_mv = fabsf(mv[e] - (float)round2(p->second[e])) < 0.011f;
                    odd += same_mv ? 0 : 1;
                } else odd++;
                continue;
            }
            if (from.empty()) continue;
            rules++;
            const bool mvm = is_move(m) || m == "move";
            if ((lc.win.count(k) && (act_code(m) == A_HIDE || mvm)) || (lc.push.count(k) && mvm)) left++;
        }
        const json back = bake_doc_of_file(f);
        bool kept = true;
        for (const char* k : kLayerKeys) kept = kept && (D.contains(k) ? back.contains(k) && back[k] == D[k] : !back.contains(k));
        int from_back = 0;
        for (const json& mk : arr_of(back, "marks")) from_back += mk.contains("from") ? 1 : 0;
        line(strfmt("  bake %s %s%s: marks \"from\" layer - hidden %d (want %d), behind %d (want %d), not as computed %d - %s; the rules' marks %d, "
                    "left on the ones on top or behind %d - %s; read back: the layers %s, marks \"from\" %d",
                    name, ok && rd ? "ok" : "FAILED", (err + e2).c_str(), hid, want_h, beh, want_b, odd,
                    hid == want_h && beh == want_b && odd == 0 ? "ok" : "BAD", rules, left, left == 0 ? "ok" : "BAD", kept ? "the same" : "DIFFER", from_back));
    };
    auto set_top = [&](uint32_t gp) {
        D["layers"] = json::object();
        D["layers"][hex_up(gp, 6)] = 1;
    };
    const int raw = ++layer_probe_n_;
    static int base = 0, same = 0;
    static size_t last_vis = (size_t)-1;
    int n = raw - base;
    if (n == 10) {   // the room as it settles (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: drawn %zu, the calculation %s", raw, disp_vis_.size(), calc_ans_ ? "answered" : "none"));
    }
    if (none && n > 10 && n < 50) {   // nothing taken anywhere: to the end
        base = raw - 50;
        n = 50;
    }
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        layer_doc0_ = D;
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        if (D.is_object())
            for (const char* k : kLayerKeys) D.erase(std::string(k));
    }
    if (n == 10) {   // each group alone on layer 1: what it takes from the others
        line(strfmt("room ST%s: groups %d, all %zu, drawn %zu", disp_.st.c_str(), (int)disp_.groups.size(), disp_all_.size(), disp_vis_.size()));
        int best = 0;
        double ms_all = 0, ms_max = 0;
        top_gp = low_gp = 0;
        lc1 = LayerCut();
        for (const BakeGroup& g : disp_.groups) {
            json T = D;
            T["layers"] = json::object();
            T["layers"][hex_up(g.gp, 6)] = 1;
            LayerCut lc;
            const auto t0 = std::chrono::steady_clock::now();
            layer_cut_doc(L.c, disp_all_, disp_all_keys_, T, ex(), lc);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            ms_all += ms;
            ms_max = std::max(ms_max, ms);
            const int c = (int)(lc.hide.size() + lc.push.size());
            if (c)
                line(strfmt("  %s on 1: hidden %d, behind %d, on top %d (%.1f ms)", hex_up(g.gp, 6).c_str(), (int)lc.hide.size(), (int)lc.push.size(),
                            (int)lc.win.size(), ms));
            if (c > best) {
                best = c;
                top_gp = g.gp;
                lc1 = lc;
            }
        }
        line(strfmt("each alone on layer 1: %.1f ms in all, the longest %.1f ms", ms_all, ms_max));
        std::map<uint32_t, int> under;
        for (const PolyKey& k : lc1.hide) under[k.gp]++;
        for (const auto& kv : lc1.push) under[kv.first.gp]++;
        int most = 0;
        for (const auto& [gp, c] : under)
            if (c > most) {
                most = c;
                low_gp = gp;
            }
        none = !top_gp || !low_gp;
        if (none) line("no group takes anything from another on layer 1: nothing more to check");
        else line(strfmt("on top: %s (takes %d); under it mostly %s (%d of them)", hex_up(top_gp, 6).c_str(), best, hex_up(low_gp, 6).c_str(), most));
    }
    if (n == 11 && !none) {   // the view in front of a polygon it takes: drawn now, the one over it looking otherwise and hidden now
        struct Look { int tp = -1, cl = -1, u0 = 255, u1 = 0, v0 = 255, v1 = 0; };
        std::map<PolyKey, Look> look;
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_all_.size(); i++) {
            const PolyKey& k = disp_all_keys_[i];
            if (!k.tq) continue;
            const MTri& t = disp_all_[i];
            Look& o = look[k];
            o.tp = t.tpage;
            o.cl = t.clut;
            for (const MVert& v : t.v) {
                o.u0 = std::min(o.u0, (int)v.u);
                o.u1 = std::max(o.u1, (int)v.u);
                o.v0 = std::min(o.v0, (int)v.v);
                o.v1 = std::max(o.v1, (int)v.v);
            }
        }
        auto same_look = [&](const PolyKey& a, const PolyKey& b) {
            auto x = look.find(a), y = look.find(b);
            if (x == look.end() || y == look.end()) return true;
            const Look& p = x->second;
            const Look& q = y->second;
            return p.tp == q.tp && p.cl == q.cl && p.u0 == q.u0 && p.u1 == q.u1 && p.v0 == q.v0 && p.v1 == q.v1;
        };
        auto drawn_now = [&](const PolyKey& k) {
            auto r = disp_res_.find(k);
            return r != disp_res_.end() && r->second == R_DRAWN;
        };
        auto tier = [&](const PolyKey& k) {
            if (!drawn_now(k)) return 0;
            auto b = lc1.by.find(k);
            if (b == lc1.by.end() || same_look(k, b->second)) return 1;
            return drawn_now(b->second) ? 2 : 3;
        };
        struct Acc { float m[3] = {0, 0, 0}, a = 0, big = 0, n[3] = {0, -1, 0}; int tier = 0; };
        std::map<PolyKey, Acc> acc;
        for (size_t i = 0; i < disp_all_keys_.size() && i < disp_allm_.size(); i++) {
            const PolyKey& k = disp_all_keys_[i];
            if (!k.tq || (!lc1.hide.count(k) && !lc1.push.count(k))) continue;
            const MTri& t = disp_allm_[i];
            float nn[3], a2 = 0;
            if (!front_of(t, nn, &a2)) continue;
            Acc& s = acc[k];
            s.m[0] += a2 * (t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f;
            s.m[1] += a2 * (t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f;
            s.m[2] += a2 * (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f;
            s.a += a2;
            if (a2 > s.big) {
                s.big = a2;
                std::copy(nn, nn + 3, s.n);
            }
        }
        int tiers[4] = {0, 0, 0, 0};
        for (auto& [k, s] : acc) tiers[s.tier = tier(k)]++;
        PolyKey bk;
        const Acc* b = nullptr;
        for (const auto& [k, s] : acc)
            if (!b || s.tier > b->tier || (s.tier == b->tier && s.a > b->a)) {
                b = &s;
                bk = k;
            }
        line(strfmt("the polygons it takes: drawn now, the one over it looking otherwise and hidden now %d; looking otherwise, drawn too %d; "
                    "looking alike %d; not drawn now %d", tiers[3], tiers[2], tiers[1], tiers[0]));
        if (b) {
            const float c[3] = {b->m[0] / b->a, b->m[1] / b->a, b->m[2] / b->a};
            const float d = std::max(1500.0f, std::min(8000.0f, 2.5f * sqrtf(b->a * 0.5f)));
            const float eye[3] = {c[0] + d * b->n[0], c[1] + d * b->n[1], c[2] + d * b->n[2]};
            v3d_.look_from(eye, c);
            auto by = lc1.by.find(bk);
            line(strfmt("the view: %.1f m in front of %s (%s, %.0f mm2; the one over it %s), its middle (%.0f %.0f %.0f), its front (%.2f %.2f %.2f)",
                        d / 1000.0f, poly_name(bk).c_str(), lc1.hide.count(bk) ? "hidden" : "behind", b->a * 0.5f,
                        by != lc1.by.end() ? poly_name(by->second).c_str() : "-", c[0], c[1], c[2], b->n[0], b->n[1], b->n[2]));
        }
    }
    if (n == 16 && !none) {
        shot("0_no_layers.png");
        set_top(top_gp);
    }
    if (n == 22 && !none) {
        counts("top on 1");
        h1 = disp_lhide_n_;
        b1 = disp_lback_n_;
        line(strfmt("  as computed alone: hidden %d, behind %d - %s", (int)lc1.hide.size(), (int)lc1.push.size(),
                    h1 == (int)lc1.hide.size() && b1 == (int)lc1.push.size() ? "the same" : "DIFFER"));
        int top_drawn = 0, top_n = 0;
        for (const auto& [k, r] : disp_res_)
            if (k.gp == top_gp) {
                top_n++;
                top_drawn += r == R_DRAWN ? 1 : 0;
            }
        line(strfmt("  its own polygons drawn %d of %d", top_drawn, top_n));
        shot("1_top_on_1.png");
        bake("bake_top_on_1.json", h1, b1);
        D["layers_on"] = false;
    }
    if (n == 28 && !none) {
        counts("Layers off");
        line(strfmt("  %s", disp_lhide_n_ == 0 && disp_lback_n_ == 0 && !disp_layers_on_ ? "nothing taken - ok" : "BAD"));
        shot("2_off.png");
        bake("bake_off.json", 0, 0);
        D.erase(std::string("layers_on"));
        set_top(low_gp);
    }
    if (n == 34 && !none) {
        counts("the other way round: the lower one on 1");
        int hid = 0, beh = 0;
        bool own_hid = false;
        own_p = PolyKey();
        for (const auto& [k, b] : disp_lby_)
            if (k.gp == top_gp) {
                (b.hidden ? hid : beh)++;
                if (!own_p.tq || (b.hidden && !own_hid)) {
                    own_p = k;
                    own_hid = b.hidden;
                }
            }
        line(strfmt("  %s's polygons under %s now: hidden %d, behind %d", hex_up(top_gp, 6).c_str(), hex_up(low_gp, 6).c_str(), hid, beh));
        shot("3_flip.png");
        if (own_p.tq) {
            json e = poly_json(own_p);
            e["layer"] = 2;
            D["poly_layers"] = json::array({e});
            line(strfmt("  %s (%s): a layer of its own, 2", poly_name(own_p).c_str(), own_hid ? "hidden" : "behind"));
        } else line("  none of its polygons under: no own layer to check");
    }
    if (n == 40 && !none) {
        if (own_p.tq) {
            auto r = disp_res_.find(own_p);
            const bool top = r != disp_res_.end() && r->second == R_DRAWN && !disp_lby_.count(own_p);
            int hid = 0, beh = 0;
            for (const auto& [k, b] : disp_lby_)
                if (b.up == 2) (b.hidden ? hid : beh)++;
            line(strfmt("its own layer 2, %s: %s; under it now: hidden %d, behind %d - %s", poly_name(own_p).c_str(), top ? "drawn, on top" : "NOT on top",
                        hid, beh, top && hid + beh > 0 ? "ok" : "BAD"));
            counts("  with it");
        }
        shot("4_own_layer.png");
        D.erase(std::string("poly_layers"));
        set_top(top_gp);
        D["layers_hide"] = false;
    }
    if (n == 46 && !none) {
        counts("Hide covered off, top on 1");
        line(strfmt("  hidden %d (want 0), behind %d (want %d) - %s", disp_lhide_n_, disp_lback_n_, h1 + b1,
                    disp_lhide_n_ == 0 && disp_lback_n_ == h1 + b1 ? "ok" : "BAD"));
        shot("5_behind_only.png");
        bake("bake_behind_only.json", 0, h1 + b1);
    }
    if (n == 50) {
        D = layer_doc0_;
        if (FILE* t = fopen(path_u8(dir / "layer_probe.txt").c_str(), "w")) {
            fputs(layer_log_.c_str(), t);
            fclose(t);
        }
        layer_probe_n_ = -1000;
    }
}

// --dec-probe <dir> (checks, S28, 09.11.2026; --select STxxx --item display): the rules' decisions of the room's saves - what
// was asked and answered, the decisions by rule and act (<dir>\STxxx.dec.json as an export has them, with the saves in the
// order asked: zf_decisions.py compares), what the view marks of them, the bake Save would make (into <dir>; the room's own
// stays as it is) and its state, Ask the game off (none) and on again; <dir>\STxxx.dec.txt, <dir>\STxxx.dec.png
void App::dec_probe(Loaded& L) {
    const fs::path dir = u8path(dec_probe_);
    const std::string name = "ST" + disp_.st;
    auto line = [&](const std::string& s) { dec_log_ += s + "\n"; };
    static int at = 0;   // the frame its step began
    const int n = ++dec_probe_n_;
    auto step = [&](int s) {
        dec_probe_step_ = s;
        at = n;
    };
    auto finish = [&]() {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* t = fopen(path_u8(dir / (name + ".dec.txt")).c_str(), "w")) {
            fputs(dec_log_.c_str(), t);
            fclose(t);
        }
        dec_probe_step_ = 100;
    };
    auto by_act = [](const std::vector<ExpDecision>& v) {
        std::map<std::string, int> c;
        for (const ExpDecision& d : v) c[d.rule + " " + d.act]++;
        std::string s;
        for (auto& kv : c) s += strfmt(" %s %d;", kv.first.c_str(), kv.second);
        return s.empty() ? std::string(" none") : s;
    };
    // 30.11.2026 (S93): Save into the probe's folder with the decisions in use now - the decisions of the calculation's rules its
    // bake holds (marks and held, bake_kept_dec) against the room's own bake's (the same ones while the bake's are kept), its
    // calc_decisions against the bake's (n and held apart)
    auto kept_check = [&](const char* tag) {
        std::string err;
        json f;
        const fs::path bf = dir / (name + "." + tag + ".bake.json");
        if (!disp_save_room(L, err, bf) || !bake_read(bf, f, err)) {
            line(std::string("  Save into the probe's folder (") + tag + "): FAILED " + err);
            return;
        }
        std::vector<ExpDecision> a, b;
        json ca, cb;
        bake_kept_dec(f, disp_.groups, a, ca);
        bake_kept_dec(disp_.file, disp_.groups, b, cb);
        auto keys = [](const std::vector<ExpDecision>& v) {
            std::multiset<std::string> s;
            for (const ExpDecision& d : v)
                s.insert(strfmt("%s|%s|%s|%s|%g|", poly_name(d.k).c_str(), d.rule.c_str(), d.act.c_str(), d.modes.c_str(), d.value) +
                         json(d.shots).dump());
            return s;
        };
        int baked = 0;
        for (const json& m : arr_of(f, "marks")) baked += calc_dec_rule(sval(m, "from")) ? 1 : 0;
        const int held = (int)arr_of(ca, "held").size();
        for (json* c : {&ca, &cb})
            if (c->is_object()) { c->erase("n"); c->erase("held"); }
        const bool same = keys(a) == keys(b), cd_same = ca == cb || (cb.is_null() && ca == json{{"by", "DinoCrisisME Studio"}});
        if (b.empty())
            line(strfmt("  Save with them (%s): nothing kept in the room's bake; the Save's decisions of the calculation's rules %d - %s", tag,
                        (int)a.size(), a.empty() ? "ok" : "DIFFER"));
        else
            line(strfmt("  Save with them (%s): decisions of the calculation's rules %d (baked %d, held %d), the room's bake %d - %s; "
                        "calc_decisions %s - %s", tag, (int)a.size(), baked, held, (int)b.size(), same ? "the same" : "other",
                        cd_same ? "the bake's" : "other", same && cd_same ? "ok" : "DIFFER"));
    };
    if (n < 3 || disp_.st.empty()) return;
    if (n > 6000) {
        line(strfmt("step %d: not done in 6000 frames (asked %d, answers %d)", dec_probe_step_, (int)calc_dec_ask_.size(), calc_dec_got_));
        finish();
        return;
    }
    if (dec_probe_step_ == 0) {
        disp_mode_ = 1;
        line(strfmt("room %s: the doc's marks %d, rules set %d; the export %s %s, decisions %d (of the calculation's rules: %s); saves %d",
                    name.c_str(), (int)arr_of(L.ed.disp, "marks").size(), (int)L.ed.disp.value("rules", json::object()).size(),
                    disp_.ex.ok ? "made" : "none", disp_.ex.ok ? disp_.ex.made.c_str() : "", (int)disp_.ex.dec.size(),
                    disp_ex_dec_ ? "some" : "none", (int)calc_saves_.size()));
        step(1);
        return;
    }
    if (dec_probe_step_ == 1) {
        if (disp_ex_dec_) {
            line("the export has decisions of these rules: the calculation makes none here (rules:" + by_act(disp_.ex.dec) + ")");
            finish();
            return;
        }
        if (calc_saves_.empty()) {
            if (n - at > 240) {   // 30.11.2026 (S93): none of the calculation's own - the bake's kept
                line(strfmt("no save of the room: the calculation makes none; the bake's decisions kept %d (%s)", (int)disp_kept_dec_.size(),
                            calc_dec_kept() ? "the view and Save use them" : "not used"));
                kept_check("kept");
                finish();
            }
            return;
        }
        if (!calc_dec_ready_) return;
        line(strfmt("frame %d (+%d): the decisions made - asks %d, answers %d, with no room drawn %d, saves drawn %d", n, n - at,
                    (int)calc_dec_ask_.size(), calc_dec_got_, calc_dec_none_, calc_dec_saves_));
        json saves = json::array(), asks = json::array();   // asks: the game's answers kept (RoomCalc::keep) in the order used
        for (const CalcDecAsk& a : calc_dec_ask_) {
            const auto r = calc_.get(a.key);
            asks.push_back({{"save", a.path}, {"mode", a.modern ? "modern" : "orig"},
                            {"answer", path_u8(calc_home() / "q" /
                                               strfmt("%08X.answer.json", fnv1a32((const uint8_t*)a.key.data(), a.key.size())))},
                            {"polys", r ? (int)r->polys.size() : -1}, {"err", r ? r->err : std::string("no answer")}});
            std::string s;
            if (!r) s = "no answer";
            else if (r->polys.empty()) s = "none: " + r->err;
            else {
                int nz = 0, nd = 0, ni = 0;
                for (const CalcPoly& p : r->polys) {
                    nz += p.zlv > 0;
                    nd += p.dupm > 0;
                    ni += p.inst > 1;
                }
                s = strfmt("room %d, shot %d (record %d), exit %d, polygons %d (of 2 instances and more %d), pulled %d, twins %d, %.2f s", r->room,
                           r->shot, r->record, r->exit, (int)r->polys.size(), ni, nz, nd, r->seconds);
            }
            line(strfmt("  %s, %s: %s", a.label.c_str(), a.modern ? "Modern" : "Original", s.c_str()));
            if (!a.modern) saves.push_back(a.path);
        }
        for (const std::string& s : calc_dec_took_) line("  took: " + s);
        line(strfmt("  decisions %d:", (int)calc_dec_.size()) + by_act(calc_dec_) + " fnv " + calc_dec_fnv_);
        double lo = 1e9, hi = -1e9;
        for (const ExpDecision& d : calc_dec_)
            if (d.act == "pull" || d.act == "push") {
                lo = std::min(lo, d.value);
                hi = std::max(hi, d.value);
            }
        if (hi >= lo) line(strfmt("  mm %.1f-%.1f", lo, hi));
        json j = {{"room", disp_.st}, {"saves", saves}, {"asks", asks}, {"fnv", calc_dec_fnv_}, {"decisions", json::array()}};
        for (const ExpDecision& d : calc_dec_) {
            json x = poly_json(d.k);
            x["rule"] = d.rule;
            x["modes"] = d.modes;
            x["act"] = d.act;
            if (d.act != "drop") x["value"] = d.value;
            j["decisions"].push_back(x);
        }
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (!write_text(dir / (name + ".dec.json"), j.dump(1) + "\n")) line("  " + name + ".dec.json: NOT WRITTEN");
        step(2);
        return;
    }
    if (dec_probe_step_ == 2) {
        if (n - at < 40) return;   // the view drawn with them
        int marked = 0;
        for (const ExpDecision& d : calc_dec_) marked += disp_act_.count(d.k) > 0;
        std::map<int, int> acts;
        for (auto& kv : disp_act_) acts[kv.second]++;
        std::string s;
        for (auto& kv : acts) s += strfmt(" %d:%d", kv.first, kv.second);
        line(strfmt("  the view: of the decisions' polygons marked %d of %d; marks by act code:%s; moved by rules %d, hidden by rules %d; "
                    "decisions in the view %d", marked, (int)calc_dec_.size(), s.empty() ? " none" : s.c_str(), (int)disp_move_by_.size(),
                    (int)disp_dec_of_.size(), (int)disp_dec_.size()));
        for (const char* r : {"DC_ZF_CONSOLE", "DC_ROOM_DUP_ORDER", "calc:vz_skip", "calc:vs_skip", "calc:rv_skip", "calc:uvn_wide", "DC_MESH_TWIN_HIDE"}) {
            const auto it = disp_rule_n_.find(r);
            if (it != disp_rule_n_.end()) line(strfmt("  the rule's row %s: %d (%s)", r, it->second.first, it->second.second.c_str()));
        }
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / (name + ".dec.png"), w, h, px.data());
            line(strfmt("  shot %s.dec.png %dx%d", name.c_str(), w, h));
        }
        std::string err;
        const fs::path bf = dir / (name + ".bake.json");
        if (!disp_save_room(L, err, bf)) line("  Save into the probe's folder: FAILED " + err);
        else {
            json f;
            std::string e2;
            if (!bake_read(bf, f, e2)) line("  the bake: not readable " + e2);
            else {
                std::map<std::string, int> from;
                for (const json& m : arr_of(f, "marks"))
                    if (m.contains("from") && m["from"].is_string()) from[m["from"].get<std::string>()]++;
                std::string fr;
                for (auto& kv : from) fr += strfmt(" %s %d;", kv.first.c_str(), kv.second);
                const json cd = f.value("calc_decisions", json::object());
                std::string why;
                const std::string state = bake_state(&f, disp_.ex.ok ? &disp_.ex : nullptr, disp_.groups, why, calc_dec_live() ? calc_dec_fnv_ : std::string(), (int)calc_dec_.size());   // (S93) as the panel's
                for (char& ch : why)
                    if (ch == '\n') ch = ' ';
                line(strfmt("  the bake Save makes: marks %d, from rules:%s calc_decisions fnv %s n %d; base %s; its state %s (%s)",
                            (int)arr_of(f, "marks").size(), fr.empty() ? " none;" : fr.c_str(), cd.value("fnv", std::string("-")).c_str(),
                            cd.value("n", 0), f.value("base", std::string("-")).c_str(), state.c_str(), why.c_str()));
                std::string w2;
                line("  the same bake against other decisions: " +
                     bake_state(&f, disp_.ex.ok ? &disp_.ex : nullptr, disp_.groups, w2, "00000000", (int)calc_dec_.size()));
            }
        }
        calc_on_ = false;
        step(3);
        return;
    }
    if (dec_probe_step_ == 3) {
        if (n - at < 20) return;
        int nr = 0;
        for (auto& kv : disp_rule_n_)
            if (calc_dec_rule(kv.first)) nr += kv.second.first;
        line(strfmt("  Ask the game off: decisions in the view %d, of the calculation's rules %d, used %d, the bake's kept %d (%s)", (int)disp_dec_.size(),
                    nr, (int)calc_dec_used(), (int)disp_kept_dec_.size(), calc_dec_kept() ? "used" : "not used"));
        kept_check("off");   // 30.11.2026 (S93)
        calc_on_ = true;
        step(4);
        return;
    }
    if (dec_probe_step_ == 4) {
        if (!calc_dec_ready_) return;
        line(strfmt("  on again (+%d frames): decisions %d, fnv %s%s", n - at, (int)calc_dec_.size(), calc_dec_fnv_.c_str(), calc_dec_used() ? "" : " - NOT USED"));
        finish();
    }
}

// --calc-bake-probe <dir> (checks, 08.11.2026; --select STxx --item display): the game's calculation of the room in Modern
// without the bake, With the bake (the room's doc as it is), then with a Hide of a polygon the game draws, then off again -
// each the answer's numbers (drawn, left out by each reason) and a shot; <dir>\calc_bake_probe.txt
void App::calc_bake_probe(Loaded& L) {
    json& D = L.ed.disp;
    const fs::path dir = u8path(cb_probe_);
    auto line = [&](const std::string& s) { cb_log_ += s + "\n"; };
    auto shot = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("shot %s %dx%d", name, w, h));
        } else line(strfmt("shot %s FAILED", name));
    };
    auto counts = [&](const char* what) {
        const CalcAnswer* a = calc_ans_ && calc_ans_->ok ? calc_ans_.get() : nullptr;
        if (!a) {
            line(strfmt("%s: no answer (%s)", what, calc_ans_ ? calc_ans_->err.c_str() : "none"));
            return;
        }
        int drawn = 0, n[kCalcWhyN] = {};
        for (const CalcPoly& p : a->polys) {
            drawn += p.drawn > 0;
            for (int w = 0; w < kCalcWhyN; w++) n[w] += p.drop[w] > 0;
        }
        std::string r;
        for (int w = 0; w < kCalcWhyN; w++)
            if (n[w]) r += strfmt(" %s %d", kCalcWhy[w], n[w]);
        line(strfmt("%s: the game's polygons %d, drawn %d; left out by:%s; the view draws %zu triangles", what, (int)a->polys.size(), drawn,
                    r.empty() ? " none" : r.c_str(), disp_vis_.size()));
    };
    static int phase = 0, same = 0, waited = 0;
    static size_t last_vis = (size_t)-1;
    static std::string key0;
    static fs::path dir1;
    static json doc0;
    static PolyKey hk;
    const int raw = ++cb_probe_n_;
    auto settled = [&]() {   // the view's own request answered, the view drawn from it the same 20 frames
        const bool ans = !calc_key_.empty() && calc_ans_ && calc_ans_key_ == calc_key_;
        same = ans && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        return same >= 20;
    };
    auto finish = [&]() {
        D = doc0;
        calc_bake_ = false;
        if (FILE* t = fopen(path_u8(dir / "calc_bake_probe.txt").c_str(), "w")) {
            fputs(cb_log_.c_str(), t);
            fclose(t);
        }
        cb_probe_n_ = -1000;
    };
    if (raw < 3) return;
    if (phase == 0) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        doc0 = D;
        disp_mode_ = 1;
        view_cam_ = -1;
        calc_bake_ = false;
        line(strfmt("room ST%s, the doc: marks %d, pieces %d", disp_.st.c_str(), (int)arr_of(D, "marks").size(), (int)arr_of(D, "pieces").size()));
        phase = 1;
        return;
    }
    if (phase == 1 && raw > 120 && calc_saves_.empty()) {
        line("no save of the room: the game is not asked");
        finish();
        return;
    }
    if (waited++ > 1500) {
        line(strfmt("phase %d: no answer in 1500 frames (the bake: %s)", phase, calc_bake_err_.empty() ? path_u8(calc_bake_dir_).c_str() : calc_bake_err_.c_str()));
        finish();
        return;
    }
    if (phase == 1 && settled()) {
        line(strfmt("settled on frame %d", raw));
        counts("without the bake");
        key0 = calc_key_;
        shot("0_no_bake.png");
        calc_bake_ = true;
        same = waited = 0;
        phase = 2;
    } else if (phase == 2 && calc_req_.env.count("DC_ROOM_BAKE_DIR") && settled()) {
        std::error_code ec;
        const fs::path f = calc_bake_dir_ / ("ST" + disp_.st + ".json");
        line(strfmt("the bake for the game: %s\\%s (%llu bytes), the request DC_ROOM_BAKE_CALC=%s DC_ROOM_BAKE_FRESH=%s, its key %s",
                    path_u8(calc_bake_dir_.filename()).c_str(), path_u8(f.filename()).c_str(), (unsigned long long)fs::file_size(f, ec),
                    calc_req_.env["DC_ROOM_BAKE_CALC"].c_str(), calc_req_.env["DC_ROOM_BAKE_FRESH"].c_str(), calc_key_ != key0 ? "new" : "THE SAME"));
        counts("with the bake");
        line(strfmt("  the rules compared: %s", calc_base_key_ == calc_key_ ? "no (the bake is the result)" : "yes"));
        shot("1_bake.png");
        hk = PolyKey();
        if (const CalcAnswer* a = calc_ans_ && calc_ans_->ok ? calc_ans_.get() : nullptr)   // a polygon the game draws, no mark of the player
            for (const CalcPoly& p : a->polys) {
                bool marked = false;
                for (const json& mk : arr_of(D, "marks")) {
                    PolyKey k;
                    marked = marked || (poly_from(mk, k) && k == p.k);
                }
                if (p.drawn && p.k.tq && !marked && disp_res_.count(p.k) && disp_res_[p.k] == R_DRAWN) { hk = p.k; break; }
            }
        if (hk.tq) {
            if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
            json mk = poly_json(hk);
            mk["mark"] = "hide";
            D["marks"].push_back(mk);
            line("a Hide of " + poly_name(hk) + ", drawn by the game");
            dir1 = calc_bake_dir_;
            same = waited = 0;
            phase = 3;
        } else {
            line("no polygon the game draws without a mark: the Hide not tried");
            calc_bake_ = false;
            same = waited = 0;
            phase = 4;
        }
    } else if (phase == 3 && calc_bake_dir_ != dir1 && !calc_bake_dir_.empty() && settled()) {
        const CalcPoly* p = calc_ans_ && calc_ans_->ok ? calc_ans_->find(hk) : nullptr;
        std::string rs;
        if (p)
            for (int w = 0; w < kCalcWhyN; w++)
                if (p->drop[w]) rs += std::string(rs.empty() ? "" : ", ") + kCalcWhy[w];
        line(strfmt("  the bake again: %s; %s in the game's answer: %s, left out by %s - %s", path_u8(calc_bake_dir_.filename()).c_str(),
                    poly_name(hk).c_str(), p ? (p->drawn ? "drawn" : "not drawn") : "not in its walk", rs.empty() ? "nothing" : rs.c_str(),
                    p && !p->drawn ? "ok" : "BAD"));
        counts("with the bake and the Hide");
        shot("2_bake_hide.png");
        D = doc0;
        calc_bake_ = false;
        same = waited = 0;
        phase = 4;
    } else if (phase == 4 && !calc_req_.env.count("DC_ROOM_BAKE_DIR") && settled()) {
        counts("off again");
        line(strfmt("  its request as at the start: %s", calc_key_ == key0 ? "yes (the answer kept)" : "NO"));
        shot("3_off_again.png");
        finish();
    }
}

// --twin-probe <dir> (checks; --select STxx --item display): Page through - the whole room a few ticks after the script hides a
// piece, then Script's set (the pieces it hides out, Always of one puts it back; 08.11.2026: Force of a piece with two copies
// hidden there - every copy, each alone, a slot not its own); Show all; a click (ImGui's events) on a
// polygon with others of another piece at its place - all picked, At this place; one of them drawn, then another (a change of
// mind), the bake's keep and hide, Reset; the shots and twin_probe.txt in <dir>; the room's doc as it was after
void App::twin_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(tw_probe_);
    auto line = [&](const std::string& s) { tw_log_ += s + "\n"; };
    auto shot = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("shot %s %dx%d", name, w, h));
        } else
            line(strfmt("shot %s FAILED", name));
    };
    auto snap = [&](const char* name) {
        snap_path = path_u8(dir / name);
        line(strfmt("studio shot %s", name));
    };
    auto counts = [&]() {
        return strfmt("all %zu (the script hides %d), drawn %zu, hidden %zu, cut %zu, other %zu, mesh %zu, taken away %zu", disp_all_.size(), scr_hid_n_,
                      disp_vis_.size(), disp_hidden_.size(), disp_cutv_.size(), disp_unset_.size(), disp_mesh_.size(), scr_gone_.size());
    };
    ImGuiIO& io = ImGui::GetIO();
    const int raw = ++tw_probe_n_;
    static int base = 0, same = 0;
    static size_t last_vis = (size_t)-1;
    const int n = raw - base;
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        tw_doc0_ = D;
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = false;
        disp_box_through_ = true;   // (S53) as the box always is
        disp_sel_.clear();
        disp_twins_.clear();
        if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
    }
    if (n == 10) {   // the room settled (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: room ST%s, the calculation %s; the player's marks %d, pieces %d", raw, disp_.st.c_str(),
                    calc_ans_ ? "answered" : "none", (int)arr_of(D, "marks").size(), (int)arr_of(D, "pieces").size()));
        line("  the room: " + counts());
        shot("0_room.png");
    }
    // ---- Page through: a few ticks after the script hid a piece; the pieces of the player out (the sets show as they are)
    static int tick_h = -1;
    static size_t whole_vis = 0, set_vis = 0;
    static uint32_t gp_h = 0;
    static bool gp_back = false;   // (S102) gp_h is a piece the game's model holds (scr_holds): Always puts it back
    if (n == 12) {
        D["pieces"] = json::array();
        scr_on_ = true;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_set_only_ = false;
        scr_.sig.clear();
    }
    if (n == 16) {
        tick_h = -1;
        if (scr_.tl) {
            const RoomTimeline& tl = *scr_.tl;
            std::vector<int> ts(tl.changes.begin(), tl.changes.end());
            std::sort(ts.begin(), ts.end());
            for (int t : ts) {
                if (t < 1 || t > tl.end) continue;
                const VmState s = tl.at(t);
                int hid = 0;
                for (const VmSection& q : s.sec) hid += q.alive && !q.shown ? 1 : 0;
                if (hid) {
                    tick_h = std::min(tl.end, t + 6);
                    break;
                }
            }
        }
        line(strfmt("Page through: the script %s, %d ticks; a live piece hidden first at a change, +6: tick %d", scr_.tl ? "ran" : "did NOT run",
                    scr_.tl ? scr_.tl->end : 0, tick_h));
        if (tick_h >= 0) scr_tick_ = tick_h;
    }
    if (n == 20) {
        const VmState* st = scr_state(scr_tick_);
        int shown = 0, hidden = 0;
        std::string hs;
        gp_h = 0;
        gp_back = false;
        if (st)
            for (int k = 0; k < kVmSections; k++) {
                const VmSection& q = st->sec[k];
                if (!q.alive) continue;
                (q.shown ? shown : hidden)++;
                if (!q.shown) {
                    // (S102) Always puts back a piece the game's model holds, whatever hides it: such a one when there is
                    const bool back = scr_holds(L, *st, k);
                    hs += strfmt(" k%d %s%s", k, hex_up(q.gp, 6).c_str(), back ? " (held)" : "");
                    if (!gp_h || (back && !gp_back)) {
                        gp_h = q.gp;
                        gp_back = back;
                    }
                }
            }
        line(strfmt("tick %d: pieces shown %d, hidden %d:%s", scr_tick_, shown, hidden, hs.c_str()));
        line("  the whole room: " + counts());
        whole_vis = disp_vis_.size();
        line(strfmt("  (%s)", scr_hid_n_ > 0 && disp_all_.size() == whole_vis + disp_hidden_.size() + disp_unset_.size() + disp_cutv_.size()
                                  ? "what the script hides is in the room, ok" : "BAD"));
        shot("1_page_whole.png");
        snap("1_studio_page.png");
        scr_set_only_ = true;
    }
    if (n == 24) {
        set_vis = disp_vis_.size();
        line("  Script's set: " + counts());
        // the pieces hidden at the tick may never have been shown (born hidden), so nothing has to be "taken away" here
        line(strfmt("  (%s)", set_vis < whole_vis && whole_vis - set_vis <= (size_t)scr_hid_n_ ? "fewer drawn, only the script's own, ok" : "BAD"));
        shot("2_page_script_set.png");
        if (gp_h) D["pieces"].push_back(json{{"gp", hex_up(gp_h, 6)}, {"show", "always"}});
    }
    if (n == 28) {
        // 08.11.2026 (plan 4.8, item 26): Force of a piece with two copies the script hides at the tick - all of them, each one
        // alone, a slot not its own; a step every 4 frames (n waits)
        static int sub = 0, ka = -1, kb = -1;
        static uint32_t gp_f = 0;
        static size_t f_all = 0, f_a = 0;
        auto force_doc = [&](int k) {
            json e{{"gp", hex_up(gp_f, 6)}, {"show", "force"}};
            if (k >= 0) e["k"] = k;
            D["pieces"] = json::array({e});
        };
        const VmState* st = scr_state(scr_tick_);
        if (sub == 0) {
            line(strfmt("  Script's set, %s Always (%s): drawn %zu (%s)", hex_up(gp_h, 6).c_str(),
                        gp_back ? "the game's model holds it" : "the game changes it", disp_vis_.size(),
                        gp_back ? (disp_vis_.size() > set_vis ? "back, ok" : "BAD") : (disp_vis_.size() == set_vis ? "stays out, ok" : "BAD")));
            gp_f = 0;
            ka = kb = -1;
            std::map<uint32_t, std::vector<int>> hid;
            if (st)
                for (int k = 0; k < kVmSections; k++)
                    if (st->sec[k].alive && !st->sec[k].shown && st->sec[k].gi >= 0) hid[st->sec[k].gp].push_back(k);
            for (const auto& kv : hid)
                if (kv.second.size() >= 2) {
                    gp_f = kv.first;
                    ka = kv.second[0];
                    kb = kv.second[1];
                    break;
                }
            if (gp_f) force_doc(-1);
            else line("  Force: no piece with two copies hidden at the tick (not checked)");
        }
        if (gp_f && sub == 4) {
            f_all = disp_vis_.size();
            force_doc(ka);
        }
        if (gp_f && sub == 8) {
            f_a = disp_vis_.size();
            force_doc(kb);
        }
        if (gp_f && sub == 12) {
            const size_t f_b = disp_vis_.size();
            const bool ok = f_a > set_vis && f_b > set_vis && (f_a - set_vis) + (f_b - set_vis) == f_all - set_vis;
            line(strfmt("  Script's set, %s Force: every copy drawn %zu, k%d alone %zu, k%d alone %zu (%s)", hex_up(gp_f, 6).c_str(), f_all, ka, f_a, kb,
                        f_b, ok ? "each copy its own, ok" : "BAD"));
            int other = 0;
            while (st && other < kVmSections - 1 && st->sec[other].gp == gp_f) other++;
            force_doc(other);
            ka = other;
        }
        if (gp_f && sub == 16)
            line(strfmt("  Script's set, %s Force k%d (a slot not its own): drawn %zu (%s)", hex_up(gp_f, 6).c_str(), ka, disp_vis_.size(),
                        disp_vis_.size() == set_vis ? "nothing back, ok" : "BAD"));
        if (gp_f && sub < 16) {
            sub++;
            base++;
            return;
        }
        sub = 0;
        scr_on_ = false;
        scr_set_only_ = false;
        D["pieces"] = tw_doc0_.contains("pieces") ? tw_doc0_["pieces"] : json::array();
    }
    // ---- Show all
    if (n == 32) {
        line("the room again: " + counts());
        disp_show_all_ = true;
    }
    if (n == 36) {
        line("Show all: " + counts());
        line(strfmt("  (%s)", disp_mesh_.size() == disp_vis_.size() + disp_hidden_.size() + disp_cutv_.size() + disp_unset_.size() ? "every polygon in the view, ok" : "BAD"));
        int solid = 0;
        for (const View3D::TriFx& f : disp_mesh_fx_) solid += f.ghost ? 0 : 1;
        line(strfmt("  drawn solid %d of %zu", solid, disp_mesh_fx_.size()));
        shot("3_show_all.png");
    }
    // ---- a click on a polygon with others of another piece at its place (from the middle out)
    static float tx = -1, ty = -1;
    static std::vector<PolyKey> tw0;
    if (n == 38) {
        tx = ty = -1;
        tw0.clear();
        const float mx = v3d_.view_w() / 2.0f, my = v3d_.view_h() / 2.0f;
        double worst_ms = 0;
        int tried = 0;
        for (int r = 0; r < 420 && tx < 0; r += 14)
            for (int a = 0; a < 16 && tx < 0; a++) {
                const float x = mx + r * cosf(a * 0.3927f), y = my + r * sinf(a * 0.3927f);
                MeshHit h;
                if (!mesh_pick(L, x, y, h, false, &v3d_) || h.tri < 0 || h.tri >= (int)disp_mesh_src_.size()) continue;
                const auto t0 = std::chrono::steady_clock::now();
                const std::vector<PolyKey> t = disp_twins_at(disp_mesh_src_[h.tri]);
                worst_ms = std::max(worst_ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                tried++;
                bool other = false;
                for (size_t j = 1; j < t.size(); j++) other = other || t[j].gp != t[0].gp;
                if (t.size() < 2 || !other) continue;
                tx = x;
                ty = y;
                tw0 = t;
            }
        std::string s;
        for (const PolyKey& q : tw0) s += " " + poly_name(q);
        line(strfmt("a polygon with others at its place (%d tried, %.1f ms at most): at (%.0f %.0f)%s", tried, worst_ms, tx, ty,
                    tw0.empty() ? " none found" : s.c_str()));
        if (tx >= 0) io.AddMousePosEvent(g_disp_img[0] + tx, g_disp_img[1] + ty);
    }
    if (n == 41 && tx >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 43 && tx >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    auto states = [&]() {
        std::string s;
        for (size_t r = 0; r < disp_twins_.size(); r++) {
            auto it = disp_res_.find(disp_twins_[r]);
            s += strfmt("\n    %s: %s%s", poly_name(disp_twins_[r]).c_str(), disp_why_text(disp_twins_[r]).c_str(),
                        it != disp_res_.end() && it->second == R_DRAWN ? " (box on)" : "");
            for (const json& mk : arr_of(D, "marks")) {
                PolyKey k;
                if (poly_from(mk, k) && k == disp_twins_[r]) s += "  mark " + sval(mk, "mark");
            }
        }
        return s;
    };
    auto alone = [&](int r) {   // row r drawn in front, every row of another piece not drawn
        if (r < 0 || r >= (int)disp_twins_.size()) return false;
        bool ok = true;
        for (size_t j = 0; j < disp_twins_.size(); j++) {
            auto it = disp_res_.find(disp_twins_[j]);
            const bool d = it != disp_res_.end() && it->second == R_DRAWN;
            if ((int)j == r) ok = ok && d && !disp_back_.count(disp_twins_[j]);
            else if (disp_twins_[j].gp != disp_twins_[r].gp) ok = ok && !d;
        }
        return ok;
    };
    if (n == 46) {
        bool all = disp_twins_.size() >= 2 && disp_sel_.size() == disp_twins_.size();
        for (const PolyKey& q : disp_twins_) all = all && disp_sel_.count(q) > 0;
        line(strfmt("clicked: picked %zu, at this place %zu (%s):", disp_sel_.size(), disp_twins_.size(),
                    all && disp_twins_.size() == tw0.size() ? "all of them picked, ok" : "BAD") + states());
        shot("4_click_twins.png");
        snap("4_studio_twins.png");
    }
    if (n == 48 && disp_twins_.size() >= 2) {   // draw the second one here
        disp_twin_choose(E, D["marks"], 1);
        line("chose row 1: " + E.hist_next);
        disp_show_all_ = false;
    }
    if (n == 52 && disp_twins_.size() >= 2) {
        line(strfmt("  then (%s):", alone(1) ? "row 1 drawn alone, ok" : "BAD") + states());
        shot("5_chose_row1.png");
        disp_twin_choose(E, D["marks"], 0);   // a change of mind: the clicked one
        line("chose row 0: " + E.hist_next);
    }
    auto mark_of = [&](const PolyKey& q, int kind) {   // the player's own mark of the kind of q (none - null)
        for (const json& mk : arr_of(D, "marks")) {
            PolyKey k;
            if (poly_from(mk, k) && k == q && !mk.contains("from") && mark_kind(sval(mk, "mark")) == kind) return json(mk);
        }
        return json();
    };
    auto along_of = [&](const json& mk, const PolyKey& q) {   // its move along its face, mm
        float mv[3] = {0, 0, 0};
        if (!mk.is_null()) own_move(mk, q, disp_front_, mv);
        auto f = disp_front_.find(q);
        return f != disp_front_.end() ? mv[0] * f->second[0] + mv[1] * f->second[1] + mv[2] * f->second[2] : 0.0f;
    };
    auto drawn = [&](size_t r) {
        if (r >= disp_twins_.size()) return false;
        auto it = disp_res_.find(disp_twins_[r]);
        return it != disp_res_.end() && it->second == R_DRAWN;
    };
    static json pre_side0, pre_move1;   // row 0's two-sided and row 1's move as the room had them (the player's own)
    static float pre_along1 = 0;
    if (n == 56 && disp_twins_.size() >= 2) {
        line(strfmt("  then (%s):", alone(0) ? "row 0 drawn alone, ok" : "BAD") + states());
        shot("6_chose_row0.png");
        snap("6_studio_chosen.png");
        std::string err;
        const fs::path out = dir / "bake_twins.json";
        const bool ok = disp_save_room(L, err, out);
        json f;
        std::string e2;
        int keep = 0, hide = 0, rule = 0;
        const std::set<PolyKey> rows(disp_twins_.begin(), disp_twins_.end());
        if (ok && bake_read(out, f, e2))
            for (const json& mk : arr_of(f, "marks")) {
                PolyKey k;
                if (!poly_from(mk, k) || !rows.count(k)) continue;
                if (mk.contains("from")) {
                    rule++;
                    continue;
                }
                keep += sval(mk, "mark") == "keep";
                hide += sval(mk, "mark") == "hide";
            }
        line(strfmt("bake %s %s: of these keep %d, hide %d, the rules' own %d", ok ? "ok" : "FAILED", err.c_str(), keep, hide, rule));
        // 07.11.2026 (player: "several polygons at one place I can draw and keep, and push, pull each one"): row 1 drawn too
        // (its box), pulled out of its face by 2 mm (its row's Pull)
        pre_side0 = mark_of(disp_twins_[0], 3);
        pre_move1 = mark_of(disp_twins_[1], 1);
        pre_along1 = along_of(pre_move1, disp_twins_[1]);
        disp_twin_set(E, D["marks"], disp_twins_[1], true);
        line("row 1's box: " + E.hist_next);
        const std::set<PolyKey> one{disp_twins_[1]};
        disp_nudge(E, D["marks"], 2.0f, nullptr, "pull", &one);
        line("row 1's Pull: " + E.hist_next);
    }
    if (n == 58) snap("7_studio_two.png");   // the rows as the player sees them: two boxes on, row 1's +2.0 mm
    if (n == 60 && disp_twins_.size() >= 2) {
        const json pm = mark_of(disp_twins_[1], 1);
        const float along = along_of(pm, disp_twins_[1]);
        bool others = false;   // the rows of the other pieces not drawn
        for (size_t j = 2; j < disp_twins_.size(); j++)
            if (disp_twins_[j].gp != disp_twins_[0].gp && disp_twins_[j].gp != disp_twins_[1].gp) others = others || drawn(j);
        const bool ok = drawn(0) && drawn(1) && !others && pm.contains("move") && fabsf(along - pre_along1 - 2.0f) < 0.05f;
        line(strfmt("  then rows 0 and 1 drawn, row 1 out by %.2f mm more (%s):", along - pre_along1, ok ? "ok" : "BAD") + states());
        shot("7_two_drawn.png");
        std::string err;
        const fs::path out = dir / "bake_twins2.json";
        const bool bk = disp_save_room(L, err, out);
        json fb;
        std::string e2;
        int keep = 0, hide = 0, keep_d = 0, hide_d = 0;
        bool moved = false;
        const std::set<PolyKey> rows(disp_twins_.begin(), disp_twins_.end());
        if (bk && bake_read(out, fb, e2))
            for (const json& mk : arr_of(fb, "marks")) {
                PolyKey k;
                if (!poly_from(mk, k) || !rows.count(k) || mk.contains("from")) continue;
                keep += sval(mk, "mark") == "keep";
                hide += sval(mk, "mark") == "hide";
                if (k == disp_twins_[1] && mark_kind(sval(mk, "mark")) == 1) moved = mk.contains("move") && fabsf(along_of(mk, k) - along) < 0.05f;
            }
        for (const PolyKey& q : disp_twins_) {
            const std::string m = sval(mark_of(q, 0), "mark");
            keep_d += m == "keep";
            hide_d += m == "hide";
        }
        line(strfmt("bake %s %s: of these keep %d, hide %d, row 1's move %s (%s)", bk ? "ok" : "FAILED", err.c_str(), keep, hide, moved ? "in it" : "NOT in it",
                    bk && keep == keep_d && hide == hide_d && keep >= 2 && moved ? "ok" : "BAD"));
        disp_side_one(E, D["marks"], disp_twins_[0]);   // row 0's Two-sided; row 1 pushed back by 2 mm (its move as it was)
        line("row 0's 2-sided: " + E.hist_next);
        const std::set<PolyKey> one{disp_twins_[1]};
        disp_nudge(E, D["marks"], -2.0f, nullptr, "push", &one);
        line("row 1's Push: " + E.hist_next);
    }
    if (n == 64 && disp_twins_.size() >= 2) {
        const bool side = sval(mark_of(disp_twins_[0], 3), "mark") == "two_sided";
        const bool was = sval(pre_side0, "mark") == "two_sided";
        const json pm = mark_of(disp_twins_[1], 1);
        const bool back = pm.is_null() == pre_move1.is_null() && fabsf(along_of(pm, disp_twins_[1]) - pre_along1) < 0.05f;
        const bool ok = side != was && back && drawn(0) && drawn(1);
        line(strfmt("  then row 0 two-sided %s, row 1's move as it was (%s):", side ? "on" : "off", ok ? "ok" : "BAD") + states());
        disp_twin_set(E, D["marks"], disp_twins_[0], false);   // row 0's box off; its Two-sided again - as it was
        line("row 0's box: " + E.hist_next);
        disp_side_one(E, D["marks"], disp_twins_[0]);
        line("row 0's 2-sided: " + E.hist_next);
    }
    if (n == 68 && disp_twins_.size() >= 2) {
        const bool ok = !drawn(0) && drawn(1) && sval(mark_of(disp_twins_[0], 3), "mark") == sval(pre_side0, "mark");
        line(strfmt("  then row 0 not drawn, row 1 drawn (%s):", ok ? "ok" : "BAD") + states());
        shot("8_row1_drawn.png");
        disp_twin_choose(E, D["marks"], -1);   // Reset
        line("reset: " + E.hist_next);
    }
    if (n == 72) {
        int left = 0;
        const std::set<PolyKey> rows(disp_twins_.begin(), disp_twins_.end());
        for (const json& mk : arr_of(D, "marks")) {
            PolyKey k;
            const int kind = mark_kind(sval(mk, "mark"));
            if (poly_from(mk, k) && rows.count(k) && (kind == 0 || kind == 2)) left++;
        }
        line(strfmt("  then (their hide, keep, twin marks left %d: %s):", left, left == 0 ? "ok" : "BAD") + states());
        shot("9_reset.png");
    }
    if (n == 74) {
        D = tw_doc0_;   // the picked stay: the final shot shows At this place with the room's own marks
        disp_show_all_ = false;
        scr_on_ = false;
        if (FILE* t = fopen(path_u8(dir / "twin_probe.txt").c_str(), "w")) {
            fputs(tw_log_.c_str(), t);
            fclose(t);
        }
        tw_probe_n_ = -1000;
    }
}

// 03.12.2026 (S102, the player in ST10D's S138C: "during the cutscenes pieces of the location hide, though they must not hide at
// all"; "in the game all the baked static geometry is drawn... in the studio everything must show as fully as in the game"):
// --cutfill-probe <dir> (checks, --select STxxx --item display; <dir>\RoomBake - its own copy, the real one not written). The free view
// settled: the polygons of each static piece of the bake's Always drawn there. Then Page through, Script's set: each cutscene of
// the census (12 at most) picked as a click on it in the list; at its first tick, 6 ticks after a static Always piece is first
// hidden by a camera's shot and by an event in it, at its middle and at its tick with the most such pieces hidden: each polygon of
// a static Always piece in the view drawn but for the player's own hides (his keys, marks, rules, layers) - the game's steady
// model draws them whatever the script shows or hides (pt_renderer.c md_steady_on); every triangle of such a piece the script
// hides drawn (another copy of its polygon drawn is not enough); the dynamic pieces the script hides counted (they follow the
// script); none outlined "taken away" while drawn at its place; a static Always piece the game's model does not hold (scr_holds: the
// run's model neither took it from the table nor has it built at the tick, a stage routine moves it, it hangs on another) not drawn while the
// script hides it, Force aside (the reviewer's 2), his Keep counted apart (it draws its polygon over the room's set, as before
// S102: ST900's 122BFC); the studio's picture at each cutscene's tick with the most such pieces hidden (8 at most); cutfill_probe.txt in <dir>
void App::cfill_probe(Loaded& L) {
    const fs::path dir = u8path(cfill_probe_);
    const json& D = L.ed.disp;
    auto line = [&](const std::string& s) { cfill_log_ += s + "\n"; };
    static int step = 0, wait = 0, same = 0, sc = 0, ti = 0, nbad = 0, nchk = 0, nsnap = 0, snap_tick = -1, hold = 0, next = 0;
    static size_t last_vis = (size_t)-1;
    static std::map<uint32_t, int> free_drawn;   // a static Always piece's polygons drawn in the free view
    static std::vector<ScrCensus::Scene> scenes;
    static std::vector<int> ticks;
    cfill_probe_n_++;
    std::map<uint32_t, bool> stat_gp;
    auto is_static = [&](uint32_t gp) {
        auto it = stat_gp.find(gp);
        if (it == stat_gp.end()) it = stat_gp.emplace(gp, group_dyn_word(L, gp).empty()).first;
        return it->second;
    };
    // the bake's pieces (as disp_refresh: the room's, a scene in force at the tick over them)
    std::set<uint32_t> always, never, force;
    std::set<std::pair<uint32_t, int>> force_k;
    auto pieces_now = [&](bool scenes_too) {
        auto take = [&](const json& p, bool over) {
            uint32_t gp = 0;
            if (!hex_parse(sval(p, "gp"), gp)) return;
            const std::string s = sval(p, "show");
            if (s == "always") {
                always.insert(gp);
                if (over) never.erase(gp);
            } else if (s == "never") {
                never.insert(gp);
                if (over) {
                    always.erase(gp);
                    force.erase(gp);
                }
            } else if (s == "force") {
                const int k = ival(p, "k", -1);
                if (k >= 0) force_k.insert({gp, k});
                else force.insert(gp);
                if (over) never.erase(gp);
            }
        };
        always.clear();
        never.clear();
        force.clear();
        force_k.clear();
        for (const json& p : arr_of(D, "pieces")) take(p, false);
        if (scenes_too)
            for (const json* e : scr_scene_now(D))
                for (const json& p : arr_of(*e, "pieces")) take(p, true);
    };
    auto stat_always = [&](uint32_t gp) { return gp && always.count(gp) && !never.count(gp) && is_static(gp); };
    auto sec_hidden = [](const VmState& s, int k) {   // alive, not drawn (as room_tris_vm tells it)
        const VmSection& q = s.sec[k];
        if (!q.alive) return false;
        const int p = q.parent_cat == 3 ? q.parent_num : -1;
        return !(q.shown && q.sort_mode < 4 && !(p >= 0 && p < kVmSections && !s.sec[p].shown));
    };
    auto why_s = [](int w) -> const char* {
        switch (w) {
        case R_DRAWN: return "drawn";
        case R_HIDE_MINE: return "his Hide";
        case R_HIDE_RULE: return "a rule";
        case R_UNSET: return "NOT IN THE SET";
        case R_NEVER: return "Never";
        case R_SCRIPT: return "THE SCRIPT";
        case R_CUT: return "a cut";
        case R_GAME: return "the game's";
        case R_BACK_ORIG: return "a back";
        case R_SHAPE: return "a shape";
        case R_KEY: return "his key";
        case R_LAYER: return "a layer";
        case R_BODY:
        case R_BODY_GAME: return "the body out";
        case R_CAM_HIDE:
        case R_CAM_HIDE_GRP: return "his Hide in a camera";
        case R_DOUBLE: return "a double";   // (S180)
        case R_PAINTED: return "a version painted over";   // (S195)
        }
        return "NOT IN THE VIEW";
    };
    auto done = [&] {
        line(strfmt("the end: %d checks, %s", nchk, nbad ? strfmt("%d BAD", nbad).c_str() : "all ok"));
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* t = fopen(path_u8(dir / "cutfill_probe.txt").c_str(), "w")) {
            fputs(cfill_log_.c_str(), t);
            fclose(t);
        }
        cfill_probe_n_ = -1000;
    };
    auto who = [](const ScrCensus::Scene& x) { return x.sub ? strfmt("routine %d", x.sub) : std::string("the room start"); };
    if (step == 0) {   // the room shown, its work done: the free view, Modern
        if (frame_no < 90 || job_ != nullptr) return;
        std::error_code ec;
        fs::create_directories(dir, ec);
        disp_mode_ = 1;
        view_cam_ = -1;
        scr_on_ = false;
        scr_set_only_ = true;
        step = 1;
        return;
    }
    if (step == 1) {   // settled: the drawn set the same 30 frames, the calculation answered
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis && disp_key_ == disp_view_key(L) ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && ++wait < 1500) return;
        pieces_now(false);
        free_drawn.clear();
        int nstat = 0;
        for (uint32_t gp : always) nstat += stat_always(gp) ? 1 : 0;
        for (const auto& [k, r] : disp_res_)
            if (r == R_DRAWN && k.tq && stat_always(k.gp)) free_drawn[k.gp]++;
        int fpolys = 0;
        for (const auto& f : free_drawn) fpolys += f.second;
        line(strfmt("ST%s: settled on frame %d (the calculation %s): the free view draws %zu of %zu triangles; the bake's Always %zu pieces (%d "
                    "static, %zu of them with %d polygons drawn here), Never %zu, Force %zu",
                    disp_.st.c_str(), frame_no, calc_ans_ ? "answered" : "none", disp_vis_.size(), disp_all_.size(), always.size(), nstat,
                    free_drawn.size(), fpolys, never.size(), force.size() + force_k.size()));
        scr_pick(0, std::string());
        scr_jump_ = false;
        scr_tick_ = 0;
        scr_.sig.clear();
        step = 2;
        wait = 0;
        return;
    }
    if (step == 2) {   // Page through on from the room start, the census of it
        if (!(scr_census(L) && scr_cen_ && scr_cen_->err.empty() && scr_.tl && scr_start_ == 0)) {
            if (++wait > 4000) {
                line("the census never came: BAD");
                nbad++;
                done();
            }
            return;
        }
        scenes = scr_cen_->scenes;
        if (scenes.size() > 12) {
            line(strfmt("  (%zu cutscenes, the first 12 checked)", scenes.size()));
            scenes.resize(12);
        }
        std::string ids;
        for (const ScrCensus::Scene& x : scenes) ids += " " + x.id + (x.sub ? strfmt("(%d)", x.sub) : std::string());
        line(strfmt("Page through, Script's set: %zu cutscenes:%s", scenes.size(), ids.c_str()));
        sc = 0;
        step = 3;
        return;
    }
    if (step == 3) {   // a cutscene picked as a click on it in the list
        if (sc >= (int)scenes.size()) {
            scr_pick(0, std::string());
            done();
            return;
        }
        const ScrCensus::Scene& x = scenes[(size_t)sc];
        scr_pick(x.sub, x.id);
        scr_jump_ = false;
        step = 4;
        wait = 0;
        return;
    }
    if (step == 4) {   // its run there: the ticks to look at
        const ScrCensus::Scene& x = scenes[(size_t)sc];
        scr_fresh(L);
        const VmScene* got = nullptr;
        if (scr_.tl && scr_start_ == x.sub)
            for (const VmScene& v : scr_.tl->scenes)
                if (v.id == x.id && v.from == x.from && v.to == x.to) got = &v;
        if (!got) {
            if (++wait > 600) {
                line(strfmt("%s of %s: its run never came: BAD", x.id.c_str(), who(x).c_str()));
                nbad++;
                sc++;
                step = 3;
            }
            return;
        }
        scr_jump_ = false;
        const RoomTimeline& tl = *scr_.tl;
        pieces_now(false);
        std::vector<int> ts(tl.changes.begin(), tl.changes.end());
        std::sort(ts.begin(), ts.end());
        int t_cam = -1, t_ev = -1, t_most = -1, most = 0;
        for (int t : ts) {
            if (t <= x.from || t > x.to) continue;
            const VmState s = tl.at(t);
            int nh = 0;
            for (int k = 0; k < kVmSections; k++) {
                if (!sec_hidden(s, k) || !stat_always(s.sec[k].gp)) continue;
                nh++;
                const bool cam = vm_hid_by_camera(s, k);
                if (cam && t_cam < 0) t_cam = t;
                if (!cam && t_ev < 0) t_ev = t;
            }
            if (nh > most) {
                most = nh;
                t_most = t;
            }
        }
        ticks.clear();
        auto add = [&](int t) {
            if (t < 0) return;
            t = std::clamp(t, x.from, x.to);
            if (std::find(ticks.begin(), ticks.end(), t) == ticks.end()) ticks.push_back(t);
        };
        add(x.from);
        add(t_cam >= 0 ? t_cam + 6 : -1);
        add(t_ev >= 0 ? t_ev + 6 : -1);
        add((x.from + x.to) / 2);
        add(t_most);
        std::sort(ticks.begin(), ticks.end());
        snap_tick = t_most >= 0 ? std::clamp(t_most, x.from, x.to) : -1;
        line(strfmt("%s of %s%s, ticks %d-%d: a static Always piece the script hides first by a camera's shot at %d, by an event at %d; the "
                    "most of them (%d) at %d",
                    x.id.c_str(), who(x).c_str(), x.story.empty() ? "" : (", the story moment " + x.story).c_str(), x.from, x.to, t_cam, t_ev,
                    most, t_most));
        ti = 0;
        step = 5;
        return;
    }
    if (step == 5) {   // the tick set as the player sets it
        scr_tick_ = ticks[(size_t)ti];
        scr_jump_ = false;
        wait = 0;
        step = 6;
        return;
    }
    if (step == 7) {   // the picture taken
        if (--hold > 0) return;
        step = next;
        return;
    }
    if (step != 6 || (++wait < 3 || (disp_key_ != disp_view_key(L) && wait < 120))) return;
    // the view of the tick: the checks
    const ScrCensus::Scene& x = scenes[(size_t)sc];
    const int tick = scr_tick_, cno = sc + 1;
    nchk++;
    pieces_now(true);
    const VmState* st = scr_state(tick);
    const size_t n_all = std::min(disp_all_.size(), disp_all_keys_.size());
    const size_t n_shown = n_all - (size_t)std::clamp(scr_hid_n_, 0, (int)n_all);
    std::vector<uint8_t> vis(n_all, 0);
    for (int i : disp_vis_)
        if (i >= 0 && (size_t)i < n_all) vis[(size_t)i] = 1;
    auto res_of = [&](const PolyKey& k) {
        const auto r = disp_res_.find(k);
        return r != disp_res_.end() ? r->second : -1;
    };
    // the static Always pieces the script hides at the tick: every triangle of each drawn, or out by the player's own hide
    struct Slot {
        uint32_t gp = 0;
        int tris = 0, drawn = 0, bad = 0;   // bad: out for the room's set (its polygon drawn by another copy, the script, not in it)
        bool cam = false;
    };
    std::map<int, Slot> slots;
    int dyn_h = 0, dyn_drawn = 0;
    int un_h = 0, un_drawn = 0;          // a static Always piece the game's model does not hold: the script decides it
    int un_keep = 0;                     // of them drawn by his Keep (over the room's set, as before S102; the game's keep only
                                         // lifts a z-fight hide of a polygon it draws)
    const std::set<int> keep_out(disp_keep_out_.begin(), disp_keep_out_.end());
    std::set<PolyKey> unheld_k;
    std::map<int, bool> hk;
    for (size_t i = n_shown; i < n_all && i < scr_src_.size(); i++) {
        const PolyKey& k = disp_all_keys_[i];
        const int s = scr_src_[i];
        if (!k.tq || s < 0 || s >= kVmSections || !always.count(k.gp) || never.count(k.gp)) continue;
        if (!is_static(k.gp)) {
            if (!force.count(k.gp) && !force_k.count({k.gp, s})) {
                dyn_h++;
                dyn_drawn += vis[i];
            }
            continue;
        }
        auto h = hk.find(s);
        if (h == hk.end()) h = hk.emplace(s, !st || scr_holds(L, *st, s)).first;
        if (!h->second) {
            if (!force.count(k.gp) && !force_k.count({k.gp, s})) {
                un_h++;
                if (vis[i] && keep_out.count((int)i)) un_keep++;
                else un_drawn += vis[i];
                unheld_k.insert(k);
            }
            continue;
        }
        Slot& o = slots[s];
        o.gp = k.gp;
        o.tris++;
        o.drawn += vis[i];
        const int w = res_of(k);
        if (!vis[i] && (w == R_DRAWN || w == R_SCRIPT || w == R_UNSET || w < 0)) o.bad++;
        o.cam = st && vm_hid_by_camera(*st, s);
    }
    int s_cam = 0, s_ev = 0, s_tris = 0, s_drawn = 0, s_bad = 0, listed = 0;
    std::string sl;
    for (const auto& [s, o] : slots) {
        (o.cam ? s_cam : s_ev)++;
        s_tris += o.tris;
        s_drawn += o.drawn;
        s_bad += o.bad;
        if (listed++ < 16) sl += strfmt(" k%d %s (%s) %d/%d", s, hex_up(o.gp, 6).c_str(), o.cam ? "a shot's" : "an event's", o.drawn, o.tris);
    }
    // every polygon of a static Always piece in the view at the tick: drawn, or out by the player's own hide
    std::map<uint32_t, std::set<PolyKey>> present;
    for (size_t i = 0; i < n_all; i++) {
        const PolyKey& k = disp_all_keys_[i];
        if (k.tq && stat_always(k.gp)) present[k.gp].insert(k);
    }
    std::map<int, int> out_by;
    int polys = 0, pdrawn = 0, pbad = 0;
    std::string fewer;
    for (const auto& [gp, ks] : present) {
        int gd = 0;
        for (const PolyKey& k : ks) {
            polys++;
            const int w = res_of(k);
            if (w == R_DRAWN) {
                pdrawn++;
                gd++;
                continue;
            }
            out_by[w]++;
            if (w == R_SCRIPT && unheld_k.count(k)) continue;   // its piece the script decides (scr_holds)
            if (w == R_SCRIPT || w == R_UNSET || w < 0) pbad++;
        }
        const auto f = free_drawn.find(gp);
        const int fd = f != free_drawn.end() ? f->second : 0;
        if (gd < fd) fewer += strfmt(" %s %d/%d", hex_up(gp, 6).c_str(), gd, fd);
    }
    std::string ob;
    for (const auto& [w, c] : out_by) ob += strfmt("%s%s %d", ob.empty() ? "" : ", ", why_s(w), c);
    // taken away (the cyan outline) while drawn
    auto tkey = [](const MTri& t) {   // the same triangle at the same place: all its corners (a piece turned about one is moved)
        auto vk = [](const MVert& v) { return ((uint64_t)(uint16_t)v.x << 32) | ((uint64_t)(uint16_t)v.y << 16) | (uint64_t)(uint16_t)v.z; };
        return std::array<uint64_t, 4>{((uint64_t)t.group << 32) | t.rec, ((uint64_t)t.part << 48) | vk(t.v[0]), vk(t.v[1]), vk(t.v[2])};
    };
    std::set<std::array<uint64_t, 4>> dr;
    for (int i : disp_vis_)
        if (i >= 0 && (size_t)i < disp_all_.size()) dr.insert(tkey(disp_all_[(size_t)i]));
    int gone_dr = 0;
    for (const MTri& t : scr_gone_) gone_dr += dr.count(tkey(t)) ? 1 : 0;
    const bool ok = s_bad == 0 && pbad == 0 && gone_dr == 0 && un_drawn == 0;
    nbad += ok ? 0 : 1;
    line(strfmt("  tick %d: static Always pieces the script hides %zu (%d by a camera's shot, %d by an event), triangles %d, drawn %d, out for the "
                "set %d; the static Always pieces in the view %zu, polygons %d, drawn %d%s%s, fewer than the free view:%s; dynamic Always the "
                "script hides: triangles %d, drawn %d; static Always the game's model does not hold, the script hides: triangles %d, drawn "
                "%d%s; taken away %zu, of them drawn %d: %s",
                tick, slots.size(), s_cam, s_ev, s_tris, s_drawn, s_bad, present.size(), polys, pdrawn, ob.empty() ? "" : ", out: ", ob.c_str(),
                fewer.empty() ? " -" : fewer.c_str(), dyn_h, dyn_drawn, un_h, un_drawn,
                un_keep ? strfmt(" (and %d by his Keep)", un_keep).c_str() : "", scr_gone_.size(), gone_dr, ok ? "ok" : "BAD"));
    if (!sl.empty()) line("    hidden:" + sl + (listed > 16 ? strfmt(" (+%d)", listed - 16) : std::string()));
    ti++;
    int nx = 5;
    if (ti >= (int)ticks.size()) {
        sc++;
        nx = 3;
    }
    if (tick == snap_tick && nsnap < 8) {
        const std::string name = strfmt("c%02d_%s_t%d.png", cno, x.id.c_str(), tick);
        snap_path = path_u8(dir / name);
        line("    shot " + name);
        nsnap++;
        hold = 4;
        next = nx;
        step = 7;
        return;
    }
    step = nx;
}

// 11.11.2026 (S38a, the player: "if I hide a whole group, the picked polygons stay visible... or take them out separately"):
// --out-probe <dir> (checks, --item display): 5 of the body's drawn polygons next to each other picked (as the player's door
// frame), the view close to them, Take out; the body's eye off - of the body they alone drawn (1_kept.png); their piece's eye off
// - none of it; on again - they; Put back - none (the body's eye off); the body's eye on - all of it as before
void App::out_probe(Loaded& L) {
    (void)L;
    const fs::path dir = u8path(out_probe_);
    auto line = [&](const std::string& s) { out_log_ += s + "\n"; };
    auto pic = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("picture %s %dx%d", name, w, h));
        } else
            line(strfmt("picture %s FAILED", name));
    };
    const int raw = ++out_probe_n_;
    static int base = 0, same = 0, fails = 0;
    static size_t last_vis = (size_t)-1, body_n0 = 0;
    static uint32_t body = 0;
    static std::set<PolyKey> P;
    const int n = raw - base;
    auto drawn_of = [&](uint32_t gp) {   // the group's polygons the view draws
        std::set<PolyKey> s;
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i].tq && disp_keys_[i].gp == gp) s.insert(disp_keys_[i]);
        return s;
    };
    auto check = [&](bool ok, const std::string& s) {
        line(std::string(ok ? "PASS " : "FAIL ") + s);
        fails += ok ? 0 : 1;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_twins_.clear();
        disp_off_.clear();
        disp_out_.clear();
    }
    if (n == 10) {   // the room settled (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        body = disp_.groups.empty() ? 0 : disp_.groups[0].gp;
        body_n0 = drawn_of(body).size();
        line(strfmt("settled on frame %d: room ST%s, %zu groups, the body %s: %zu of its polygons drawn", raw, disp_.st.c_str(), disp_.groups.size(),
                    hex_up(body, 6).c_str(), body_n0));
    }
    if (n == 12) {
        std::map<PolyKey, std::array<float, 3>> mid;
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size() && i < disp_mesh_.size(); i++) {
            const PolyKey& k = disp_keys_[i];
            if (!k.tq || k.gp != body || mid.count(k)) continue;
            const MTri& t = disp_mesh_[i];
            mid[k] = {(t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f, (t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f, (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f};
        }
        P.clear();
        if (!mid.empty()) {
            const std::array<float, 3> c = mid.begin()->second;
            std::vector<std::pair<float, PolyKey>> d;
            for (const auto& [k, m] : mid) d.push_back({(m[0] - c[0]) * (m[0] - c[0]) + (m[1] - c[1]) * (m[1] - c[1]) + (m[2] - c[2]) * (m[2] - c[2]), k});
            std::sort(d.begin(), d.end(), [](const std::pair<float, PolyKey>& a, const std::pair<float, PolyKey>& b) { return a.first < b.first; });
            for (size_t i = 0; i < d.size() && i < 5; i++) P.insert(d[i].second);
        }
        disp_sel_ = P;
        std::string s;
        for (const PolyKey& k : P) s += " " + poly_name(k);
        line(strfmt("picked %zu of the body:%s", P.size(), s.c_str()));
        line(strfmt("  the view close to them (F): %s", view_focus_polys() ? "yes" : "NO"));
        disp_take_out();
        check(disp_out_.size() == 1 && disp_out_[0].polys == P && disp_out_[0].on,
              strfmt("Take out: a piece %s of %zu polygons, its eye on", disp_out_.empty() ? "-" : disp_out_[0].name.c_str(),
                     disp_out_.empty() ? (size_t)0 : disp_out_[0].polys.size()));
    }
    if (n == 15) {
        const std::set<PolyKey> d = drawn_of(body);
        check(d.size() == body_n0, strfmt("taken out, all eyes on: of the body drawn %zu (before %zu)", d.size(), body_n0));
        pic("0_before.png");
    }
    if (n == 16) {   // every group's eye off (the body's too); the panel down to Mesh groups (Out 1 there)
        for (const BakeGroup& g : disp_.groups) disp_off_.insert(g.gp);
        ImGui::SetScrollY(ImGui::GetScrollMaxY());
    }
    if (n == 18) ImGui::SetScrollY(ImGui::GetScrollMaxY());
    if (n == 20) {
        const std::set<PolyKey> d = drawn_of(body);
        size_t all = 0;   // the room's groups' polygons drawn
        std::set<PolyKey> seen;
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i].tq && seen.insert(disp_keys_[i]).second)
                for (const BakeGroup& g : disp_.groups) all += g.gp == disp_keys_[i].gp ? 1 : 0;
        check(!P.empty() && d == P && all == P.size(),
              strfmt("every group's eye off: of the body drawn %zu - the taken out (%zu); of all the groups %zu", d.size(), P.size(), all));
        pic("1_kept.png");
        snap_path = path_u8(dir / "1_studio_kept.png");
        line("studio picture 1_studio_kept.png");
    }
    if (n == 22 && !disp_out_.empty()) disp_out_[0].on = false;   // their piece's eye off
    if (n == 26) {
        const size_t d = drawn_of(body).size();
        check(d == 0, strfmt("their piece's eye off too: of the body drawn %zu", d));
        pic("2_none.png");
    }
    if (n == 28 && !disp_out_.empty()) disp_out_[0].on = true;
    if (n == 31) {
        const std::set<PolyKey> d = drawn_of(body);
        check(d == P, strfmt("their piece's eye on again: of the body drawn %zu", d.size()));
        disp_out_.clear();   // Put back
    }
    if (n == 35) {
        const size_t d = drawn_of(body).size();
        check(d == 0, strfmt("Put back: with their group again (its eye off): of the body drawn %zu", d));
        snap_path = path_u8(dir / "3_studio_put_back.png");
        line("studio picture 3_studio_put_back.png");
    }
    if (n == 36) disp_off_.clear();   // every group's eye on
    if (n == 40) {
        const size_t d = drawn_of(body).size();
        check(d == body_n0, strfmt("the body's eye on: of it drawn %zu (before %zu)", d, body_n0));
        line(strfmt("fails %d", fails));
        if (FILE* t = fopen(path_u8(dir / "out_probe.txt").c_str(), "w")) {
            fputs(out_log_.c_str(), t);
            fclose(t);
        }
        out_probe_n_ = -1000;
    }
}

// 11.11.2026 (S38b): --obj-probe <dir> on ST109 (--item display): the chairs at the desks whole from a polygon of their seat (as
// Alt+click), one of them picked, deleted (Edit > Delete: Hide marks), Ctrl+Z back
void App::obj_probe(Loaded& L) {
    const fs::path dir = u8path(obj_probe_);
    auto line = [&](const std::string& s) { obj_log_ += s + "\n"; };
    auto pic = [&](const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v3d_.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("picture %s %dx%d", name, w, h));
        } else
            line(strfmt("picture %s FAILED", name));
    };
    const int raw = ++obj_probe_n_;
    static int base = 0, same = 0, fails = 0;
    static size_t last_vis = (size_t)-1, marks0 = 0;
    static std::set<PolyKey> O;
    const int n = raw - base;
    auto check = [&](bool ok, const std::string& s) {
        line(std::string(ok ? "PASS " : "FAIL ") + s);
        fails += ok ? 0 : 1;
    };
    auto drawn = [&] {
        std::set<PolyKey> s;
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size(); i++)
            if (disp_keys_[i].tq) s.insert(disp_keys_[i]);
        return s;
    };
    auto box_of = [&](const std::set<PolyKey>& o, int* d) {   // its size in the view, mm
        int lo[3] = {1 << 30, 1 << 30, 1 << 30}, hi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
        for (size_t i = 0; i < disp_keys_.size() && i < disp_mesh_.size(); i++) {
            if (!o.count(disp_keys_[i])) continue;
            for (const MVert& v : disp_mesh_[i].v) {
                const int c[3] = {v.x, v.y, v.z};
                for (int a = 0; a < 3; a++) {
                    lo[a] = std::min(lo[a], c[a]);
                    hi[a] = std::max(hi[a], c[a]);
                }
            }
        }
        for (int a = 0; a < 3; a++) d[a] = hi[a] - lo[a];
    };
    const json& MK = L.ed.disp.contains("marks") && L.ed.disp["marks"].is_array() ? L.ed.disp["marks"] : json::array();
    const size_t nm = MK.size();
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        disp_mode_ = 1;
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = disp_only_ = false;
        disp_sel_.clear();
        disp_twins_.clear();
        disp_off_.clear();
        disp_out_.clear();
    }
    if (n == 10) {   // the room settled: the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: room ST%s, %zu groups, %zu triangles drawn", raw, disp_.st.c_str(), disp_.groups.size(), disp_vis_.size()));
    }
    if (n == 12) {
        const uint32_t g = disp_.groups.size() > 2 ? disp_.groups[2].gp : 0, body = disp_.groups.empty() ? 0 : disp_.groups[0].gp;
        std::set<PolyKey> seen, all;
        int objs = 0, chairs = 0, lines = 0, desks = 0, desks1 = 0;
        double ms = 0;
        auto timed = [&](const PolyKey& k, int* np) {
            const auto t0 = std::chrono::steady_clock::now();
            std::set<PolyKey> o = disp_object_of({k}, np);
            ms = std::max(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            return o;
        };
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size() && i < disp_mesh_.size(); i++) {
            const PolyKey& k = disp_keys_[i];
            if (!k.tq || k.gp != g || seen.count(k)) continue;
            const MTri& t = disp_mesh_[i];
            const float y = fabsf((t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f);
            if (y < 480 || y > 610) continue;   // the seats' height at the desks
            int np = 0;
            const std::set<PolyKey> o = timed(k, &np);
            objs++;
            seen.insert(k);
            seen.insert(o.begin(), o.end());
            int d[3];
            box_of(o, d);
            std::set<uint32_t> gs;
            bool floor = false;
            for (const PolyKey& q : o) {
                gs.insert(q.gp);
                floor = floor || q.gp == body;
            }
            std::string gn;
            for (uint32_t x : gs) gn += " " + hex_up(x, 6);
            const bool chair = d[1] >= 900 && d[1] <= 1200 && d[0] <= 1000 && d[2] <= 1000 && o.size() >= 15 && o.size() <= 60 && !floor;
            const bool desk = d[0] >= 2500 || d[2] >= 2500;
            if (lines++ < 24)
                line(strfmt("from %s: %zu polygons, %d parts, %d x %d x %d mm, groups%s%s", poly_name(k).c_str(), o.size(), np, d[0], d[1], d[2],
                            gn.c_str(), chair ? " - a chair" : desk ? " - a desk" : ""));
            desks += desk ? 1 : 0;
            desks1 += desk && np == 1 ? 1 : 0;
            if (!chair) continue;
            chairs++;
            all.insert(o.begin(), o.end());
            if (O.empty()) O = o;
        }
        check(chairs >= 3, strfmt("%d chairs found whole (%d objects from the seats' height of %s), the slowest %.1f ms", chairs, objs,
                                  hex_up(g, 6).c_str(), ms));
        check(desks == desks1, strfmt("the desks (a part over 1.2 m) alone: %d of %d", desks1, desks));
        // the same chair from its lowest polygon (a leg) and its highest (the back)
        PolyKey lo_k, hi_k;
        float lo_y = 1e9f, hi_y = -1e9f;
        for (size_t i = 0; i < disp_keys_.size() && i < disp_mesh_.size(); i++) {
            if (!O.count(disp_keys_[i])) continue;
            const MTri& t = disp_mesh_[i];
            const float y = fabsf((t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f);
            if (y < lo_y) lo_y = y, lo_k = disp_keys_[i];
            if (y > hi_y) hi_y = y, hi_k = disp_keys_[i];
        }
        const std::set<PolyKey> o_leg = timed(lo_k, nullptr), o_back = timed(hi_k, nullptr);
        check(!O.empty() && o_leg == O && o_back == O, strfmt("the first chair (%zu polygons) the same from %s (%.0f mm up: %zu) and %s (%.0f mm: %zu)",
                                                            O.size(), poly_name(lo_k).c_str(), lo_y, o_leg.size(), poly_name(hi_k).c_str(), hi_y, o_back.size()));
        // the room's body (walls, floor): none of the chairs with it
        size_t bn = 0, shared = 0;
        int bp = 0;
        std::set<PolyKey> done;
        for (size_t i = 0; i < disp_vis_.size() && i < disp_keys_.size() && bn < 40; i++) {
            const PolyKey& k = disp_keys_[i];
            if (!k.tq || k.gp != body || done.count(k)) continue;
            int np = 0;
            const std::set<PolyKey> o = timed(k, &np);
            done.insert(o.begin(), o.end());
            bn++;
            bp = std::max(bp, np);
            for (const PolyKey& q : o) shared += all.count(q);
        }
        check(bn > 0 && shared == 0, strfmt("from %zu polygons of the body %s: none of the chairs' polygons with them (%zu), at most %d parts",
                                            bn, hex_up(body, 6).c_str(), shared, bp));
        line(strfmt("the slowest object %.1f ms", ms));
        disp_sel_ = O;
        disp_twins_.clear();
        line(strfmt("picked the first chair: %zu polygons; the view close to them (F): %s", O.size(), view_focus_polys() ? "yes" : "NO"));
    }
    if (n == 16) {
        pic("1_object.png");
        snap_path = path_u8(dir / "1_studio_object.png");
        line("studio picture 1_studio_object.png");
    }
    if (n == 18) {
        marks0 = nm;
        act_ask('X');   // Edit > Delete (the Del key's)
    }
    if (n == 22) {
        const std::set<PolyKey> d = drawn();
        size_t still = 0;
        for (const PolyKey& q : O) still += d.count(q);
        check(!O.empty() && nm == marks0 + O.size() && disp_sel_.empty() && still == 0,
              strfmt("Delete: %zu marks more (Hide), picked %zu, of the chair drawn %zu", nm - marks0, disp_sel_.size(), still));
        pic("2_deleted.png");
    }
    if (n == 24) hist_undo();
    if (n == 28) {
        const std::set<PolyKey> d = drawn();
        size_t back = 0;
        for (const PolyKey& q : O) back += d.count(q);
        check(nm == marks0 && back == O.size(), strfmt("Ctrl+Z: marks %zu (before %zu), of the chair drawn %zu of %zu", nm, marks0, back, O.size()));
        pic("3_undo.png");
    }
    // (S38c) the arrows: the chair picked again, its longer flat arrow (X or Z) dragged 120 px along it by ImGui's own mouse, let go;
    // Ctrl+Z
    static float b0[3];
    static int axis = -1;
    auto chair_lo = [&](float* b) {   // the chair's box's low corner in the view
        b[0] = b[1] = b[2] = 1e9f;
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size(); i++)
            if (O.count(disp_keys_[i]))
                for (const MVert& v : disp_mesh_[i].v) {
                    b[0] = std::min(b[0], (float)v.x);
                    b[1] = std::min(b[1], (float)v.y);
                    b[2] = std::min(b[2], (float)v.z);
                }
    };
    auto moves_of = [&]() {
        size_t c = 0;
        for (const json& mk : MK) {
            PolyKey q;
            if (poly_from(mk, q) && O.count(q) && mark_kind(sval(mk, "mark")) == 1 && mk.contains("move")) c++;
        }
        return c;
    };
    if (n == 30) {
        disp_sel_ = O;
        disp_twins_.clear();
    }
    if (n == 36) {
        chair_lo(b0);
        const ManipGeo& G = manip_.geo();
        float l[3] = {0, 0, 0};
        for (int a = 0; a < 3; a++) l[a] = hypotf(G.tip[a][0] - G.so[0], G.tip[a][1] - G.so[1]);
        axis = l[0] >= l[2] ? 0 : 2;
        line(strfmt("the arrows %s: the square at %.0f, %.0f on the view; X %.0f px, up %.0f px, Z %.0f px - %s dragged 120 px along it",
                    G.ok ? "laid out" : "NOT laid out", G.so[0], G.so[1], l[0], l[1], l[2], axis == 0 ? "X" : "Z"));
        if (G.ok && l[axis] > 10) {
            g_objg = ObjGesture();
            g_objg.on = true;
            g_objg.x = g_disp_img[0] + G.tip[axis][0];
            g_objg.y = g_disp_img[1] + G.tip[axis][1];
            g_objg.dx = (G.tip[axis][0] - G.so[0]) / l[axis] * 120;
            g_objg.dy = (G.tip[axis][1] - G.so[1]) / l[axis] * 120;
        }
    }
    if (n == 38 && g_objg.on && raw < 3000) {   // the drag goes on (obj_feed)
        base++;
        return;
    }
    if (n == 44) {
        float b1[3];
        chair_lo(b1);
        const float d[3] = {b1[0] - b0[0], b1[1] - b0[1], b1[2] - b0[2]};
        const int o1 = axis == 0 ? 2 : 0;
        check(axis >= 0 && fabsf(d[axis]) >= 50 && fabsf(d[1]) < 1.5f && fabsf(d[o1]) < 1.5f && moves_of() == O.size(),
              strfmt("the arrow dragged: the chair moved %.0f, %.0f, %.0f mm (X, Y, Z); %zu of its %zu polygons with a Move mark, picked %zu",
                     d[0], d[1], d[2], moves_of(), O.size(), disp_sel_.size()));
        pic("4_moved.png");
        snap_path = path_u8(dir / "4_studio_moved.png");
        line("studio picture 4_studio_moved.png");
    }
    if (n == 48) hist_undo();
    if (n == 52) {
        float b2[3];
        chair_lo(b2);
        const float e = fabsf(b2[0] - b0[0]) + fabsf(b2[1] - b0[1]) + fabsf(b2[2] - b0[2]);
        check(nm == marks0 && e < 1.5f, strfmt("Ctrl+Z: marks %zu (before %zu), the chair %.1f mm from where it was", nm, marks0, e));
        pic("5_move_undo.png");
    }
    // (S38d) Duplicate (Ctrl+D's) - a piece of the chair's polygons beside it, picked on Pieces (the probe goes on there,
    // ui_edit.cpp); Ctrl+Z; Make piece (the right button's) - at its place, the chair hidden; a quarter turn about its middle (as
    // the Pieces fields write it); Ctrl+Z twice
    static int cb_lo[3], cb_hi[3], ntri0 = 0, t_lo[3], t_hi[3];
    static size_t p0 = 0;
    static std::string sc0;
    auto piece_box = [&](int i, int* lo, int* hi, int* nt) {   // its triangles where it stands (its place and turn), mm
        for (int a = 0; a < 3; a++) lo[a] = 1 << 30, hi[a] = -(1 << 30);
        if (nt) *nt = 0;
        if (i < 0 || i >= (int)L.ed.pieces.size()) return false;
        const json& p = L.ed.pieces[i];
        const auto ft = L.fp_tris.find(p.value("from", std::string()));
        if (ft == L.fp_tris.end()) return false;
        float R[9];
        piece_rot(p.value("rx", 0), p.value("ry", 0), p.value("rz", 0), R);
        const int P[3] = {p.value("x", 0), p.value("y", 0), p.value("z", 0)};
        for (const MTri& t : ft->second)
            for (const MVert& c : t.v)
                for (int a = 0; a < 3; a++) {
                    const int w = (int)lroundf(P[a] + R[a * 3] * c.x + R[a * 3 + 1] * c.y + R[a * 3 + 2] * c.z);
                    lo[a] = std::min(lo[a], w);
                    hi[a] = std::max(hi[a], w);
                }
        if (nt) *nt = (int)ft->second.size();
        return !ft->second.empty();
    };
    auto from_lines = [&]() {
        std::string s;
        std::istringstream in(L.ed.script);
        std::string ln, prev;
        while (std::getline(in, ln)) {
            if (ln.rfind("from ", 0) == 0) s += "  " + prev + "\n  " + ln + "\n";
            prev = ln;
        }
        return s;
    };
    auto hides_of = [&]() {
        size_t c = 0;
        for (const json& mk : MK) {
            PolyKey q;
            if (poly_from(mk, q) && O.count(q) && sval(mk, "mark") == "hide") c++;
        }
        return c;
    };
    auto save = [&](const char* name) {
        if (FILE* t = fopen(path_u8(dir / name).c_str(), "wb")) {
            fwrite(L.ed.script.data(), 1, L.ed.script.size(), t);
            fclose(t);
        }
    };
    const int i_new = disp_dup_idx_;
    if (n == 54) {
        disp_sel_ = O;
        disp_twins_.clear();
    }
    if (n == 58) {
        for (int a = 0; a < 3; a++) cb_lo[a] = 1 << 30, cb_hi[a] = -(1 << 30);
        for (size_t i = 0; i < disp_keys_.size() && i < disp_mesh_.size(); i++)
            if (O.count(disp_keys_[i]))
                for (const MVert& v : disp_mesh_[i].v) {
                    const int c[3] = {v.x, v.y, v.z};
                    for (int a = 0; a < 3; a++) {
                        cb_lo[a] = std::min(cb_lo[a], c[a]);
                        cb_hi[a] = std::max(cb_hi[a], c[a]);
                    }
                }
        ntri0 = 0;
        for (const PolyKey& q : O) ntri0 += q.tq == 't' ? 1 : 2;
        p0 = L.ed.pieces.size();
        sc0 = L.ed.script;
        line(strfmt("the chair: %d..%d, %d..%d, %d..%d mm, %d triangles; pieces %zu", cb_lo[0], cb_hi[0], cb_lo[1], cb_hi[1], cb_lo[2], cb_hi[2], ntri0, p0));
        disp_dup_idx_ = -1;
        act_ask('D');   // Ctrl+D's (Edit > Duplicate)
    }
    if (n == 60 && sel_.k != K_PIECES && raw < 6000) {   // its jump to Pieces
        base++;
        return;
    }
    if (n == 66) {
        int lo[3], hi[3], nt = 0;
        const bool ok = piece_box(i_new, lo, hi, &nt);
        const json* p = i_new >= 0 && i_new < (int)L.ed.pieces.size() ? &L.ed.pieces[i_new] : nullptr;
        int d[3], ds = 0;
        for (int a = 0; a < 3; a++) {
            d[a] = lo[a] - cb_lo[a];
            ds = std::max(ds, abs((hi[a] - lo[a]) - (cb_hi[a] - cb_lo[a])));
        }
        check(sel_.k == K_PIECES && edit_sel_ == i_new && L.ed.pieces.size() == p0 + 1 && p && p->value("polys", 0) == (int)O.size() && ok &&
                  nt == ntri0 && ds <= 2 && d[0] >= 600 && abs(d[1]) <= 1 && abs(d[2]) <= 1,
              strfmt("Duplicate: on %s, piece %d picked (%d), pieces %zu (before %zu), %d polygons, %d triangles (the chair's %d), its box %d x %d x %d "
                     "(the chair's sizes off by %d mm) moved %d, %d, %d mm; at %d %d %d",
                     sel_.k == K_PIECES ? "Pieces" : "NOT Pieces", i_new, edit_sel_, L.ed.pieces.size(), p0, p ? p->value("polys", 0) : -1, nt, ntri0,
                     hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], ds, d[0], d[1], d[2], p ? p->value("x", 0) : 0, p ? p->value("y", 0) : 0,
                     p ? p->value("z", 0) : 0));
        line("its lines:\n" + from_lines() + "message: " + L.ed.msg);
        save("script_dup.txt");
        pic("6_dup.png");
        snap_path = path_u8(dir / "6_studio_dup.png");
        line("studio picture 6_studio_dup.png");
    }
    if (n == 70) hist_undo();
    if (n == 74) {
        check(L.ed.pieces.size() == p0 && L.ed.script == sc0, strfmt("Ctrl+Z: pieces %zu (before %zu), the script as before: %s", L.ed.pieces.size(), p0,
                                                                      L.ed.script == sc0 ? "yes" : "NO"));
        keep_view_next_ = true;
        select(Sel{L.c.file, K_DISPLAY, -1, -1});
    }
    if (n == 76 && sel_.k != K_DISPLAY && raw < 6000) {
        base++;
        return;
    }
    if (n == 82) {
        disp_sel_ = O;
        disp_twins_.clear();
    }
    if (n == 84) {
        disp_dup_idx_ = -1;
        act_ask('P');   // the right button's Make piece
    }
    if (n == 86 && sel_.k != K_PIECES && raw < 6000) {
        base++;
        return;
    }
    if (n == 92) {
        int lo[3], hi[3], nt = 0;
        const bool ok = piece_box(i_new, lo, hi, &nt);
        int e = 0;
        for (int a = 0; a < 3; a++) e = std::max(e, std::max(abs(lo[a] - cb_lo[a]), abs(hi[a] - cb_hi[a])));
        check(ok && e <= 2 && nt == ntri0 && hides_of() == O.size() && nm == marks0 + O.size() && edit_sel_ == i_new,
              strfmt("Make piece: piece %d picked (%d), its box %d..%d, %d..%d, %d..%d - the chair's to %d mm; the chair hidden %zu of %zu (marks %zu, before %zu)",
                     i_new, edit_sel_, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], e, hides_of(), O.size(), nm, marks0));
        line("its lines:\n" + from_lines() + "message: " + L.ed.msg);
        save("script_piece.txt");
        pic("7_piece.png");
        snap_path = path_u8(dir / "7_studio_piece.png");
        line("studio picture 7_studio_piece.png");
        for (int a = 0; a < 3; a++) t_lo[a] = lo[a], t_hi[a] = hi[a];
    }
    if (n == 96 && i_new >= 0 && i_new < (int)L.ed.pieces.size()) {   // a quarter turn about the up axis, as the Pieces fields write it
        json& p = L.ed.pieces[i_new];
        p["ry"] = p.value("ry", 0) + 1024;
        std::string err;
        if (pieces_to_script(L.ed.pieces, L.ed.script, err)) L.ed.pieces_src = L.ed.script;
        else line("the turn not written: " + err);
        L.ed.dirty_pieces = L.ed.dirty_script = true;
        L.ed.hist_next = "Probe: a quarter turn";
        room_mesh(L, true);
    }
    if (n == 102) {
        int lo[3], hi[3], nt = 0;
        const bool ok = piece_box(i_new, lo, hi, &nt);
        const float c0[3] = {(t_lo[0] + t_hi[0]) / 2.f, (t_lo[1] + t_hi[1]) / 2.f, (t_lo[2] + t_hi[2]) / 2.f};
        const float c1[3] = {(lo[0] + hi[0]) / 2.f, (lo[1] + hi[1]) / 2.f, (lo[2] + hi[2]) / 2.f};
        const float e = std::max(fabsf(c1[0] - c0[0]), std::max(fabsf(c1[1] - c0[1]), fabsf(c1[2] - c0[2])));
        const int sx = abs((hi[0] - lo[0]) - (t_hi[2] - t_lo[2])), sz = abs((hi[2] - lo[2]) - (t_hi[0] - t_lo[0]));
        check(ok && e <= 2.5f && sx <= 3 && sz <= 3,
              strfmt("a quarter turn: its box %d x %d x %d (before %d x %d x %d), its middle moved %.1f mm", hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2],
                     t_hi[0] - t_lo[0], t_hi[1] - t_lo[1], t_hi[2] - t_lo[2], e));
        pic("8_turned.png");
        snap_path = path_u8(dir / "8_studio_turned.png");
        line("studio picture 8_studio_turned.png");
    }
    if (n == 106) hist_undo();
    if (n == 110) hist_undo();
    if (n == 114) {
        check(L.ed.pieces.size() == p0 && L.ed.script == sc0 && nm == marks0,
              strfmt("Ctrl+Z twice: pieces %zu (before %zu), marks %zu (before %zu), the script as before: %s", L.ed.pieces.size(), p0, nm, marks0,
                     L.ed.script == sc0 ? "yes" : "NO"));
        keep_view_next_ = true;
        select(Sel{L.c.file, K_DISPLAY, -1, -1});
    }
    if (n == 116 && sel_.k != K_DISPLAY && raw < 6000) {
        base++;
        return;
    }
    if (n == 124) {
        const std::set<PolyKey> d = drawn();
        size_t back = 0;
        for (const PolyKey& q : O) back += d.count(q);
        check(back == O.size(), strfmt("back on Display: of the chair drawn %zu of %zu", back, O.size()));
        pic("9_back.png");
    }
    if (n == 126) {
        line(strfmt("fails %d", fails));
        if (FILE* t = fopen(path_u8(dir / "obj_probe.txt").c_str(), "w")) {
            fputs(obj_log_.c_str(), t);
            fclose(t);
        }
        obj_probe_n_ = -1000;
    }
}

// 16.11.2026 (S68, the audit's B11: what Display shows was eight switches in three places; the panel's four ticks are one list
// over the view, next to Dynamic). Its button says what is on besides the usual (the highlight on, the rest off): Show, Show: all,
// Show: hidden, not in the set ... The list stays open while its ticks are set
void App::disp_show_list(float w) {
    std::string cur;
    auto add = [&](bool on, const char* s) {
        if (on) cur += (cur.empty() ? "" : ", ") + std::string(s);
    };
    add(!disp_hl_, "no highlight");
    add(disp_show_all_, "all");
    add(disp_ghost_, "hidden");
    add(disp_other_, "not in the set");
    ImGui::SetNextItemWidth(w);
    const bool open = ImGui::BeginCombo("###dshow", cur.empty() ? "Show" : ("Show: " + cur).c_str(), ImGuiComboFlags_HeightLargest);
    if (!open && ImGui::IsItemHovered())
        ImGui::SetTooltip("What Edit Mesh's view shows besides the room as it is drawn:\nHighlight %s, Show all %s, Show hidden %s, Not in the set %s",
                          disp_hl_ ? "on" : "off", disp_show_all_ ? "on" : "off", disp_ghost_ ? "on" : "off", disp_other_ ? "on" : "off");
    if (!open) return;
    checkbox("Highlight", &disp_hl_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("What marks and rules do to polygons:\nred hidden, yellow moved (Pull, Push, Move), blue two-sided or side only, purple behind a higher layer,\n"
                          "green kept; grey-violet - Not in the set; white - picked;\ncyan - where what the script's last change took away stood (Script: Page through)");
    checkbox("Show all###dshowall", &disp_show_all_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Every polygon of every group drawn at once, what the room hides too (outlined: red hidden,\n"
                          "orange cut, grey-violet Not in the set). A click picks a polygon with the ones at its place;\n"
                          "Marks - At this place: which of them are drawn. The view only: off - the room as it is drawn");
    checkbox("Show hidden", &disp_ghost_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Outline what is not drawn (and let it be picked):\nred - a mark or a rule hides it, orange - the cut of Original");
    checkbox("Not in the set###dother", &disp_other_);   // 08.11.2026 (S16, D6): was "Other pieces"
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Outline the groups the room's set does not draw (and let them be picked):\nShow of their groups draws them");
    ImGui::EndCombo();
}

void App::disp_panel(Loaded& L) {
    disp_open(L);
    const StoryNow& SNow = story_of(L);   // 13.11.2026 (S49)
    calc_tick(L);   // 4.6
    RoomEdit& E = L.ed;
    json& D = E.disp;
    disp_twin_hov_ = PolyKey();   // the row of At this place under the mouse: this frame's
    if (!tw_probe_.empty() && tw_probe_n_ >= 0) twin_probe(L);   // --twin-probe <dir> (checks)
    if (!shot_probe_.empty() && shot_probe_n_ >= 0) shot_probe(L);   // --shot-probe <dir> (checks, ui_script_vm.cpp)
    if (!incam_probe_.empty() && incam_probe_n_ >= 0) incam_probe(L);   // --incam-probe <dir> (checks, S96): In camera N of the Marks
    if (!mcam_probe_.empty() && mcam_probe_n_ >= 0) mcam_probe(L);   // --movecam-probe <dir> (checks, S97): a moving camera in Edit Mesh
    if (!csplit_probe_.empty() && csplit_probe_n_ >= 0) csplit_probe(L);   // --camsplit-probe <dir> (checks, S98): the camera left, the studio right
    if (!cmerge_probe_.empty() && cmerge_probe_n_ >= 0) cmerge_probe(L);   // --cammerge-probe <dir> (checks, S99): Cameras on Edit Mesh
    if (!dwalk_probe_.empty() && dwalk_probe_n_ >= 0) dwalk_probe(L);   // --doorwalk-probe <dir> (checks, S100): through the doors walking
    if (!cfill_probe_.empty() && cfill_probe_n_ >= 0) cfill_probe(L);   // --cutfill-probe <dir> (checks, S102): the cutscenes' static pieces
    if (!bview_probe_.empty() && bview_probe_n_ >= 0) bview_probe(L);   // --bakeview-probe <dir> (checks, S103): Original as the game draws it baked
    if (!sm_probe_.empty() && sm_probe_n_ >= 0) smooth_probe(L);   // --smooth-probe <dir> (checks, S113): the bake's smoothing in the views
    if (!cside_probe_.empty() && cside_probe_n_ >= 0) cutside_probe(L);   // --cutside-probe <dir> (checks, S106): one-sided in Original and the bars
    if (!ppoly_probe_.empty() && ppoly_probe_n_ >= 0) ppoly_probe(L);   // --piecepolys-probe <dir> (checks, S104): a placed piece's polygons
    if (!out_probe_.empty() && out_probe_n_ >= 0) out_probe(L);   // --out-probe <dir> (checks, S38a)
    if (!obj_probe_.empty() && obj_probe_n_ >= 0) obj_probe(L);   // --obj-probe <dir> (checks, S38b)
    if (!scene_probe_.empty() && scene_probe_n_ >= 0) scene_probe(L);   // --scene-probe <dir> (checks, ui_script_vm.cpp)
    if (!play_probe_.empty() && play_probe_n_ >= 0) play_probe(L);   // --play-probe <dir> (checks, S57, ui_script_vm.cpp)
    if (!sp_probe_.empty() && sp_probe_n_ >= 0) sp_probe(L);   // --scnpages-probe <dir> (checks, S48, ui_script_vm.cpp)
    if (disp_pick_req_)   // 13.11.2026 (S51): --disp-pick <gp> (checks) - the whole group picked, as a double click in Mesh groups
        for (const auto& g : disp_.groups)
            if (g.gp == disp_pick_req_) {
                disp_sel_.clear();
                for (int i = 0; i < g.nt; i++) disp_sel_.insert(PolyKey{g.gp, 't', i});
                for (int i = 0; i < g.nq; i++) disp_sel_.insert(PolyKey{g.gp, 'q', i});
                disp_pick_req_ = 0;
                break;
            }
    // 05.12.2026 (S104): Pick its polygons of a placed piece (Pieces) - the polygons of its copy, once the view has them
    if (disp_pick_req_ && piece_copy_key(disp_pick_req_)) {
        std::set<PolyKey> s;
        for (const PolyKey& q : disp_all_keys_)
            if (q.tq && q.gp == disp_pick_req_) s.insert(q);
        if (!s.empty()) {
            disp_sel_ = std::move(s);
            disp_twins_.clear();
            disp_gsel_ = disp_pick_req_;
            disp_pick_req_ = 0;
        } else if (frame_no - disp_pick_at_ > 90) {
            say_no(L.ed, "Its polygons are not in the view now: the piece is not placed at this state of the room");
            disp_pick_req_ = 0;
        }
    }
    if (!disp_probe_.empty()) {   // --disp-probe <json> (checks): through the first camera, a mark, a piece, a rule, a cut, the bake
        disp_probe_n_++;
        if (disp_probe_n_ == 3 && disp_shot_ >= 0) disp_look(L, disp_shot_);
        if (disp_probe_n_ == 6 && disp_.groups.size() > 4 && view_cam_ >= 0) {
            const int r = disp_rec_of(L, disp_shot_);
            json m = poly_json(PolyKey{disp_.groups[1].gp, 'q', 0});
            m["mark"] = "hide";
            D["marks"].push_back(m);
            json c = poly_json(PolyKey{disp_.groups[2].gp, 'q', 0});
            c["shot"] = r;
            c["cut"] = true;
            D["cut"].push_back(c);
            c = poly_json(PolyKey{disp_.groups[3].gp, 0, -1});
            c["shot"] = r;
            c["cut"] = false;
            D["cut"].push_back(c);
            D["shot_cut"][std::to_string(r)] = json{{"near", 200}, {"radius", 300}};
            D["pieces"].push_back(json{{"gp", hex_up(disp_.groups[4].gp, 6)}, {"show", "never"}});
            D["rules"]["DC_ORIG_VZ_LIVE"] = "0";
            disp_ghost_ = true;
        }
        if (disp_probe_n_ == 12) {
            std::string err;
            const bool ok = disp_save_room(L, err, u8path(disp_probe_));
            FILE* t = fopen((disp_probe_ + ".txt").c_str(), "w");
            if (t) {
                fprintf(t, "save %s %s\nview_cam %d shot %d rec %d mode %d\nall %d drawn %d hidden %d cut %d marks %d\n", ok ? "ok" : "FAILED",
                        err.c_str(), view_cam_, disp_shot_, disp_rec_of(L, disp_shot_), disp_mode_, (int)disp_all_.size(), (int)disp_vis_.size(),
                        (int)disp_hidden_.size(), (int)disp_cutv_.size(), (int)arr_of(D, "marks").size());
                fclose(t);
            }
            calc_probe_ = 1;   // 4.6: then the game's calculation
        }
        if (calc_probe_ == 1) calc_probe(L);
    }
    if (!fx_probe_.empty() && fx_probe_n_ >= 0) fx_probe(L);   // --fx-probe <dir> (checks): the marks' moves for real
    if (!layer_probe_.empty() && layer_probe_n_ >= 0) layer_probe(L);   // --layer-probe <dir> (checks, S39): the pieces' layers
    if (!lift_probe_.empty() && lift_probe_n_ >= 0) lift_probe(L);   // --lift-probe <dir> (checks, S60): the layers' hides by the show above
    if (!cb_probe_.empty() && cb_probe_n_ >= 0) calc_bake_probe(L);   // --calc-bake-probe <dir> (checks): the calculation with the bake
    if (!dec_probe_.empty() && dec_probe_step_ < 100) dec_probe(L);   // --dec-probe <dir> (checks, S28): the rules' decisions of the saves
    if (!pb_probe_.empty() && pb_probe_n_ >= 0) packbake_probe(L);   // --packbake-probe <dir> (checks, S116; S118): Save into the package
    if (!emn_probe_.empty() && emn_n_ >= 0) emnoise_probe(L);   // --emnoise-probe <dir> (checks, S118): every room's edits with no change
    if (!dbl_bake_.empty() && dbl_bake_n_ >= 0) doubles_bake_all(L);   // --doubles-bake <dir> (S180): the doubles into every bake
    if (!lbody_list_.empty() && lbody_n_ >= 0) late_body_list_all(L);   // --late-body-list <dir> (S181): the body of a later state
    const json& X = disp_.ex.j;   // the game's export of the room
    const fs::path dir = bake_dir();
    const fs::path bout = room_bake_out(disp_.st, "display");   // (S118) where Save writes: RoomBake's; a public studio's - the package's edit_mesh.json
    const bool in_mod = bakes_in_mod();
    const ImVec4 dim(0.62f, 0.64f, 0.68f, 1), warn(1.0f, 0.62f, 0.3f, 1), good(0.45f, 0.88f, 0.55f, 1), gold(1.0f, 0.86f, 0.4f, 1),
        blue(0.55f, 0.8f, 1.0f, 1);
    // ---- the room, its bake, the game's export
    std::string why;
    const std::string state = bake_state(disp_.file.is_object() ? &disp_.file : nullptr, disp_.ex.ok ? &disp_.ex : nullptr, disp_.groups, why,
                                         calc_dec_live() && calc_dec_ready_ ? calc_dec_fnv_ : std::string(), (int)calc_dec_.size());   // (S93) none drawn: none to compare
    const bool dirty = E.disp != E.disp_saved;
    ImGui::Text("ST%s", disp_.st.c_str());
    ImGui::SameLine();
    // 08.11.2026: the game's auto-bake of every room (its made_by; WORK_2026-11-03_QOL\s1108\autobake) - the player's after a Save
    const bool auto_bk = state == "Baked" && disp_.file.is_object() && disp_.file.value("made_by", std::string()) == "DinoCrisisME auto-bake" &&
                         !(in_mod && disp_.file_mod);   // (S118) the base's: with a mod's edits over it, not
    ImGui::TextColored(state == "Baked" ? good : state == "Not baked" ? dim : warn, "%s%s", auto_bk ? "Auto-baked" : state.c_str(), dirty ? ", changed" : "");
    if (!why.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", why.c_str());
    else if (auto_bk && ImGui::IsItemHovered())
        ImGui::SetTooltip("Baked automatically: the groups that stand still drawn always, no marks of yours.\nThe game takes it; Save makes it yours");
    else if (ImGui::IsItemHovered())   // (S70) it was on Back to saved
        ImGui::SetTooltip("%s", (in_mod ? "Save (Ctrl+S) writes your edits of the room into your mod: " +
                                              (!bout.empty() ? bake_where(bout) : std::string("no mods folder chosen yet"))
                                        : "Save (Ctrl+S) bakes the room for the game: " +
                                              (!bout.empty() ? bake_where(bout) : std::string("RoomBake folder not chosen yet"))).c_str());
    // 10.12.2026 (S118): a public studio - the room as the game installed has it (the base: his bake in the game), with your mod's
    // edits over it when it has some (Save writes them: only what differs from the base); other packages that are on with edits of
    // the room - the game lays theirs too (orange, looked at once a second). His studio (RoomBake's bakes, the mod's own data) - only
    // when mods have edits of the room: the dev game lays them over RoomBake's (orange)
    {
        static std::string over_key;
        static std::vector<std::string> over;
        static double over_t = -10;
        const std::string key = disp_.st + "\n" + set_.mods + "\n" + set_.work + (in_mod ? "\n1" : "\n0");
        if (key != over_key || ImGui::GetTime() - over_t > 1.0) {
            over_key = key;
            over_t = ImGui::GetTime();
            over = room_mesh_mods(disp_.st);
        }
        std::string who;
        for (const std::string& s : over) who += (who.empty() ? "" : ", ") + s;
        const std::string base = disp_.file_base.empty() ? std::string("none")
                                 : disp_.file_base == "the game's" ? std::string("the game's")
                                                                   : disp_.file_base.rfind("RoomBake", 0) == 0 ? std::string("RoomBake's") : disp_.file_base;
        if (in_mod && (disp_.file.is_object() || disp_.file_mod)) {
            ImGui::SameLine();
            const std::string lab = disp_.file_mod ? "(your mod's edits)" : "(" + base + ")";
            if (over.empty()) ImGui::TextDisabled("%s", lab.c_str());
            else ImGui::TextColored(warn, "%s", lab.c_str());
            if (ImGui::IsItemHovered()) {
                const std::string from = disp_.file_base.empty() ? std::string("the room with no bake (the game has none of it)")
                                         : disp_.file_base == "the game's" ? std::string("the game's room (DinoCrisisME.exe)")
                                                                           : disp_.file_base;
                std::string t = disp_.file_mod ? "Your mod's edits of the room: " + bake_where(bout) + ", over " + from +
                                                     ".\nSave (Ctrl+S) writes them there - only what differs from it"
                                               : "The base: " + from + " - your mod has no edits of this room.\n" +
                                                     "Save (Ctrl+S) writes what you change into your mod" +
                                                     (bout.empty() ? std::string() : " (" + bake_where(bout) + ")") + "; the game's room stays as it is";
                if (!over.empty()) t += "\nThe game lays the edits of " + who + " too (on in Mods): the mods in their order, a later one's over an earlier one's";
                ImGui::SetTooltip("%s", t.c_str());
            }
        } else if (!in_mod && !over.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(warn, "%s", "(mods change it)");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", ("The game lays the edits of " + who + " over RoomBake's bake of this room:\n"
                                         "rooms\\ST" + disp_.st + "\\edit_mesh.json, on in Mods.\n"
                                         "Save (Ctrl+S) writes RoomBake's (" + bake_where(bout) + ")").c_str());
        }
    }
    if (!disp_.err.empty()) {   // (S118) a file of the room's bake that does not read
        ImGui::SameLine();
        ImGui::TextColored(warn, "%s", "(does not read)");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", disp_.err.c_str());
    }
    // 08.11.2026 (S17, D3: one Save): the room's bake is saved by the header's Save (Ctrl+S) with every other change.
    // 16.11.2026 (S70, the audit's B13): Back to saved of this row is To last save of the header's Revert (each change since the
    // last save goes; Undo brings them back)
    // 03.12.2026 (S99): its Cameras are the room's cameras.json - To last save takes them back too, To the game... them only
    revert_saved_decl(dirty || E.dirty_cams, "Each change of Edit Mesh (and of its cameras) since the last save goes.", [this, &L] {
        if (L.ed.dirty_cams) edit_to_saved(L, 4);
        L.ed.hist_next = "Edit Mesh: back to saved";
        L.ed.disp = L.ed.disp_saved;
    });
    const bool cams_mod = fs::exists(room_mods_dir(*L.c.file) / "cameras.json");
    revert_decl("cameras.json", cams_mod || E.dirty_cams,
                cams_mod ? "cameras.json leaves mods: the room's cameras as in the game (the rest of Edit Mesh stays)."
                         : "The cameras' unsaved changes go: the room's cameras as in the game (the rest of Edit Mesh stays).",
                [this, &L] { revert_edit(L, 4); });
    ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 70);
    panel_pop_button();   // 07.11.2026: the whole panel in a window of its own (ui_view.cpp)
    game_reads_line(0);   // 15.11.2026 (S67, the audit's B10): does the game of Game and folders read this RoomBake
    if (disp_.ex.ok) {
        const bool settings = sval(X, "data") == "settings";
        if (settings) ImGui::TextColored(dim, "Game export %s: the rules of the room", disp_.ex.made.c_str());
        else ImGui::TextColored(dim, "Game export %s: %d shots, %d decisions", disp_.ex.made.c_str(), (int)arr_of(X, "shots").size(), (int)disp_.ex.dec.size());
        if (ImGui::IsItemHovered()) {
            std::string tip = settings ? "The rules of the room as the game has them now (read without the game running).\n"
                                         "The shots, the sets and what the rules do to polygons come from the game\n"
                                         "(the room on screen in Test in game, or its calculation); the game takes a bake of these rules too."
                                       : "The shots, the sets and the decisions of the rules by polygon, made by the game.";
            const json um = X.contains("user_marks") ? X["user_marks"] : json::object();
            if (!arr_of(um, "zfsel").empty() || !arr_of(um, "twosided").empty())
                tip += strfmt("\nThe player's marks in the game: Z-fight %d, two-sided %d", (int)arr_of(um, "zfsel").size(), (int)arr_of(um, "twosided").size());
            ImGui::SetTooltip("%s", tip.c_str());
        }
    } else if (!bakes_in_mod()) {   // 30.12.2026 (S208): the export is RoomBake's - a public studio has none and needs none
        ImGui::TextColored(warn, "No export of the game for this room yet");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The game writes RoomBake/export/ST%s.json.\nUntil then the room is what the studio puts together,\nthe rules show their "
                              "default and a save is a draft.%s",
                              disp_.st.c_str(), disp_.ex.err.empty() || disp_.ex.err.rfind("cannot read", 0) == 0 ? "" : ("\n" + disp_.ex.err).c_str());
    }
    // 13.11.2026 (S49, the player and the main session: "what is dynamic, what hides there and what does not"): what the room's
    // script does to its pieces - a line here, the Story column of Mesh groups
    auto dyn_col = [&](const std::string& lab) {
        return lab == "never" ? warn : lab == "hides" || lab == "swap" ? gold : lab == "shows" || lab == "prop" ? blue : dim;
    };
    auto pick_groups = [&](const std::set<uint32_t>& gs) {
        disp_sel_.clear();
        disp_twins_.clear();
        for (const BakeGroup& g : disp_.groups) {
            if (!gs.count(g.gp)) continue;
            for (int i = 0; i < g.nt; i++) disp_sel_.insert(PolyKey{g.gp, 't', i});
            for (int i = 0; i < g.nq; i++) disp_sel_.insert(PolyKey{g.gp, 'q', i});
        }
    };
    {
        const RoomDyn& Y = SNow.dyn;
        if (!Y.ok) ImGui::TextColored(dim, "Story: %s", Y.err.empty() ? "no script" : Y.err.c_str());
        else {
            std::map<std::string, int> n;
            std::set<uint32_t> story, never;
            for (const BakeGroup& g : disp_.groups) {
                std::string lab = room_dyn_label(Y, g.gp);
                if ((lab.empty() || lab == "never") && !SNow.ev_show_slots.empty() && group_dyn_word(L, g.gp) == "event") lab = "event";   // (S53)
                if (lab.empty()) continue;
                n[lab]++;
                (lab == "never" ? never : story).insert(g.gp);
            }
            std::string t;
            for (const char* k : {"hides", "shows", "prop", "swap", "moves", "flags", "story", "event"})
                if (n[k]) t += strfmt("%s%d %s", t.empty() ? "" : ", ", n[k], k);
            ImGui::TextColored(story.empty() ? dim : blue, "Story: %s%s", story.empty() ? "no group the story changes" : t.c_str(),
                               SNow.note.empty() ? "" : " (the disc's script)");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("What the room's script does to its groups (the Story column of Mesh groups), read from %s:\n"
                                  "  hides - an event hides it for good (it is seen at the start)\n"
                                  "  shows - an event shows it later (hidden or not there at the start)\n"
                                  "  prop - a scene puts it in, then hides it\n"
                                  "  The game leaves these three to the story, as 1.07 did: a bake that draws a group always\n"
                                  "  does not hold them (the game's rule of 13.11)\n"
                                  "  swap - an event puts it in a slot, or takes its slot (removes it or puts another group there)\n"
                                  "  moves - the script moves or turns it while she is in the room\n"
                                  "  flags - a version of the room: seen at entry in some story states, not in all\n"
                                  "  story - an event shows or hides its slot, no shot does\n"
                                  "  event - every shot hides its slot, only an event shows it (its cutscene)\n"
                                  "  never - no shot and no event shows it: the game does not draw it\n"
                                  "Routines %d: %d init, %d of the shots, %d of the events; %d start states from %d flag tests%s%s",
                                  SNow.edited ? "the script as edited" : "the disc's script", Y.subs, Y.n_init, Y.n_shot, Y.n_event, Y.states,
                                  Y.flag_tests, SNow.note.empty() ? "" : "\n", SNow.note.c_str());
            if (!story.empty()) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Pick###dynpick")) pick_groups(story);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick the polygons of every group the story changes (Only picked: those alone)");
            }
            if (!never.empty()) {
                std::string nv;
                for (uint32_t g : never) nv += (nv.empty() ? "" : " ") + hex_up(g, 6);
                ImGui::TextColored(warn, "Never seen in the game: %s", nv.c_str());
                if (ImGui::IsItemHovered()) {
                    std::string tip = "No shot and no event of the script shows them: the routines of every camera hide their slots\n"
                                      "(or they are hidden from the start). A change of them is not seen in the game - to show them,\n"
                                      "the routines of the shots that hide them are to show their slots (SHOW 3 <slot> = 1, not = 0)";
                    for (uint32_t g : never) {
                        auto it = Y.never_of.find(g);
                        if (it == Y.never_of.end()) continue;
                        std::string sl;
                        for (int x : it->second) sl += (sl.empty() ? "" : ", ") + std::to_string(x);
                        tip += "\n" + hex_up(g, 6) + ": slot " + sl;
                    }
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Pick###dynnever")) pick_groups(never);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick their polygons");
            }
            // slots never seen whose groups the game shows in other slots (the main session's ST10B chairs of the player's script:
            // a piece of the Pieces list is a slot)
            std::string part, pg;
            std::set<uint32_t> pgs;
            for (const auto& [sl, gs] : Y.never) {
                bool all = true;
                for (uint32_t g : gs) all = all && room_dyn_never(Y, g);
                if (all) continue;
                part += (part.empty() ? "" : ", ") + std::to_string(sl);
                for (uint32_t g : gs)
                    if (!room_dyn_never(Y, g)) pgs.insert(g);
            }
            if (!part.empty()) {
                for (uint32_t g : pgs) pg += (pg.empty() ? "" : " ") + hex_up(g, 6);
                ImGui::TextColored(warn, "Never seen in the game: slot %s (%s, seen in other slots)", part.c_str(), pg.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("No shot and no event of the script shows these slots: the routines of every camera hide them\n"
                                      "(or they are hidden from the start). Their pieces are not seen in the game (the Room tab,\n"
                                      "Placed pieces: Never seen); the same groups stand in other slots the game shows. To show\n"
                                      "them, the routines of the shots that hide them are to show the slots (SHOW 3 <slot> = 1, not = 0)");
            }
        }
    }
    // 09.11.2026 (S28, the player's (a) "the calculation on saves"): the rules' decisions of a room with none in its export
    // 30.11.2026 (S93): with none of the calculation's own here, the ones the room's bake holds (the view and Save use them)
    if (dev_panels() && !disp_ex_dec_ && ((calc_on_ && calc_.setup().ok) || calc_dec_kept())) {   // (S140) for the checks only
        const std::string none = !calc_on_ ? std::string("Ask the game off") : !calc_.setup().ok ? std::string("no copy of the game")
                                 : calc_saves_.empty() ? std::string("no save of this room")
                                 : calc_dec_used() && calc_dec_ready_ ? std::string("the game drew the room from none of its saves")
                                 : strfmt("calculating, %d of %d answers", calc_dec_got_, (int)calc_dec_ask_.size());
        if (calc_dec_kept())
            ImGui::TextColored(calc_dec_used() && calc_dec_ready_ ? warn : dim, "Rules' decisions: %d, kept in the bake (%s)",
                               (int)disp_kept_dec_.size(), none.c_str());
        else if (calc_saves_.empty()) ImGui::TextColored(dim, "Rules' decisions: none, no save of this room");
        else if (calc_dec_used() && calc_dec_saves_ == 0 && calc_dec_ready_)
            ImGui::TextColored(warn, "Rules' decisions: none, the game drew the room from none of its saves");
        else if (calc_dec_used())
            ImGui::TextColored(dim, "Rules' decisions: %d, calculated on %d saves%s", (int)calc_dec_.size(), calc_dec_saves_, calc_dec_ready_ ? "" : " (again...)");
        else ImGui::TextColored(dim, "Rules' decisions: calculating (%d of %d answers)", calc_dec_got_, (int)calc_dec_ask_.size());
        if (ImGui::IsItemHovered()) {
            std::string tip = "The export of the room has no decisions of DC_ZF_CONSOLE, DC_ROOM_DUP_ORDER\n"
                              "and the rules of versions and twins: the game's calculation makes them on the room's saves\n"
                              "(the newest 10, each in Original and Modern, with the rules set here).";
            if (calc_dec_kept()) {   // (S93)
                tip += strfmt("\nNone of its own here now (%s): the view and Save use the %d decisions\n"
                              "the room's bake holds, and Save keeps them all (the ones a rule set off here\n"
                              "or a mark of yours leaves out of the game stay held in the bake).", none.c_str(), (int)disp_kept_dec_.size());
                const json& took = arr_of(disp_kept_cd_, "took");
                if (!took.empty()) tip += "\nThe bake's were made from:";
                for (size_t i = 0; i < took.size() && i < 6; i++)
                    if (took[i].is_string()) tip += "\n  " + took[i].get<std::string>();
                tip += "\nA save of the room in the game makes new ones.";
            } else if (calc_dec_used()) {
                int pull = 0, push = 0, twin = 0, hide = 0;
                for (const ExpDecision& d : calc_dec_) {
                    if (d.act == "pull") pull++;
                    else if (d.act == "push") push++;
                    else if (d.act == "twin_lose") twin++;
                    else hide++;
                }
                tip += strfmt("\nPull %d, push %d, twin %d, hide %d; from:", pull, push, twin, hide);
                for (const std::string& s : calc_dec_took_) tip += "\n  " + s;
                tip += "\nSave bakes them: the game then leaves its static rules off in this room\n"
                       "and uses these in every shot. A shot no save looks from gets none of its own:\n"
                       "save in the room there for more. Ask the game off: the ones the bake holds.";
            }
            if (!calc_dec_kept() && !calc_dec_live() && (calc_saves_.empty() || (calc_dec_used() && calc_dec_ready_))) {   // (S93)
                tip += "\nWith none, Save bakes your marks and layers only, and the game keeps its static\n"
                       "rules off in a room the Studio baked: a polygon no mark of yours fixes may z-fight.\n"
                       "The calculation takes the room's saves from:";
                for (const auto& sd : calc_.setup().save_dirs) tip += "\n  " + path_u8(sd.first);
            }
            ImGui::SetTooltip("%s", tip.c_str());
        }
    }
    // 10.12.2026 (S116, the player: "the public version of the studio ... bakes the changes it puts into the mods folder"): a studio
    // with no RoomBake writes into the mod - no RoomBake folder asked for here (one chosen makes it bake there, as his studio).
    // (S118) only what differs from the game's room: the game lays it over the room as the installer made it
    if (dir.empty()) {
        ImGui::TextDisabled("%s", "Save writes your edits of the room into your mod");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", ("No RoomBake folder: Save (Ctrl+S) writes what you change of the room into your mod" +
                                     (bout.empty() ? std::string(" (choose the mods folder first)") : " (" + bake_where(bout) + ")") +
                                     " - only what differs from the game's room; the game lays it over its room").c_str());
    }
    // ---- the view: Original - through a camera of the game (4:3) with the cut in front of it, Modern - free; one room for both
    ImGui::Separator();
    const std::vector<CameraRec> cams = cams_now(L.c);
    if (view_cam_ >= 0 && view_cam_ < (int)cams.size()) disp_shot_ = view_cam_;   // the camera the view looks through is the shot
    if (disp_shot_ >= (int)cams.size()) disp_shot_ = -1;
    // 02.12.2026 (S97, the player: "why not put it into Edit Mesh... to look at the cameras there too, the animated ones, as they
    // track the character or follow it... play that too, and the same functions for them"): every camera of the room as the views
    // of game_cams, the moving ones too (with Regina at the middle of its zones; Play - she walks through its zone)
    const std::vector<GameCam> gviews = game_cams(L.c);   // (a copy: room_cam_at may build the list again)
    if (disp_shot_ < 0)
        for (int k = 0; k < (int)cams.size() && disp_shot_ < 0; k++)
            if (fixed_rec(cams[k])) disp_shot_ = k;
    for (size_t i = 0; i < gviews.size() && disp_shot_ < 0; i++)   // no fixed one: the first that can be looked through
        if (gviews[i].ok) disp_shot_ = gviews[i].recs[0];
    disp_mode_ = view_cam_ >= 0 && view_cam_ < (int)cams.size() ? 0 : 1;
    int mode = disp_mode_;
    ImGui::RadioButton("Original", &mode, 0);
    // 02.12.2026 (S98, the player: "the camera picked, on the left the view from the camera, on the right the studio's view")
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("On the left the room through a camera of the game, with the cut in front of the camera;\n"
                          "on the right the studio's own view, to pick the polygons in (O over the view)");
    ImGui::SameLine();
    ImGui::RadioButton("Modern", &mode, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The studio's view alone (O over the view).\nThe room is one for both modes: what you set, both show");
    if (mode != disp_mode_) {
        if (mode == 0 && disp_shot_ >= 0) disp_look(L, disp_shot_);
        else if (mode == 1) view_cam_ = -1;
        disp_mode_ = view_cam_ >= 0 ? 0 : 1;
    }
    // 03.12.2026 (S99, the player: "merge Cameras with Edit Mesh"): the cameras of the room in both modes - a click looks through one
    // on the left, the picked fixed one is moved there and in the studio's view (ui_cams.cpp disp_cams; was a list in Original only)
    disp_cams(L, gviews);
    // 16.11.2026 (S68, the audit's B11): Highlight, Show all, Show hidden, Not in the set - the Show list over the view
    // (disp_show_list, next to Dynamic)
    // 13.11.2026 (S53): no "Box picks behind" - a box always picks every polygon under it (disp_box_through_)
    // 02.12.2026 (S97): the record of the cut's camera - the shot's; in Page through the room's camera of the shot at the tick
    int ccam = disp_cut_cam(L);
    if (ccam >= (int)cams.size()) ccam = -1;
    const int rec = ccam >= 0 ? disp_rec_of(L, ccam) : -1;
    const std::vector<int> recs = ccam >= 0 ? cam_recs(L, ccam) : std::vector<int>();   // 06.12.2026 (S105): all the records of its camera
    // the rules of the game: the values, the catalog by env
    const auto game = disp_game_rules();
    if (!D.contains("rules") || !D["rules"].is_object()) D["rules"] = json::object();
    std::map<std::string, const json*> cat;
    if (disp_cat_.is_array())
        for (const json& e : disp_cat_)
            if (!sval(e, "env").empty()) cat[sval(e, "env")] = &e;
    auto pick_list = [&](const std::vector<PolyKey>& v) {   // 4.6: pick what a number of the game's calculation counts
        disp_sel_.clear();
        for (const PolyKey& k : v) disp_sel_.insert(k);
        if (!v.empty()) disp_gsel_ = v[0].gp;
        disp_ghost_ = true;   // what is not drawn is outlined
    };
    scr_panel(L);   // 06.11.2026 (R5/R6): the room's script tick by tick, its scenes (ui_script_vm.cpp)
    // ---- 4.6: what the game does to the room (a copy of the dev game draws it from a save of the room)
    // 07.11.2026: each section with Pop out at the right of its header - in a window of its own (ui_view.cpp: cat_begin)
    // 07.11.2026 (player: "the interface is awful... overcomplicated"): Page through - the timeline only (with the marks of the room)
    if (!scr_on_ && dev_panels() && cat_begin(kCatCalc, "What the game does###dcalc", 0)) {   // (S65) folded at first; (S140) for the checks only
        const CalcSetup& cs = calc_.setup();
        checkbox("Ask the game###dcon", &calc_on_);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A copy of the dev game draws this room without a screen, from a copy of a save of the room,\n"
                              "with the rules set here, and says what it does to each polygon%s%s",
                              cs.note.empty() ? "" : ".\nIts copy: ", cs.note.c_str());
        if (calc_on_) {
            ImGui::SameLine();
            checkbox("As the game draws###dcdraw", &calc_draw_);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The view leaves out what the game does not draw: what its rules and its walk leave out;\n"
                                  "in Original, through the camera it was asked with, what that camera cuts too.\n"
                                  "Your marks, Keep and Show of the groups win. Show hidden outlines it");
            // 08.11.2026: the game's answer with the bake (calc_bake_make)
            if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("With the bake").x + 48) ImGui::SameLine();
            checkbox("With the bake###dcbake", &calc_bake_);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The game draws the room with its bake as Save would make it now: your marks, moves and pieces,\n"
                                  "not saved yet too - as the dev game draws a baked room. Off: the rules only, as with no bake.\n"
                                  "Off also shows Original through a room camera as the console draws it: the depth H/2 cuts, its rules and set.\n"
                                  "Its back faces either way: in Original the game draws every texture one-sided, only your marks keep a back");
            if (calc_bake_ && !calc_bake_err_.empty()) ImGui::TextColored(warn, "No bake for the game: %s", calc_bake_err_.c_str());
        }
        if (!calc_on_) {
        } else if (!cs.ok) {
            ImGui::TextColored(warn, "%s", cs.err.empty() ? "No copy of the game for the calculation" : cs.err.c_str());
        } else if (calc_saves_.empty()) {
            ImGui::TextColored(dim, "No save of this room");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Save in the game in ST%s (any slot): the saves of the dev, of Play_Dev, of the game\nand RoomBake/saves are looked at", disp_.st.c_str());
        } else {
            const CalcSave* sv = &calc_saves_[0];
            for (const CalcSave& c : calc_saves_)
                if (path_u8(c.path) == calc_pick_) sv = &c;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("###dcsave", sv->label.c_str(), ImGuiComboFlags_HeightLargest)) {   // (S92) every save shown
                for (size_t i = 0; i < calc_saves_.size(); i++) {
                    ImGui::PushID((int)i);
                    if (ImGui::Selectable(calc_saves_[i].label.c_str(), &calc_saves_[i] == sv)) calc_pick_ = i ? path_u8(calc_saves_[i].path) : std::string();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(calc_saves_[i].path).c_str());
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The save the game draws the room from (a copy of it); the newest unless you choose");
            bool pending = false;
            calc_.get(calc_key_, &pending);
            const CalcAnswer* a = calc_ans_.get();
            if (!a)
                ImGui::TextColored(dim, "Asking the game...");
            else if (!a->ok)
                ImGui::TextColored(warn, "The game: %s", a->err.c_str());
            else {
                ImGui::Text("The game draws %d of %d polygons%s", calc_drawn_n_, calc_room_n_, pending ? ", updating..." : "");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Camera %d (record %d), %d frames%s, %.2f s\nThe save: %s", a->shot, a->record, a->frames,
                                      a->stable ? strfmt(", the same from frame %d", a->stable_from).c_str() : ", still changing", a->seconds, a->save.c_str());
                std::string why;
                if (!calc_fit(L, &why)) {
                    ImGui::TextColored(warn, "Not this view: %s", why.c_str());
                    if (disp_mode_ == 0 && a->mode == "orig") {
                        int kk = -1;
                        for (int k = 0; k < (int)cams.size() && kk < 0; k++)
                            if (disp_rec_of(L, k) == a->record) kk = k;
                        if (kk >= 0) {
                            ImGui::SameLine();
                            if (ImGui::SmallButton(strfmt("Look through camera %d###dclook", cams[kk].raw[2]).c_str())) {
                                disp_shot_ = kk;
                                disp_look(L, kk);
                            }
                        }
                    }
                }
                // why the game leaves polygons out (click: pick them)
                int n[kCalcWhyN] = {};
                for (const CalcPoly& p : a->polys)
                    for (int w = 0; w < kCalcWhyN; w++) n[w] += p.drop[w] ? 1 : 0;
                auto why_row = [&](const std::string& label, int count, const ImVec4& col, const std::string& tip, const std::function<void()>& pick) {
                    if (!count) return;
                    ImGui::PushID(label.c_str());
                    ImGui::PushStyleColor(ImGuiCol_Text, col);
                    if (ImGui::Selectable(strfmt("%6d  %s", count, label.c_str()).c_str())) pick();
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nClick: pick them", tip.c_str());
                    ImGui::PopID();
                };
                const float* rc = kActCol[A_HIDE];
                const float* cc = kActCol[A_CUT];
                for (int w = 0; w < kCalcWhyN; w++) {
                    const int kind = calc_why_kind(w);
                    static const char* const kKindTip[5] = {"A rule of the game", "The camera the game drew with", "Not calculated",
                                                            "The bake: a hide mark or a group never drawn",
                                                            "The room model draws these places (M4): their copy from the walk is left out"};
                    why_row(calc_why_plain(w), n[w],
                            kind == 0 || kind == 3 ? ImVec4(rc[0], rc[1], rc[2], 1) : kind == 1 ? ImVec4(cc[0], cc[1], cc[2], 1) : dim,
                            strfmt("Polygons the game leaves out (all or a part): %s\n%s", kCalcWhy[w], kKindTip[kind >= 0 && kind < 5 ? kind : 0]),
                            [&, w]() {
                                std::vector<PolyKey> v;
                                for (const CalcPoly& p : a->polys)
                                    if (p.drop[w]) v.push_back(p.k);
                                pick_list(v);
                            });
                }
                why_row("not in its walk now", (int)calc_walk_out_.size(), ImVec4(rc[0], rc[1], rc[2], 1),
                        "Polygons of the room the game's walk does not touch in this save:\ntheir group hidden, another version of the place or not in the shot's set",
                        [&]() { pick_list(calc_walk_out_); });
                why_row("the save is at another moment", (int)calc_moment_.size(), dim,   // (S53)
                        "Polygons of groups the story changes that this save has none of (before their event or after it):\n"
                        "the state or the step you look at decides them, As the game draws does not hide them",
                        [&]() { pick_list(calc_moment_); });
                if (calc_base_key_ != calc_key_) {   // the rules set here against the game's own
                    if (calc_mine_key_ != calc_key_ + "#" + calc_base_key_)
                        ImGui::TextColored(dim, "Your rules here: asking the game...");
                    else if (calc_mine_hid_.empty() && calc_mine_shown_.empty())
                        ImGui::TextColored(dim, "Your rules change nothing drawn here");
                    else {
                        ImGui::TextUnformatted("Your rules here:");
                        if (!calc_mine_hid_.empty()) {
                            ImGui::SameLine();
                            ImGui::TextColored(ImVec4(rc[0], rc[1], rc[2], 1), "hide %d", (int)calc_mine_hid_.size());
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drawn with the game's rules, not with yours.\nClick: pick them");
                            if (ImGui::IsItemClicked()) pick_list(calc_mine_hid_);
                        }
                        if (!calc_mine_shown_.empty()) {
                            ImGui::SameLine();
                            ImGui::TextColored(good, "show %d", (int)calc_mine_shown_.size());
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drawn with your rules, not with the game's.\nClick: pick them");
                            if (ImGui::IsItemClicked()) pick_list(calc_mine_shown_);
                        }
                    }
                }
                if (disp_sel_.size() == 1) {   // the picked polygon
                    const PolyKey& k = *disp_sel_.begin();
                    const CalcPoly* p = a->find(k);
                    std::string t = poly_name(k) + ": ";
                    std::string rs;
                    if (p)
                        for (int w = 0; w < kCalcWhyN; w++)
                            if (p->drop[w]) rs += std::string(rs.empty() ? "" : ", ") + calc_why_plain(w);
                    if (!p) t += "not in the game's walk now";
                    else if (p->drawn) {
                        t += strfmt("drawn, %d of %d triangles", p->drawn, p->nv == 4 ? 2 : 1);
                        if (p->src == "model") t += ", in the room model";   // 08.11, M4: the game draws its place as one model
                        else if (!p->src.empty()) t += ", " + p->src;
                        if (p->part >= 0) t += strfmt(", k%d", p->part);
                        if (p->con) t += ", the console's set";
                        if (p->inst > 1) t += strfmt(", %d instances", p->inst);
                        if (p->ext) t += ", in the side wedges";
                        if (!rs.empty()) t += " (the rest: " + rs + ")";
                    } else
                        t += "not drawn: " + (rs.empty() ? std::string("no reason given") : rs);
                    ImGui::TextWrapped("%s", t.c_str());
                }
                // the sweep: every rule of rooms turned the other way once
                const int left = calc_.sweep_waiting();
                int done = 0, acting = 0;
                for (auto& kv : calc_act_) {
                    done += kv.second.done ? 1 : 0;
                    acting += kv.second.done && !kv.second.failed && (!kv.second.hid.empty() || !kv.second.shown.empty()) ? 1 : 0;
                }
                if (left > 0) {
                    ImGui::TextColored(dim, "Rules: %d of %d", done, (int)calc_act_.size());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Stop###dcstop")) calc_.drop_sweep();
                } else {
                    if (ImGui::Button(calc_act_.empty() ? "What each rule does here###dcsw" : "Find again###dcsw")) calc_sweep(game);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("The game draws the room once for each rule of rooms turned the other way;\n"
                                          "the ones that act: what each hides (-) and shows (+) here when on, a click picks it");
                    if (!calc_act_.empty() && done < (int)calc_act_.size()) {
                        ImGui::SameLine();
                        ImGui::TextColored(dim, "stopped at %d of %d", done, (int)calc_act_.size());
                    } else if (!calc_act_.empty() && !acting) {
                        ImGui::SameLine();
                        ImGui::TextColored(dim, "no rule changes what is drawn here");
                    }
                }
                if (acting &&
                    ImGui::TreeNodeEx(strfmt("Rules that act here (%d)###dcact", acting).c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
                    std::vector<std::tuple<int, int, const json*>> rows;   // its group, how much it changes, the rule
                    for (auto& kv : calc_act_) {
                        const int m = kv.second.done && !kv.second.failed ? (int)(kv.second.hid.size() + kv.second.shown.size()) : 0;
                        const auto it = cat.find(kv.first);
                        if (m && it != cat.end()) rows.push_back({rule_cat_ix(*it->second), m, it->second});
                    }
                    std::stable_sort(rows.begin(), rows.end(), [](const std::tuple<int, int, const json*>& x, const std::tuple<int, int, const json*>& y) {
                        return std::get<0>(x) != std::get<0>(y) ? std::get<0>(x) < std::get<0>(y) : std::get<1>(x) > std::get<1>(y);
                    });
                    ImGui::PushID("dcact");
                    int last = -1;
                    for (auto& r : rows) {
                        if (std::get<0>(r) != last) {
                            last = std::get<0>(r);
                            ImGui::TextColored(dim, "%s", kRuleCats[last].title);
                        }
                        const std::string env = sval(*std::get<2>(r), "env"), pn = sval(*std::get<2>(r), "plain_name");
                        const CalcAct& ca = calc_act_.at(env);
                        ImGui::TextUnformatted((pn.empty() ? env : pn).c_str());
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", env.c_str(), sval(*std::get<2>(r), "note").c_str());
                        ImGui::SameLine();
                        ImGui::TextColored(dim, "-%d", (int)ca.hid.size());
                        if (ImGui::IsItemClicked()) pick_list(ca.hid);
                        ImGui::SameLine();
                        ImGui::TextColored(good, "+%d", (int)ca.shown.size());
                        if (ImGui::IsItemClicked()) pick_list(ca.shown);
                    }
                    ImGui::PopID();
                    ImGui::TreePop();
                }
            }
        }
        cat_end(kCatCalc);
    }
    // ---- Original: the cut in front of the camera of this shot. 07.11.2026 (player: "awful, not intuitive... for each camera a
    // shape of a box or a cylinder... pick polygons and just take them away in the shot"): its cut shape first; the game's own cut
    // (the depth, the radius, its rules) folded. 02.12.2026 (S96): the picked hidden in the shot - In camera N of the Marks
    if (!D.contains("cut") || !D["cut"].is_array()) D["cut"] = json::array();
    if (!D.contains("shot_cut") || !D["shot_cut"].is_object()) D["shot_cut"] = json::object();
    json& C = D["cut"];
    if (rec >= 0 &&   // (S97: in Page through too - the room's camera of the shot at the tick)
        cat_begin(kCatCut, strfmt("Cut in front of camera %d###dcut", cams[ccam].raw[2]), 0)) {   // (S65) folded at first too
        json& SC = D["shot_cut"];
        const int h2 = shot_h(disp_.ex, rec) / 2;
        // 06.12.2026 (S105): the depth and the radius of the camera - the greatest of its records (the game's way); a change - to all
        auto shot_val = [&](const char* w, int d) {
            int v = d;
            bool any = false;
            for (int q : recs) {
                const std::string rk = std::to_string(q);
                if (!SC.contains(rk) || !SC[rk].is_object() || !SC[rk].contains(w) || !SC[rk][w].is_number_integer()) continue;
                const int x = SC[rk][w].get<int>();
                if (x <= 0) continue;   // (the review) 0 - none: the game counts a depth (has_near) or a radius only above 0
                v = any ? std::max(v, x) : x;
                any = true;
            }
            return v;
        };
        auto set_val = [&](const char* w, int v, int d) {
            E.hist_next = strfmt("Edit Mesh: %s of camera %d", w, cams[ccam].raw[2]);
            for (int q : recs) {
                const std::string rk = std::to_string(q);
                if (v != d) SC[rk][w] = v;
                else if (SC.contains(rk) && SC[rk].is_object()) {
                    SC[rk].erase(w);
                    if (SC[rk].empty()) SC.erase(rk);
                }
            }
        };
        // 02.12.2026 (S96): Hide in this shot, Unhide and its list (Set in this shot) - In camera N of the Marks, with the sides
        if (!scr_on_) shape_ui(E, D, shape_ref(L));   // (S97) in Page through: its section's, at the shot
        int own_cut = 0;   // (S96, the review) only the game's own: not his Hide here, not the cut shape
        for (const auto& kv : disp_res_) own_cut += kv.second == R_CUT;
        // 03.12.2026 (S103): the baked room on a room camera in play (orig_baked_play) - the game cuts none of it on its own, only by
        // the depth and the radius he sets here (none at first: the console's H/2 is not the game's there)
        const bool baked = disp_as_baked_;
        const int dn = baked ? 0 : h2;   // the depth when he set none
        const std::string cut_title = baked ? strfmt("Cut by depth and radius (%d not drawn)###dcutg", own_cut)
                                            : strfmt("The game's own cut (%d not drawn)###dcutg", own_cut);
        if (ImGui::TreeNodeEx(cut_title.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            int nv = shot_val("near", dn), rv = shot_val("radius", 0);
            ImGui::SetNextItemWidth(100);
            if (ImGui::InputInt("Depth###dnear", &nv, 10, 100)) set_val("near", nv > 0 ? nv : dn, dn);   // (the review) 0 - none, as the game
            if (ImGui::IsItemHovered()) {
                const std::string note = recs_note(recs, cams[ccam].raw[2]);   // (S105) a camera of several records
                if (baked)
                    ImGui::SetTooltip("Not drawn in this shot: a polygon with a corner nearer to the camera than this, along its view (0 - none).\n"
                                      "The game draws the baked room whole on this camera: no polygon is left out for the console's depth (H/2, %d).\n"
                                      "Like every camera of the game it clips them at %d: the part nearer is not drawn, the rest is%s", h2, h2, note.c_str());
                else
                    ImGui::SetTooltip("Not drawn in this shot: a polygon with a corner nearer to the camera than this, along its view.\nThe console's: %d (H/2)%s",
                                      h2, note.c_str());
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(100);
            if (ImGui::InputInt("Radius###drad", &rv, 50, 500)) set_val("radius", std::max(0, rv), 0);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Not drawn in this shot: a polygon with a corner within this distance of the camera (0 - none)%s",
                                  recs_note(recs, cams[ccam].raw[2]).c_str());
            ImGui::TreePop();   // (S186) the picked drawn here although cut - Keep of the Marks, Where: Camera N
        }
        cat_end(kCatCut);
    }
    // ---- R4 marks of the room (both modes, every shot)
    if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
    // 06.11.2026 (R6): with Where: This cutscene (S186; was "Marks for <scene>" of Script) - the picked scene's own marks and pieces
    // (its entry made by the first)
    const bool for_scene = scr_scene_marks_ && scr_on_ && scr_.tl && scr_scene_ >= 0 && scr_scene_ < (int)scr_.tl->scenes.size();
    const std::string scene_id = for_scene ? scr_.tl->scenes[scr_scene_].id : std::string();
    json* SE = for_scene ? scr_scene_entry(D, false) : nullptr;
    json scene_marks = json::array();
    if (SE && (!SE->contains("marks") || !(*SE)["marks"].is_array())) (*SE)["marks"] = json::array();
    json& M = SE ? (*SE)["marks"] : for_scene ? scene_marks : D["marks"];
    // R1 the pieces (here: Their pieces of the picked; below - the list)
    if (!D.contains("pieces") || !D["pieces"].is_array()) D["pieces"] = json::array();
    json* SP = for_scene ? scr_scene_entry(D, false) : nullptr;   // R6: the scene's pieces, as its marks
    json scene_pieces = json::array();
    if (SP && (!SP->contains("pieces") || !(*SP)["pieces"].is_array())) (*SP)["pieces"] = json::array();
    json& P = SP ? (*SP)["pieces"] : for_scene ? scene_pieces : D["pieces"];
    {   // 11.11.2026 (S38b): Del over the view or the panel, Edit > Delete and the right button's - the picked hidden; Pick none
        ImGuiIO& io = ImGui::GetIO();
        char act = act_req_;
        if (act == 'X' || act == 'N' || act == 'D' || act == 'P') act_req_ = 0;   // (S38d) 'D' Duplicate, 'P' Make piece
        else act = 0;
        const bool keys = (view_hov_ || panel_hov_) && !io.WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && editor_keys();
        if (act == 'N') {
            disp_sel_.clear();
            disp_twins_.clear();
        }
        if (!disp_sel_.empty() && !manip_.busy() && (act == 'X' || (keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)))) {
            const bool in_cam = !for_scene && disp_where_ == 1 && rec >= 0, in_shot = !for_scene && disp_where_ == 2 && scr_shot_now() >= 0;
            if (in_cam) disp_cam_cut(E, recs, cams[ccam].raw[2], 1);   // (S186) as Hide of the row: at the place Where says
            else if (in_shot) scr_shot_act(E, 0, 1, disp_where_tick_);
            else disp_delete(E, M);
            disp_sel_.clear();
            disp_twins_.clear();
        }
        // 11.11.2026 (S38d): Ctrl+D over the view or the panel, Edit > Duplicate and the right button's - a piece of them beside them;
        // the right button's Make piece - at their place, they hidden
        if (!disp_sel_.empty() && !manip_.busy() && (act == 'D' || act == 'P' || (keys && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))))
            disp_dup(L, M, act == 'P');
    }
    // 11.11.2026 (S38c): the arrows' drag of this frame (disp_viewport) - the picked moved along the world from where they were at
    // the press (their Move marks, as the Move field below); Esc or the right button - the marks as they were
    if (disp_mo_frame_ == frame_no && disp_mo_.phase != MP_NONE) {
        const ManipOut mo = disp_mo_;
        disp_mo_ = ManipOut();
        if (mo.phase == MP_BEGIN) {
            disp_mo_m0_ = M;
            disp_mo_on_ = true;
        }
        if (disp_mo_on_ && (mo.phase == MP_LIVE || mo.phase == MP_END) && (mo.moved || mo.phase == MP_END)) {
            M = disp_mo_m0_;
            if (fabsf(mo.d[0]) + fabsf(mo.d[1]) + fabsf(mo.d[2]) > 1e-4f) disp_nudge(E, M, 0, mo.d, "move");
        }
        if (mo.phase == MP_CANCEL && disp_mo_on_) M = disp_mo_m0_;
        if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) {
            disp_mo_on_ = false;
            disp_mo_m0_ = json();
        }
    }
    auto show_of = [&](uint32_t gp) {
        for (const json& p : P) if (sval(p, "gp") == hex_up(gp, 6)) return sval(p, "show");
        return std::string();
    };
    auto copy_of = [&](uint32_t gp) {   // 08.11.2026: Force of one copy - its slot (-1: all copies, or not Force)
        for (const json& p : P) if (sval(p, "gp") == hex_up(gp, 6)) return ival(p, "k", -1);
        return -1;
    };
    // 21.11.2026 (S85, the player: "I turn it on - that already means I want it shown, no other switches are needed"): Show of
    // a group in three words, not Game / Always / Never / Force. 0 Game: the game shows and hides it by its script - no entry,
    // or Always (the 08.11 auto-bake gave it to every group the game does not move: the piece in the room's one mesh); 1 Show:
    // Force (in a scene its Always too) - drawn where the game hides it too, in the game too; 2 Hide: Never. The doc's values
    // and what the game reads of them stay as they were
    auto show_mode = [&](const std::string& s) { return s == "never" ? 2 : (s == "force" || (for_scene && s == "always")) ? 1 : 0; };
    auto show_word = [&](int m, int k) {
        if (m == 1) return k >= 0 ? strfmt("Show k%d", k) : std::string("Show");
        if (m == 2) return std::string("Hide");
        return std::string(for_scene ? "Room" : "Game");
    };
    // the game reads Show of the room only (the doc's "pieces"); a scene's is the studio's view (Page through)
    const char* const show_tip =
        for_scene ? "Room - as Show of the room has it\n"
                    "Show - drawn in this scene, where the room hides it too\n"
                    "Hide - not drawn in this scene\n"
                    "The studio's view only: the game reads Show of the room, not of a scene"
                  : "Game - as the game has it: its script shows and hides it (events, the story)\n"
                    "Show - drawn always, where the game hides it too: in the studio and in the game\n"
                    "(a piece the story takes away or replaces with another still goes)\n"
                    "Hide - not drawn: in the studio and in the game";
    auto set_show = [&](uint32_t gp, const char* show, int k = -1) {
        json keep = json::array();
        for (const json& p : P) if (sval(p, "gp") != hex_up(gp, 6)) keep.push_back(p);
        if (show) {
            json e{{"gp", hex_up(gp, 6)}, {"show", show}};
            if (k >= 0) e["k"] = k;
            keep.push_back(e);
        }
        P = keep;
        E.hist_next = strfmt("Edit Mesh: %s %s", hex_up(gp, 6).c_str(), show_word(show ? show_mode(show) : 0, show && k >= 0 ? k : -1).c_str());
    };
    // (S85) Game from Show or Hide: back to the auto-bake's Always (the room's one mesh), no entry for a group the game moves
    // (the story file's "moves", as the auto-bake left them); in a scene - as the room (its entry goes); Game stays as it is
    auto set_game = [&](uint32_t gp) {
        if (show_mode(show_of(gp)) == 0) return;
        if (for_scene) {
            set_show(gp, nullptr);
            return;
        }
        auto kd = SNow.kind.find(gp);
        set_show(gp, kd != SNow.kind.end() && kd->second == "moves" ? nullptr : "always");
    };
    // 12.11.2026 (S39): the pieces' layers ("layers": {gp: 0-9}, none - 0) and the polygons' own ("poly_layers": [{gp, t, i, layer}])
    auto layer_g = [&](uint32_t gp) {
        const std::string g = hex_up(gp, 6);
        return D.contains("layers") && D["layers"].is_object() && D["layers"].contains(g) && D["layers"][g].is_number_integer()
                   ? layer_clamp(D["layers"][g].get<int>())
                   : 0;
    };
    auto set_layer_g = [&](uint32_t gp, int v) {
        v = layer_clamp(v);
        const std::string g = hex_up(gp, 6);
        if (!D.contains("layers") || !D["layers"].is_object()) D["layers"] = json::object();
        if (v) D["layers"][g] = v;
        else D["layers"].erase(g);
        if (D["layers"].empty()) D.erase(std::string("layers"));
        E.hist_next = strfmt("Edit Mesh: layer %d of %s", v, g.c_str());
    };
    std::map<PolyKey, int> poly_lv;
    for (const json& e : arr_of(D, "poly_layers")) {
        PolyKey k;
        if (poly_from(e, k) && k.tq && e.contains("layer") && e["layer"].is_number_integer()) poly_lv[k] = layer_clamp(e["layer"].get<int>());
    }
    auto set_layer_p = [&](const std::set<PolyKey>& S, int v) {   // v < 0: their own off - their pieces' layers again
        json keep = json::array();
        for (const json& e : arr_of(D, "poly_layers")) {
            PolyKey k;
            if (poly_from(e, k) && S.count(k)) continue;
            keep.push_back(e);
        }
        int n = 0;
        if (v >= 0)
            for (const PolyKey& k : S)
                if (k.tq && !piece_copy_key(k.gp)) {   // (S104) not a placed piece's
                    json e = poly_json(k);
                    e["layer"] = layer_clamp(v);
                    keep.push_back(e);
                    n++;
                }
        if (keep.empty()) D.erase(std::string("poly_layers"));
        else D["poly_layers"] = keep;
        E.hist_next = v >= 0 ? strfmt("Edit Mesh: layer %d of %d polygons", layer_clamp(v), n)
                             : strfmt("Edit Mesh: %d polygons on their groups' layers", (int)S.size());
    };
    const std::string mhead = for_scene ? strfmt("Marks of scene %s (%d)###dmarks", scene_id.c_str(), (int)M.size())
                                        : strfmt("Marks of the room (%d)###dmarks", (int)M.size());
    if (cat_begin(kCatMarks, mhead, ImGuiTreeNodeFlags_DefaultOpen)) {
        // ---- (S186) Where the marks hold: only while there is another place than everywhere - Original looks through a camera (S96: "for a
        // particular camera... to say that in this view these polygons are hidden or one-sided"), a cutscene runs (S76). 22.12.2026
        // (S187, the review): with nothing picked too - the list below is of that place; the one chosen not there now (the playhead out of
        // the cutscene, Modern) - everywhere until it is back
        const VmScene* w_sc = nullptr;
        const int w_shot = scr_shot_now(&w_sc);
        const int where = for_scene ? 3 : (disp_where_ == 1 && rec < 0) || (disp_where_ == 2 && w_shot < 0) ? 0 : disp_where_;
        const int cam_n = ccam >= 0 ? cams[ccam].raw[2] : 0;
        auto where_row = [&] {
            if (rec < 0 && !w_sc) return;
            const ImGuiStyle& gst = ImGui::GetStyle();
            const float w_r = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(dim, "Where");
            auto place = [&](int v, const std::string& name, const std::string& tip) {
                const float w = ImGui::GetFrameHeight() + gst.ItemInnerSpacing.x + ImGui::CalcTextSize(name.c_str()).x;
                if (ImGui::GetItemRectMax().x + gst.ItemSpacing.x + w <= w_r) ImGui::SameLine();
                if (ImGui::RadioButton((name + strfmt("###dwhere%d", v)).c_str(), where == v) && where != v) {
                    disp_where_ = v == 3 ? 0 : v;
                    scr_scene_marks_ = v == 3;
                    if (v == 3 && w_sc) scr_scene_ = (int)(w_sc - scr_.tl->scenes.data());
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.c_str());
            };
            place(0, "Everywhere", "Hide, Keep, Two-sided and Clear marks hold in every camera, in Original and in Modern\n(in the game too, by the bake)");
            if (rec >= 0)
                place(1, strfmt("Camera %d", cam_n), strfmt("Only while Original looks through camera %d - in the game too, by the bake%s", cam_n, recs_note(recs, cam_n).c_str()));
            if (w_shot >= 0)
                place(2, "This shot", strfmt("Only in the cutscene's shot at the playhead (%s, ticks %d-%d): a row of the timeline", scr_shot_label(L, w_shot).c_str(),
                                             scr_.shots[(size_t)w_shot].from, scr_.shots[(size_t)w_shot].to));
            if (w_sc)
                place(3, "This cutscene", strfmt("While the cutscene %s runs, over the room's marks: its own list below, Pull, Push\nand Move too; Duplicate and Make piece are of the whole room", w_sc->id.c_str()));
            if (where == 2) {
                checkbox(strfmt("from tick %d on###dwtick", scr_tick_).c_str(), &disp_where_tick_);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("On: from the playhead's tick to the next change of it; off: the whole shot");
            }
            if (where == 3 && w_sc)   // the ticks its marks hold at (its entry made by the first mark)
                if (json* e = scr_scene_entry(D, false)) {
                    const int len = std::max(0, w_sc->to - w_sc->from);
                    int f = ival(*e, "from", 0), to = ival(*e, "to", len);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(dim, "its ticks");
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(60);
                    if (ImGui::InputInt("###dsef", &f, 0, 0)) {
                        E.hist_next = "Edit Mesh: " + w_sc->id + " from";
                        (*e)["from"] = std::clamp(f, 0, len);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its marks from this tick of the cutscene (0 - its first)");
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(60);
                    if (ImGui::InputInt("###dset", &to, 0, 0)) {
                        E.hist_next = "Edit Mesh: " + w_sc->id + " to";
                        (*e)["to"] = std::clamp(to, 0, len);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("To this tick (%d - its last)", len);
                }
        };
        if (disp_sel_.empty()) {
            hint_line("Click a polygon. Shift: one more. Double click: its object (Alt: its group). Ctrl+drag: a box",
                      "A click in the view picks a polygon and the ones at its place; Shift - one more or out.\n"
                      "A double click (or Alt+click): the whole object; with Alt - its group or placed piece; with Shift - added.\n"
                      "Ctrl+drag: a box - every polygon under it, behind too. A drag alone turns the view. Esc: none.\n\n"
                      "The same ones are picked on Light sources, Camera collision and in Polygon texture; on those two pages\n"
                      "the same keys with Ctrl held (a click alone picks a light or a face there)");
            where_row();
        } else {
            ImGui::Text("Picked: %d", (int)disp_sel_.size());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("F over the view: the view close to them");   // (S37z)
            // 05.12.2026 (S104, the player: "...or in a piece too some function, to pick all the polygons of this piece and edit
            // them"): the picked of placed pieces (Pick its polygons of Pieces, a click or a double click on one)
            const int ncopy = (int)std::count_if(disp_sel_.begin(), disp_sel_.end(), [](const PolyKey& q) { return piece_copy_key(q.gp); });
            const bool all_copy = ncopy > 0 && ncopy == (int)disp_sel_.size();
            if (ncopy) {
                ImGui::SameLine();
                ImGui::TextColored(gold, "%d of a placed piece", ncopy);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Polygons of a piece's copy in the room. Hide, Keep, Two-sided / One-sided of them, everywhere or in a camera,\n"
                                      "go to the game by the bake (Save), at every place of the piece: pieces of the same polygons share one copy.\n"
                                      "Pull, Push, Move, Layer and their groups' Show are of the room's own polygons (the piece\n"
                                      "moves on Pieces). A copy the build puts into the memory for mods takes no marks: Save says so");
            }
            // 13.11.2026 (S51, the main session's 4.9 T3): the picked on pieces the game changes - a mark holds only while
            // the story shows them
            {
                std::map<uint32_t, std::string> gw;
                std::map<std::string, int> words;
                int nd = 0;
                for (const PolyKey& q : disp_sel_) {
                    auto it = gw.find(q.gp);
                    if (it == gw.end()) it = gw.emplace(q.gp, group_dyn_word(L, q.gp)).first;
                    if (it->second.empty()) continue;
                    nd++;
                    words[it->second]++;
                }
                if (nd) {
                    ImGui::SameLine();
                    ImGui::TextColored(kDynCol4, "%d dynamic", nd);
                    if (ImGui::IsItemHovered()) {
                        std::string w;
                        for (const auto& kv : words) w += strfmt("\n  %s: %d - ", kv.first.c_str(), kv.second) + kind_words(kv.first);
                        ImGui::SetTooltip("%s", (strfmt("%d of the picked are on groups the game changes (pink in the view):", nd) + w +
                                                 "\nA mark on them holds only while the story shows them: the game may take them away\n"
                                                 "or swap them. To edit only the static - Dynamic off over the view")
                                                    .c_str());
                    }
                }
            }
            // 22.12.2026 (S186, the audit: "about 26 buttons with a polygon picked; Pull, Push, Two-sided and Original position three
            // times each, 13 ways to hide"; the player: "what to merge - I agree with all you propose"): what is picked, the ones at its
            // place (they pick only, their box draws one or not), Where, the one row of Hide, Keep, Two-sided and Clear marks at that
            // place, then what moves them - in every camera
            // 11.11.2026 (S38b, the player: "pick the whole object, a chair say, and delete it"): the whole objects of the picked
            ImGui::SameLine();
            if (ImGui::SmallButton("Object")) {
                const std::set<PolyKey> o = disp_object_of(disp_sel_);
                disp_sel_.insert(o.begin(), o.end());
                disp_twins_.clear();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The whole object of the picked: the parts near them (a chair - its seat, back, post and legs,\n"
                                  "of any group), not the floor, a wall or a desk; a part over 1.2 m - itself alone.\n"
                                  "A double click in the view - the same at once (with Shift - added)");
            ImGui::SameLine();
            if (ImGui::SmallButton("Group###dpgrp")) {
                std::set<uint32_t> done;
                const std::set<PolyKey> s = disp_sel_;
                for (const PolyKey& q : s)
                    if (done.insert(q.gp).second) {
                        const std::set<PolyKey> g = disp_group_of(q);
                        disp_sel_.insert(g.begin(), g.end());
                    }
                disp_twins_.clear();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The whole mesh groups of the picked (a row of Mesh groups), or their placed pieces.\n"
                                  "A double click with Alt in the view - the same at once");
            // 11.11.2026 (S38a, the player: "if I hide a whole group, the picked polygons stay visible... or take them out
            // separately"): the picked - a piece of their own in Mesh groups
            ImGui::SameLine();
            if (ImGui::SmallButton("Take out")) disp_take_out();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The picked as a group of their own in Mesh groups: its own eye draws them,\n"
                                  "also with their groups hidden (the studio's view, not baked)");
            ImGui::SameLine();
            if (ImGui::SmallButton("None###dunpick")) {
                disp_sel_.clear();
                disp_twins_.clear();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Nothing picked (Esc)");
            // 07.11.2026 (player: "the z-fighting polygons are shown under the menu, I choose the one drawn... show all again,
            // change my mind and draw the other one"): the clicked polygon and the ones at its place, of every piece
            bool at_place = disp_twins_.size() >= 2;
            if (at_place) {
                bool any = false;
                for (const PolyKey& q : disp_twins_) any = any || disp_sel_.count(q) > 0;
                at_place = any;
            }
            if (at_place) {
                ImGui::TextColored(gold, "At this place: %d", (int)disp_twins_.size());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("The clicked polygon and the ones in its plane over it, of every group (they z-fight).\n"
                                      "The box - drawn here (Keep), off - not drawn (Hide).\n"
                                      "A name - that one alone picked, with Shift - one more or out, double click - only it drawn here:\n"
                                      "the buttons below act on the picked (Pull or Push parts them).\n"
                                      "The row under the mouse - thick yellow in the view");
                ImGui::SameLine();
                if (ImGui::SmallButton("All###dtwall")) disp_sel_ = std::set<PolyKey>(disp_twins_.begin(), disp_twins_.end());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick them all again");
                // 07.11.2026 (player: "let me pick several polygons at one place that I can draw and keep, and push, pull each
                // one"): a box a row - several drawn
                for (size_t r = 0; r < disp_twins_.size(); r++) {
                    const PolyKey& q = disp_twins_[r];
                    ImGui::PushID((int)r + 9000);
                    auto rs = disp_res_.find(q);
                    bool on = rs != disp_res_.end() && rs->second == R_DRAWN;
                    if (checkbox("###dtwon", &on)) disp_twin_set(E, M, q, on);
                    if (ImGui::IsItemHovered()) {
                        disp_twin_hov_ = q;
                        ImGui::SetTooltip("%s", on ? "Drawn here: off - not drawn (Hide)" : "Draw it here too (Keep)");
                    }
                    std::string mine, side;   // the player's own hide / keep and two-sided of it, its move, its Original position
                    float mv[3] = {0, 0, 0};
                    bool moved = false, hm = false;
                    for (const json& mk : M) {
                        PolyKey k;
                        if (!poly_from(mk, k) || !(k == q)) continue;
                        const int kind = mark_kind(sval(mk, "mark"));
                        if (kind == 0) mine = sval(mk, "mark");
                        if (kind == 3) side = sval(mk, "mark");
                        if (kind == 5) hm = true;
                        if (kind == 1) {
                            own_move(mk, q, disp_front_, mv);
                            moved = true;
                        }
                    }
                    ImGui::SameLine();
                    std::string line = poly_name(q);   // its move next to it (+ out of its face, - in): the row's end may be past the edge
                    if (moved) {
                        auto f = disp_front_.find(q);
                        const float along = f != disp_front_.end() ? mv[0] * f->second[0] + mv[1] * f->second[1] + mv[2] * f->second[2] : 0.0f;
                        const float len = sqrtf(mv[0] * mv[0] + mv[1] * mv[1] + mv[2] * mv[2]);
                        line += fabsf(along) >= 0.05f ? strfmt("  %+.1f mm", along) : strfmt("  moved %.1f mm", len);
                    }
                    std::string ruled;   // (S187) the game's rule that moves it or puts it behind: its name in the row's tooltip
                    if (hm) line += "  original position";
                    else {
                        if (auto mb = disp_move_by_.find(q); mb != disp_move_by_.end()) {   // moved by a rule
                            std::string by;
                            for (const std::string& s : mb->second.by) by += (by.empty() ? "" : ", ") + s;
                            line += strfmt("  %+.1f mm by the game", mb->second.along);
                            ruled = "Moved by the game's rule " + by;
                        }
                        if (auto zb = disp_zb_by_.find(q); zb != disp_zb_by_.end()) {   // (S45) in place, behind by depth
                            std::string by;
                            for (const std::string& s : zb->second) by += (by.empty() ? "" : ", ") + s;
                            line += "  behind the others";
                            ruled = "In its place, drawn behind the others there by the game's rule " + by;
                        }
                    }
                    if (!side.empty()) line += side == "one_sided" ? "  one-sided" : "  two-sided";
                    std::string why = disp_why_text(q);
                    if (auto rr = disp_res_.find(q); rr != disp_res_.end() && rr->second == R_HIDE_RULE) {   // (S187) the rule's name: in the tooltip
                        ruled += (ruled.empty() ? "" : "\n") + std::string("Hidden by the game's rule ") + (why.size() > 8 ? why.substr(8) : why);
                        why = "hidden by the game";
                    } else if (rr != disp_res_.end() && rr->second == R_KEY)
                        why = "hidden here by its row of the timeline";
                    line += "  " + why + (mine == "keep" ? ", your Keep" : "") + (r == 0 ? "  (clicked)" : "");
                    if (ImGui::Selectable(line.c_str(), disp_sel_.count(q) > 0, ImGuiSelectableFlags_AllowDoubleClick)) {
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) disp_twin_choose(E, M, (int)r);   // only it drawn here
                        if (ImGui::GetIO().KeyShift) {   // (S186) one more, or out
                            if (!disp_sel_.erase(q)) disp_sel_.insert(q);
                        } else
                            disp_sel_ = std::set<PolyKey>{q};
                        disp_gsel_ = q.gp;
                    }
                    if (ImGui::IsItemHovered()) disp_twin_hov_ = q;
                    if (!ruled.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ruled.c_str());
                    ImGui::PopID();
                }
            }
            const size_t nsel = disp_sel_.size();
            where_row();
            // a polygon has one mark of each kind of the player (hide / keep, a move, two-sided): a button puts its kind's on the
            // picked; again, when all of them have it - takes it off
            auto mark = [&](const char* name) {
                const int kind = mark_kind(name);
                size_t has = 0;
                for (const json& mk : M) {
                    PolyKey k;
                    if (poly_from(mk, k) && disp_sel_.count(k) && sval(mk, "mark") == name) has++;
                }
                const bool off = has >= disp_sel_.size();
                E.hist_next = strfmt(off ? "Edit Mesh: %s off, %d polygons" : "Edit Mesh: %s, %d polygons", name, (int)disp_sel_.size());
                json keep = json::array();
                for (const json& mk : M) {
                    PolyKey k;
                    if (poly_from(mk, k) && disp_sel_.count(k) && mark_kind(sval(mk, "mark")) == kind) continue;
                    keep.push_back(mk);
                }
                if (!off)
                    for (const PolyKey& k : disp_sel_) {
                        json mk = poly_json(k);
                        mk["mark"] = name;
                        keep.push_back(mk);
                    }
                M = keep;
            };
            // what all the picked have at the place: the button lit (again - off)
            bool h_all = false, k_all = false, s2_all = false, s1_all = false;
            int others = 0;
            size_t c_grp = 0, c_grp1 = 0;
            if (where == 1) {   // 06.12.2026 (S105): the rules of all the records of its camera, as the game applies them; the buttons write to all of them
                const CamRules cr = cam_rules_of(D, recs);
                const std::set<PolyKey> hid = shot_hidden_of(D, recs, disp_sel_);
                size_t one = 0, two = 0, kept = 0;
                for (const PolyKey& k : disp_sel_) {
                    c_grp += k.tq && !hid.count(k) && cr.hidden(k) ? 1 : 0;   // (the review) hidden here by their whole group (the Cut column of Mesh groups)
                    kept += cr.keep.count(k);
                    const int s = cr.side_of(k);
                    one += s == 1;
                    two += s == 2;
                    c_grp1 += k.tq && s == 1 && cr.side_of(k, false) == 2;   // (S105) his Two-sided here, its whole group's One-sided wins
                }
                h_all = hid.size() >= nsel;
                k_all = kept >= nsel;
                s1_all = one >= nsel;
                s2_all = two >= nsel;
            } else if (where == 2)
                scr_shot_has(D, h_all, s1_all, others);
            else {
                std::set<PolyKey> h, k2, s2, s1;
                for (const json& mk : M) {
                    PolyKey k;
                    if (!poly_from(mk, k) || !disp_sel_.count(k)) continue;
                    const std::string m = sval(mk, "mark");
                    if (m == "hide") h.insert(k);
                    if (m == "keep") k2.insert(k);
                    if (m == "two_sided") s2.insert(k);
                    if (m == "one_sided") s1.insert(k);
                }
                h_all = h.size() >= nsel;
                k_all = k2.size() >= nsel;
                s2_all = s2.size() >= nsel;
                s1_all = s1.size() >= nsel;
            }
            const std::string at_w = where == 1   ? strfmt("while Original looks through camera %d", cam_n)
                                     : where == 2 ? disp_where_tick_ ? strfmt("from tick %d to its next change", scr_tick_) : std::string("while this shot runs")
                                     : where == 3 ? std::string("while the cutscene runs")
                                                  : std::string("in every camera, in Original and Modern");
            const char* const by_bake = " - in the game too, by the bake";
            auto lit = [](const char* label, bool on) {
                if (on) push_on_color();
                const bool r = ImGui::Button(label);
                if (on) ImGui::PopStyleColor();
                return r;
            };
            if (lit("Hide (Del)###dhide", h_all)) {
                if (where == 1) disp_cam_hide(E, recs, cam_n);
                else if (where == 2) scr_shot_act(E, 0, -1, disp_where_tick_);
                else mark("hide");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (h_all ? "Hidden " + at_w + ". Click - drawn as before"
                                               : "Not drawn " + at_w + by_bake + ".\nAgain - drawn as before. Del - the same, and the pick goes; Ctrl+Z - back").c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(where == 2);
            if (lit("Keep###dkeep", k_all)) {
                if (where == 1) disp_cam_keep(E, recs, cam_n);
                else mark("keep");
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", (where == 2   ? std::string("A shot hides or shows only what the room draws: Keep - Everywhere or This cutscene")
                                         : where == 1 ? "Drawn " + at_w + " although its depth, radius, cut shape or a rule cuts them" + (k_all ? ". Click - off" : "")
                                                      : "Drawn " + at_w + " although a rule or the cut hides them" + (k_all ? ". Click - off" : "")).c_str());
            ImGui::SameLine();
            // 20.11.2026 (S77, the player: "on the Two-sided button... a switch: clicked once - two-sided, clicked again - one-sided"):
            // Two-sided, again One-sided, again Two-sided; lit while all the picked have one of them, its name the one they have
            if (lit(s1_all || where == 2 ? "One-sided###dside" : "Two-sided###dside", s1_all || s2_all)) {
                if (where == 1) disp_cam_side(E, recs, cam_n);
                else if (where == 2) scr_shot_act(E, 1, -1, disp_where_tick_);
                else disp_side_toggle(E, M);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (where == 2 ? (s1_all ? "One-sided " + at_w + ". Click - as the room has it"
                                                              : "Only their front is drawn " + at_w + ", whatever makes them two-sided (a mark, their texture, see-through)")
                                         : s1_all   ? "One-sided " + at_w + ": only their front, whatever makes them two-sided (their texture, see-through)" + by_bake + ".\nClick - Two-sided"
                                         : s2_all   ? "Two-sided " + at_w + ": their back is drawn too, where the game draws every texture one-sided as well" + by_bake + ".\nClick - One-sided"
                                                    : "Two-sided: their back is drawn too, " + at_w + by_bake + ".\nAgain - One-sided: only their front; again - Two-sided. Off - Clear marks").c_str());
            ImGui::SameLine();
            if (ImGui::Button("Clear marks")) {
                if (where == 1) disp_cam_cut(E, recs, cam_n, -1);
                else if (where == 2) scr_shot_act(E, 2, 0, disp_where_tick_);
                else {
                    E.hist_next = strfmt("Edit Mesh: clear marks, %d polygons", (int)disp_sel_.size());
                    json keep = json::array();
                    for (const json& mk : M) {
                        PolyKey k;
                        if (poly_from(mk, k) && disp_sel_.count(k)) continue;
                        keep.push_back(mk);
                    }
                    M = keep;
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (where == 1   ? strfmt("The picked as the room has them in camera %d: their Hide, Keep and side of this camera off", cam_n)
                                         : where == 2 ? "The picked as the room has them " + at_w
                                                      : std::string("The marks of the picked go: Hide, Keep, their side, Pull, Push, Move, Original position")).c_str());
            if (c_grp) {
                ImGui::TextColored(dim, "%zu of them hidden in this camera by their whole group", c_grp);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("The Cut column of Mesh groups: this row leaves that");
            }
            if (c_grp1) {   // (S105) the game: one-sided wins where a record has both
                ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.3f, 1), "%zu of the picked stay one-sided here: their whole group is", c_grp1);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Their whole group is One-sided in camera %d: the game draws them one-sided (one-sided wins).\n"
                                      "The group's x in the list below takes its side here off", cam_n);
            }
            if (others) {
                ImGui::TextColored(dim, "%d of them hidden here by another row of the timeline", others);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("A row holds the polygons it was made with: pick them (a click on the row) to change it");
            }
            // ---- what moves them: in every camera (with This cutscene - while it runs)
            ImGui::Separator();
            // 06.11.2026 (player: "a real shift of the geometry... really move these elements in 3D"): Pull / Push - out of their
            // faces or into them by the step, the picked ones of a piece together along their mean front (each along its own
            // where they face many ways); Move - along the world's axes. Each one's move is its mark's "move": mm in its piece's
            // own coordinates, added to its corners - as the view draws it and the bake gives the game
            ImGui::BeginDisabled(all_copy);   // 05.12.2026 (S104): a placed piece moves on Pieces
            if (ImGui::Button("Pull")) disp_nudge(E, M, (float)disp_value_, nullptr, "pull");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Out of its face by the step: its corners move (in the game too, by the bake); again - farther.\n"
                                  "A whole group goes as one, along the face you double clicked;\n"
                                  "the picked ones of a group - along their mean front");
            ImGui::SameLine();
            if (ImGui::Button("Push")) disp_nudge(E, M, -(float)disp_value_, nullptr, "push");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Into its face by the step; again - farther");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80);
            if (ImGui::InputInt("mm###dval", &disp_value_, 1, 10)) disp_value_ = std::clamp(disp_value_, 1, 2000);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The step of Pull and Push");
            {   // 08.11.2026 (player: "an option to put a polygon at its original position... by this checkbox, not to suffer with
                // push and pull"): on - the picked as the disc has them, whoever moved them; their other fixes stay
                std::set<PolyKey> hs, own;
                for (const json& mk : M) {
                    PolyKey k;
                    if (!poly_from(mk, k) || !disp_sel_.count(k)) continue;
                    const int kind = mark_kind(sval(mk, "mark"));
                    if (kind == 5) hs.insert(k);
                    if (kind == 1) own.insert(k);
                }
                bool home = !disp_sel_.empty() && hs.size() >= disp_sel_.size();
                ImGui::SameLine();
                if (checkbox("Original position###dhome", &home)) set_home(E, M, disp_sel_, home);
                if (ImGui::IsItemHovered()) {
                    std::set<std::string> by;
                    int moved = 0;
                    for (const PolyKey& k : disp_sel_) {
                        auto b = disp_move_by_.find(k);
                        if (b != disp_move_by_.end()) by.insert(b->second.by.begin(), b->second.by.end());
                        if (own.count(k)) by.insert("your Pull / Push");
                        moved += b != disp_move_by_.end() || own.count(k) ? 1 : 0;
                    }
                    std::string w;
                    for (const std::string& s : by) w += (w.empty() ? "" : ", ") + s;
                    ImGui::SetTooltip("As the disc has them: no rule and no Pull / Push moves them (in the game too, by the bake);\n"
                                      "their other fixes stay. Off - as before; a Pull, Push or Move of one takes it off.\n%s",
                                      moved ? strfmt("Of the picked %d moved now, by %s", moved, w.c_str()).c_str() : "None of the picked is moved now");
                }
            }
            if (!disp_sel_.empty()) {   // Move: the first picked one's move along the world's axes; a change moves all the picked by as much
                const PolyKey& k0 = *disp_sel_.begin();
                float cur[3] = {0, 0, 0}, w[3] = {0, 0, 0};
                for (const json& mk : M) {
                    PolyKey q;
                    if (poly_from(mk, q) && q == k0 && mark_kind(sval(mk, "mark")) == 1) { own_move(mk, k0, disp_front_, cur); break; }
                }
                int t0 = -1;
                for (size_t i = 0; i < disp_all_keys_.size() && t0 < 0; i++)
                    if (disp_all_keys_[i] == k0) t0 = (int)i;
                turn_mul(turn_at(disp_turn_, t0), cur, w);
                float v[3] = {w[0], w[1], w[2]};
                ImGui::SetNextItemWidth(220);
                if (ImGui::DragFloat3("Move###dmove", v, 0.25f, -5000.0f, 5000.0f, "%.1f")) {
                    const float dw[3] = {v[0] - w[0], v[1] - w[1], v[2] - w[2]};
                    if (fabsf(dw[0]) + fabsf(dw[1]) + fabsf(dw[2]) > 1e-4f) disp_nudge(E, M, 0, dw, "move");
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Its move along the world's X, Y (down), Z in mm (the first picked one's);\na change moves all the picked by as much. Ctrl+click - type it");
            }
            ImGui::EndDisabled();
            if (all_copy) ImGui::TextColored(dim, "Pull, Push, Move: a placed piece moves on Pieces");
            // 12.11.2026 (S39, player: "...a function to put a particular polygon on top, to give a particular polygon, a group of
            // polygons, a higher layer"): the picked's own layer over their pieces'; Piece's - their pieces' layers again
            {
                int eff = -1, own = 0;
                bool mixed = false;
                for (const PolyKey& q : disp_sel_) {
                    if (!q.tq || piece_copy_key(q.gp)) continue;   // (S104) a placed piece's: no layer here
                    auto pl = poly_lv.find(q);
                    const int v = pl != poly_lv.end() ? pl->second : layer_g(q.gp);
                    own += pl != poly_lv.end() ? 1 : 0;
                    if (eff < 0) eff = v;
                    else if (v != eff) mixed = true;
                }
                if (eff >= 0) {
                    int v = eff;
                    ImGui::SetNextItemWidth(96);
                    if (ImGui::InputInt("Layer###dplayer", &v, 1, 1, ImGuiInputTextFlags_AutoSelectAll) && (mixed || layer_clamp(v) != eff))
                        set_layer_p(disp_sel_, layer_clamp(v));
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("The picked's layer, 0-9 (their groups' - Layer in Mesh groups): where they z-fight with a lower\n"
                                          "layer's polygons, those are taken away - hidden when covered whole, else 6 mm behind.\n"
                                          "A number or - / +: a layer of their own over their groups'");
                    ImGui::SameLine();
                    ImGui::BeginDisabled(own == 0);
                    if (ImGui::SmallButton("Group's###dplpiece")) set_layer_p(disp_sel_, -1);
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", own ? strfmt("%d of the picked have a layer of their own: back to their groups' layers", own).c_str()
                                                    : "The picked are on their groups' layers");
                    if (mixed) {
                        ImGui::SameLine();
                        ImGui::TextColored(dim, "mixed");
                    }
                    if (layers_off(D, "layers_on")) {
                        ImGui::SameLine();
                        ImGui::TextColored(warn, "Layers off");
                    }
                }
            }
            // 11.11.2026 (S38d, the player: "...or duplicate it, and move it where I want, and how I want"): a piece of them
            if (ImGui::Button("Duplicate###ddup")) disp_dup(L, M, false);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("A copy of the picked beside them - a piece of its own (in the game too, by the build),\n"
                                  "picked on Pieces: its arrows move it, its rings turn it. Ctrl+D - the same; Ctrl+Z - back");
            ImGui::SameLine();
            if (ImGui::Button("Make piece###dpiece")) disp_dup(L, M, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The picked as a piece of their own in their place, the originals hidden: on Pieces it moves and turns\n"
                                  "as a whole (its arrows, its rings; in the game too, by the build). Ctrl+Z - back");
            // 15.11.2026 (S65, the audit's A5: the right button's menu was the only way into Polygon texture): its button here. The
            // right button's last polygon is let go first - the window takes the view's pick, not what was clicked in another room
            ImGui::SameLine();
            if (ImGui::Button("Polygon texture...###dpolytex")) {
                tex_hit_ = MeshHit();
                poly_open();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The picked polygons as one: a texture put from its strip goes on all of them as one unwrap,\n"
                                  "the others stay as they are. The right button's menu in the view opens it too");
            // R1: Show of the groups of the picked (S85: Game, Show, Hide; Show kN - the copy clicked): in Page through only, where Mesh
            // groups with its Show is not drawn (S186)
            std::set<uint32_t> gps;
            if (scr_on_)
                for (const PolyKey& k : disp_sel_)
                    if (!piece_copy_key(k.gp)) gps.insert(k.gp);   // (S104) a placed piece's: no group of the room
            auto show_all = [&](int m) {   // (S85) 0 Game, 1 Show, 2 Hide
                for (uint32_t g : gps) {
                    if (m == 0) set_game(g);
                    else set_show(g, m == 1 ? "force" : "never");
                }
                E.hist_next = strfmt("Edit Mesh: %d groups %s", (int)gps.size(), show_word(m, -1).c_str());
            };
            if (!gps.empty()) {   // (S104) none: a placed piece's polygons alone
                int cm = 0, ck = -1;
                bool mixed = false, first = true;
                for (uint32_t g : gps) {
                    const std::string s = show_of(g);
                    const int m = show_mode(s), k = s == "force" ? copy_of(g) : -1;
                    if (first) {
                        cm = m;
                        ck = k;
                        first = false;
                    } else if (m != cm || k != ck) mixed = true;
                }
                const std::string as = mixed ? std::string("mixed") : show_word(cm, ck);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(dim, "Their groups (%d):", (int)gps.size());
                ImGui::SameLine();
                ImGui::SetNextItemWidth(130);
                const bool show_open = ImGui::BeginCombo("###dpshow", as.c_str());
                if (show_open) {
                    if (ImGui::Selectable((show_word(0, -1) + "###dpgame").c_str(), !mixed && cm == 0)) show_all(0);
                    if (ImGui::Selectable("Show###dpforce", !mixed && cm == 1 && ck < 0)) show_all(1);
                    if (ImGui::Selectable("Hide###dpnever", !mixed && cm == 2)) show_all(2);
                    const VmState* cst = disp_copy_ >= 0 && disp_copy_ < kVmSections && gps.size() == 1 ? scr_state(scr_tick_) : nullptr;
                    if (cst && cst->sec[disp_copy_].alive && cst->sec[disp_copy_].gp == *gps.begin()) {
                        if (ImGui::Selectable(strfmt("Show k%d###dpforcek", disp_copy_).c_str(), !mixed && cm == 1 && ck == disp_copy_))
                            set_show(*gps.begin(), "force", disp_copy_);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Only this copy of the group: slot %d of the script's table (%s at this tick)", disp_copy_,
                                              cst->sec[disp_copy_].shown ? "shown" : "hidden");
                    }
                    ImGui::EndCombo();
                }
                if (!show_open && ImGui::IsItemHovered()) ImGui::SetTooltip("The groups of the picked, as Show of Mesh groups:\n%s", show_tip);
            }
        }
        if (!M.empty()) {
            const ImVec2 l0 = ImGui::GetCursorScreenPos();   // 07.11.2026: its bottom edge - drag: taller (list_grip)
            const float lw = ImGui::GetContentRegionAvail().x, lh = list_h("dmlist", rows_h((int)M.size(), ImGui::GetTextLineHeightWithSpacing()), 160.0f);
            const bool list = ImGui::BeginChild("dmlist", ImVec2(0, lh), ImGuiChildFlags_Borders);
            int del = -1;
            std::map<uint32_t, std::string> mk_dyn;   // (S51) the marks on pieces the game changes - pink
            if (list) {
                ImGuiListClipper clip;
                clip.Begin((int)M.size());
                while (clip.Step())
                    for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                        const json& mk = M[i];
                        PolyKey k;
                        poly_from(mk, k);
                        const std::string mname = sval(mk, "mark");
                        std::string line = poly_name(k) + "  " + (mname == "home" ? "Original position" : mname == "hide" ? "hidden" : mname == "keep" ? "kept"   // (S187)
                                                                  : mname == "two_sided" ? "two-sided" : mname == "one_sided" ? "one-sided" : mname);
                        float mv[3];
                        if (mname == "home") {
                        } else if (vec3_of(mk, "move", mv)) line += strfmt("  %.4g mm (%.1f %.1f %.1f)", num_of(mk, "value"), mv[0], mv[1], mv[2]);   // (S38c: 390, not 3.9e+02)
                        else if (mk.contains("value")) line += "  " + mk["value"].dump();
                        ImGui::PushID(i);
                        if (ImGui::SmallButton("x")) del = i;
                        ImGui::SameLine();
                        auto md = mk_dyn.find(k.gp);
                        if (md == mk_dyn.end()) md = mk_dyn.emplace(k.gp, group_dyn_word(L, k.gp)).first;
                        const bool on_dyn = !md->second.empty();
                        if (on_dyn) ImGui::PushStyleColor(ImGuiCol_Text, kDynCol4);
                        const bool row_hit = ImGui::Selectable(line.c_str(), disp_sel_.count(k) > 0);
                        if (on_dyn) {
                            ImGui::PopStyleColor();
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("%s", ("On a group the game changes (" + md->second + " - " + kind_words(md->second) +
                                                         "):\nthe mark holds only while the story shows it")
                                                            .c_str());
                        }
                        if (row_hit) {
                            disp_sel_.clear();
                            disp_sel_.insert(k);
                            disp_gsel_ = k.gp;
                            for (size_t t = 0; t < disp_all_keys_.size(); t++)   // to the place of it
                                if (disp_all_keys_[t] == k) {
                                    const MTri& q = t < disp_allm_.size() ? disp_allm_[t] : disp_all_[t];
                                    v3d_.focus((q.v[0].x + q.v[1].x + q.v[2].x) / 3.0f, (q.v[0].y + q.v[1].y + q.v[2].y) / 3.0f,
                                               (q.v[0].z + q.v[1].z + q.v[2].z) / 3.0f, 3000);
                                    view_moved();   // 02.12.2026 (S98, the review): the studio's view moved - Original's camera stays on the left
                                    break;
                                }
                        }
                        ImGui::PopID();
                    }
            }
            ImGui::EndChild();
            list_grip("dmlist", l0.x, l0.y + lh, lw, lh);
            if (del >= 0) { E.hist_next = "Edit Mesh: delete a mark"; M.erase(M.begin() + del); }
        }
        // 02.12.2026 (S96): In camera N - what this shot of Original alone has (Hide here, Draw here although cut of the game's own
        // cut, a side here; before S96 Set in this shot of the Cut); x - as the room in it again, a click - the polygon picked
        if (rec >= 0 && !for_scene) {   // (S97: in Page through too)
            // 06.12.2026 (S105): of all the records of its camera, a polygon (or a whole group) once - as the game applies them together
            struct IcRow { PolyKey k; int what; };   // what: 0 hidden, 1 drawn although cut, 2 one-sided, 3 two-sided
            std::vector<IcRow> ic_rows;
            {
                const CamRules ic_cr = cam_rules_of(D, recs);
                std::set<PolyKey> seen;
                for (const json& c : arr_of(D, "cut")) {
                    PolyKey k;
                    if (rec_in(recs, c) && poly_from(c, k) && seen.insert(k).second) ic_rows.push_back({k, ic_cr.keep.count(k) ? 1 : 0});
                }
                seen.clear();
                for (const json& c : arr_of(D, "shot_sides")) {
                    PolyKey k;
                    if (!rec_in(recs, c) || !shot_side_of(c) || !poly_from(c, k) || !seen.insert(k).second) continue;
                    ic_rows.push_back({k, 1 + ic_cr.side_of(k, false)});
                }
            }
            const int ic_cam = cams[ccam].raw[2];
            if (!ic_rows.empty() && ImGui::TreeNodeEx(strfmt("In camera %d (%d)###dclistn", ic_cam, (int)ic_rows.size()).c_str(),
                                                      ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Only while Original looks through camera %d - in the game too, by the bake%s", ic_cam, recs_note(recs, ic_cam).c_str());
                static const char* const kIcWhat[4] = {"  hidden here", "  drawn here although cut", "  one-sided here", "  two-sided here"};
                const ImVec2 ic_l0 = ImGui::GetCursorScreenPos();   // its bottom edge - drag: taller (list_grip)
                const float ic_lw = ImGui::GetContentRegionAvail().x,
                            ic_lh = list_h("dclist", rows_h((int)ic_rows.size(), ImGui::GetTextLineHeightWithSpacing()), 110.0f, 8 * ImGui::GetFrameHeightWithSpacing());
                const bool ic_list = ImGui::BeginChild("dclist", ImVec2(0, ic_lh), ImGuiChildFlags_Borders);
                int ic_del = -1;
                if (ic_list)
                    for (int r = 0; r < (int)ic_rows.size(); r++) {
                        const IcRow& x = ic_rows[r];
                        ImGui::PushID(r);
                        if (ImGui::SmallButton("x")) ic_del = r;
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("As the room again in camera %d", ic_cam);
                        ImGui::SameLine();
                        if (ImGui::Selectable((poly_name(x.k) + kIcWhat[x.what]).c_str(), disp_sel_.count(x.k) > 0)) {
                            disp_sel_.clear();
                            disp_sel_.insert(x.k);
                            disp_gsel_ = x.k.gp;
                        }
                        ImGui::PopID();
                    }
                ImGui::EndChild();
                list_grip("dclist", ic_l0.x, ic_l0.y + ic_lh, ic_lw, ic_lh);
                if (ic_del >= 0) {   // (S105) its entries of all the records of the camera
                    const IcRow x = ic_rows[ic_del];
                    E.hist_next = strfmt("Edit Mesh: %s as the room in camera %d", poly_name(x.k).c_str(), ic_cam);
                    json keep = json::array();
                    for (const json& c : arr_of(D, x.what <= 1 ? "cut" : "shot_sides")) {
                        PolyKey k;
                        if (rec_in(recs, c) && poly_from(c, k) && k == x.k && (x.what <= 1 || shot_side_of(c))) continue;
                        keep.push_back(c);
                    }
                    if (x.what <= 1) D["cut"] = keep;
                    else if (keep.empty()) D.erase(std::string("shot_sides"));
                    else D["shot_sides"] = keep;
                }
                ImGui::TreePop();
            }
        }
        cat_end(kCatMarks);
    }
    if (for_scene && !SE && !scene_marks.empty())   // the scene's first mark: its entry
        if (json* e = scr_scene_entry(D, true)) (*e)["marks"] = scene_marks;
    // ---- R1 pieces of the room (and in Original - their cut in this shot)
    // 08.11.2026 (S16, D6): the rows are the room's mesh groups (gp), not the pieces placed in it
    const std::string phead = for_scene ? strfmt("Mesh groups of scene %s (%d)###dpieces", scene_id.c_str(), (int)disp_.groups.size())
                                        : strfmt("Mesh groups (%d)###dpieces", (int)disp_.groups.size());
    if (!scr_on_ && cat_begin(kCatPieces, phead, ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(150);
        ImGui::InputTextWithHint("###dfind", "Find gp, kind, story", disp_find_, sizeof disp_find_);
        ImGui::SameLine();
        checkbox("Only picked", &disp_only_);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only the group picked in the list or in the view");
        {   // 12.11.2026 (S39): the pieces' layers on / off; what is covered whole - hidden, or behind too
            bool lon = !layers_off(D, "layers_on"), lhide = !layers_off(D, "layers_hide");
            if (checkbox("Layers###dlayers", &lon)) {
                if (lon) D.erase(std::string("layers_on"));
                else D["layers_on"] = false;
                E.hist_next = lon ? "Edit Mesh: layers on" : "Edit Mesh: layers off";
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The groups' layers (Layer of the list; a polygon's own - Picked): where a higher layer's polygon\n"
                                  "z-fights with a lower one's, the lower one is taken away - in the view, the other pages and the bake.\n"
                                  "Off: as with no layers (the numbers stay)");
            ImGui::SameLine();
            if (checkbox("Hide covered###dlhide", &lhide)) {
                if (lhide) D.erase(std::string("layers_hide"));
                else D["layers_hide"] = false;
                E.hist_next = lhide ? "Edit Mesh: layers hide the covered" : "Edit Mesh: layers put the covered behind";
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("On: a lower polygon covered whole is hidden, one covered in part goes 6 mm behind.\n"
                                  "Hidden only while a group of a higher layer is in the room (the game too): the script takes\n"
                                  "it away (a door, a shutter) - what it covered is drawn. Off: all go behind, none hidden");
            ImGui::SameLine();
            if (!lon) ImGui::TextColored(dim, "off");
            else if (disp_lhide_n_ + disp_lback_n_ + disp_lhide_off_ > 0) {
                ImGui::TextColored(dim, "%d hidden, %d behind", disp_lhide_n_, disp_lback_n_);
                if (disp_lhide_off_ > 0) {   // 13.11.2026 (S52): hides off at this state / step
                    ImGui::SameLine();
                    ImGui::TextColored(dim, "(%d drawn here)", disp_lhide_off_);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%d polygon(s) the layers hide are drawn at this state / step: no group of a\n"
                                          "higher layer than theirs is in the room here, as the game draws it", disp_lhide_off_);
                }
            }
            else if (disp_layers_on_) ImGui::TextColored(dim, "nothing under");
            else ImGui::TextColored(dim, "all on one layer");
        }
        {   // 21.12.2026 (S180, the player: "and by default hiding such polygons is set everywhere"): the doubles - a polygon under one of
            // its own group on the same corners, the console never shows it - hidden; off in this room - drawn, as before
            bool dbl = !layers_off(D, "doubles_hide");
            if (checkbox("Hide doubles###ddoubles", &dbl)) {
                if (dbl) D.erase(std::string("doubles_hide"));
                else D["doubles_hide"] = false;
                E.hist_next = dbl ? "Edit Mesh: doubles hidden" : "Edit Mesh: doubles drawn";
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Doubles: the disc's rooms hold some polygons twice - two of one group on the same corners. The console\n"
                                  "draws the first one over the others, so they are never seen; with depth they z-fight and show their\n"
                                  "other texture. On: each one under the first is hidden - in the view, the other pages and the bake\n"
                                  "(the game too). Not where the one on top is see-through or has transparent texels: what is under it\n"
                                  "shows. At this place: draw another one of them - the one over it is hidden. Off: all drawn, as before");
            ImGui::SameLine();
            if (!doubles_env()) ImGui::TextColored(dim, "off (DCME_DOUBLES=0)");
            else if (!dbl) ImGui::TextColored(dim, "off in this room");
            else if (disp_doubles_.empty()) ImGui::TextColored(dim, "none here");
            else ImGui::TextColored(dim, "%d hidden", (int)disp_doubles_.size());
        }
        // (the review) Original keeps its 7 columns as the shots of Page through go by (Cut off in a shot of the script's camera)
        const bool orig = disp_mode_ == 0, cut_on = orig && rec >= 0;
        std::set<uint32_t> cut_g;   // this shot's cut of whole pieces
        if (cut_on) {   // (S105) of all the records of its camera: hidden by one of them, kept by none
            const CamRules cg = cam_rules_of(D, recs);
            for (const PolyKey& k : cg.cut)
                if (!k.tq && !cg.keep.count(k)) cut_g.insert(k.gp);
        }
        const std::string find = disp_find_;
        const ImVec2 l0 = ImGui::GetCursorScreenPos();   // 07.11.2026: its bottom edge - drag: taller (list_grip)
        const float lw = ImGui::GetContentRegionAvail().x, lh = list_h("dpt", table_h((int)(disp_.groups.size() + disp_out_.size())), 260.0f);
        if (ImGui::BeginTable(orig ? "dpl7s" : "dpl6s", orig ? 7 : 6,
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit,
                              ImVec2(0, lh))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22);
            ImGui::TableSetupColumn("Group", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 72);
            ImGui::TableSetupColumn("Story", ImGuiTableColumnFlags_WidthFixed, 44);   // 13.11.2026 (S49)
            ImGui::TableSetupColumn("Show", ImGuiTableColumnFlags_WidthFixed, 70);
            ImGui::TableSetupColumn("Layer", ImGuiTableColumnFlags_WidthFixed, 80);   // 12.11.2026 (S39)
            if (orig) ImGui::TableSetupColumn("Cut", ImGuiTableColumnFlags_WidthFixed, 30);
            ImGui::TableHeadersRow();
            // 11.11.2026 (S38a): the pieces taken out of their groups (Take out, Marks of the room) first - their own eye
            int put_back = -1;
            for (size_t oi = 0; oi < disp_out_.size(); oi++) {
                DispOut& p = disp_out_[oi];
                ImGui::PushID(100000 + (int)oi);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                checkbox("###oeye", &p.on);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Drawn in this view, also with their groups hidden: this window only, to look behind them;\n"
                                      "not saved, the game does not see it");
                ImGui::TableSetColumnIndex(1);
                bool all = disp_sel_.size() == p.polys.size();
                for (const PolyKey& q : p.polys) all = all && disp_sel_.count(q) > 0;
                ImGui::PushStyleColor(ImGuiCol_Text, gold);
                if (ImGui::Selectable(strfmt("%s  %d###dout", p.name.c_str(), (int)p.polys.size()).c_str(), all)) {
                    disp_sel_ = p.polys;
                    disp_twins_.clear();
                }
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) {
                    std::map<uint32_t, int> from;
                    for (const PolyKey& q : p.polys) from[q.gp]++;
                    std::string tip = p.name + ": taken out of";
                    for (const auto& [gp, c] : from) tip += strfmt(" %s (%d)", hex_up(gp, 6).c_str(), c);
                    tip += "\nIts own eye draws them, their groups' do not\nClick: pick them";
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(dim, "taken out");
                ImGui::TableSetColumnIndex(4);
                if (ImGui::SmallButton("Put back")) put_back = (int)oi;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back to their groups: their groups' eyes draw them again");
                ImGui::PopID();
            }
            if (put_back >= 0) disp_out_.erase(disp_out_.begin() + put_back);
            for (size_t gi = 0; gi < disp_.groups.size(); gi++) {
                const BakeGroup& g = disp_.groups[gi];
                const std::string gps = hex_up(g.gp, 6);
                std::string kind = disp_.kind.count(g.gp) ? disp_.kind[g.gp] : std::string();
                const std::string src = disp_.src.count(g.gp) ? disp_.src[g.gp] : std::string();
                if (kind.empty()) kind = src;
                const std::string dlab = room_dyn_label(SNow.dyn, g.gp);   // 13.11.2026 (S49): what the story does to it
                if (!find.empty() && gps.find(find) == std::string::npos && kind.find(find) == std::string::npos && src.find(find) == std::string::npos &&
                    dlab.find(find) == std::string::npos)
                    continue;
                ImGui::PushID((int)gi);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool seen = !disp_off_.count(g.gp);
                if (checkbox("###eye", &seen)) { if (seen) disp_off_.erase(g.gp); else disp_off_.insert(g.gp); }
                if (ImGui::IsItemHovered()) {
                    int took = 0;   // (S38a) its polygons taken out: their own eye
                    for (const DispOut& p : disp_out_)
                        for (const PolyKey& q : p.polys) took += q.gp == g.gp ? 1 : 0;
                    // 21.11.2026 (S85): the eye is this window's only; what the game draws is Show
                    const char* eye = "Drawn in this view: this window only, to look behind it; not saved, the game does not see it\n"
                                      "(what the game draws - Show)";
                    if (took) ImGui::SetTooltip("%s\n%d of its polygons taken out: their own eye draws them", eye, took);
                    else ImGui::SetTooltip("%s", eye);
                }
                ImGui::TableSetColumnIndex(1);
                if (ImGui::Selectable(strfmt("%s  %d###dg", gps.c_str(), g.nt + g.nq).c_str(), disp_gsel_ == g.gp)) disp_gsel_ = g.gp;
                if (ImGui::IsItemHovered()) {
                    std::string tip = strfmt("Group %s: %d triangles, %d quads, signature %08X", gps.c_str(), g.nt, g.nq, g.sig);
                    if (!src.empty()) tip += "\nDrawn by: " + src;
                    if (auto bw = disp_.body.find(g.gp); bw != disp_.body.end()) {   // (S91)
                        tip += std::string("\nIts polygons: ") + body_why_text(bw->second);
                        if (for_scene) tip += "\nThe room's own Show and marks decide it, not the scene's (in the game too)";
                    }
                    if (!arr_of(X, "shots").empty()) {
                        auto c = disp_.console.find(g.gp);
                        tip += c != disp_.console.end() ? "\nThe console draws it in shots: " + c->second : std::string("\nThe console draws it in no shot");
                    }
                    tip += "\nDouble click: pick all its polygons";
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    disp_sel_.clear();
                    for (int i = 0; i < g.nt; i++) disp_sel_.insert(PolyKey{g.gp, 't', i});
                    for (int i = 0; i < g.nq; i++) disp_sel_.insert(PolyKey{g.gp, 'q', i});
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(dim, "%s", kind.c_str());
                ImGui::TableSetColumnIndex(3);   // 13.11.2026 (S49)
                const bool dyn_hsp = dlab == "hides" || dlab == "shows" || dlab == "prop";
                // 13.11.2026 (S50): the game's kind of the group (the main session's story file), else the studio's reading;
                // violet - the game changes it (the view outlines it so)
                auto gk = SNow.kind.find(g.gp);
                std::string gkind = gk != SNow.kind.end() ? gk->second : std::string();
                // (S50) a camera group an event takes away or swaps in some slot: its word, the slots in the tooltip
                std::string ev_tip;
                if (gkind.empty() || gkind == "camera" || gkind == "static") {
                    auto ge = SNow.gp_ev.find(g.gp);
                    if (ge != SNow.gp_ev.end()) {
                        std::string sl;
                        auto gs = SNow.gp_ev_slots.find(g.gp);
                        if (gs != SNow.gp_ev_slots.end())
                            for (int x : gs->second) sl += strfmt(" %d", x);
                        ev_tip = strfmt("The story file calls it %s, but an event takes away or swaps its piece in slot%s:", gkind.empty() ? "nothing" : gkind.c_str(),
                                        sl.c_str()) + " those pieces are dynamic (the view outlines them pink)";
                        gkind = ge->second;
                    } else if (group_dyn_word(L, g.gp) == "event") {   // 13.11.2026 (S53): ST204's safe and its door
                        ev_tip = strfmt("The story file calls it %s, but every shot of the room hides its slot and only an event shows it "
                                        "(its cutscene): dynamic - the view outlines it pink; the room without a scene does not draw it (a ghost), Show does",
                                        gkind.empty() ? "nothing" : gkind.c_str());
                        gkind = "event";
                    }
                }
                if (!gkind.empty() && !kind_in_play(gkind)) {   // 26.12.2026 (S200): as piece_kind has its pieces
                    std::string sl;
                    std::set<int> who;
                    for (const auto& [x, gs] : SNow.dyn.moved)
                        if (const auto m = gs.find(g.gp); m != gs.end()) {
                            sl += strfmt("%s%d", sl.empty() ? "" : ", ", x);
                            who.insert(m->second.begin(), m->second.end());
                        }
                    if (!sl.empty()) {
                        std::string by;
                        for (int x : who) by += strfmt("%s%d", by.empty() ? "" : ", ", x);
                        ev_tip = strfmt("The story file calls it %s; the script moves or turns it in slot %s (routine %s)", gkind.c_str(), sl.c_str(), by.c_str());
                        gkind = "moves";
                    }
                    for (const auto& [x, gs] : SNow.goes)   // (S203)
                        if (sl.empty() && gs.count(g.gp)) {
                            ev_tip = strfmt("The story file calls it %s; the room's start puts it in slot %d on some of its ways only, and nothing "
                                            "takes its place on the others: its light and shadow are not baked", gkind.c_str(), x);
                            gkind = "story";
                            break;
                        }
                }
                const bool g_dyn = gkind.empty() ? !dlab.empty() && dlab != "never" : kind_dynamic(gkind);
                const std::string word = !gkind.empty() ? gkind : dlab;
                if (!word.empty()) {
                    ImGui::TextColored(g_dyn ? kDynCol4 : dlab.empty() ? dim : dyn_col(dlab), "%s", word.c_str());
                    if (ImGui::IsItemHovered()) {
                        std::string tip = gkind.empty() ? std::string() : kind_words(gkind) + " (the game's story file " + SNow.kind_file + ")";
                        if (!ev_tip.empty()) tip += "\n" + ev_tip;
                        const std::string w = room_dyn_words(SNow.dyn, g.gp);
                        if (!w.empty()) tip += (tip.empty() ? "" : "\nThe studio reads the script: ") + w;
                        if (dyn_hsp) tip += "\nThe game leaves it to the story, as 1.07 did: a bake that draws it always does not hold it";
                        ImGui::SetTooltip("%s", tip.c_str());
                    }
                }
                ImGui::TableSetColumnIndex(4);
                // 21.11.2026 (S85): Game / Show / Hide (show_mode). Always of the auto-bake is Game now, so no warning of Always on a
                // piece the game changes any more (S49, S50): Show holds such a one where the script hides it, the game too
                const std::string show = show_of(g.gp);
                const int ck = show == "force" ? copy_of(g.gp) : -1;
                const int sm = show_mode(show);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::BeginCombo("###dshow", show_word(sm, ck).c_str(), ImGuiComboFlags_NoArrowButton)) {
                    if (ImGui::Selectable(show_word(0, -1).c_str(), sm == 0)) set_game(g.gp);
                    if (ImGui::Selectable("Show", sm == 1 && ck < 0)) set_show(g.gp, "force");
                    if (ImGui::Selectable("Hide", sm == 2)) set_show(g.gp, "never");
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered()) {
                    std::string tip = show_tip;
                    if (ck >= 0) tip += strfmt("\nShow k%d: only its copy of slot %d of the script's table (Their groups in Page through)", ck, ck);
                    if (sm == 1 && dlab == "never" && !g_dyn && !for_scene)
                        tip += "\nNo shot and no event of its script shows it: the game draws it only where the script puts it in a slot";
                    if (auto bw = disp_.body.find(g.gp); bw != disp_.body.end()) {   // 29.11.2026 (S91)
                        tip += std::string("\nIts polygons: ") + body_why_text(bw->second);
                        if (for_scene) tip += "\nThe room's own Show and marks decide it, not the scene's (in the game too)";
                    }
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                ImGui::TableSetColumnIndex(5);   // 12.11.2026 (S39): its layer
                {
                    const int lv0 = layer_g(g.gp);
                    int lv = lv0;
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::InputInt("###dlayer", &lv, 1, 1, ImGuiInputTextFlags_AutoSelectAll) && layer_clamp(lv) != lv0) set_layer_g(g.gp, lv);
                    if (ImGui::IsItemHovered()) {
                        int hid = 0, beh = 0;
                        for (const auto& [k, b] : disp_lby_)
                            if (b.over.gp == g.gp && !b.off) (b.hidden ? hid : beh)++;   // (S52) not a hide off now
                        std::string tip = strfmt("Layer %d of %s, 0-9 (a number or - / +): where its polygons z-fight with a lower\n"
                                                 "layer's, those are taken away - hidden when covered whole, else 6 mm behind", lv0, gps.c_str());
                        if (hid + beh) tip += strfmt("\nUnder it now: %d hidden, %d behind", hid, beh);
                        if (layers_off(D, "layers_on")) tip += "\nLayers are off (above the list)";
                        ImGui::SetTooltip("%s", tip.c_str());
                    }
                }
                if (orig) {
                    ImGui::TableSetColumnIndex(6);
                    bool cut = cut_g.count(g.gp) > 0;
                    ImGui::BeginDisabled(!cut_on);
                    const bool flip = checkbox("###dpcut", &cut) && cut_on;
                    ImGui::EndDisabled();
                    if (flip) {
                        E.hist_next = strfmt("Edit Mesh: %s %s in camera %d", cut ? "cut" : "uncut", gps.c_str(), cams[ccam].raw[2]);
                        json keep = json::array();
                        for (const json& c : C) {   // (S105) in all the records of its camera
                            PolyKey k;
                            if (rec_in(recs, c) && poly_from(c, k) && !k.tq && k.gp == g.gp) continue;
                            keep.push_back(c);
                        }
                        if (cut)
                            for (int q : recs) {
                                json c = poly_json(PolyKey{g.gp, 0, -1});
                                c["shot"] = q;
                                c["cut"] = true;
                                keep.push_back(c);
                            }
                        C = keep;
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", cut_on ? "The whole group is not drawn in this shot of Original"
                                                       : "A shot of the script's own camera: no camera of the room to cut it for");
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
            list_grip("dpt", l0.x, l0.y + lh, lw, lh);
        }
        cat_end(kCatPieces);
    }
    if (for_scene && !SP && !scene_pieces.empty())
        if (json* e = scr_scene_entry(D, true)) (*e)["pieces"] = scene_pieces;
    if (!disp_msg_.empty()) ImGui::TextColored(disp_msg_.rfind("Saved", 0) == 0 ? good : warn, "%s", disp_msg_.c_str());
    if (const auto hn = disp_held_.find(disp_.st); hn != disp_held_.end()) {   // 05.12.2026 (S104): Save held some of them
        ImGui::TextColored(warn, "%s", hn->second.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("They stay in the bake but the game does not take them. Save puts them in force again once the build\n"
                              "puts their piece's copy into the room's block (the piece in the script, made of the same polygons)");
    }
    // the view follows every change (a mark, a rule, a piece, the cut, the shot, Undo)
    // 06.11.2026: the room's own view (an undo, mods, a piece moved) put its mesh and clicks in the view - the display's again
    // (a click picked by the other list's numbers: another polygon of the display)
    disp_cut_live(L);   // 02.12.2026 (S97): the cut's camera where it is now (a moving one after Regina)
    if (disp_view_key(L) != disp_key_ || pick_gen_ != disp_pick_gen_) disp_refresh(L, true);
}

}  // namespace dc
