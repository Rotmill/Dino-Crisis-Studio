// ui_lights.cpp - the room's light sources (09.11.2026, S32; the player: "the real light sources we put into the game - show them
// too, under a filter of their own; set their place, the whole transform, the type - with a clear centre, a soft ambient one with
// no point that lights all about the same, a directional one - the size of the source (a sphere, or stretched as a capsule) and
// the colour; by default as the mod has them now; shown as a bulb", then "the brightness too, and the range").
// The lamps are the room block's table (lights.h): each shows as a bulb in its colour (off - a hollow one), an ambient light with
// a halo, a directional one with rays and an arrow the way it shines; the picked one's range as a wire sphere and its source (a
// sphere, a capsule). A press on a bulb picks it and drags it (Shift: height); the picked one has the arrows, the ring (the turn
// of a directional light or a capsule), a dot on its range, a directional light's aim dot, a capsule's end dot. Delete, Ctrl+D,
// Esc, F; the right button - a point, an ambient or a directional light there. The panel: the list, Add, the picked one's type,
// on, place, colour, brightness, range, source, turn; More - the game's strength and where it goes in the table. Save writes
// lights.json (the build puts the table back into the room); the same as the game's - the file goes. Check: --lights-probe.
// 10.11.2026 (S36): a spot (lights.h) - its beam as lines out to its range (a cone, a rectangle's pyramid, from its face); the
// picked one's dots: where it shines, how wide its beam opens (a rectangle: its height too); the ring turns it. Lit: every lamp
// adds its light (as a bake), or as the PS1 lights Regina and the dinosaurs. 11.11.2026 (S37w, the player: the cones litter the
// picture): the beam only of the picked ones and the one under the mouse, the rest - a short arrow where it shines.
// 10.11.2026 (S36): Bake lights - the whole list as RoomBake\lights\STxxx.json (the game takes it when the mod has no lights.json
// of the room; the game's auto-types are there before); the page starts from it, Revert and Save count from it. The file is
// always the studio's (made_by), the disc's table too: the game's auto-types do not come back over it.
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>

#include "core.h"
#include "lights.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kAim = 1500;      // a directional light's arrow (mm)
constexpr int kNewUp = 2000;      // a new light: this high over the floor's point
constexpr int kIdRange = 1 << 20, kIdAim = kIdRange + 1, kIdEnd = kIdRange + 2;   // the picked one's dots (a bulb: its place in the list)
constexpr int kIdBeamA = kIdRange + 3, kIdBeamB = kIdRange + 4;                    // (S36) a spot's beam: its width, its height
constexpr float kBeamAt = 1000;   // a spot's beam dots: this deep along it (mm)

int lx_hov = -1;       // the bulb under the mouse on this page (the viewport's, last frame)
int lx_row_hov = -1;   // the panel's row under the mouse (last frame)
float lx_view[4] = {0, 0, 0, 0};   // (S37c) the view's top left and size on the screen (the probe's drag of a bulb)
float lx_rect[11][4] = {};   // (S37c) the group panel's On and Range, (S37e) its Size and the picked one's Size, (S37f) its Length
                             // and the picked one's Length, (S37i) the picked spot's number boxes of Rotate X, Y, Z, the picked
                             // one's Brightness box, the group's Rotate Y box - on the screen (the probe's clicks)
int lx_scroll_to = -1;       // (S37i) the probe: lx_rect's box to scroll the panel to (once)
float lk_rect[4][4] = {};    // (S38i) the room's look's number boxes: Shadows, Painted shading, Smooth edges, Reflected light - on
                             // the screen (the look probe's clicks)

int lx_full(const RoomLight& l) { return l.type == LT_AMBIENT ? 255 : 128; }

float lx_bright(const RoomLight& l) { return (float)std::max({l.col[0], l.col[1], l.col[2]}) / (float)lx_full(l); }

// the colour the view draws it in: the brightest channel full (black: white)
void lx_hue(const RoomLight& l, float c[3]) {
    const int m = std::max({l.col[0], l.col[1], l.col[2]});
    for (int k = 0; k < 3; k++) c[k] = m > 0 ? (float)l.col[k] / (float)m : 1.0f;
}

ImU32 lx_u32(const RoomLight& l, int alpha) {
    float c[3];
    lx_hue(l, c);
    return IM_COL32((int)(c[0] * 255.0f), (int)(c[1] * 255.0f), (int)(c[2] * 255.0f), alpha);
}

int lx_clamp(long v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : (int)v; }

std::string lx_str(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}

bool lx_read(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}

const char* lx_type_name(int t) {
    return t == LT_AMBIENT ? "ambient light" : t == LT_DIR ? "directional light" : t == LT_SPOT ? "spot light" : "point light";
}
const char* lx_type_short(int t) { return t == LT_AMBIENT ? "ambient" : t == LT_DIR ? "directional" : t == LT_SPOT ? "spot" : "point"; }

// its name: where it is from first (a lamp of the game keeps its number - the script's Light N - whatever its type now)
std::string lx_title(const std::vector<RoomLight>& v, int i) {
    if (i < 0 || i >= (int)v.size()) return std::string();
    const RoomLight& l = v[(size_t)i];
    if (l.game >= 0) return strfmt("Lamp %d", l.game);
    if (l.game == LG_AMBIENT) return "Ambient light";
    if (l.game == LG_DIR1) return "Directional 1";
    if (l.game == LG_DIR2) return "Directional 2";
    int k = 0;
    for (int j = 0; j <= i; j++)
        if (v[(size_t)j].game == LG_NEW && v[(size_t)j].type == l.type) k++;
    return strfmt(l.type == LT_AMBIENT ? "New ambient %d" : l.type == LT_DIR ? "New directional %d" : l.type == LT_SPOT ? "New spot %d" : "New lamp %d", k);
}

// a directional light: the way it shines (unit, game axes, Y down; the table holds the vector to the light)
bool lx_shine(const RoomLight& l, float s[3]) {
    const float x = -(float)l.dir[0], y = -(float)l.dir[1], z = -(float)l.dir[2];
    const float n = std::sqrt(x * x + y * y + z * z);
    if (n < 1.0f) {
        s[0] = 0;
        s[1] = 1;
        s[2] = 0;
        return false;
    }
    s[0] = x / n;
    s[1] = y / n;
    s[2] = z / n;
    return true;
}

float lx_len(const RoomLight& l) {
    const float x = (float)l.dir[0], y = (float)l.dir[1], z = (float)l.dir[2];
    return std::sqrt(x * x + y * y + z * z);
}

// its turn (degrees, the ring's way: 0 along +Z, 90 along +X) and how far down it shines (degrees; S37i: its own, past 90 too)
void lx_aim_deg(const RoomLight& l, float& yaw, float& down) {
    float a[2];
    light_dir_aim(l, a);
    yaw = a[0];
    down = a[1];
}

void lx_set_aim(RoomLight& l, float yaw, float down) { light_set_dir_aim(l, yaw, down); }

// (S37i) an angle all the way round: -180..180
float lx_wrap(float a) { return (float)std::remainder((double)a, 360.0); }

// (S37i) a spot's rotation and one of its three set (the turn the game reads with it)
void lx_rot(const RoomLight& l, float r[3]) { light_spot_rot(l, r); }
void lx_set_rot_k(RoomLight& l, int k, float v) {
    float r[3];
    light_spot_rot(l, r);
    r[k] = v;
    light_set_rot(l, r);
}
const char* const kLxRotLabel[3] = {"Rotate X (°)", "Rotate Y (°)", "Rotate Z (°)"};
const char* const kLxRotTip[3] = {"About X (red): 90 - straight down, 0 - along Z, -90 - straight up\nTurned first about X, then Z, then Y "
                                  "(as Maya's rotate order xzy)",
                                  "About the vertical Y (green): which way it faces", "About Z (blue): it leans to a side"};
const ImU32 kLxRotCol[3] = {IM_COL32(235, 70, 70, 255), IM_COL32(95, 215, 95, 255), IM_COL32(80, 140, 255, 255)};

// (S37i, the player: "let me type the number by hand, besides the slider") a slider, a box after it to type the number in (a
// click: all of it picked - type over it; Enter or a click away: done) and the label. The slider's drag goes by whole steps; a
// typed number is kept as typed: an angle all the way round (wrap: 270 is -90), else to lo..hi. mixed: the box says so (the
// picked differ), the slider stands at the value given. col: an axis's colour on the slider; rect: where the box is on the screen
bool lx_num(const char* label, float* v, float lo, float hi, float step, bool wrap, const char* fmt, const std::string& tip, ImU32 col = 0,
            float* rect = nullptr, bool mixed = false) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float sp = st.ItemInnerSpacing.x;
    const float bw = ImGui::CalcTextSize("-000.00").x + st.FramePadding.x * 2.0f;
    const float w = ImGui::CalcItemWidth();
    bool ch = false;
    ImGui::PushID(label);
    ImGui::BeginGroup();
    if (col) ImGui::SetNextItemColorMarker(col);
    ImGui::SetNextItemWidth(std::max(30.0f, w - bw - sp));
    float s = std::clamp(*v, lo, hi);
    if (ImGui::SliderFloat("##s", &s, lo, hi, "", ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_NoInput)) {   // typed: the box
        s = std::clamp(step > 0 ? std::round(s / step) * step : s, lo, hi);
        if (s != *v) {
            *v = s;
            ch = true;
        }
    }
    if (!tip.empty() && ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip.c_str());
    ImGui::SameLine(0, sp);
    ImGui::SetNextItemWidth(bw);
    const bool typing = ImGui::GetActiveID() == ImGui::GetID("##t");
    const bool dim = mixed && !typing;
    if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    float t = *v;
    if (ImGui::InputFloat("##t", &t, 0.0f, 0.0f, dim ? "mixed" : fmt)) {
        t = wrap ? lx_wrap(t) : std::clamp(t, lo, hi);
        if (t != *v) {
            *v = t;
            ch = true;
        }
    }
    if (dim) ImGui::PopStyleColor();
    if (rect) {   // where the box is (none while the panel's scroll hides it)
        if (lx_scroll_to >= 0 && rect == lx_rect[lx_scroll_to]) {
            ImGui::SetScrollHereY(0.5f);
            lx_scroll_to = -1;
        }
        const bool seen = ImGui::IsItemVisible();
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        rect[0] = seen ? r0.x : 0.0f;
        rect[1] = seen ? r0.y : 0.0f;
        rect[2] = seen ? r1.x : 0.0f;
        rect[3] = seen ? r1.y : 0.0f;
    }
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
        ImGui::SetTooltip("%s", ((tip.empty() ? std::string() : tip + "\n") + "Click: type the number (Enter: done)").c_str());
    ImGui::SameLine(0, sp);
    ImGui::TextUnformatted(label, ImGui::FindRenderedTextEnd(label));
    ImGui::EndGroup();
    ImGui::PopID();
    return ch;
}

// a capsule's axis (unit): turned by yaw (the ring's way), its far end up by pitch
void lx_axis(const RoomLight& l, float a[3]) {
    const float y = l.yaw * kPi / 180.0f, p = l.pitch * kPi / 180.0f;
    a[0] = std::cos(p) * std::sin(y);
    a[1] = -std::sin(p);
    a[2] = std::cos(p) * std::cos(y);
}

bool lx_turns(const RoomLight& l) { return l.type == LT_DIR || l.type == LT_SPOT || (l.type == LT_POINT && l.shape == 1); }

// the ring's turn (0..4095) of what it turns
int lx_turn(const RoomLight& l) {
    float yaw = l.yaw, down = 0;
    if (l.type == LT_DIR) lx_aim_deg(l, yaw, down);
    else if (l.type == LT_SPOT) {   // (S37i) a spot: its rotation's Y - the last of the three, about the vertical
        float r[3];
        lx_rot(l, r);
        yaw = r[1];
    }
    return (int)std::lround(yaw * 4096.0f / 360.0f) & 4095;
}

void lx_set_turn(RoomLight& l, int t) {
    float yaw = (float)(t & 4095) * 360.0f / 4096.0f;
    if (yaw > 180.0f) yaw -= 360.0f;
    if (l.type == LT_DIR) {
        float y0, down;
        lx_aim_deg(l, y0, down);
        lx_set_aim(l, yaw, down);
    } else if (l.type == LT_SPOT) lx_set_rot_k(l, 1, std::round(yaw * 10.0f) / 10.0f);
    else l.yaw = std::round(yaw * 10.0f) / 10.0f;
}

void lx_set_type(RoomLight& l, int t) {
    if (t == l.type) return;
    const int was = l.type;
    l.type = t;   // the colour's bytes stay (an ambient's full is 255: a lamp made ambient is half as strong as its full)
    if (t == LT_DIR && !l.dir[0] && !l.dir[1] && !l.dir[2]) lx_set_aim(l, 45, 50);
    if (light_is_lamp(t) && l.radius <= 0) l.radius = 4000;
    // (S36) a spot shines down from where it is and has no capsule (its face is its own); made another type, its beam goes
    const RoomLight fresh;
    if (t == LT_SPOT) {
        l.shape = l.size = l.length = 0;
        light_set_rot(l, fresh.rot);   // (S37i) X 90: straight down
    } else if (was == LT_SPOT) {
        l.yaw = l.pitch = l.roll = 0;
        memcpy(l.rot, fresh.rot, sizeof l.rot);
        l.beam = fresh.beam;
        l.soft = fresh.soft;
        for (int k = 0; k < 2; k++) {
            l.angle[k] = fresh.angle[k];
            l.area[k] = fresh.area[k];
        }
    }
}

// the brightness b (1 - the game's full) from the colour it had (base): the same hue
void lx_set_bright(RoomLight& l, const int base[3], float b) {
    const int want = lx_clamp(std::lround(b * (float)lx_full(l)), 0, 255);
    const int m = std::max({base[0], base[1], base[2]});
    for (int k = 0; k < 3; k++) l.col[k] = m > 0 ? lx_clamp(std::lround((float)base[k] * (float)want / (float)m), 0, 255) : want;
}

// the room's middle a little over its floor (where the game's ambient and directional lights show)
void lx_centre(const RoomInfo& r, int c[3]) {
    float mn[2] = {1e9f, 1e9f}, mx[2] = {-1e9f, -1e9f};
    for (const auto& row : r.coll.floors)
        for (const FloorRec& f : row) {
            mn[0] = std::min(mn[0], (float)f.x);
            mn[1] = std::min(mn[1], (float)f.z);
            mx[0] = std::max(mx[0], (float)f.x + f.sx);
            mx[1] = std::max(mx[1], (float)f.z + f.sz);
        }
    if (mn[0] > mx[0]) {
        c[0] = c[2] = 0;
        c[1] = -2200;
        return;
    }
    c[0] = (int)std::lround((mn[0] + mx[0]) * 0.5f);
    c[2] = (int)std::lround((mn[1] + mx[1]) * 0.5f);
    float o[3] = {(float)c[0], -30000.0f, (float)c[2]}, d[3] = {0, 1, 0}, p[3];
    c[1] = (floor_hit(r, o, d, p) ? (int)std::lround(p[1]) : 0) - 2200;
}

float lx_floor_below(const RoomInfo& r, const int p[3]) {
    float o[3] = {(float)p[0], (float)p[1], (float)p[2]}, d[3] = {0, 1, 0}, q[3];
    if (floor_hit(r, o, d, q) && q[1] > o[1]) return q[1];
    return o[1] + 2000.0f;
}

// ---------------------------------------------------------------- the view's lines (pairs of points: x, y, z, r, g, b)
void lx_seg(std::vector<float>& out, const float a[3], const float b[3], const float c[3]) {
    out.insert(out.end(), {a[0], a[1], a[2], c[0], c[1], c[2], b[0], b[1], b[2], c[0], c[1], c[2]});
}

// a circle about o in the plane of the unit vectors u, v (from angle a0 to a1)
void lx_arc(std::vector<float>& out, const float o[3], const float u[3], const float v[3], float r, const float c[3], float a0 = 0,
            float a1 = 2 * kPi, int n = 48) {
    float prev[3] = {0, 0, 0};
    for (int k = 0; k <= n; k++) {
        const float a = a0 + (a1 - a0) * (float)k / (float)n, ca = std::cos(a), sa = std::sin(a);
        float p[3];
        for (int j = 0; j < 3; j++) p[j] = o[j] + r * (ca * u[j] + sa * v[j]);
        if (k) lx_seg(out, prev, p, c);
        for (int j = 0; j < 3; j++) prev[j] = p[j];
    }
}

void lx_sphere(std::vector<float>& out, const float o[3], float r, const float c[3], bool all) {
    static const float X[3] = {1, 0, 0}, Y[3] = {0, 1, 0}, Z[3] = {0, 0, 1};
    lx_arc(out, o, X, Z, r, c);
    if (!all) return;
    lx_arc(out, o, X, Y, r, c);
    lx_arc(out, o, Z, Y, r, c);
}

// two unit vectors across a (and across each other)
void lx_across(const float a[3], float u[3], float v[3]) {
    const float h[3] = {std::fabs(a[1]) < 0.9f ? 0.0f : 1.0f, std::fabs(a[1]) < 0.9f ? 1.0f : 0.0f, 0.0f};
    u[0] = a[1] * h[2] - a[2] * h[1];
    u[1] = a[2] * h[0] - a[0] * h[2];
    u[2] = a[0] * h[1] - a[1] * h[0];
    const float n = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int k = 0; k < 3; k++) u[k] /= n > 0 ? n : 1.0f;
    v[0] = a[1] * u[2] - a[2] * u[1];
    v[1] = a[2] * u[0] - a[0] * u[2];
    v[2] = a[0] * u[1] - a[1] * u[0];
}

// a point light's source: a sphere of its size, or a capsule along its axis
void lx_source(std::vector<float>& out, const RoomLight& l, const float c[3]) {
    const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    const float r = (float)std::max(0, l.size);
    if (l.shape != 1) {
        if (r >= 1.0f) lx_sphere(out, o, r, c, true);
        return;
    }
    float a[3], u[3], v[3];
    lx_axis(l, a);
    lx_across(a, u, v);
    const float h = (float)std::max(0, l.length) * 0.5f;
    float e0[3], e1[3];
    for (int k = 0; k < 3; k++) {
        e0[k] = o[k] - a[k] * h;
        e1[k] = o[k] + a[k] * h;
    }
    if (r < 1.0f) {
        lx_seg(out, e0, e1, c);
        return;
    }
    lx_arc(out, e0, u, v, r, c, 0, 2 * kPi, 32);
    lx_arc(out, e1, u, v, r, c, 0, 2 * kPi, 32);
    const float* side[2] = {u, v};
    for (const float* s : side)
        for (float sg : {-1.0f, 1.0f}) {
            float p[3], q[3];
            for (int k = 0; k < 3; k++) {
                p[k] = e0[k] + sg * r * s[k];
                q[k] = e1[k] + sg * r * s[k];
            }
            lx_seg(out, p, q, c);
        }
    // the round ends
    float na[3] = {-a[0], -a[1], -a[2]};
    lx_arc(out, e1, u, a, r, c, 0, kPi, 16);
    lx_arc(out, e1, v, a, r, c, 0, kPi, 16);
    lx_arc(out, e0, u, na, r, c, 0, kPi, 16);
    lx_arc(out, e0, v, na, r, c, 0, kPi, 16);
}

// an arrow from o the way s (unit) for len mm
void lx_arrow_to(std::vector<float>& out, const float o[3], const float s[3], float len, const float c[3]) {
    float u[3], v[3];
    lx_across(s, u, v);
    float t[3];
    for (int k = 0; k < 3; k++) t[k] = o[k] + s[k] * len;
    lx_seg(out, o, t, c);
    for (const float* w : {u, v})
        for (float sg : {-1.0f, 1.0f}) {
            float p[3];
            for (int k = 0; k < 3; k++) p[k] = t[k] - s[k] * 260.0f + sg * w[k] * 120.0f;
            lx_seg(out, t, p, c);
        }
}

// a directional light's arrow: from its place the way it shines
void lx_arrow(std::vector<float>& out, const RoomLight& l, const float c[3]) {
    float s[3];
    lx_shine(l, s);
    const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    lx_arrow_to(out, o, s, kAim, c);
}

float lx_tan(float deg) { return std::tan(std::clamp(deg, 0.0f, 89.0f) * kPi / 180.0f); }

// (S36) a spot's half-angle across its width (0) or height (1), its soft edge's start, half its face (mm)
float lx_half_angle(const RoomLight& l, int i) { return std::clamp(l.angle[l.beam ? i : 0], 1.0f, 89.0f); }
float lx_half_face(const RoomLight& l, int i) { return (float)std::max(0, l.area[l.beam ? i : 0]) * 0.5f; }

// (S36) a spot's beam: its face, its edges out to where they meet its range, the far ring (a rectangle); its axis dimmer; inner -
// where its soft edge starts (the picked one)
void lx_beam(std::vector<float>& out, const RoomLight& l, const float c[3], bool inner) {
    float d[3], u[3], v[3];
    light_spot_axes(l, d, u, v);
    const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    const float R = (float)std::max(1, l.radius);
    const float a = lx_half_angle(l, 0), b = lx_half_angle(l, 1), ta = lx_tan(a), tb = lx_tan(b);
    const float hw = lx_half_face(l, 0), hh = lx_half_face(l, 1);
    auto deep = [&](float h, float t) {   // the depth where an edge (h + z t across) meets the range
        const float A = 1.0f + t * t, B = 2.0f * h * t, C = h * h - R * R, D = std::max(0.0f, B * B - 4.0f * A * C);
        return std::max(0.0f, (-B + std::sqrt(D)) / (2.0f * A));
    };
    const float z = std::min(deep(hw, ta), deep(hh, tb));
    auto at = [&](float zz, float x, float y, float p[3]) {
        for (int k = 0; k < 3; k++) p[k] = o[k] + d[k] * zz + u[k] * x + v[k] * y;
    };
    const float dimc[3] = {c[0] * 0.55f, c[1] * 0.55f, c[2] * 0.55f};
    float e[3];
    at(z, 0, 0, e);
    lx_seg(out, o, e, dimc);
    const float sa = std::clamp(l.soft, 0.0f, a), sb = std::clamp(l.soft, 0.0f, b);
    if (!l.beam) {
        lx_arc(out, e, u, v, hw + z * ta, c);
        if (hw >= 1.0f) lx_arc(out, o, u, v, hw, c, 0, 2 * kPi, 32);
        static const float sx[4] = {1, -1, 0, 0}, sy[4] = {0, 0, 1, -1};
        for (int s = 0; s < 4; s++) {
            float p[3], q[3];
            at(0, sx[s] * hw, sy[s] * hw, p);
            at(z, sx[s] * (hw + z * ta), sy[s] * (hw + z * ta), q);
            lx_seg(out, p, q, c);
        }
        if (inner && sa >= 0.5f) lx_arc(out, e, u, v, hw + z * lx_tan(a - sa), dimc);
        return;
    }
    static const float sx[4] = {1, -1, -1, 1}, sy[4] = {1, 1, -1, -1};
    float n0[4][3], n1[4][3], m[4][3];
    for (int s = 0; s < 4; s++) {
        at(0, sx[s] * hw, sy[s] * hh, n0[s]);
        at(z, sx[s] * (hw + z * ta), sy[s] * (hh + z * tb), n1[s]);
        at(z, sx[s] * (hw + z * lx_tan(a - sa)), sy[s] * (hh + z * lx_tan(b - sb)), m[s]);
    }
    for (int s = 0; s < 4; s++) {
        lx_seg(out, n1[s], n1[(s + 1) & 3], c);
        lx_seg(out, n0[s], n1[s], c);
        if (hw >= 1.0f || hh >= 1.0f) lx_seg(out, n0[s], n0[(s + 1) & 3], c);
        if (inner && (sa >= 0.5f || sb >= 0.5f)) lx_seg(out, m[s], m[(s + 1) & 3], dimc);
    }
}

// (S36) a spot's beam into the view's lit table (the record i)
void lx_spot_lit(const RoomLight& l, View3D::LitTable& t, int i) {
    float d[3], u[3], v[3];
    light_spot_axes(l, d, u, v);
    for (int k = 0; k < 3; k++) {
        t.spot[i][k] = d[k];
        t.span[i][k] = u[k];
    }
    t.spot[i][3] = l.beam ? 2.0f : 1.0f;
    for (int k = 0; k < 2; k++) {
        const float a = lx_half_angle(l, k);
        t.tans[i][k] = lx_tan(a);
        t.tans[i][2 + k] = lx_tan(a - std::clamp(l.soft, 0.0f, a));
        t.half[i][k] = lx_half_face(l, k);
    }
}

void lx_light_lines(const RoomInfo& room, const RoomLight& l, bool picked, bool hot, std::vector<float>& out) {
    float c[3];
    lx_hue(l, c);
    if (!l.on)
        for (float& x : c) x = 0.5f;
    const float dim[3] = {c[0] * 0.55f, c[1] * 0.55f, c[2] * 0.55f};
    static const float yellow[3] = {1.0f, 0.86f, 0.27f};
    const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    // a post down to the floor under it, a small cross there
    const float fy = lx_floor_below(room, l.pos);
    const float f[3] = {o[0], fy, o[2]};
    if (fy > o[1] + 50.0f) lx_seg(out, o, f, picked ? c : dim);
    const float a0[3] = {f[0] - 150, fy, f[2]}, a1[3] = {f[0] + 150, fy, f[2]}, b0[3] = {f[0], fy, f[2] - 150}, b1[3] = {f[0], fy, f[2] + 150};
    lx_seg(out, a0, a1, picked ? c : dim);
    lx_seg(out, b0, b1, picked ? c : dim);
    if (l.type == LT_DIR) lx_arrow(out, l, hot ? yellow : picked ? c : dim);
    if (l.type == LT_SPOT) {   // (S36) its beam; the picked one's range - the circle its dot is on
        // 11.11.2026 (S37w, the player: "this showing of its cone - only when that very light is picked; not picked - do not mark
        // it so, it litters the picture"): the beam of the picked and of the one under the mouse; the rest - a short arrow where
        // it shines, as on the other pages
        if (picked || hot) lx_beam(out, l, hot ? yellow : picked ? c : dim, picked);
        else {
            float d[3], u[3], v[3];
            light_spot_axes(l, d, u, v);
            lx_arrow_to(out, o, d, 800.0f, dim);
        }
        if (picked) {
            const float rc[3] = {c[0] * 0.5f, c[1] * 0.5f, c[2] * 0.5f};
            lx_sphere(out, o, (float)std::max(1, l.radius), rc, false);
        }
        return;
    }
    if (l.type != LT_POINT) return;
    lx_source(out, l, picked ? c : dim);
    if (picked) {
        const float rc[3] = {c[0] * 0.8f, c[1] * 0.8f, c[2] * 0.8f};
        lx_sphere(out, o, (float)std::max(1, l.radius), rc, true);
    } else if (hot)
        lx_sphere(out, o, (float)std::max(1, l.radius), yellow, false);
}

std::string lx_key(const std::vector<RoomLight>& v, int sel, const std::vector<int>& grp, int hov, const DiscFile* f) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](int x) {
        h ^= (uint32_t)x;
        h *= 1099511628211ull;
    };
    for (int i : grp) mix(i);   // (S37c) the picked
    mix(-7);
    for (const RoomLight& l : v) {
        const int a[23] = {l.type, l.on ? 1 : 0, l.pos[0], l.pos[1], l.pos[2], l.col[0], l.col[1], l.col[2], l.radius, l.dir[0], l.dir[1],
                           l.dir[2], (int)(l.yaw * 100), (int)(l.pitch * 100), l.shape * 100000 + l.size, l.length, (int)(l.roll * 100),
                           l.beam, (int)(l.angle[0] * 100), (int)(l.angle[1] * 100), (int)(l.soft * 100), l.area[0], l.area[1]};
        for (int x : a) mix(x);
    }
    return strfmt("%p %d %d %d %016llx", (const void*)f, (int)v.size(), sel, hov, (unsigned long long)h);
}

