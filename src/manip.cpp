// manip.cpp - the one move / turn tool of the room's 3D view (02.11.2026, STUDIO plan item 23 S1.1): the math of the edit
// sheets' gizmo (ui_edit.cpp viewport_edit until S1.1) and of the Script sheet's handles (ui_scenario.cpp scenario_viewport
// until S1.2) as it was, each handle by its rules; see manip.h
#include "manip.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>

#include "core.h"
#include "placement.h"   // json, which ui_names.h needs before it
#include "ui_names.h"
#include "view3d.h"

namespace dc {

int manip_snap(float v, int step) {
    const float s = step > 1 ? roundf(v / step) * step : roundf(v);
    return (int)std::clamp(s, -32760.0f, 32760.0f);
}

static float manip_seg(float px, float py, float ax, float ay, float bx, float by) {   // a point to a segment, px
    const float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    float t = l2 > 0 ? ((px - ax) * vx + (py - ay) * vy) / l2 : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    const float dx = ax + vx * t - px, dy = ay + vy * t - py;
    return sqrtf(dx * dx + dy * dy);
}

// 09.11.2026 (S36, the player: "level with the XZ plane the arrows and the ring blur, grow a lot"): the image's scale at a
// place was a metre along X on the screen - looking along X that is a few px, and the arrows grew up to 50 m. Now a metre across
// the view (square to the eye's line: the same depth as the place, its whole length on the image), whichever way it looks
float manip_len_mm(const View3D& v, const float at[3]) {
    float e[3], t[3], so[2], tx, ty;
    v.eye_mm(e);
    v.target_mm(t);
    const float f[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
    float r[3] = {-f[2], 0, f[0]};   // f x the vertical; looking straight up or down - f x X
    if (r[0] * r[0] + r[2] * r[2] < 1e-6f * (f[0] * f[0] + f[1] * f[1] + f[2] * f[2]) + 1e-9f) {
        r[0] = 0;
        r[1] = f[2];
        r[2] = -f[1];
    }
    const float rl = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (rl < 1e-6f || !v.project(at[0], at[1], at[2], so[0], so[1]) ||
        !v.project(at[0] + r[0] / rl * 1000, at[1] + r[1] / rl * 1000, at[2] + r[2] / rl * 1000, tx, ty))
        return 1000;
    const float px = std::max(4.0f, sqrtf((tx - so[0]) * (tx - so[0]) + (ty - so[1]) * (ty - so[1])));
    return std::clamp(1000.0f * 95.0f / px, 50.0f, 50000.0f);
}

// the arrows ~95 px long on the screen (50 mm .. 50 m), the ring 0.8 of them, 48 pieces
ManipGeo manip_geo(const View3D& v, const ManipSpec& s) {
    ManipGeo g;
    if (!s.pivot) return g;
    const float ox = s.at[0], oy = s.at[1], oz = s.at[2];
    if (!v.project(ox, oy, oz, g.so[0], g.so[1])) return g;
    g.len_mm = manip_len_mm(v, s.at);
    const float ax[3][3] = {{g.len_mm, 0, 0}, {0, -g.len_mm, 0}, {0, 0, g.len_mm}};
    for (int k = 0; k < 3; k++)
        if (!v.project(ox + ax[k][0], oy + ax[k][1], oz + ax[k][2], g.tip[k][0], g.tip[k][1])) return g;
    if (s.turn >= 0)
        for (int k = 0; k <= 48; k++) {
            const float a = k * 6.2831853f / 48, rr = 0.8f * g.len_mm;
            float rx, ry;
            if (v.project(ox + rr * sinf(a), oy, oz + rr * cosf(a), rx, ry)) { g.ring.push_back(rx); g.ring.push_back(ry); }
        }
    g.ok = true;
    return g;
}

// 02.11.2026 (S1.3): where the mouse meets the upright plane through g that faces the view (the cameras' and collision's
// drag_at with vertical, as it was)
static bool manip_upright(const View3D& v, float mx, float my, const float g[3], float out[3]) {
    float o[3], d[3], e[3], t[3];
    if (!v.ray(mx, my, o, d)) return false;
    v.eye_mm(e);
    v.target_mm(t);
    float nx = t[0] - e[0], nz = t[2] - e[2];
    const float nl = sqrtf(nx * nx + nz * nz);
    if (nl < 1) return false;
    nx /= nl;
    nz /= nl;
    const float dn = d[0] * nx + d[2] * nz;
    if (fabsf(dn) < 1e-4f) return false;
    const float s = ((g[0] - o[0]) * nx + (g[2] - o[2]) * nz) / dn;
    if (s <= 0) return false;
    for (int k = 0; k < 3; k++) out[k] = o[k] + d[k] * s;
    return true;
}

// s1_fix (E7): the plane at g's height (View3D::ground, as moves 3 and 4) or the upright one (moves 2), for the probes' lines
bool manip_plane(const View3D& v, float mx, float my, const float g[3], bool upright, float out[3]) {
    if (upright) return manip_upright(v, mx, my, g, out);
    float gx, gz;
    if (!v.ground(mx, my, g[1], gx, gz)) return false;
    out[0] = gx;
    out[1] = g[1];
    out[2] = gz;
    return true;
}

// 10.11.2026 (S37d, the player: "yes, do it" - a zone dragged at a view along the floor flew off tens of metres): the plane's
// point under the mouse runs off to the horizon as the ray lies down onto the plane (1 px - metres; over the horizon there is
// none, and the zone jumped back). A steady handle keeps the plane's own point while the ray goes down onto it at 10 degrees
// or steeper (as before, to the float); shallower, the distance from the eye's foot along the mouse's way grows on at the rate
// it had at 10 degrees (the curve's tangent there: no kink), so each px moves it a bounded way and the horizon is no edge
struct SteadyHit {
    float g[2] = {}, u[2] = {}, foot[2] = {};   // the point (x z), the mouse's way along the plane, the ray's start over it
    float rho = 0;                               // the point's distance from the foot
    bool exact = false;                          // the plane's own point
};
static const float kSteadyRad = 0.17453293f, kSteadySin = 0.17364818f, kSteadyTan = 0.17632698f;   // 10 degrees

static bool steady_hit(const View3D& v, float mx, float my, float y, SteadyHit& r) {
    float o[3], d[3];
    if (!v.ray(mx, my, o, d)) return false;
    const float h = y - o[1];                 // game Y down: above the plane > 0
    const float s = h >= 0 ? d[1] : -d[1];    // the sine of the ray's angle down onto the plane (below 0: away from it)
    const float hl = sqrtf(d[0] * d[0] + d[2] * d[2]);
    r.foot[0] = o[0];
    r.foot[1] = o[2];
    r.u[0] = hl > 1e-6f ? d[0] / hl : 0;
    r.u[1] = hl > 1e-6f ? d[2] / hl : 0;
    r.exact = s >= kSteadySin;
    if (r.exact) {
        if (!v.ground(mx, my, y, r.g[0], r.g[1])) return false;
        r.rho = hypotf(r.g[0] - o[0], r.g[1] - o[2]);
        return true;
    }
    const float a = fabsf(h);
    r.rho = a / kSteadyTan + (kSteadyRad - asinf(std::max(-1.0f, s))) * a / (kSteadySin * kSteadySin);
    r.g[0] = o[0] + r.u[0] * r.rho;
    r.g[1] = o[2] + r.u[1] * r.rho;
    return true;
}

bool manip_plane_steady(const View3D& v, float mx, float my, float y, float beyond, float out[2], bool* exact) {
    SteadyHit r;
    if (!steady_hit(v, mx, my, y, r)) return false;
    out[0] = r.g[0] + r.u[0] * beyond;   // beyond 0: the point itself, to the float
    out[1] = r.g[1] + r.u[1] * beyond;
    if (exact) *exact = r.exact;
    return true;
}

// the steady press: the plane's point under the mouse (g0, beyond 0, as before); a press shallower than 10 degrees - on the
// mouse's way at the pressed point's own distance (beyond: that minus the steady one), so the point keeps up with the mouse
// sideways; no ray - the point's own (as E2)
static void steady_press(const View3D& v, float mx, float my, const float at[3], float g0[2], float& beyond) {
    SteadyHit r;
    beyond = 0;
    g0[0] = at[0];
    g0[1] = at[2];
    if (!steady_hit(v, mx, my, at[1], r)) return;
    if (!r.exact) beyond = hypotf(at[0] - r.foot[0], at[2] - r.foot[1]) - r.rho;
    g0[0] = r.g[0] + r.u[0] * beyond;
    g0[1] = r.g[1] + r.u[1] * beyond;
}

// Q / E (1/16 a turn) over the view or the panel, Ctrl+wheel over the view (1/64): the way and the step (dir 0: none); the
// turn step when set
static void manip_keys(const ManipEnv& env, int& dir, int& st) {
    const ImGuiIO& io = ImGui::GetIO();
    dir = st = 0;
    if (env.hovered && !env.flying && io.KeyCtrl && io.MouseWheel != 0) { dir = io.MouseWheel > 0 ? 1 : -1; st = env.step_turn ? env.step_turn : 64; }
    const bool qe = env.keys && !io.KeyCtrl && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !env.qe_block;
    if (qe && ImGui::IsKeyPressed(ImGuiKey_Q)) { dir = -1; st = env.step_turn ? env.step_turn : 256; }
    if (qe && ImGui::IsKeyPressed(ImGuiKey_E)) { dir = 1; st = env.step_turn ? env.step_turn : 256; }
}

// the extras' planes at the press or when Shift changes: moves 4's offset on the plane at its height, moves 2's on the upright one
void Manip::anchor(const View3D& v, const float at[3], float mx, float my) {
    float gx, gz, u[3];
    p_.go[0] = p_.go[1] = 0;
    if (v.ground(mx, my, at[1], gx, gz)) { p_.go[0] = at[0] - gx; p_.go[1] = at[2] - gz; }
    p_.v0 = at[1];
    p_.vo = 0;
    if (manip_upright(v, mx, my, at, u)) { p_.v0 = u[1]; p_.vo = at[1] - u[1]; }
}

// the handle under the mouse: the lowest prio among those within their radius, the nearest of equal prio (the first of equal)
int Manip::hit(const ManipEnv& env, const ManipSpec& s, float mx, float my) const {
    int best = MH_NONE, best_prio = INT_MAX;
    float best_d = FLT_MAX;
    auto offer = [&](int id, int prio, float d) {
        if (prio < best_prio || (prio == best_prio && d < best_d)) { best = id; best_prio = prio; best_d = d; }
    };
    for (const ManipHandle& h : s.handles) {
        float sx, sy, ax, ay, bx, by;
        if (!env.view->project(h.at[0], h.at[1], h.at[2], sx, sy)) continue;
        float d = h.shape == 0 ? std::max(fabsf(mx - sx), fabsf(my - sy)) : hypotf(mx - sx, my - sy);
        if (h.seg) {   // S37c: anywhere along its line - out of the zone within r_px, into it within r_in (1 px at least: the
                       // line itself, whichever way a hair off it)
            if (!env.view->project(h.ends[0][0], h.ends[0][1], h.ends[0][2], ax, ay) ||
                !env.view->project(h.ends[1][0], h.ends[1][1], h.ends[1][2], bx, by))
                continue;
            const float l = hypotf(bx - ax, by - ay), tr = std::min(h.seg_trim, l * 0.5f) / std::max(l, 1e-3f);
            d = manip_seg(mx, my, ax + (bx - ax) * tr, ay + (by - ay) * tr, bx - (bx - ax) * tr, by - (by - ay) * tr);
            float ix, iy;
            if (d > std::max(h.r_in, 1.0f) && env.view->project(h.inner[0], h.inner[1], h.inner[2], ix, iy) &&
                ((bx - ax) * (my - ay) - (by - ay) * (mx - ax)) * ((bx - ax) * (iy - ay) - (by - ay) * (ix - ax)) > 0)
                continue;
        }
        if (h.shape == 0 ? d <= h.r_px : d < h.r_px) offer(MH_EXTRA + h.id, h.prio, d);
    }
    const ManipGeo& g = geo_;
    if (!g.ok) return best;
    if (s.axes) {
        const float dc = std::max(fabsf(mx - g.so[0]), fabsf(my - g.so[1]));
        if (dc <= s.r_centre) offer(MH_CENTRE, s.prio_centre, dc);
        for (int k = 0; k < 3; k++) {
            const float d = manip_seg(mx, my, g.so[0], g.so[1], g.tip[k][0], g.tip[k][1]);
            if (d < s.r_axes) offer(MH_X + k, s.prio_axes, d);
        }
    }
    if (s.turn >= 0)
        for (size_t k = 0; k + 3 < g.ring.size(); k += 2) {
            const float d = manip_seg(mx, my, g.ring[k], g.ring[k + 1], g.ring[k + 2], g.ring[k + 3]);
            if (d < s.r_ring) { offer(MH_RING, s.prio_ring, d); break; }
        }
    return best;
}

// the press: where the point and the mouse were, where the point is on the screen from the mouse (the foot stays under it),
// the angle at the mouse about the point on its height (a ring drag turns from there)
void Manip::start(const ManipEnv& env, const ManipSpec& spec, int handle, float mx, float my) {
    p_ = Press();
    p_.handle = handle;
    p_.mouse0[0] = mx;
    p_.mouse0[1] = my;
    p_.shift = ImGui::GetIO().KeyShift;
    const float* at = spec.at;
    for (const ManipHandle& h : spec.handles)
        if (handle == MH_EXTRA + h.id) at = h.at;
    for (int k = 0; k < 3; k++) p_.at0[k] = p_.last[k] = at[k];
    p_.turn0 = spec.turn >= 0 ? spec.turn : 0;
    float sx, sy, gx, gz;
    if (env.view->project(at[0], at[1], at[2], sx, sy)) { p_.off[0] = sx - mx; p_.off[1] = sy - my; }
    if (env.view->ground(mx, my, spec.at[1], gx, gz)) ang0_ = atan2f(gx - spec.at[0], gz - spec.at[2]);
    for (const ManipHandle& h : spec.handles)   // 02.11.2026 (S1.2): moves 3 - the mouse's ground at the press, on its height
        if (handle == MH_EXTRA + h.id && h.moves == 3) {
            p_.g0[0] = at[0];   // s1_fix (E2): no ground under the mouse (over the horizon) - the point's own, as Collision had
            p_.g0[1] = at[2];
            p_.beyond = 0;
            if (h.steady) steady_press(*env.view, mx, my, at, p_.g0, p_.beyond);   // S37d
            else env.view->ground(mx, my, at[1], p_.g0[0], p_.g0[1]);
        }
    if (handle >= MH_EXTRA) anchor(*env.view, at, mx, my);   // S1.3: moves 2 and 4
    if (handle == MH_BODY || handle == MH_CENTRE) {           // 08.11.2026: Shift in the drag - up / down from here
        p_.shift = p_.lifted = p_.shift && spec.lift;          // Shift at the press (the square): up / down from the start
        for (int k = 0; k < 3; k++) p_.bat[k] = at[k];
        p_.boff[0] = p_.off[0];
        p_.boff[1] = p_.off[1];
        anchor(*env.view, at, mx, my);
    }
}

void Manip::grab(const ManipEnv& env, const ManipSpec& spec, int handle) {
    if (busy() || !env.view || spec.read_only) return;
    const ImGuiIO& io = ImGui::GetIO();
    start(env, spec, handle, io.MousePos.x - env.img_x, io.MousePos.y - env.img_y);
}

void Manip::reset() {
    p_ = Press();
    hot_ = MH_NONE;
    spent_ = false;
}

bool Manip::eats_rmb() const {
    if (busy() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) return true;   // this press cancels the drag (frame() may come later)
    // s1_fix (E3): only the press that cancelled - a later right press is the view's whether or not frame() ran in between
    return eat_rmb_ && ImGui::GetIO().MouseClickedTime[ImGuiMouseButton_Right] == eat_t_ &&
           (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Right));
}

void Manip::eat_rmb() {
    eat_rmb_ = true;
    eat_t_ = ImGui::GetIO().MouseClickedTime[ImGuiMouseButton_Right];
}

// a live drag: the new place from the press and the mouse only
void Manip::live(const ManipEnv& env, const ManipSpec& spec, float mx, float my, ManipOut& o) {
    const ImGuiIO& io = ImGui::GetIO();
    const View3D& v = *env.view;
    // 08.11.2026 (S22e, PLAN_43 S9): Ctrl held in a drag - no step (whole mm; the turn free)
    const int step = io.KeyCtrl ? 1 : env.step_mm;
    const ManipGeo& g = geo_;
    const float ddx = mx - p_.mouse0[0], ddy = my - p_.mouse0[1];
    float n[3] = {p_.at0[0], p_.at0[1], p_.at0[2]};
    bool raw = false;              // S1.3: d is the mouse's own move rd (an extra that does not snap)
    float rd[3] = {0, 0, 0};
    const int h = p_.handle;
    if (h >= MH_X && h <= MH_Z) {
        // the mouse's move along the arrow on the screen (this frame's arrow), in mm; the base is the press
        if (g.ok) {
            const int k = h - MH_X;
            const float ux = g.tip[k][0] - g.so[0], uy = g.tip[k][1] - g.so[1], l2 = ux * ux + uy * uy;
            if (l2 > 4) {
                const float d = (ddx * ux + ddy * uy) / l2 * g.len_mm;
                if (k == 0) n[0] = (float)manip_snap(n[0] + d, step);
                if (k == 1) {   // an item on its floor (425 mm each); an enemy alone sticks to a floor within 200 mm; else the step
                    const float want = n[1] - d;
                    float fl;
                    if (spec.y_grid > 0) n[1] = (float)manip_snap(want, spec.y_grid);
                    else if (spec.y_stick > 0 && env.room && floor_at(*env.room, n[0], n[2], want, fl) && fabsf(fl - want) < spec.y_stick) n[1] = fl;
                    else n[1] = (float)manip_snap(want, step);
                }
                if (k == 2) n[2] = (float)manip_snap(n[2] + d, step);
                o.axis = k;
                o.moved = true;
            }
        }
    } else if (h == MH_BODY || h == MH_CENTRE) {
        // 08.11.2026 (plan 4.3.23, the rest of S1: "Shift's height in the drag besides the cameras and collision"): Shift held -
        // up / down on the upright plane through the point that faces the view (an item by its floors, an enemy alone sticks to a
        // floor near, else the step), across it stays; a change of Shift goes on from where the point is then. at0 and d stay
        // the press's, so a caller writes the same way (one thing: at, a group: d). Once lifted, the rest of the drag goes across
        // at its height (the floor under the mouse would drop it behind), so Shift let go before the button leaves it where it is
        const bool sh = spec.lift && io.KeyShift;
        if (sh != p_.shift) {
            p_.shift = sh;
            if (sh) p_.lifted = true;
            for (int k = 0; k < 3; k++) p_.bat[k] = p_.last[k];
            float sx, sy;
            p_.boff[0] = p_.boff[1] = 0;
            if (v.project(p_.bat[0], p_.bat[1], p_.bat[2], sx, sy)) { p_.boff[0] = sx - mx; p_.boff[1] = sy - my; }
            anchor(v, p_.bat, mx, my);
        }
        for (int k = 0; k < 3; k++) n[k] = p_.bat[k];
        if (p_.shift) {
            float u[3], fl;
            if (manip_upright(v, mx, my, p_.bat, u)) {
                const float want = u[1] + p_.vo;
                if (spec.y_grid > 0) n[1] = (float)manip_snap(want, spec.y_grid);
                else if (spec.y_stick > 0 && env.room && floor_at(*env.room, n[0], n[2], want, fl) && fabsf(fl - want) < spec.y_stick) n[1] = fl;
                else n[1] = (float)manip_snap(want, step);
                o.axis = 1;
                o.moved = true;
            }
        } else {
            // the foot where the mouse is plus the offset: along the game's floor (the mark of a thing that stands), else on the
            // plane of its height (the square, a piece, no floor there)
            const float fx = mx + p_.boff[0], fy = my + p_.boff[1];
            float ro[3], rd[3], p[3], gx, gz;
            if (h == MH_BODY && spec.stands && !p_.lifted && env.room && v.ray(fx, fy, ro, rd) && floor_hit(*env.room, ro, rd, p)) {
                n[0] = p[0]; n[1] = p[1]; n[2] = p[2];
                o.on_floor = o.moved = true;
            } else if (v.ground(fx, fy, p_.bat[1], gx, gz)) { n[0] = gx; n[2] = gz; o.moved = true; }
            n[0] = (float)manip_snap(n[0], step);
            n[2] = (float)manip_snap(n[2], step);
            float fy2;
            if (o.on_floor && floor_at(*env.room, n[0], n[2], n[1], fy2)) n[1] = fy2;   // the floor at the place on the step's grid
        }
        o.lifted = p_.lifted;
    } else if (h == MH_RING) {
        // the angle at the mouse on the ground plane of the point's height; the turn step, or 11.25 degrees with Shift when free
        float gx, gz;
        if (spec.turn >= 0 && v.ground(mx, my, p_.at0[1], gx, gz)) {
            const float a = atan2f(gx - p_.at0[0], gz - p_.at0[2]);
            const int st = io.KeyCtrl ? 0 : env.step_turn ? env.step_turn : io.KeyShift ? 128 : 0;
            const int raw = (int)lroundf((a - ang0_) * 4096.0f / 6.2831853f);
            int d = ((raw + 2048) & 4095) - 2048;   // a group: the turn from the press, whole steps of it
            if (st) d = (int)lroundf((float)d / st) * st;
            int r = (p_.turn0 + raw) & 4095;        // one thing: its turn onto the step's grid
            if (st) r = ((r + st / 2) / st * st) & 4095;
            o.turn = r;
            o.dturn = d;
            o.moved = true;
        }
    } else if (h >= MH_EXTRA) {
        // an extra handle by its own mode; with shift_up Shift moves it up / down (a change of Shift starts from where it is)
        const ManipHandle* eh = nullptr;
        for (const ManipHandle& x : spec.handles)
            if (h == MH_EXTRA + x.id) eh = &x;
        if (eh) {
            // 02.11.2026 (S1.3, F7): a change of Shift goes on from where the point is now (the caller's: its data as written),
            // the mouse's planes taken again there
            const bool su = spec.shift_up || eh->shift_up;
            if (su && io.KeyShift != p_.shift) {
                p_.shift = io.KeyShift;
                p_.mouse0[0] = mx;
                p_.mouse0[1] = my;
                for (int k = 0; k < 3; k++) p_.at0[k] = p_.last[k] = eh->at[k];
                float sx, sy;
                if (v.project(p_.at0[0], p_.at0[1], p_.at0[2], sx, sy)) { p_.off[0] = sx - mx; p_.off[1] = sy - my; }
                p_.g0[0] = p_.at0[0];   // s1_fix (E2): no ground there - the point's own, not the old height's
                p_.g0[1] = p_.at0[2];
                p_.beyond = 0;
                if (eh->steady) steady_press(v, mx, my, p_.at0, p_.g0, p_.beyond);
                else v.ground(mx, my, p_.at0[1], p_.g0[0], p_.g0[1]);
                anchor(v, p_.at0, mx, my);
                o.anchor = true;
            }
            for (int k = 0; k < 3; k++) n[k] = p_.at0[k];
            auto snap = [&](float to, float from) {
                if (!eh->snap) return to;
                return eh->snap_delta ? from + (float)manip_snap(to - from, step) : (float)manip_snap(to, step);
            };
            const int mode = su && io.KeyShift ? 2 : eh->moves;
            if (mode == 3) {   // 02.11.2026 (S1.2): the mouse's own move on the plane of its height since the press (a Script zone
                               // as scenario_viewport moved it: the middle by whole steps, a corner onto the grid); S37d: steady -
                               // at a low view a steady way (manip_plane_steady), the same point while the ray is 10 degrees or steeper
                float gx, gz, sg[2];
                const bool on = eh->steady ? manip_plane_steady(v, mx, my, p_.at0[1], p_.beyond, sg) : v.ground(mx, my, p_.at0[1], gx, gz);
                if (on && eh->steady) {
                    gx = sg[0];
                    gz = sg[1];
                }
                if (on) {
                    if (!eh->snap) {   // S1.3: d is the mouse's own move (collision: drag_result's d as it was)
                        raw = true;
                        rd[0] = gx - p_.g0[0];
                        rd[2] = gz - p_.g0[1];
                        n[0] = p_.at0[0] + rd[0];
                        n[2] = p_.at0[2] + rd[2];
                    } else if (eh->snap_delta) {
                        n[0] = p_.at0[0] + (float)manip_snap(gx - p_.g0[0], step);
                        n[2] = p_.at0[2] + (float)manip_snap(gz - p_.g0[1], step);
                    } else {
                        n[0] = (float)manip_snap(p_.at0[0] + gx - p_.g0[0], step);
                        n[2] = (float)manip_snap(p_.at0[2] + gz - p_.g0[1], step);
                    }
                    o.moved = true;
                }
            } else if (mode == 2) {   // S1.3: up / down on the upright plane through the point that faces the view (the cameras'
                                      // and collision's as they were): the mouse's height plus the press's offset, raw: its move
                float u[3];
                if (manip_upright(v, mx, my, p_.at0, u)) {
                    if (!eh->snap) {
                        raw = true;
                        rd[1] = u[1] - p_.v0;
                        n[1] = p_.at0[1] + rd[1];
                    } else n[1] = (float)manip_snap(u[1] + p_.vo, step);
                    o.axis = 1;
                    o.moved = true;
                }
            } else if (mode == 4) {   // S1.3: where the mouse meets the plane of its height plus the press's offset (a camera's)
                float gx, gz;
                if (v.ground(mx, my, p_.at0[1], gx, gz)) {
                    n[0] = snap(gx + p_.go[0], p_.at0[0]);
                    n[2] = snap(gz + p_.go[1], p_.at0[2]);
                    o.moved = true;
                }
            } else {
                const float fx = mx + p_.off[0], fy = my + p_.off[1];
                float ro[3], rd[3], p[3], gx, gz;
                if (mode == 1 && env.room && v.ray(fx, fy, ro, rd) && floor_hit(*env.room, ro, rd, p)) {
                    n[0] = p[0]; n[1] = p[1]; n[2] = p[2];
                    o.on_floor = o.moved = true;
                } else if (v.ground(fx, fy, p_.at0[1], gx, gz)) { n[0] = gx; n[2] = gz; o.moved = true; }
                n[0] = snap(n[0], p_.at0[0]);
                n[2] = snap(n[2], p_.at0[2]);
                float fy2;
                if (o.on_floor && floor_at(*env.room, n[0], n[2], n[1], fy2)) n[1] = fy2;
            }
        }
    }
    o.turn0 = p_.turn0;
    if (o.turn < 0) o.turn = spec.turn >= 0 ? p_.turn0 : -1;
    for (int k = 0; k < 3; k++) {
        o.at0[k] = p_.at0[k];
        o.at[k] = n[k];
        o.d[k] = raw ? rd[k] : n[k] - p_.at0[k];
        if (o.moved) p_.last[k] = n[k];
    }
    if (o.moved) o.tip = h == MH_RING ? drag_turn_text(o.turn, o.turn0) : drag_move_text(o.d[0], -o.d[1], o.d[2], o.axis);
}

ManipOut Manip::frame(const ManipEnv& env, const ManipSpec& spec, bool press_ok) {
    ManipOut o;
    const ImGuiIO& io = ImGui::GetIO();
    if (eat_rmb_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseReleased(ImGuiMouseButton_Right)) eat_rmb_ = false;
    if (spent_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) spent_ = false;
    geo_ = env.view ? manip_geo(*env.view, spec) : ManipGeo();
    if (!env.view) return o;
    const float mx = io.MousePos.x - env.img_x, my = io.MousePos.y - env.img_y;
    if (p_.handle) {
        hot_ = MH_NONE;
        o.handle = p_.handle;
        for (int k = 0; k < 3; k++) o.at0[k] = o.at[k] = p_.at0[k];
        o.turn0 = o.turn = spec.turn >= 0 ? p_.turn0 : -1;
        // F5: Esc or a right press - back to the start, no step; the right button opens nothing until it is up
        const bool rmb = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (rmb || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            o.phase = MP_CANCEL;
            if (rmb) eat_rmb();
            spent_ = ImGui::IsMouseDown(ImGuiMouseButton_Left);
            p_ = Press();
            return o;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // let go: a drag ends, a press that did not move is a click
            o.phase = p_.live ? MP_END : MP_CLICK;
            for (int k = 0; k < 3; k++) { o.at[k] = p_.last[k]; o.d[k] = p_.last[k] - p_.at0[k]; }
            p_ = Press();
            return o;
        }
        // s1_fix (S1C-1): Q / E or Ctrl+wheel while the arrows, the square or the mark are held - the turn from now (the caller
        // writes it: one record of the edit sheets, as before S1.1); not in the ring's own drag nor on an extra
        if (p_.handle != MH_RING && p_.handle < MH_EXTRA && spec.turn >= 0 && !spec.read_only) {
            int dir, st;
            manip_keys(env, dir, st);
            if (dir) o.key_turn = turn_step(spec.turn, dir, st);
        }
        const float ddx = mx - p_.mouse0[0], ddy = my - p_.mouse0[1];
        bool begin = false;
        if (!p_.live && ddx * ddx + ddy * ddy >= 9) p_.live = begin = true;   // 3 px: a click only picks
        if (!p_.live) return o;
        o.phase = begin ? MP_BEGIN : MP_LIVE;
        o.turn = -1;
        live(env, spec, mx, my, o);
        return o;
    }
    hot_ = MH_NONE;
    if (env.locked || spent_) return o;
    if (env.hovered) {
        hot_ = hit(env, spec, mx, my);
        if (hot_ && press_ok && !spec.read_only && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            start(env, spec, hot_, mx, my);
            return o;   // pressed: busy from now, the drag starts at 3 px
        }
    }
    // a turn by the keys: Ctrl+wheel over the view (1/64 a turn), Q / E over the view or the panel (1/16); the turn step when
    // set, the first turn onto its grid (turn_step)
    if (spec.turn < 0 || spec.read_only) return o;
    int dir, st;
    manip_keys(env, dir, st);
    if (!dir) return o;
    o.phase = MP_TURN;
    o.handle = MH_RING;
    for (int k = 0; k < 3; k++) o.at0[k] = o.at[k] = spec.at[k];
    o.turn0 = spec.turn;
    o.turn = turn_step(spec.turn, dir, st);
    o.dturn = dir * st;
    o.moved = true;
    o.tip = drag_turn_text(o.turn, o.turn0);
    return o;
}

void manip_group(const ManipOut& o, const float spin[3], const std::vector<ManipMember>& start, int lift, const RoomInfo* room,
                 std::vector<ManipMember>& now) {
    now = start;
    const bool turning = o.phase == MP_TURN || o.handle == MH_RING;
    const int d = o.dturn;
    const float a = d * 6.2831853f / 4096.0f, ca = cosf(a), sa = sinf(a);
    for (size_t k = 0; k < start.size(); k++) {
        const ManipMember& s = start[k];
        ManipMember& m = now[k];
        float tx = s.at[0] + o.d[0], ty = s.at[1], tz = s.at[2] + o.d[2];
        if (turning) {
            const float rx = s.at[0] - spin[0], rz = s.at[2] - spin[2];
            tx = spin[0] + rx * ca + rz * sa;
            tz = spin[2] - rx * sa + rz * ca;
            if (s.turn >= 0) m.turn = (s.turn + d) & 4095;
        } else if (lift == 1) {
            float fy;
            ty = room && floor_at(*room, tx, tz, s.at[1] + o.d[1], fy) ? fy : s.at[1] + o.d[1];
        } else if (lift == 2) ty = s.at[1] + o.d[1];
        m.at[0] = tx;
        m.at[1] = ty;
        m.at[2] = tz;
    }
}

// the handles over the view; 02.11.2026 (F6): each over a dark outline, the one under the mouse or held yellow
void Manip::draw(ImDrawList* dl, const ManipEnv& env, const ManipSpec& spec) const {
    if (!dl || !env.view) return;
    const View3D& v = *env.view;
    const ManipGeo g = manip_geo(v, spec);
    const ImU32 hotc = IM_COL32(255, 220, 70, 255), dark = IM_COL32(10, 11, 14, 200);
    const int act = p_.handle ? p_.handle : hot_;
    for (const ManipHandle& h : spec.handles) {
        float sx, sy;
        if (!v.project(h.at[0], h.at[1], h.at[2], sx, sy)) continue;
        const ImVec2 c(env.img_x + sx, env.img_y + sy);
        const bool on = act == MH_EXTRA + h.id;
        const ImU32 col = on ? hotc : (ImU32)h.col;
        // s1_fix (E6): a sized dot or ring as the cameras had them before S1.3 (5.5 px, 7 when picked, hot or held)
        const float r = h.size > 0 ? (on ? std::max(h.size, 7.0f) : h.size) : h.shape == 1 ? 4.5f : 7.0f;
        if (h.shape == 0) {
            dl->AddRectFilled(ImVec2(c.x - 7.5f, c.y - 7.5f), ImVec2(c.x + 7.5f, c.y + 7.5f), dark);
            dl->AddRectFilled(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), col);
        } else if (h.shape == 1) {
            dl->AddCircleFilled(c, r + 1.5f, dark);
            dl->AddCircleFilled(c, r, col);
        } else {
            dl->AddCircle(c, r, dark, 0, h.size > 0 ? 4.5f : 4.0f);
            dl->AddCircle(c, r, col, 0, h.size > 0 ? 2.5f : 2.0f);
        }
        if (h.label && *h.label && h.size > 0) {   // above right of it, over a dark copy (readable on a bright wall)
            dl->AddText(ImVec2(c.x + r + 4, c.y - r - 11), dark, h.label);
            dl->AddText(ImVec2(c.x + r + 3, c.y - r - 12), col, h.label);
        } else if (h.label && *h.label) {
            dl->AddText(ImVec2(c.x + 10, c.y - 6), dark, h.label);
            dl->AddText(ImVec2(c.x + 9, c.y - 7), col, h.label);
        }
    }
    if (!g.ok) return;
    const ImVec2 o(env.img_x + g.so[0], env.img_y + g.so[1]);
    std::vector<ImVec2> pts;
    if (spec.turn >= 0)
        for (size_t k = 0; k + 1 < g.ring.size(); k += 2) pts.push_back(ImVec2(env.img_x + g.ring[k], env.img_y + g.ring[k + 1]));
    const float rw = act == MH_RING ? 3.0f : 2.0f;
    if (pts.size() > 1) dl->AddPolyline(pts.data(), (int)pts.size(), dark, 0, rw + 2.0f);
    if (!spec.axes) {
        if (pts.size() > 1) dl->AddPolyline(pts.data(), (int)pts.size(), act == MH_RING ? hotc : IM_COL32(225, 225, 225, 210), 0, rw);
        return;
    }
    struct Arrow { ImVec2 t, a, b, c, txt; bool head; };
    Arrow ar[3];
    for (int k = 0; k < 3; k++) {   // the line to the tip, its head 12 px long, the letter past it
        Arrow& w = ar[k];
        w.t = ImVec2(env.img_x + g.tip[k][0], env.img_y + g.tip[k][1]);
        float dx = w.t.x - o.x, dy = w.t.y - o.y;
        const float l = sqrtf(dx * dx + dy * dy);
        w.head = l > 1;
        if (!w.head) continue;
        dx /= l;
        dy /= l;
        const ImVec2 b(w.t.x - dx * 12, w.t.y - dy * 12);
        w.a = ImVec2(w.t.x + dx * 4, w.t.y + dy * 4);
        w.b = ImVec2(b.x - dy * 6, b.y + dx * 6);
        w.c = ImVec2(b.x + dy * 6, b.y - dx * 6);
        w.txt = ImVec2(w.t.x + dx * 10 - 4, w.t.y + dy * 10 - 7);
    }
    for (int k = 0; k < 3; k++) {   // the dark outlines first: no arrow's outline over another's colour
        dl->AddLine(o, ar[k].t, dark, (act == MH_X + k ? 4.0f : 3.0f) + 2.0f);
        if (ar[k].head) dl->AddTriangle(ar[k].a, ar[k].b, ar[k].c, dark, 2.5f);
    }
    if (pts.size() > 1) dl->AddPolyline(pts.data(), (int)pts.size(), act == MH_RING ? hotc : IM_COL32(225, 225, 225, 210), 0, rw);
    static const char* names[3] = {"X", "Y", "Z"};
    const ImU32 col[3] = {IM_COL32(235, 70, 70, 255), IM_COL32(95, 215, 95, 255), IM_COL32(80, 140, 255, 255)};
    for (int k = 0; k < 3; k++) {
        const ImU32 c = act == MH_X + k ? hotc : col[k];
        dl->AddLine(o, ar[k].t, c, act == MH_X + k ? 4.0f : 3.0f);
        if (!ar[k].head) continue;
        dl->AddTriangleFilled(ar[k].a, ar[k].b, ar[k].c, c);
        dl->AddText(ar[k].txt, c, names[k]);
    }
    const bool sq = act == MH_CENTRE || act == MH_BODY;
    dl->AddRectFilled(ImVec2(o.x - 7.5f, o.y - 7.5f), ImVec2(o.x + 7.5f, o.y + 7.5f), dark);
    dl->AddRectFilled(ImVec2(o.x - 6, o.y - 6), ImVec2(o.x + 6, o.y + 6), sq ? hotc : IM_COL32(240, 240, 240, 235));
}

}  // namespace dc