// ---------------------------------------------------------------- a bulb (2D, over the view)
void lx_bulb(ImDrawList* dl, ImVec2 c, const RoomLight& l, bool own, bool picked, bool hot) {
    const float r = own ? 7.5f : 6.0f;
    const int a = own ? 255 : 205;
    const ImU32 dark = IM_COL32(10, 11, 14, own ? 235 : 180);
    const ImU32 glass = l.on ? lx_u32(l, a) : IM_COL32(64, 66, 72, a);
    const ImU32 rim = hot ? IM_COL32(255, 220, 60, 255) : picked ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 25, 29, a);
    const float rw = hot || picked ? 2.5f : 1.5f;
    if (l.type == LT_AMBIENT) {   // a soft halo: it lights all about the same
        dl->AddCircleFilled(c, r * 2.3f, (glass & 0x00FFFFFF) | ((ImU32)(l.on ? 0x34 : 0x18) << 24), 32);
        dl->AddCircle(c, r * 2.3f, (glass & 0x00FFFFFF) | ((ImU32)(l.on ? 0x90 : 0x50) << 24), 32, 1.0f);
    }
    if (l.type == LT_SPOT) {   // (S36) a beam out of it
        const ImVec2 p0(c.x, c.y), p1(c.x - r * 1.5f, c.y + r * 2.7f), p2(c.x + r * 1.5f, c.y + r * 2.7f);
        dl->AddTriangleFilled(p0, p1, p2, (glass & 0x00FFFFFF) | ((ImU32)(l.on ? 0x50 : 0x22) << 24));
        dl->AddTriangle(p0, p1, p2, (glass & 0x00FFFFFF) | ((ImU32)(l.on ? 0xB0 : 0x60) << 24), 1.2f);
    }
    if (l.type == LT_DIR)   // rays: a sun
        for (int k = 0; k < 8; k++) {
            const float an = (float)k * kPi / 4.0f, ca = std::cos(an), sa = std::sin(an);
            const ImVec2 p(c.x + ca * r * 1.45f, c.y + sa * r * 1.45f), q(c.x + ca * r * 2.15f, c.y + sa * r * 2.15f);
            dl->AddLine(p, q, dark, 3.5f);
            dl->AddLine(p, q, glass, 1.6f);
        }
    // the base: a grey cap under the glass
    const ImVec2 b0(c.x - r * 0.5f, c.y + r * 0.72f), b1(c.x + r * 0.5f, c.y + r * 1.5f);
    dl->AddRectFilled(ImVec2(b0.x - 1, b0.y - 1), ImVec2(b1.x + 1, b1.y + 1), dark, 1.5f);
    dl->AddRectFilled(b0, b1, IM_COL32(150, 153, 160, a), 1.0f);
    dl->AddLine(ImVec2(b0.x, (b0.y + b1.y) * 0.5f), ImVec2(b1.x, (b0.y + b1.y) * 0.5f), dark, 1.0f);
    // the glass: a disc, a capsule's a pill
    if (l.type == LT_POINT && l.shape == 1) {
        const ImVec2 p0(c.x - r * 1.45f, c.y - r), p1(c.x + r * 1.45f, c.y + r);
        dl->AddRectFilled(ImVec2(p0.x - 1.5f, p0.y - 1.5f), ImVec2(p1.x + 1.5f, p1.y + 1.5f), dark, r + 1.5f);
        if (l.on) dl->AddRectFilled(p0, p1, glass, r);
        dl->AddRect(p0, p1, l.on ? rim : IM_COL32(170, 172, 178, a), r, 0, l.on ? rw : 2.0f);
        if ((hot || picked) && !l.on) dl->AddRect(ImVec2(p0.x - 2, p0.y - 2), ImVec2(p1.x + 2, p1.y + 2), rim, r + 2, 0, 2.0f);
    } else {
        dl->AddCircleFilled(c, r + 1.5f, dark, 24);
        if (l.on) dl->AddCircleFilled(c, r, glass, 24);
        dl->AddCircle(c, r, l.on ? rim : IM_COL32(170, 172, 178, a), 24, l.on ? rw : 2.0f);
        if ((hot || picked) && !l.on) dl->AddCircle(c, r + 2.5f, rim, 24, 2.0f);
    }
    if (l.on) dl->AddCircleFilled(ImVec2(c.x - r * 0.35f, c.y - r * 0.35f), r * 0.26f, IM_COL32(255, 255, 255, 150), 12);
}

}  // namespace

// ---------------------------------------------------------------- the history's names (ui_names.h)
std::string lights_change_name(const std::vector<RoomLight>& a, const std::vector<RoomLight>& b) {
    if (a.size() != b.size()) {
        const bool add = b.size() > a.size();
        const std::vector<RoomLight>& big = add ? b : a;
        const std::vector<RoomLight>& small = add ? a : b;
        size_t i = 0;
        while (i < small.size() && small[i] == big[i]) i++;
        if (i >= big.size()) return std::string();
        if (add) return std::string("Add ") + lx_type_name(big[i].type);
        return "Delete " + lx_title(big, (int)i);
    }
    int at = -1, n = 0;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i] != b[i]) {
            if (at < 0) at = (int)i;
            n++;
        }
    if (at < 0) return std::string();
    if (n > 1) return "Change light sources";
    const RoomLight& x = a[(size_t)at];
    const RoomLight& y = b[(size_t)at];
    const std::string t = lx_title(b, at);
    if (x.type != y.type) return strfmt("Make %s %s", t.c_str(), lx_type_short(y.type));
    if (x.on != y.on) return (y.on ? "Switch on " : "Switch off ") + t;
    if (memcmp(x.pos, y.pos, sizeof x.pos)) return "Move " + t;
    if (memcmp(x.col, y.col, sizeof x.col)) {
        float p[3], q[3];
        lx_hue(x, p);
        lx_hue(y, q);
        bool hue = true;
        for (int k = 0; k < 3; k++) hue = hue && std::fabs(p[k] - q[k]) < 0.02f;
        return (hue ? "Brightness of " : "Color of ") + t;
    }
    if (x.radius != y.radius) return "Range of " + t;
    if (memcmp(x.dir, y.dir, sizeof x.dir)) {
        float p[3], q[3];
        lx_shine(x, p);
        lx_shine(y, q);
        return (p[0] * q[0] + p[1] * q[1] + p[2] * q[2] > 0.99999f ? "Strength of " : "Turn ") + t;
    }
    if (x.yaw != y.yaw || x.pitch != y.pitch || x.roll != y.roll || memcmp(x.rot, y.rot, sizeof x.rot) || memcmp(x.aim, y.aim, sizeof x.aim))
        return "Turn " + t;   // (S37i: a rotation or an aim of the same way too)
    if (x.beam != y.beam || x.angle[0] != y.angle[0] || x.angle[1] != y.angle[1] || x.soft != y.soft || x.area[0] != y.area[0] ||
        x.area[1] != y.area[1])
        return "Beam of " + t;
    if (x.shape != y.shape || x.size != y.size || x.length != y.length) return "Source of " + t;
    if (x.strength != y.strength) return "Strength of " + t;
    return "Change " + t;
}

// ---------------------------------------------------------------- load, save
void App::lights_load(Loaded& L) {
    RoomEdit& E = L.ed;
    E.lights.clear();
    E.lights_orig.clear();
    E.lights_disc.clear();
    E.look = E.look_orig = RoomLook();   // 12.11.2026 (S38h): the room's look
    if (!L.c.is_room || !L.c.file) return;
    int c[3];
    lx_centre(L.c.room, c);
    RoomLights g;
    if (lights_parse(L.c.room.lights, g, c)) E.lights_disc = g.list;
    E.lights_orig = E.lights_disc;
    json j;
    std::vector<RoomLight> v;
    std::string err;
    const fs::path bf = lights_bake_file(L);   // (S36) the bake: what the game takes with no lights.json of the mod
    if (!bf.empty() && lx_read(bf, j)) {
        if (lights_from_json(j, v, err)) {
            E.lights_orig = v;
            E.look_orig = look_from_json(j);   // (S38h)
        } else E.msg = bake_where(bf) + ": " + err;   // (S116) RoomBake's (a check's own)
    }
    E.lights = E.lights_orig;
    E.look = E.look_orig;
    if (!lx_read(room_mods_dir(*L.c.file) / "lights.json", j)) return;
    v.clear();
    err.clear();
    if (lights_from_json(j, v, err)) {
        E.lights = v;
        E.look = look_from_json(j);   // (S38h) none in the mod's file: the game's bake takes none
    } else E.msg = "lights.json: " + err;
}

// ---------------------------------------------------------------- the bake (S36)
// 09.12.2026 (S116): his studio - RoomBake\lights\STxxx.json (the mod's own data), read and written by Bake lights (out).
// 10.12.2026 (S118): a public one bakes no lights (out: none) - its lamps under the mod's lights.json are the disc's (a check with a
// RoomBake of its own: that RoomBake's, only read)
fs::path App::lights_bake_file(Loaded& L, bool out) {
    if (!L.c.is_room || !L.c.file || L.ed.lights_disc.empty()) return fs::path();
    const std::string st = room_st(L.c.file->stem);
    return out ? room_bake_out(st, "lights") : room_bake_in(st, "lights");
}

void App::lights_bake_read(Loaded& L) {
    const fs::path f = lights_bake_file(L);
    std::error_code ec;
    const bool have = !f.empty() && fs::is_regular_file(f, ec);
    const fs::file_time_type t = have ? fs::last_write_time(f, ec) : fs::file_time_type{};
    if (path_u8(f) == lb_file_ && have == lb_have_ && t == lb_t_) return;
    lb_file_ = path_u8(f);
    lb_have_ = have;
    lb_t_ = t;
    lb_ok_ = lb_auto_ = false;
    lb_err_.clear();
    lb_list_.clear();
    lb_look_ = RoomLook();   // (S38h)
    lb_made_.clear();
    if (!have) return;
    json j;
    if (!lx_read(f, j)) lb_err_ = "not readable";
    else if (lights_from_json(j, lb_list_, lb_err_)) {
        lb_ok_ = true;
        lb_look_ = look_from_json(j);   // (S38h)
        lb_made_ = lx_str(j, "made_by");
        lb_auto_ = lb_made_ == "DinoCrisisME auto-types";
    }
}

std::string App::lights_bake_state(Loaded& L) {
    lights_bake_read(L);
    if (!lb_have_) return "Not baked";
    if (!lb_ok_) return "Baked, not taken";
    const bool same = L.ed.lights == lb_list_ && L.ed.look == lb_look_;   // (S38h) the room's look too
    if (lb_auto_) return same ? "Auto-types" : "Auto-types, changed since";
    return same ? "Baked" : "Baked, changed since";
}

void App::lights_bake_press(Loaded& L) {
    RoomEdit& E = L.ed;
    const fs::path f = lights_bake_file(L, true);   // (S116) RoomBake\lights; (S118) a public studio - none
    if (f.empty()) return;
    const std::string where = bake_where(f);
    // (10.11.2026) always a file of the studio's own, the disc's table too: the game makes its auto-types again only where a room
    // has no file or one of theirs, so a file of ours keeps the player's lights (and the shadows from the lamps) for good
    json b = lights_json(L.c.file->stem, E.lights);
    look_to_json(b, E.look);   // 12.11.2026 (S38h): the room's look
    b["made_by"] = "DinoCrisisME Studio";
    b["made"] = now_stamp();
    std::string err;
    std::error_code ec;
    fs::create_directories(f.parent_path(), ec);
    if (!bake_write(f, b, err)) E.msg = "Not baked: " + err;
    else {
        E.lights_orig = E.lights;
        E.look_orig = E.look;   // (S38h)
        E.msg = strfmt("Baked: %d light%s%s into %s", (int)E.lights.size(), E.lights.size() == 1 ? "" : "s",
                       E.lights == E.lights_disc ? " as on the disc" : "", where.c_str());
    }
    lb_file_.clear();   // read again
    yours_dirty_ = true;   // (S37c) the room's mark "lights" at once
}

void App::lights_bake_row(Loaded& L) {
    RoomEdit& E = L.ed;
    const std::string st = L.c.file ? room_st(L.c.file->stem) : std::string();
    if (E.lights_disc.empty() || st.empty()) return;
    // 10.12.2026 (S118, the main session: "rooms\STxxx\lights.json the game reads as the mod's light already"): a public studio
    // bakes no lights - its lamps are the package's lights.json of the room (Save), every lamp of it, over the game's
    if (bakes_in_mod()) {
        ImGui::TextDisabled("%s", "Save - your mod's lights.json of the room (every lamp of it, over the game's).");
        game_reads_line(1);
        return;
    }
    const fs::path out = lights_bake_file(L, true);   // 09.12.2026 (S116): RoomBake\lights
    const std::string where = bake_where(out);
    const std::string state = lights_bake_state(L);
    const bool none = out.empty();   // no RoomBake folder
    const bool disc = E.lights == E.lights_disc && E.look.is_default();   // (S38h) the room's look too
    const bool can = lb_have_ ? state != "Baked" : !disc;
    ImGui::BeginDisabled(job_ != nullptr || !can);
    const bool go = ImGui::Button("Bake lights###lxbake");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (!can && lb_have_) ImGui::SetTooltip("Baked: %s has these lights", bake_where(u8path(lb_file_)).c_str());
        else if (!can) ImGui::SetTooltip("As on the disc: nothing to bake");
        else ImGui::SetTooltip("All these lights into %s, as yours:\nthe game takes them when the mod has no lights.json of the room", where.c_str());
    }
    if (go && !none) lights_bake_press(L);
    ImGui::SameLine();
    const ImVec4 good(0.45f, 0.85f, 0.45f, 1), warn(1.0f, 0.75f, 0.3f, 1), blue(0.55f, 0.75f, 1.0f, 1);
    if (!lb_have_) ImGui::TextDisabled("%s", none ? "No RoomBake folder" : "Not baked");
    else if (!lb_ok_) {
        ImGui::TextColored(warn, "Baked, not taken");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lb_err_.c_str());
    } else if (lb_auto_) {
        ImGui::TextColored(blue, "%s", state.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The game's own guess of the lamps' shapes: in a room with glowing fixtures its shadows stay from them.\n"
                              "Bake lights makes these lights yours: the shadows then come from the lamps");
    } else ImGui::TextColored(state == "Baked" ? good : warn, "%s", state.c_str());
    // 15.11.2026 (S65, the audit's A4): the two ways out of this page in one short line - what goes where (the button's
    // tooltip says the rest: the game takes the baked ones when no mod has the room's lights)
    ImGui::TextDisabled("%s", "Save - your mod. Bake lights - the game's default.");
    game_reads_line(1);   // 15.11.2026 (S67, the audit's B10): and does the game read them (its RoomBake, its new light)
}

bool App::lights_save(Loaded& L, const fs::path& dir) {
    RoomEdit& E = L.ed;
    std::error_code ec;
    if (E.lights == E.lights_orig && E.look == E.look_orig) {   // as in the game: the file leaves mods
        fs::remove(dir / "lights.json", ec);
        return true;
    }
    json j = lights_json(L.c.file->stem, E.lights);
    look_to_json(j, E.look);   // 12.11.2026 (S38h): the room's look
    return write_text(dir / "lights.json", j.dump(1));
}

// ---------------------------------------------------------------- what the view shows
void App::lights_lines(Loaded& L, std::vector<float>& lines) {
    lines.clear();
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    const bool own = lights_room_f_ == L.c.file;
    const int sel = own ? lights_sel_ : -1;
    const std::vector<int> grp = own ? lights_grp_ : std::vector<int>();
    const int hov = lx_hov >= 0 ? lx_hov : room_list_k_ == 11 ? room_list_i_ : lx_row_hov;
    for (int i = 0; i < (int)V.size(); i++) lx_light_lines(L.c.room, V[(size_t)i], own && lights_is_picked(i), i == hov, lines);
    lights_lines_key_ = lx_key(V, sel, grp, hov, L.c.file);
}

// ---------------------------------------------------------------- several picked (10.11.2026, S37c)
std::vector<int> App::lights_picked(int n) const {
    std::vector<int> g;
    if (lights_grp_.size() >= 2) {
        for (int i : lights_grp_)
            if (i >= 0 && i < n) g.push_back(i);
    } else if (lights_sel_ >= 0 && lights_sel_ < n)
        g.push_back(lights_sel_);
    return g;
}

bool App::lights_is_picked(int i) const {
    return i >= 0 && (i == lights_sel_ || std::find(lights_grp_.begin(), lights_grp_.end(), i) != lights_grp_.end());
}

void App::lights_toggle(int i) {
    if (i < 0) return;
    if (lights_grp_.empty() && lights_sel_ >= 0 && lights_sel_ != i) lights_grp_.push_back(lights_sel_);
    const auto it = std::find(lights_grp_.begin(), lights_grp_.end(), i);
    if (it != lights_grp_.end()) {   // it leaves them; the arrows go to another
        lights_grp_.erase(it);
        if (lights_sel_ == i) lights_sel_ = lights_grp_.empty() ? -1 : lights_grp_.back();
    } else if (lights_grp_.empty() && lights_sel_ == i)   // the only one picked: none
        lights_sel_ = -1;
    else {
        lights_grp_.push_back(i);
        lights_sel_ = i;
    }
    std::sort(lights_grp_.begin(), lights_grp_.end());
    if (lights_grp_.size() < 2) {
        if (lights_grp_.size() == 1) lights_sel_ = lights_grp_[0];
        lights_grp_.clear();
    }
    if (manip_.busy() && lights_press_ < 0) manip_.reset();
}

void App::lights_fix_pick(int n) {
    lights_grp_.erase(std::remove_if(lights_grp_.begin(), lights_grp_.end(), [n](int i) { return i < 0 || i >= n; }), lights_grp_.end());
    std::sort(lights_grp_.begin(), lights_grp_.end());
    lights_grp_.erase(std::unique(lights_grp_.begin(), lights_grp_.end()), lights_grp_.end());
    if (lights_sel_ >= n) lights_sel_ = -1;
    if (lights_grp_.size() < 2) {
        if (lights_grp_.size() == 1 && lights_sel_ < 0) lights_sel_ = lights_grp_[0];
        lights_grp_.clear();
    } else if (!std::binary_search(lights_grp_.begin(), lights_grp_.end(), lights_sel_))
        lights_sel_ = lights_grp_.back();
}

// the other pages' views (the eye of Light sources on): the directional lights' arrows, the range of the one under the mouse
void App::lights_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& lines) {
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    for (int i = 0; i < (int)V.size(); i++) {
        const RoomLight& l = V[(size_t)i];
        if (l.type == LT_DIR) lx_arrow(lines, l, i == hov ? hcol : col);
        if (l.type == LT_SPOT) {   // (S36) a short arrow where it shines; the one under the mouse - its beam
            float d[3], u[3], v[3];
            light_spot_axes(l, d, u, v);
            const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
            if (i == hov) lx_beam(lines, l, hcol, false);
            else lx_arrow_to(lines, o, d, 800.0f, col);
        }
        if (i == hov && light_is_lamp(l.type)) {
            const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
            lx_sphere(lines, o, (float)std::max(1, l.radius), hcol, false);
        }
    }
}

void App::lights_mark_pts(Loaded& L, std::vector<float>& out) {
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    for (int i = 0; i < (int)V.size(); i++) {
        const RoomLight& l = V[(size_t)i];
        out.insert(out.end(), {(float)i, (float)l.pos[0], (float)l.pos[1], (float)l.pos[2]});
    }
}

void App::lights_bulbs(Loaded& L, float x0, float y0, float w, float h, bool own) {
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    if (V.empty()) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
    const bool mine = own && lights_room_f_ == L.c.file;   // (S37c) all the picked lit
    int hov = -1;
    if (own) hov = lx_hov >= 0 ? lx_hov : room_list_k_ == 11 ? room_list_i_ : lx_row_hov;
    else hov = room_hov_k_ == 11 ? room_hov_i_ : room_list_k_ == 11 ? room_list_i_ : -1;
    float e[3];
    v3d_.eye_mm(e);
    struct B { int i; float sx, sy, d; };
    std::vector<B> bs;
    for (int i = 0; i < (int)V.size(); i++) {
        const RoomLight& l = V[(size_t)i];
        float sx, sy;
        if (!v3d_.project((float)l.pos[0], (float)l.pos[1], (float)l.pos[2], sx, sy)) continue;
        const float dx = l.pos[0] - e[0], dy = l.pos[1] - e[1], dz = l.pos[2] - e[2];
        bs.push_back({i, sx, sy, dx * dx + dy * dy + dz * dz});
    }
    std::sort(bs.begin(), bs.end(), [](const B& a, const B& b) { return a.d > b.d; });   // the near ones over the far
    for (const B& b : bs) lx_bulb(dl, ImVec2(x0 + b.sx, y0 + b.sy), V[(size_t)b.i], own, mine && lights_is_picked(b.i), b.i == hov);
    dl->PopClipRect();
}

// 09.11.2026 (S36): the view lit by the table the lights make, as the game would have it (lights_build): the ambient (byte / 256),
// the directional lights on (vector / 4096, colour byte / 32), the lamps on in the table's order (colour / 32 x strength / 4096,
// reach; set 1 - the first n1 records)
void App::lights_lit(Loaded& L) {
    ensure_edit(L);
    int c[3];
    lx_centre(L.c.room, c);
    RoomLights g;
    if (!lights_parse(L.c.room.lights, g, c)) return;   // no table: the view as always
    std::vector<int> from;
    const Bytes s = lights_build(g, L.ed.lights, nullptr, &from);
    if (s.size() < 36) return;
    View3D::LitTable t;
    t.all = lights_lit_mode_ == 1;   // (S36) every lamp adds its light
    for (int k = 0; k < 3; k++) t.amb[k] = s[8 + (size_t)k] / 256.0f;
    t.dir_on = s[6] & 3;
    for (int d = 0; d < 2; d++)
        for (int k = 0; k < 3; k++) {
            t.dir[d][k] = s16(&s[12 + 6 * (size_t)d + 2 * (size_t)k]) / 4096.0f;
            t.dcol[d][k] = s[24 + 6 * (size_t)d + (size_t)k] / 32.0f;
        }
    const int n1 = le16(&s[0]), n = std::min(n1 + (int)le16(&s[2]), (int)(s.size() - 36) / 20);
    for (int i = 0; i < n && t.n < 32; i++) {
        const uint8_t* r = &s[36 + 20 * (size_t)i];
        const int reach = s16(r + 10);
        if (!r[3] || reach < 1) continue;
        for (int k = 0; k < 3; k++) {
            t.pos[t.n][k] = s16(r + 4 + 2 * k);
            t.col[t.n][k] = r[k] / 32.0f * le16(r + 14) / 4096.0f;
        }
        t.pos[t.n][3] = (float)reach;
        t.col[t.n][3] = i < n1 ? 1.0f : 2.0f;
        const int li = i < (int)from.size() ? from[(size_t)i] : -1;   // (S36) a spot: its beam
        if (li >= 0 && li < (int)L.ed.lights.size() && L.ed.lights[(size_t)li].type == LT_SPOT) lx_spot_lit(L.ed.lights[(size_t)li], t, t.n);
        t.n++;
    }
    v3d_.set_lit(t);
    v3d_.lit_on = true;
}

// ---------------------------------------------------------------- Lit "As in the game" (10.11.2026, S37j)
// pt_renderer.c lj_sync: the mod's lights.json first, else (S116) the mods' bake\lights\STxxx.json, else RoomBake\lights\STxxx.json
// (10.12.2026, S118: a public studio writes no bake of the lights - its lamps are the mod's lights.json);
// the room's light is baked from the auto-light, the studio's bake and the mod's file (not from the lamps' auto-types); none - the
// painted light. The page shows what the game takes once the page is saved: lights other than the bake's (or the disc's) go into the
// mod's lights.json (lights_save)
int App::lights_game_src(Loaded& L) {
    lights_bake_read(L);
    if (L.ed.lights != L.ed.lights_orig || L.ed.look != L.ed.look_orig) return 3;   // (S38h) the room's look too
    if (!lb_have_ || !lb_ok_) return 0;
    if (lb_made_ == "DinoCrisisME auto-light") return 1;
    if (lb_made_ == "DinoCrisisME Studio") return 2;
    return 0;
}

void App::lights_game_stop() {
    if (gb_) gb_old_.push_back(std::move(gb_));
    for (auto& b : gb_old_) {
        b->cancel = 1;
        if (b->th.joinable()) b->th.join();
    }
    gb_old_.clear();
}

namespace {
const char* const kSkyRooms[] = {"10A", "10D", "10E", "112", "114", "200", "201", "202", "400", "403", "404", "405", "407"};
std::string lx_bytes(const void* p, size_t n) { return std::string((const char*)p, n); }
}  // namespace

void App::lights_game(Loaded& L) {
    for (size_t i = 0; i < gb_old_.size();) {   // the cancelled bakes that are done leave
        if (gb_old_[i]->done.load()) {
            if (gb_old_[i]->th.joinable()) gb_old_[i]->th.join();
            gb_old_.erase(gb_old_.begin() + (ptrdiff_t)i);
        } else i++;
    }
    gb_status_.clear();
    if (!L.c.is_room || !L.c.file || view_tris_.empty() || v3d_.mesh_gen() != view_gen_ || pick_f_ != L.c.file) return;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const int room = two_sided_room_code(L.c.file->stem);
    const Vram& vr = room_vram(L);
    const size_t n = view_tris_.size();
    // the view's mesh: the bake leaves out the items' boxes and the enemies, the fixtures are of the room's block (the game builds
    // them from it: its pieces too, not the items' models)
    if (gb_view_gen_ != view_gen_) {
        gb_view_gen_ = view_gen_;
        const bool whose = pick_tris_.size() >= n;
        std::vector<uint8_t> skip(n, 0), two(n, 0), use(n, 0);
        uint64_t h = 1469598103934665603ull;
        auto mix = [&h](uint64_t x) { h = (h ^ x) * 1099511628211ull; };
        for (size_t i = 0; i < n; i++) {
            const int k = whose ? pick_tris_[i].kind : 0;
            skip[i] = k == 3 || k == 4;
            use[i] = k == 0 || k == 1;
            two[i] = i < view_fx_.size() && view_fx_[i].two_sided;
            const MTri& t = view_tris_[i];
            for (int c = 0; c < 3; c++) {
                mix((uint64_t)(uint16_t)t.v[c].x | ((uint64_t)(uint16_t)t.v[c].y << 16) | ((uint64_t)(uint16_t)t.v[c].z << 32) |
                    ((uint64_t)t.v[c].u << 48) | ((uint64_t)t.v[c].v << 56));
                mix(t.rgb[c]);
            }
            mix((uint64_t)t.tpage | ((uint64_t)t.clut << 16) | ((uint64_t)t.code << 32) | ((uint64_t)t.part << 40) |
                ((uint64_t)(skip[i] | (two[i] << 1) | (use[i] << 2)) << 48));
            mix((uint64_t)t.group | ((uint64_t)t.rec << 16));
        }
        for (size_t i = 0; i < vr.px.size(); i += 4) {
            uint64_t w = 0;
            for (size_t q = 0; q < 4 && i + q < vr.px.size(); q++) w |= (uint64_t)vr.px[i + q] << (16 * q);
            mix(w);
        }
        mix((uint64_t)(unsigned)room);
        if (h != gb_mesh_) {
            gb_mesh_ = h;
            gb_model_ = RelightJob();
            relight_model(view_tris_, skip, two, vr, room, gb_model_, gb_poly_, gb_flag_);
            relight_fixtures(view_tris_, use, vr, room, gb_fix_);
        }
        gb_shown_.clear();   // the view's new list: the light into it again
    }
    // the light file the game reads (the bake's lights, the moon's directional lights) and the table it has in memory: the mod's
    // lights.json goes into the room's table (convert.cpp), the RoomBake's does not
    const int src = lights_game_src(L);
    const std::vector<RoomLight>* file = src == 3 ? &E.lights : (lb_have_ && lb_ok_) ? &lb_list_ : nullptr;
    const RoomLook look = src == 3 ? E.look : lb_look_;   // 12.11.2026 (S38h): the room's look the game takes with that file
    Bytes T;
    {
        int c[3];
        lx_centre(L.c.room, c);
        RoomLights g;
        if (lights_parse(L.c.room.lights, g, c)) T = src == 3 ? lights_build(g, E.lights) : g.sec;
    }
    // the bake wanted now: what it is baked from (the room, the mesh, the lights, the tone file); a lamp being dragged - when it rests
    std::string sig;
    const std::string st = strfmt("ST%03X", (unsigned)room);
    if (src && file && !gb_model_.meta.empty()) {
        std::string tint = "none";
        const fs::path bd = bake_dir();
        std::error_code ec;
        const fs::path tf = bd / "tint" / u8path(st + ".dctint");
        if (!bd.empty() && fs::is_regular_file(tf, ec)) {
            const auto tt = fs::last_write_time(tf, ec).time_since_epoch().count();
            tint = strfmt("%lld %llu", (long long)tt, (unsigned long long)fs::file_size(tf, ec));
        }
        sig = strfmt("%s|%016llx|%d|%s|", st.c_str(), (unsigned long long)gb_mesh_, src, tint.c_str()) + path_u8(bd) + "|" +
              lights_json(L.c.file->stem, *file).dump();
        json lk = json::object();   // (S38h) the room's look
        look_to_json(lk, look);
        sig += "|" + lk.dump();
    }
    const double now = ImGui::GetTime();
    if (sig != gb_want_) {
        gb_want_ = sig;
        gb_want_t_ = now;
    }
    if (!sig.empty() && (!gb_ || gb_->sig != sig) && now - gb_want_t_ >= 0.3) {
        if (gb_) {
            gb_->cancel = 1;
            gb_old_.push_back(std::move(gb_));
        }
        gb_ = std::make_unique<GameBake>();
        GameBake* b = gb_.get();
        b->sig = sig;
        b->job = gb_model_;
        relight_lights(*file, b->job);
        relight_game_defaults(b->job);
        b->job.shadow = look.shadow;   // 12.11.2026 (S38h): the room's look (rl_job_new)
        b->job.painted = look.painted;
        b->job.smooth = look.smooth;
        if (look.bounce >= 0.f) b->job.bounce = std::min(look.bounce, 0.95f);
        b->job.room = room;
        b->job.src = src;
        b->job.bake_dir = path_u8(bake_dir());
        b->th = std::thread([b]() {
            b->ok = relight_bake(b->job, b->map, &b->cancel);
            b->done = 1;
        });
    }
    // a map baked: into the light the view keeps (shown at once, and again on a new list of the same mesh)
    if (gb_ && gb_->done.load() && gb_->ok && gb_->sig != gb_mapsig_) {
        gb_mapsig_ = gb_->sig;
        gb_mapmesh_ = gb_mesh_;
        gb_light_.W = gb_->map.W;
        gb_light_.H = gb_->map.H;
        gb_light_.TH = gb_->map.TH;
        gb_light_.E = std::move(gb_->map.E);
        gb_light_.T = std::move(gb_->map.T);
        gb_->map.E.clear();
        gb_->map.T.clear();
        gb_light_.poly = gb_poly_;
        gb_map_ = gb_->map;   // its numbers (the arrays went to the view's light)
    }
    // the moon (pt_renderer.c moon_sky_room, moon_dir_pick, the moon's layer of the shadow map; dc_raster.frag): in a room with sky,
    // towards the table's directional 1, else (a light file read) its directional 2, else the file's directional of no place in the
    // table; else from above at a slant; up, 35..85 degrees over the horizon; its colour (or 0.75 0.85 1) x 0.15
    View3D::GameLight sky;
    {
        bool on = false;
        for (const char* s : kSkyRooms) on = on || st == std::string("ST") + s;
        if (on) {
            float m[3] = {0.55f, -0.77f, 0.32f}, col[3] = {0, 0, 0};
            int pick = 0;
            if (T.size() >= 36 && (T[6] & 1)) {
                for (int q = 0; q < 3; q++) {
                    m[q] = (float)s16(&T[12 + 2 * (size_t)q]);
                    col[q] = (float)T[24 + (size_t)q];
                }
                pick = 1;
            } else if (file) {
                if (T.size() >= 36 && (T[6] & 2)) {
                    for (int q = 0; q < 3; q++) {
                        m[q] = (float)s16(&T[18 + 2 * (size_t)q]);
                        col[q] = (float)T[30 + (size_t)q];
                    }
                    pick = 2;
                } else {   // the file's directional lights: those marked dir1 / dir2 and then the first two take the table's places
                    std::vector<const RoomLight*> d;
                    for (const RoomLight& l : *file)
                        if (l.type == LT_DIR && d.size() < 8) d.push_back(&l);
                    int s0 = -1, s1 = -1;
                    for (int k = 0; k < (int)d.size(); k++) {
                        if (d[(size_t)k]->game == LG_DIR1 && s0 < 0) s0 = k;
                        else if (d[(size_t)k]->game == LG_DIR2 && s1 < 0) s1 = k;
                    }
                    for (int k = 0; k < (int)d.size() && !pick; k++) {
                        if (k == s0 || k == s1) continue;
                        if (s0 < 0) { s0 = k; continue; }
                        if (s1 < 0) { s1 = k; continue; }
                        const int* v = d[(size_t)k]->dir;
                        if (!d[(size_t)k]->on || (float)v[0] * v[0] + (float)v[1] * v[1] + (float)v[2] * v[2] < 1.f) continue;
                        for (int q = 0; q < 3; q++) {
                            m[q] = (float)v[q];
                            col[q] = (float)d[(size_t)k]->col[q];
                        }
                        pick = 3;
                    }
                }
            }
            if (pick && m[1] > 0.f)
                for (float& x : m) x = -x;
            if (!pick) { m[0] = 0.55f; m[1] = -0.77f; m[2] = 0.32f; }
            float ml = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            if (ml < 1e-3f) { m[0] = 0.f; m[1] = -1.f; m[2] = 0.f; ml = 1.f; }
            for (float& x : m) x /= ml;
            const float emin = 35.f * 3.14159265f / 180.f, emax = 85.f * 3.14159265f / 180.f;
            const float el = asinf(std::min(1.f, std::max(-1.f, -m[1])));
            const float ec = el < emin ? emin : (el > emax ? emax : el);
            if (ec != el) {
                float hx = m[0], hz = m[2], hl = sqrtf(hx * hx + hz * hz);
                if (hl < 1e-4f) { hx = 1.f; hz = 0.f; hl = 1.f; }
                m[0] = hx / hl * cosf(ec);
                m[1] = -sinf(ec);
                m[2] = hz / hl * cosf(ec);
            }
            float mc[3] = {0.75f, 0.85f, 1.0f};
            if (pick) {
                const float mx = std::max(col[0], std::max(col[1], col[2]));
                if (mx > 8.f)
                    for (int q = 0; q < 3; q++) mc[q] = col[q] / mx;
            }
            sky.moon = true;
            for (int q = 0; q < 3; q++) {
                sky.mdir[q] = m[q];
                sky.mcol[q] = mc[q] * 0.15f;
            }
        }
        sky.nglow = std::min((int)gb_fix_.size(), 64);
        for (int i = 0; i < sky.nglow; i++) {
            const GlowFixture& f = gb_fix_[(size_t)i];
            for (int q = 0; q < 3; q++) {
                sky.gpos[i][q] = f.pos[q];
                sky.gcol[i][q] = f.col[q];
            }
            sky.gpos[i][3] = f.reach;
        }
    }
    const std::string skysig = lx_bytes(&sky.moon, 1) + lx_bytes(sky.mdir, sizeof sky.mdir) + lx_bytes(sky.mcol, sizeof sky.mcol) +
                               lx_bytes(&sky.nglow, sizeof sky.nglow) + lx_bytes(sky.gpos, sizeof(float) * 4 * (size_t)sky.nglow) +
                               lx_bytes(sky.gcol, sizeof(float) * 3 * (size_t)sky.nglow);
    // the view: the map of these lights (until it is baked - the last one of this mesh: the light as before the change), else the
    // painted light; the moon and the fixtures as they are now
    const bool map = !sig.empty() && !gb_mapsig_.empty() && gb_mapmesh_ == gb_mesh_;
    const std::string want = strfmt("%u|", view_gen_) + (map ? gb_mapsig_ : std::string("painted"));
    if (want != gb_shown_) {
        gb_shown_ = want;
        gb_skysig_ = skysig;
        if (map) {
            gb_light_.flag = gb_flag_;
            gb_light_.moon = sky.moon;
            memcpy(gb_light_.mdir, sky.mdir, sizeof sky.mdir);
            memcpy(gb_light_.mcol, sky.mcol, sizeof sky.mcol);
            gb_light_.nglow = sky.nglow;
            memcpy(gb_light_.gpos, sky.gpos, sizeof sky.gpos);
            memcpy(gb_light_.gcol, sky.gcol, sizeof sky.gcol);
            v3d_.set_game_light(gb_light_);
        } else {
            sky.flag = gb_flag_;
            v3d_.set_game_light(sky);
        }
    } else if (skysig != gb_skysig_) {
        gb_skysig_ = skysig;
        v3d_.set_game_sky(sky);
    }
    v3d_.game_on = true;
    // the line under Lit
    static const char* const kSrc[4] = {"painted light (no light file to bake)", "auto-light", "your bake", "this mod's lights"};
    std::string s = kSrc[std::clamp(src, 0, 3)];
    if (src) {
        const bool baking = gb_ && !gb_->done.load();
        if (map && gb_mapsig_ == sig)
            s += strfmt(", %d bounce%s, %d polygons lit, %.1f s", gb_map_.bounces, gb_map_.bounces == 1 ? "" : "s", v3d_.game_relit(),
                        gb_map_.ms / 1000.0);
        else s += baking || sig != gb_want_ || now - gb_want_t_ < 0.3 ? ", baking..." : ", not baked";
    }
    if (sky.moon) s += ", moon";
    if (sky.nglow) s += strfmt(", %d glowing fixture%s", sky.nglow, sky.nglow == 1 ? "" : "s");
    gb_status_ = s;
}

// ---------------------------------------------------------------- the view
bool App::lights_viewport(const FileContent& c, bool hov, float x0, float y0, float vw, float vh) {
    Loaded* Lp = load(sel_.f);
    if (!Lp) return false;
    Loaded& L = *Lp;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    std::vector<RoomLight>& V = E.lights;
    ImGuiIO& io = ImGui::GetIO();
    lx_view[0] = x0;
    lx_view[1] = y0;
    lx_view[2] = vw;
    lx_view[3] = vh;
    lights_probes(L);
    look_probes(L);   // 12.11.2026 (S38h)
    // another room, or the picked one gone (Undo, Revert): none picked
    if (lights_room_f_ != c.file) {
        lights_room_f_ = c.file;
        lights_sel_ = -1;
        lights_grp_.clear();
        if (manip_.busy()) manip_.reset();
    }
    if (lights_sel_ >= (int)V.size() || (!lights_grp_.empty() && lights_grp_.back() >= (int)V.size())) {
        lights_fix_pick((int)V.size());
        if (manip_.busy()) manip_.reset();
    }
    // a light another page's menu (or the Room tab's "+") asked for: added at its point, picked
    if (room_add_due(L, K_LIGHTS)) {
        RoomAdd a = room_add_;
        room_add_ = RoomAdd();
        room_add_mid(L, a);
        for (int k = 0; k < 3; k++) add_at_[k] = a.at[k];
        add_floor_ = a.floor;
        if (a.what < 0) act_ask(a.act);
        else lights_add(L, a.id, a.at);
    }
    auto pr = [&](const float g[3], float& sx, float& sy) { return v3d_.project(g[0], g[1], g[2], sx, sy); };
    // every bulb: a press picks it and drags it (Shift: height); the picked one's arrows, ring and dots
    const ManipEnv env = manip_env(hov, x0, y0);
    ManipSpec spec;
    spec.pivot = false;
    for (int i = 0; i < (int)V.size(); i++) {
        ManipHandle h;
        h.id = i;
        for (int k = 0; k < 3; k++) h.at[k] = (float)V[(size_t)i].pos[k];
        h.shape = 1;
        h.moves = 4;
        h.r_px = 11;
        h.prio = 60;
        h.shift_up = true;
        spec.handles.push_back(h);
    }
    const bool picked = lights_sel_ >= 0 && lights_sel_ < (int)V.size();
    ManipSpec draw = spec;   // what the tool draws: the picked one's (the bulbs are lights_bulbs')
    draw.handles.clear();
    if (picked) {
        const RoomLight& l = V[(size_t)lights_sel_];
        float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
        spec.pivot = true;
        for (int k = 0; k < 3; k++) spec.at[k] = spec.spin[k] = o[k];
        spec.turn = lx_turns(l) ? lx_turn(l) : -1;
        spec.lift = true;
        float hc[3];
        lx_hue(l, hc);
        const ImU32 hcol = l.on ? IM_COL32((int)(hc[0] * 255), (int)(hc[1] * 255), (int)(hc[2] * 255), 255) : IM_COL32(200, 200, 205, 255);
        auto dot = [&](int id, const float at[3], uint8_t shape, bool up) {
            ManipHandle h;
            h.id = id;
            for (int k = 0; k < 3; k++) h.at[k] = at[k];
            h.shape = shape;
            h.col = hcol;
            h.moves = 0;
            h.snap = false;
            h.prio = 20;
            h.r_px = 9;
            h.size = 5.5f;
            h.shift_up = up;
            spec.handles.push_back(h);
            draw.handles.push_back(h);
        };
        if (light_is_lamp(l.type)) {   // the range: a dot on its circle, to the view's right
            float e[3], t[3];
            v3d_.eye_mm(e);
            v3d_.target_mm(t);
            float fx = t[0] - e[0], fz = t[2] - e[2];
            const float fl = std::sqrt(fx * fx + fz * fz);
            if (fl > 1e-3f) {
                fx /= fl;
                fz /= fl;
            } else {
                fx = 0;
                fz = 1;
            }
            float rx = fz, rz = -fx, s0x, s0y, s1x, s1y;
            const float p1[3] = {o[0] + rx * 1000, o[1], o[2] + rz * 1000};
            if (pr(o, s0x, s0y) && pr(p1, s1x, s1y) && s1x < s0x) {
                rx = -rx;
                rz = -rz;
            }
            const float at[3] = {o[0] + rx * (float)l.radius, o[1], o[2] + rz * (float)l.radius};
            dot(kIdRange, at, 1, false);
            if (l.type == LT_SPOT) {   // (S36) where it shines (Shift: up / down), how wide its beam opens (a rectangle: its height too)
                float d[3], u[3], v[3];
                light_spot_axes(l, d, u, v);
                const float aim[3] = {o[0] + d[0] * kAim, o[1] + d[1] * kAim, o[2] + d[2] * kAim};
                dot(kIdAim, aim, 2, true);
                const float wa = lx_half_face(l, 0) + kBeamAt * lx_tan(lx_half_angle(l, 0));
                const float pa[3] = {o[0] + d[0] * kBeamAt + u[0] * wa, o[1] + d[1] * kBeamAt + u[1] * wa, o[2] + d[2] * kBeamAt + u[2] * wa};
                dot(kIdBeamA, pa, 0, true);
                if (l.beam) {
                    const float wb = lx_half_face(l, 1) + kBeamAt * lx_tan(lx_half_angle(l, 1));
                    const float pb[3] = {o[0] + d[0] * kBeamAt + v[0] * wb, o[1] + d[1] * kBeamAt + v[1] * wb, o[2] + d[2] * kBeamAt + v[2] * wb};
                    dot(kIdBeamB, pb, 0, true);
                }
            }
            if (l.type == LT_POINT && l.shape == 1 && l.length >= 100) {   // a capsule's end: its length and turn (Shift: its tilt)
                float a[3];
                lx_axis(l, a);
                const float at2[3] = {o[0] + a[0] * l.length * 0.5f, o[1] + a[1] * l.length * 0.5f, o[2] + a[2] * l.length * 0.5f};
                dot(kIdEnd, at2, 0, true);
            }
        } else if (l.type == LT_DIR) {   // the aim: where it shines (Shift: up / down)
            float s[3];
            lx_shine(l, s);
            const float at[3] = {o[0] + s[0] * kAim, o[1] + s[1] * kAim, o[2] + s[2] * kAim};
            dot(kIdAim, at, 2, true);
        }
        draw.pivot = true;
        for (int k = 0; k < 3; k++) draw.at[k] = draw.spin[k] = o[k];
        draw.turn = spec.turn;
        draw.lift = true;
    }
    const ManipOut mo = manip_.frame(env, spec, true);
    const int mact = manip_.busy() ? manip_.handle() : manip_.hot();
    auto bulb_of = [&](int h) { return h >= MH_EXTRA && h - MH_EXTRA < kIdRange && h - MH_EXTRA < (int)V.size() ? h - MH_EXTRA : -1; };
    // a press on a bulb picks it (10.11.2026, S37c): on one of the picked - they stay picked, the arrows go to it (a drag moves
    // them all; let go unmoved - it alone is picked); Ctrl - it joins them (Ctrl+click on a picked one: it leaves them)
    if (manip_.busy() && bulb_of(mact) >= 0 && lights_press_ != bulb_of(mact)) {
        const int b = bulb_of(mact);
        lights_press_ = b;
        lights_press_in_ = lights_is_picked(b);
        lights_press_ctrl_ = io.KeyCtrl;
        if (lights_press_in_) lights_sel_ = b;
        else if (io.KeyCtrl) lights_toggle(b);
        else {
            lights_grp_.clear();
            lights_sel_ = b;
        }
    }
    if (mo.phase == MP_CLICK && bulb_of(mo.handle) >= 0 && bulb_of(mo.handle) == lights_press_ && lights_press_in_) {
        if (lights_press_ctrl_) lights_toggle(lights_press_);
        else {
            lights_grp_.clear();
            lights_sel_ = lights_press_;
        }
    }
    if (!manip_.busy()) lights_press_ = -1;
    const int hot_bulb = hov && !manip_.busy() ? bulb_of(manip_.hot()) : -1;
    lx_hov = hot_bulb;
    // the drag writes its light (S37c: one of the picked - all of them)
    std::string tip;
    if (mo.phase == MP_BEGIN) {
        lights_back_ = V;
        lights_back_on_ = true;
    }
    const std::vector<int> G = lights_picked((int)V.size());
    const int dragged = bulb_of(mo.handle) >= 0 ? bulb_of(mo.handle) : lights_sel_;
    const bool in_g = G.size() > 1 && std::find(G.begin(), G.end(), dragged) != G.end();
    const std::vector<int> all = in_g ? G : std::vector<int>{dragged};
    const std::string of_all = in_g ? strfmt(" (%d lights)", (int)G.size()) : std::string();
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && lights_back_on_ && dragged >= 0 && dragged < (int)V.size() &&
        lights_back_.size() == V.size()) {
        RoomLight& l = V[(size_t)dragged];
        const int h = mo.handle;
        if (bulb_of(h) >= 0 || h == MH_X || h == MH_UP || h == MH_Z || h == MH_CENTRE || h == MH_BODY) {
            long d[3];   // each by the same as the one dragged
            for (int k = 0; k < 3; k++) d[k] = std::lround(mo.at[k]) - lights_back_[(size_t)dragged].pos[k];
            for (int i : all)
                for (int k = 0; k < 3; k++) V[(size_t)i].pos[k] = lx_clamp((long)lights_back_[(size_t)i].pos[k] + d[k], -32768, 32767);
            const int ax = mo.axis >= 0 ? mo.axis : (mo.d[0] == 0 && mo.d[2] == 0 && mo.d[1] != 0) ? 1 : -1;
            tip = drag_move_text(mo.d[0], -mo.d[1], mo.d[2], ax) + of_all;
        } else if (h == MH_RING && mo.turn >= 0) {   // each by the same turn, about itself
            for (int i : all)
                if (lx_turns(lights_back_[(size_t)i])) lx_set_turn(V[(size_t)i], lx_turn(lights_back_[(size_t)i]) + (mo.turn - mo.turn0));
            tip = mo.tip + of_all;
        } else if (h == MH_EXTRA + kIdRange) {   // the same range for all the picked lamps
            const float dx = mo.at[0] - l.pos[0], dz = mo.at[2] - l.pos[2];
            const float step = io.KeyCtrl ? 1.0f : (float)std::max(1, snap_move_);
            l.radius = lx_clamp(std::lround(std::round(std::sqrt(dx * dx + dz * dz) / step) * step), 1, LIGHT_REACH_MAX);
            for (int i : all)
                if (light_is_lamp(V[(size_t)i].type)) V[(size_t)i].radius = l.radius;
            tip = "Range " + pos_num(l.radius, 's') + " m" + of_all;
        } else if (h == MH_EXTRA + kIdAim && l.type == LT_SPOT) {   // (S36) a spot: its turn and tilt
            const float v[3] = {mo.at[0] - l.pos[0], mo.at[1] - l.pos[1], mo.at[2] - l.pos[2]};
            const float hz = std::sqrt(v[0] * v[0] + v[2] * v[2]);
            if (hz + std::fabs(v[1]) > 1.0f) {
                if (hz > 1.0f) l.yaw = std::round(std::atan2(v[0], v[2]) * 1800.0f / kPi) / 10.0f;
                l.pitch = std::round(std::atan2(-v[1], hz) * 1800.0f / kPi) / 10.0f;
            }
            float r[3];   // (S37i) its rotation, as the panel shows it, from the way it now shines
            lx_rot(l, r);
            memcpy(l.rot, r, sizeof r);
            tip = strfmt("Aim: rotate X %.0f, Y %.0f, Z %.0f degrees", r[0], r[1], r[2]);
        } else if (h == MH_EXTRA + kIdBeamA || h == MH_EXTRA + kIdBeamB) {   // (S36) how wide a spot's beam opens
            const int b = h == MH_EXTRA + kIdBeamB ? 1 : 0;
            float d[3], u[3], v[3];
            light_spot_axes(l, d, u, v);
            const float* w = b ? v : u;
            const float q[3] = {mo.at[0] - l.pos[0], mo.at[1] - l.pos[1], mo.at[2] - l.pos[2]};
            const float z = q[0] * d[0] + q[1] * d[1] + q[2] * d[2], x = std::fabs(q[0] * w[0] + q[1] * w[1] + q[2] * w[2]);
            if (z > 1.0f) {
                const float a = std::atan2(std::max(0.0f, x - lx_half_face(l, b)), z) * 180.0f / kPi;
                l.angle[l.beam ? b : 0] = std::clamp(std::round(a), 1.0f, 89.0f);
            }
            const float a = lx_half_angle(l, b);
            tip = l.beam ? strfmt("Beam %s: %.0f degrees each way", b ? "height" : "width", a) : strfmt("Beam: %.0f degrees from its axis", a);
        } else if (h == MH_EXTRA + kIdAim) {
            const float v[3] = {mo.at[0] - l.pos[0], mo.at[1] - l.pos[1], mo.at[2] - l.pos[2]};
            const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (n > 1.0f) {
                const float len = lx_len(l) >= 1.0f ? lx_len(l) : 4096.0f;
                for (int k = 0; k < 3; k++) l.dir[k] = lx_clamp(std::lround(-v[k] / n * len), -32768, 32767);
            }
            float yaw, down;
            lx_aim_deg(l, yaw, down);
            l.aim[0] = yaw;   // (S37i) the panel's turn and down from the way it now shines
            l.aim[1] = down;
            tip = strfmt("Aim: turn %.0f, down %.0f degrees", yaw, down);
        } else if (h == MH_EXTRA + kIdEnd) {
            const float v[3] = {mo.at[0] - l.pos[0], mo.at[1] - l.pos[1], mo.at[2] - l.pos[2]};
            const float hz = std::sqrt(v[0] * v[0] + v[2] * v[2]);
            if (hz + std::fabs(v[1]) > 1.0f) {
                // (S37f) whole tenths: a drag along the floor's level is tilt 0, never "-0"
                l.yaw = (float)std::lround(std::atan2(v[0], v[2]) * 1800.0f / kPi) / 10.0f;
                l.pitch = (float)std::lround(std::atan2(-v[1], hz) * 1800.0f / kPi) / 10.0f;
                l.length = lx_clamp(std::lround(2.0f * std::sqrt(hz * hz + v[1] * v[1])), 0, LIGHT_SPAN_MAX);   // (S37f) past 20 m
            }
            tip = strfmt("Length %s m, turn %.0f, tilt %.0f degrees", pos_num(l.length, 's').c_str(), l.yaw, l.pitch);
        }
    }
    // Q / E: the turn of a directional light, a spot or a capsule (S37c: the picked ones that turn, each by the same)
    if (picked && lights_sel_ >= 0 && lights_sel_ < (int)V.size() && lx_turns(V[(size_t)lights_sel_]) && spec.turn >= 0) {
        int dt = 0;
        if (mo.phase == MP_TURN && mo.turn >= 0) dt = mo.turn - spec.turn;
        else if (mo.key_turn >= 0) dt = mo.key_turn - spec.turn;
        if (dt) {
            const std::vector<int> T = G.size() > 1 ? G : std::vector<int>{lights_sel_};
            for (int i : T)
                if (lx_turns(V[(size_t)i])) lx_set_turn(V[(size_t)i], lx_turn(V[(size_t)i]) + dt);
            if (mo.phase == MP_TURN) E.hist_next = T.size() > 1 ? strfmt("Turn %d lights", (int)T.size()) : "Turn " + lx_title(V, lights_sel_);
        }
    }
    if (mo.phase == MP_CANCEL && lights_back_on_) V = lights_back_;
    if (mo.phase == MP_END && lights_back_on_ && dragged >= 0 && dragged < (int)V.size()) {
        const int h = mo.handle;
        const std::string t = lx_title(V, dragged);
        const std::string ta = in_g ? strfmt("%d lights", (int)G.size()) : t;   // (S37c) a move, a turn, a range of the picked
        E.hist_next = h == MH_RING ? "Turn " + ta : h == MH_EXTRA + kIdRange ? "Range of " + ta : h == MH_EXTRA + kIdAim ? "Turn " + t
                      : h == MH_EXTRA + kIdEnd                             ? "Source of " + t
                      : h == MH_EXTRA + kIdBeamA || h == MH_EXTRA + kIdBeamB ? "Beam of " + t
                                                                           : "Move " + ta;
    }
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) {
        lights_back_on_ = false;
        lights_back_.clear();
    }
    if (manip_.eats_rmb()) fly_used_ = true;
    const bool held = manip_.holds() || mo.handle != MH_NONE;
    // a click on nothing (not a drag of the view, not a click again on the spot): none picked
    if (hov && !held && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 9 && !cyc_.again &&
        !io.KeyCtrl) {
        lights_sel_ = -1;
        lights_grp_.clear();
    }
    // the right button let go over a bulb (not after a flight or a pan): it is picked first, the menu names it (S37c: one of the
    // picked - they stay picked, the menu is theirs)
    if (hot_bulb >= 0 && !fly_used_ && !manip_.eats_rmb() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        if (!lights_is_picked(hot_bulb)) lights_grp_.clear();
        lights_sel_ = hot_bulb;
    }
    // the keys and the Edit menu's (act_req_)
    const bool keys = (hov || panel_hov_) && !io.WantTextInput;
    const bool chords = !io.WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && !manip_.holds() && editor_keys();
    char act = act_req_;
    if (act == 'X' || act == 'N' || act == 'D' || act == 'A' || act == 'F' || act == 'C' || act == 'U' || act == 'V' || act == 'P') act_req_ = 0;
    else act = 0;
    if (!held) {
        bool copy = act == 'C' || act == 'U' || act == 'V' || act == 'P';
        if (chords && (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X) ||
                       ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)))
            copy = true;
        if (copy) say_no(E, "Not for light sources: Duplicate (Ctrl+D)");
        // (S37c) Ctrl+A, Edit > Pick all: all of them
        if ((chords && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) || act == 'A') {
            lights_grp_.clear();
            if (V.size() >= 2)
                for (int i = 0; i < (int)V.size(); i++) lights_grp_.push_back(i);
            if (!V.empty() && (lights_sel_ < 0 || lights_sel_ >= (int)V.size())) lights_sel_ = 0;
            if (manip_.busy()) manip_.reset();
        }
        const std::vector<int> P = lights_picked((int)V.size());   // sorted
        const int np = (int)P.size();
        if (np > 0 && lights_sel_ >= 0 && lights_sel_ < (int)V.size()) {
            if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) || act == 'X') {
                E.hist_next = np > 1 ? strfmt("Delete %d lights", np) : "Delete " + lx_title(V, lights_sel_);
                for (int j = np - 1; j >= 0; j--) V.erase(V.begin() + P[(size_t)j]);
                lights_sel_ = -1;
                lights_grp_.clear();
                if (manip_.busy()) manip_.reset();
            } else if ((chords && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) || act == 'D') {
                E.hist_next = np > 1 ? strfmt("Duplicate %d lights", np) : "Duplicate " + lx_title(V, lights_sel_);
                std::vector<int> made;   // the copies, 0.5 m beside: picked now
                int act_copy = -1;
                for (int i : P) {
                    RoomLight n = V[(size_t)i];
                    n.game = LG_NEW;
                    n.raw[3] = 0;
                    n.pos[0] = lx_clamp((long)n.pos[0] + 500, -32768, 32767);
                    if (i == lights_sel_) act_copy = (int)V.size();
                    made.push_back((int)V.size());
                    V.push_back(n);
                }
                lights_grp_ = np > 1 ? made : std::vector<int>();
                lights_sel_ = act_copy >= 0 ? act_copy : made.back();
                if (manip_.busy()) manip_.reset();
            } else if ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act == 'N') {
                lights_sel_ = -1;
                lights_grp_.clear();
            } else if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) || act == 'F') {
                const RoomLight& l = V[(size_t)lights_sel_];
                float size = light_is_lamp(l.type) ? std::min(9000.0f, std::max(1500.0f, (float)l.radius)) : 2500.0f;
                float at[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
                if (np > 1) {   // (S37c) all of them: the middle of their box
                    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
                    for (int i : P)
                        for (int k = 0; k < 3; k++) {
                            lo[k] = std::min(lo[k], (float)V[(size_t)i].pos[k]);
                            hi[k] = std::max(hi[k], (float)V[(size_t)i].pos[k]);
                        }
                    float ext = 0;
                    for (int k = 0; k < 3; k++) {
                        at[k] = (lo[k] + hi[k]) * 0.5f;
                        ext = std::max(ext, hi[k] - lo[k]);
                    }
                    size = std::min(30000.0f, std::max(2500.0f, ext * 0.75f));
                }
                v3d_.focus(at[0], at[1], at[2], size);
                focus_done_ = true;
            }
        }
    }
    // the view's lines as the lights are now
    const int hov_now = lx_hov >= 0 ? lx_hov : room_list_k_ == 11 ? room_list_i_ : lx_row_hov;
    if (lx_key(V, lights_room_f_ == c.file ? lights_sel_ : -1, lights_room_f_ == c.file ? lights_grp_ : std::vector<int>(), hov_now, c.file) !=
        lights_lines_key_) {
        std::vector<float> lines;
        lights_lines(L, lines);
        v3d_.set_lines(lines);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    if (lights_sel_ >= 0 && lights_sel_ < (int)V.size()) manip_.draw(dl, env, draw);
    dl->PopClipRect();
    lights_bulbs(L, x0, y0, vw, vh, true);
    if (hov && tip.empty() && !held) {
        if (hot_bulb >= 0) {
            const RoomLight& l = V[(size_t)hot_bulb];
            const int np = (int)lights_picked((int)V.size()).size();
            const bool grp = np > 1 && lights_is_picked(hot_bulb);
            tip = strfmt("%s: %s%s\n%s. Shift: height\n%s", lx_title(V, hot_bulb).c_str(), lx_type_name(l.type), l.on ? "" : " (off)",
                         grp ? strfmt("Drag: move all %d picked", np).c_str() : "Drag: move", grp ? "Ctrl+click: take it from the picked" : "Ctrl+click: pick it too");
        } else if (manip_.hot() == MH_EXTRA + kIdRange) tip = G.size() > 1 ? "Range of all the picked lamps: drag" : "Range: drag";
        else if (manip_.hot() == MH_EXTRA + kIdAim) tip = "Where it shines: drag. Shift: up / down";
        else if (manip_.hot() == MH_EXTRA + kIdEnd) tip = "The capsule's end: drag - its length and turn. Shift: tilt";
        else if (manip_.hot() == MH_EXTRA + kIdBeamA)
            tip = lights_sel_ >= 0 && lights_sel_ < (int)V.size() && V[(size_t)lights_sel_].beam ? "The beam's width: drag. Shift: up / down"
                                                                                                 : "How wide the beam opens: drag. Shift: up / down";
        else if (manip_.hot() == MH_EXTRA + kIdBeamB) tip = "The beam's height: drag. Shift: up / down";
    }
    if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
    return held;
}

// ---------------------------------------------------------------- add, the menus
bool App::lights_add(Loaded& L, int type, const float at[3]) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    RoomLight n;
    n.type = type < LT_POINT || type > LT_SPOT ? LT_POINT : type;
    n.game = LG_NEW;
    n.on = true;
    const float step = (float)std::max(1, snap_move_);
    n.pos[0] = lx_clamp(std::lround(std::round(at[0] / step) * step), -32768, 32767);
    n.pos[1] = lx_clamp(std::lround(at[1]) - kNewUp, -32768, 32767);
    n.pos[2] = lx_clamp(std::lround(std::round(at[2] / step) * step), -32768, 32767);
    if (light_is_lamp(n.type)) {
        n.radius = 4000;
        if (n.type == LT_SPOT) light_set_rot(n, n.rot);   // (S36) shines down (S37i: its rotation X 90)
        // as the game's lamps of the room: the middle strength, the bytes the table does not name of its first lamp
        std::vector<int> s;
        for (const RoomLight& l : E.lights_orig)
            if (l.type == LT_POINT && l.game >= 0) {
                if (s.empty()) memcpy(n.raw, l.raw, sizeof n.raw);
                s.push_back(l.strength);
            }
        n.raw[3] = 0;
        if (!s.empty()) {
            std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
            n.strength = s[s.size() / 2];
        }
    } else if (n.type == LT_AMBIENT) {
        for (int& c : n.col) c = 40;
    } else {
        for (int& c : n.col) c = 96;
        lx_set_aim(n, 45, 50);
    }
    E.lights.push_back(n);
    lights_sel_ = (int)E.lights.size() - 1;
    lights_room_f_ = L.c.file;
    if (manip_.busy()) manip_.reset();
    E.hist_next = std::string("Add ") + lx_type_name(n.type);
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    std::vector<std::string> notes;
    if (lights_parse(L.c.room.lights, g, cen)) lights_build(g, E.lights, &notes);
    if (!notes.empty()) E.msg = "Added; " + notes.back();
    return true;
}

void App::lights_menu(Loaded& L) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const float up[3] = {add_at_[0], add_at_[1], add_at_[2]};
    if (ImGui::MenuItem("Add point light here")) lights_add(L, LT_POINT, up);
    if (ImGui::MenuItem("Add spot light here")) lights_add(L, LT_SPOT, up);
    if (ImGui::MenuItem("Add ambient light here")) lights_add(L, LT_AMBIENT, up);
    if (ImGui::MenuItem("Add directional light here")) lights_add(L, LT_DIR, up);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "2 m over the point");
    if (lights_room_f_ == L.c.file && lights_sel_ >= 0 && lights_sel_ < (int)E.lights.size()) {
        const int np = (int)lights_picked((int)E.lights.size()).size();   // (S37c) several: the menu is all of theirs
        const std::string del = np > 1 ? strfmt("Delete %d lights###lxdel", np) : "Delete " + lx_title(E.lights, lights_sel_) + "###lxdel";
        if (ImGui::MenuItem(del.c_str(), "Del")) act_ask('X');
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) act_ask('D');
        if (ImGui::MenuItem(np > 1 ? "Look at them" : "Look at it", "F")) act_ask('F');
        if (ImGui::MenuItem("Pick none", "Esc")) {
            lights_sel_ = -1;
            lights_grp_.clear();
        }
    }
    ImGui::Separator();
}

void App::lights_add_items(Loaded& L, const float at[3]) {
    auto item = [&](int t, const char* label) {
        if (ImGui::MenuItem(label)) {
            RoomAdd a;
            a.k = K_LIGHTS;
            a.what = 11;
            a.id = t;
            for (int k = 0; k < 3; k++) a.at[k] = at[k];
            room_add_ask(L, a);
        }
    };
    item(LT_POINT, "Point light");
    item(LT_SPOT, "Spot light");
    item(LT_AMBIENT, "Ambient light");
    item(LT_DIR, "Directional light");
}

void App::lights_rows(Loaded& L, std::vector<DzRow>& out) {
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    for (int i = 0; i < (int)V.size(); i++) {
        DzRow r;
        r.atom = i;
        r.title = lx_title(V, i);
        if (V[(size_t)i].type != LT_POINT) r.title += strfmt(" (%s)", lx_type_short(V[(size_t)i].type));
        r.dim = !V[(size_t)i].on;
        out.push_back(r);
    }
}

std::string App::lights_title(Loaded& L, int i) {
    ensure_edit(L);
    return lx_title(L.ed.lights, i);
}

// ---------------------------------------------------------------- the panel
void App::lights_panel(Loaded& L) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    std::vector<RoomLight>& V = E.lights;
    ImGuiIO& io = ImGui::GetIO();
    lx_row_hov = -1;
    if (lights_room_f_ != L.c.file) {
        lights_room_f_ = L.c.file;
        lights_sel_ = -1;
        lights_grp_.clear();
    }
    lights_fix_pick((int)V.size());
    edit_bar(L, 8, E.dirty_lights);
    hint_line(move_hint(true, true, "Dots: range, aim, beam", "add a light").c_str(),
              "Pick: click a bulb or its row; Esc: none\n"
              "Several: Ctrl+click bulbs or rows, Shift+click a row (all between), Ctrl+A (all); the panel then sets\n"
              "the same value to all of them, a drag of one moves them all\n\n"
              "Move: drag the bulb or the arrows; Shift in a drag: height\n"
              "Q/E or the ring: turn (a directional light, a spot, a capsule)\n"
              "The dot on the range: range; a directional light's dot: where it shines (Shift: up / down);\n"
              "a capsule's end dot: its length and turn (Shift: tilt);\n"
              "a spot's dots: where it shines, how wide its beam opens (Shift: up / down)\n"
              "In a drag: Esc or right click - back\nDelete: delete the picked; Ctrl+D: a copy beside it\n\n"
              "View: F looks at it\n\n"
              "Right click: add a point, a spot, an ambient or a directional light there\n\n"
              "The game's table: up to 32 lamps (point lights, spots), one ambient color (the ambient lights that are on add up),\n"
              "two directional lights. A lamp of the game keeps its number (the script's Light N); deleted, it stays in the\n"
              "table switched off. The source's shape and size and a capsule's turn are in lights.json only, and the game\n"
              "reads them there: a bigger source - softer shadows; a capsule stretches its shadows and highlights.\n"
              "A spot's beam is in lights.json only: the table holds a spot as a point lamp.\n"
              "Where an ambient or a directional light shows is the studio's only.\n"
              "A room with sky: the moon's light and shadows are Directional 1 (2 when 1 is off).");
    lights_bake_row(L);   // (S36) under the hint line, as the other panels
    ImGui::Separator();
    const ImVec4 warn(1.0f, 0.75f, 0.3f, 1);
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    std::vector<std::string> notes;
    const bool gok = lights_parse(L.c.room.lights, g, cen);
    if (gok) lights_build(g, V, &notes);
    {   // 09.11.2026 (S34, the game's side: the highlights stretch along 7 capsules a room, the others shine as spheres)
        int caps = 0;
        for (const RoomLight& l : V) caps += l.type == LT_POINT && l.on && l.shape == 1 && l.length >= 1;
        if (caps > 7) notes.push_back(strfmt("the game's highlights follow 7 capsules a room: %d more shine as spheres", caps - 7));
    }
    ImGui::TextDisabled("%d light source%s", (int)V.size(), V.size() == 1 ? "" : "s");
    if (gok) {
        ImGui::SameLine();
        ImGui::TextDisabled(" ·  the game's table: %d lamp%s", g.n1 + g.n2, g.n1 + g.n2 == 1 ? "" : "s");
        ImGui::SameLine();   // 09.11.2026 (S36, the player: "I'd like to see the result of the lighting")
        ImGui::Checkbox("Lit##lx_lit", &lights_lit_);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The view lit by the lights here");
        if (lights_lit_) {   // 10.11.2026 (S36): every lamp, or as the PS1 lights Regina and the dinosaurs; (S37j) as in the game
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::CalcTextSize("As in the game").x + ImGui::GetFrameHeight() * 1.6f);
            ImGui::Combo("##lx_litmode", &lights_lit_mode_, "As in the game\0All lamps\0As on Regina\0");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("As in the game: the room as the game draws it with Room Lighting on - the light map baked from\n"
                                  "these lights (2 bounces, wall shadows, the materials' tone), the moon in a room with sky, the\n"
                                  "glowing fixtures' light. A room with no light file to bake keeps its painted light, as there.\n"
                                  "All lamps: each lamp that is on adds its light out to its range, no shadows.\n"
                                  "As on Regina: as the game's own lighting lights Regina and the dinosaurs there - the ambient\n"
                                  "and two lights: Directional 1, or else the first lamp in reach of lamps 0-%d; Directional 2,\n"
                                  "or else the first in reach of the others (new lamps join them).",
                                  std::max(0, g.n1 - 1));
            if (lights_lit_mode_ == 0 && !gb_status_.empty()) ImGui::TextDisabled("%s", gb_status_.c_str());
        }
    }
    // 12.11.2026 (S38h, the player: "give me an option to make the shadows stronger, a slider"; "the polygons' edges are not
    // smoothed by the light"; "without the new lighting the room looks better: the depth, the chiaroscuro"; "the seats' legs and
    // the vent turned a flat grey") - the room's look: saved into lights.json with the lights, Bake lights puts it into RoomBake;
    // the game's bake of the room takes it
    if (gok && ImGui::CollapsingHeader("Room look###lx_look", ImGuiTreeNodeFlags_DefaultOpen)) {
        RoomLook k = E.look;
        RelightJob dj;
        relight_game_defaults(dj);
        bool ch = false;
        // 12.11.2026 (S38i, the player: "let me type the number in by hand too") - each a row as the lamps' numbers (lx_num): the
        // slider, a box to type the number in (a click: all of it picked - type over it; Enter or a click away: done), the label
        ch |= lx_num("Shadows##lk_sh", &k.shadow, 0.f, 10.f, 0.01f, false, "%.2f",
                     "How deep the lamps' shadows are: 1 as the lights give them, 0 none,\n2 twice as deep, up to 10", 0, lk_rect[0]);
        ch |= lx_num("Painted shading##lk_pa", &k.painted, 0.f, 1.f, 0.01f, false, "%.2f",
                     "How much of the room's painted light and shade stays under the new light:\n"
                     "0 - the lights alone, 1 - all of it (the depth, the metal's sheen)",
                     0, lk_rect[1]);
        ch |= lx_num("Smooth edges (°)##lk_sm", &k.smooth, 0.f, 90.f, 1.f, false, "%.0f",
                     "The light runs smoothly across the edges of polygons meeting at up to this angle,\n"
                     "flat neighbours' seams too (not where a wall stands on the edge):\n"
                     "0 - only flat neighbours (under 10°) smooth; 30-45 - round shapes smooth, sharp corners stay",
                     0, lk_rect[2]);
        float b = k.bounce >= 0.f ? k.bounce : dj.bounce;
        if (lx_num("Reflected light##lk_bo", &b, 0.f, 0.95f, 0.01f, false, "%.2f",
                   strfmt("How much light the walls and the floor pass on (%.2f - the game's own):\nless - darker shadows, more contrast",
                          dj.bounce),
                   0, lk_rect[3])) {
            ch = true;
            k.bounce = std::fabs(b - dj.bounce) < 0.005f ? -1.f : b;
        }
        ImGui::BeginDisabled(k.is_default());
        if (ImGui::Button("Reset##lk_rs")) {
            k = RoomLook();
            ch = true;
        }
        ImGui::EndDisabled();
        if (!lights_lit_ || lights_lit_mode_ != 0) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", "The view shows it with Lit, As in the game");
        }
        if (ch) {
            k.shadow = std::round(std::clamp(k.shadow, 0.f, 10.f) * 100.f) / 100.f;
            k.painted = std::round(std::clamp(k.painted, 0.f, 1.f) * 100.f) / 100.f;
            k.smooth = std::round(std::clamp(k.smooth, 0.f, 90.f));
            if (k.bounce >= 0.f) k.bounce = std::round(std::min(k.bounce, 0.95f) * 100.f) / 100.f;
            E.look = k;
        }
    }
    ImGui::PushTextWrapPos(0);
    if (!gok) ImGui::TextColored(warn, "%s", "This room has no lamp table: nothing goes into the game");
    for (const std::string& s : notes) ImGui::TextColored(warn, "%s", s.c_str());
    ImGui::PopTextWrapPos();
    // the list: a swatch of its color, its name, its kind
    const float fs = ImGui::GetFontSize();
    for (int i = 0; i < (int)V.size(); i++) {
        const RoomLight& l = V[(size_t)i];
        ImGui::PushID(i);
        float hc[3];
        lx_hue(l, hc);
        const ImVec4 sw = l.on ? ImVec4(hc[0], hc[1], hc[2], 1) : ImVec4(0.25f, 0.26f, 0.28f, 1);
        ImGui::ColorButton("##sw", sw, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoDragDrop, ImVec2(fs, fs));
        ImGui::SameLine();
        if (!l.on) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const std::string t = lx_title(V, i);
        const float kind_w = ImGui::CalcTextSize("directional, off").x + fs;
        if (ImGui::Selectable(t.c_str(), lights_is_picked(i), 0, ImVec2(std::max(fs * 4, ImGui::GetContentRegionAvail().x - kind_w), 0))) {
            lights_room_f_ = L.c.file;
            if (io.KeyCtrl) lights_toggle(i);   // (S37c) it joins the picked, or leaves them
            else if (io.KeyShift && lights_sel_ >= 0 && lights_sel_ < (int)V.size() && lights_sel_ != i) {   // all between (the arrows stay)
                lights_grp_.clear();
                for (int j = std::min(lights_sel_, i); j <= std::max(lights_sel_, i); j++) lights_grp_.push_back(j);
            } else {
                lights_grp_.clear();
                lights_sel_ = i;
            }
            if (manip_.busy()) manip_.reset();
        }
        if (ImGui::IsItemHovered()) lx_row_hov = i;
        if (!l.on) ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s", lx_type_short(l.type), l.on ? "" : ", off");
        ImGui::PopID();
    }
    if (V.empty()) ImGui::TextDisabled("%s", "None here");
    // add at the floor the view looks at
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Add");
    static const char* kAdd[4] = {"Point", "Spot", "Ambient", "Directional"};
    static const int kAddT[4] = {LT_POINT, LT_SPOT, LT_AMBIENT, LT_DIR};
    for (int t = 0; t < 4; t++) {
        ImGui::SameLine();
        if (ImGui::Button(kAdd[t])) {
            RoomAdd a;
            a.mid = true;
            room_add_mid(L, a);
            lights_add(L, kAddT[t], a.at);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A %s 2 m over the floor the view looks at (right click in the view: there)", lx_type_name(kAddT[t]));
    }
    ImGui::Separator();
    if (lights_grp_.size() >= 2) {   // (S37c) several picked: what they share
        lights_group_panel(L, lights_picked((int)V.size()));
        return;
    }
    if (lights_sel_ < 0) {
        ImGui::TextDisabled("%s", "Pick a light in the view or the list (Ctrl+click: several)");
        return;
    }
    RoomLight& l = V[(size_t)lights_sel_];
    if (!section_header((lx_title(V, lights_sel_) + "###lxpicked").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;
    ImGui::PushID("lxpicked");
    // the type
    int type = l.type;
    if (ImGui::Combo("Type", &type, "Point\0Ambient\0Directional\0Spot\0") && type != l.type) lx_set_type(l, type);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Point: light from its centre out to its range\nAmbient: no point - it lights all about the same, softly\n"
                                "Directional: parallel light from one side, as the sun\n"
                                "(a room with sky: the moon is Directional 1, or 2 when 1 is off)\n"
                                "Spot: a beam from where it is - a cone, or a rectangle as a monitor's light; from a point or a face");
    checkbox("On", &l.on);
    pos_field("Position", l.pos, "xyz", -32768, 32767,
              light_is_lamp(l.type) ? "Where it is" : "Where the view shows it (the game's table has no place: lights.json keeps it)");
    // the color (1 - the game's full) and how bright it is
    const float full = (float)lx_full(l);
    float col[3] = {l.col[0] / full, l.col[1] / full, l.col[2] / full};
    if (ImGui::ColorEdit3("Color", col, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
        for (int k = 0; k < 3; k++) l.col[k] = lx_clamp(std::lround(col[k] * full), 0, 255);
    static int bbase[3] = {0, 0, 0};   // the color at the brightness drag's start (its hue stays)
    float b = lx_bright(l);
    if (lx_num("Brightness", &b, 0.0f, 255.0f / full, 0.01f, false, "%.2f",
               l.type == LT_AMBIENT ? "1.00: the game's full ambient color" : "1.00: the game's full color; up to 1.99 brighter", 0,
               lx_rect[9]))
        lx_set_bright(l, bbase, b);
    if (!ImGui::IsItemActive()) memcpy(bbase, l.col, sizeof bbase);   // (the slider's or the box's: the group's)
    if (light_is_lamp(l.type)) pos_field("Range", &l.radius, "s", 1, LIGHT_REACH_MAX, "How far it lights");
    if (l.type == LT_DIR) {   // (S37i) all the way round, the number typed in too
        float yaw, down;
        lx_aim_deg(l, yaw, down);
        bool ch = lx_num("Turn (°)", &yaw, -180.0f, 180.0f, 1.0f, true, "%.1f", "Which way it shines, about the vertical");
        ch = lx_num("Down (°)", &down, -180.0f, 180.0f, 1.0f, true, "%.1f", "90: straight down, 0: level, -90: up; past 90 it turns over") || ch;
        if (ch) lx_set_aim(l, yaw, down);
    }
    if (l.type == LT_POINT) {   // the source: a sphere or a capsule (lights.json)
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Source");
        ImGui::SameLine();
        if (ImGui::RadioButton("Sphere", l.shape == 0)) l.shape = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("Capsule", l.shape == 1)) {
            l.shape = 1;
            if (l.length <= 0) l.length = 1000;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The size of the source: a sphere, or stretched as a capsule (lights.json keeps it).\n"
                                    "The game: the bigger the source, the softer its shadows' edges;\n"
                                    "a capsule stretches its shadows and highlights along it");
        pos_field("Size", &l.size, "s", 0, LIGHT_SPAN_MAX,   // (S37e) no stop at 5 m
                  l.shape == 1 ? "The capsule's radius (0: the mod's default, 130 mm)" : "The sphere's radius (0: the mod's default, 130 mm)");
        {   // its value and label on the screen (the probe types into it)
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
            lx_rect[3][0] = r0.x;
            lx_rect[3][1] = r0.y;
            lx_rect[3][2] = r1.x;
            lx_rect[3][3] = r1.y;
        }
        if (l.shape == 1) {
            pos_field("Length", &l.length, "s", 0, LIGHT_SPAN_MAX, "The capsule's length");   // (S37f) no stop at 20 m
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();         // (the probe types into it)
            lx_rect[5][0] = r0.x;
            lx_rect[5][1] = r0.y;
            lx_rect[5][2] = r1.x;
            lx_rect[5][3] = r1.y;
            lx_num("Turn (°)", &l.yaw, -180.0f, 180.0f, 1.0f, true, "%.1f", "Which way its axis lies, about the vertical");   // (S37i)
            lx_num("Tilt (°)", &l.pitch, -180.0f, 180.0f, 1.0f, true, "%.1f", "0: level, 90: its far end straight up");
        }
    }
    if (l.type == LT_SPOT) {   // 10.11.2026 (S36): its beam (lights.json; the game's table holds it as a point lamp)
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Beam");
        ImGui::SameLine();
        if (ImGui::RadioButton("Round", l.beam == 0)) l.beam = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("Rectangle", l.beam == 1) && l.beam != 1) {
            l.beam = 1;
            if (l.area[0] > 0 && l.area[1] <= 0) l.area[1] = l.area[0];
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "A cone, or a rectangle's beam - as the light of a monitor.\n"
                                    "lights.json keeps it; the game's table holds a spot as a point lamp");
        auto deg = [](const char* label, float* v, float lo, float hi, const char* tip) {   // (S37i) the number typed in too
            lx_num(label, v, lo, hi, 1.0f, false, "%.1f", tip);
        };
        if (!l.beam) deg("Angle (°)", &l.angle[0], 1, 89, "Half the cone: from its axis to its edge");
        else {
            deg("Width angle (°)", &l.angle[0], 1, 89, "Half the beam across its width: from its axis to its edge");
            deg("Height angle (°)", &l.angle[1], 1, 89, "Half the beam across its height");
        }
        deg("Soft edge (°)", &l.soft, 0, std::max(1.0f, l.beam ? std::max(l.angle[0], l.angle[1]) : l.angle[0]),
            "How far in from its edge the beam fades (0: a hard edge)");
        if (!l.beam) pos_field("Face", &l.area[0], "s", 0, LIGHT_SPAN_MAX, "The round face it shines from: its diameter (0: a point)");
        else pos_field("Face", l.area, "ss", 0, LIGHT_SPAN_MAX, "The face it shines from: its width, its height (0: a point)");
        // (S37i, the player: "turn the lamp about three axes, 360 degrees") about the room's X, Y, Z: none of them takes another's place
        float r[3];
        lx_rot(l, r);
        for (int k = 0; k < 3; k++)
            if (lx_num(kLxRotLabel[k], &r[k], -180.0f, 180.0f, 1.0f, true, "%.1f", kLxRotTip[k], kLxRotCol[k], lx_rect[6 + k]))
                lx_set_rot_k(l, k, r[k]);
    }
    if (ImGui::TreeNode("More")) {
        if (light_is_lamp(l.type)) {
            int s = l.strength;
            if (ImGui::DragInt("Strength", &s, 4.0f, 0, 65535)) l.strength = s;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The game's own number of the lamp (its record's +14)");
        } else if (l.type == LT_DIR) {
            float s = lx_len(l) / 4096.0f;
            if (ImGui::DragFloat("Strength", &s, 0.01f, 0.0f, 7.99f, "%.2f")) {
                float sh[3];
                lx_shine(l, sh);
                for (int k = 0; k < 3; k++) l.dir[k] = lx_clamp(std::lround(-sh[k] * s * 4096.0f), -32768, 32767);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The length of the game's vector (1.00 = 4096)");
        }
        if (light_is_lamp(l.type) && l.game >= 0)
            ImGui::TextDisabled("Record %d of the game's table (the script's Light %d)", l.game, l.game);
        else if (light_is_lamp(l.type))
            ImGui::TextDisabled("%s", "New: goes to the end of the game's table");
        else if (l.type == LT_AMBIENT)
            ImGui::TextDisabled("%s", "Adds to the room's ambient color");
        else
            ImGui::TextDisabled("%s", "One of the table's two directional lights");
        if (l.game >= 0 && !light_is_lamp(l.type)) ImGui::TextDisabled("Record %d stays in the table switched off", l.game);
        ImGui::TreePop();
    }
    if (ImGui::Button("Duplicate")) act_ask('D');
    ImGui::SameLine();
    if (ImGui::Button("Delete")) act_ask('X');
    ImGui::PopID();
}

// ---------------------------------------------------------------- several picked: the panel (10.11.2026, S37c)
// The player: "pick several lamps at once ... their shared parameters shown, and I set the same ones to several lamps at once".
// The fields all of them have (a type's own fields when all of them are of that type): the value when it is the same for all,
// else "mixed"; a value set goes to every one of them. Position: a drag moves them all by the same (the view's step every 4 px),
// a value typed puts them all there. Color: each by its own type's full; Brightness: each keeps its own hue
void App::lights_group_panel(Loaded& L, const std::vector<int>& G) {
    std::vector<RoomLight>& V = L.ed.lights;
    const int n = (int)G.size();
    memset(lx_rect, 0, sizeof lx_rect);
    if (n < 2) return;
    const int a = std::binary_search(G.begin(), G.end(), lights_sel_) ? lights_sel_ : G[0];   // the arrows' one: its values shown
    RoomLight& A = V[(size_t)a];
    const float sp = ImGui::GetStyle().ItemInnerSpacing.x;
    const bool open = section_header(strfmt("%d lights picked###lxgroup", n).c_str(), ImGuiTreeNodeFlags_DefaultOpen);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Ctrl+click a bulb or a row: pick it too, or take it\nShift+click a row: all between\nCtrl+A: all. Esc: none\n\n"
                                "A field shows the value when all of them have it, else \"mixed\";\na value set here goes to all of them");
    if (!open) return;
    ImGui::PushID("lxgroup");
    bool lamps = true, points = true, spots = true, dirs = true, caps = true;
    for (int i : G) {
        const RoomLight& l = V[(size_t)i];
        lamps = lamps && light_is_lamp(l.type);
        points = points && l.type == LT_POINT;
        spots = spots && l.type == LT_SPOT;
        dirs = dirs && l.type == LT_DIR;
        caps = caps && l.type == LT_POINT && l.shape == 1;
    }
    const std::string differ = "They differ: a value set here goes to all of them";
    auto tip_of = [&](bool same, const char* tip) {
        if (!ImGui::IsItemHovered() || ImGui::IsItemActive()) return;
        std::string t = tip ? tip : "";
        if (!same) t += (t.empty() ? "" : "\n") + differ;
        if (!t.empty()) ImGui::SetTooltip("%s", t.c_str());
    };
    // a number in metres all of them have (the game's mm; 'y': up positive) - typed: all of them to it; dragged by the view's step
    // every 4 px: onto its grid when they share it, else (off_ok) each by the same offset from where the press found it, or all
    // from the arrows' one's value
    auto mfield = [&](const char* id, char ax, ImU32 col, auto ref, int lo, int hi, bool off_ok, float w, const char* tip) {
        bool same = true;
        for (int i : G) same = same && ref(V[(size_t)i]) == ref(A);
        bool ch = false;
        ImGui::PushID(id);
        const ImGuiID iid = ImGui::GetID("##v");
        const bool typing = ImGui::TempInputIsActive(iid);
        const int off = off_ok && !typing && ImGui::GetActiveID() == iid && grp_drag_id_ == iid && !grp_drag_same_ ? grp_drag_off_ : 0;
        double m = off ? off / 1000.0 : pos_m(ref(A), ax);
        const bool dim = !same && !off && !typing;
        if (col) ImGui::SetNextItemColorMarker(col);
        ImGui::SetNextItemWidth(w);
        if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const bool typed = ImGui::DragScalar("##v", ImGuiDataType_Double, &m, 0.0f, nullptr, nullptr, same ? "%g" : off ? "%+g" : "mixed",
                                             ImGuiSliderFlags_NoRoundToFormat);
        if (dim) ImGui::PopStyleColor();
        if (typed && !off) {
            const int t = pos_mm(m, ax, lo, hi);
            for (int i : G)
                if (ref(V[(size_t)i]) != t) {
                    ref(V[(size_t)i]) = t;
                    ch = true;
                }
        }
        if (ImGui::IsItemActivated()) {
            grp_drag_id_ = iid;
            grp_drag_from_.clear();
            grp_drag_from_.push_back({a, ref(A)});   // the arrows' one first: "mixed" dragged goes on from its value
            for (int i : G)
                if (i != a) grp_drag_from_.push_back({i, ref(V[(size_t)i])});
            grp_drag_same_ = same || !off_ok;
            grp_drag_off_ = 0;
        }
        if (ImGui::IsItemActive() && grp_drag_id_ == iid && !ImGui::TempInputIsActive(iid) && ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
            !grp_drag_from_.empty()) {
            const int step = std::max(1, snap_move_);
            const int steps = (int)lroundf(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x / 4.0f);   // as pos_field
            if (!grp_drag_same_) grp_drag_off_ = steps * step;
            for (auto& r : grp_drag_from_) {
                if (r.first < 0 || r.first >= (int)V.size()) continue;
                int t;
                if (grp_drag_same_) {
                    const int d0 = ax == 'y' ? -grp_drag_from_[0].second : grp_drag_from_[0].second;   // as shown: up positive
                    const int d = steps ? (int)lroundf((float)(d0 + steps * step) / step) * step : d0;
                    t = std::clamp(ax == 'y' ? -d : d, lo, hi);
                } else
                    t = std::clamp(ax == 'y' ? r.second - grp_drag_off_ : r.second + grp_drag_off_, lo, hi);
                if (ref(V[(size_t)r.first]) != t) {
                    ref(V[(size_t)r.first]) = t;
                    ch = true;
                }
            }
        }
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
            ImGui::SetTooltip("%s\nDrag: steps of %g m. Double click: type%s", tip, std::max(1, snap_move_) / 1000.0,
                              same     ? ""
                              : off_ok ? "\nThey differ: a drag moves each by the same, a value typed puts all of them there"
                                       : "\nThey differ: a value set here goes to all of them");
        ImGui::PopID();
        return ch;
    };
    // one number in metres with its label after it (rect: where it is on the screen)
    auto mrow = [&](const char* label, auto ref, int lo, int hi, const char* tip, float* rect) {
        const std::string unit = std::string(label) + " (m)";
        const float w = std::min(ImGui::CalcItemWidth(), std::max(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit.c_str()).x - sp, 36.0f));
        mfield(label, 's', 0, ref, lo, hi, false, w, tip);
        if (rect) {
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
            rect[0] = r0.x;
            rect[1] = r0.y;
            rect[2] = r1.x;
            rect[3] = r1.y;
        }
        ImGui::SameLine(0, sp);
        ImGui::TextUnformatted(unit.c_str());
    };
    // a field's tip, and the note when they differ
    auto gtip = [&](bool same, const char* tip) {
        std::string t = tip ? tip : "";
        if (!same) t += (t.empty() ? "" : "\n") + differ;
        return t;
    };
    // degrees all of them have (S37i: the number typed in too; wrap - an angle all the way round)
    auto ffield = [&](const char* label, auto ref, float lo, float hi, bool wrap, const char* tip) {
        bool same = true;
        for (int i : G) {
            const float d = ref(V[(size_t)i]) - ref(A);
            same = same && std::fabs(wrap ? lx_wrap(d) : d) < 0.05f;
        }
        float v = ref(A);
        if (lx_num(label, &v, lo, hi, 1.0f, wrap, "%.1f", gtip(same, tip), 0, nullptr, !same))
            for (int i : G) ref(V[(size_t)i]) = v;
    };
    auto mixed_note = [&]() {
        ImGui::SameLine(0, sp);
        ImGui::TextDisabled("%s", "mixed");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", differ.c_str());
    };
    {   // the type
        static const char* kTypes[4] = {"Point", "Ambient", "Directional", "Spot"};
        bool same = true;
        for (int i : G) same = same && V[(size_t)i].type == A.type;
        const int t0 = std::clamp(A.type, 0, 3);
        if (ImGui::BeginCombo("Type", same ? kTypes[t0] : "mixed")) {
            for (int t = 0; t < 4; t++)
                if (ImGui::Selectable(kTypes[t], same && t0 == t))
                    for (int i : G) lx_set_type(V[(size_t)i], t);
            ImGui::EndCombo();
        }
        tip_of(same, "The type of all of them");
    }
    {   // on
        int on = 0;
        for (int i : G) on += V[(size_t)i].on ? 1 : 0;
        bool b = on == n;
        const bool mixed = on > 0 && on < n;
        if (mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
        const bool ch = checkbox("On", &b);
        if (mixed) ImGui::PopItemFlag();
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        lx_rect[0][0] = r0.x;
        lx_rect[0][1] = r0.y;
        lx_rect[0][2] = r1.x;
        lx_rect[0][3] = r1.y;
        if (ch)
            for (int i : G) V[(size_t)i].on = b;
        tip_of(!mixed, mixed ? "Some are on: a click switches all of them on" : nullptr);
    }
    {   // the place
        const char* unit = "Position (m)";
        const float wall = std::min(ImGui::CalcItemWidth(), std::max(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit).x - sp, 108.0f));
        static const char kAx[3] = {'x', 'y', 'z'};
        static const ImU32 kCol[3] = {IM_COL32(235, 70, 70, 255), IM_COL32(95, 215, 95, 255), IM_COL32(80, 140, 255, 255)};
        static const char* kTip[3] = {"X", "Height, up is plus", "Z"};
        ImGui::BeginGroup();
        for (int k = 0; k < 3; k++) {
            if (k) ImGui::SameLine(0, sp);
            mfield(kTip[k], kAx[k], kCol[k], [k](RoomLight& l) -> int& { return l.pos[k]; }, -32768, 32767, true, (wall - 2 * sp) / 3.0f, kTip[k]);
        }
        ImGui::SameLine(0, sp);
        ImGui::TextUnformatted(unit);
        ImGui::EndGroup();
    }
    {   // the colour (1 - the game's full of each one's type) and the brightness (each keeps its hue)
        bool same = true, amb = true;
        for (int i : G) {
            const RoomLight& l = V[(size_t)i];
            for (int k = 0; k < 3; k++) same = same && l.col[k] * lx_full(A) == A.col[k] * lx_full(l);
            amb = amb && l.type == LT_AMBIENT;
        }
        const float fa = (float)lx_full(A);
        float col[3] = {A.col[0] / fa, A.col[1] / fa, A.col[2] / fa};
        if (ImGui::ColorEdit3("Color", col, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
            for (int i : G) {
                RoomLight& l = V[(size_t)i];
                const float f = (float)lx_full(l);
                for (int k = 0; k < 3; k++) l.col[k] = lx_clamp(std::lround(col[k] * f), 0, 255);
            }
        if (!same) mixed_note();
        const float b0 = lx_bright(A);
        bool bsame = true;
        for (int i : G) bsame = bsame && std::fabs(lx_bright(V[(size_t)i]) - b0) < 0.004f;
        float b = b0;
        if (lx_num("Brightness", &b, 0.0f, amb ? 1.0f : 255.0f / 128.0f, 0.01f, false, "%.2f",
                   gtip(bsame, "1.00: the game's full colour; each keeps its own hue"), 0, nullptr, !bsame) &&
            lights_gb_.size() == G.size() * 3)
            for (size_t j = 0; j < G.size(); j++) lx_set_bright(V[(size_t)G[j]], &lights_gb_[j * 3], b);
        if (!ImGui::IsItemActive()) {   // each one's colour at the drag's (or the typing's) start
            lights_gb_.clear();
            for (int i : G) lights_gb_.insert(lights_gb_.end(), {V[(size_t)i].col[0], V[(size_t)i].col[1], V[(size_t)i].col[2]});
        }
    }
    if (lamps) mrow("Range", [](RoomLight& l) -> int& { return l.radius; }, 1, LIGHT_REACH_MAX, "How far they light", lx_rect[1]);
    if (dirs) {   // where they shine: each keeps the other angle
        float yaw0, down0;
        lx_aim_deg(A, yaw0, down0);
        bool sy = true, sd = true;
        for (int i : G) {
            float y, d;
            lx_aim_deg(V[(size_t)i], y, d);
            sy = sy && std::fabs(y - yaw0) < 0.05f;
            sd = sd && std::fabs(d - down0) < 0.05f;
        }
        float yaw = yaw0, down = down0;   // (S37i) all the way round, the number typed in too
        if (lx_num("Turn (°)", &yaw, -180.0f, 180.0f, 1.0f, true, "%.1f", gtip(sy, "Which way they shine, about the vertical"), 0, nullptr, !sy))
            for (int i : G) {
                float y, d;
                lx_aim_deg(V[(size_t)i], y, d);
                lx_set_aim(V[(size_t)i], yaw, d);
            }
        if (lx_num("Down (°)", &down, -180.0f, 180.0f, 1.0f, true, "%.1f", gtip(sd, "90: straight down, 0: level, -90: straight up"), 0,
                   nullptr, !sd))
            for (int i : G) {
                float y, d;
                lx_aim_deg(V[(size_t)i], y, d);
                lx_set_aim(V[(size_t)i], y, down);
            }
    }
    if (points) {   // the source: a sphere or a capsule (lights.json)
        int nc = 0;
        for (int i : G) nc += V[(size_t)i].shape == 1 ? 1 : 0;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Source");
        ImGui::SameLine();
        if (ImGui::RadioButton("Sphere", nc == 0))
            for (int i : G) V[(size_t)i].shape = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("Capsule", nc == n))
            for (int i : G) {
                V[(size_t)i].shape = 1;
                if (V[(size_t)i].length <= 0) V[(size_t)i].length = 1000;
            }
        if (nc > 0 && nc < n) mixed_note();
        mrow("Size", [](RoomLight& l) -> int& { return l.size; }, 0, LIGHT_SPAN_MAX, "The source's radius (0: the mod's default, 130 mm)",
             lx_rect[2]);   // (S37e) no stop at 5 m
        if (caps) {
            mrow("Length", [](RoomLight& l) -> int& { return l.length; }, 0, LIGHT_SPAN_MAX, "The capsules' length",
                 lx_rect[4]);   // (S37f) no stop at 20 m
            ffield("Turn (°)", [](RoomLight& l) -> float& { return l.yaw; }, -180.0f, 180.0f, true, "Which way their axes lie, about the vertical");
            ffield("Tilt (°)", [](RoomLight& l) -> float& { return l.pitch; }, -180.0f, 180.0f, true, "0: level, 90: the far end straight up");
        }
    }
    if (spots) {   // the beam (lights.json)
        int nr = 0;
        for (int i : G) nr += V[(size_t)i].beam == 1 ? 1 : 0;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Beam");
        ImGui::SameLine();
        if (ImGui::RadioButton("Round", nr == 0))
            for (int i : G) V[(size_t)i].beam = 0;
        ImGui::SameLine();
        if (ImGui::RadioButton("Rectangle", nr == n))
            for (int i : G) {
                RoomLight& l = V[(size_t)i];
                if (l.beam != 1 && l.area[0] > 0 && l.area[1] <= 0) l.area[1] = l.area[0];
                l.beam = 1;
            }
        if (nr > 0 && nr < n) mixed_note();
        auto a0 = [](RoomLight& l) -> float& { return l.angle[0]; };
        if (nr == n) {
            ffield("Width angle (°)", a0, 1.0f, 89.0f, false, "Half the beam across its width: from its axis to its edge");
            ffield("Height angle (°)", [](RoomLight& l) -> float& { return l.angle[1]; }, 1.0f, 89.0f, false, "Half the beam across its height");
        } else
            ffield("Angle (°)", a0, 1.0f, 89.0f, false,
                   nr ? "Half the beam: from its axis to its edge (a rectangle's: across its width)" : "Half the cone: from its axis to its edge");
        ffield("Soft edge (°)", [](RoomLight& l) -> float& { return l.soft; }, 0.0f, 89.0f, false, "How far in from its edge the beam fades (0: a hard edge)");
        if (nr == 0) mrow("Face", [](RoomLight& l) -> int& { return l.area[0]; }, 0, LIGHT_SPAN_MAX, "The round face it shines from: its diameter (0: a point)", nullptr);
        else if (nr == n) {
            mrow("Face width", [](RoomLight& l) -> int& { return l.area[0]; }, 0, LIGHT_SPAN_MAX, "The face it shines from: its width (0: a point)", nullptr);
            mrow("Face height", [](RoomLight& l) -> int& { return l.area[1]; }, 0, LIGHT_SPAN_MAX, "The face it shines from: its height", nullptr);
        }
        float r0[3];   // (S37i) the rotation about the room's X, Y, Z: a value set goes to all of them, each keeps its other two
        lx_rot(A, r0);
        for (int k = 0; k < 3; k++) {
            bool same = true;
            for (int i : G) {
                float r[3];
                lx_rot(V[(size_t)i], r);
                same = same && std::fabs(lx_wrap(r[k] - r0[k])) < 0.05f;
            }
            float v = r0[k];
            if (lx_num(kLxRotLabel[k], &v, -180.0f, 180.0f, 1.0f, true, "%.1f", gtip(same, kLxRotTip[k]), kLxRotCol[k],
                       k == 1 ? lx_rect[10] : nullptr, !same))
                for (int i : G) lx_set_rot_k(V[(size_t)i], k, v);
        }
    }
    if ((lamps || dirs) && ImGui::TreeNode("More")) {
        if (lamps) {
            bool same = true;
            for (int i : G) same = same && V[(size_t)i].strength == A.strength;
            int s = A.strength;
            if (ImGui::DragInt("Strength", &s, 4.0f, 0, 65535, same ? "%d" : "mixed"))
                for (int i : G) V[(size_t)i].strength = std::clamp(s, 0, 65535);
            tip_of(same, "The game's own number of the lamps (their records' +14)");
        } else {
            const float s0 = lx_len(A) / 4096.0f;
            bool same = true;
            for (int i : G) same = same && std::fabs(lx_len(V[(size_t)i]) / 4096.0f - s0) < 0.005f;
            float s = s0;
            if (ImGui::DragFloat("Strength", &s, 0.01f, 0.0f, 7.99f, same ? "%.2f" : "mixed"))
                for (int i : G) {
                    float sh[3];
                    lx_shine(V[(size_t)i], sh);
                    for (int k = 0; k < 3; k++) V[(size_t)i].dir[k] = lx_clamp(std::lround(-sh[k] * s * 4096.0f), -32768, 32767);
                }
            tip_of(same, "The length of the game's vector (1.00 = 4096)");
        }
        ImGui::TreePop();
    }
    if (ImGui::Button("Duplicate")) act_ask('D');
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "A copy of each, 0.5 m beside: the copies picked (Ctrl+D)");
    ImGui::SameLine();
    if (ImGui::Button(strfmt("Delete %d###lxgdel", n).c_str())) act_ask('X');
    ImGui::PopID();
}

// ---------------------------------------------------------------- the room's look (--look-probe <dir>, 12.11.2026, S38h)
// --select STxxx --item lights: Lit As in the game of the real RoomBake (only read) with each look of --look-set
// "shadow,painted,smooth,bounce;..." (bounce -1: the game's own), a shot through each view of --look-cams "0,2" (none: every
// view); look.txt - the bake's numbers, each shot's mean and spread of brightness in the view. (S38i) Then numbers typed into
// the look's boxes as the player types them (a click on the box, the number, Enter; 15 into Shadows - its 10), typed.png - the
// page with them. Nothing saved: the page's look goes back at the end
static RoomLook lk_parse(const std::string& s) {
    float v[4] = {1.f, 0.f, 0.f, -1.f};
    size_t p = 0;
    for (int q = 0; q < 4 && p <= s.size(); q++) {
        size_t e = s.find(',', p);
        if (e == std::string::npos) e = s.size();
        try {
            if (e > p) v[q] = std::stof(s.substr(p, e - p));
        } catch (...) {
        }
        p = e + 1;
    }
    RoomLook k;
    k.shadow = std::clamp(v[0], 0.f, 10.f);
    k.painted = std::clamp(v[1], 0.f, 1.f);
    k.smooth = std::clamp(v[2], 0.f, 90.f);
    k.bounce = v[3] >= 0.f ? std::min(v[3], 0.95f) : -1.f;
    return k;
}

// the map's light (brightness) in each texel of its polygons (-1 - no polygon's)
static void lk_lum(const RelightMap& M, std::vector<float>& y) {
    const size_t n = (size_t)M.W * (size_t)M.H;
    y.assign(n, -1.f);
    if (M.E.size() < n * 4u) return;
    for (size_t i = 0; i < n; i++) {
        const uint16_t* e = &M.E[i * 4u];
        if (e[3] == 0x3C00u) y[i] = 0.299f * relight_half(e[0]) + 0.587f * relight_half(e[1]) + 0.114f * relight_half(e[2]);
    }
}

// a polygon's light at a point (room mm) as the game's shader reads the map: its record of the table, bilinear in its patch
static float lk_at(const RelightMap& M, const std::vector<float>& y, int id, const float* x) {
    const float* t = &M.T[((size_t)(id / 256) * 1024u + (size_t)(id % 256) * 4u) * 4u];
    const float r[3] = {x[0] - t[0], x[1] - t[1], x[2] - t[2]};
    const float s = std::clamp(r[0] * t[4] + r[1] * t[5] + r[2] * t[6], 0.f, t[3]);
    const float u = std::clamp(r[0] * t[8] + r[1] * t[9] + r[2] * t[10], 0.f, std::fabs(t[15]));
    const float X = t[7] - 0.5f + s, Y = t[11] - 0.5f + u;
    const int x0 = std::clamp((int)X, 0, M.W - 1), y0 = std::clamp((int)Y, 0, M.H - 1);
    const int x1 = std::min(x0 + 1, M.W - 1), y1 = std::min(y0 + 1, M.H - 1);
    const float fx = std::clamp(X - (float)x0, 0.f, 1.f), fy = std::clamp(Y - (float)y0, 0.f, 1.f);
    auto g = [&](int a, int b) {
        const float v = y[(size_t)b * (size_t)M.W + (size_t)a];
        return v > 0.f ? v : 0.f;
    };
    return (g(x0, y0) * (1.f - fx) + g(x1, y0) * fx) * (1.f - fy) + (g(x0, y1) * (1.f - fx) + g(x1, y1) * fx) * fy;
}

// the seams: an edge two one-sided polygons of the map share (their corners within 1 mm), meeting under 5 degrees; the step -
// |a - b| / the larger (at least 0.05) of their light either side, the mean of 3 points along it; (S38j) the painted step - the same
// of the game's corner colours either side (-1: no colours)
struct LkSeam {
    float step = 0.f;
    float pstep = -1.f;
    int a = 0, b = 0;
    float mid[3] = {0.f, 0.f, 0.f}, dir[3] = {0.f, 0.f, 0.f}, n[3] = {0.f, 0.f, 0.f};
};
static void lk_seams(const RelightJob& J, const RelightMap& M, const std::vector<float>& y, std::vector<LkSeam>& out) {
    out.clear();
    if (M.W <= 0 || y.empty() || M.T.empty() || J.v12.size() < (size_t)M.tot * 12u || J.meta.size() < (size_t)M.tot) return;
    struct Ek {
        long long k0, k1;
        int id, a, b;
    };
    std::vector<Ek> K;
    auto key = [](const float* v) {
        const long long x = (long long)std::floor(v[0] + 0.5f) + 1048576, yy = (long long)std::floor(v[1] + 0.5f) + 1048576,
                        z = (long long)std::floor(v[2] + 0.5f) + 1048576;
        return ((x & 0x1FFFFF) << 42) | ((yy & 0x1FFFFF) << 21) | (z & 0x1FFFFF);
    };
    auto rec = [&](int id) { return &M.T[((size_t)(id / 256) * 1024u + (size_t)(id % 256) * 4u) * 4u]; };
    const int ring4[4] = {0, 1, 3, 2}, ring3[3] = {0, 1, 2};
    for (int id = 1; id <= M.tot && id / 256 < M.TH; id++) {
        const float* t = rec(id);
        if (!(t[3] >= 1.f) || t[15] < 0.f) continue;   // not in the map, or two-sided
        const float* v = &J.v12[(size_t)(id - 1) * 12u];
        const int nv = (J.meta[(size_t)(id - 1)] & 4) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        for (int e = 0; e < nv; e++) {
            const int a = rg[e], b = rg[(e + 1) % nv];
            const long long ka = key(v + a * 3), kb = key(v + b * 3);
            if (ka == kb) continue;
            K.push_back(Ek{std::min(ka, kb), std::max(ka, kb), id, a, b});
        }
    }
    std::sort(K.begin(), K.end(), [](const Ek& p, const Ek& q) { return p.k0 != q.k0 ? p.k0 < q.k0 : p.k1 < q.k1; });
    for (size_t s = 0; s < K.size();) {
        size_t e = s + 1;
        while (e < K.size() && K[e].k0 == K[s].k0 && K[e].k1 == K[s].k1) e++;
        for (size_t i = s; i < e; i++)
            for (size_t j = i + 1; j < e; j++) {
                const float *ta = rec(K[i].id), *tb = rec(K[j].id);
                if (ta[12] * tb[12] + ta[13] * tb[13] + ta[14] * tb[14] < 0.9962f) continue;
                const float* v = &J.v12[(size_t)(K[i].id - 1) * 12u];
                const float *p0 = v + K[i].a * 3, *p1 = v + K[i].b * 3;
                LkSeam z;
                float st = 0.f;
                for (int q = 1; q <= 3; q++) {
                    const float f = (float)q / 4.f;
                    const float x[3] = {p0[0] + (p1[0] - p0[0]) * f, p0[1] + (p1[1] - p0[1]) * f, p0[2] + (p1[2] - p0[2]) * f};
                    const float la = lk_at(M, y, K[i].id, x), lb = lk_at(M, y, K[j].id, x);
                    st += std::fabs(la - lb) / std::max(0.05f, std::max(la, lb));
                }
                z.step = st / 3.f;
                if (J.col.size() >= (size_t)M.tot * 12u) {   // (S38j) the game's painted step: its corner colours along the edge
                    auto pl = [&](int id, int vi) {
                        const uint8_t* c = &J.col[(size_t)(id - 1) * 12u + (size_t)vi * 3u];
                        return (0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]) / 128.f;
                    };
                    const float* w = &J.v12[(size_t)(K[j].id - 1) * 12u];
                    const bool same = key(w + K[j].a * 3) == key(p0);   // the other's corners in the same order along the edge
                    const int ja = same ? K[j].a : K[j].b, jb = same ? K[j].b : K[j].a;
                    float ps = 0.f;
                    for (int q = 1; q <= 3; q++) {
                        const float f = (float)q / 4.f;
                        const float pa = pl(K[i].id, K[i].a) * (1.f - f) + pl(K[i].id, K[i].b) * f;
                        const float pb = pl(K[j].id, ja) * (1.f - f) + pl(K[j].id, jb) * f;
                        ps += std::fabs(pa - pb) / std::max(0.05f, std::max(pa, pb));
                    }
                    z.pstep = ps / 3.f;
                }
                z.a = K[i].id;
                z.b = K[j].id;
                for (int c = 0; c < 3; c++) {
                    z.mid[c] = (p0[c] + p1[c]) * 0.5f;
                    z.dir[c] = p1[c] - p0[c];
                    z.n[c] = ta[12 + c];
                }
                out.push_back(z);
            }
        s = e;
    }
}

// this look's map against the first look's: the share of texels changed (by more than 1%), darker or brighter by more than
// 10%, the changed ones' ratio (this / the first) at 5, 25, 50, 75, 95%
static std::string lk_cmp(const std::vector<float>& y, const std::vector<float>& y0) {
    if (y.size() != y0.size() || y.empty()) return "  vs look 0: a map of another size";
    std::vector<float> r;
    size_t n = 0, dk = 0, br = 0;
    for (size_t i = 0; i < y.size(); i++) {
        if (y[i] < 0.f || y0[i] < 0.f) continue;
        n++;
        const float q = (y[i] + 1e-3f) / (y0[i] + 1e-3f);
        if (std::fabs(q - 1.f) <= 0.01f) continue;
        r.push_back(q);
        if (q < 0.9f) dk++;
        if (q > 1.1f) br++;
    }
    if (!n) return "  vs look 0: no texels";
    std::string s = strfmt("  vs look 0: %.1f%% of %d texels changed, %.1f%% darker by more than 10%%, %.1f%% brighter by more than 10%%",
                           100.0 * (double)r.size() / (double)n, (int)n, 100.0 * (double)dk / (double)n, 100.0 * (double)br / (double)n);
    if (!r.empty()) {
        std::sort(r.begin(), r.end());
        auto at = [&](double f) { return r[std::min(r.size() - 1, (size_t)(f * (double)(r.size() - 1) + 0.5))]; };
        s += strfmt("; the changed: x%.3f x%.3f x%.3f x%.3f x%.3f (5 25 50 75 95%%)", at(0.05), at(0.25), at(0.5), at(0.75), at(0.95));
    }
    return s;
}

void App::look_probes(Loaded& L) {
    if (look_probe_.empty() || look_probe_n_ < 0) return;
    const int n = ++look_probe_n_;
    RoomEdit& E = L.ed;
    static std::string rep;
    static std::vector<RoomLook> looks;
    static std::vector<int> cams;
    static std::vector<float> y0;        // look 0's map (the others are measured against it)
    static std::vector<LkSeam> track;    // the floor's worst seams of look 0 (each look: their steps, shots over 2 of them)
    static int li = 0, ci = 0, step = 0, wait = 0, vset = 0;
    static int ti = 0, tf = 0;           // (S38i) the typed number, its feed's frame
    static double t0 = 0;
    const fs::path out = u8path(look_probe_);
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    auto line = [&](const std::string& s) { rep += s + "\n"; };
    auto look_s = [](const RoomLook& k) {
        return strfmt("shadows x%.2f, painted %.2f, smooth %.0f deg, reflected ", k.shadow, k.painted, k.smooth) +
               (k.bounce >= 0.f ? strfmt("%.2f", k.bounce) : std::string("the game's own"));
    };
    if (n == 1) {
        rep.clear();
        looks.clear();
        cams.clear();
        y0.clear();
        track.clear();
        li = ci = step = vset = 0;
        ti = tf = 0;
        std::error_code ec;
        fs::create_directories(out, ec);
        const std::string s = look_set_.empty() ? std::string("1,0,0,-1") : look_set_;
        for (size_t p = 0; p <= s.size();) {
            size_t q = s.find(';', p);
            if (q == std::string::npos) q = s.size();
            if (q > p) looks.push_back(lk_parse(s.substr(p, q - p)));
            p = q + 1;
        }
        lights_lit_ = true;
        lights_lit_mode_ = 0;
        line("look probe (S38h): " + stem + ", RoomBake " + path_u8(bake_dir()) + strfmt(", %d look(s)", (int)looks.size()));
        line("the page's own look: " + look_s(E.look) + " (the game's without the mod's file: " + look_s(E.look_orig) + ")");
        wait = 5;
        return;
    }
    if (wait > 0) {
        wait--;
        return;
    }
    const std::vector<GameCam>& views = game_cams(L.c);
    if (!vset) {   // the views, once
        vset = 1;
        if (!look_cams_.empty()) {
            for (size_t p = 0; p <= look_cams_.size();) {
                size_t q = look_cams_.find(',', p);
                if (q == std::string::npos) q = look_cams_.size();
                try {
                    if (q > p) {
                        const int i = std::stoi(look_cams_.substr(p, q - p));
                        if (i >= 0 && i < (int)views.size() && views[(size_t)i].ok) cams.push_back(i);
                    }
                } catch (...) {
                }
                p = q + 1;
            }
        } else
            for (int i = 0; i < (int)views.size(); i++)
                if (views[(size_t)i].ok) cams.push_back(i);
        std::string cs;
        for (int i : cams) cs += strfmt(" %d (camera %d)", i, views[(size_t)i].num);
        line(strfmt("views: %d of %d:", (int)cams.size(), (int)views.size()) + cs);
        line(strfmt("the view's rectangle in the shots: x %.0f, y %.0f, %.0f x %.0f", lx_view[0], lx_view[1], lx_view[2], lx_view[3]));
    }
    switch (step) {
    case 0:   // the next look into the page
        if (li >= (int)looks.size()) {
            step = 9;
            break;
        }
        E.look = looks[(size_t)li];
        t0 = ImGui::GetTime();
        step = 1;
        wait = 3;
        break;
    case 1: {   // its bake
        const int src = lights_game_src(L);   // 0: the painted light, nothing baked
        const bool ready = gb_ && gb_->done.load() && gb_mapsig_ == gb_->sig && gb_->sig == gb_want_ && gb_view_gen_ == view_gen_;
        const double secs = ImGui::GetTime() - t0;
        if (((src && !ready) || secs < 0.6) && secs < 300.0) {
            wait = 5;
            break;
        }
        line(strfmt("look %d: ", li) + look_s(E.look) + strfmt(" - after %.1f s: ", secs) + gb_status_);
        if (!src)
            line("  no light file to bake: the painted light");
        else if (ready && gb_->ok) {
            const RelightMap& M = gb_map_;
            line(strfmt("  the map: %d polygons, %dx%d, %d bounce(s) of %d rays, tone %d (%d from the file), baked with shadows x%.2f, "
                        "painted %.2f, smooth %.0f deg (%d edges stitched), the tone across the corners of %d polygons, %.0f ms "
                        "(bounces %.0f ms)",
                        M.tot, M.W, M.H, M.bounces, M.rays, M.ntint, M.ntintFile, M.shadow, M.painted, M.smooth, M.nstitch, M.ntonev,
                        M.ms, M.msBounce));
            RelightMap Mx = M;   // the numbers, and the arrays the view's light took
            Mx.E = gb_light_.E;
            Mx.T = gb_light_.T;
            std::vector<float> y;
            std::vector<LkSeam> S;
            lk_lum(Mx, y);
            lk_seams(gb_model_, Mx, y, S);
            double sm = 0;
            int s10 = 0, s25 = 0;
            for (const LkSeam& z : S) {
                sm += z.step;
                s10 += z.step > 0.1f;
                s25 += z.step > 0.25f;
            }
            line(strfmt("  seams (shared edges under 5 deg): %d, the light's step mean %.3f, over 10%%: %d, over 25%%: %d", (int)S.size(),
                        S.empty() ? 0.0 : sm / (double)S.size(), s10, s25));
            {   // (S38j) the checker: the seams the game paints smooth, our step there
                double pm = 0;
                int pn = 0, p10 = 0, p25 = 0;
                for (const LkSeam& z : S)
                    if (z.pstep >= 0.f && z.pstep < 0.05f) {
                        pn++;
                        pm += z.step;
                        p10 += z.step > 0.1f;
                        p25 += z.step > 0.25f;
                    }
                line(strfmt("  painted smooth by the game (its step under 5%%): %d seams, ours there: step mean %.3f, over 10%%: %d, "
                            "over 25%%: %d", pn, pn ? pm / (double)pn : 0.0, p10, p25));
            }
            if (li == 0) {
                y0 = y;
                for (const LkSeam& z : S)   // the floors' (Y down) the game paints smooth (S38j: a black pit by a lit floor is its own)
                    if (z.n[1] < -0.7f && (z.pstep < 0.f || z.pstep < 0.05f)) track.push_back(z);
                std::sort(track.begin(), track.end(), [](const LkSeam& p, const LkSeam& q) { return p.step > q.step; });
                if (track.size() > 5) track.resize(5);
                for (size_t i = 0; i < track.size(); i++)
                    line(strfmt("  the floor's seam %d (the game smooth there): polygons %d and %d, step %.3f, the middle %.0f %.0f %.0f",
                                (int)i, track[i].a, track[i].b, track[i].step, track[i].mid[0], track[i].mid[1], track[i].mid[2]));
            } else {
                line(lk_cmp(y, y0));
                std::string ts;
                for (const LkSeam& t : track) {
                    float st = -1.f;
                    for (const LkSeam& z : S)
                        if ((z.a == t.a && z.b == t.b) || (z.a == t.b && z.b == t.a)) {
                            st = z.step;
                            break;
                        }
                    ts += strfmt(" %.3f", st);
                }
                if (!track.empty()) line("  the floor's seams 0-" + std::to_string(track.size() - 1) + ":" + ts);
            }
        } else
            line("  FAIL no map");
        ci = 0;
        step = 2;
        break;
    }
    case 2: {   // through the next view, then over the floor's 2 worst seams of look 0
        const int nf = (int)std::min<size_t>(2, track.size());
        if (ci >= (int)cams.size() + nf) {
            li++;
            step = 0;
            break;
        }
        if (ci < (int)cams.size())
            game_cam_look(views[(size_t)cams[(size_t)ci]]);
        else {
            const LkSeam& z = track[(size_t)(ci - (int)cams.size())];
            float px = z.dir[2], pz = -z.dir[0];
            const float l = std::sqrt(px * px + pz * pz);
            if (l > 1e-3f) {
                px /= l;
                pz /= l;
            } else {
                px = 1.f;
                pz = 0.f;
            }
            const float eye[3] = {z.mid[0] + px * 1800.f, z.mid[1] - 2200.f, z.mid[2] + pz * 1800.f};
            v3d_.look_from(eye, z.mid);
        }
        step = 3;
        wait = 5;
        break;
    }
    case 3: {   // its shot, the view's brightness
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        double s = 0, s2 = 0;
        if (v3d_.read_rgba(px, w, h) && !px.empty()) {
            for (uint32_t p : px) {
                const double y = 0.299 * (p & 255) + 0.587 * ((p >> 8) & 255) + 0.114 * ((p >> 16) & 255);
                s += y;
                s2 += y * y;
            }
            s /= (double)px.size();
            s2 = std::sqrt(std::max(0.0, s2 / (double)px.size() - s * s));
        }
        const bool isv = ci < (int)cams.size();
        const int vi = isv ? cams[(size_t)ci] : ci - (int)cams.size();
        const std::string f = isv ? strfmt("look%d_view%02d.png", li, vi) : strfmt("look%d_seam%d.png", li, vi);
        snap_path = path_u8(out / f);
        if (isv)
            line(strfmt("  %s: camera %d, the view's brightness: mean %.1f, spread %.1f", f.c_str(), views[(size_t)vi].num, s, s2));
        else
            line(strfmt("  %s: over the floor's seam %d, the view's brightness: mean %.1f, spread %.1f", f.c_str(), vi, s, s2));
        ci++;
        step = 2;
        wait = 2;
        break;
    }
    case 9:   // (S38i) the numbers typed into the boxes: from the look as it is with no "look"
        E.look = RoomLook();
        line("typed (S38i): from " + look_s(E.look));
        ti = tf = 0;
        step = 10;
        wait = 4;
        break;
    case 10: {   // a click on the box, the number, Enter, the mouse away - ImGui's own input, a step a frame
        static const char* const kTxt[5] = {"2.5", "0.75", "45", "0.3", "15"};
        static const int kBox[5] = {0, 1, 2, 3, 0};
        ImGuiIO& io = ImGui::GetIO();
        const ImVec2 ds = io.DisplaySize;
        const float* r = lk_rect[kBox[ti]];
        if (++tf == 1 && (r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[2] > ds.x)) {
            line(strfmt("  FAIL box %d is not on the screen (at %.0f %.0f .. %.0f %.0f)", kBox[ti], r[0], r[1], r[2], r[3]));
            step = 12;
            break;
        }
        if (tf <= 7) io.AddMousePosEvent((r[0] + r[2]) * 0.5f, (r[1] + r[3]) * 0.5f);
        if (tf == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (tf == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (tf == 4) io.AddInputCharactersUTF8(kTxt[ti]);
        if (tf == 5) io.AddKeyEvent(ImGuiKey_Enter, true);
        if (tf == 6) io.AddKeyEvent(ImGuiKey_Enter, false);
        if (tf == 8) {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            step = 11;
            wait = 2;
        }
        break;
    }
    case 11: {   // what the page's look took
        static const char* const kTxt[5] = {"2.5", "0.75", "45", "0.3", "15"};
        static const int kBox[5] = {0, 1, 2, 3, 0};
        static const float kWant[5] = {2.5f, 0.75f, 45.f, 0.3f, 10.f};
        static const char* const kName[4] = {"Shadows", "Painted shading", "Smooth edges", "Reflected light"};
        const int bx = kBox[ti];
        const float got = bx == 0 ? E.look.shadow : bx == 1 ? E.look.painted : bx == 2 ? E.look.smooth : E.look.bounce;
        line(strfmt("  %s\"%s\" typed into %s: %.2f (wanted %.2f)", std::fabs(got - kWant[ti]) < 1e-4f ? "" : "FAIL ", kTxt[ti],
                    kName[bx], got, kWant[ti]));
        tf = 0;
        step = ++ti < 5 ? 10 : 12;
        wait = 2;
        break;
    }
    case 12:   // the page with them
        line("  the look now: " + look_s(E.look) + "; typed.png - the page");
        snap_path = path_u8(out / "typed.png");
        step = 20;
        wait = 3;
        break;
    default:   // done: the page's look as it was
        E.look = E.look_orig;
        line("done: the page's look back - " + look_s(E.look));
        write_text(out / "look.txt", rep);
        look_probe_n_ = -1;
        break;
    }
}

// ---------------------------------------------------------------- checks (--lights-probe <dir>, --select ST --item lights)
// (S37i, the probe's checks) a spot's rotation's frame worked out on its own: the view's (Y up) Z (the way it shines), X (its
// width) and -Y (its height) turned by Rx, then Rz, then Ry, given in the game's axes (Y down); rows d, u, v
static void lx_probe_rot_axes(const float r[3], float f[3][3]) {
    const double k = 3.14159265358979323846 / 180.0;
    double b[3][3] = {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}};
    for (auto& p : b) {
        double c = std::cos(r[0] * k), s = std::sin(r[0] * k), x = p[0], y = p[1], z = p[2];
        p[1] = c * y - s * z;   // about X
        p[2] = s * y + c * z;
        c = std::cos(r[2] * k), s = std::sin(r[2] * k), x = p[0], y = p[1];
        p[0] = c * x - s * y;   // about Z
        p[1] = s * x + c * y;
        c = std::cos(r[1] * k), s = std::sin(r[1] * k), x = p[0], z = p[2];
        p[0] = c * x + s * z;   // about Y
        p[2] = -s * x + c * z;
    }
    for (int i = 0; i < 3; i++) {
        f[i][0] = (float)b[i][0];
        f[i][1] = (float)-b[i][1];
        f[i][2] = (float)b[i][2];
    }
}

// how far two frames are apart (their biggest difference)
static float lx_probe_apart(const float a[3][3], const float b[3][3]) {
    float m = 0;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) m = std::max(m, std::fabs(a[i][k] - b[i][k]));
    return m;
}

// the axis of a small turn from frame a to frame b (unit)
static void lx_probe_spin(const float a[3][3], const float b[3][3], double w[3]) {
    double R[3][3] = {};
    for (int i = 0; i < 3; i++)
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) R[r][c] += (double)b[i][r] * a[i][c];
    w[0] = (R[2][1] - R[1][2]) * 0.5;
    w[1] = (R[0][2] - R[2][0]) * 0.5;
    w[2] = (R[1][0] - R[0][1]) * 0.5;
    const double n = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    if (n > 0)
        for (int k = 0; k < 3; k++) w[k] /= n;
}

void App::lights_probes(Loaded& L) {
    if (lights_probe_.empty() || lights_probe_n_ < 0) return;
    const int n = ++lights_probe_n_;
    RoomEdit& E = L.ed;
    std::vector<RoomLight>& V = E.lights;
    static std::string rep;
    static int step = 0, wait = 0, first = 0;
    static std::vector<RoomLight> before;
    static float yaw0 = 0, pitch0 = 0, len0 = 0;   // (S36) the view's angles and the arrows' length before the level look
    static double lit_mean = -1;                    // (S36) the lit picture's mean brightness
    static std::vector<uint32_t> ts_px;             // (S36) the picture with the backs of the game's texture rule
    static std::vector<uint32_t> sp_px;             // (S36) the view lit by a round spot alone
    static double sp_mean = 0;
    static int ts_w = 0, ts_h = 0;
    // (S37c) several picked: the lights before, the three picked, ImGui's own input (1 a click on the panel's On, 2 "6.5" typed
    // into its Range, 3 a picked bulb dragged in the view; S37e: 4 "45" typed into its Size, 5 into the picked one's Size; S37f: 6
    // into its Length, 7 into the picked one's Length; S37i: 8..10 feed_txt typed into the picked spot's Rotate X, Y, Z boxes, 11
    // into the picked one's Brightness box, 12 into the group's Rotate Y box - a plain click) and what it pressed
    static std::vector<RoomLight> g_before, g_pre, g_moved;
    static int gi[3] = {-1, -1, -1}, feed = 0, feed_at = 0, feed_bulb = -1, feed_handle = 0, g_act = -1;
    static float feed_xy[2] = {0, 0};
    static std::string feed_txt;
    static int rot_i = 0, spot2 = -1;   // (S37i) the box typed into next; the second spot of the group
    static float cap_eye[3] = {}, cap_tgt[3] = {};   // (S37f) the view before it looked at a capsule's end
    static bool cap_view = false;
    static fs::path gm_mine;                         // (S37j) the probe's RoomBake while As in the game reads the real one
    static fs::path gm_aside;                        // (S116) the mod's bake of the room set aside meanwhile
    static double gm_t0 = 0;                         // (S37j) when its bake was asked for
    static int gm_pass = 0;                          // (S37j) 0 - the RoomBake's light file, 1 - --lights-game-mod's as the mod's
    auto mean_px = [&]() {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        double s = 0;
        if (!v3d_.read_rgba(px, w, h) || px.empty()) return -1.0;
        for (uint32_t p : px) s += ((p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255)) / 3.0;
        return s / (double)px.size();
    };
    auto line = [&](const std::string& s) { rep += s + "\n"; };
    auto ok = [&](bool c, const std::string& s) { line((c ? "ok   " : "FAIL ") + s); };
    const fs::path out = u8path(lights_probe_);
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    const bool gok = lights_parse(L.c.room.lights, g, cen);
    if (n == 1) {
        rep.clear();
        step = wait = 0;
        std::error_code ec;
        fs::create_directories(out, ec);
        line("lights probe (S32): " + stem);
        {   // (S36) the probe's own RoomBake (--lights-probe sets it): nothing left of an earlier run. 09.12.2026 (S116): a public
            // studio's Bake lights writes into the mod's bake (--mods: the probe's temporary mods folder, made empty by its script);
            // only the probe's own files are taken away here (this probe has a RoomBake: his studio's way, its RoomBake written)
            const std::string st = room_st(stem);
            bool gone = false;
            if (!bake_over_.empty() && !st.empty()) {
                const fs::path rb = bake_over_ / "lights" / u8path("ST" + st + ".json");
                if (fs::exists(rb, ec)) gone = fs::remove(rb, ec) || gone;
                const fs::path pb = mods_named_ ? fs::path() : lights_bake_file(L, true);
                if (!pb.empty() && fs::exists(pb, ec)) gone = fs::remove(pb, ec) || gone;
            }
            if (gone) lights_load(L);
            line("RoomBake: " + path_u8(bake_dir()) + (bakes_in_mod() ? ", the mod's rooms: " + path_u8(mod_rooms_dir()) : std::string()));   // (S118)
        }
        ok(gok, strfmt("the table: %d bytes, set 1 %d, set 2 %d, flags %02X, ambient %d %d %d", (int)L.c.room.lights.size(), g.n1, g.n2,
                       gok ? g.sec[6] : 0, gok ? g.sec[8] : 0, gok ? g.sec[9] : 0, gok ? g.sec[10] : 0));
        for (int i = 0; i < (int)g.list.size(); i++) {
            const RoomLight& l = g.list[(size_t)i];
            line(strfmt("  %s: %s%s at %s, color %d %d %d, range %d, strength %d, dir %d %d %d", lx_title(g.list, i).c_str(), lx_type_short(l.type),
                        l.on ? "" : " (off)", pos_text(l.pos, "xyz").c_str(), l.col[0], l.col[1], l.col[2], l.radius, l.strength, l.dir[0],
                        l.dir[1], l.dir[2]));
        }
        line(strfmt("shown: %d (from lights.json: %s)", (int)V.size(), V == E.lights_orig ? "no" : "yes"));
        if (!gok) {
            step = 20;
            return;
        }
        ok(lights_build(g, g.list) == g.sec, "the table made from its own list: the same bytes");
        {
            std::vector<RoomLight> back;
            std::string err;
            const bool r = lights_from_json(json::parse(lights_json(stem, g.list).dump(1)), back, err);
            ok(r && back == g.list, "lights.json and back: the same list" + (err.empty() ? std::string() : " (" + err + ")"));
        }
        first = -1;
        for (int i = 0; i < (int)g.list.size() && first < 0; i++)
            if (g.list[(size_t)i].type == LT_POINT && g.list[(size_t)i].game >= 0) first = i;
        auto diffs = [&](const Bytes& a, const Bytes& b, size_t lo, size_t hi) {   // the bytes that differ, all in lo..hi
            int d = 0;
            bool in = true;
            for (size_t k = 0; k < std::min(a.size(), b.size()); k++)
                if (a[k] != b[k]) {
                    d++;
                    in = in && k >= lo && k < hi;
                }
            return in ? d : -d;
        };
        if (first >= 0) {
            const RoomLight& f = g.list[(size_t)first];
            const size_t o = 36 + 20 * (size_t)f.game;
            std::vector<RoomLight> m = g.list;
            m[(size_t)first].pos[0] += 100;
            int d = diffs(g.sec, lights_build(g, m), o + 4, o + 6);
            ok(d >= 1, strfmt("%s moved 0.1 m: %d byte(s) of its place, nothing else", lx_title(g.list, first).c_str(), d));
            ok(lights_change_name(g.list, m) == "Move " + lx_title(g.list, first), "its step: \"" + lights_change_name(g.list, m) + "\"");
            m = g.list;
            int base[3];
            memcpy(base, f.col, sizeof base);
            lx_set_bright(m[(size_t)first], base, lx_bright(f) * 0.5f);
            d = diffs(g.sec, lights_build(g, m), o, o + 3);
            ok(d >= 1 && lights_change_name(g.list, m) == "Brightness of " + lx_title(g.list, first),
               strfmt("its brightness halved: %d byte(s) of its color, the step \"%s\"", d, lights_change_name(g.list, m).c_str()));
            m = g.list;
            m[(size_t)first].radius = 7777;
            d = diffs(g.sec, lights_build(g, m), o + 10, o + 12);
            ok(d >= 1 && lights_change_name(g.list, m) == "Range of " + lx_title(g.list, first), strfmt("its range 7.777 m: %d byte(s) of +10", d));
            m = g.list;
            lx_set_type(m[(size_t)first], LT_AMBIENT);
            const Bytes c = lights_build(g, m);
            bool amb = true;
            for (int k = 0; k < 3; k++) amb = amb && c[8 + (size_t)k] == std::min(255, g.sec[8 + (size_t)k] + (f.on ? f.col[k] : 0));
            ok(c[o + 3] == 0 && amb, strfmt("made ambient: its record off (%02X), its color added to the ambient (%d %d %d)", c[o + 3], c[8], c[9], c[10]));
        }
        {
            std::vector<RoomLight> m = g.list;
            RoomLight p;
            p.type = LT_POINT;
            p.game = LG_NEW;
            m.push_back(p);
            std::vector<std::string> notes;
            const Bytes c = lights_build(g, m, &notes);
            if (g.n1 + g.n2 < LIGHTS_MAX)
                ok(c.size() == g.sec.size() + 20 && le16(&c[2]) == g.n2 + 1 && c[c.size() - 20 + 3] == 0x41,
                   strfmt("a new point light: the table %d -> %d bytes, set 2 %d -> %d, on byte %02X", (int)g.sec.size(), (int)c.size(), g.n2,
                          (int)le16(&c[2]), c[c.size() - 17]));
            else
                ok(c.size() == g.sec.size() && !notes.empty(), "a new point light over 32: the table stays, said: " + (notes.empty() ? std::string("-") : notes[0]));
            m = g.list;
            RoomLight dl;
            dl.type = LT_DIR;
            dl.game = LG_NEW;
            lx_set_aim(dl, 30, 60);
            m.push_back(dl);
            notes.clear();
            const Bytes e = lights_build(g, m, &notes);
            int dirs = 0;
            for (const RoomLight& l : g.list) dirs += l.type == LT_DIR ? 1 : 0;
            if (dirs < 2) {   // (S36) an off directional is not in the list: its place takes a new one
                const int slot = (g.sec[6] & 1) ? 1 : 0;
                ok((e[6] >> slot) & 1, strfmt("a new directional light: slot %d of the table on (flags %02X)", slot + 1, e[6]));
            } else
                ok(!notes.empty(), "a third directional light: said (" + (notes.empty() ? std::string("-") : notes[0]) + ")");
        }
        {   // 10.11.2026 (S36): a spot - a lamp of the table; its beam in lights.json only
            std::vector<RoomLight> m = g.list;
            RoomLight sp;
            sp.type = LT_SPOT;
            sp.game = LG_NEW;
            sp.pos[1] = -2000;   // 2 m over the floor's 0, shining down
            sp.pitch = -90;
            m.push_back(sp);
            std::vector<int> from;
            const Bytes c = lights_build(g, m, nullptr, &from);
            if (g.n1 + g.n2 < LIGHTS_MAX)
                ok(c.size() == g.sec.size() + 20 && !from.empty() && from.back() == (int)m.size() - 1 && c[c.size() - 20 + 3] == 0x41,
                   strfmt("a new spot: a lamp at the table's end (%d -> %d bytes, its record from the list's %d)", (int)g.sec.size(), (int)c.size(),
                          from.empty() ? -1 : from.back()));
            RoomLight q = sp;   // a rectangle from a face, turned
            q.beam = 1;
            q.angle[0] = 40;
            q.angle[1] = 25;
            q.soft = 6;
            q.area[0] = 600;
            q.area[1] = 350;
            RoomLight q2 = q;
            q2.roll = 90;
            q2.yaw = 15;
            m.push_back(q);
            m.push_back(q2);
            std::vector<RoomLight> back;
            std::string err;
            const bool rj = lights_from_json(json::parse(lights_json(stem, m).dump(1)), back, err);
            ok(rj && back == m && light_studio_only(sp), "spots in lights.json and back: the same (round; a rectangle from a face; one turned)" +
                                                           (err.empty() ? std::string() : " (" + err + ")"));
            q2.yaw = 0;
            auto at = [&](const RoomLight& l, float x, float z) {
                const float p[3] = {x, 0, z};
                return light_spot_at(l, p);
            };
            const float tn = kPi / 180.0f, up[3] = {0, -3000, 0};
            const float f[5] = {at(sp, 0, 0), at(sp, 2000 * std::tan(24 * tn), 0), at(sp, 2000 * std::tan(27.5f * tn), 0),
                                at(sp, 2000 * std::tan(31 * tn), 0), light_spot_at(sp, up)};
            ok(f[0] == 1 && f[1] == 1 && f[2] > 0.2f && f[2] < 0.8f && f[3] == 0 && f[4] == 0,
               strfmt("its beam, 2 m up shining down, 30 degrees, soft 5: under it %.2f, at 24 degrees %.2f, 27.5 %.2f, 31 %.2f, over it %.2f", f[0], f[1],
                      f[2], f[3], f[4]));
            const float h[6] = {at(q, 1500, 0), at(q, 0, 800), at(q, 0, 1200), at(q, 2100, 0), at(q2, 0, 1500), at(q2, 1200, 0)};
            ok(h[0] == 1 && h[1] == 1 && h[2] == 0 && h[3] == 0 && h[4] == 1 && h[5] == 0,
               strfmt("a rectangle 0.6 x 0.35 m, 40 x 25 degrees, 2 m down: across its width 1.5 m %.0f, 2.1 m %.0f; its height 0.8 m %.0f, "
                      "1.2 m %.0f; rolled 90: 1.5 m along Z %.0f, 1.2 m along X %.0f", h[0], h[3], h[1], h[2], h[4], h[5]));
            RoomLight big = q;   // (S37d) a face past the 5 m the field stopped at and the 20 m the read held it to
            big.area[0] = 30000;
            big.area[1] = 12000;
            std::vector<RoomLight> mb = {big}, bb;
            std::string eb;
            const bool rb = lights_from_json(json::parse(lights_json(stem, mb).dump(1)), bb, eb) && bb.size() == 1;
            const int bw = rb ? bb[0].area[0] : -1, bh = rb ? bb[0].area[1] : -1;
            const float hb[3] = {at(big, 14000, 0), at(big, 0, 5500), at(big, 17000, 0)};
            ok(bw == 30000 && bh == 12000 && hb[0] == 1 && hb[1] == 1 && hb[2] == 0,
               strfmt("a rectangle's face 30 x 12 m in lights.json and back: %d x %d mm; 2 m down it lights 14 m across %.0f, 5.5 m along "
                      "%.0f, 17 m across %.0f", bw, bh, hb[0], hb[1], hb[2]));
        }
        {   // 10.11.2026 (S37e, the player: "yes, lift it"): a point's source past the 5 m its Size stopped at; (S37f, "yes, lift
            // it") a capsule's length past the 20 m its Length stopped at
            RoomLight s;
            s.type = LT_POINT;
            s.game = LG_NEW;
            s.size = 40000;
            RoomLight cp = s;
            cp.shape = 1;
            cp.size = 30000;
            cp.length = 50000;
            std::vector<RoomLight> m = {s, cp}, back;
            std::string err;
            const bool rj = lights_from_json(json::parse(lights_json(stem, m).dump(1)), back, err) && back.size() == 2;
            std::vector<float> ln, lc;   // the view's lines of the sphere and of the capsule (each end: x y z, r g b)
            const float c[3] = {1, 1, 1};
            lx_source(ln, s, c);
            lx_source(lc, cp, c);
            float ext = 0, extc = 0;   // how far out along X, the capsule along Z, its axis (both sit at 0 0 0)
            for (size_t k = 0; k + 5 < ln.size(); k += 6) ext = std::max(ext, std::fabs(ln[k]));
            for (size_t k = 0; k + 5 < lc.size(); k += 6) extc = std::max(extc, std::fabs(lc[k + 2]));
            ok(rj && back == m && std::fabs(ext - 40000.0f) < 1.0f && std::fabs(extc - 55000.0f) < 1.0f,
               strfmt("a point's source past 5 m: a sphere 40 m, a capsule 30 m and 50 m long in lights.json and back: %d, %d and %d mm; "
                      "the view draws the sphere %.0f mm out, the capsule %.0f mm along its axis (half its length and its radius)",
                      rj ? back[0].size : -1, rj ? back[1].size : -1, rj ? back[1].length : -1, ext, extc) +
                   (err.empty() ? std::string() : " (" + err + ")"));
        }
        {   // 10.11.2026 (S37i, the player: "in the Rectangle light turn and roll do the same, about one axis; I need to turn the lamp
            // about three axes, 360 degrees"): a spot's rotation about the room's X, then Z, then Y, and the turn the game reads of it
            const float gx[] = {-150, -90, -45, 0, 30, 90, 120, 180}, gy[] = {-135, -30, 0, 60, 179}, gz[] = {-90, -60, 0, 20, 89, 135};
            int cases = 0, bad_set = 0, bad_own = 0, bad_der = 0, bad_rng = 0;
            float worst = 0;
            for (float x : gx)
                for (float y : gy)
                    for (float z : gz) {
                        RoomLight s;
                        s.type = LT_SPOT;
                        const float r[3] = {x, y, z};
                        light_set_rot(s, r);
                        float fr[3][3], ft[3][3], fd[3][3], back[3], dr[3];
                        lx_probe_rot_axes(r, fr);
                        light_spot_axes(s, ft[0], ft[1], ft[2]);
                        const float a = lx_probe_apart(fr, ft);
                        worst = std::max(worst, a);
                        bad_set += a > 1e-4f;
                        light_spot_rot(s, back);
                        bad_own += back[0] != x || back[1] != y || back[2] != z;
                        RoomLight t = s;   // its rotation gone stale (the turn set another way): worked out from the turn
                        t.rot[0] = t.rot[1] = t.rot[2] = 7;
                        light_spot_rot(t, dr);
                        lx_probe_rot_axes(dr, fd);
                        bad_der += lx_probe_apart(fd, ft) > 1e-4f;
                        bad_rng += dr[0] < -180 || dr[0] > 180 || dr[1] < -180 || dr[1] > 180 || dr[2] < -90 || dr[2] > 90;
                        cases++;
                    }
            ok(!bad_set && !bad_own && !bad_der && !bad_rng,
               strfmt("a spot's rotation about X, Z, Y: %d rotations, the turn the game reads gives the same frame (%d off, worst %.1e), "
                      "the panel shows them back (%d off); worked out from the turn alone: the same frame (%d off), in its ranges (%d out)",
                      cases, bad_set, worst, bad_own, bad_der, bad_rng));
            auto by_rot = [](float x, float y, float z, float f[3][3]) {
                RoomLight s;
                s.type = LT_SPOT;
                const float r[3] = {x, y, z};
                light_set_rot(s, r);
                light_spot_axes(s, f[0], f[1], f[2]);
            };
            auto by_turn = [](float y, float p, float r, float f[3][3]) {
                RoomLight s;
                s.type = LT_SPOT;
                s.yaw = y;
                s.pitch = p;
                s.roll = r;
                light_spot_axes(s, f[0], f[1], f[2]);
            };
            auto det = [](const double a[3], const double b[3], const double c[3]) {
                return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
            };
            float f0[3][3], f1[3][3], f2[3][3], f3[3][3];
            double w[3][3];
            by_rot(90, 0, 0, f0);   // straight down: a degree more of X, of Y, of Z
            by_rot(91, 0, 0, f1);
            by_rot(90, 1, 0, f2);
            by_rot(90, 0, 1, f3);
            lx_probe_spin(f0, f1, w[0]);
            lx_probe_spin(f0, f2, w[1]);
            lx_probe_spin(f0, f3, w[2]);
            const double dn = std::fabs(det(w[0], w[1], w[2]));
            by_turn(0, -90, 0, f0);   // the old fields straight down: a degree more of turn, of tilt, of roll
            by_turn(1, -90, 0, f1);
            by_turn(0, -89, 0, f2);
            by_turn(0, -90, 1, f3);
            lx_probe_spin(f0, f1, w[0]);
            lx_probe_spin(f0, f2, w[1]);
            lx_probe_spin(f0, f3, w[2]);
            const double dt = std::fabs(det(w[0], w[1], w[2]));
            const double tr = std::fabs(w[0][0] * w[2][0] + w[0][1] * w[2][1] + w[0][2] * w[2][2]);
            ok(dn > 0.99 && dt < 0.01 && tr > 0.99,
               strfmt("straight down: X, Y, Z turn it about three axes (%.3f; 1 - all apart); the old turn, tilt, roll about two (%.3f): "
                      "turn and roll about one (%.3f)",
                      dn, dt, tr));
            RoomLight pc;   // the player's rectangle: turn -11, tilt -90, roll 13
            pc.type = LT_SPOT;
            pc.beam = 1;
            pc.yaw = -11;
            pc.pitch = -90;
            pc.roll = 13;
            float pr[3];
            light_spot_rot(pc, pr);
            ok(std::fabs(pr[0] - 90) < 0.01f && std::fabs(pr[1] - 2) < 0.01f && std::fabs(pr[2]) < 0.01f,
               strfmt("the player's rectangle (turn -11, tilt -90, roll 13): rotate X %.2f, Y %.2f, Z %.2f (straight down, 2 about the vertical)",
                      pr[0], pr[1], pr[2]));
            RoomLight q;   // lights.json keeps the rotation as set and a directional light's aim past straight down
            q.type = LT_SPOT;
            q.beam = 1;
            const float r1[3] = {30, 20, 120};
            light_set_rot(q, r1);
            RoomLight dl;
            dl.type = LT_DIR;
            light_set_dir_aim(dl, 30, 120);
            std::vector<RoomLight> m = {q, dl}, back, back2;
            std::string err, err2;
            json j = json::parse(lights_json(stem, m).dump(1));
            const bool rj = lights_from_json(j, back, err) && back.size() == 2;
            float br[3] = {0, 0, 0}, ba[2] = {0, 0};
            if (rj) {
                light_spot_rot(back[0], br);
                light_dir_aim(back[1], ba);
            }
            ok(rj && back == m && br[0] == 30 && br[1] == 20 && br[2] == 120 && ba[0] == 30 && ba[1] == 120,
               strfmt("lights.json and back: a spot rotated X 30, Y 20, Z 120 - %.1f %.1f %.1f; a directional light turned 30, down 120 - "
                      "%.1f %.1f",
                      br[0], br[1], br[2], ba[0], ba[1]) +
                   (err.empty() ? std::string() : " (" + err + ")"));
            for (auto& x : j["lights"]) {   // a file without them (an older one, the game's auto-types): from turn and dir
                x.erase("rot");
                x.erase("aim");
            }
            const bool r2 = lights_from_json(j, back2, err2) && back2.size() == 2;
            float fa[3][3] = {}, fb[3][3] = {}, a2[2] = {0, 0};
            if (r2) {
                lx_probe_rot_axes(back2[0].rot, fa);
                light_spot_axes(back2[0], fb[0], fb[1], fb[2]);
                light_dir_aim(back2[1], a2);
            }
            ok(r2 && lx_probe_apart(fa, fb) < 1e-4f && back2[0].rot[2] >= -90 && back2[0].rot[2] <= 90 && std::fabs(a2[0] + 150) < 0.1f &&
                   std::fabs(a2[1] - 60) < 0.1f,
               strfmt("a file without rot and aim: the spot's rotation from its turn %.1f %.1f %.1f - the same way; the directional light's "
                      "aim from dir %.1f %.1f (the same way as 30, 120)",
                      r2 ? back2[0].rot[0] : 0.0f, r2 ? back2[0].rot[1] : 0.0f, r2 ? back2[0].rot[2] : 0.0f, a2[0], a2[1]) +
                   (err2.empty() ? std::string() : " (" + err2 + ")"));
        }
        return;
    }
    if (n < 40) return;
    if (feed) {   // (S37c) ImGui's own input, a frame at a time (a move, a press, a key - each in its frame)
        ImGuiIO& io = ImGui::GetIO();
        const int f = n - feed_at;
        if (feed == 1 || feed == 2 || (feed >= 4 && feed <= 12)) {
            static const int kRect[13] = {0, 0, 1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10};   // the feed's field in lx_rect
            const float* r = lx_rect[kRect[feed]];
            const bool typed = feed != 1;
            const bool ctrl = typed && feed < 8;   // (S37i) a number box: a plain click picks all of it to type over
            // (S37e) the picked one's field is its value and its label: pressed inside its value (36 px wide at least)
            const float px = feed == 5 || feed == 7 ? r[0] + 18.0f : (r[0] + r[2]) * 0.5f;
            if (f >= 1 && f <= 7) io.AddMousePosEvent(px, (r[1] + r[3]) * 0.5f);
            if (f == 2) {
                if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            }
            if (f == 3) {
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
            }
            if (typed && f == 4) io.AddInputCharactersUTF8(feed >= 8 ? feed_txt.c_str() : feed == 2 ? "6.5" : "45");
            if (typed && f == 5) io.AddKeyEvent(ImGuiKey_Enter, true);
            if (typed && f == 6) io.AddKeyEvent(ImGuiKey_Enter, false);
            if (f == 8) {
                io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
                feed = 0;
            }
        } else if (feed == 3) {
            if (f >= 1 && f <= 3) io.AddMousePosEvent(feed_xy[0], feed_xy[1]);
            if (f == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            if (f >= 5 && f <= 9) io.AddMousePosEvent(feed_xy[0] + (float)(f - 4) * 12.0f, feed_xy[1]);
            if (f == 7) feed_handle = manip_.handle();
            if (f == 11) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            if (f == 13) {
                io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
                feed = 0;
            }
        }
    }
    if (wait > 0) {
        wait--;
        return;
    }
    const fs::path file = room_mods_dir(*L.c.file) / "lights.json";
    switch (step) {
    case 0:   // the Room tab's row of the first lamp: this page with it picked
        if (first < 0 && V.empty()) {
            RoomAdd a;
            a.mid = true;
            room_add_mid(L, a);
            lights_add(L, LT_POINT, a.at);
            line("no lamp here: a point light added at the view's middle");
        }
        if (first < 0) first = 0;
        lights_sel_ = -1;
        layer_pick(L, 11, first, true);
        step = 1;
        wait = 3;
        break;
    case 1:
        ok(sel_.k == K_LIGHTS && lights_sel_ == first, strfmt("a row of the Room tab picks its light: %s (picked %d)", lx_title(V, first).c_str(), lights_sel_));
        act_ask('F');
        step = 2;
        wait = 10;
        break;
    case 2:
        snap_path = path_u8(out / "lights_point.png");
        step = 30;
        wait = 3;
        break;
    case 30:   // 09.11.2026 (S36, the player: "level with the XZ plane the arrows and the ring grow a lot"): looking along X, level
        v3d_.angles(yaw0, pitch0);
        if (lights_sel_ >= 0 && lights_sel_ < (int)V.size()) {
            const float at[3] = {(float)V[(size_t)lights_sel_].pos[0], (float)V[(size_t)lights_sel_].pos[1], (float)V[(size_t)lights_sel_].pos[2]};
            len0 = manip_len_mm(v3d_, at);
        }
        v3d_.set_angles(1.5707963f, 0.0f);
        step = 31;
        wait = 4;
        break;
    case 31: {
        if (lights_sel_ >= 0 && lights_sel_ < (int)V.size()) {
            const RoomLight& l = V[(size_t)lights_sel_];
            ManipSpec s;
            for (int k = 0; k < 3; k++) s.at[k] = s.spin[k] = (float)l.pos[k];
            s.turn = 0;
            const ManipGeo gg = manip_geo(v3d_, s);
            auto px = [&](int k) { return sqrtf((gg.tip[k][0] - gg.so[0]) * (gg.tip[k][0] - gg.so[0]) + (gg.tip[k][1] - gg.so[1]) * (gg.tip[k][1] - gg.so[1])); };
            float ring = 0, tx = 0, ty = 0;
            for (size_t q = 0; q + 1 < gg.ring.size(); q += 2) ring = std::max(ring, std::fabs(gg.ring[q] - gg.so[0]));
            float old = 50000;   // the length as it was: a metre along X on the screen
            if (v3d_.project(s.at[0] + 1000, s.at[1], s.at[2], tx, ty))
                old = std::clamp(1000.0f * 95.0f / std::max(4.0f, sqrtf((tx - gg.so[0]) * (tx - gg.so[0]) + (ty - gg.so[1]) * (ty - gg.so[1]))), 50.0f, 50000.0f);
            ok(gg.ok && px(1) > 80 && px(1) < 110 && px(2) > 80 && px(2) < 110 && ring < 0.8f * 110 && std::fabs(gg.len_mm - len0) < 0.05f * len0,
               strfmt("level, looking along X: the arrows up %.0f px, Z %.0f px, X %.0f px, the ring %.0f px each way; %.0f mm (at a slant %.0f "
                      "mm; the old way %.0f mm)", px(1), px(2), px(0), ring, gg.len_mm, len0, old));
        }
        snap_path = path_u8(out / "lights_level_view.png");
        step = 32;
        wait = 3;
        break;
    }
    case 32:
        v3d_.set_angles(yaw0, pitch0);
        lights_lit_mode_ = 1;   // (S37j) these steps are of All lamps (the table lights the view); As in the game - the last steps
        step = 33;
        wait = 3;
        break;
    case 33:   // 09.11.2026 (S36, the player: "I'd like to see the result of the lighting"): Lit on by default, the view by the table
        lit_mean = mean_px();
        ok(lights_lit_ && v3d_.lit_on && lit_mean >= 0, strfmt("the page's Lit is on: the view lit by the table, mean brightness %.1f", lit_mean));
        snap_path = path_u8(out / "lights_lit.png");
        step = 34;
        wait = 3;
        break;
    case 34:
        lights_lit_ = false;
        step = 35;
        wait = 4;
        break;
    case 35: {
        const double m = mean_px();
        ok(!v3d_.lit_on && m >= 0 && std::fabs(m - lit_mean) > 0.5,
           strfmt("Lit off: the room's own colours, mean brightness %.1f (lit %.1f)", m, lit_mean));
        snap_path = path_u8(out / "lights_unlit.png");
        step = 36;
        wait = 3;
        break;
    }
    case 36:
        lights_lit_ = true;
        step = 37;
        wait = 3;
        break;
    case 37: {   // 09.11.2026 (S36, the player: "some of the textures are two-sided in the game, the studio does not show it")
        int nb = 0, nw[5] = {0, 0, 0, 0, 0};
        for (uint8_t w : view_ts_) {
            nb += two_sided_back(w) ? 1 : 0;
            for (int b = 0; b < 5; b++) nw[b] += (w >> b) & 1;
        }
        ok(nb > 0 && v3d_.read_rgba(ts_px, ts_w, ts_h) && !ts_px.empty(),
           strfmt("the game's two-sided rule: %d of %d triangles have their back drawn (see-through %d, transparent texels %d, "
                  "marking %d, the player's list %d; back to back %d)", nb, (int)view_ts_.size(), nw[0], nw[1], nw[2], nw[3], nw[4]));
        snap_path = path_u8(out / "twosided_game.png");
        ts_probe_off_ = true;   // as under a camera of the game: only the bake's marks keep a back
        step = 38;
        wait = 4;
        break;
    }
    case 38: {
        std::vector<uint32_t> px;
        int w = 0, h = 0, d = 0;
        if (v3d_.read_rgba(px, w, h) && w == ts_w && h == ts_h && px.size() == ts_px.size())
            for (size_t i = 0; i < px.size(); i++) d += (px[i] & 0xFFFFFFu) != (ts_px[i] & 0xFFFFFFu) ? 1 : 0;
        ok(d > 0, strfmt("without them (a camera of the game, the console's culling): %d pixels differ", d));
        snap_path = path_u8(out / "twosided_console.png");
        ts_probe_off_ = false;
        step = 50;
        wait = 3;
        break;
    }
    case 50: {   // 10.11.2026 (S36, the player: "one more type of light, a cone ... as the light of a monitor"): a spot at the view's middle
        before = V;
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        lights_add(L, LT_SPOT, a.at);
        if (first >= 0 && first < (int)before.size() && V.size() == before.size() + 1)   // where the room's Lamp 0 is: in the room
            memcpy(V.back().pos, before[(size_t)first].pos, sizeof V.back().pos);
        act_ask('F');
        step = 51;
        wait = 10;
        break;
    }
    case 51: {
        const bool sp = !V.empty() && V.back().type == LT_SPOT && lights_sel_ == (int)V.size() - 1;
        const View3D::LitTable& lt = v3d_.lit_table();
        int at = -1;
        for (int i = 0; i < lt.n; i++)
            if (lt.spot[i][3] > 0.5f) at = i;
        ok(sp && V.size() == before.size() + 1 && V.back().pitch == -90.0f && at >= 0 && lt.spot[at][3] == 1.0f &&
               std::fabs(lt.tans[at][0] - std::tan(30.0f * kPi / 180.0f)) < 1e-3f && lt.spot[at][1] > 0.99f && lt.all,
           strfmt("Add Spot: picked, shines down; the lit view has its beam (lamp %d of %d: round, tan %.3f, down %.2f; all lamps: %s)", at, lt.n,
                  at >= 0 ? lt.tans[at][0] : 0.0f, at >= 0 ? lt.spot[at][1] : 0.0f, lt.all ? "yes" : "no"));
        snap_path = path_u8(out / "lights_spot.png");
        if (!sp) {
            step = 53;
            break;
        }
        for (size_t i = 0; i + 1 < V.size(); i++) V[i].on = false;   // the spot alone: what its beam lights
        E.hist_next = "Switch the lights off";
        step = 55;
        wait = 4;
        break;
    }
    case 55: {
        int w = 0, h = 0;
        sp_px.clear();
        v3d_.read_rgba(sp_px, w, h);
        sp_mean = mean_px();
        snap_path = path_u8(out / "lights_spot_only.png");
        V.back().on = false;
        E.hist_next = "Switch the spot off";
        step = 56;
        wait = 4;
        break;
    }
    case 56: {
        const double none = mean_px();
        ok(sp_mean > none + 1.0, strfmt("the spot alone lights the view: mean brightness %.1f, with it off %.1f", sp_mean, none));
        RoomLight& l = V.back();   // as a monitor: a rectangle from a face, tilted
        l.on = true;
        l.beam = 1;
        l.area[0] = 500;
        l.area[1] = 300;
        l.angle[0] = 45;
        l.angle[1] = 30;
        l.pitch = -55;
        E.hist_next = "Beam of " + lx_title(V, (int)V.size() - 1);
        step = 57;
        wait = 4;
        break;
    }
    case 57: {
        std::vector<uint32_t> px;
        int w = 0, h = 0, d = 0;
        v3d_.read_rgba(px, w, h);
        const double m = mean_px();
        if (px.size() == sp_px.size())
            for (size_t k = 0; k < px.size(); k++)
                for (int c = 0; c < 24; c += 8)
                    if (std::abs((int)((px[k] >> c) & 255) - (int)((sp_px[k] >> c) & 255)) > 8) {
                        d++;
                        break;
                    }
        const double pc = px.empty() ? 0.0 : 100.0 * d / (double)px.size();
        ok(px.size() == sp_px.size() && pc > 3.0 && m > 1.0,
           strfmt("alone, made a rectangle tilted -55: it lights other places, %.1f %% of the pixels differ from the round one's (mean %.1f, round %.1f)", pc, m,
                  sp_mean));
        snap_path = path_u8(out / "lights_spot_rect_only.png");
        for (size_t i = 0; i + 1 < V.size() && i < before.size(); i++) V[i].on = before[i].on;
        E.hist_next = "Switch the lights on";
        step = 52;
        wait = 4;
        break;
    }
    case 52: {
        const View3D::LitTable& lt = v3d_.lit_table();
        int at = -1;
        for (int i = 0; i < lt.n; i++)
            if (lt.spot[i][3] > 0.5f) at = i;
        const bool rect = at >= 0 && lt.spot[at][3] == 2.0f;
        ok(rect && std::fabs(lt.half[at][0] - 250.0f) < 0.5f && std::fabs(lt.half[at][1] - 150.0f) < 0.5f,
           strfmt("made a rectangle 0.5 x 0.3 m, 45 x 30 degrees, tilted -55: the lit view's beam %s, its face %.0f x %.0f mm", rect ? "a rectangle" : "-",
                  at >= 0 ? lt.half[at][0] * 2 : 0.0f, at >= 0 ? lt.half[at][1] * 2 : 0.0f));
        snap_path = path_u8(out / "lights_spot_rect.png");
        step = 58;
        wait = 3;
        break;
    }
    case 58: {   // 11.11.2026 (S37w, the player: "the cone - only when that very light is picked"): its lines picked, not, under the mouse
        const RoomLight& l = V.back();
        std::vector<float> pk, un, hv;
        lx_light_lines(L.c.room, l, true, false, pk);
        lx_light_lines(L.c.room, l, false, false, un);
        lx_light_lines(L.c.room, l, false, true, hv);
        auto out_to = [&](const std::vector<float>& w) {   // the farthest of its lines from it, the post to the floor and its cross left out
            float m = 0;
            for (size_t k = 0; k + 2 < w.size(); k += 6)
                if (std::fabs(w[k] - l.pos[0]) > 160.0f || std::fabs(w[k + 2] - l.pos[2]) > 160.0f)
                    m = std::max(m, std::hypot(w[k] - l.pos[0], w[k + 1] - l.pos[1], w[k + 2] - l.pos[2]));
            return m;
        };
        const float fp = out_to(pk), fu = out_to(un), fh = out_to(hv);
        ok(fu <= 1000.0f && fp > 1000.0f && fh > 1000.0f && un.size() < hv.size(),
           strfmt("the rectangle not picked: no beam, an arrow - its lines out to %.0f mm (%d of them); picked out to %.0f (%d); under the mouse out "
                  "to %.0f (%d) - range %d mm",
                  fu, (int)(un.size() / 12), fp, (int)(pk.size() / 12), fh, (int)(hv.size() / 12), l.radius));
        lights_sel_ = -1;
        lights_grp_.clear();
        step = 59;
        wait = 4;
        break;
    }
    case 59:
        ok(lights_sel_ < 0, "none picked: the view's spot without its beam (lights_spot_unpicked.png)");
        snap_path = path_u8(out / "lights_spot_unpicked.png");
        step = 53;
        wait = 3;
        break;
    case 53:
        V = before;
        lights_sel_ = first;
        E.hist_next = "Delete the spot";
        ok(V == before && lights_sel_ == first, "the spot gone, the first lamp picked again");
        step = 3;
        wait = 3;
        break;
    case 3:   // moved as a drag writes it
        before = V;
        if (lights_sel_ >= 0 && lights_sel_ < (int)V.size()) {
            V[(size_t)lights_sel_].pos[0] += 500;
            E.hist_next = "Move " + lx_title(V, lights_sel_);
        }
        step = 4;
        wait = 4;
        break;
    case 4:
        ok(lights_change_name(before, V) == "Move " + lx_title(V, first) && V != E.lights_orig,
           "moved 0.5 m: the step \"" + lights_change_name(before, V) + "\", differs from the game's");
        before = V;
        act_ask('D');
        step = 5;
        wait = 3;
        break;
    case 5:
        ok(V.size() == before.size() + 1 && lights_sel_ == (int)V.size() - 1 && V.back().game == LG_NEW && V.back().pos[0] == before[(size_t)first].pos[0] + 500,
           strfmt("Ctrl+D: a new copy 0.5 m beside it, picked (%d lights, picked %d)", (int)V.size(), lights_sel_));
        act_ask('X');
        step = 6;
        wait = 3;
        break;
    case 6: {
        ok(V == before && lights_sel_ < 0, strfmt("Delete: the copy gone, none picked (%d lights)", (int)V.size()));
        RoomAdd a;   // the Room tab's "+" of Light sources: a directional light at the view's middle
        a.k = K_LIGHTS;
        a.what = 11;
        a.id = LT_DIR;
        a.mid = true;
        room_add_ask(L, a);
        step = 7;
        wait = 4;
        break;
    }
    case 7:
        ok(V.size() == before.size() + 1 && V.back().type == LT_DIR && lights_sel_ == (int)V.size() - 1,
           strfmt("the Room tab's \"+\", Directional light: added, picked (%d lights)", (int)V.size()));
        act_ask('F');
        step = 8;
        wait = 10;
        break;
    case 8:
        snap_path = path_u8(out / "lights_directional.png");
        step = 9;
        wait = 3;
        break;
    case 9: {   // saved into the work folder, read back as the next start reads it; the table the build makes of it
        const bool s = save_edit(L, 8, false);
        json j;
        std::vector<RoomLight> back;
        std::string err;
        const bool r = lx_read(file, j) && lights_from_json(j, back, err);
        ok(s && r && back == V, "Save: lights.json written, read back the same" + (err.empty() ? std::string() : " (" + err + ")"));
        std::vector<RoomLight> was = V;
        lights_load(L);
        ok(V == was, "the room read again: the same lights");
        std::vector<std::string> notes;
        const Bytes b = lights_build(g, V, &notes);
        ok(b.size() >= g.sec.size(), strfmt("the table the build makes: %d bytes (the game's %d), flags %02X%s", (int)b.size(), (int)g.sec.size(), b.size() > 6 ? b[6] : 0,
                                            notes.empty() ? "" : (", " + notes[0]).c_str()));
        Bytes fb;
        if (read_file(file, fb)) write_text(out / "lights.json", std::string(fb.begin(), fb.end()));
        step = 10;
        wait = 3;
        break;
    }
    case 10:
        revert_edit(L, 8, false);
        ok(V == E.lights_orig && !fs::exists(file), "Revert: the game's lights, lights.json gone");
        step = 70;
        wait = 3;
        break;
    case 70: {   // 10.11.2026 (S37c): several picked - Ctrl+click, the panel's fields they share, a drag of one moves them all
        g_before = V;
        int k = 0;
        for (int i = 0; i < (int)V.size() && k < 3; i++)
            if (light_is_lamp(V[(size_t)i].type)) gi[k++] = i;
        while (k < 3) {   // fewer than three lamps: point lights added
            RoomAdd ad;
            ad.mid = true;
            room_add_mid(L, ad);
            lights_add(L, LT_POINT, ad.at);
            gi[k++] = (int)V.size() - 1;
        }
        const std::vector<int> three = {gi[0], gi[1], gi[2]};
        lights_grp_.clear();
        lights_sel_ = gi[0];
        lights_toggle(gi[1]);
        lights_toggle(gi[2]);
        const std::vector<int> p3 = lights_picked((int)V.size());
        ok(p3 == three && lights_sel_ == gi[2], strfmt("Ctrl+click two more lamps: %d picked, the arrows on the last (%d)", (int)p3.size(), lights_sel_));
        lights_toggle(gi[1]);
        const std::vector<int> p2 = lights_picked((int)V.size());
        lights_toggle(gi[1]);
        const std::vector<int> p3b = lights_picked((int)V.size());
        ok(p2 == std::vector<int>{gi[0], gi[2]} && p3b == three && lights_sel_ == gi[1],
           "Ctrl+click a picked one: it leaves them; again: it is back, the arrows on it");
        V[(size_t)gi[1]].on = false;   // values that differ: one off, three ranges
        V[(size_t)gi[0]].radius = 3000;
        V[(size_t)gi[1]].radius = 4000;
        V[(size_t)gi[2]].radius = 5000;
        E.hist_next = "Probe: values that differ";
        act_ask('F');
        step = 71;
        wait = 10;
        break;
    }
    case 71: {
        snap_path = path_u8(out / "lights_group.png");
        const bool drawn = lx_rect[0][2] > lx_rect[0][0] && lx_rect[1][2] > lx_rect[1][0];
        ok(drawn, strfmt("the panel of the 3 picked: On at %.0f %.0f, Range at %.0f %.0f", lx_rect[0][0], lx_rect[0][1], lx_rect[1][0], lx_rect[1][1]));
        if (!drawn) {
            step = 79;
            break;
        }
        feed = 1;
        feed_at = n;
        step = 72;
        wait = 9;
        break;
    }
    case 72: {
        bool on = true;
        for (int i : gi) on = on && V[(size_t)i].on;
        ok(on && lights_picked((int)V.size()).size() == 3, "On (mixed) clicked in the panel: all three on, still picked");
        feed = 2;
        feed_at = n;
        step = 73;
        wait = 9;
        break;
    }
    case 73: {
        ok(V[(size_t)gi[0]].radius == 6500 && V[(size_t)gi[1]].radius == 6500 && V[(size_t)gi[2]].radius == 6500,
           strfmt("Range (mixed) typed 6.5 in the panel: %d %d %d mm", V[(size_t)gi[0]].radius, V[(size_t)gi[1]].radius, V[(size_t)gi[2]].radius));
        bool others = V.size() >= g_before.size();
        for (int i = 0; i < (int)g_before.size() && others; i++)
            if (i != gi[0] && i != gi[1] && i != gi[2]) others = V[(size_t)i] == g_before[(size_t)i];
        ok(others, "the other lights untouched");
        if (lx_rect[2][2] <= lx_rect[2][0]) {   // (S37e) "45" typed into the panel's Size next
            line("FAIL the panel's Size is not on the screen");
            step = 79;
            break;
        }
        feed = 4;
        feed_at = n;
        step = 81;
        wait = 9;
        break;
    }
    case 81: {   // 10.11.2026 (S37e, the player: "yes, lift it"): the three's Size typed past the 5 m it stopped at
        ok(V[(size_t)gi[0]].size == 45000 && V[(size_t)gi[1]].size == 45000 && V[(size_t)gi[2]].size == 45000,
           strfmt("Size typed 45 in the panel (it stopped at 5 m): %d %d %d mm", V[(size_t)gi[0]].size, V[(size_t)gi[1]].size, V[(size_t)gi[2]].size));
        for (int i : gi) V[(size_t)i].size = g_before[(size_t)i].size;   // back: the drag below as before
        for (int i : gi) {   // (S37f) the three made capsules: "45" typed into the panel's Length next
            RoomLight& l = V[(size_t)i];
            if (l.type != LT_POINT) continue;
            l.shape = 1;
            if (l.length <= 0) l.length = 1000;
        }
        E.hist_next = "Probe: capsules";
        step = 92;
        wait = 4;
        break;
    }
    case 92: {   // 10.11.2026 (S37f, the player: "yes, lift it"): the three's Length typed past the 20 m it stopped at
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float* r = lx_rect[4];
        if (r[2] <= r[0] || r[1] < 0 || r[3] > ds.y) {
            line(strfmt("FAIL the panel's Length is not on the screen (at %.0f %.0f .. %.0f %.0f)", r[0], r[1], r[2], r[3]));
            for (int i : gi) {
                V[(size_t)i].shape = g_before[(size_t)i].shape;
                V[(size_t)i].length = g_before[(size_t)i].length;
            }
            E.hist_next = "Probe: back";
            step = 94;
            wait = 3;
            break;
        }
        feed = 6;
        feed_at = n;
        step = 93;
        wait = 9;
        break;
    }
    case 93:
        ok(V[(size_t)gi[0]].length == 45000 && V[(size_t)gi[1]].length == 45000 && V[(size_t)gi[2]].length == 45000,
           strfmt("Length typed 45 in the panel (it stopped at 20 m): %d %d %d mm", V[(size_t)gi[0]].length, V[(size_t)gi[1]].length,
                  V[(size_t)gi[2]].length));
        for (int i : gi) {   // back: the drag below as before
            V[(size_t)i].shape = g_before[(size_t)i].shape;
            V[(size_t)i].length = g_before[(size_t)i].length;
        }
        E.hist_next = "Probe: back";
        step = 94;
        wait = 3;
        break;
    case 94: {
        // a press on a picked bulb that is not the arrows' one (the farthest from them on the screen of those that stay in the view),
        // dragged 60 px right
        float ax = 0, ay = 0, best = -1;
        const RoomLight& al = V[(size_t)lights_sel_];
        v3d_.project((float)al.pos[0], (float)al.pos[1], (float)al.pos[2], ax, ay);
        feed_bulb = -1;
        for (int i : gi) {
            float sx, sy;
            if (i == lights_sel_ || !v3d_.project((float)V[(size_t)i].pos[0], (float)V[(size_t)i].pos[1], (float)V[(size_t)i].pos[2], sx, sy)) continue;
            if (sx < 30 || sy < 30 || sx + 60 + 40 > lx_view[2] || sy + 30 > lx_view[3]) continue;
            const float d = (sx - ax) * (sx - ax) + (sy - ay) * (sy - ay);
            if (d > best) {
                best = d;
                feed_bulb = i;
                feed_xy[0] = lx_view[0] + sx;
                feed_xy[1] = lx_view[1] + sy;
            }
        }
        g_pre = V;
        if (feed_bulb < 0) {
            line("FAIL no picked bulb on the screen to drag");
            step = 79;
            break;
        }
        feed = 3;
        feed_at = n;
        feed_handle = 0;
        step = 74;
        wait = 17;
        break;
    }
    case 74: {
        long d[3];
        for (int k = 0; k < 3; k++) d[k] = (long)V[(size_t)gi[0]].pos[k] - g_pre[(size_t)gi[0]].pos[k];
        bool same = V.size() == g_pre.size(), others = same;
        for (int i : gi)
            for (int k = 0; k < 3 && same; k++) same = (long)V[(size_t)i].pos[k] - g_pre[(size_t)i].pos[k] == d[k];
        for (int i = 0; i < (int)g_pre.size() && others; i++)
            if (i != gi[0] && i != gi[1] && i != gi[2]) others = V[(size_t)i] == g_pre[(size_t)i];
        const std::string what = E.undo.empty() ? std::string("-") : E.undo.back().what;
        ok((d[0] || d[1] || d[2]) && same && others,
           strfmt("%s (picked, not the arrows' one) dragged 60 px in the view (pressed %s): all three moved by %ld %ld %ld mm, the others not",
                  lx_title(V, feed_bulb).c_str(), feed_handle == MH_EXTRA + feed_bulb ? "its bulb" : strfmt("handle %d", feed_handle).c_str(), d[0], d[1], d[2]));
        ok(lights_picked((int)V.size()).size() == 3 && what == "Move 3 lights", "still the three picked; the step \"" + what + "\"");
        ok(lights_sel_ == feed_bulb, strfmt("the arrows went to the pressed one (%d)", lights_sel_));
        snap_path = path_u8(out / "lights_group_moved.png");
        step = 80;
        wait = 2;
        break;
    }
    case 80:   // (after the picture of the moved ones) Ctrl+D
        g_moved = V;
        g_act = lights_sel_;
        act_ask('D');
        step = 75;
        wait = 3;
        break;
    case 75: {
        const std::vector<int> p = lights_picked((int)V.size());
        bool copies = V.size() == g_moved.size() + 3 && p.size() == 3;
        for (int j = 0; j < 3 && copies; j++) {
            const RoomLight& c = V[(size_t)p[(size_t)j]];
            const RoomLight& o = V[(size_t)gi[j]];
            copies = p[(size_t)j] == (int)g_moved.size() + j && c.game == LG_NEW && c.pos[0] == std::min(o.pos[0] + 500, 32767) && c.pos[1] == o.pos[1] &&
                     c.pos[2] == o.pos[2] && c.radius == o.radius && c.col[0] == o.col[0];
        }
        int ja = -1;   // the arrows' one among the three: its copy has them now
        for (int j = 0; j < 3; j++)
            if (gi[j] == g_act) ja = j;
        ok(copies && ja >= 0 && lights_sel_ == (int)g_moved.size() + ja,
           strfmt("Ctrl+D: a copy of each 0.5 m beside, the copies picked (%d lights, %d picked, the arrows on %d)", (int)V.size(), (int)p.size(), lights_sel_));
        act_ask('X');
        step = 76;
        wait = 3;
        break;
    }
    case 76:
        ok(V == g_moved && lights_picked((int)V.size()).empty(), strfmt("Delete: the 3 copies gone, none picked (%d lights)", (int)V.size()));
        act_ask('A');
        step = 77;
        wait = 3;
        break;
    case 77:
        ok((int)lights_picked((int)V.size()).size() == (int)V.size() && V.size() >= 2, strfmt("Ctrl+A: all %d picked", (int)V.size()));
        snap_path = path_u8(out / "lights_group_all.png");
        act_ask('N');
        step = 78;
        wait = 3;
        break;
    case 78:
        ok(lights_picked((int)V.size()).empty(), "Esc: none picked");
        step = 79;
        wait = 1;
        break;
    case 79:
        V = g_before;
        lights_sel_ = -1;
        lights_grp_.clear();
        E.hist_next = "Probe: back";
        ok(V == E.lights_orig, "the lights as before the group's checks");
        step = 82;
        wait = 3;
        break;
    case 82:   // 10.11.2026 (S37e): the picked one's Size typed past 5 m
        lights_sel_ = first >= 0 && first < (int)V.size() ? first : -1;
        step = 83;
        wait = 4;
        break;
    case 83: {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float* r = lx_rect[3];
        if (lights_sel_ < 0 || V[(size_t)lights_sel_].type != LT_POINT || r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[0] + 18 > ds.x) {
            line(strfmt("FAIL the picked one's Size is not on the screen (picked %d, at %.0f %.0f .. %.0f %.0f)", lights_sel_, r[0], r[1], r[2], r[3]));
            step = 60;
            break;
        }
        feed = 5;
        feed_at = n;
        step = 84;
        wait = 9;
        break;
    }
    case 84: {
        const int got = V[(size_t)lights_sel_].size;
        ok(got == 45000, strfmt("%s: Size typed 45 (it stopped at 5 m): %d mm", lx_title(V, lights_sel_).c_str(), got));
        snap_path = path_u8(out / "lights_size_45.png");
        step = 85;
        wait = 2;
        break;
    }
    case 85:   // (after its picture) back
        V = g_before;
        lights_sel_ = -1;
        E.hist_next = "Probe: back";
        ok(V == E.lights_orig, "the lights as before the Size checks");
        step = 86;
        wait = 3;
        break;
    case 86: {   // 10.11.2026 (S37f, the player: "yes, lift it"): the picked one made a capsule along X, its Length typed past 20 m
        if (first < 0 || first >= (int)V.size() || V[(size_t)first].type != LT_POINT) {
            line("FAIL no point light of the game here to make a capsule");
            step = 60;
            break;
        }
        RoomLight& l = V[(size_t)first];
        l.shape = 1;
        l.length = 1000;
        l.yaw = 90;
        l.pitch = 0;
        lights_sel_ = first;
        E.hist_next = "Probe: a capsule";
        step = 87;
        wait = 4;
        break;
    }
    case 87: {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float* r = lx_rect[5];
        if (lights_sel_ != first || r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[0] + 18 > ds.x) {
            line(strfmt("FAIL the picked one's Length is not on the screen (picked %d, at %.0f %.0f .. %.0f %.0f)", lights_sel_, r[0], r[1], r[2], r[3]));
            step = 91;
            break;
        }
        feed = 7;
        feed_at = n;
        step = 88;
        wait = 9;
        break;
    }
    case 88: {   // then its end dragged in the view: the capsule 30 m long, the view looking at its end from behind and above
        RoomLight& l = V[(size_t)first];
        ok(l.length == 45000, strfmt("%s: Length typed 45 (it stopped at 20 m): %d mm", lx_title(V, first).c_str(), l.length));
        l.length = 30000;
        E.hist_next = "Probe: a capsule 30 m long";
        float a[3];
        lx_axis(l, a);
        const float end[3] = {l.pos[0] + a[0] * 15000.0f, l.pos[1] + a[1] * 15000.0f, l.pos[2] + a[2] * 15000.0f};
        const float eye[3] = {end[0], end[1] - 15000.0f, end[2] - 25000.0f};
        v3d_.eye_mm(cap_eye);
        v3d_.target_mm(cap_tgt);
        cap_view = true;
        v3d_.look_from(eye, end);
        step = 89;
        wait = 4;
        break;
    }
    case 89: {
        const RoomLight& l = V[(size_t)first];
        float a[3], sx = 0, sy = 0;
        lx_axis(l, a);
        const float h = (float)l.length * 0.5f;
        if (!v3d_.project(l.pos[0] + a[0] * h, l.pos[1] + a[1] * h, l.pos[2] + a[2] * h, sx, sy) || sx < 30 || sy < 30 || sx + 60 + 40 > lx_view[2] ||
            sy + 30 > lx_view[3]) {
            line(strfmt("FAIL the capsule's end is not on the screen (%.0f %.0f)", sx, sy));
            step = 91;
            break;
        }
        feed_xy[0] = lx_view[0] + sx;
        feed_xy[1] = lx_view[1] + sy;
        feed = 3;
        feed_at = n;
        feed_handle = 0;
        step = 90;
        wait = 17;
        break;
    }
    case 90: {
        const RoomLight& l = V[(size_t)first];
        ok(feed_handle == MH_EXTRA + kIdEnd && l.length > 20000 && std::abs(l.length - 30000) > 200,
           strfmt("%s: its end (30 m long) dragged 60 px in the view (pressed %s): %d mm, turn %.1f, tilt %.1f (it stopped at 20 m)",
                  lx_title(V, first).c_str(), feed_handle == MH_EXTRA + kIdEnd ? "its end" : strfmt("handle %d", feed_handle).c_str(), l.length,
                  l.yaw, l.pitch));
        snap_path = path_u8(out / "lights_capsule_long.png");
        step = 91;
        wait = 2;
        break;
    }
    case 91:   // (after its picture) back, the view too
        V = g_before;
        lights_sel_ = -1;
        if (cap_view) v3d_.look_from(cap_eye, cap_tgt);
        cap_view = false;
        E.hist_next = "Probe: back";
        ok(V == E.lights_orig, "the lights as before the Length checks");
        step = 95;
        wait = 3;
        break;
    case 95: {   // 10.11.2026 (S37i, the player: "turn the lamp about three axes, 360 degrees; let me type the number by hand, besides
                 // the slider"): the picked one made a rectangle spot; X, Y, Z typed into their boxes, its Brightness too
        if (first < 0 || first >= (int)V.size()) {
            line("FAIL no lamp of the game here to make a spot");
            step = 60;
            break;
        }
        RoomLight& l = V[(size_t)first];
        lx_set_type(l, LT_SPOT);
        l.beam = 1;
        l.angle[0] = 40;
        l.angle[1] = 25;
        l.area[0] = 600;
        l.area[1] = 350;
        lights_grp_.clear();
        lights_sel_ = first;
        lx_scroll_to = 7;   // the panel scrolled to its Rotate Y
        E.hist_next = "Probe: a rectangle spot";
        rot_i = 0;
        step = 96;
        wait = 6;
        break;
    }
    case 96: {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        if (rot_i < 3) {   // "135", "-30", "20" typed into its Rotate X, Y, Z
            const float* r = lx_rect[6 + rot_i];
            if (lights_sel_ != first || r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[2] > ds.x) {
                line(strfmt("FAIL the picked spot's Rotate %c box is not on the screen (picked %d, at %.0f %.0f .. %.0f %.0f)", "XYZ"[rot_i],
                            lights_sel_, r[0], r[1], r[2], r[3]));
                step = 104;
                break;
            }
            static const char* kTyped[3] = {"135", "-30", "20"};
            feed = 8 + rot_i;
            feed_txt = kTyped[rot_i];
            feed_at = n;
            rot_i++;
            wait = 9;
            break;
        }
        const RoomLight& l = V[(size_t)first];
        const float want[3] = {135, -30, 20};
        float r[3], fr[3][3], ft[3][3];
        lx_rot(l, r);
        lx_probe_rot_axes(want, fr);
        light_spot_axes(l, ft[0], ft[1], ft[2]);
        const float a = lx_probe_apart(fr, ft);
        ok(r[0] == 135 && r[1] == -30 && r[2] == 20 && a < 1e-4f,
           strfmt("%s: X 135, Y -30, Z 20 typed into its boxes: rotate %.1f %.1f %.1f; the turn the game reads (%.1f %.1f %.1f) shines that "
                  "way (%.1e off)",
                  lx_title(V, first).c_str(), r[0], r[1], r[2], l.yaw, l.pitch, l.roll, a));
        lx_scroll_to = 9;   // its Brightness next
        step = 97;
        wait = 4;
        break;
    }
    case 97: {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float* r = lx_rect[9];
        if (lights_sel_ != first || r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[2] > ds.x) {
            line(strfmt("FAIL the picked one's Brightness box is not on the screen (at %.0f %.0f .. %.0f %.0f)", r[0], r[1], r[2], r[3]));
            step = 104;
            break;
        }
        feed = 11;
        feed_txt = "0.5";
        feed_at = n;
        step = 98;
        wait = 9;
        break;
    }
    case 98: {
        const RoomLight& l = V[(size_t)first];
        float r[3];
        lx_rot(l, r);
        ok(std::fabs(lx_bright(l) - 0.5f) < 0.001f && r[0] == 135 && r[1] == -30 && r[2] == 20,
           strfmt("%s: Brightness typed 0.5: %.3f (color %d %d %d), its rotation kept", lx_title(V, first).c_str(), lx_bright(l), l.col[0],
                  l.col[1], l.col[2]));
        snap_path = path_u8(out / "lights_spot_rot.png");
        step = 99;
        wait = 2;
        break;
    }
    case 99: {   // (after its picture) a second spot turned otherwise, the two picked: "45" typed into their Rotate Y (mixed)
        RoomAdd ad;
        ad.mid = true;
        room_add_mid(L, ad);
        if (!lights_add(L, LT_SPOT, ad.at)) {
            line("FAIL a second spot not added");
            step = 104;
            break;
        }
        spot2 = (int)V.size() - 1;
        const float r2[3] = {60, 10, -40};
        light_set_rot(V[(size_t)spot2], r2);
        lights_grp_.clear();
        lights_sel_ = first;
        lights_toggle(spot2);
        lx_scroll_to = 10;
        E.hist_next = "Probe: two spots";
        step = 100;
        wait = 6;
        break;
    }
    case 100: {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float* r = lx_rect[10];
        const int np = (int)lights_picked((int)V.size()).size();
        if (np != 2 || r[2] <= r[0] || r[1] < 0 || r[3] > ds.y || r[2] > ds.x) {
            line(strfmt("FAIL the two spots' Rotate Y box is not on the screen (%d picked, at %.0f %.0f .. %.0f %.0f)", np, r[0], r[1], r[2], r[3]));
            step = 104;
            break;
        }
        feed = 12;
        feed_txt = "45";
        feed_at = n;
        step = 101;
        wait = 9;
        break;
    }
    case 101: {
        float a[3], b[3];
        lx_rot(V[(size_t)first], a);
        lx_rot(V[(size_t)spot2], b);
        ok(a[1] == 45 && b[1] == 45 && a[0] == 135 && a[2] == 20 && b[0] == 60 && b[2] == -40,
           strfmt("the two spots, their Rotate Y (mixed) typed 45: %.1f %.1f %.1f and %.1f %.1f %.1f (each keeps its X and Z)", a[0], a[1], a[2],
                  b[0], b[1], b[2]));
        step = 104;
        wait = 2;
        break;
    }
    case 104:   // back
        V = g_before;
        lights_sel_ = -1;
        lights_grp_.clear();
        lx_scroll_to = -1;
        E.hist_next = "Probe: back";
        ok(V == E.lights_orig, "the lights as before the rotation checks");
        step = 60;
        wait = 3;
        break;
    case 60: {   // 10.11.2026 (S36): Bake lights - into the probe's own RoomBake (never the real one). 10.12.2026 (S118): a public
                 // studio bakes no lights (its lamps - the mod's lights.json, Save): nothing to bake, on to As in the game
        const fs::path bf = lights_bake_file(L, true);
        const bool in_mod = bakes_in_mod();
        if (in_mod) {
            std::error_code ec;
            const fs::path rb = bake_over_.empty() ? fs::path() : bake_over_ / "lights" / u8path("ST" + room_st(stem) + ".json");
            ok(bf.empty() && (rb.empty() || !fs::exists(rb, ec)),
               "a public studio: no Bake lights, no bake of the lights written (" + path_u8(bf) + ", " + path_u8(rb) + ")");
            step = 110;
            wait = 3;
            break;
        }
        const fs::path home = bake_over_;
        const bool own = !bf.empty() && !home.empty() && bf.parent_path().parent_path() == home && !bake_over_.empty();
        ok(own, "Bake lights: the file in the probe's RoomBake (" + path_u8(bf) + ")");
        if (!own || first < 0 || first >= (int)V.size()) {
            step = 20;
            break;
        }
        ok(lights_bake_state(L) == "Not baked" && V == E.lights_disc && E.lights_orig == E.lights_disc,
           "not baked yet: the page starts from the disc's table (" + lights_bake_state(L) + ")");
        before = V;
        V[(size_t)first].pos[0] += 120;
        V[(size_t)first].size = 210;
        lights_bake_press(L);
        json j;
        std::vector<RoomLight> back;
        std::string err;
        const bool r = lx_read(bf, j) && lights_from_json(j, back, err);
        ok(r && back == V && E.lights_orig == V && lx_str(j, "made_by") == "DinoCrisisME Studio" && !lx_str(j, "made").empty() &&
               lx_str(j, "format") == "dc-lights-1" && lights_bake_state(L) == "Baked",
           "Bake lights, " + lx_title(V, first) + " moved and its source 210: written, read back the same; made_by \"" + lx_str(j, "made_by") +
               "\", made " + lx_str(j, "made") + "; " + lights_bake_state(L) + " (" + E.msg + ")" + (err.empty() ? std::string() : " " + err));
        const YourBake* yb = yours_of(stem);   // 10.11.2026 (S37c): the room's mark at once
        ok(yb && yb->kind[1] == 1, strfmt("the room's mark: its lights baked by you (%d)", yb ? yb->kind[1] : -1));
        if (in_mod) {
            std::error_code ec;
            const fs::path rb = bake_over_ / "lights" / bf.filename();
            ok(!fs::exists(rb, ec), "the probe's RoomBake: no lights file of the room written there (" + path_u8(rb) + ")");
        }
        Bytes fb;
        if (read_file(bf, fb)) write_text(out / "lights_bake.json", std::string(fb.begin(), fb.end()));
        step = 61;
        wait = 3;
        break;
    }
    case 61: {
        const fs::path bf = lights_bake_file(L, true);   // (S116) the probe's RoomBake; a public studio's - the mod's bake
        const std::vector<RoomLight> baked = V;
        lights_load(L);   // as the next start: the mod has no lights.json - the bake
        ok(V == baked && E.lights_orig == baked && E.lights_disc == before, "the room read again: the page starts from the bake");
        ok(lights_save(L, file.parent_path()) && !fs::exists(file), "Save with the bake's lights: no lights.json in the mod (the game takes the bake)");
        V[(size_t)first].col[0] = V[(size_t)first].col[0] > 64 ? 32 : 200;
        ok(lights_bake_state(L) == "Baked, changed since", "a colour changed: " + lights_bake_state(L));
        V = baked;
        json a = lights_json(stem, V);   // as the game's auto-types made it
        a["made_by"] = "DinoCrisisME auto-types";
        a["made"] = now_stamp();
        std::string err;
        const bool w = bake_write(bf, a, err);
        yours_dirty_ = true;
        lights_load(L);
        ok(w && V == baked && lights_bake_state(L) == "Auto-types", "the game's auto-types there: the page starts from them, " + lights_bake_state(L));
        const YourBake* ya = yours_of(stem);
        ok(ya && ya->kind[1] == 2, strfmt("the auto-types: no mark of yours (%d)", ya ? ya->kind[1] : -1));
        lights_bake_press(L);
        json j;
        const bool rj = lx_read(bf, j);
        const std::string by = lx_str(j, "made_by"), st = lights_bake_state(L);
        const YourBake* yb = yours_of(stem);
        ok(rj && by == "DinoCrisisME Studio" && st == "Baked" && yb && yb->kind[1] == 1,
           "Bake lights over them: the studio's now (" + by + ", " + st + "), the mark " + std::to_string(yb ? yb->kind[1] : -1));
        step = 62;
        wait = 3;
        break;
    }
    case 62: {
        const fs::path bf = lights_bake_file(L, true);   // (S116) the probe's RoomBake; a public studio's - the mod's bake
        const bool in_mod = bakes_in_mod();
        V = E.lights_disc;
        lights_bake_press(L);
        json dj;
        std::vector<RoomLight> db;
        std::string derr;
        const bool dr = lx_read(bf, dj) && lights_from_json(dj, db, derr);
        ok(dr && db == E.lights_disc && lx_str(dj, "made_by") == "DinoCrisisME Studio" && lights_bake_state(L) == "Baked" &&
               E.lights_orig == E.lights_disc,
           "all as on the disc, Bake lights: the disc's table written as the studio's (made_by \"" + lx_str(dj, "made_by") +
               "\": the auto-types do not come back), " + lights_bake_state(L) + " (" + E.msg + ")" + (derr.empty() ? std::string() : " " + derr));
        // the real RoomBake's file of the room: the page's start (only read). 09.12.2026 (S116): a public studio's - the mod's bake
        // set aside meanwhile (a room with no bake of its own in the package starts from the RoomBake's), then back
        std::error_code aec;
        const fs::path aside = bf.empty() ? fs::path() : u8path(path_u8(bf) + ".aside");
        bool moved = false;
        if (in_mod && !bf.empty() && fs::exists(bf, aec)) {
            fs::rename(bf, aside, aec);
            moved = !aec;
        }
        const fs::path mine = bake_over_;
        bake_over_.clear();
        const fs::path real = lights_bake_file(L);
        json rj;
        std::vector<RoomLight> rl;
        std::string err;
        if (!real.empty() && lx_read(real, rj) && lights_from_json(rj, rl, err)) {
            lights_load(L);
            int shapes = 0;
            for (const RoomLight& l : rl) shapes += l.size > 0 || l.shape != 0;
            ok(V == rl && E.lights_orig == rl && rl.size() == E.lights_disc.size(),
               strfmt("the real %s (made_by \"%s\", only read): the page starts from it, %d lights, %d with a source's size", path_u8(real).c_str(),
                      lx_str(rj, "made_by").c_str(), (int)rl.size(), shapes));
        } else
            line("the real RoomBake: no lights file of the room (" + path_u8(real) + ")" + (err.empty() ? std::string() : " " + err));
        bake_over_ = mine;
        if (moved) {
            fs::rename(aside, bf, aec);
            ok(!aec && fs::exists(bf, aec), "the mod's bake set aside for it and back (" + path_u8(bf) + ")");
        }
        lb_file_.clear();
        yours_dirty_ = true;
        lights_load(L);
        const YourBake* yb = yours_of(stem);
        ok(V == E.lights_disc && E.lights_orig == E.lights_disc && lights_bake_state(L) == "Baked" && yb && yb->kind[1] == 1,
           std::string(in_mod ? "back to the probe's RoomBake and the mod's bake" : "back to the probe's RoomBake") +
               ": the disc's table, the studio's file (" + lights_bake_state(L) + "), the mark " + std::to_string(yb ? yb->kind[1] : -1));
        step = 110;
        wait = 3;
        break;
    }
    case 110: {   // 10.11.2026 (S37j, the player: "move the correct lighting into the studio, so that it shows as the game shows it"):
                  // Lit "As in the game" of the real RoomBake (only read): the map baked as the game bakes it, then the game's own maps
        gm_mine = bake_over_;
        gm_pass = 0;
        {   // 09.12.2026 (S116): a public studio - the mod's bake of the room (the probe's, cases 60-62) set aside meanwhile: the real
            // RoomBake's light, as before (the game takes the mod's bake over it too). His studio's is the probe's RoomBake: left
            std::error_code ec;
            const fs::path bf = lights_bake_file(L, true);
            gm_aside.clear();
            if (bakes_in_mod() && !bf.empty() && fs::exists(bf, ec)) {
                fs::rename(bf, u8path(path_u8(bf) + ".aside"), ec);
                if (!ec) gm_aside = bf;
            }
        }
        bake_over_.clear();
        lb_file_.clear();
        lights_load(L);
        disp_ = DispRoom();       // Display's doc of the real RoomBake: the view as the player's studio shows it (its hides, its moves)
        L.ed.disp_on = false;
        room_mesh(L, true);
        lights_lit_ = true;
        lights_lit_mode_ = 0;
        gm_t0 = ImGui::GetTime();
        lights_bake_read(L);
        line("As in the game: RoomBake " + path_u8(bake_dir()) + ", its light file: " + (lb_have_ ? "\"" + lb_made_ + "\"" : std::string("none")) +
             strfmt(", the game bakes from it: %d", lights_game_src(L)));
        {   // the view's polygons by whose they are (a quad's second half not counted)
            int nk[5] = {0, 0, 0, 0, 0}, ng[5] = {0, 0, 0, 0, 0};
            std::set<int> grp[5];
            if (pick_f_ == L.c.file)
                for (const PickTri& p : pick_tris_)
                    if (p.kind < 5) {
                        nk[p.kind] += p.part != 2;
                        if (grp[p.kind].insert((int)p.group | (p.owner << 16)).second) ng[p.kind]++;
                    }
            line(strfmt("  the view's polygons: room %d (%d groups), pieces %d (%d), items' models %d (%d), item boxes %d, enemies %d", nk[0], ng[0],
                        nk[1], ng[1], nk[2], ng[2], nk[3], nk[4]));
        }
        step = 111;
        wait = 3;
        break;
    }
    case 111: {
        const int src = lights_game_src(L);
        const bool ready = gb_ && gb_->done.load() && gb_mapsig_ == gb_->sig && gb_->sig == gb_want_ && gb_view_gen_ == view_gen_;
        if (src && !ready && ImGui::GetTime() - gm_t0 < 300.0) {
            wait = 10;
            break;
        }
        const double secs = ImGui::GetTime() - gm_t0;
        ok(v3d_.game_on && (!src || (ready && gb_->ok && v3d_.game_relit() > 0)),
           strfmt("the view as in the game after %.1f s: ", secs) + gb_status_);
        if (src && ready) {
            const RelightMap& M = gb_map_;
            line(strfmt("  the studio's map: %d polygons, map %dx%d, table rows %d, %d patches, %d lamps, %d bounce(s) of %d rays, "
                        "gather points %.0f inside the edges (%d inside other geometry), tone %d (%d from the file, %d here, x%.3f), "
                        "%.0f ms (bounces %.0f ms), %d threads",
                        M.tot, M.W, M.H, M.TH, M.npatch, M.nlamps, M.bounces, M.rays, M.gin, M.nbad, M.ntint, M.ntintFile, M.ntintHere,
                        M.tintNorm, M.ms, M.msBounce, M.threads));
            // the game's maps of the room (RoomBake\light, format 4): each polygon's light (the mean of its texels) by where it is - the
            // patch's corner (16 mm) and its normal; the game numbers them in its places' order and maps only the places it has drawn
            auto half = [](uint16_t h) {
                const int e = (h >> 10) & 31, m = h & 1023;
                const float v = e == 0 ? std::ldexp((float)m, -24) : e == 31 ? 65504.f : std::ldexp((float)(m | 1024), e - 25);
                return (h & 0x8000) ? -v : v;
            };
            using PKey = std::array<int, 6>;
            struct PL { double c[3] = {0, 0, 0}; int n = 0; };
            // a patch's key: the middle of its rectangle in the room (16 mm) and its normal; two polygons on one key are left out
            auto pkey = [](const float* t) {
                const float s = t[3], r = std::fabs(t[15]);
                PKey k;
                for (int q = 0; q < 3; q++) k[(size_t)q] = (int)lroundf((t[q] + 0.5f * (t[4 + q] * s + t[8 + q] * r)) / 16.f);
                for (int q = 0; q < 3; q++) k[(size_t)(3 + q)] = (int)lroundf(t[12 + q] * 8.f);
                return k;
            };
            auto polys = [&](const float* T, int TH, int tot, int W, int H, const std::function<void(size_t, double*)>& texel, std::map<PKey, PL>& out) {
                out.clear();
                for (int id = 1; id <= tot && id < 256 * TH; id++) {
                    const float* t = &T[((size_t)(id / 256) * 1024 + (size_t)(id % 256) * 4) * 4];
                    if (t[7] < 0.25f) continue;   // no patch: a place the game has not drawn
                    const int cols = (int)lroundf(t[3]) + 1, rows = (int)lroundf(std::fabs(t[15])) + 1, x0 = (int)(t[7] - 0.5f), y0 = (int)(t[11] - 0.5f);
                    PL p;
                    for (int y = y0; y < y0 + rows && y < H; y++)
                        for (int x = x0; x < x0 + cols && x < W; x++) {
                            double c[3];
                            texel((size_t)y * W + x, c);
                            for (int q = 0; q < 3; q++) p.c[q] += c[q];
                            p.n++;
                        }
                    const PKey k = pkey(t);
                    auto it = out.find(k);
                    if (it != out.end()) it->second.n = -1;   // two polygons there: left out
                    else out[k] = p;
                }
            };
            struct Cmp { int both = 0, only_g = 0; double rel = -1, med = 0, p90 = 0, bright = 0; };
            auto cmp = [](const std::map<PKey, PL>& g, const std::map<PKey, PL>& s) {
                Cmp r;
                double sd = 0, sg = 0, ss = 0;
                std::vector<double> rels;
                for (const auto& kv : g) {
                    if (kv.second.n <= 0) continue;
                    auto f = s.find(kv.first);
                    if (f == s.end() || f->second.n <= 0) {
                        r.only_g++;
                        continue;
                    }
                    r.both++;
                    double a = 0, b = 0, d = 0;
                    for (int q = 0; q < 3; q++) {
                        const double gv = kv.second.c[q] / kv.second.n, sv = f->second.c[q] / f->second.n;
                        d += std::fabs(sv - gv);
                        a += gv;
                        b += sv;
                    }
                    sd += d;
                    sg += a;
                    ss += b;
                    rels.push_back(a > 1e-4 ? d / a : 0.0);
                }
                std::sort(rels.begin(), rels.end());
                auto pct = [&](double fr) { return rels.empty() ? 0.0 : rels[std::min(rels.size() - 1, (size_t)(fr * (double)rels.size()))] * 100.0; };
                r.rel = sg > 0 ? sd / sg * 100.0 : -1.0;
                r.med = pct(0.5);
                r.p90 = pct(0.9);
                r.bright = sg > 0 ? ss / sg : 0.0;
                return r;
            };
            auto cmp_text = [](const Cmp& c) {
                return strfmt("in both %d, only the game's %d: the light %.2f %% apart (polygons: half within %.2f %%, 90 %% within %.2f %%), "
                              "the studio's %.3f x as bright",
                              c.both, c.only_g, c.rel, c.med, c.p90, c.bright);
            };
            std::map<PKey, PL> sp;
            polys(gb_light_.T.data(), M.TH, M.tot, M.W, M.H, [&](size_t k, double* c) {
                for (int q = 0; q < 3; q++) c[q] = half(gb_light_.E[k * 4 + (size_t)q]);
            }, sp);
            {
                int one = 0;
                for (const auto& kv : sp) one += kv.second.n > 0;
                line(strfmt("  the studio's polygons with a patch: %d by their place (%d places hold two or more)", one, (int)sp.size() - one));
            }
            const fs::path ld = bake_dir() / "light";
            std::error_code ec;
            const std::string pre = strfmt("ST%03X_", (unsigned)two_sided_room_code(stem));
            Cmp best;
            std::string bestn;
            int bestnb = -1;
            for (fs::directory_iterator it(ld, ec), end; !ec && it != end; it.increment(ec)) {
                const std::string nm = path_u8(it->path().filename());
                if (nm.rfind(pre, 0) != 0 || it->path().extension() != ".dclm") continue;
                Bytes fb;
                if (!read_file(it->path(), fb) || fb.size() < 76 || memcmp(fb.data(), "DCLMAP01", 8)) continue;
                uint32_t h[19];
                memcpy(h, fb.data(), sizeof h);
                if (h[2] != 4u) continue;
                const int W = (int)h[6], H = (int)h[7], TH = (int)h[8], nb = (int)h[5];
                const size_t ot = 76 + (size_t)nb * 32, oe = ot + (size_t)1024 * TH * 16, need = oe + (size_t)W * H * 6;
                if (W <= 0 || H <= 0 || TH <= 0 || fb.size() < need) continue;
                std::vector<float> gt((size_t)1024 * TH * 4);
                memcpy(gt.data(), &fb[ot], gt.size() * 4);
                std::map<PKey, PL> gpl;
                polys(gt.data(), TH, (int)h[4], W, H, [&](size_t k, double* c) {
                    for (int q = 0; q < 3; q++) {
                        uint16_t v;
                        memcpy(&v, &fb[oe + (k * 3 + (size_t)q) * 2], 2);
                        c[q] = half(v);
                    }
                }, gpl);
                const Cmp c = cmp(gpl, sp);
                line(strfmt("  the game's %s: %d polygons, %d patches (%d lamps); ", nm.c_str(), (int)h[4], (int)h[9], nb) + cmp_text(c));
                if (c.both > 0 && (bestn.empty() || c.med < best.med)) {
                    best = c;
                    bestn = nm;
                    bestnb = nb;
                }
            }
            // the game's map of the same lights: the polygons' light as the studio's (the rays' noise; the game maps only the places it
            // has drawn, so their shadows and bounces may miss a little), its lamps as many as the studio's
            ok(!bestn.empty() && bestnb == M.nlamps && best.med < 1.0 && best.p90 < 3.0 && std::fabs(best.bright - 1.0) < 0.02,
               bestn.empty() ? std::string("no map of the game with these polygons")
                             : strfmt("the studio's light as the game's %s (%d lamps, the studio's %d): half of the polygons within %.2f %%, "
                                      "90 %% within %.2f %%, %.3f x as bright",
                                      bestn.c_str(), bestnb, M.nlamps, best.med, best.p90, best.bright));
        }
        snap_path = path_u8(out / (gm_pass ? "lights_game_mod.png" : "lights_game.png"));
        step = !gm_pass && !lights_game_mod_.empty() ? 113 : 112;
        wait = 3;
        break;
    }
    case 113: {   // (S37j) once more with --lights-game-mod's file as the mod's lights.json (a copy in the probe's mods folder): the game
                  // bakes the mod's lights.json, not the RoomBake's
        const fs::path dst = room_mods_dir(*L.c.file) / "lights.json";
        Bytes fb;
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        const bool cp = read_file(u8path(lights_game_mod_), fb) && write_text(dst, std::string(fb.begin(), fb.end()));
        gm_pass = 1;
        lights_load(L);
        lights_bake_read(L);
        gm_t0 = ImGui::GetTime();
        ok(cp, "As in the game with the mod's lights.json (a copy of " + lights_game_mod_ + strfmt("): %d lights, the game bakes from it: %d",
                                                                                                  (int)L.ed.lights.size(), lights_game_src(L)));
        step = 111;
        wait = 3;
        break;
    }
    case 112:
        if (gm_pass) {   // the copy goes
            std::error_code ec;
            fs::remove(room_mods_dir(*L.c.file) / "lights.json", ec);
        }
        bake_over_ = gm_mine;   // the probe's RoomBake again (the real one was only read)
        if (!gm_aside.empty()) {   // (S116) the mod's bake back
            std::error_code ec;
            fs::rename(u8path(path_u8(gm_aside) + ".aside"), gm_aside, ec);
            ok(!ec && fs::exists(gm_aside, ec), "the mod's bake back after As in the game (" + path_u8(gm_aside) + ")");
            gm_aside.clear();
        }
        lb_file_.clear();
        lights_load(L);
        disp_ = DispRoom();
        L.ed.disp_on = false;
        room_mesh(L, true);
        step = 20;
        wait = 3;
        break;
    default: {
        int fails = 0;
        for (size_t at = rep.find("FAIL "); at != std::string::npos; at = rep.find("FAIL ", at + 5)) fails++;
        line(strfmt("\n%s: %d FAIL", fails ? "BAD" : "OK", fails));
        write_text(out / "lights_probe.txt", rep);
        lights_probe_n_ = -1000;
        break;
    }
    }
}

}  // namespace dc
