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
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <unordered_map>

#include "core.h"
#include "lights.h"
#include "pieces.h"
#include "roomtwin.h"
#include "ui.h"
#include "ui_names.h"
#include "ui_pick.h"

namespace dc {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kAim = 1500;      // a directional light's arrow (mm)
constexpr int kNewUp = 2000;      // a new light: this high over the floor's point
constexpr int kIdRange = 1 << 20, kIdAim = kIdRange + 1, kIdEnd = kIdRange + 2;   // the picked one's dots (a bulb: its place in the list)
constexpr int kIdBeamA = kIdRange + 3, kIdBeamB = kIdRange + 4;                    // (S36) a spot's beam: its width, its height
constexpr int kIdZone = kIdRange + 5;   // (S173) a directional's area: + 0..5 the box's sides (x low, x high, y low, y high, z low,
                                        // z high; Y down: y low is its top), + 6 its middle, + 7 the sphere's radius
constexpr float kBeamAt = 1000;   // a spot's beam dots: this deep along it (mm)

int lx_hov = -1;       // the bulb under the mouse on this page (the viewport's, last frame)
int lx_row_hov = -1;   // the panel's row under the mouse (last frame)
float lx_view[4] = {0, 0, 0, 0};   // (S37c) the view's top left and size on the screen (the probe's drag of a bulb)
float lx_rect[11][4] = {};   // (S37c) the group panel's On and Range, (S37e) its Size and the picked one's Size, (S37f) its Length
                             // and the picked one's Length, (S37i) the picked spot's number boxes of Rotate X, Y, Z, the picked
                             // one's Brightness box, the group's Rotate Y box - on the screen (the probe's clicks)
int lx_scroll_to = -1;       // (S37i) the probe: lx_rect's box to scroll the panel to (once)
bool lx_name_focus = false;  // (S184) a double click on a lamp's row: its Name field takes the keys (once)
float lk_rect[7][4] = {};    // (S38i) the room's look's number boxes: Shadows, Painted shading, Smooth edges, Reflected light, (S153)
                             // Bounces, (S123) Ambient light - on the screen (the look probe's clicks)
float lk_rs[7][4] = {};      // (S123) their Reset buttons on the screen (none shown: 0)

// (S123) the probe: the last item's box into rect (one of lx_rect's); the panel scrolled to it once when the probe asks
void lx_rect_item(float* rect) {
    if (lx_scroll_to >= 0 && rect == lx_rect[lx_scroll_to]) {
        ImGui::SetScrollHereY(0.5f);
        lx_scroll_to = -1;
    }
    const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
    rect[0] = r0.x;
    rect[1] = r0.y;
    rect[2] = r1.x;
    rect[3] = r1.y;
}

void lk_rs_rect(int r, bool none = false) {
    const bool seen = !none && ImGui::IsItemVisible();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    lk_rs[r][0] = seen ? a.x : 0.0f;
    lk_rs[r][1] = seen ? a.y : 0.0f;
    lk_rs[r][2] = seen ? b.x : 0.0f;
    lk_rs[r][3] = seen ? b.y : 0.0f;
}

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

// 21.12.2026 (S179): the room's polygons picked in the view - the Add row's Point, Spot, Ambient, Directional fit them as a template
// does (lights_fit_type); DCME_ADD_FIT=0 - the Add row adds at the floor the view looks at, as before
static bool lights_fit_type_on() {
    static int v = -1;
    if (v < 0) {
        const char* e = std::getenv("DCME_ADD_FIT");
        v = (e && *e == '0') ? 0 : 1;
    }
    return v != 0;
}

// its name: where it is from first (a lamp of the game keeps its number - the script's Light N - whatever its type now)
std::string lx_title(const std::vector<RoomLight>& v, int i, bool own = true) {   // own (S184): the player's name of it when it has one
    if (i < 0 || i >= (int)v.size()) return std::string();
    const RoomLight& l = v[(size_t)i];
    if (own && !l.name.empty()) return l.name;
    if (l.game >= 0) return strfmt("Lamp %d", l.game);
    if (l.game == LG_AMBIENT) return "Ambient light";
    if (l.game == LG_DIR1) return "Directional 1";
    if (l.game == LG_DIR2) return "Directional 2";
    int k = 0;
    for (int j = 0; j <= i; j++)
        if (v[(size_t)j].game == LG_NEW && v[(size_t)j].type == l.type) k++;
    return strfmt(l.type == LT_AMBIENT ? "New ambient %d" : l.type == LT_DIR ? "New directional %d" : l.type == LT_SPOT ? "New spot %d" : "New lamp %d", k);
}

// (S184) a copy's name: "Door lamp" - "Door lamp 2", 3 ... (the first free; one with no name - none)
std::string lx_copy_name(const std::vector<RoomLight>& v, std::string s) {
    if (s.empty()) return s;
    const size_t sp = s.find_last_of(' ');
    if (sp != std::string::npos && sp + 1 < s.size() && s.find_first_not_of("0123456789", sp + 1) == std::string::npos) s.resize(sp);
    for (int n = 2;; n++) {
        const std::string t = s + strfmt(" %d", n);
        bool taken = false;
        for (const RoomLight& l : v) taken = taken || l.name == t;
        if (!taken) return t;
    }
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

// 20.12.2026 (S173): a directional light's first area box - over the room's floors (their plan; from 0.5 m under the lowest to 5 m
// over the highest); no floors - 6 m about the light
void lx_zone_room_box(const RoomLight& l, const RoomInfo& r, int b[6]) {
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (const auto& row : r.coll.floors)
        for (const FloorRec& f : row) {
            mn[0] = std::min(mn[0], (float)f.x);
            mx[0] = std::max(mx[0], (float)f.x + f.sx);
            mn[2] = std::min(mn[2], (float)f.z);
            mx[2] = std::max(mx[2], (float)f.z + f.sz);
            for (int c = 0; c < 4; c++) {
                mn[1] = std::min(mn[1], (float)f.h[c]);
                mx[1] = std::max(mx[1], (float)f.h[c]);
            }
        }
    if (mn[0] > mx[0])
        for (int k = 0; k < 3; k++) {
            mn[k] = (float)l.pos[k] - 3000.0f;
            mx[k] = (float)l.pos[k] + 3000.0f;
        }
    else {
        mn[1] -= 5000.0f;   // Y down: over the highest floor
        mx[1] += 500.0f;    // under the lowest
    }
    for (int k = 0; k < 3; k++) {
        b[k] = lx_clamp(std::lround(mn[k]), -32768, 32767);
        b[k + 3] = lx_clamp(std::lround(mx[k]), -32768, 32767);
    }
}

// the area's shape set (0 everywhere, 1 a box, 2 a sphere); a shape with no numbers yet takes them from the other one (the box about
// the sphere; the sphere about the box's middle, reaching its corners on the level), else from the room (lx_zone_room_box)
void lx_zone_set(RoomLight& l, int shape, const RoomInfo& r) {
    const bool box_ok = l.zbox[3] > l.zbox[0] && l.zbox[4] > l.zbox[1] && l.zbox[5] > l.zbox[2];
    if (shape == 1 && !box_ok) {
        if (l.zsph[3] > 0)
            for (int k = 0; k < 3; k++) {
                l.zbox[k] = lx_clamp((long)l.zsph[k] - l.zsph[3], -32768, 32767);
                l.zbox[k + 3] = lx_clamp((long)l.zsph[k] + l.zsph[3], -32768, 32767);
            }
        else lx_zone_room_box(l, r, l.zbox);
    }
    if (shape == 2 && l.zsph[3] <= 0) {
        int b[6];
        if (box_ok) memcpy(b, l.zbox, sizeof b);
        else lx_zone_room_box(l, r, b);
        for (int k = 0; k < 3; k++) l.zsph[k] = (b[k] + b[k + 3]) / 2;
        const float dx = (float)(b[3] - b[0]), dz = (float)(b[5] - b[2]);
        l.zsph[3] = lx_clamp(std::lround(0.5f * std::sqrt(dx * dx + dz * dz)), 100, 65535);
    }
    l.zone = shape == 1 || shape == 2 ? shape : 0;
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

// (S173) a directional light's area: the box's 12 edges, the sphere's three circles
void lx_zone_lines(std::vector<float>& out, const RoomLight& l, const float c[3]) {
    if (l.zone == 1) {
        float p[8][3];
        for (int i = 0; i < 8; i++) {
            p[i][0] = (float)l.zbox[(i & 1) ? 3 : 0];
            p[i][1] = (float)l.zbox[(i & 2) ? 4 : 1];
            p[i][2] = (float)l.zbox[(i & 4) ? 5 : 2];
        }
        static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& e : E) lx_seg(out, p[e[0]], p[e[1]], c);
    } else if (l.zone == 2) {
        const float o[3] = {(float)l.zsph[0], (float)l.zsph[1], (float)l.zsph[2]};
        lx_sphere(out, o, (float)std::max(1, l.zsph[3]), c, true);
    }
}

void lx_light_lines(const RoomInfo& room, const RoomLight& l, bool picked, bool hot, std::vector<float>& out, bool post = true) {   // post - to the floor
    float c[3];
    lx_hue(l, c);
    if (!l.on)
        for (float& x : c) x = 0.5f;
    const float dim[3] = {c[0] * 0.55f, c[1] * 0.55f, c[2] * 0.55f};
    static const float yellow[3] = {1.0f, 0.86f, 0.27f};
    const float o[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    // a post down to the floor under it, a small cross there
    if (post) {
        const float fy = lx_floor_below(room, l.pos);
        const float f[3] = {o[0], fy, o[2]};
        if (fy > o[1] + 50.0f) lx_seg(out, o, f, picked ? c : dim);
        const float a0[3] = {f[0] - 150, fy, f[2]}, a1[3] = {f[0] + 150, fy, f[2]}, b0[3] = {f[0], fy, f[2] - 150}, b1[3] = {f[0], fy, f[2] + 150};
        lx_seg(out, a0, a1, picked ? c : dim);
        lx_seg(out, b0, b1, picked ? c : dim);
    }
    if (l.type == LT_DIR) lx_arrow(out, l, hot ? yellow : picked ? c : dim);
    if (l.type == LT_DIR && l.zone && (picked || hot)) {   // (S173) its area: the picked one's in its colour, the one under the mouse yellow
        static const float zc[3] = {0.47f, 0.86f, 1.0f};
        lx_zone_lines(out, l, picked ? zc : yellow);
    }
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
        mix(l.zone);   // (S173) its area's lines
        for (int x : l.zbox) mix(x);
        for (int x : l.zsph) mix(x);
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
    if (x.name != y.name) return "Name a light";   // (S184) one step, whatever is typed
    if (x.ride != y.ride || x.ride_gp != y.ride_gp || memcmp(x.ride_at, y.ride_at, sizeof x.ride_at)) return "What " + t + " hangs on";   // (S193)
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
// 27.12.2026 (S204): the files lights_load reads - their paths, times and sizes
std::string App::lights_files(Loaded& L) {
    std::string k;
    for (const fs::path& p : {room_mods_dir(*L.c.file) / "lights.json", lights_bake_file(L), room_under_file(*L.c.file, "lights.json")}) {
        std::error_code ec, e2;
        k += path_u8(p);
        if (!p.empty() && fs::is_regular_file(p, ec))
            k += strfmt("|%lld|%llu", (long long)fs::last_write_time(p, ec).time_since_epoch().count(), (unsigned long long)fs::file_size(p, e2));
        k += ";";
    }
    return k;
}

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
    E.lights_key = lights_files(L);   // (S204) as they are before the reading: a change meanwhile is seen at the next look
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
    {   // 13.12.2026 (S124): a game mode - the lamps the game has under it (his mod's lights.json) are the room's "as in the game"
        const fs::path u = room_under_file(*L.c.file, "lights.json");
        std::vector<RoomLight> uv;
        std::string ue;
        if (!u.empty() && lx_read(u, j) && lights_from_json(j, uv, ue)) {
            E.lights_orig = uv;
            E.look_orig = look_from_json(j);
        }
    }
    E.lights = E.lights_orig;
    E.look = E.look_orig;
    E.bad[8].clear();
    const fs::path mf = room_mods_dir(*L.c.file) / "lights.json";
    std::error_code fec;
    if (!fs::is_regular_file(mf, fec)) return;
    v.clear();
    err.clear();
    if (lx_read(mf, j) && lights_from_json(j, v, err)) {
        E.lights = v;
        E.look = look_from_json(j);   // (S38h) none in the mod's file: the game's bake takes none
    } else part_bad(E, 8, "lights.json", err);   // (S182) told, and kept as .bak at the next Save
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

// 22.12.2026 (S187, the review): the lights' file lf written again (was: its bytes before) - the map mf beside it is of the same light
// still (a name given to a lamp, the time in RoomBake's file): its key by the file as it is now. false - of other lights: it goes
static bool lights_map_stays(const fs::path& lf, const Bytes& was, const fs::path& mf) {
    LightMapKey k;
    Bytes now;
    if (was.empty() || !lightmap_key(mf, k) || k.lights_sha1 != sha1_hex(was.data(), was.size()) || !read_file(lf, now)) return false;
    const json a = json::parse(was.begin(), was.end(), nullptr, false), b = json::parse(now.begin(), now.end(), nullptr, false);
    std::vector<RoomLight> x, y;
    std::string err;
    if (!a.is_object() || !b.is_object() || !lights_from_json(a, x, err) || !lights_from_json(b, y, err) || !lights_same(x, y) ||
        !(look_from_json(a) == look_from_json(b)))
        return false;
    k.lights_sha1 = sha1_hex(now.data(), now.size());
    return lightmap_rekey(mf, k);
}

bool App::lights_bake_write(Loaded& L) {
    RoomEdit& E = L.ed;
    const fs::path f = lights_bake_file(L, true);   // (S116) RoomBake\lights; (S118) a public studio - none
    if (f.empty()) {
        E.msg = "Not baked: no RoomBake folder";
        return false;
    }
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
    Bytes was;
    read_file(f, was);
    const bool ok = bake_write(f, b, err);
    if (!ok) E.msg = "Not baked: " + err;
    else {
        fs::path mf = f;   // (S159) the light map of the lights before goes; the view's bake of these writes the new one (lightmap_keep)
        mf.replace_extension(".dclm");
        if (!lights_map_stays(f, was, mf)) fs::remove(mf, ec);
        E.lights_orig = E.lights;
        E.look_orig = E.look;   // (S38h)
        E.msg = strfmt("Baked: %d light%s%s into %s", (int)E.lights.size(), E.lights.size() == 1 ? "" : "s",
                       lights_same(E.lights, E.lights_disc) ? " as on the disc" : "", where.c_str());
    }
    lb_file_.clear();   // read again
    yours_dirty_ = true;   // (S37c) the room's mark "lights" at once
    return ok;
}

// 22.12.2026 (S182, the audit: "Bake this room" and "Light maps: all rooms" bake the map alone, "Bake lights" saves and bakes; the
// lights of 19 rooms were in RoomBake only - not in the mod a player gets; his "I agree with all of it"): the room's lights put where
// the game reads them, before their map is baked - the base of all rooms if it is changed; his studio's RoomBake (the copy the dev
// game takes without the mod); the mod's lights.json, made when there is none. A game mode keeps only what differs from under it
bool App::lights_store(Loaded& L, bool& mod) {
    RoomEdit& E = L.ed;
    std::error_code ec;
    lights_poll(L, true);   // (S204) changed outside since they were read: not baked as they were, nor written back over
    if (base_dirty()) {
        std::string err;
        if (!lights_base_save(err)) {
            E.msg = "Not baked: the base of all rooms is not saved: " + err;
            return false;
        }
    }
    const bool pub = bakes_in_mod();
    if (!pub && !mode_on()) {
        lights_bake_read(L);
        if (lb_have_ && lb_ok_ && lb_made_ == "DinoCrisisME Studio" && E.lights == lb_list_ && E.look == lb_look_) {
            E.lights_orig = E.lights;
            E.look_orig = E.look;
        } else if (!lights_bake_write(L)) return false;
    }
    if (!pub && set_.mods.empty()) {   // his studio with no mods folder: RoomBake's alone
        edit_saved(L, 8);
        return true;
    }
    const bool have = fs::is_regular_file(room_mods_dir(*L.c.file) / "lights.json", ec);
    const bool disc = lights_same(E.lights, E.lights_disc) && E.look.is_default() && E.look.glow.empty() && E.look.dyn.empty();
    const bool dirty = !(E.lights == E.saved.lights && E.look == E.saved.look);
    if (dirty || !E.bad[8].empty() || (!have && !disc && !mode_on())) {   // (the review) one that does not read: written anew, kept as .bak
        lights_keep_ = !mode_on() && !disc;
        const bool ok = save_edit(L, 8, false);
        lights_keep_ = false;
        if (!ok) return false;
        mod = true;
    }
    return true;
}

void App::lights_bake_press(Loaded& L) {
    bool mod = false;
    if (!lights_store(L, mod)) return;   // E.msg says why
    lights_bake_go(L);   // 16.12.2026 (S161): and the room's light map now, of these lights (written beside them when baked)
    L.ed.msg.clear();    // the line under the button says how the map stands
    if (mod) start_convert();   // the game's own table of lamps
}

// 22.12.2026 (S182): ui.h
int App::lights_maps_busy(std::string* rooms, double* secs, bool* light) {
    int n = 0;
    double t0 = -1;
    auto one = [&](const GameBake* b) {
        if (!b || b->quick || !b->ids_ok || !b->file || b->done.load()) return;
        n++;
        if (rooms) *rooms += (rooms->empty() ? "" : ", ") + b->file->stem;
        if (t0 < 0 || b->t0 < t0) t0 = b->t0;
    };
    one(gb_.get());
    one(gw_.get());
    for (auto& b : gb_left_) one(b.get());
    if (light) *light = n > 0;
    for (auto& s : shades_) {   // (S199) the contact shadows
        if (s->done.load() || s->cancel.load()) continue;
        n++;
        if (rooms && rooms->find(s->file->stem) == std::string::npos) *rooms += (rooms->empty() ? "" : ", ") + s->file->stem;
        if (t0 < 0 || s->t0 < t0) t0 = s->t0;
    }
    if (secs) *secs = t0 < 0 ? 0.0 : ImGui::GetTime() - t0;
    return n;
}

static uint32_t lightmap_msig(const std::string& bsig, const RelightJob& J);   // both: under lights_save
static bool lightmap_of(uint32_t msig, const std::string& sig, const std::array<std::string, 2>& was, const RelightJob& J);
// 20.12.2026 (S173): the lights probe's "As in the game" reads the real RoomBake (lights_probes case 110): no map is written there
static bool g_lm_probe_real = false;

int App::lightmap_state(Loaded& L) {
    if (!L.c.file) return LMS_NONE;
    const DiscFile* const f = L.c.file;
    if (gb_go_ && gb_go_room_ == f) return LMS_BAKING;
    // baking, or done and not written yet (a frame or two)
    auto baking = [&](const GameBake* b) { return b && !b->quick && b->file == f && (!b->done.load() || (b->ok && !b->taken && !b->left_tried)); };
    if (baking(gb_.get()) || baking(gw_.get())) return LMS_BAKING;
    for (auto& b : gb_left_)
        if (baking(b.get())) return LMS_BAKING;
    if (shade_busy(f)) return LMS_BAKING;   // (S199)
    fs::path lf;
    const fs::path mf = lightmap_file(*f, &lf);
    if (mf.empty()) return LMS_NONE;
    std::error_code ec;
    auto stamp = [&ec](const fs::path& p) {
        if (!fs::is_regular_file(p, ec)) return path_u8(p) + "|none|";
        return path_u8(p) + strfmt("|%lld|%llu|", (long long)fs::last_write_time(p, ec).time_since_epoch().count(), (unsigned long long)fs::file_size(p, ec));
    };
    lms_checked_ = false;
    const std::string base = lights_base_sha1();
    const std::string key = stamp(mf) + stamp(lf) + base;
    if (key != lms_key_) {
        lms_key_ = key;
        LightMapKey k;
        lms_have_ = lightmap_key(mf, k);
        lms_sig_ = k.sig;
        Bytes b;
        lms_lights_ = lms_have_ && read_file(lf, b) && sha1_hex(b.data(), b.size()) == k.lights_sha1;
        lms_base_ = k.base_sha1 == base;
    }
    if (!lms_have_) return LMS_NOT;
    // the room itself (its polygons, what of it moves, comes or goes, its textures' tone): known while the view has all of it
    const RoomEdit& E = L.ed;
    if (gb_want_f_ == f && gb_want_whole_ && !gb_want_.empty() && !base_dirty() && E.lights == E.saved.lights && E.look == E.saved.look) {
        const bool of = lightmap_of(lms_sig_, gb_want_, gb_want_was_, RelightJob());
        const uint32_t msig = lightmap_msig(gb_want_, RelightJob());
        // of this very bake, its key of files written again since (the base with numbers this room does not take, the same lights), or
        // of an older studio: the key anew, nothing baked (once a file)
        if (of && (!lms_lights_ || !lms_base_ || lms_sig_ != msig) && lms_rekey_ != key && lightmap_rename(*f, mf, lf, base, msig)) {
            lms_rekey_ = lms_key_ = key;
            lms_lights_ = lms_base_ = true;
            lms_sig_ = msig;
        }
        LmSeen& S = lms_seen_[f];
        S.serial = E.undo.empty() ? 0 : E.undo.back().serial;
        S.t = E.hist_t;
        S.key = key;
        S.ok = of;
        S.geo = shade_want();   // (S199)
    }
    if (!lms_lights_) return LMS_LIGHTS;
    if (!lms_base_) return LMS_BASE;
    const auto it = lms_seen_.find(f);
    lms_checked_ = it != lms_seen_.end() && it->second.key == key && it->second.serial == (E.undo.empty() ? 0 : E.undo.back().serial) && it->second.t == E.hist_t;
    if (lms_checked_ && !it->second.ok) return LMS_ROOM;
    return shade_ready(*f, mf) ? LMS_READY : LMS_SHADE;   // (S199) ready - both
}

// ---------------------------------------------------------------- the contact shadows of the room (26.12.2026, S199; shade.h)
bool App::shade_busy(const DiscFile* f) const {
    for (const auto& s : shades_)
        if (s->file == f && !s->cancel.load()) return true;
    return false;
}

uint64_t App::shade_want() {
    if (shade_mesh_ != gb_mesh_) {
        shade_mesh_ = gb_mesh_;
        shade_geo_ = shade_geo(gb_model_);
    }
    return shade_none_.count(shade_geo_) ? 0 : shade_geo_;
}

uint64_t App::shade_there(const fs::path& p) {
    std::error_code ec;
    const bool is = fs::is_regular_file(p, ec);
    const std::string k = path_u8(p) + (is ? strfmt("|%lld|%llu", (long long)fs::last_write_time(p, ec).time_since_epoch().count(),
                                                    (unsigned long long)fs::file_size(p, ec)) : std::string("|none"));
    if (k != shade_stamp_) {
        shade_stamp_ = k;
        shade_have_ = is ? shade_key(p) : 0;
    }
    return shade_have_;
}

// the room as the view had it last (LmSeen: its step, its files) - by its polygons; else (a part of it is shown) - whether a file is there
bool App::shade_ready(const DiscFile& f, const fs::path& mf) {
    const auto it = lms_seen_.find(&f);
    if (lms_checked_ && it != lms_seen_.end()) return shade_there(shade_file(mf)) == it->second.geo;
    return shade_there(shade_file(mf)) != 0;
}

void App::shade_go(Loaded& L, const std::vector<MTri>& VT) {
    if (!L.c.file || gb_model_.meta.empty() || g_lm_probe_real) return;
    bool own = true;
    const fs::path mf = lightmap_file(*L.c.file, nullptr, &own);
    if (mf.empty() || !own) return;   // no lights saved; the ones under a game mode - not the mode's to write
    const uint64_t geo = shade_want();
    for (auto& s : shades_)
        if (s->file == L.c.file) {
            if (s->geo == geo && !s->cancel.load()) return;   // that very bake is on
            s->cancel = 1;                                    // of the polygons before
        }
    const uint64_t have = shade_key(shade_file(mf));
    if (have == geo || !geo) {   // of these very polygons; or nothing of the room stands for good - a file of the polygons before goes
        std::error_code ec;
        if (have != geo) fs::remove(shade_file(mf), ec);
        shade_twin(*L.c.file, mf);
        return;
    }
    shades_.push_back(std::make_unique<ShadeBake>());
    ShadeBake* s = shades_.back().get();
    s->file = L.c.file;
    s->job.room = gb_model_.room;
    s->job.v12 = gb_model_.v12;
    s->job.meta = gb_model_.meta;
    s->job.sn = gb_model_.sn;
    lightmap_ids(L, gb_model_, VT, s->ids);
    s->geo = geo;
    s->t0 = ImGui::GetTime();
    s->th = std::thread([s]() {
        s->ok = shade_bake(s->job, s->ids, s->out, s->info, &s->cancel);
        s->done = 1;
    });
}

void App::shade_tick() {
    for (size_t i = 0; i < shades_.size();) {
        ShadeBake& s = *shades_[i];
        if (!s.done.load()) {
            i++;
            continue;
        }
        if (s.th.joinable()) s.th.join();
        if (s.cancel.load()) {   // let go: another image open - its room's record is gone too
            shades_.erase(shades_.begin() + (ptrdiff_t)i);
            continue;
        }
        const char* const st = s.file->stem.c_str();
        bool own = true;
        const fs::path mf = lightmap_file(*s.file, nullptr, &own);
        if (!s.ok) {
            shade_none_.insert(s.geo);
            std::error_code ec;
            if (own && !mf.empty()) fs::remove(shade_file(mf), ec);
            if (own && !mf.empty()) shade_twin(*s.file, mf);
            std::fprintf(stderr, "lights: %s - nothing of it stands for good: the game shades it live, no contact shadows baked%c", st, 10);
        } else if (mf.empty() || !own) {
            std::fprintf(stderr, "lights: %s - its contact shadows baked, no lights of its own saved: not written%c", st, 10);
        } else if (!write_file(shade_file(mf), s.out.data(), s.out.size(), WF_WHOLE)) {
            const std::string err = "Ambient occlusion not written: " + path_u8(shade_file(mf));
            const auto it = cache_.find(s.file);
            if (it != cache_.end()) it->second->ed.msg = err;
            if (lmb_.on) lmb_.fails.push_back(s.file->stem + ": " + err);
            std::fprintf(stderr, "lights: %s - %s%c", st, err.c_str(), 10);
        } else {
            if (lmb_.on) lmb_.shades++;
            shade_twin(*s.file, mf);
            std::fprintf(stderr, "lights: %s - its contact shadows baked: %d of %d polygons, %dx%d, %.0f ms (what moves, comes or goes, is left out - shaded live by the game)%c",
                         st, s.info.npatch, (int)s.job.meta.size(), s.info.W, s.info.H, s.info.ms, 10);
        }
        shades_.erase(shades_.begin() + (ptrdiff_t)i);
    }
}

// his studio: RoomBake's copy of the lights has the shadows too, as it has the map (lightmap_twin)
void App::shade_twin(const DiscFile& f, const fs::path& mf) {
    std::vector<RoomLight> v;
    RoomLook look;
    if (!lights_own_saved(f, &v, &look, nullptr)) return;
    const fs::path to = shade_file(lights_twin(f, mf, v, look)), from = shade_file(mf);
    const uint64_t k = shade_key(from);
    if (to.empty() || to == from || shade_key(to) == k) return;
    const fs::path tmp = fs::path(to).concat(".tmp");
    std::error_code ec;
    if (!k) {   // none there: none here
        fs::remove(to, ec);
        return;
    }
    if (fs::copy_file(from, tmp, fs::copy_options::overwrite_existing, ec)) fs::rename(tmp, to, ec);
    if (ec) fs::remove(tmp, ec);
}

// 22.12.2026 (S182, the review): the map there is of the very bake wanted, its key is not of the files as they are now: the key anew.
// Not the map of the lights under a game mode, not the real RoomBake's in a check
bool App::lightmap_rename(const DiscFile& f, const fs::path& mf, const fs::path& lf, const std::string& base, uint32_t msig) {
    bool own = true;
    lightmap_file(f, nullptr, &own);
    Bytes b;
    LightMapKey k;
    if (!own || g_lm_probe_real || !lightmap_key(mf, k) || !read_file(lf, b)) return false;
    k.lights_sha1 = sha1_hex(b.data(), b.size());
    k.base_sha1 = base;
    k.sig = msig;
    if (!lightmap_rekey(mf, k)) return false;
    std::fprintf(stderr, "lights: %s - its light map is of these very lights and base: its key written anew, nothing baked%c", f.stem.c_str(), 10);
    return true;
}

void App::lights_bake_row(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!L.c.file || E.lights_disc.empty() || room_st(L.c.file->stem).empty()) return;
    lights_bake_read(L);
    const ImVec4 good(0.45f, 0.85f, 0.45f, 1), warn(1.0f, 0.75f, 0.3f, 1), blue(0.55f, 0.75f, 1.0f, 1);
    std::error_code ec;
    fs::path lf;
    bool own = true;
    const fs::path mf = lightmap_file(*L.c.file, &lf, &own);
    const bool pub = bakes_in_mod(), mode = mode_on();
    const bool mod = fs::is_regular_file(room_mods_dir(*L.c.file) / "lights.json", ec);
    const bool rb = !pub && lb_have_ && lb_ok_;
    const bool game = rb && !mod && lb_made_ != "DinoCrisisME Studio";   // the game's own guess of them
    const bool dirty = !(E.lights == E.saved.lights && E.look == E.saved.look);
    const bool his = mod || (rb && !game);
    // 21.12.2026 (S177): the lights Save wrote (save_edit) - their map for the game asked now, on this page (read when the one beside
    // them is of these lights, else baked; the view's light on). 22.12.2026 (S182): and lights of his own saved with no map beside
    // them (the studio closed before this page showed, a bake let go) - once a run
    static const int missing = [] { const char* e = std::getenv("DCME_MAP_MISSING"); return !e ? -1 : *e == '1' ? 1 : 0; }();
    if (lm_want_.erase(L.c.file)) lights_bake_go(L);
    else if (his && own && !dirty && !base_dirty() && !lmb_.on && !lxc_.on && (missing < 0 ? shot_path.empty() : missing == 1) &&
             look_probe_.empty() && lights_probe_.empty() && !mf.empty() && !fs::is_regular_file(mf, ec) && lm_asked_.insert(L.c.file).second &&
             !lights_maps_busy())
        lights_bake_go(L);
    const int st = lightmap_state(L);
    {   // the log: how the room's map stands, when it changes
        static const char* const kS[] = {"no lights of its own", "ready", "baking", "not baked", "of other lights", "of the old base", "the room changed since", "ready, no contact shadows"};
        static std::string said;
        const std::string s = L.c.file->stem + strfmt(" - light map: %s%s", kS[std::clamp(st, 0, 7)], dirty ? ", its lights changed and not saved" : "");
        if (s != said) {
            said = s;
            std::fprintf(stderr, "lights: %s%c", s.c_str(), 10);
        }
    }
    if (lxc_.on || lmb_.on) {   // the rooms in turn: 17.12.2026 (S166) lights pasted (the room map); Bake all lights
        const LxCopyPair* p = lxc_.on && lxc_.i < lxc_.pairs.size() ? &lxc_.pairs[lxc_.i] : nullptr;
        const DiscFile* f = !lxc_.on && lmb_.i < lmb_.rooms.size() ? lmb_.rooms[lmb_.i] : nullptr;
        if (ImGui::Button("Stop###lmstop")) {
            if (lxc_.on) lxc_.i = lxc_.pairs.size();
            else lmb_.i = lmb_.rooms.size();
        }
        ImGui::SameLine();
        if (lxc_.on) ImGui::TextColored(warn, "Pasting lights: %d / %d%s", (int)lxc_.i + 1, (int)lxc_.pairs.size(),
                                        p ? ("  " + p->to->stem + " <- " + p->from->stem).c_str() : "");
        else ImGui::TextColored(warn, "Baking all lights: %d / %d%s", std::min((int)lmb_.i + 1, (int)lmb_.rooms.size()), (int)lmb_.rooms.size(),
                                f ? ("  " + f->stem).c_str() : "");
        return;
    }
    const bool ready = st == LMS_READY && lms_checked_ && !dirty && !base_dirty();   // lms_checked_: with all of the room in the view (else a press looks at it)
    const bool can = own && (dirty || (his && !ready) || (game && (lb_auto_ || !ready)) || (base_dirty() && (his || game)));
    ImGui::BeginDisabled(!can || (st == LMS_BAKING && !dirty));
    const bool go = ImGui::Button("Bake lights###lxbake");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (!own) ImGui::SetTooltip("%s", "This game mode has no lights of its own for the room: it takes the mod's under it");
        else if (!can) ImGui::SetTooltip("%s", ready ? "Ready: the light map and the ambient occlusion are of this room and these lights" : "The game's own lights: nothing to bake");
        else if (st == LMS_READY && !dirty && !base_dirty())
            ImGui::SetTooltip("%s", "The light map is of these lights; the view shows only a part of the room now:\n"
                                    "looks at all of it and bakes the map again if the room changed");
        else
            ImGui::SetTooltip("Saves these lights and bakes the room's light map and ambient occlusion: the game takes them ready.\n"
                              "The view follows the lamps with a quicker, coarser light meanwhile%s%s",
                              game ? "\nThe lights become yours: the game no longer makes its own guess of them" : "",
                              base_dirty() ? "\nAll rooms (base) is changed: it is saved too, and every room's map is then of the old numbers -\n"
                                             "Bake all lights bakes them again" : "");
    }
    if (go) lights_bake_press(L);
    ImGui::SameLine();
    if (ImGui::Button("Bake all lights###lmall")) lights_bake_all();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Every room with lights of its own, one after another: changed lights are saved, each light map and ambient\n"
                                "occlusion that is not ready is baked. Ready ones stay as they are. The studio can be used only for looking\n"
                                "meanwhile; Stop ends it");
    {   // 21.12.2026 (S178): what is not baked, outlined in the view (bake_outlines); (S184) beside the buttons where it fits
        const char* const sl = "Show the bake###lxbakeshow";
        const float w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize("Show the bake").x;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine();
        checkbox(sl, &bake_show_);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Outlined in the view - what is not baked into the light map as the walls are:\n"
                                    "orange - polygons you left out,\n"
                                    "violet - later versions of the room (what its first state does not put up),\n"
                                    "cyan - what moves in a room the game draws with this room's map,\n"
                                    "pink - items and enemies: the game lights all these by the room's lamps, live;\n"
                                    "white - the sky: no light falls on it, the game draws it as it was painted;\n"
                                    "green - what the game moves, shows or takes away: it takes the map's light where it stands,\n"
                                    "but leaves no shadow and no bounced light on the room, so nothing is left of it when it is gone.\n"
                                    "No outline - baked");
    }
    if (!lmb_.done.empty()) {
        ImGui::TextDisabled("%s", lmb_.done.c_str());
        if (!lmb_.fails.empty() && ImGui::IsItemHovered()) {
            std::string t;
            for (auto& s : lmb_.fails) t += s + "\n";
            ImGui::SetTooltip("%s", t.c_str());
        }
    }
    // the one line: whose lights, how their map stands
    std::string s;
    ImVec4 col = warn;
    double secs = 0;
    if (dirty) s = "Lights changed: Bake lights saves and bakes them";
    else if (st == LMS_BAKING) {
        bool light = false;
        lights_maps_busy(nullptr, &secs, &light);
        s = strfmt(light ? "Light map: baking, %.0f s" : "Ambient occlusion: baking, %.0f s", secs);
    } else if (!his && !game) {
        s = "The game's own lights";
        col = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
    } else {
        static const char* const kS[] = {"none", "ready", "baking", "not baked yet", "of other lights", "of the old base", "the room changed since",
                                         "ready, ambient occlusion not baked yet"};
        s = std::string(game ? "The game's guess of the lamps. Light map: " : "Light map: ") + kS[std::clamp(st, 0, 7)];
        if (st == LMS_READY) col = game ? blue : good;
        if (st == LMS_BASE) s += " (Bake all lights)";
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col, "%s", s.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::IsItemHovered() && !mf.empty())
        ImGui::SetTooltip("%s\n%s%s", path_u8(lf).c_str(), path_u8(mf).c_str(),
                          game ? "\n\nThe game's own guess of the lamps' shapes: in a room with glowing fixtures its shadows stay from them.\n"
                                 "Bake lights makes these lights yours: the shadows then come from the lamps" : "");
    if (!lb_err_.empty() && !pub) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(warn, "RoomBake's lights of the room do not read: %s", lb_err_.c_str());
        ImGui::PopTextWrapPos();
    }
    (void)mode;
    game_reads_line(1);   // 15.11.2026 (S67, the audit's B10): and does the game read them (its RoomBake, its new light)
    bake_row(L);   // 21.12.2026 (S178): the counts of Show the bake, the player's own polygons out of the bake
}

bool App::lights_save(Loaded& L, const fs::path& dir) {
    RoomEdit& E = L.ed;
    std::error_code ec;
    // as in the game: the file leaves mods. 22.12.2026 (S182, the audit: "after Bake lights and Save the room leaves the mod"): the
    // same as RoomBake's - his own copy of them, not the game's - the mod keeps its file (a player gets the mod, not RoomBake)
    // (S187, the review) names alone make no lights of its own: the game's lamps as they are stay the game's; RoomBake's own copy with a
    // name given - the mod's file has it
    const bool same = lights_same(E.lights, E.lights_orig) && E.look == E.look_orig;
    const bool disc = lights_same(E.lights, E.lights_disc) && E.look.is_default() && E.look.glow.empty() && E.look.dyn.empty();
    if (same && !lights_keep_ &&
        (disc || mode_on() || bakes_in_mod() || (E.lights == E.lights_orig && !fs::is_regular_file(dir / "lights.json", ec)))) {
        if (!remove_gone(dir / "lights.json")) return false;
        fs::remove(dir / "light.dclm", ec);   // (S159) its light map goes with it
        fs::remove(dir / "shade.dcao", ec);   // (S199) and its contact shadows (with other lights they stay: they are of the polygons alone)
        return true;
    }
    json j = lights_json(L.c.file->stem, E.lights);
    look_to_json(j, E.look);   // 12.11.2026 (S38h): the room's look
    // 16.12.2026 (S159): lights.json with other bytes - the light map there is of the lights before: it goes (the view's bake of
    // these lights writes the new one, lightmap_keep; the game takes no map of other lights)
    const std::string txt = j.dump(1);
    Bytes was;
    if (read_file(dir / "lights.json", was) && std::string(was.begin(), was.end()) == txt) return true;   // (S182) that very file: its map stays good
    if (!write_text(dir / "lights.json", txt, WF_DISK)) return false;
    if (!lights_map_stays(dir / "lights.json", was, dir / "light.dclm"))   // (S187) a name given: the map is of these lights still
        fs::remove(dir / "light.dclm", ec);   // (S182) after the lights are there: not saved - the old lights keep their map
    return true;
}

// ---------------------------------------------------------------- light maps ready for the game (16.12.2026, S159)
// The player: "The game must not bake on entering a room. The game should bake it all at once ... or not even compute it, just take
// the light maps ready ... at its start apply it all once and process it no more. All the static is static"; to the studio's
// proposal that the studio writes the maps and the game only applies them: "Your proposal is right. That is how it should be, do
// it". The studio bakes the map of the room it shows (My light) with the game's code; when the lights it is baked from are the ones
// saved, the map goes beside them (relight.h lightmap_write): the mod's rooms\STxxx\light.dclm by its lights.json, RoomBake\
// lights\STxxx.dclm by Bake lights' (or the auto-light's) file. The game reads them (the main session)
// where the game reads the room's lights (pt_renderer.c lj_sync): the mod's lights.json (the package the studio works in), else
// RoomBake's (Bake lights, the auto-light); the map beside it; none - "" (no such file yet)
fs::path App::lightmap_file(const DiscFile& f, fs::path* lights, bool* own) {
    std::error_code ec;
    const fs::path md = room_mods_dir(f);
    if (own) *own = true;
    if (fs::is_regular_file(md / "lights.json", ec)) {
        if (lights) *lights = md / "lights.json";
        return md / "light.dclm";
    }
    if (mode_on()) {   // 22.12.2026 (S182): the ones the game has under the mode, with their map - the mode writes none there
        if (own) *own = false;
        const fs::path u = room_under_file(f, "lights.json");
        if (!u.empty()) {
            if (lights) *lights = u;
            return u.parent_path() / "light.dclm";
        }
    }
    const fs::path d = bakes_in_mod() ? fs::path() : bake_dir();
    const std::string st = room_st(f.stem);
    if (d.empty() || st.empty() || !fs::is_regular_file(d / "lights" / u8path("ST" + st + ".json"), ec)) return fs::path();
    if (lights) *lights = d / "lights" / u8path("ST" + st + ".json");
    return d / "lights" / u8path("ST" + st + ".dclm");
}

// 16.12.2026 (S161): a map's own signature - all its bake is baked from (GameBake::sig), the map's format, its fine texel and its
// limit (S160), its points (relight_bake_tag)
static uint32_t lightmap_msig(const std::string& bsig, const RelightJob& J) {
    uint32_t m = 2166136261u;
    for (const char ch : bsig + strfmt("|DCSTLM01 1|fine %.2f %lld", J.fine, J.texmax) + relight_bake_tag()) m = (m ^ (uint8_t)ch) * 16777619u;
    return m;
}

// 22.12.2026 (S182, the audit: the maps' signature took the enemies' places, RoomBake's path and the tone file's date - an enemy
// moved or the folder copied and every map was "not yet"): the signature is of the bake alone now; a map signed by the studio up to
// S181 of the same bake (was: with RoomBake's lights, with the mod's) is good as it is
static bool lightmap_of(uint32_t msig, const std::string& sig, const std::array<std::string, 2>& was, const RelightJob& J) {
    if (msig == lightmap_msig(sig, J)) return true;
    for (const std::string& w : was)
        if (!w.empty() && msig == lightmap_msig(w, J)) return true;
    return false;
}

// (S182) the base of all rooms as its file is now: its SHA-1 ("" - none)
std::string App::lights_base_sha1() {
    const fs::path f = lights_base_in();
    std::error_code ec;
    if (f.empty() || !fs::is_regular_file(f, ec)) return std::string();
    const std::string k = path_u8(f) + strfmt("|%lld|%llu", (long long)fs::last_write_time(f, ec).time_since_epoch().count(),
                                              (unsigned long long)fs::file_size(f, ec));
    if (k != lk_sha_key_) {
        Bytes b;
        lk_sha_ = read_file(f, b) ? sha1_hex(b.data(), b.size()) : std::string();
        lk_sha_key_ = k;
    }
    return lk_sha_;
}

// (S161) the room's map file beside its saved lights and what is known of it for the bake bsig (nullptr: no lights saved)
App::LmKeep* App::lightmap_k(Loaded& L, const std::vector<RoomLight>& lights, const RoomLook& look, const std::string& bsig,
                             fs::path& mf) {
    return lightmap_k(*L.c.file, lights, look, bsig, mf);
}

// 21.12.2026 (S177): by the room's file (a map for the game the view left: lightmap_left)
App::LmKeep* App::lightmap_k(const DiscFile& f, const std::vector<RoomLight>& lights, const RoomLook& look, const std::string& bsig,
                             fs::path& mf) {
    fs::path lf;
    mf = lightmap_file(f, &lf);
    std::error_code ec;
    if (mf.empty() || lf.empty()) return nullptr;   // not saved yet
    const std::string base = lights_base_sha1();   // (S182) the base saved again is looked at again too
    const std::string fk = path_u8(lf) + strfmt("|%lld|%llu|", (long long)fs::last_write_time(lf, ec).time_since_epoch().count(),
                                                 (unsigned long long)fs::file_size(lf, ec)) + base + "|" + bsig;
    LmKeep& K = lm_keep_[path_u8(mf)];
    if (K.file_key != fk) {   // the file, the lights or the mesh changed: looked at again
        K.file_key = fk;
        K.same = false;
        K.lights_sha1.clear();
        K.base_sha1 = base;   // none: zeros in the file
        Bytes b;
        if (read_file(lf, b)) {
            K.lights_sha1 = sha1_hex(b.data(), b.size());
            std::vector<RoomLight> list;   // the bake's lights and look are the ones the file holds (the game reads the file)
            std::string err;
            const json j = json::parse(b.begin(), b.end(), nullptr, false);
            K.same = j.is_object() && lights_from_json(j, list, err) && lights_same(list, lights) && look_from_json(j) == look;   // (S187) whatever their names
        }
    }
    return &K;
}

// (S162) the bake b's map: its numbers m, its light LE, LT - the view's when it shows it, else the bake's own (a map for the game that
// finished behind the view's live light)
void App::lightmap_keep(Loaded& L, const GameBake& b, const RelightMap& m, const std::vector<uint16_t>& LE, const std::vector<float>& LT,
                        const std::vector<MTri>& VT) {
    if (!L.c.file) return;
    fs::path mf;
    LmKeep* Kp = lightmap_k(L, b.lights, b.look, b.sig, mf);
    if (!Kp) return;   // not saved yet
    LmKeep& K = *Kp;
    std::error_code ec;
    lm_last_room_ = L.c.file;   // the batch: the room settled (lm_last_res_)
    if (!K.same) {
        lm_last_res_ = -2;
        return;
    }
    bool own = true;   // (S182) the lights are the ones under a game mode: their map is not the mode's to write
    lightmap_file(*L.c.file, nullptr, &own);
    if (!own) {
        lm_last_res_ = 2;
        return;
    }
    if (!b.base_ok || b.base_sha1 != K.base_sha1) {   // (S182) baked with numbers of the base that are not the saved ones
        lm_last_res_ = -3;
        return;
    }
    // the map's own signature: all the bake is baked from (the room, its mesh, the lights, the look, the tone file - GameBake::sig)
    // and the map's format; the same - the map there is this bake's (a studio started again writes it no more)
    // (S160) and the bake's own: its fine texel and its limit (another - the maps written again); (S161) its points
    const uint32_t msig = lightmap_msig(b.sig, b.job);
    const std::string key = K.lights_sha1 + "|" + K.base_sha1 + "|" + strfmt("%08x", msig);
    if (K.written == key) {
        if (K.failed) {   // said once; Save or another bake tries again
            lm_last_res_ = -1;
            return;
        }
        if (fs::is_regular_file(mf, ec)) {
            lm_last_res_ = 2;
            return;
        }
        // the map went (Save, Bake lights): written again
    }
    K.written = key;
    K.failed = false;
    K.sig.clear();
    LightMapKey have;
    if (lightmap_key(mf, have) && lightmap_of(have.sig, b.sig, b.sig_was, b.job) && lightmap_named(*L.c.file, mf, have, K, msig)) {
        K.sig = b.sig;
        lm_last_res_ = 2;
        lightmap_twin(*L.c.file, mf, b.lights, b.look);
        return;
    }
    const RelightJob& J = b.job;
    std::vector<LightMapPoly> id;   // (S177) each polygon's record (lightmap_ids)
    lightmap_ids(L, J, VT, id);
    LightMapKey nk;
    nk.lights_sha1 = K.lights_sha1;
    nk.base_sha1 = K.base_sha1;
    nk.sig = msig;
    nk.npatch = m.npatch;
    std::string err;
    if (g_lm_probe_real) {   // (S173) the probe reads the real RoomBake: its map is not written there (a later bake writes it)
        K.written.clear();
        return;
    }
    if (!lightmap_write(mf, J, id, m.W, m.H, m.TH, m.tau, LE, LT, nk, err)) {
        K.failed = true;
        lm_last_res_ = -1;
        lm_last_err_ = err;
        L.ed.msg = "Light map not written: " + err;
        return;
    }
    K.sig = b.sig;
    lm_last_res_ = 1;
    lightmap_twin(*L.c.file, mf, b.lights, b.look);
}

// 22.12.2026 (S182, the review): the map there is the very bake wanted (its signature is): its key as it is, or written anew when it
// is not of the files as they are now (the same lights saved again, the base with numbers this room does not take, an older studio's
// signature). false - it could not be: the map is to be written
bool App::lightmap_named(const DiscFile& f, const fs::path& mf, const LightMapKey& have, const LmKeep& K, uint32_t msig) {
    if (have.lights_sha1 == K.lights_sha1 && have.base_sha1 == K.base_sha1 && have.sig == msig) return true;
    fs::path lf;
    return !lightmap_file(f, &lf).empty() && lightmap_rename(f, mf, lf, K.base_sha1, msig);
}

// (S182, the review) his studio: the lights' copy in RoomBake has the map too - the dev game with the mod off reads that one (Bake
// lights let its map go and wrote the mod's alone): the mod's map under the key of RoomBake's file, when that file has these lights
fs::path App::lights_twin(const DiscFile& f, const fs::path& mf, const std::vector<RoomLight>& lights, const RoomLook& look, Bytes* bytes) {
    if (bakes_in_mod() || mode_on() || g_lm_probe_real) return fs::path();
    const fs::path d = bake_dir();
    const std::string st = room_st(f.stem);
    if (d.empty() || st.empty()) return fs::path();
    const fs::path lf = d / "lights" / u8path("ST" + st + ".json"), to = d / "lights" / u8path("ST" + st + ".dclm");
    std::error_code ec;
    if (to == mf || !fs::is_regular_file(lf, ec)) return fs::path();
    Bytes b;
    if (!read_file(lf, b)) return fs::path();
    const json j = json::parse(b.begin(), b.end(), nullptr, false);
    std::vector<RoomLight> v;
    std::string err;
    if (!j.is_object() || lx_str(j, "made_by") != "DinoCrisisME Studio" || !lights_from_json(j, v, err) || !lights_same(v, lights) || !(look_from_json(j) == look)) return fs::path();
    if (bytes) *bytes = b;
    return to;
}

void App::lightmap_twin(const DiscFile& f, const fs::path& mf, const std::vector<RoomLight>& lights, const RoomLook& look) {
    Bytes b;
    const fs::path to = lights_twin(f, mf, lights, look, &b);
    if (to.empty()) return;
    std::error_code ec;
    LightMapKey k, have;
    if (!lightmap_key(mf, k)) return;
    k.lights_sha1 = sha1_hex(b.data(), b.size());
    if (lightmap_key(to, have) && have.lights_sha1 == k.lights_sha1 && have.base_sha1 == k.base_sha1 && have.sig == k.sig) return;   // there already
    const fs::path tmp = fs::path(to).concat(".tmp");
    if (!fs::copy_file(mf, tmp, fs::copy_options::overwrite_existing, ec) || !lightmap_rekey(tmp, k)) {
        fs::remove(tmp, ec);
        return;
    }
    fs::rename(tmp, to, ec);
    if (ec) fs::remove(tmp, ec);
}

// 21.12.2026 (S177): each polygon's record of the room as the game sees it - the view's triangles, their polygons (gb_poly_) and the
// piece copies the build put into the room (lightmap_keep when it writes; a map for the game when its bake starts, lights_game)
void App::lightmap_ids(Loaded& L, const RelightJob& J, const std::vector<MTri>& VT, std::vector<LightMapPoly>& id) {
    const size_t tot = J.meta.size();
    // which record of the room each polygon of the map is, as the game sees it (0x100000 + its offset in the room block); a polygon
    // of a piece's copy - its record in the copy the build put into the room the game reads (piece_copies_of: the copy's group at
    // addr, its triangles right after the group's 12 bytes, then its quads); a quad's half without its pair - which half
    std::map<uint32_t, PieceCopyPut> copies;   // by the copy's key (piece_copy_gp)
    {
        std::map<std::string, PieceCopyPut> put;
        std::string e2;
        if (piece_copies_of(L, put, e2))
            for (auto& kv : put)
                if (kv.second.in_room && !kv.second.unbuilt) copies[piece_copy_gp(kv.first)] = kv.second;
    }
    // an item's model the view shows (pick_fill kind 2): none of the room's records (rec 0)
    const bool whose = sel_.k != K_DISPLAY && pick_f_ == L.c.file && pick_tris_.size() >= VT.size();
    id.assign(tot, LightMapPoly());
    std::vector<uint8_t> got(tot, 0);
    for (size_t i = 0; i < VT.size() && i < gb_poly_.size(); i++) {
        const int k = gb_poly_[i];
        if (k <= 0 || (size_t)k > tot || got[(size_t)k - 1]) continue;
        got[(size_t)k - 1] = 1;
        if (whose && pick_tris_[i].kind >= 2) continue;
        const MTri& t = VT[i];
        LightMapPoly& p = id[(size_t)k - 1];
        p.live = (size_t)k <= gb_live_.size() ? gb_live_[(size_t)k - 1] : 0;   // (S194)
        const bool quad = (J.meta[(size_t)k - 1] & 4u) != 0;
        p.half = quad ? 0 : (t.part == 1 || t.part == 2) ? t.part : 0;
        if (t.group == 0xFFFF) {
            const auto c = t.cgp ? copies.find(t.cgp) : copies.end();
            if (c != copies.end())
                p.rec = t.part ? ((c->second.addr + 12u + 40u * c->second.nt) & 0x1FFFFFFFu) + 52u * t.ci
                               : ((c->second.addr + 12u) & 0x1FFFFFFFu) + 40u * t.ci;
        } else {
            p.rec = 0x100000u + t.rec;
        }
    }
}

// (S177) DCME_MAP_LEFT=0 - a map for the game the view leaves before its bake ends is cancelled, as before
static bool map_left_on() {
    static const int v = [] {
        const char* e = std::getenv("DCME_MAP_LEFT");
        return e && *e == '0' ? 0 : 1;
    }();
    return v != 0;
}

// 21.12.2026 (S177, the game session for the player: "somewhere the maps are not baked, though they were re-baked many times" - ten
// rooms whose lights he saved 20.12 had no map: a map for the game was written only while the room's Light sources page still showed
// it when its bake ended): a map for the game left before its bake ended (another room, another page, the view's live light, the
// studio closing) - written from its own arrays and the records known when it started, beside its room's saved lights when they are
// the ones it baked (as lightmap_keep); once
void App::lightmap_left(GameBake& b) {
    if (!map_left_on() || b.left_tried || !b.ids_ok || !b.file || b.quick || b.taken || !b.done.load() || !b.ok) return;
    b.left_tried = true;
    const char* st = b.file->stem.c_str();
    // (the review) a batch or a paste waiting for this room: how it ended (it waited 5 minutes for a map written here)
    auto said = [&](int r) {
        if (!lmb_.on && !lxc_.on) return;
        if (r == -2 && gb_ && gb_.get() != &b && gb_->file == b.file && !gb_->quick && !gb_->taken) return;   // a newer bake of the room is on
        lm_last_room_ = b.file;
        lm_last_res_ = r;
    };
    fs::path mf;
    LmKeep* Kp = lightmap_k(*b.file, b.lights, b.look, b.sig, mf);
    if (!Kp) {
        std::fprintf(stderr, "lights: %s - a light map for the game finished after the view left it: no lights saved, not written%c", st, 10);
        return;
    }
    LmKeep& K = *Kp;
    if (!K.same) {
        std::fprintf(stderr, "lights: %s - a light map for the game finished after the view left it: its lights are not the saved ones, "
                             "not written%c", st, 10);
        said(-2);
        return;
    }
    bool own = true;   // (S182) as lightmap_keep
    lightmap_file(*b.file, nullptr, &own);
    if (!own) {
        said(2);
        return;
    }
    if (!b.base_ok || b.base_sha1 != K.base_sha1) {
        std::fprintf(stderr, "lights: %s - a light map for the game finished after the view left it: the base of all rooms it took is not "
                             "the saved one, not written%c", st, 10);
        said(-3);
        return;
    }
    const uint32_t msig = lightmap_msig(b.sig, b.job);
    const std::string key = K.lights_sha1 + "|" + K.base_sha1 + "|" + strfmt("%08x", msig);
    std::error_code ec;
    LightMapKey have;
    if ((K.written == key && !K.failed && fs::is_regular_file(mf, ec)) ||
        (lightmap_key(mf, have) && lightmap_of(have.sig, b.sig, b.sig_was, b.job) && lightmap_named(*b.file, mf, have, K, msig))) {
        K.written = key;   // that very map there already
        K.failed = false;
        K.sig = b.sig;
        said(2);
        lightmap_twin(*b.file, mf, b.lights, b.look);
        return;
    }
    if (g_lm_probe_real) return;   // (S173) the probe that reads the real RoomBake writes no map there
    K.written = key;
    K.failed = false;
    K.sig.clear();
    LightMapKey nk;
    nk.lights_sha1 = K.lights_sha1;
    nk.base_sha1 = K.base_sha1;
    nk.sig = msig;
    nk.npatch = b.map.npatch;
    std::string err;
    if (!lightmap_write(mf, b.job, b.ids, b.map.W, b.map.H, b.map.TH, b.map.tau, b.map.E, b.map.T, nk, err)) {
        K.failed = true;
        std::fprintf(stderr, "lights: %s - a light map for the game finished after the view left it, not written: %s%c", st, err.c_str(), 10);
        lm_last_err_ = err;
        said(-1);
        return;
    }
    K.sig = b.sig;
    said(1);
    lightmap_twin(*b.file, mf, b.lights, b.look);
    std::fprintf(stderr, "lights: %s - its light map for the game finished after the view left it, written: %s%c", st, path_u8(mf).c_str(), 10);
}

// (S177) a bake making room for another: a map for the game asked on the Light sources page (its room and records known) is not
// cancelled - it finishes behind the view (gb_left_) and is written; the view's live light, the checks' bakes, a map the view took
// (lightmap_keep writes that one there) - cancelled as before
void App::gb_leave(std::unique_ptr<GameBake>& p) {
    if (!p) return;
    if (p->ids_ok && !p->quick && !p->taken && !p->left_tried && map_left_on()) {
        gb_left_.push_back(std::move(p));
        return;
    }
    p->cancel = 1;
    gb_old_.push_back(std::move(p));
}

// (S177) each frame: the maps for the game left behind that ended - written, then let go; the newest bake and the one finishing behind
// the live light too while no room's view comes to them (a page with no view, the light off)
void App::lightmap_left_tick() {
    shade_tick();   // (S199)
    for (size_t i = 0; i < gb_left_.size();) {
        GameBake& b = *gb_left_[i];
        if (!b.done.load()) {
            i++;
            continue;
        }
        if (b.th.joinable()) b.th.join();
        lightmap_left(b);
        gb_left_.erase(gb_left_.begin() + (ptrdiff_t)i);
    }
    if (ImGui::GetTime() - gb_seen_t_ > 0.5) {
        if (gb_) lightmap_left(*gb_);
        if (gw_) lightmap_left(*gw_);
    }
}

// 16.12.2026 (S161): the bake of the view's mesh with these lights and look (GameBake's job: the room's look, rl_job_new)
RelightJob App::lights_job(const std::vector<RoomLight>& lights, const RoomLook& look, int room, int src) {
    RelightJob j = gb_model_;
    relight_lights(lights, j);
    relight_game_defaults(j);
    j.shadow = look.shadow;   // 12.11.2026 (S38h): the room's look (rl_job_new)
    j.painted = look.painted;
    j.smooth = look.smooth;
    if (look.bounce >= 0.f) j.bounce = std::min(look.bounce, 0.95f);
    if (look.bounces >= 0.f) j.bounces = (int)std::lround(std::min(look.bounces, 8.f));   // (S153)
    for (int q = 0; q < 3; q++) j.amb[q] *= look.ambient;   // (S123) the ambient light x
    j.falloff = look.falloff;   // (S161)
    j.room = room;
    j.src = src;
    j.bake_dir = path_u8(bake_dir());
    return j;
}

// 16.12.2026 (S161): this room's light map now (lights_game: read when the one beside its saved lights is of these, else baked);
// the view's light on, My light when it shows no map
void App::lights_bake_go(Loaded& L) {
    gb_go_ = true;
    gb_go_room_ = L.c.file;
    gb_tried_.clear();
    lights_lit_ = true;
    const int vm = light_view();
    if (vm != 0 && vm != 6 && vm != 7) lights_lit_mode_ = 0;
}

// 16.12.2026 (S162): the view's bake makes room for another one. keep: a map for the game still baking (Bake lights, Bake this room)
// finishes behind the view's live light (gw_: written when done, not shown; an older one there is cancelled); else - and a live light,
// a bake of another mesh, the checks' bakes - cancelled
void App::gb_retire(bool keep) {
    if (!gb_) return;
    if (keep && !gb_->quick && !gb_->done.load() && gb_->mesh == gb_mesh_ && look_probe_.empty() && lights_probe_.empty()) {
        gb_leave(gw_);   // (S177) an older one: finishes behind and is written when its records are known, else cancelled
        gw_ = std::move(gb_);
        return;
    }
    gb_leave(gb_);   // (S177) a map for the game asked on the Light sources page finishes behind; else cancelled
}

// 16.12.2026 (S161): the room shown with no map of its mesh, or asked for its map: the map written beside its saved lights, when it is
// of this very bake (its signature: the lights, the look, the mesh, the bake's own), is read into the view - nothing baked
bool App::lightmap_load(Loaded& L, const std::vector<RoomLight>& lights, const RoomLook& look, const RelightJob& J, const std::string& sig,
                        const std::array<std::string, 2>& was) {
    if (!L.c.file || J.meta.empty()) return false;
    fs::path mf;
    LmKeep* K = lightmap_k(L, lights, look, sig, mf);
    std::error_code ec;
    if (!K || !K->same || !fs::is_regular_file(mf, ec)) return false;
    const uint32_t msig = lightmap_msig(sig, J);
    LightMapKey have;
    if (!lightmap_key(mf, have) || !lightmap_of(have.sig, sig, was, J) || base_dirty()) return false;
    const bool named = have.lights_sha1 == K->lights_sha1 && have.base_sha1 == K->base_sha1;   // as the game takes it
    if (!lightmap_named(*L.c.file, mf, have, *K, msig) && !named) return false;
    int W = 0, H = 0, TH = 0;
    float tau = 0.f;
    std::vector<uint16_t> E;
    std::vector<float> T;
    std::string err;
    if (!lightmap_read(mf, (int)J.meta.size(), W, H, TH, tau, E, T, err)) return false;
    // a bake of other lights (or of another room), or a live light, goes: the map read is the view's now; (S162) a map for the game
    // still baking finishes behind it (gb_retire: gw_)
    if (gb_ && (gb_->sig != sig || gb_->quick)) gb_retire(true);
    gb_loaded_ = true;
    gb_mapquick_ = false;
    gb_mapsig_ = sig;
    gb_mapmesh_ = gb_mesh_;
    gb_of_ = {L.c.file, lights, look};   // (S195)
    gb_light_.W = W;
    gb_light_.H = H;
    gb_light_.TH = TH;
    gb_light_.E = std::move(E);
    gb_light_.T = std::move(T);
    gb_light_.poly = gb_poly_;
    relight_live_row(J, gb_light_.E, gb_light_.live);          // (S182) the lamps for what the map has no place for
    for (int q = 0; q < 3; q++) gb_light_.amb[q] = J.amb[q];   // (S125c) a back's light: the ambient x the room look's
    gb_map_ = RelightMap();
    gb_map_.W = W;
    gb_map_.H = H;
    gb_map_.TH = TH;
    gb_map_.tot = (int)J.meta.size();
    gb_map_.tau = tau;
    gb_map_.npatch = have.npatch;
    K->written = K->lights_sha1 + "|" + K->base_sha1 + "|" + strfmt("%08x", msig);
    K->failed = false;
    K->sig = sig;
    lm_last_room_ = L.c.file;
    lm_last_res_ = 2;
    if (lmb_.on) lightmap_twin(*L.c.file, mf, lights, look);
    return true;
}

// 22.12.2026 (S182): Bake all lights (it was "Light maps: all rooms")
void App::lights_bake_all() {
    if (lmb_.on || lxc_.on) return;
    std::error_code ec;
    lmb_ = LmBatch();
    lmb_.back = sel_;
    lmb_.lit_back = lights_lit_;
    lmb_.mode_back = lights_lit_mode_;
    // the lights changed in any room, and the base of them all, first: a map is of saved ones
    for (auto& kv : cache_) {
        Loaded& R = *kv.second;
        if (!R.c.is_room || !R.c.file || !R.ed.loaded || (R.ed.lights == R.ed.saved.lights && R.ed.look == R.ed.saved.look)) continue;
        if (!lights_store(R, lmb_.mod)) lmb_.fails.push_back(R.c.file->stem + ": " + R.ed.msg);
    }
    if (base_dirty()) {
        std::string err;
        if (!lights_base_save(err)) lmb_.fails.push_back("the base of all rooms: " + err);
    }
    const fs::path bd = bakes_in_mod() ? fs::path() : bake_dir();
    for (const DiscFile& f : disc_.files) {
        if (f.cat != "rooms" || f.stream || room_st(f.stem).empty()) continue;
        const bool mod = fs::is_regular_file(room_mods_dir(f) / "lights.json", ec);
        const bool rb = !bd.empty() && fs::is_regular_file(bd / "lights" / u8path("ST" + room_st(f.stem) + ".json"), ec);
        if (mod || rb) lmb_.rooms.push_back(&f);
    }
    if (const char* only = std::getenv("DCME_BATCH_ONLY")) {   // the checks: these rooms alone ("ST101,ST104")
        const std::string o = only;
        lmb_.rooms.erase(std::remove_if(lmb_.rooms.begin(), lmb_.rooms.end(), [&](const DiscFile* f) { return o.find(f->stem) == std::string::npos; }), lmb_.rooms.end());
    }
    lmb_.on = !lmb_.rooms.empty();
    if (!lmb_.on) {
        lmb_.done = "no room has lights of its own";
    }
}

void App::lightmap_batch_tick() {
    // 22.12.2026 (S182, checks): DCME_MAP_STATES=<file> - every room with lights of its own looked at in turn, nothing baked or saved:
    // how its light map stands (lightmap_state) into the file; DCME_MAP_PART=k/n - each n-th room from the k-th
    static const char* const states = std::getenv("DCME_MAP_STATES");
    static int states_n = 0;
    if (states && *states && !states_n && !lmb_.on && frame_no > 30 && !job_ && lib_.ready.load()) {
        states_n = 1;
        lmb_ = LmBatch();
        lmb_.back = sel_;
        lmb_.lit_back = lights_lit_;
        lmb_.mode_back = lights_lit_mode_;
        int k = 0, m = 1, at = 0;
        if (const char* p = std::getenv("DCME_MAP_PART")) sscanf(p, "%d/%d", &k, &m);
        for (const DiscFile& f : disc_.files)
            if (f.cat == "rooms" && !f.stream && !lightmap_file(f).empty() && at++ % std::max(m, 1) == k) lmb_.rooms.push_back(&f);
        lmb_.on = !lmb_.rooms.empty();
        write_text(u8path(states), "");
    }
    if (!lmb_.on) return;
    const double now = ImGui::GetTime();
    if (states && *states && states_n == 1 && lmb_.i < lmb_.rooms.size()) {
        const DiscFile* f = lmb_.rooms[lmb_.i];
        if (lmb_.phase == 0) {
            Sel s;
            s.f = f;
            s.k = K_LIGHTS;
            if (sel_ != s) select(s);
            lights_lit_ = true;
            lights_lit_mode_ = 0;
            gb_want_f_ = nullptr;
            lmb_.phase = 1;
            lmb_.t0 = now;
            return;
        }
        Loaded* L = load(f);
        if (L && gb_want_f_ == f && gb_want_whole_ && !gb_want_.empty()) {
            static const char* const kS[] = {"none", "ready", "baking", "not baked", "other lights", "old base", "room changed", "no shade"};
            const int st = lightmap_state(*L);
            lmb_.states += strfmt("%s\t%s\t%s\tout %d\tcomes %d\tof %d\n", f->stem.c_str(), kS[std::clamp(st, 0, 7)],
                                  path_u8(lightmap_file(*f)).c_str(), (int)std::count_if(gb_model_.meta.begin(), gb_model_.meta.end(), [](uint8_t v) { return (v & 64u) != 0; }),
                                  (int)std::count_if(gb_model_.meta.begin(), gb_model_.meta.end(), [](uint8_t v) { return (v & 128u) != 0; }), (int)gb_model_.meta.size());
        } else if (L && now - lmb_.t0 < 10.0) return;
        else lmb_.states += f->stem + "\tno view in 10 s\n";
        lmb_.i++;
        lmb_.phase = 0;
        if (lmb_.i >= lmb_.rooms.size()) {
            write_text(u8path(states), lmb_.states);
            states_n = 2;
        }
        return;
    }
    if (lmb_.i >= lmb_.rooms.size()) {   // all done (or Stop): the page and the view's light as they were
        lmb_.on = false;
        lights_lit_ = lmb_.lit_back;
        lights_lit_mode_ = lmb_.mode_back;
        if (lmb_.back.f && sel_ != lmb_.back) select(lmb_.back);
        if (lmb_.mod) start_convert();   // (S182) the lights.json written: the game's own tables of lamps
        lmb_.done = strfmt("%d baked", lmb_.written) + (lmb_.kept ? strfmt(", %d were ready", lmb_.kept) : std::string()) +
                    (lmb_.shades ? strfmt(", ambient occlusion of %d", lmb_.shades) : std::string()) +
                    (lmb_.failed || !lmb_.fails.empty() ? strfmt(", %d not baked", std::max(lmb_.failed, (int)lmb_.fails.size())) : std::string());
        return;
    }
    const DiscFile* f = lmb_.rooms[lmb_.i];
    auto next = [&]() {
        lmb_.i++;
        lmb_.phase = 0;
    };
    if (lmb_.phase == 0) {   // the room's Light sources page, My light
        Sel s;
        s.f = f;
        s.k = K_LIGHTS;
        if (sel_ != s) select(s);
        lights_lit_ = true;
        lights_lit_mode_ = 0;
        if (Loaded* R = load(f)) {   // (S182) his lights that are in RoomBake alone go into the mod too, before their map
            ensure_edit(*R);
            lb_file_.clear();
            if (lights_game_src(*R) >= 2 && !lights_store(*R, lmb_.mod)) {
                lmb_.failed++;
                lmb_.fails.push_back(f->stem + ": " + R->ed.msg);
                next();
                return;
            }
        }
        lm_last_room_ = nullptr;
        gb_go_ = true;   // (S161) its map: read (the one beside its saved lights, of these) or baked
        gb_go_room_ = f;
        gb_tried_.clear();
        lmb_.phase = 1;
        lmb_.t0 = now;
        return;
    }
    Loaded* L = load(f);
    if (!L || sel_.f != f) {
        lmb_.failed++;
        lmb_.fails.push_back(f->stem + ": " + T("not opened", "не открылась"));
        next();
        return;
    }
    if (lights_game_src(*L) == 0) {   // lights of the game's own guess (auto-types): the game bakes no map of them
        lmb_.none++;
        next();
        return;
    }
    if (lm_last_room_ == f && !shade_busy(f)) {   // (S199) and its contact shadows
        if (lm_last_res_ == 1) lmb_.written++;
        else if (lm_last_res_ == 2) lmb_.kept++;
        else {
            lmb_.failed++;
            lmb_.fails.push_back(f->stem + ": " + (lm_last_res_ == -2   ? std::string("its lights are not the saved ones (Save first)")
                                                   : lm_last_res_ == -3 ? std::string("the base of all rooms is not the saved one")
                                                                        : lm_last_err_));
        }
        next();
        return;
    }
    if (now - lmb_.t0 > 300.0) {   // (S161) a big room's bake with its texels' own points
        lmb_.failed++;
        lmb_.fails.push_back(f->stem + ": " + T("no map in 5 min", "карты нет за 5 мин"));
        next();
    }
}

// ---------------------------------------------------------------- 17.12.2026 (S166) the lights of rooms copied (the room map)
// The player: "rooms repeat in this game ... the lighting of one room carried over to another such room, its automatic lights all
// removed and the new ones from the room I copy from put in ... copy from any one room onto any other room - I just point, Ctrl+C,
// Ctrl+V ... and a floor onto a floor at once, all the matching rooms; a room that is not there is just not copied" (ui_map.cpp
// lights_copy_keys, lights_copy_window). A target shown on its Light sources page: its lamps (the game's table and his) and its
// look go, the source's come in - a lamp of the source's table stays that record where the target's table has the same lamp there
// (the same place), else it is a new one; the source's emissive areas only into the same room (map_same_room: they are of its own
// textures - in another room the target's own stay); a step of its Undo (the room kept in memory: RoomEdit::keep); then as Bake
// lights: RoomBake\lights\STxxx.json and its light map (the mod's lights.json of the lights before goes - the bake has these). A
// public studio: the package's lights.json (Save) and the map beside it

// the room's own lights as saved: the mod's lights.json, else RoomBake's of Bake lights (not the auto-light's, not auto-types)
bool App::lights_own_saved(const DiscFile& f, std::vector<RoomLight>* v, RoomLook* look, std::string* where) {
    json j;
    std::vector<RoomLight> list;
    std::string err;
    std::error_code ec;
    const fs::path m = room_mods_dir(f) / "lights.json";
    if (fs::is_regular_file(m, ec) && lx_read(m, j) && lights_from_json(j, list, err)) {
        if (v) *v = list;
        if (look) *look = look_from_json(j);
        if (where) *where = bake_where(m);
        return true;
    }
    const std::string st = room_st(f.stem);
    const fs::path b = st.empty() ? fs::path() : room_bake_in(st, "lights");
    if (!b.empty() && fs::is_regular_file(b, ec) && lx_read(b, j) && lx_str(j, "made_by") == "DinoCrisisME Studio" &&
        lights_from_json(j, list, err)) {
        if (v) *v = list;
        if (look) *look = look_from_json(j);
        if (where) *where = bake_where(b);
        return true;
    }
    return false;
}

// the room's lights as its Light sources page has them now (its edits not saved too), its look, its table's lamps; what: whose
bool App::lights_room_now(const DiscFile& f, LxCopyPair& p, std::string* what) {
    Loaded* L = load(&f);
    if (!L || !L->c.is_room || !L->c.file) return false;
    ensure_edit(*L);
    lights_poll(*L, true);   // (S204)
    p.v = L->ed.lights;
    p.look = L->ed.look;
    p.disc = L->ed.lights_disc;
    if (what) {
        const int src = lights_game_src(*L);
        *what = L->ed.dirty_lights ? T("yours, edits not saved too", "твои, с несохранёнными правками")
                : src == 3         ? T("yours (Save)", "твои (Save)")
                : src == 2         ? T("yours (Bake lights)", "твои (Bake lights)")
                : src == 1         ? T("the game's auto-light", "автосвет игры")
                                   : T("the game's table", "таблица игры");
    }
    return !p.v.empty();
}

void App::lights_copy_start(const std::vector<LxCopyPair>& pairs) {
    if (pairs.empty() || lxc_.on || lmb_.on) return;
    lxc_ = LxCopyRun();
    lxc_.pairs = pairs;
    lxc_.lit_back = lights_lit_;
    lxc_.mode_back = lights_lit_mode_;
    lxc_.on = true;
    lxc_line_.clear();
    std::fprintf(stderr, "lights copy: %d rooms%c", (int)pairs.size(), 10);
}

void App::lights_copy_tick() {
    if (!lxc_.req.empty() && disc_.is_open() && !lxc_.on && !lmb_.on) {   // --lights-copy "ST10E>ST114;ST303>ST703" (the checks)
        std::vector<LxCopyPair> pairs;
        auto room = [&](const std::string& s) -> const DiscFile* {
            for (const DiscFile& f : disc_.files)
                if (f.cat == "rooms" && !f.stream && upper(f.stem) == upper(s)) return &f;
            return nullptr;
        };
        size_t a = 0;
        const std::string q = lxc_.req;
        while (a <= q.size()) {
            size_t b = q.find(';', a);
            if (b == std::string::npos) b = q.size();
            const std::string it = q.substr(a, b - a);
            const size_t gt = it.find('>');
            if (gt != std::string::npos) {
                LxCopyPair p;
                p.from = room(it.substr(0, gt));
                p.to = room(it.substr(gt + 1));
                if (p.from && p.to && p.from != p.to) pairs.push_back(p);
            }
            a = b + 1;
        }
        lxc_.req.clear();
        lights_copy_start(pairs);
        return;
    }
    if (!lxc_.on) return;
    const double now = ImGui::GetTime();
    if (lxc_.i >= lxc_.pairs.size()) {   // all done (or Stop): the map again, the view's light as it was
        lxc_.on = false;
        lights_lit_ = lxc_.lit_back;
        lights_lit_mode_ = lxc_.mode_back;
        lxc_.done = strfmt("%s %d%s", T("Lights pasted:", "Свет вставлен:"), lxc_.copied,
                           lxc_.failed ? strfmt(", %s %d", T("not done", "не вышло"), lxc_.failed).c_str() : "");
        std::fprintf(stderr, "lights copy: done %d, failed %d%c", lxc_.copied, lxc_.failed, 10);
        for (const std::string& s : lxc_.fails) std::fprintf(stderr, "lights copy: %s%c", s.c_str(), 10);
        if (lxc_.mod) start_convert();   // (S182) the lights.json written: the game's own tables of lamps
        yours_dirty_ = true;
        map_tab_ = true;   // the map again (as map_open; read once - its plates are as they were)
        pick_folder(kPageMap);
        if (!map_have_) map_want_ = true;
        return;
    }
    const DiscFile* from = lxc_.pairs[lxc_.i].from;
    const DiscFile* to = lxc_.pairs[lxc_.i].to;
    auto next = [&]() {
        lxc_.i++;
        lxc_.phase = 0;
    };
    auto fail = [&](const std::string& why) {
        lxc_.failed++;
        lxc_.fails.push_back(to->stem + " <- " + from->stem + ": " + why);
        next();
    };
    if (lxc_.phase == 0) {   // the target's Light sources page, My light
        Sel s;
        s.f = to;
        s.k = K_LIGHTS;
        if (sel_ != s) select(s);
        lights_lit_ = true;
        lights_lit_mode_ = 0;
        lxc_.phase = 1;
        lxc_.t0 = now;
        return;
    }
    if (lxc_.phase == 1) {   // its lights and look - the source's; Bake lights
        LxCopyPair src;
        if (lxc_.pairs[lxc_.i].snap) src = lxc_.pairs[lxc_.i];   // as Ctrl+C took them
        else if (!lights_room_now(*from, src, nullptr)) {
            fail(T("the source has no lights or did not open", "у источника нет ламп или он не открылся"));
            return;
        }
        if (src.v.empty()) {
            fail(T("the source has no lights", "у источника нет ламп"));
            return;
        }
        Loaded* L = load(to);
        if (!L || sel_.f != to || !L->c.is_room || !L->c.file) {
            fail(T("not opened", "не открылась"));
            return;
        }
        ensure_edit(*L);
        RoomEdit& E = L->ed;
        auto rec = [](const std::vector<RoomLight>& t, int g) -> const RoomLight* {
            for (const RoomLight& l : t)
                if (l.game == g) return &l;
            return nullptr;
        };
        // 25.12.2026 (S197, the player: "from floor 6 to stage 8 I moved the light, but the settings of the emissive polygons did not come",
        // "move the emissive polygons from ST605 to ST615"): what the light keeps by the source room's own numbers - its emissive areas, his
        // dynamic polygons, the pieces the lamps hang on - as the target has them (roomtwin.h)
        Loaded* F = load(from);
        L = load(to);   // (the source read just now may have let go of an old room; the one shown stays)
        if (!F || !L) {
            fail(T("not opened", "не открылась"));
            return;
        }
        const RoomTwin twin = room_twin(F->c, L->c);
        RoomLook look = src.look;
        std::vector<RoomLight> v = src.v;
        const TwinMoved moved = twin_move(twin, F->c, L->c, look, v);
        int fresh = 0;
        for (RoomLight& l : v) l.uid = 0;   // (S204) new lamps of this room, not the ones with these numbers here
        for (RoomLight& l : v) {   // a record of the source's table stays that record only where the target's is the same lamp
            if (l.game < 0) continue;
            const RoomLight* a = rec(src.disc, l.game);
            const RoomLight* b = rec(E.lights_disc, l.game);
            if (!a || !b || a->pos[0] != b->pos[0] || a->pos[1] != b->pos[1] || a->pos[2] != b->pos[2]) {
                l.game = LG_NEW;
                fresh++;
            }
        }
        const bool same = map_same_room(from->stem, to->stem) || twin.same();
        if (!same) look.glow = E.look.glow;   // another room: its own emissive areas stay (the source's are of its own textures)
        {   // (S182) his dynamic polygons are the room's own marks: the target's stay, the same room's come in too
            std::vector<GlowPoly> d = E.look.dyn;
            if (same) d.insert(d.end(), look.dyn.begin(), look.dyn.end());
            std::sort(d.begin(), d.end());
            d.erase(std::unique(d.begin(), d.end()), d.end());
            look.dyn = d;
        }
        room_flush(*L);   // a change of the target not recorded yet: its own step first
        E.lights = v;
        E.look = look;
        E.hist_next = "Lights from " + from->stem;
        E.keep = true;   // its Undo kept while the studio is open (the room not let go of the memory)
        room_flush(*L);
        lm_last_room_ = nullptr;
        if (!lights_store(*L, lxc_.mod)) {   // (S182) as Bake lights: the mod's lights.json (and RoomBake's copy), the map of these lights now
            fail(E.msg);
            return;
        }
        lights_bake_go(*L);
        E.msg = strfmt("Lights from %s: %d light%s%s%s", from->stem.c_str(), (int)v.size(), v.size() == 1 ? "" : "s",
                       fresh ? strfmt(", %d of them new to this room's table", fresh).c_str() : "", same ? "" : " (another room: its emissive areas kept)");
        std::fprintf(stderr, "lights copy: %s <- %s, %d lights (%d new to its table), %s: %d of %d polygons there; emissive areas %d of %d, polygons of them %d, not there %d%c",
                     to->stem.c_str(), from->stem.c_str(), (int)v.size(), fresh, same ? "the same room" : "another room", (int)twin.pairs.size(), twin.polys,
                     same ? moved.areas : 0, (int)src.look.glow.size(), same ? moved.polys : 0, same ? moved.lost_polys : 0, 10);
        lxc_.phase = 2;
        lxc_.t0 = now;
        return;
    }
    if (lm_last_room_ == to && !shade_busy(to)) {   // its map; (S199) its contact shadows
        if (lm_last_res_ == 1 || lm_last_res_ == 2) lxc_.copied++;
        else {
            lxc_.failed++;
            lxc_.fails.push_back(to->stem + " <- " + from->stem + ": " + T("lights pasted, the map not written: ", "свет вставлен, карта не записана: ") +
                                 (lm_last_res_ == -2   ? std::string("its lights are not the saved ones")
                                  : lm_last_res_ == -3 ? std::string("the base of all rooms is not the saved one")
                                                       : lm_last_err_));
        }
        next();
        return;
    }
    if (now - lxc_.t0 > 300.0) fail(T("lights pasted, no map in 5 min", "свет вставлен, карты нет за 5 мин"));
}

// ---------------------------------------------------------------- Emissive: the textures' areas that glow (14.12.2026, S129)
// The player: "I cannot mark a part of a material that should glow: the painted vertex shading of the game lights some places, and
// with my own light in the studio I cannot make that glow yet. Pick a texture, draw on it a rectangle or one with smoothed corners up
// to an oval, a 2D capsule; all inside the shape lights the texture, as an emissive - the texture itself." The areas are the room
// look's (RoomLook::glow, lights.json "emissive"): Save and Bake lights take them with the lights, Undo steps over them; the view
// draws them with Light: My light or My light + original (lights_game, View3D::set_emissive)
static const ImU32 kEmisCol = IM_COL32(255, 176, 64, 255);   // an area's outline (the picked one: brighter, its handles)

std::vector<std::pair<int, int>> App::emis_crops(Loaded& L) {
    std::vector<std::pair<int, int>> out;
    std::set<std::array<int, 6>> seen;
    for (int m = 0; m < (int)L.c.meshes.size(); m++) {
        const auto& cr = part_crops(L, 10000 + m);
        for (int k = 0; k < (int)cr.size(); k++) {
            const TexCrop& c = cr[(size_t)k];
            if (c.w() * c.h() < 16 || c.tpage == 0xFFFF) continue;   // a texel or a few: nothing to mark
            if (seen.insert({(int)c.tpage, (int)c.clut, c.u0, c.v0, c.u1, c.v1}).second) out.emplace_back(10000 + m, k);
        }
    }
    return out;
}

void App::emis_open(const DiscFile* f, int part, int crop) {
    const float strip = emis_.strip;
    emis_ = EmisWin();
    emis_.strip = strip;
    emis_.open = emis_.front = true;
    emis_.f = f;
    emis_.part = part;
    emis_.crop = crop;
    emis_.autopick = true;   // (S137) its first area picked: Round, Soft, Power at hand
    Loaded* L = f ? load(f) : nullptr;
    if (L && (part < 0 || crop < 0)) {   // none given: the first of the room's
        const auto cs = emis_crops(*L);
        if (!cs.empty()) {
            emis_.part = cs[0].first;
            emis_.crop = cs[0].second;
        }
    }
}

bool App::emis_set(Loaded& L, const std::vector<TexGlow>& g, const char* step) {
    RoomEdit& E = L.ed;
    if (E.look.glow == g) return false;
    E.look.glow = g;
    E.hist_next = step;
    return true;
}

// 14.12.2026 (S137, the player: "only certain lamps should glow. The lamps are just a texture, and in the original their vertices
// were painted, it seems, of certain lamps. Now that I put the emissive on the texture, all the lamps lit up. I would like to pick
// right in the room the lamps that glow, and the others stay unlit"). 22.12.2026 (S187, the audit: "one window Emissive: the area and
// the polygons"): the window's row, on any page - every polygon of the room mesh with its texture (the hidden ones too; a piece's copy
// from another room is not one), those of the one pick
void App::emis_polys(Loaded& L, std::vector<GlowPolyTex>* all, std::vector<GlowPolyTex>* picked) {
    const std::vector<BakeGroup> gs = bake_groups(L.c);
    const bool mine = ppick_.f == L.c.file;
    for (const MTri& t : room_body_tris(L, false, nullptr, true)) {
        PolyKey k;
        if (t.tpage == 0xFFFF || !poly_of(gs, t, k) || !k.tq) continue;
        GlowPolyTex q;
        q.p = GlowPoly{k.gp, k.tq, k.i};
        q.tpage = t.tpage;
        q.clut = t.clut;
        if (all) all->push_back(q);
        if (picked && mine && ppick_.keys.count(k)) picked->push_back(q);
    }
}

const std::vector<GlowPolyTex>& App::emis_picked(Loaded& L) {
    const double now = ImGui::GetTime();
    const unsigned gen = ppick_.f == L.c.file ? ppick_.gen : 0;
    if (emis_pk_f_ != L.c.file || emis_pk_gen_ != gen || now - emis_pk_t_ > 1.0) {   // a polygon may take another texture meanwhile
        emis_pk_f_ = L.c.file;
        emis_pk_gen_ = gen;
        emis_pk_t_ = now;
        emis_pk_.clear();
        if (gen && !ppick_.keys.empty()) emis_polys(L, nullptr, &emis_pk_);
    }
    return emis_pk_;
}

void App::win_emis() {
    if (!emis_.open) return;
    if (!disc_.is_open() || sel_.f != emis_.f) {   // another room or file picked: the window goes
        emis_.open = false;
        return;
    }
    Loaded* L = load(emis_.f);
    if (!L || !L->c.is_room) {
        emis_.open = false;
        return;
    }
    ensure_edit(*L);   // its lights and look read first: an area saved with them
    RoomEdit& E = L->ed;
    if (!E.loaded) {
        emis_.open = false;
        return;
    }
    const std::vector<TexGlow> G = E.look.glow;
    const auto cells = emis_crops(*L);
    const TexCrop* cp = nullptr;
    if (emis_.part >= 0 && emis_.crop >= 0) {
        const auto& cr = part_crops(*L, emis_.part);
        if (emis_.crop < (int)cr.size()) cp = &cr[(size_t)emis_.crop];
    }
    // 15.12.2026 (S140, the player: "these texture editors should come up on the right, built in, as all the other settings of the
    // editors, not as windows of their own; Pop out takes one out if I want, as the others"): a section at the top of the room page's
    // panel (ui_view.cpp view_3d, tool_begin), Close and Pop out at its header's right; out - a window of its own, as big as one likes
    const bool opened = emis_.front;   // just opened: the section open, the strip scrolled to its texture
    emis_.front = false;
    bool closed = false;
    ToolBox box;
    if (!tool_begin(kCatEmis, "Emissive###cemis", "emistex", opened, closed, box)) {
        if (closed) emis_.open = false;
        return;
    }
    auto same_crop = [](const TexCrop& a, const TexCrop& b) {
        return a.tpage == b.tpage && a.clut == b.clut && a.u0 == b.u0 && a.v0 == b.v0 && a.u1 == b.u1 && a.v1 == b.v1;
    };
    auto on_crop = [](const TexGlow& g, const TexCrop& c) {   // of its page and over some of its texels
        return glow_tex(g, c.tpage, c.clut) && g.rect[0] < (float)(c.u1 + 1) && g.rect[2] > (float)c.u0 && g.rect[1] < (float)(c.v1 + 1) &&
               g.rect[3] > (float)c.v0;
    };
    auto on_page = [&](uint16_t tpage, uint16_t clut) {
        int n = 0;
        for (const TexGlow& g : G) n += glow_tex(g, tpage, clut);
        return n;
    };
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", "Drag over the texture: a new area that glows. Its handles size it, a drag inside moves it, Delete takes it away.");
    ImGui::PopTextWrapPos();

    const ImGuiStyle& sty = ImGui::GetStyle();
    const float aw = ImGui::GetContentRegionAvail().x, ah = ImGui::GetContentRegionAvail().y;
    // (S137) the texture's name above it, Glows on and (S187) its row, the two lines at the bottom; Round, Soft, Power, Box, Delete
    const float below = ImGui::GetTextLineHeightWithSpacing() * 5 + ImGui::GetFrameHeightWithSpacing() * 5 + sty.ItemSpacing.y;
    const float split_h = 6;
    const float cell = std::clamp(std::floor((aw - sty.WindowPadding.x * 2) / 10.5f) - sty.ItemSpacing.x, 44.0f, 160.0f);
    const float strip_min = cell + sty.WindowPadding.y * 2 + 2;
    const float body = std::max(1.0f, ah - below - split_h - sty.ItemSpacing.y * 2);
    const float strip_h = std::clamp(body * emis_.strip, strip_min, std::max(strip_min, body - 100));
    const float kW = aw, kH = std::max(60.0f, body - strip_h);

    // the room's textures (the mod's picture of one where it has one, as the view shows it)
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    const fs::path dold = work_root() / "textures" / u8path(emis_.f->stem);
    int budget = 2;
    auto pic_of = [&](int part, const TexCrop& c) -> const TexPic* {
        if (can_mods)
            if (const TexPic* m = tex_mod_pic(work_root() / u8path(tex_home(tex_dir(emis_.f, part), emis_.f, c)), dold, c, &budget)) return m;
        const TexPic& g = tex_game_pic(c);
        return g.tex ? &g : nullptr;
    };
    ImGui::BeginChild("##emistex", ImVec2(aw, strip_h), ImGuiChildFlags_Borders);
    {
        const float gap = sty.ItemSpacing.x, room = ImGui::GetContentRegionAvail().x;
        float x = 0;
        for (size_t k = 0; k < cells.size(); k++) {
            const TexCrop& c = part_crops(*L, cells[k].first)[(size_t)cells[k].second];
            const bool cur = cp && same_crop(c, *cp);
            if (x > 0 && x + cell <= room) ImGui::SameLine();
            else x = 0;
            x += cell + gap;
            ImGui::PushID((int)k);
            const ImVec2 a = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("t", ImVec2(cell, cell))) {
                emis_.part = cells[k].first;
                emis_.crop = cells[k].second;
                emis_.pick = -1;
                emis_.autopick = true;   // (S137)
                emis_.drag = 0;
                emis_.note.clear();
            }
            if (opened && cur) ImGui::SetScrollHereY(0.5f);
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(44, 46, 50, 255));
            if (const TexPic* p = pic_of(cells[k].first, c)) {
                const float s = std::min(cell / (float)c.w(), cell / (float)c.h());
                const float w = c.w() * s, h = c.h() * s;
                const ImVec2 i0(a.x + (cell - w) * 0.5f, a.y + (cell - h) * 0.5f);
                dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)p->tex), i0, ImVec2(i0.x + w, i0.y + h));
            }
            int n = 0;
            for (const TexGlow& g : G) n += on_crop(g, c);
            if (n) {   // its areas: their number in the corner
                const std::string t = strfmt("%d", n);
                const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
                dl->AddRectFilled(ImVec2(a.x + cell - ts.x - 6, a.y), ImVec2(a.x + cell, a.y + ts.y + 2), IM_COL32(230, 150, 40, 235));
                dl->AddText(ImVec2(a.x + cell - ts.x - 3, a.y + 1), IM_COL32(20, 20, 20, 255), t.c_str());
            }
            if (cur) dl->AddRect(a, ImVec2(a.x + cell, a.y + cell), kEmisCol, 0, 0, 2.0f);
            else if (hov) dl->AddRect(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(220, 220, 220, 255));
            if (hov)
                ImGui::SetTooltip("%dx%d  %s\n%s", c.w(), c.h(), c.file_name().c_str(),
                                  n ? strfmt("%d area%s glow%s on it", n, n == 1 ? "" : "s", n == 1 ? "s" : "").c_str() : "No area glows on it");
            ImGui::PopID();
        }
        if (cells.empty()) ImGui::TextDisabled("%s", "This room has no textures");
    }
    ImGui::EndChild();
    {   // the splitter: the strip taller or lower, the texture under it takes the rest
        ImGui::InvisibleButton("##emissplit", ImVec2(aw, split_h));
        const bool on = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (on) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActive()) emis_.strip = std::clamp((strip_h + ImGui::GetIO().MouseDelta.y) / body, 0.05f, 0.85f);
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        const float y = (r0.y + r1.y) * 0.5f;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(r0.x + aw * 0.42f, y), ImVec2(r0.x + aw * 0.58f, y),
                                            on ? IM_COL32(220, 220, 220, 255) : IM_COL32(110, 114, 120, 255), 2.0f);
    }
    if (emis_.pick >= (int)G.size() || (emis_.pick >= 0 && (!cp || !glow_tex(G[(size_t)emis_.pick], cp->tpage, cp->clut)))) emis_.pick = -1;
    if (emis_.autopick && emis_.pick < 0 && cp)   // 14.12.2026 (S137): the texture's first area picked (its Round, Soft, Power at hand)
        for (int i = 0; i < (int)G.size() && emis_.pick < 0; i++)
            if (on_crop(G[(size_t)i], *cp)) emis_.pick = i;
    emis_.autopick = false;
    if (!cp) {
        ImGui::TextDisabled("%s", "Pick a texture above");
        emis_.canvas[2] = emis_.canvas[3] = 0;
    } else {
        const TexCrop& c = *cp;
        ImGui::TextDisabled("%dx%d  %s", c.w(), c.h(), c.file_name().c_str());
        if (emis_.zoom > 1.0f) {
            ImGui::SameLine();
            ImGui::TextDisabled("zoom x%.1f", emis_.zoom);
            ImGui::SameLine();
            if (ImGui::SmallButton("Whole")) emis_.zoom = 1;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All of the texture seen again (the wheel over it: the zoom at the mouse; the middle button: pan)");
        }
        const int ck[4] = {c.u0, c.v0, c.tpage, c.clut};
        if (memcmp(ck, emis_.zoom_crop, sizeof ck) != 0) {   // another texture: all of it
            memcpy(emis_.zoom_crop, ck, sizeof ck);
            emis_.zoom = 1;
            emis_.zoom_at = emis_.pan = false;
        }
        const float s0 = std::clamp(std::min(kW / (float)c.w(), kH / (float)c.h()), 0.25f, 96.0f);   // all of it seen
        emis_.zoom = std::clamp(emis_.zoom, 1.0f, std::max(1.0f, 128.0f / s0));                         // a texel up to 128 px
        const float s = s0 * emis_.zoom;
        const ImVec2 tsz(c.w() * s, c.h() * s);
        const ImVec2 sz(std::min(tsz.x, std::max(kW, c.w() * s0)), std::min(tsz.y, std::max(kH, c.h() * s0)));
        ImVec2 a = ImGui::GetCursorScreenPos();
        a.x += std::max(0.0f, std::floor((kW - sz.x) * 0.5f));
        if (emis_.zoom_at) {   // the texel that was under the mouse - under it again
            emis_.at[0] = emis_.zt[0] + (a.x + sz.x * 0.5f - emis_.zm[0]) / s;
            emis_.at[1] = emis_.zt[1] + (a.y + sz.y * 0.5f - emis_.zm[1]) / s;
            emis_.zoom_at = false;
        }
        for (int k = 0; k < 2; k++) {   // the view kept on the texture
            const float half = (k ? sz.y : sz.x) * 0.5f / s, all = (float)(k ? c.h() : c.w());
            emis_.at[k] = half * 2.0f >= all - 0.001f ? all * 0.5f : std::clamp(emis_.at[k], half, all - half);
        }
        const ImVec2 t0(std::floor(a.x + sz.x * 0.5f - emis_.at[0] * s + 0.5f), std::floor(a.y + sz.y * 0.5f - emis_.at[1] * s + 0.5f));
        ImGui::SetCursorScreenPos(a);
        ImGui::InvisibleButton("##emiscanvas", sz);
        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        if (hov) {   // (S140) in a panel: the wheel is the texture's here, the panel does not scroll with it
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
        }
        emis_.canvas[0] = a.x;
        emis_.canvas[1] = a.y;
        emis_.canvas[2] = sz.x;
        emis_.canvas[3] = sz.y;
        emis_.view[0] = t0.x;
        emis_.view[1] = t0.y;
        emis_.view[2] = s;
        // the page's texel edges and the screen
        auto ex = [&](float e) { return t0.x + (e - (float)c.u0) * s; };
        auto ey = [&](float e) { return t0.y + (e - (float)c.v0) * s; };
        auto eu = [&](float x) { return (float)c.u0 + (x - t0.x) / s; };
        auto ev = [&](float y) { return (float)c.v0 + (y - t0.y) / s; };
        const float lo[2] = {(float)c.u0, (float)c.v0}, hi[2] = {(float)(c.u1 + 1), (float)(c.v1 + 1)};
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(a, ImVec2(a.x + sz.x, a.y + sz.y), true);
        const float chk = std::max(8.0f, std::floor(s * 4));   // the checks under a see-through texel
        const float cx0 = t0.x + std::floor((a.x - t0.x) / chk) * chk, cy0 = t0.y + std::floor((a.y - t0.y) / chk) * chk;
        for (float y = cy0; y < a.y + sz.y; y += chk)
            for (float x = cx0; x < a.x + sz.x; x += chk)
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + chk, y + chk),
                                  ((int)lroundf((x - t0.x) / chk) + (int)lroundf((y - t0.y) / chk)) & 1 ? IM_COL32(58, 60, 64, 255) : IM_COL32(44, 46, 50, 255));
        if (const TexPic* p = pic_of(emis_.part, c)) dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)p->tex), t0, ImVec2(t0.x + tsz.x, t0.y + tsz.y));
        // the glow over its texels: each texel seen, the most of its page's areas (as the view's shader), warm; a row's same ones at once
        std::vector<int> here;
        for (int i = 0; i < (int)G.size(); i++)
            if (glow_tex(G[(size_t)i], c.tpage, c.clut)) here.push_back(i);
        if (!here.empty()) {
            // 14.12.2026 (S137, the player: "a sharp emissive - the edges should be smoothable"): a soft area fades smoothly across
            // its texels (glow_cover_at, as the view's shader) - its texels in cells of about 6 px, up to 4 x 4 of a texel; a sharp
            // one texel by texel
            bool soft = false;
            for (int i : here) soft = soft || G[(size_t)i].soft > 0.f;
            const int sub = soft ? std::clamp((int)(s / 6.0f), 1, 4) : 1;
            const float cw = 1.0f / (float)sub;
            const int u0 = std::max(c.u0, (int)std::floor(eu(a.x))), u1 = std::min(c.u1, (int)std::floor(eu(a.x + sz.x)));
            const int v0 = std::max(c.v0, (int)std::floor(ev(a.y))), v1 = std::min(c.v1, (int)std::floor(ev(a.y + sz.y)));
            for (int v = v0; v <= v1; v++)
                for (int jv = 0; jv < sub; jv++) {
                    const float pv = (float)v + ((float)jv + 0.5f) * cw;
                    int run = -1, runq = 0;
                    for (int x = u0 * sub; x <= (u1 + 1) * sub; x++) {
                        int q = 0;
                        if (x < (u1 + 1) * sub) {
                            const int u = x / sub;
                            const float pu = (float)u + ((float)(x - u * sub) + 0.5f) * cw;
                            float e = 0.f;
                            for (int i : here) {
                                const TexGlow& gi = G[(size_t)i];
                                e = std::max(e, (gi.soft > 0.f ? glow_cover_at(gi, pu, pv) : glow_cover(gi, u, v)) * std::min(1.f, gi.power));
                            }
                            q = (int)lroundf(e * 31.f);
                        }
                        if (q != runq || x == (u1 + 1) * sub) {
                            if (runq > 0 && run >= 0)
                                dl->AddRectFilled(ImVec2(ex((float)run * cw), ey((float)v + (float)jv * cw)),
                                                  ImVec2(ex((float)x * cw), ey((float)v + (float)(jv + 1) * cw)),
                                                  IM_COL32(255, 190, 70, (int)(runq / 31.f * 140.f)));
                            run = x;
                            runq = q;
                        }
                    }
                }
        }
        // the areas' outlines: the shape (its rounded corners), and where a soft one's edge has faded in
        for (int i : here) {
            const TexGlow& g = G[(size_t)i];
            const bool pk = i == emis_.pick;
            const float hx = std::max(0.f, (g.rect[2] - g.rect[0]) * 0.5f), hy = std::max(0.f, (g.rect[3] - g.rect[1]) * 0.5f);
            const float r = std::clamp(g.round, 0.f, 1.f) * std::min(hx, hy);
            const ImU32 col = pk ? kEmisCol : IM_COL32(255, 176, 64, 150);
            dl->AddRect(ImVec2(ex(g.rect[0]), ey(g.rect[1])), ImVec2(ex(g.rect[2]), ey(g.rect[3])), col, r * s, 0, pk ? 2.0f : 1.0f);
            if (g.soft > 0.f && g.soft < std::min(hx, hy)) {
                const float in = g.soft;
                dl->AddRect(ImVec2(ex(g.rect[0] + in), ey(g.rect[1] + in)), ImVec2(ex(g.rect[2] - in), ey(g.rect[3] - in)), IM_COL32(255, 220, 150, 110),
                            std::max(r - in, 0.f) * s, 0, 1.0f);
            }
        }
        // the picked one's handles: the corners, then the sides' middles
        const ImVec2 m = ImGui::GetIO().MousePos;
        ImVec2 hp[8];
        int hnd = -1;
        if (emis_.pick >= 0) {
            const float* r = G[(size_t)emis_.pick].rect;
            const float X[3] = {ex(r[0]), (ex(r[0]) + ex(r[2])) * 0.5f, ex(r[2])}, Y[3] = {ey(r[1]), (ey(r[1]) + ey(r[3])) * 0.5f, ey(r[3])};
            const ImVec2 h8[8] = {{X[0], Y[0]}, {X[2], Y[0]}, {X[2], Y[2]}, {X[0], Y[2]}, {X[1], Y[0]}, {X[2], Y[1]}, {X[1], Y[2]}, {X[0], Y[1]}};
            float best = 7.0f * 7.0f;
            for (int k = 0; k < 8; k++) {
                hp[k] = h8[k];
                const float d = (hp[k].x - m.x) * (hp[k].x - m.x) + (hp[k].y - m.y) * (hp[k].y - m.y);
                if (d < best) {
                    best = d;
                    hnd = k;
                }
                dl->AddRectFilled(ImVec2(hp[k].x - 3, hp[k].y - 3), ImVec2(hp[k].x + 4, hp[k].y + 4), IM_COL32(20, 20, 20, 255));
                dl->AddRect(ImVec2(hp[k].x - 3, hp[k].y - 3), ImVec2(hp[k].x + 4, hp[k].y + 4), kEmisCol);
            }
        }
        dl->PopClipRect();
        int under = -1;   // the area under the mouse: the top one (drawn last)
        {
            const float u = eu(m.x), v = ev(m.y);
            for (int k = (int)here.size() - 1; k >= 0 && under < 0; k--) {
                const float* r = G[(size_t)here[(size_t)k]].rect;
                if (u >= r[0] && u <= r[2] && v >= r[1] && v <= r[3]) under = here[(size_t)k];
            }
        }
        if (ImGui::IsItemActivated()) {
            emis_.grab[0] = eu(m.x);
            emis_.grab[1] = ev(m.y);
            emis_.added = false;
            emis_.note.clear();
            if (hnd >= 0) emis_.drag = 3 + hnd;
            else if (under >= 0) {
                emis_.pick = under;
                emis_.drag = 2;
            } else {
                emis_.pick = -1;
                emis_.drag = 1;
            }
            if (emis_.pick >= 0) memcpy(emis_.rect0, G[(size_t)emis_.pick].rect, sizeof emis_.rect0);
        }
        if (act && emis_.drag) {
            const float u = std::clamp(eu(m.x), lo[0], hi[0]), v = std::clamp(ev(m.y), lo[1], hi[1]);
            std::vector<TexGlow> g2 = G;
            if (emis_.drag == 1) {   // drawing a new one: from where it began to the mouse, on the texels' edges, a texel at least
                const float gu = std::clamp(emis_.grab[0], lo[0], hi[0]), gv = std::clamp(emis_.grab[1], lo[1], hi[1]);
                float r[4] = {std::floor(std::min(gu, u)), std::floor(std::min(gv, v)), std::ceil(std::max(gu, u)), std::ceil(std::max(gv, v))};
                for (int k = 0; k < 2; k++)
                    if (r[k + 2] < r[k] + 1) {
                        r[k + 2] = std::min(r[k] + 1, hi[k]);
                        r[k] = r[k + 2] - 1;
                    }
                const bool moved = std::fabs(u - gu) >= 1.0f || std::fabs(v - gv) >= 1.0f;
                if (emis_.added && emis_.pick >= 0 && emis_.pick < (int)g2.size()) {
                    memcpy(g2[(size_t)emis_.pick].rect, r, sizeof r);
                    emis_set(*L, g2, "Add emissive area");
                } else if (moved && !emis_.added) {
                    if (on_page(c.tpage, c.clut) >= kGlowsTex) emis_.note = strfmt("A texture takes %d areas at most", kGlowsTex);
                    else if ((int)G.size() >= kGlowsRoom) emis_.note = strfmt("A room takes %d areas at most", kGlowsRoom);
                    else {
                        TexGlow ng;
                        ng.tpage = c.tpage;
                        ng.clut = c.clut;
                        memcpy(ng.rect, r, sizeof r);
                        g2.push_back(ng);
                        emis_.pick = (int)g2.size() - 1;
                        emis_.added = true;
                        emis_set(*L, g2, "Add emissive area");
                    }
                    if (!emis_.added) emis_.drag = 0;
                }
            } else if (emis_.pick >= 0 && emis_.pick < (int)g2.size()) {
                float r[4];
                memcpy(r, emis_.rect0, sizeof r);
                if (emis_.drag == 2) {   // moving: by whole texels, kept on the texture
                    const float du = std::round(eu(m.x) - emis_.grab[0]), dv = std::round(ev(m.y) - emis_.grab[1]);
                    const float d[2] = {du, dv};
                    for (int k = 0; k < 2; k++) {
                        const float w = emis_.rect0[k + 2] - emis_.rect0[k];
                        r[k] = std::clamp(emis_.rect0[k] + d[k], std::min(lo[k], emis_.rect0[k]), std::max(std::min(lo[k], emis_.rect0[k]), std::max(hi[k], emis_.rect0[k + 2]) - w));
                        r[k + 2] = r[k] + w;
                    }
                } else {   // a handle: its edges follow the mouse on the texels' edges, a texel at least
                    const int h = emis_.drag - 3;
                    const float uu = std::round(u), vv = std::round(v);
                    if (h == 0 || h == 3 || h == 7) r[0] = std::min(uu, r[2] - 1);
                    if (h == 1 || h == 2 || h == 5) r[2] = std::max(uu, r[0] + 1);
                    if (h == 0 || h == 1 || h == 4) r[1] = std::min(vv, r[3] - 1);
                    if (h == 2 || h == 3 || h == 6) r[3] = std::max(vv, r[1] + 1);
                }
                memcpy(g2[(size_t)emis_.pick].rect, r, sizeof r);
                emis_set(*L, g2, emis_.drag == 2 ? "Move emissive area" : "Resize emissive area");
            }
        }
        if (!act) emis_.drag = 0;
        // the wheel: the zoom at the mouse (Ctrl+wheel too, as Polygon texture's); the middle button: pan
        const ImGuiIO& wio = ImGui::GetIO();
        if (hov && !act && wio.MouseWheel != 0) {
            emis_.zt[0] = (m.x - t0.x) / s;
            emis_.zt[1] = (m.y - t0.y) / s;
            emis_.zm[0] = m.x;
            emis_.zm[1] = m.y;
            emis_.zoom = std::clamp(emis_.zoom * powf(1.25f, wio.MouseWheel), 1.0f, std::max(1.0f, 128.0f / s0));
            emis_.zoom_at = true;
        }
        if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) emis_.pan = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) emis_.pan = false;
        if (emis_.pan) {
            emis_.at[0] -= wio.MouseDelta.x / s;
            emis_.at[1] -= wio.MouseDelta.y / s;
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (hov || act) {
            const int h = act && emis_.drag >= 3 ? emis_.drag - 3 : hnd;
            ImGui::SetMouseCursor(h == 0 || h == 2   ? ImGuiMouseCursor_ResizeNWSE
                                  : h == 1 || h == 3 ? ImGuiMouseCursor_ResizeNESW
                                  : h == 4 || h == 6 ? ImGuiMouseCursor_ResizeNS
                                  : h == 5 || h == 7 ? ImGuiMouseCursor_ResizeEW
                                  : under >= 0 || (act && emis_.drag == 2) ? ImGuiMouseCursor_ResizeAll
                                                                           : ImGuiMouseCursor_Arrow);
        }
        // (S140) its own box focused, not the studio's window: in a panel Delete of the view stays the view's
        if (emis_.pick >= 0 && !wio.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
            ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            std::vector<TexGlow> g2 = G;
            g2.erase(g2.begin() + emis_.pick);
            emis_set(*L, g2, "Delete emissive area");
            emis_.pick = -1;
        }
    }
    // the picked area's numbers (round 0.01, its box whole texels: the file keeps them as they are)
    {
        const std::vector<TexGlow> G2 = E.look.glow;   // after the canvas's edits of this frame
        const bool has = emis_.pick >= 0 && emis_.pick < (int)G2.size();
        TexGlow cur = has ? G2[(size_t)emis_.pick] : TexGlow();
        bool ch = false;
        const float fw = std::max(120.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Power ").x - sty.ItemInnerSpacing.x - 8);
        ImGui::BeginDisabled(!has);
        float rd = cur.round, sf = cur.soft, pw = cur.power;
        ImGui::SetNextItemWidth(fw);
        if (ImGui::SliderFloat("Round##em", &rd, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
            cur.round = std::round(std::clamp(rd, 0.f, 1.f) * 100.f) / 100.f;
            ch = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "Its corners: 0 square, 1 rounded by half of its shorter side - a capsule (a square box: a circle)");
        ImGui::SetNextItemWidth(fw);
        if (ImGui::SliderFloat("Soft##em", &sf, 0.f, 16.f, "%.2f texels", ImGuiSliderFlags_AlwaysClamp)) {
            cur.soft = std::round(std::clamp(sf, 0.f, 64.f) * 100.f) / 100.f;
            ch = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "Its edge fades inward over this many texels, smoothly across them (0: a sharp edge, texel by texel)");
        ImGui::SetNextItemWidth(fw);
        if (ImGui::SliderFloat("Power##em", &pw, 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
            cur.power = std::round(std::clamp(pw, 0.f, 4.f) * 100.f) / 100.f;
            ch = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "The glow: the texel's own colour times this, added to its light (1: as bright as the texture itself)");
        int bx[4] = {(int)lroundf(cur.rect[0]), (int)lroundf(cur.rect[1]), (int)lroundf(cur.rect[2]), (int)lroundf(cur.rect[3])};
        ImGui::SetNextItemWidth(fw);
        if (ImGui::DragInt4("Box##em", bx, 0.25f, 0, 256)) {
            for (int& b : bx) b = std::clamp(b, 0, 256);
            for (int k = 0; k < 2; k++) {
                if (bx[k + 2] < bx[k]) std::swap(bx[k], bx[k + 2]);
                if (bx[k + 2] == bx[k]) {
                    if (bx[k + 2] < 256) bx[k + 2]++;
                    else bx[k]--;
                }
            }
            for (int k = 0; k < 4; k++) cur.rect[k] = (float)bx[k];
            ch = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", cp ? strfmt("u0 v0 u1 v1: its edges in the page's texels (this texture: u %d-%d, v %d-%d)", cp->u0, cp->u1 + 1, cp->v0, cp->v1 + 1).c_str()
                                       : "u0 v0 u1 v1: its edges in the page's texels");
        // 14.12.2026 (S137, the player: "pick right in the room the lamps that glow, the others not"): the polygons it glows on;
        // 22.12.2026 (S187): set here, from the polygons picked in the view on any page (it was a menu of Edit Mesh)
        const char* step = "Emissive area";
        {
            int mine = 0;   // the picked ones with its texture
            const std::vector<GlowPolyTex>& pk = emis_picked(*L);
            if (has) {
                std::vector<GlowPoly> m;
                for (const GlowPolyTex& q : pk)
                    if (glow_tex(cur, q.tpage, q.clut)) m.push_back(q.p);
                std::sort(m.begin(), m.end());
                mine = (int)(std::unique(m.begin(), m.end()) - m.begin());
            }
            if (has && cur.only)
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1), "%s",
                                   cur.polys.empty() ? "Glows on: no polygon"
                                                     : strfmt("Glows on: %d polygon%s", (int)cur.polys.size(), cur.polys.size() == 1 ? "" : "s").c_str());
            else ImGui::TextDisabled("%s", has ? "Glows on: every polygon with this texture" : "Glows on: -");
            auto polys_op = [&](int op) {
                std::vector<GlowPolyTex> all, picked;
                emis_polys(*L, &all, &picked);
                std::vector<TexGlow> one{cur};
                if (!glow_pick(one, op, picked, all)) return;
                cur = one[0];
                ch = true;
                step = "Emissive glow";
            };
            const std::string none = pk.empty() ? "Pick polygons in the view: a click on Edit Mesh, Ctrl+click on Light sources\n(Shift - one more, a double click - the whole object)"
                                                : std::string("None of the picked polygons has this texture");
            auto poly_btn = [&](const std::string& label, int op, bool on, const char* tip) {
                ImGui::BeginDisabled(!mine || !on);
                if (ImGui::SmallButton(label.c_str())) polys_op(op);
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", mine ? tip : none.c_str());
                ImGui::SameLine();
            };
            poly_btn(mine ? strfmt("Only the %d picked###emonly", mine) : std::string("Only the picked###emonly"), GLOW_ONLY, true,
                     "It glows on the picked polygons only, the others with the texture stay unlit,\n"
                     "and the bake lights them no brighter than the room's other surfaces\n"
                     "(the game painted its lamps' texture bright). A piece the room puts at\n"
                     "several places glows at each of them. Ctrl+Z - back");
            poly_btn("+ Picked###emtoo", GLOW_TOO, cur.only, cur.only ? "On the picked ones too" : "It glows on every polygon with the texture already");
            poly_btn("- Picked###emnot", GLOW_NOT, true, "Not on the picked ones: on the others with the texture");
            ImGui::BeginDisabled(!cur.only);
            if (ImGui::SmallButton("Every polygon##emall")) {
                cur.only = false;
                cur.polys.clear();
                ch = true;
                step = "Emissive glow";
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", "It glows on every polygon with this texture");
        }
        if (ch && has) {
            std::vector<TexGlow> g2 = G2;
            g2[(size_t)emis_.pick] = cur;
            emis_set(*L, g2, step);
        }
        if (ImGui::Button("Delete##em") && has) {
            std::vector<TexGlow> g2 = G2;
            g2.erase(g2.begin() + emis_.pick);
            emis_set(*L, g2, "Delete emissive area");
            emis_.pick = -1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!cp);
        if (ImGui::Button("Fill the texture##em") && cp) {
            std::vector<TexGlow> g2 = G2;
            const float r[4] = {(float)cp->u0, (float)cp->v0, (float)(cp->u1 + 1), (float)(cp->v1 + 1)};
            if (has) {
                memcpy(g2[(size_t)emis_.pick].rect, r, sizeof r);
                emis_set(*L, g2, "Resize emissive area");
            } else if (on_page(cp->tpage, cp->clut) >= kGlowsTex) emis_.note = strfmt("A texture takes %d areas at most", kGlowsTex);
            else if ((int)G2.size() >= kGlowsRoom) emis_.note = strfmt("A room takes %d areas at most", kGlowsRoom);
            else {
                TexGlow ng;
                ng.tpage = cp->tpage;
                ng.clut = cp->clut;
                memcpy(ng.rect, r, sizeof r);
                g2.push_back(ng);
                emis_set(*L, g2, "Add emissive area");
                emis_.pick = (int)g2.size() - 1;
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "The picked area over all of this texture (none picked: a new one over all of it)");
        ImGui::SameLine();
        if (!emis_.note.empty()) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1), "%s", emis_.note.c_str());
        else ImGui::TextDisabled("%d on this page, %d in the room", cp ? on_page(cp->tpage, cp->clut) : 0, (int)G2.size());
        ImGui::TextDisabled("%s", "Shown with Light: My light or My light + original (the list over the view).\nSaved with the room's lights (Save, Bake lights).");
    }
    tool_end(kCatEmis, "emistex", box);
}

// ---------------------------------------------------------------- the base of all rooms (13.12.2026, S123)
// The player: "set the default parameters for all the locations at once ... the base, and then I go room by room adding the light
// sources". His studio: RoomBake\lights\_base.json (beside the rooms' bakes, the mod's own data); a public one: the package's
// rooms\_lights_base.json. A room's look takes from it each number the room does not set itself (look_rebase). The studio's view
// shows it; 14.12.2026 (S136): the dev game reads it with GRAPHICS > Lighting: Full since exe BBAB59C0 (the package's
// rooms\_lights_base.json first, else RoomBake\lights\_base.json), the release keeps the new light off (dc_env.cfg
// DC_LIGHTS_JSON=0) until the player's word, Dino Crisis ME 1.08 does not read it
fs::path App::lights_base_file() {
    if (bakes_in_mod()) {
        const fs::path d = mod_rooms_dir();
        return d.empty() ? fs::path() : d / "_lights_base.json";
    }
    const fs::path d = bake_dir();
    return d.empty() ? fs::path() : d / "lights" / "_base.json";
}

fs::path App::lights_base_in() {
    const fs::path f = lights_base_file();
    std::error_code ec;
    if (!mode_on() || f.empty() || fs::is_regular_file(f, ec)) return f;
    for (const fs::path& r : mode_under_rooms_)   // the layers under the mode, the strongest first (pt_renderer.c lj_base_find)
        if (fs::is_regular_file(r / "_lights_base.json", ec)) return r / "_lights_base.json";
    const fs::path d = bake_dir();
    if (!d.empty() && fs::is_regular_file(d / "lights" / "_base.json", ec)) return d / "lights" / "_base.json";
    return f;
}

void App::lights_base_read() {
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const fs::path f = lights_base_in();
    const std::string p = path_u8(f);
    if (p == lk_base_path_ && lk_base_at_ >= 0.0 && now - lk_base_at_ < 0.5) return;   // twice a second at most
    lk_base_at_ = now;
    std::error_code ec;
    const bool have = !f.empty() && fs::is_regular_file(f, ec);
    const fs::file_time_type t = have ? fs::last_write_time(f, ec) : fs::file_time_type{};
    if (p == lk_base_path_ && have == lk_base_have_ && t == lk_base_t_) return;
    const RoomLook was = lk_base_file_;
    lk_base_path_ = p;
    lk_base_have_ = have;
    lk_base_t_ = t;
    lk_base_err_.clear();
    RoomLook b;
    if (have) {
        json j;
        if (!lx_read(f, j) || !j.is_object()) lk_base_err_ = "not readable";
        else {
            b = look_rebase(look_from_json(j), RoomLook());
            b.glow.clear();   // (S129) the emissive areas are a room's own: none in the base
        }
    }
    lk_base_file_ = b;
    // the numbers changed and not saved go on over this file's (S182, the review: the whole base went on into another package's file)
    RoomLook k = b;
    for (unsigned bit = 1; bit <= LK_ALL; bit <<= 1) {
        if (!(LK_ALL & bit)) continue;
        const bool mine = (lk_base_.own & bit) != 0;
        if (mine == ((was.own & bit) != 0) && (!mine || lk_base_.get(bit) == was.get(bit))) continue;
        k.own = (k.own & ~bit) | (lk_base_.own & bit);
        k.set(bit, lk_base_.get(bit));
    }
    lk_base_ = k;
}

bool App::lights_base_save(std::string& err) {
    const fs::path f = lights_base_file();
    if (f.empty()) {
        err = bakes_in_mod() ? "no package to keep it in" : "no RoomBake folder";
        return false;
    }
    lk_base_at_ = -1.0;
    lights_base_read();   // (S182, the review) the file as it is now: the numbers changed here over it
    bool none = lk_base_.is_default();
    if (none) {   // none set: the game's own numbers, no file
        if (!remove_gone(f)) {
            err = "cannot delete " + bake_where(f) + ": another program holds it";
            return false;
        }
        std::error_code ec;
        none = !fs::is_regular_file(lights_base_in(), ec);   // a game mode: another base under it - a file that says none of them
    }
    if (!none) {
        json j = json::object();
        j["about"] = "The base of every room's look: a number a room does not set itself is this one (DinoCrisisME Studio, All rooms)";
        look_to_json(j, lk_base_);
        j["made_by"] = "DinoCrisisME Studio";
        // 22.12.2026 (S182): no new "made" (one there stays) - the same numbers are the same file: the light maps baked with them stay
        // the game's
        json old;
        if (lx_read(f, old) && old.is_object() && old.contains("made")) j["made"] = old["made"];
        if (!bake_write(f, j, err)) return false;
    }
    lk_base_file_ = lk_base_;
    lk_base_path_.clear();   // read again
    lk_base_at_ = -1.0;
    return true;
}

RoomLook App::look_eff(const RoomLook& k) {
    lights_base_read();
    return look_rebase(k, lk_base_);
}

// 22.12.2026 (S184, the audit: "Room look and All rooms (base) are the same seven sliders twice, each with its own Save"; the player: "I
// agree with all you propose to merge"): one table - a number a row, this room's and all rooms' beside each other. A number not set
// is dim and shows what is under it (this room - all rooms', all rooms - the game's own); a change sets it, the cross gives it back.
// Saved by the one Save (Ctrl+S) and by Bake lights. true - this room's changed (k)
bool App::look_table(RoomLook& k, const RelightJob& dj) {
    struct Row {
        unsigned bit;
        const char* label;
        float lo, hi, step;
        const char* fmt;
        std::string tip;
    };
    const Row rows[7] = {
        {LK_SHADOW, "Shadows", 0.f, 10.f, 0.01f, "%.2f",
         "How deep the lamps' shadows are: 1 as the lights give them, 0 none,\n2 twice as deep, up to 10"},
        {LK_PAINTED, "Painted shading", 0.f, 1.f, 0.01f, "%.2f",
         "How much of the room's painted light and shade stays under the new light:\n"
         "0 - the lights alone, 1 - all of it (the depth, the metal's sheen)"},
        {LK_SMOOTH, "Smooth edges (\xC2\xB0)", 0.f, 90.f, 1.f, "%.0f",
         "The light runs smoothly across the edges of polygons meeting at up to this angle,\n"
         "flat neighbours' seams too (not where a wall stands on the edge):\n"
         "0 - only flat neighbours (under 10 degrees) smooth; 30-45 - round shapes smooth, sharp corners stay"},
        {LK_BOUNCE, "Reflected light", 0.f, 0.95f, 0.01f, "%.2f",
         strfmt("How much light the walls and the floor pass on (%.2f - the game's own):\nless - darker shadows, more contrast", dj.bounce)},
        // 16.12.2026 (S153, the player: "make it so I can bake with several bounces of light, so a wall is not just black when the light
        // shines from above"): how many times the light bounces
        {LK_BOUNCES, "Bounces", 0.f, 8.f, 1.f, "%.0f",
         strfmt("How many times the light bounces off the walls and the floor (%d - the game's own):\n"
                "more - the walls and the shadows under a light from above lighter, the bake a little longer;\n"
                "0 - no reflected light", dj.bounces)},
        {LK_AMBIENT, "Ambient light (x)", 0.f, 4.f, 0.01f, "%.2f",
         "The room's ambient light (its ambient lights added up) times this:\n1 as they give it, 0 none, 2 twice as bright, up to 4"},
        // 16.12.2026 (S161, the player: "we need realistic light, a realistic simulation of all those light sources"): how the lamps'
        // light falls with distance - Karis (Real Shading in Unreal Engine 4, 2013): the inverse square, likely the biggest win
        {LK_FALLOFF, "Falloff (physical)", 0.f, 1.f, 0.01f, "%.2f",
         "How the lamps' light falls with distance:\n"
         "0 - the game's straight line (1 - distance / reach, as the PS1 lights);\n"
         "1 - physical: the inverse square with a soft end at the reach (as Unreal and Frostbite),\n"
         "as bright as the straight line at half the reach - brighter by the lamp, darker far off;\n"
         "between - mixed. The light map only: the game lights the characters its own way"},
    };
    const ImGuiStyle& st = ImGui::GetStyle();
    const float xw = ImGui::CalcTextSize("x").x + st.FramePadding.x * 2.0f;
    bool ch = false;
    auto cell = [&](int r, RoomLook& q, const RoomLook& under, bool base) {
        const Row& w = rows[r];
        const RoomLook v = look_rebase(q, under);
        const bool mine = (q.own & w.bit) != 0;
        bool c = false;
        float x = w.bit == LK_BOUNCE && v.bounce < 0.f ? dj.bounce : w.bit == LK_BOUNCES && v.bounces < 0.f ? (float)dj.bounces : v.get(w.bit);
        const std::string tip = w.tip + (mine ? (base ? "\n\nSet for all rooms (x: the game's own number)" : "\n\nSet in this room (x: as all rooms)")
                                              : (base ? "\n\nNot set: the game's own number" : "\n\nNot set in this room: as all rooms"));
        ImGui::PushID(base ? 1000 + r : r);
        ImGui::PushItemWidth(std::max(70.0f, ImGui::GetContentRegionAvail().x - xw - 4));
        if (!mine) ImGui::PushStyleColor(ImGuiCol_Text, st.Colors[ImGuiCol_TextDisabled]);
        if (lx_num("##v", &x, w.lo, w.hi, w.step, false, w.fmt, tip, 0, base ? nullptr : lk_rect[r])) {
            x = std::clamp(x, w.lo, w.hi);
            x = w.step >= 1.f ? std::round(x) : std::round(x * 100.f) / 100.f;
            if (w.bit == LK_BOUNCE && std::fabs(x - dj.bounce) < 0.005f) x = -1.f;   // the game's own
            if (w.bit == LK_BOUNCES && std::fabs(x - (float)dj.bounces) < 0.5f) x = -1.f;   // (S153) the game's own
            q.own |= w.bit;
            q.set(w.bit, x);
            c = true;
        }
        if (!mine) ImGui::PopStyleColor();
        ImGui::PopItemWidth();
        if (mine) {
            ImGui::SameLine(0, 0);
            if (ImGui::SmallButton("x###lkx")) {
                q.own &= ~w.bit;
                q.set(w.bit, RoomLook().get(w.bit));
                c = true;
            }
            if (!base) lk_rs_rect(r);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", base ? "Back to the game's own number" : "Back to all rooms' number");
        } else if (!base)
            lk_rs_rect(r, true);
        ImGui::PopID();
        return c;
    };
    float lw = 0;
    for (const Row& w : rows) lw = std::max(lw, ImGui::CalcTextSize(w.label).x);
    if (!ImGui::BeginTable("lxlook", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings)) return false;
    ImGui::TableSetupColumn("##n", ImGuiTableColumnFlags_WidthFixed, lw + 4);
    ImGui::TableSetupColumn("This room");
    ImGui::TableSetupColumn("All rooms");
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted("This room");
    if (!k.is_default()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset###lk_rs")) {
            for (unsigned bit = LK_SHADOW; bit <= LK_FALLOFF; bit <<= 1) k.set(bit, RoomLook().get(bit));
            k.own = 0;   // its emissive areas and his polygons not baked are none of these numbers: they stay
            ch = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Every number of this room back to all rooms'");
    }
    ImGui::TableNextColumn();
    const fs::path bf = lights_base_file();
    ImGui::TextUnformatted("All rooms");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The numbers every room starts from: a room takes each one it does not set itself.\n%s",
                          bf.empty() ? (bakes_in_mod() ? "No package to keep them in yet" : "No RoomBake folder")
                                     : ((lk_base_have_ ? "Kept in " : "None set yet; kept in ") + bake_where(bf)).c_str());
    const bool changed = base_dirty();
    if (changed) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Revert###lkb_back")) lk_base_ = lk_base_file_;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All rooms' numbers as they are saved");
    }
    for (int r = 0; r < 7; r++) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(rows[r].label);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", rows[r].tip.c_str());
        ImGui::TableNextColumn();
        ch = cell(r, k, lk_base_, false) || ch;
        ImGui::TableNextColumn();
        cell(r, lk_base_, RoomLook(), true);
    }
    ImGui::EndTable();
    const ImVec4 warn(1.0f, 0.75f, 0.3f, 1);
    ImGui::PushTextWrapPos(0);
    if (!lk_base_err_.empty()) ImGui::TextColored(warn, "All rooms: %s - %s", bake_where(bf).c_str(), lk_base_err_.c_str());
    if (changed) ImGui::TextColored(warn, "%s", "All rooms changed: Save writes them; every room's light map is then of the old numbers (Bake all lights)");
    ImGui::PopTextWrapPos();
    return ch;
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
    const std::string out = ride_out(L);   // 25.12.2026 (S193): the ones that are out on the way: grey
    for (int i = 0; i < (int)V.size(); i++) {
        RoomLight l = V[(size_t)i];
        if ((size_t)i < out.size() && out[(size_t)i] == '1') l.on = false;
        lx_light_lines(L.c.room, l, own && lights_is_picked(i), i == hov, lines);
    }
    lights_lines_key_ = lx_key(V, sel, grp, hov, L.c.file) + out;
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

// (S193) the lights where a scene has them (scene_lamps_now): their shapes and the way they shine, no posts to the floor
void App::lights_at_lines(Loaded& L, const std::vector<RideLamp>& at, std::vector<float>& lines) {
    const std::vector<RoomLight>& V = L.ed.lights;
    for (size_t i = 0; i < V.size() && i < at.size(); i++) {
        RoomLight l = V[i];
        for (int k = 0; k < 3; k++) l.pos[k] += (int)std::lround(at[i].d[k]);
        if (at[i].lit < 0.5f) l.on = false;
        lx_light_lines(L.c.room, l, false, false, lines, false);
    }
}

void App::lights_bulbs(Loaded& L, float x0, float y0, float w, float h, bool own, const View3D* view, const std::vector<RideLamp>* at) {
    ensure_edit(L);
    const std::vector<RoomLight>& V = L.ed.lights;
    if (V.empty() || (at && at->size() != V.size())) return;
    const View3D& V3 = view ? *view : v3d_;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
    const bool mine = own && lights_room_f_ == L.c.file;   // (S37c) all the picked lit
    int hov = -1;
    if (own) hov = lx_hov >= 0 ? lx_hov : room_list_k_ == 11 ? room_list_i_ : lx_row_hov;
    else hov = room_hov_k_ == 11 ? room_hov_i_ : room_list_k_ == 11 ? room_list_i_ : -1;
    float e[3];
    V3.eye_mm(e);
    struct B { int i; float sx, sy, d; };
    std::vector<B> bs;
    for (int i = 0; i < (int)V.size(); i++) {
        const RoomLight& l = V[(size_t)i];
        float sx, sy, p[3];
        for (int k = 0; k < 3; k++) p[k] = (float)l.pos[k] + (at ? (*at)[(size_t)i].d[k] : 0.f);
        if (!V3.project(p[0], p[1], p[2], sx, sy)) continue;
        const float dx = p[0] - e[0], dy = p[1] - e[1], dz = p[2] - e[2];
        bs.push_back({i, sx, sy, dx * dx + dy * dy + dz * dz});
    }
    std::sort(bs.begin(), bs.end(), [](const B& a, const B& b) { return a.d > b.d; });   // the near ones over the far
    if (own && ride_on(L) && ride_lamp_.size() == V.size()) at = &ride_lamp_;   // 25.12.2026 (S193): a lamp whose wall is not there is out
    for (const B& b : bs) {
        RoomLight l = V[(size_t)b.i];
        if (at && (*at)[(size_t)b.i].lit < 0.5f) l.on = false;
        lx_bulb(dl, ImVec2(x0 + b.sx, y0 + b.sy), l, own, mine && lights_is_picked(b.i), b.i == hov);
    }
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
    t.all = light_view() == 1;   // (S36) every lamp adds its light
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
    if (!lights_same(L.ed.lights, L.ed.lights_orig) || L.ed.look != L.ed.look_orig) return 3;   // (S38h) the room's look too
    if (mode_on() && L.c.file && !room_under_file(*L.c.file, "lights.json").empty()) return 3;   // (S182, the review) a game mode over the mod's lights: those, not RoomBake's
    if (!lb_have_ || !lb_ok_) return 0;
    if (lb_made_ == "DinoCrisisME auto-light") return 1;
    if (lb_made_ == "DinoCrisisME Studio") return 2;
    return 0;
}

// 22.12.2026 (S187, the review: a name given to the game's own lamp made the room's lights the mod's own, map and all): names are kept
// with lights of the player's - changed here, the mod's, or RoomBake's by Bake lights; the game's own (the disc's, its guess of them,
// those under a game mode) have no place for one
bool App::lights_named(Loaded& L) {
    const RoomEdit& E = L.ed;
    if (!lights_same(E.lights, E.lights_orig) || E.look != E.look_orig) return true;
    if (mode_on() || (lights_same(E.lights, E.lights_disc) && E.look.is_default() && E.look.glow.empty() && E.look.dyn.empty())) return false;
    std::error_code ec;
    if (L.c.file && fs::is_regular_file(room_mods_dir(*L.c.file) / "lights.json", ec)) return true;
    lights_bake_read(L);
    return lb_have_ && lb_ok_ && lb_made_ == "DinoCrisisME Studio";
}

void App::lights_game_stop() {
    // 21.12.2026 (S177): the maps for the game still baking (asked on the Light sources page: Save, Bake lights, the batch) finish and
    // are written before the studio closes - a room whose lights are saved is not left without its map. 22.12.2026 (S182): the
    // window waits for them (quit_maps_popup), its Close now lets them go: then all are cancelled here
    if (quit_maps_drop_) {
        for (std::unique_ptr<GameBake>* p : {&gb_, &gw_})
            if (*p) gb_old_.push_back(std::move(*p));
        for (auto& b : gb_left_) gb_old_.push_back(std::move(b));
        gb_left_.clear();
    }
    gb_leave(gb_);
    gb_leave(gw_);
    if (!gb_left_.empty())
        std::fprintf(stderr, "lights: %d light map(s) for the game still baking - finished and written before the studio closes%c",
                     (int)gb_left_.size(), 10);
    for (auto& b : gb_left_) {
        if (b->th.joinable()) b->th.join();
        lightmap_left(*b);
    }
    gb_left_.clear();
    for (auto& b : gb_old_) b->cancel = 1;
    for (auto& b : gb_old_)
        if (b->th.joinable()) b->th.join();
    gb_old_.clear();
    for (auto& s : shades_) {   // (S199) the contact shadows: as the maps
        if (quit_maps_drop_) s->cancel = 1;
        if (s->th.joinable()) s->th.join();
    }
    shade_tick();
}

// 22.12.2026 (S182, the audit: another image opened during a bake - the map of the old image's room could be written as the new
// one's): the bakes are let go (the room's page bakes its map the next time) and nothing of the old image's rooms is kept
void App::lights_game_reset() {
    const bool drop = quit_maps_drop_;
    quit_maps_drop_ = true;
    lights_game_stop();
    quit_maps_drop_ = drop;
    gb_go_ = gb_whole_ = gb_back_on_ = false;
    gb_go_room_ = gb_want_f_ = lm_last_room_ = nullptr;
    gb_back_states_.clear();
    lms_seen_.clear();
    lms_rekey_.clear();
    lm_want_.clear();
    lm_asked_.clear();
    lm_keep_.clear();
    lms_key_.clear();
    lmb_ = LmBatch();
    const std::string req = lxc_.req;   // --lights-copy (the checks): asked before the image opens
    lxc_ = LxCopyRun();
    lxc_.req = req;
    gb_view_gen_ = ~0u;
    gb_mesh_ = gb_list_ = gb_mapmesh_ = 0;
    shade_mesh_ = shade_geo_ = 0;
    shade_stamp_.clear();
    gb_want_.clear();
    gb_mapsig_.clear();
    gb_shown_.clear();
    gb_tried_.clear();
    lb_file_.clear();
}

namespace {
const char* const kSkyRooms[] = {"10A", "10D", "10E", "112", "114", "200", "201", "202", "400", "403", "404", "405", "407"};
std::string lx_bytes(const void* p, size_t n) { return std::string((const char*)p, n); }
// 16.12.2026 (S162): the view's live light's rays - DCME_LIVE_SAMP (a texel's rays a lamp at most, 16), DCME_LIVE_RAYS (the bounce's,
// 16); checks
int live_env(const char* k, int def, int lo, int hi) {
    const char* v = std::getenv(k);
    return v && *v ? std::clamp(std::atoi(v), lo, hi) : def;
}
}  // namespace

// 18.12.2026 (S168): the bake lights a capsule as a line of light (relight_game.inc rl_cap_env; DCME_RELIGHT_CAPSULE=0 - a point at
// its middle, as before)
static bool lx_cap_line_on() {
    static int v = -1;
    if (v < 0) {
        const char* e = std::getenv("DCME_RELIGHT_CAPSULE");
        v = (e && *e == '0') ? 0 : 1;
    }
    return v != 0;
}
// 18.12.2026 (S169): the bake casts a directional light's shadow (relight_game.inc rl_dir_shadow_env; DCME_RELIGHT_DIR_SHADOW=0 - none,
// as before)
static bool lx_dir_shadow_on() {
    static int v = -1;
    if (v < 0) {
        const char* e = std::getenv("DCME_RELIGHT_DIR_SHADOW");
        v = (e && *e == '0') ? 0 : 1;
    }
    return v != 0;
}

// 14.12.2026 (S129): the emissive areas of the look the game takes with that light file (none with the painted light) into the view v; VT - its
// list, disp - Edit Mesh's or a scene's (disp_keys_), vgen - that mesh's number
void App::lights_emissive(Loaded& L, View3D& v, const RoomLook& look, const std::vector<MTri>& VT, bool disp, unsigned vgen) {
    const size_t n = VT.size();
    std::vector<View3D::EmArea> em;
    for (const TexGlow& g : look.glow) {
        View3D::EmArea a;
        a.tpage = g.tpage;
        a.clut = g.clut;
        memcpy(a.r, g.rect, sizeof a.r);
        a.round = g.round;
        a.soft = g.soft;
        a.power = g.power;
        em.push_back(a);
    }
    // 14.12.2026 (S137, the player: "only certain lamps should glow"): an area of some polygons only - each triangle of the view
    // the areas of its texture it does not glow with (bit n: the n-th of them, as the view's batch takes them); the polygon as the
    // marks key it: Edit Mesh's (disp_keys_), else of the room mesh's groups (room_mesh's room and pieces; poly_of)
    bool some = false;
    for (const TexGlow& g : look.glow) some = some || g.only;
    if (!some) {
        v.set_emissive(em);
        return;
    }
    uint64_t eh = 1469598103934665603ull;
    auto emix = [&eh](uint64_t x) { eh = (eh ^ x) * 1099511628211ull; };
    emix(vgen);
    emix(disp ? 1 + disp_keys_.size() : 0);
    for (const TexGlow& g : look.glow) {
        emix((uint64_t)g.tpage | ((uint64_t)g.clut << 16) | ((uint64_t)g.only << 32) | ((uint64_t)g.polys.size() << 33));
        for (const GlowPoly& p : g.polys) emix((uint64_t)p.gp | ((uint64_t)(uint8_t)p.tq << 32) | ((uint64_t)(uint32_t)p.i << 40));
    }
    if (eh != gb_emsig_ || gb_emoff_.size() != n) {
        gb_emsig_ = eh;
        gb_emoff_.assign(n, 0);
        const std::vector<BakeGroup> egr = disp ? std::vector<BakeGroup>() : bake_groups(L.c);
        const bool whose = !disp && pick_tris_.size() >= n;
        for (size_t i = 0; i < n; i++) {
            const MTri& t = VT[i];
            if (t.tpage == 0xFFFF) continue;
            PolyKey k;
            bool have = false;
            if (disp) {
                if (i < disp_keys_.size()) k = disp_keys_[i];
                have = k.tq != 0 && !piece_copy_key(k.gp);
            } else if (!whose || pick_tris_[i].kind <= 1) have = poly_of(egr, t, k);
            const GlowPoly p{k.gp, k.tq, k.i};
            int b = 0;
            for (const TexGlow& g : look.glow) {
                if (b >= 8) break;
                if (!glow_tex(g, t.tpage, t.clut)) continue;
                if (g.only && (!have || !glow_on(g, p))) gb_emoff_[i] |= (uint8_t)(1u << b);
                b++;
            }
        }
    }
    v.set_emissive(em, &gb_emoff_);
}

// (S195) the moon and the fixtures' light of a room - of the page's view (lights_game) and of a scene (scene_map). T - the room's light table, file - the lights of its
// file, fix - its glowing fixtures
static View3D::GameLight lx_sky(const std::string& st, const Bytes& T, const std::vector<RoomLight>* file, const std::vector<GlowFixture>& fix) {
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
        sky.nglow = std::min((int)fix.size(), 64);
        for (int i = 0; i < sky.nglow; i++) {
            const GlowFixture& f = fix[(size_t)i];
            for (int q = 0; q < 3; q++) {
                sky.gpos[i][q] = f.pos[q];
                sky.gcol[i][q] = f.col[q];
            }
            sky.gpos[i][3] = f.reach;
        }
    }
    return sky;
}

// 25.12.2026 (S195): the light map a scene of the room is lit by (ui_ride.cpp scene_light): the one the Light sources page showed last, when it is
// of the room's lights as they are now (the live light of lights not saved too), else the file beside the saved lights - the game's.
// false - none: the scene stays in the game's painted light (scm_no_: the room has lights and their map is not baked)
bool App::scene_map(Loaded& L) {
    scm_no_ = false;
    const int src = lights_game_src(L);
    auto none = [&](const char* why) {   // said once
        static std::string last;
        const std::string s = L.c.file->stem + " - a scene in the game's painted light: " + why;
        if (s != last) std::fprintf(stderr, "lights: %s%c", s.c_str(), 10);
        last = s;
        return false;
    };
    if (!src) return none("no light file to bake");
    RoomEdit& E = L.ed;
    if (src < 3 && !(lb_have_ && lb_ok_)) return none("RoomBake's lights cannot be read");
    const std::vector<RoomLight>& list = src == 3 ? E.lights : lb_list_;
    const RoomLook& raw = src == 3 ? E.look : lb_look_;
    const int room = two_sided_room_code(L.c.file->stem);
    if (gb_of_.f == L.c.file && gb_mapmesh_ == gb_mesh_ && !gb_mapsig_.empty() && !gb_light_.T.empty() && gb_light_.live.size() == 1024u * 4u &&
        gb_rec_.size() == gb_model_.meta.size() && std::any_of(gb_rec_.begin(), gb_rec_.end(), [](uint32_t r) { return r != 0; }) &&
        lights_same(gb_of_.lights, list) && gb_of_.look == raw) {
        const std::string key = strfmt("view|%p|", (const void*)L.c.file) + gb_mapsig_ + (gb_mapquick_ ? "|q" : "|f");
        if (scm_.key != key) {
            scm_.g = gb_light_;
            scm_.v12 = gb_model_.v12;
            scm_.rec = gb_rec_;
            scm_.tau = gb_model_.tau;
            scm_.quick = gb_mapquick_;
            scm_.key = key;
        }
    } else {
        fs::path mf;
        LmKeep* K = lightmap_k(L, list, raw, "scene", mf);
        std::error_code ec;
        LightMapKey have;
        scm_no_ = true;
        if (!K) return none("its lights are not saved");
        if (!K->same || base_dirty()) return none("its lights are not the saved ones");
        if (!fs::is_regular_file(mf, ec) || !lightmap_key(mf, have)) return none("no light map of it is baked");
        if (have.lights_sha1 != K->lights_sha1 || have.base_sha1 != K->base_sha1) return none("its light map is of other lights");
        const std::string key = path_u8(mf) + strfmt("|%lld|", (long long)fs::last_write_time(mf, ec).time_since_epoch().count()) + have.lights_sha1 + have.base_sha1;
        if (scm_.key != key) {
            if (scm_bad_ == key) return false;
            SceneMap m;
            std::string err;
            if (!lightmap_read(mf, 0, m.g.W, m.g.H, m.g.TH, m.tau, m.g.E, m.g.T, err, &m.v12, &m.rec)) {
                scm_bad_ = key;
                std::fprintf(stderr, "lights: %s - its light map for a scene: %s%c", L.c.file->stem.c_str(), err.c_str(), 10);
                return false;
            }
            const RelightJob J = lights_job(list, look_eff(raw), room, src);
            relight_live_row(J, m.g.E, m.g.live);
            for (int q = 0; q < 3; q++) m.g.amb[q] = J.amb[q];
            m.key = key;
            scm_ = std::move(m);
        }
        scm_no_ = false;
    }
    if (scm_.sky_k != scm_.key) {   // (S163) in his own lights the moon and the fixtures' light are his lamps; over the auto-light - as the game adds them
        scm_.sky_k = scm_.key;
        scm_.g.moon = false;
        scm_.g.nglow = 0;
        if (src == 1) {
            Bytes T;
            int c[3];
            lx_centre(L.c.room, c);
            RoomLights g;
            if (lights_parse(L.c.room.lights, g, c)) T = g.sec;
            const std::vector<MTri> tris = room_tris_placed(L.c, E.pieces, nullptr, nullptr, nullptr, true);
            std::vector<GlowFixture> fix;
            relight_fixtures(tris, std::vector<uint8_t>(tris.size(), 1), room_vram(L), room, fix);
            const View3D::GameLight sky = lx_sky(strfmt("ST%03X", (unsigned)room), T, &list, fix);
            scm_.g.moon = sky.moon;
            memcpy(scm_.g.mdir, sky.mdir, sizeof sky.mdir);
            memcpy(scm_.g.mcol, sky.mcol, sizeof sky.mcol);
            scm_.g.nglow = sky.nglow;
            memcpy(scm_.g.gpos, sky.gpos, sizeof sky.gpos);
            memcpy(scm_.g.gcol, sky.gcol, sizeof sky.gcol);
        }
    }
    scm_.look = look_eff(raw);
    return true;
}

void App::lights_game(Loaded& L) {
    for (size_t i = 0; i < gb_old_.size();) {   // the cancelled bakes that are done leave
        if (gb_old_[i]->done.load()) {
            if (gb_old_[i]->th.joinable()) gb_old_[i]->th.join();
            gb_old_.erase(gb_old_.begin() + (ptrdiff_t)i);
        } else i++;
    }
    gb_status_.clear();
    // 14.12.2026 (S130): Edit Mesh sets the view's mesh itself (disp_refresh: disp_mesh_, what it leaves out drawn as ghosts), the
    // other pages by room_mesh (view_tris_): the Light list over the view lights either - on Edit Mesh what the game does not draw
    // there (hidden, cut, Other pieces) is out of the bake, as the items' boxes and the enemies of room_mesh's list
    const bool disp = sel_.k == K_DISPLAY;
    const std::vector<MTri>& VT = disp ? disp_mesh_ : view_tris_;
    const std::vector<View3D::TriFx>& VF = disp ? disp_mesh_fx_ : view_fx_;
    const unsigned vgen = disp ? disp_view_gen_ : view_gen_;
    if (!L.c.is_room || !L.c.file || VT.empty() || v3d_.mesh_gen() != vgen || (!disp && pick_f_ != L.c.file)) return;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    // 20.12.2026 (S174): the map for the game is baked of the room with every state in the view (its later versions marked,
    // pick_fill) - a state picked on the Light sources page goes back to All states when that bake is asked (Bake lights, Bake this
    // room, Light maps: all rooms): state_corner sets it and makes the view's mesh again, the bake starts on it
    // 22.12.2026 (S182, the audit: with Dynamic off over the view the map went out without the pieces the game changes - the game
    // drew them in its old painted light): Dynamic on for it too; the view goes back as it was once the bake has the room
    if (gb_go_ && gb_go_room_ == L.c.file && sel_.k == K_LIGHTS && (E.shown_now() || !view_dyn_)) {
        if (!gb_back_on_) {
            gb_back_on_ = true;
            gb_back_dyn_ = view_dyn_;
            gb_back_states_.clear();
        }
        gb_back_states_.emplace(L.c.file, E.state_view);
        gb_whole_ = true;   // state_corner: every state and piece, the view's mesh again
        return;
    }
    const int room = two_sided_room_code(L.c.file->stem);
    const Vram& vr = room_vram(L);
    const size_t n = VT.size();
    // the view's mesh: the bake leaves out the items' boxes and the enemies, the fixtures are of the room's block (the game builds
    // them from it: its pieces too, not the items' models)
    // 21.12.2026 (S178): his dynamic polygons (RoomLook::dyn) changed - the view's marks made again (the mesh's hash takes them)
    uint64_t dsig = 1469598103934665603ull;
    for (const GlowPoly& p : E.look.dyn)
        dsig = (dsig ^ (((uint64_t)p.gp << 24) ^ ((uint64_t)(uint8_t)p.tq << 16) ^ (uint64_t)(uint32_t)p.i)) * 1099511628211ull;
    if (gb_view_gen_ != vgen || gb_dyn_sig_ != dsig) {
        gb_view_gen_ = vgen;
        gb_dyn_sig_ = dsig;
        const bool whose = !disp && pick_tris_.size() >= n;
        std::vector<uint8_t> skip(n, 0), two(n, 0), use(n, 0), late(n, 0);
        std::vector<int> thing(n, 0);   // (S182) what moves, comes or goes: which thing it is of
        // 20.12.2026 (S174): the room's later versions (pick_fill) are out of the bake: no shadow, no bounce, no glow of theirs, no
        // patch on them (relight_model); the mesh's hash takes the mark, so only the maps of the rooms that have such pieces are
        // baked again. DCME_BAKE_LATE=0 - every version baked together, as before
        // 21.12.2026 (S178): the reasons by bake_out_flags (Show the bake outlines them so), his dynamic polygons too (4)
        // 21.12.2026 (S176, the game session from his slot 8, ST206: the box he moved left a dark baked patch where it had stood):
        // the game draws a room with another room's model and map (its pairs DC_ROOM_SUBST), so that map is the other room's too -
        // a piece whose group moves there (pick_fill: PickTri::shmv) stays out of the bake as the later versions do. The player's
        // rule: the light and shadow of the moving things are not baked. DCME_BAKE_SHARED_MOVES=0 - baked as before
        // 22.12.2026 (S182): and what the game moves, shows or takes away while Regina is in the room (8): its shadow stayed on the
        // floor when it was gone
        std::vector<uint8_t> why;   // (S174, S176, S178) 1 a later version, 2 it moves in a room drawn with this map, 4 his dynamic
        if (whose) bake_out_flags(L, VT, why);
        why.resize(n, 0);
        std::vector<uint8_t> solid;   // (S189) marked see-through, drawn solid by the game: my light on them now, so the maps of the
        relight_solid(VT, vr, solid);  // rooms that have such polygons are old (of the others - as they were)
        // 25.12.2026 (S190, the light maps of the outdoor rooms; the player to the game session: "separate the sky ... in the light as
        // a whole it must not count"): the sky is no wall - out of the bake altogether: no patch (the dome took 44 .. 73 percent of
        // the map's texels, the ground's shadows went coarser for it), no light on it, no shade and no bounce of it
        const std::vector<BakeGroup> skyg = sky_groups(L.c);
        std::vector<uint8_t> insky(skyg.empty() ? 0 : n, 0);
        uint64_t h = 1469598103934665603ull, h2 = h;   // (S182) h - the view's whole list (as S181 signed the map), h2 - the room's part
        bool room_tri = true;
        auto mix = [&](uint64_t x) {
            h = (h ^ x) * 1099511628211ull;
            if (room_tri) h2 = (h2 ^ x) * 1099511628211ull;
        };
        for (size_t i = 0; i < n; i++) {
            const int k = whose ? pick_tris_[i].kind : 0;
            const bool out = disp && i < disp_mesh_cat_.size() && disp_mesh_cat_[i] != 0;   // (S130) Edit Mesh: not drawn by the game
            late[i] = (why[i] & 7) ? 1 : (why[i] & 8) ? 2 : 0;
            if (late[i] == 2) thing[i] = k == 1 ? pick_tris_[i].owner + 1 : 0x10000 + (int)VT[i].group;   // the piece at its place; a group of the room's body
            // (S182, the review) an item's own model (2) too, as its box: it is picked up - its shadow stayed baked where it lay; the
            // game lights it by the room's lamps
            skip[i] = k >= 2 || out;
            PolyKey pk;
            if (!insky.empty() && k < 2 && poly_of(skyg, VT[i], pk)) skip[i] = insky[i] = 1;   // (S190)
            use[i] = (k == 0 || k == 1) && !out && late[i] != 1;
            two[i] = i < VF.size() && VF[i].two_sided;
            room_tri = !skip[i];   // an enemy, an item (its box, its model): not in the bake, not in the map's signature
            const MTri& t = VT[i];
            for (int c = 0; c < 3; c++) {
                mix((uint64_t)(uint16_t)t.v[c].x | ((uint64_t)(uint16_t)t.v[c].y << 16) | ((uint64_t)(uint16_t)t.v[c].z << 32) |
                    ((uint64_t)t.v[c].u << 48) | ((uint64_t)t.v[c].v << 56));
                mix(t.rgb[c]);
            }
            mix((uint64_t)t.tpage | ((uint64_t)t.clut << 16) | ((uint64_t)t.code << 32) | ((uint64_t)t.part << 40) |
                ((uint64_t)(skip[i] | (two[i] << 1) | (use[i] << 2) | (late[i] << 3)) << 48));
            mix((uint64_t)t.group | ((uint64_t)t.rec << 16));
            if (solid[i] && !skip[i]) mix(((uint64_t)0x5354u << 48) | (uint64_t)t.rec);   // (S189)
            if (i < VF.size() && VF[i].sn)   // (S154) the smoothed things' corners (the bake lights them by these normals)
                for (int c = 0; c < 3; c++)
                    mix(((uint64_t)0x534Eu << 48) | (uint64_t)(uint16_t)(int16_t)std::lround(VF[i].n[c][0] * 4096.f) |
                        ((uint64_t)(uint16_t)(int16_t)std::lround(VF[i].n[c][1] * 4096.f) << 16) |
                        ((uint64_t)(uint16_t)(int16_t)std::lround(VF[i].n[c][2] * 4096.f) << 32));
        }
        room_tri = true;
        for (size_t i = 0; i < vr.px.size(); i += 4) {
            uint64_t w = 0;
            for (size_t q = 0; q < 4 && i + q < vr.px.size(); q++) w |= (uint64_t)vr.px[i + q] << (16 * q);
            mix(w);
        }
        mix((uint64_t)(unsigned)room);
        if (h != gb_list_ || h2 != gb_mesh_) {
            gb_list_ = h;
            gb_mesh_ = h2;
            gb_model_ = RelightJob();
            relight_model(VT, skip, two, late, vr, room, gb_model_, gb_poly_, gb_flag_, thing);
            gb_model_.room = room;   // (S199) shade_geo
            gb_rec_.assign(gb_model_.meta.size(), 0u);   // (S195) each polygon's record, for a scene of this room (scene_map); Edit Mesh's list has none
            for (size_t i = 0; !disp && i < n && i < gb_poly_.size(); i++)
                if (gb_poly_[i] > 0 && (size_t)gb_poly_[i] <= gb_rec_.size() && VT[i].group != 0xFFFF && !(whose && pick_tris_[i].kind >= 2))
                    gb_rec_[(size_t)gb_poly_[i] - 1] = 0x100000u + VT[i].rec;
            gb_live_.assign(gb_model_.meta.size(), 0);   // (S194) out of the bake but standing there: his dynamic ones, what moves in another room with this map
            for (size_t i = 0; i < n && i < gb_poly_.size(); i++)
                if ((why[i] & 6) && !(why[i] & 17) && gb_poly_[i] > 0 && (size_t)gb_poly_[i] <= gb_live_.size()) gb_live_[(size_t)gb_poly_[i] - 1] = 1;
            if (!insky.empty()) {   // (S190) the view draws it as the game paints it
                std::set<uint32_t> sp;
                for (size_t i = 0; i < n && i < gb_flag_.size(); i++)
                    if (insky[i]) {
                        gb_flag_[i] |= RL_SKY;
                        sp.insert(VT[i].rec);
                    }
                std::fprintf(stderr, "lights: %s - the sky is not of the light map, drawn as the game paints it: %d polygons (DCME_BAKE_SKY=1 - "
                                     "baked as the walls)%c",
                             L.c.file->stem.c_str(), (int)sp.size(), 10);
            }
            {   // (S174, S176, S178) each reason's triangles and polygons
                size_t nl[4] = {0, 0, 0, 0};
                std::set<int> pl[4];
                for (size_t i = 0; i < n; i++)
                    for (int w = 0; w < 4; w++)
                        if (why[i] & (1 << w)) {
                            nl[w]++;
                            if (i < gb_poly_.size() && gb_poly_[i] > 0) pl[w].insert(gb_poly_[i]);
                        }
                if (nl[3])
                    std::fprintf(stderr, "lights: %s - what the game moves, shows or takes away leaves no shadow and no bounce on the room in "
                                         "the bake, its own light stays: %d triangles, %d of %d polygons (DCME_BAKE_COMES=1 - baked as the walls)%c",
                                 L.c.file->stem.c_str(), (int)nl[3], (int)pl[3].size(), (int)gb_model_.meta.size(), 10);
                if (nl[2])
                    std::fprintf(stderr, "lights: %s - the polygons he made dynamic stay out of the bake: %d triangles, %d of %d polygons "
                                         "(the room's lights.json \"dynamic\")%c",
                                 L.c.file->stem.c_str(), (int)nl[2], (int)pl[2].size(), (int)gb_model_.meta.size(), 10);
                if (nl[0])
                    std::fprintf(stderr, "lights: %s - the room's later versions stay out of the bake: %d triangles, %d of %d polygons "
                                         "(pieces its first state does not show)%c",
                                 L.c.file->stem.c_str(), (int)nl[0], (int)pl[0].size(), (int)gb_model_.meta.size(), 10);
                if (nl[1])
                    std::fprintf(stderr, "lights: %s - its pieces that move in %s (the game draws it with this room's map) stay out of the "
                                         "bake: %d triangles, %d of %d polygons (DCME_BAKE_SHARED_MOVES=0 - baked as before)%c",
                                 L.c.file->stem.c_str(), pick_shmv_.c_str(), (int)nl[1], (int)pl[1].size(), (int)gb_model_.meta.size(), 10);
            }
            // 16.12.2026 (S154, the player, ST103's corpse in My light: "the faces are hard there... the light on the corpse should
            // lie smoothly"): the things the bake's "smooth" smooths - their corners' normals (smooth_fx, as Original and Characters
            // light them) into the job: a quad's first half gives its corners 0, 1, 2, the second half (its 1, 3, 2) its corner 3
            gb_model_.sn.clear();
            for (size_t i = 0; i < n && i < VF.size(); i++) {
                const int id = i < gb_poly_.size() ? gb_poly_[i] : 0;
                if (!VF[i].sn || id <= 0 || (size_t)id > gb_model_.meta.size()) continue;
                if (gb_model_.sn.empty()) gb_model_.sn.assign(gb_model_.meta.size() * 12u, 0.f);
                float* s = &gb_model_.sn[(size_t)(id - 1) * 12u];
                const bool quad = (gb_model_.meta[(size_t)id - 1] & 4u) != 0;
                if (quad && VT[i].part == 2) memcpy(s + 9, VF[i].n[1], 3 * sizeof(float));
                else {
                    memcpy(s, VF[i].n, 9 * sizeof(float));
                    if (!quad) memcpy(s + 9, VF[i].n[2], 3 * sizeof(float));
                }
            }
            relight_fixtures(VT, use, vr, room, gb_fix_);
        }
        gb_shown_.clear();   // the view's new list: the light into it again
        gb_tried_.clear();   // (S161) its map file looked at again
    }
    // the light file the game reads (the bake's lights, the moon's directional lights) and the table it has in memory: the mod's
    // lights.json goes into the room's table (convert.cpp), the RoomBake's does not
    // 13.12.2026 (S123, the player: "to see the current lighting system, the new lighting system I make and set up in the studio,
    // and the game without my lighting; lit, unlit"): Original and Unlit bake nothing (the painted light; each polygon's own
    // colour). 14.12.2026 (S130): My light + original - My light's bake (the view puts the painted light under its light); the
    // disc's lamps gone from the list (the Light list over the view: light_list)
    const int vm = light_view();
    int src = lights_game_src(L);
    const std::vector<RoomLight>* file = src == 3 ? &E.lights : (lb_have_ && lb_ok_) ? &lb_list_ : nullptr;
    RoomLook look = look_eff(src == 3 ? E.look : lb_look_);   // 12.11.2026 (S38h): the room's look the game takes with that file;
                                                              // (S123) the base's numbers where the room sets none
    if (vm == 3 || vm == 5) {
        src = 0;
        file = nullptr;
    }
    Bytes T;
    {
        int c[3];
        lx_centre(L.c.room, c);
        RoomLights g;
        if (lights_parse(L.c.room.lights, g, c)) T = src == 3 ? lights_build(g, E.lights) : g.sec;
    }
    // 17.12.2026 (S167, the player in ST309: "I cannot take polygons out of the emissive I put on: some parts of the pipes and two
    // boxes stay white"): each polygon of the bake - taken out of the emissive areas of its texture or a lamp of one (glow_class); the
    // bake tones a taken-out one no brighter than the room (RelightJob::notone), its signature says them (none - as before)
    {
        uint64_t nh = 1469598103934665603ull;
        auto nmix = [&nh](uint64_t x) { nh = (nh ^ x) * 1099511628211ull; };
        nmix(vgen);
        nmix(gb_mesh_);
        nmix(disp ? 1 : 0);
        nmix(gb_model_.meta.size());
        for (const TexGlow& g : look.glow) {
            nmix((uint64_t)g.tpage | ((uint64_t)g.clut << 16) | ((uint64_t)g.only << 32) | ((uint64_t)g.polys.size() << 33));
            for (int q = 0; q < 4; q++) nmix((uint64_t)(int64_t)std::lround(g.rect[q] * 100.f));
            for (const GlowPoly& p : g.polys) nmix((uint64_t)p.gp | ((uint64_t)(uint8_t)p.tq << 32) | ((uint64_t)(uint32_t)p.i << 40));
        }
        if (nh != gb_ntsig_) {
            gb_ntsig_ = nh;
            gb_nt_.assign(gb_model_.meta.size(), 0);
            gb_ntn_ = 0;
            gb_ntkey_.clear();
            bool only = false;
            for (const TexGlow& g : look.glow) only = only || g.only;
            if (only) {
                const std::vector<BakeGroup> ng = disp ? std::vector<BakeGroup>() : bake_groups(L.c);
                const bool nwhose = !disp && pick_tris_.size() >= n;
                for (size_t i = 0; i < n && i < gb_poly_.size(); i++) {
                    const int id = gb_poly_[i];
                    if (id <= 0 || (size_t)id > gb_nt_.size()) continue;
                    const MTri& t = VT[i];
                    PolyKey k;
                    bool have = false;
                    if (disp) {
                        if (i < disp_keys_.size()) k = disp_keys_[i];
                        have = k.tq != 0 && !piece_copy_key(k.gp);
                    } else if (!nwhose || pick_tris_[i].kind <= 1) have = poly_of(ng, t, k);
                    const int c = glow_class(look.glow, t, have, GlowPoly{k.gp, k.tq, k.i});
                    uint8_t& v = gb_nt_[(size_t)id - 1];
                    if (c == 2) v = 2;
                    else if (c == 1 && v == 0) v = 1;
                }
                uint64_t kh = 1469598103934665603ull;
                for (size_t q = 0; q < gb_nt_.size(); q++)
                    if (gb_nt_[q] == 1) {
                        gb_ntn_++;
                        kh = (kh ^ (uint64_t)(q + 1)) * 1099511628211ull;
                    }
                if (gb_ntn_ > 0) gb_ntkey_ = strfmt("|notone %d %016llx", gb_ntn_, (unsigned long long)kh);
            }
        }
    }
    // the bake wanted now: what it is baked from (the room, the mesh, the lights, the tone file); a lamp being dragged - when it rests
    std::string sig;
    std::array<std::string, 2> was;   // (S182) as S181 signed the same bake: with RoomBake's lights (2) and the mod's (3) - the same bake
    const std::string st = strfmt("ST%03X", (unsigned)room);
    if (src && file && !gb_model_.meta.empty()) {
        std::string tint = "none", tint_was = "none";
        const fs::path bd = bake_dir();
        std::error_code ec;
        const fs::path tf = bd / "tint" / u8path(st + ".dctint");
        if (!bd.empty() && fs::is_regular_file(tf, ec)) {
            const auto tt = fs::last_write_time(tf, ec).time_since_epoch().count();
            tint_was = strfmt("%lld %llu", (long long)tt, (unsigned long long)fs::file_size(tf, ec));
            const std::string tk = path_u8(tf) + "|" + tint_was;
            if (tk != gb_tint_key_) {
                Bytes tb;
                gb_tint_ = read_file(tf, tb) ? sha1_hex(tb.data(), tb.size()) : std::string("?");
                gb_tint_key_ = tk;
            }
            tint = gb_tint_;
        }
        std::vector<RoomLight> nameless = *file;   // (S184) a lamp's name is none of its light: the maps do not go by it
        for (RoomLight& l : nameless) {
            l.name.clear();
            l.ride = 0;   // 25.12.2026 (S193): nor what it hangs on
        }
        const std::string lj = lights_json(L.c.file->stem, nameless).dump();
        sig = strfmt("%s|%016llx|%d|%s|S182|", st.c_str(), (unsigned long long)gb_mesh_, src == 1 ? 1 : 2, tint.c_str()) + lj;
        for (int q = 0; q < 2; q++) {
            if (src == 1 && q) break;
            static const char* const as = std::getenv("DCME_BAKE_DIR_AS");   // the checks' copies of RoomBake: the path of the one his maps are of
            was[(size_t)q] = strfmt("%s|%016llx|%d|%s|", st.c_str(), (unsigned long long)gb_list_, src == 1 ? 1 : 2 + q, tint_was.c_str()) +
                             (as && *as ? std::string(as) : path_u8(bd)) + "|" + lj;
        }
        const size_t head = sig.size();
        // (S38h) the room's look; (S123) the numbers it is baked with, the base's too
        sig += strfmt("|look %.4f %.4f %.4f %.4f %.4f %.0f", look.shadow, look.painted, look.smooth, look.bounce, look.ambient, look.bounces);
        if (look.falloff > 0.f) sig += strfmt(" falloff %.4f", look.falloff);   // (S161)
        sig += gb_ntkey_;   // (S167) the polygons taken out of an emissive area (toned no brighter than the room); none - as before
        // 26.12.2026 (S201): the panels of a net (two-sided) of several tones are one surface now: in such a room the maps baked before
        // are old; in the others - as before
        if (gb_twomesh_ != gb_mesh_) {
            gb_twomesh_ = gb_mesh_;
            gb_two_ = relight_two_tone(gb_model_);
        }
        if (gb_two_) sig += "|nets one tone";
        // 18.12.2026 (S168): a capsule lights as a line now (relight_game.inc rl_cap_cos): in a room with one the maps baked before are
        // old; a room with none - as before
        if (lx_cap_line_on())
            for (const RoomLight& l : *file)
                if (l.type == LT_POINT && l.on && l.shape == 1 && l.length >= 2) {
                    sig += "|capsule line";
                    break;
                }
        // 18.12.2026 (S169): a directional light casts its shadow now (relight_game.inc lm_vis_dir_tx): in a room with one on the maps
        // baked before are old; a room with none - as before
        if (lx_dir_shadow_on())
            for (const RoomLight& l : *file)
                if (l.type == LT_DIR && l.on && (l.col[0] > 0 || l.col[1] > 0 || l.col[2] > 0) && (l.dir[0] || l.dir[1] || l.dir[2])) {
                    sig += "|dir shadow";
                    if (const char* e = std::getenv("DCME_RELIGHT_DIR_SOFT")) sig += std::string(" soft ") + e;
                    break;
                }
        for (std::string& w : was)
            if (!w.empty()) w += sig.substr(head);   // the look and the rest of it - as they were
    }
    gb_want_was_ = was;
    gb_want_f_ = L.c.file;
    gb_want_whole_ = !disp && sel_.k == K_LIGHTS && view_dyn_ && !E.shown_now();   // the view has all the map for the game is baked of
    const double now = ImGui::GetTime();
    if (sig != gb_want_) {
        gb_want_ = sig;
        gb_want_t_ = now;
    }
    // 16.12.2026 (S161, the player: "do not recompute the light map each time I switch a light source on or off. It takes a hell of
    // a time. Remove it. Let it all be recomputed on Bake lights. For the particular room"): the map for the game is baked when asked
    // (Bake lights, Bake this room, Light maps: all rooms); the map written beside the saved lights, when it is of these very lights
    // and of this bake, is read instead (lightmap_load).
    // 16.12.2026 (S162, the player: "why now, when I move a light in the studio, do the light and shadows not change at all? It must
    // change in real time, as it was before ... that (re-baking automatically each time I switch a light on or off) must not be done,
    // but it must update in real time. As before, it took fractions of a second"): any other change - the view's live light at once:
    // the bake as before S160 (48 mm, no finer edges of shadows) with 16 rays a lamp at most (the bounce 16), shown, never written; the next one
    // starts when it is shown (a lamp dragged: the light follows at the bake's pace). A map for the game still baking when a lamp
    // changes finishes behind it and is written (gw_). The checks (look_probes, lights_probes) bake the full map on every change
    if (gb_go_ && gb_go_room_ != L.c.file) gb_go_ = false;   // asked in another room
    if (gb_go_ && sig.empty()) gb_go_ = false;   // (S182, the review) nothing to bake here (the disc's own lights): it said "baking" for good
    const bool autob = !look_probe_.empty() || !lights_probe_.empty();
    const bool full = gb_go_ || autob;   // the map for the game wanted (else the live light)
    const bool asked = gb_go_ && !sig.empty();
    if (!sig.empty()) {
        // the bake there gives what is wanted (of these lights; a full one when a full one is wanted); the view shows it already (asked:
        // the map shown may be of these lights but read from a file since gone - read or baked again); a live light of the lights a
        // moment ago still baking (let finish: the next one starts when it is shown)
        const bool cover = gb_ && gb_->sig == sig && gb_->mesh == gb_mesh_ && (!gb_->quick || !full);
        const bool shown = !gb_go_ && gb_mapsig_ == sig && gb_mapmesh_ == gb_mesh_ && (!gb_mapquick_ || !full);
        const bool live = !full && gb_ && gb_->quick && !gb_->done.load() && gb_->mesh == gb_mesh_;
        // (S182, the review) that very bake there (its signature has the numbers it took), the base saved again since with others that
        // are not this room's: its map is of the base as it is now
        if (gb_go_ && cover && !gb_->quick && !base_dirty() && (!gb_->base_ok || gb_->base_sha1 != lights_base_sha1())) {
            gb_->base_sha1 = lights_base_sha1();
            gb_->base_ok = true;
        }
        if (gb_go_ && cover) gb_go_ = false;   // that very map for the game baking or baked (lightmap_keep writes it)
        else if (!cover && !shown && !live && (!autob || now - gb_want_t_ >= 0.3)) {
            RelightJob job = lights_job(*file, look, room, src);
            if (gb_ntn_ > 0 && gb_nt_.size() == job.meta.size()) job.notone = gb_nt_;   // (S167)
            const bool read = !autob && gb_tried_ != sig && lightmap_load(L, *file, src == 3 ? L.ed.look : lb_look_, job, sig, was);
            gb_tried_ = sig;
            gb_go_ = false;
            if (!read) {
                if (full && gw_) gb_leave(gw_);   // an older map for the game finishing behind: this one is of the lights now; (S177)
                                                  // the older one still finishes and is written when its lights are the saved ones
                gb_retire(!full);
                if (!full) {   // (S162) the live light
                    job.fine = 1.f;
                    job.samp = live_env("DCME_LIVE_SAMP", 16, 1, 256);
                    job.rays = std::min(job.rays, live_env("DCME_LIVE_RAYS", 16, 8, 512));
                }
                gb_ = std::make_unique<GameBake>();
                GameBake* b = gb_.get();
                b->sig = sig;
                b->sig_was = was;
                b->base_sha1 = lights_base_sha1();   // (S182)
                b->base_ok = !base_dirty();
                b->t0 = ImGui::GetTime();
                b->mesh = gb_mesh_;
                b->lights = *file;
                b->look = src == 3 ? L.ed.look : lb_look_;
                b->src = src;
                b->quick = !full;
                // 21.12.2026 (S177): a map for the game asked on the Light sources page - its room and each polygon's record now: left
                // before it ends (another room or page), it still finishes and is written beside the room's saved lights
                if (full && !autob && sel_.k == K_LIGHTS && src >= 1) {
                    b->file = L.c.file;
                    lightmap_ids(L, job, VT, b->ids);
                    b->ids_ok = true;
                }
                b->job = std::move(job);
                b->th = std::thread([b]() {
                    b->ok = relight_bake(b->job, b->map, &b->cancel);
                    b->done = 1;
                });
            }
        }
    }
    if (asked && !gb_go_ && !autob && sel_.k == K_LIGHTS) shade_go(L, VT);   // (S199) the map read or baking: the contact shadows of the same polygons
    // 21.12.2026 (S177): a map for the game that ended while its room is shown otherwise (another page, another mesh: lightmap_keep
    // writes one only on its Light sources page) - written now from its own arrays and records, before the view takes them
    gb_seen_t_ = ImGui::GetTime();
    if (gb_ && gb_->done.load() && gb_->ok && !gb_->taken && gb_->ids_ok && (sel_.k != K_LIGHTS || gb_->mesh != gb_mesh_)) lightmap_left(*gb_);
    // a map baked: into the light the view keeps (shown at once, and again on a new list of the same mesh); (S161) once, and only on
    // the mesh it was baked of (a map read from its file may have come between)
    if (gb_ && gb_->done.load() && gb_->ok && !gb_->taken && gb_->mesh == gb_mesh_) {
        gb_->taken = true;
        gb_loaded_ = false;
        gb_mapquick_ = gb_->quick;   // (S162) the live light, or the map for the game
        gb_mapsig_ = gb_->sig;
        gb_mapmesh_ = gb_mesh_;
        gb_of_ = {L.c.file, gb_->lights, gb_->look};   // (S195)
        gb_light_.W = gb_->map.W;
        gb_light_.H = gb_->map.H;
        gb_light_.TH = gb_->map.TH;
        gb_light_.E = std::move(gb_->map.E);
        gb_light_.T = std::move(gb_->map.T);
        gb_light_.live = std::move(gb_->map.live);   // (S182)
        gb_->map.E.clear();
        gb_->map.T.clear();
        gb_->map.live.clear();
        gb_light_.poly = gb_poly_;
        for (int q = 0; q < 3; q++) gb_light_.amb[q] = gb_->job.amb[q];   // (S125c) a back's light: the ambient x the room look's
        gb_map_ = gb_->map;   // its numbers (the arrays went to the view's light)
    }
    // 16.12.2026 (S159): the map the view shows, of the lights as they are saved - beside that file, ready for the game; only the
    // Light sources page's (its row, Light maps: all rooms): Edit Mesh and a scene's step show the room otherwise - one map a room
    // (S161) by the lights the bake baked (a lamp changed while it baked: its map is still written when they are the saved ones)
    // (S162) never the live light's
    if (sel_.k == K_LIGHTS && gb_ && gb_->done.load() && gb_->ok && gb_->taken && !gb_->quick && gb_->src >= 1 && gb_mapsig_ == gb_->sig &&
        gb_mapmesh_ == gb_mesh_)
        lightmap_keep(L, *gb_, gb_map_, gb_light_.E, gb_light_.T, VT);
    // (S162) a map for the game that finished behind the live light: written beside its lights when they are the saved ones, from its
    // own arrays (the view shows the live light); it goes once written (or found not saved), failed, or of another room
    if (gw_ && gw_->done.load()) {
        const bool here = sel_.k == K_LIGHTS && gw_->ok && gw_->src >= 1 && gw_->mesh == gb_mesh_;
        if (here) lightmap_keep(L, *gw_, gw_->map, gw_->map.E, gw_->map.T, VT);
        else lightmap_left(*gw_);   // 21.12.2026 (S177): its room shown otherwise - written from the records known when it started
        if (here || !gw_->ok || gw_->job.room != room || gw_->left_tried) gb_old_.push_back(std::move(gw_));
    }
    // (S161) the map shown is the one written beside these saved lights, read from its file: the batch has the room (there already)
    if (src >= 1 && file && sel_.k == K_LIGHTS && gb_loaded_ && gb_mapsig_ == sig && gb_mapmesh_ == gb_mesh_) {
        lm_last_room_ = L.c.file;
        lm_last_res_ = 2;
    }
    View3D::GameLight sky = lx_sky(st, T, file, gb_fix_);   // the moon and the fixtures as they are now
    if (vm == 3 || vm == 5) {   // (S123) Original, Unlit: no moon, no fixtures' light (the game's new light gives them)
        sky.moon = false;
        sky.nglow = 0;
    }
    // 17.12.2026 (S163, the player of ST10E: "the ground is lit brighter, and the metal is lit brighter. While in the original ...
    // much softer and more natural"; "maybe something old is on here and the light sources work some other way"): over a map of
    // his own lights (Bake lights, the mod's lights.json) the view added the moon of the sky and the glowing fixtures' light as over
    // the auto-light (10.11, the game's DC_ROOM_RELIGHT_MOON and _GLOW: the auto-light is fitted to the painted light, which has
    // neither) - but his map has the moon already (Directional 1, the bake's directional light), his lamps stand at the fixtures,
    // and neither addition takes the materials' tone: ST10E's ground and the containers' tops twice the painted light, their sides
    // x1.2. Over his own lights' map (My light, My light + original, Light map): neither; the auto-light's rooms as before.
    // DCME_VIEW_OLD_SKY=1 - as before
    bool sky_own = false;
    if ((vm == 0 || vm == 6 || vm == 7) && src >= 2 && file && (sky.moon || sky.nglow)) {
        static const int old = [] { const char* e = std::getenv("DCME_VIEW_OLD_SKY"); return e && *e == '1' ? 1 : 0; }();
        if (!old) {
            sky.moon = false;
            sky.nglow = 0;
            sky_own = true;
        }
    }
    const std::string skysig = lx_bytes(&sky.moon, 1) + lx_bytes(sky.mdir, sizeof sky.mdir) + lx_bytes(sky.mcol, sizeof sky.mcol) +
                               lx_bytes(&sky.nglow, sizeof sky.nglow) + lx_bytes(sky.gpos, sizeof(float) * 4 * (size_t)sky.nglow) +
                               lx_bytes(sky.gcol, sizeof(float) * 3 * (size_t)sky.nglow);
    // the view: the map of these lights (until it is baked - the last one of this mesh: the light as before the change), else the
    // painted light; the moon and the fixtures as they are now
    const bool map = !sig.empty() && !gb_mapsig_.empty() && gb_mapmesh_ == gb_mesh_;
    const std::string want = strfmt("%u|", vgen) + (map ? gb_mapsig_ : std::string("painted"));
    if (want != gb_shown_) {
        gb_shown_ = want;
        gb_skysig_ = skysig;
        if (map) {
            gb_light_.poly = gb_poly_;   // (S182) the same room, another list of the view (an enemy came or went): its triangles' polygons now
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
    v3d_.game_unlit = vm == 5;   // (S123)
    v3d_.game_paint = vm == 6;   // 14.12.2026 (S130): My light + original
    v3d_.game_lmonly = vm == 7;  // 16.12.2026 (S160): Light map - the map alone, every polygon grey
    lights_emissive(L, v3d_, src && file ? look : RoomLook(), VT, disp, vgen);
    // 17.12.2026 (S167, checks; the player in ST309: "I cannot take polygons out of the emissive I put on: some parts of the pipes
    // and two boxes stay white"): DCME_EMIS_DUMP=<folder> - emis_<room>.txt, written when it changes: each triangle of the view with
    // an emissive area's texture or one the game's shader leaves unlit (a raw texture, a glowing fixture's window, a screen) - its
    // polygon, its flags, its areas (* - its texels under the area; -off - it does not glow with it) and whether an area lights it
    if (const char* dd = std::getenv("DCME_EMIS_DUMP")) {
        uint64_t dh = 1469598103934665603ull;
        auto dmix = [&dh](uint64_t x) { dh = (dh ^ x) * 1099511628211ull; };
        dmix(vgen);
        dmix(gb_mesh_);
        dmix((uint64_t)(unsigned)src | ((uint64_t)(file != nullptr) << 8) | ((uint64_t)disp << 9) | ((uint64_t)(unsigned)vm << 10));
        for (const TexGlow& g : look.glow) {
            dmix((uint64_t)g.tpage | ((uint64_t)g.clut << 16) | ((uint64_t)g.only << 32) | ((uint64_t)g.polys.size() << 33));
            for (const GlowPoly& p : g.polys) dmix((uint64_t)p.gp | ((uint64_t)(uint8_t)p.tq << 32) | ((uint64_t)(uint32_t)p.i << 40));
        }
        static uint64_t dlast = 0;
        if (dh != dlast) {
            dlast = dh;
            std::string s = strfmt("room %s, %s, light view %d, the game's source %d (%s), %d area(s)\n", L.c.file->stem.c_str(),
                                   disp ? "Edit Mesh" : "the room's view", vm, src, file ? "a light file" : "none", (int)look.glow.size());
            for (size_t a = 0; a < look.glow.size(); a++) {
                const TexGlow& g = look.glow[a];
                s += strfmt("A%d page %04X clut %04X rect %g %g %g %g power %g %s", (int)a, g.tpage, g.clut, g.rect[0], g.rect[1], g.rect[2],
                            g.rect[3], g.power, g.only ? strfmt("on %d polygons:", (int)g.polys.size()).c_str() : "on every polygon");
                for (const GlowPoly& p : g.polys) s += strfmt(" %06X%c%d", p.gp, p.tq, p.i);
                s += "\n";
            }
            const std::vector<BakeGroup> dg = bake_groups(L.c);
            const bool dwhose = !disp && pick_tris_.size() >= n;
            int nglow = 0, nlist = 0;
            for (size_t i = 0; i < n; i++) {
                const MTri& t = VT[i];
                const bool tex = (t.code & 4) != 0 && t.tpage != 0xFFFF;
                const int fl = i < gb_flag_.size() ? (int)gb_flag_[i] : -1;
                const int pid = i < gb_poly_.size() ? gb_poly_[i] : 0;
                int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
                for (int c = 0; c < 3; c++) {
                    u0 = std::min(u0, (int)t.v[c].u);
                    u1 = std::max(u1, (int)t.v[c].u);
                    v0 = std::min(v0, (int)t.v[c].v);
                    v1 = std::max(v1, (int)t.v[c].v);
                }
                PolyKey k;
                bool have = false;
                if (disp) {
                    if (i < disp_keys_.size()) k = disp_keys_[i];
                    have = k.tq != 0 && !piece_copy_key(k.gp);
                } else if (!dwhose || pick_tris_[i].kind <= 1) have = poly_of(dg, t, k);
                const GlowPoly p{k.gp, k.tq, k.i};
                std::string ar;
                int b = 0;
                bool lit_by = false;
                for (size_t a = 0; a < look.glow.size() && tex; a++) {
                    const TexGlow& g = look.glow[a];
                    if (b >= 8) break;
                    if (!glow_tex(g, t.tpage, t.clut)) continue;
                    const bool cov = g.rect[0] < (float)(u1 + 1) && g.rect[2] > (float)u0 && g.rect[1] < (float)(v1 + 1) && g.rect[3] > (float)v0;
                    const bool o = g.only && (!have || !glow_on(g, p));
                    if (!o && cov) lit_by = true;
                    ar += strfmt(" A%d%s%s", (int)a, cov ? "*" : "", o ? "-off" : "");
                    b++;
                }
                const bool unlit = tex && fl > 0 && (fl & (RL_GLOWS | RL_RAW | RL_SCREEN)) != 0;
                if (ar.empty() && !unlit) continue;
                // 20.12.2026 (S175): and a polygon of the game's glowing list an area glows on (view3d.cpp uEmG)
                static const bool em_glows = [] { const char* e = std::getenv("DCME_EMIS_GLOWS"); return !(e && *e == '0'); }();
                const bool glows = pid > 0 && (fl == 0 || (em_glows && (fl & 15) == RL_GLOWS)) && lit_by && src && file;
                nglow += glows;
                nlist++;
                const int cx = ((int)t.v[0].x + t.v[1].x + t.v[2].x) / 3, cy = ((int)t.v[0].y + t.v[1].y + t.v[2].y) / 3,
                          cz = ((int)t.v[0].z + t.v[1].z + t.v[2].z) / 3;
                s += strfmt("t%d kind %d %s rec +%X grp %d part %d page %04X clut %04X code %02X uv %d..%d %d..%d at %d %d %d rgb %06X %06X %06X "
                            "flag %d%s%s%s poly %d%s%s",
                            (int)i, dwhose ? (int)pick_tris_[i].kind : -1, have ? strfmt("%06X%c%d", k.gp, k.tq, k.i).c_str() : "nokey", t.rec,
                            (int)t.group, (int)t.part, t.tpage, t.clut, t.code, u0, u1, v0, v1, cx, cy, cz, t.rgb[0] & 0xFFFFFFu, t.rgb[1] & 0xFFFFFFu,
                            t.rgb[2] & 0xFFFFFFu, fl, (fl > 0 && (fl & RL_GLOWS)) ? " GLOWS" : "", (fl > 0 && (fl & RL_RAW)) ? " RAW" : "",
                            (fl > 0 && (fl & RL_SCREEN)) ? " SCREEN" : "", pid, ar.c_str(), glows ? " => EMISSIVE" : "");
                s += strfmt(" | v %d %d %d, %d %d %d, %d %d %d", t.v[0].x, t.v[0].y, t.v[0].z, t.v[1].x, t.v[1].y, t.v[1].z, t.v[2].x, t.v[2].y, t.v[2].z);
                if (disp) s += strfmt(" | cat %d", i < disp_mesh_cat_.size() ? (int)disp_mesh_cat_[i] : -1);
                s += strfmt(" | nt %d", glow_class(look.glow, t, have, p));   // (S167) the bake's class: 1 taken out, 2 a lamp
                s += "\n";
            }
            s += strfmt("%d triangle(s) listed, %d of them glow by an emissive area; the bake: %d polygon(s) taken out (%s)\n", nlist, nglow,
                        gb_ntn_, gb_ntkey_.empty() ? "none" : gb_ntkey_.c_str());
            std::error_code ec;
            fs::create_directories(u8path(dd), ec);
            write_text(u8path(dd) / u8path("emis_" + L.c.file->stem + ".txt"), s);
        }
    }
    // the line under Lit
    static const char* const kSrc[4] = {"painted light (no light file to bake)", "auto-light", "your bake", "this mod's lights"};
    std::string s = vm == 3   ? "the painted light: the room as the game draws it now, its new light off"
                    : vm == 5 ? "each polygon's own colour: no light, no shade"
                              : kSrc[std::clamp(src, 0, 3)];
    if (vm == 6) s = "the painted light + " + (src ? s : std::string("none of the new light (no light file to bake)"));   // (S130)
    if (vm == 7) s = "the light map alone, every polygon grey: " + s;   // (S160)
    if (src) {
        const bool baking = gb_ && !gb_->done.load() && !gb_->quick;   // (S162) the map for the game baking
        if (map && gb_mapsig_ == sig && gb_mapquick_)   // (S162) the live light of these lights
            s += strfmt(", %d polygons lit, the live light (%.2f s); %s", v3d_.game_relit(), gb_map_.ms / 1000.0,
                        "Bake lights bakes the map for the game");
        else if (map && gb_mapsig_ == sig)
            s += gb_loaded_ ? strfmt(", %d polygons lit, the map read from its file (baked before)", v3d_.game_relit())
                            : strfmt(", %d bounce%s, %d polygons lit, %.1f s", gb_map_.bounces, gb_map_.bounces == 1 ? "" : "s",
                                     v3d_.game_relit(), gb_map_.ms / 1000.0);
        else if (baking) s += ", baking the map for the game...";   // (S161) the map baked when asked, not on every change of a lamp
        else if (map) s += ", the live light follows the lamps...";   // (S162) the next one baking
        else s += ", the live light baking...";
        if (gw_ && !gw_->done.load()) s += ", the map for the game of the saved lights still baking";   // (S162)
    }
    if (sky.moon) s += ", moon";
    if (sky.nglow) s += strfmt(", %d glowing fixture%s", sky.nglow, sky.nglow == 1 ? "" : "s");
    if (sky_own) s += ", the moon and the fixtures' light in your lamps";   // (S163)
    gb_status_ = s;
}

// ---------------------------------------------------------------- the view
// ---------------------------------------------------------------- 16.12.2026 (S156) the room's polygons picked in the view
// The player: "remember, you made me collision made by the polygons I pick? Do the same with the light sources: I pick several
// polygons and a template - a monitor, a capsule lamp, Area from above, a cone spot - and it is set at the middle of the polygon or
// polygons picked; a monitor's rectangle scales to take all those polygons in, its area set so at once; its tilt too, and where it
// looks - where the polygons' normals look". The room's polygons are picked in the view as Camera collision picks them: Ctrl+click
// one, Ctrl+Shift+click one more (or out), Ctrl+double click its object (as slow as Windows takes a double click), Ctrl+click on
// nothing or Esc (no light picked) - none. A template then fits them (lights_fit, lx_fit)
namespace {

}  // namespace

// ---------------------------------------------------------------- 21.12.2026 (S181) the room's body of a later state
// The game session from his slot 7 (ST201, the player: "you have brought back the bakes of the dynamic objects for some reason"):
// on the floor of the whole room the studio's map had the shadows of the wrecked one - the mound 10001C and the other groups only
// the shots of the next phase put up (10A470, 11340C, 114B68, 116274, 116454: the game leaves them out of the whole room,
// pt_renderer.c rp_classify). S174 kept the later versions out of the bake only as pieces with a place of their own; a piece at the
// room's origin draws its group as the room itself (pieces.cpp room_tris_placed: src -1), so its group was baked whatever state
// put it up. Now a group of the room's body is a later version when no state of the phase of the room's first state (room_states.h:
// the room as first met; the phase picks the shots, as the game's rp_classify) creates it - shown or hidden there (a group the
// shots hide is a cut of the fixed camera, which the game keeps: DC_ROOM_STATE_HOLD) and no command of the room start itself
// (sub 0) puts up: another phase's version of the room's places (its shots), or what an event or a cutscene puts up later (ST404's
// six pieces of its cutscene, routine 5, the events take away one by one). The player's rule (S174): the light and shadow of the
// dynamic things are not baked.
// gi -> its group's address; none with one state or DCME_BAKE_LATE_BODY=0 (only the pieces with a place, as S174)
std::map<int, uint32_t> App::late_body_groups(Loaded& L) {
    std::map<int, uint32_t> out;
    if (live_env("DCME_BAKE_LATE_BODY", 1, 0, 1) == 0 || states_fresh(L) < 2) return out;
    // every CREATE a state of the first state's phase leaves in a slot, shown or hidden (ST201: the room whole with flag 3/39 set
    // or clear - its shot 1 puts up 101438 only with it set, as in his game - and not the wrecked one of phase 1)
    const int ph = L.ed.states.list[0].phase;
    std::set<int64_t> made;
    for (const RoomState& st : L.ed.states.list) {
        if (st.phase != ph) continue;
        for (const RoomPiece& rp : st.pieces) made.insert(rp.at);
        made.insert(st.shown.begin(), st.shown.end());
    }
    std::map<int, std::pair<bool, uint32_t>> body;   // gi -> (a command of the first state puts it at the origin, its group)
    for (const json& p : L.ed.pieces) {
        const int gi = p.value("gi", -1);
        if (gi < 0 || p.value("item", false) || p.contains("from") || p.value("placed", false) || p.value("anim", 0) != 0 ||
            p.value("off", false) || p.value("deleted", false))
            continue;
        uint32_t gp = 0;
        if (p.contains("group") && p["group"].is_string()) hex_parse(p["group"].get<std::string>(), gp);
        auto& b = body[gi];
        b.second = gp & 0x1FFFFFu;
        // the room start's own command (sub 0) keeps it baked whatever flags it needs: a version of the room as met, which the
        // states may not reach (ST202's phase 3 with 0/63 set, as he played it; ST60F's 1154F8)
        b.first = b.first || made.count(p.value("at", (int64_t)-1)) > 0 || p.value("sub", -1) == 0;
    }
    for (const auto& [gi, b] : body)
        if (!b.first) out[gi] = b.second;
    if (L.c.file) {   // the log once a room and set
        static std::map<std::string, std::string> said;
        std::string s;
        for (const auto& [gi, gp] : out) s += strfmt(" %06X", gp);
        std::string& w = said[L.c.file->stem];
        if (w != s) {
            w = s;
            if (!s.empty())
                std::fprintf(stderr, "lights: %s - the room's body of a later state (groups at its origin no state of its first state's "
                                     "phase creates):%s - out of the bake as its later versions (DCME_BAKE_LATE_BODY=0 - baked as before)%c",
                             L.c.file->stem.c_str(), s.c_str(), 10);
        }
    }
    return out;
}

// ---------------------------------------------------------------- 21.12.2026 (S178) what the map for the game bakes, his dynamic polygons
// The player: "I need a separate option in the studio showing which polygons will not go into the bake, which objects are dynamic
// and which are not. And a way to pick polygons and make them dynamic, so that they are not taken into the light map's bake".

// each triangle of the view's mesh (VT: the room view's, pick_tris_ beside it) and why the map for the game keeps it out of the
// bake: 1 a later version of the room (S174), 2 it moves in a room the game draws with this room's map (S176), 4 he made it dynamic
// (RoomLook::dyn), 8 (S182) the game moves it, shows it or takes it away while Regina is in the room (pick_fill: comes) - none of its
// shadow and bounce on the room in the map, its own light stays (RelightJob's meta 128), 16 (S190) the sky (sky_groups) - that alone;
// 0 - baked
// (an item's or an enemy's triangle: 0 too, the bake has none of theirs). DCME_BAKE_DYNAMIC=0 - his dynamic polygons baked as
// before; DCME_BAKE_COMES=1 - the game's own dynamic parts baked where they first stand, as S174-S181
void App::bake_out_flags(Loaded& L, const std::vector<MTri>& VT, std::vector<uint8_t>& why) {
    const size_t n = VT.size();
    why.assign(n, 0);
    if (pick_f_ != L.c.file || pick_tris_.size() < n) return;
    const bool late_on = live_env("DCME_BAKE_LATE", 1, 0, 1) != 0;
    const bool shmv_on = live_env("DCME_BAKE_SHARED_MOVES", 1, 0, 1) != 0;
    const bool comes_on = live_env("DCME_BAKE_COMES", 0, 0, 1) == 0;
    const std::vector<GlowPoly>& D = L.ed.look.dyn;
    const bool dyn_on = !D.empty() && live_env("DCME_BAKE_DYNAMIC", 1, 0, 1) != 0;
    const std::vector<BakeGroup> g = dyn_on ? bake_groups(L.c) : std::vector<BakeGroup>();
    const std::vector<BakeGroup> skyg = sky_groups(L.c);
    for (size_t i = 0; i < n; i++) {
        const PickTri& q = pick_tris_[i];
        if (q.kind > 1) continue;
        PolyKey sk;
        if (!skyg.empty() && poly_of(skyg, VT[i], sk)) {
            why[i] = 16;
            continue;
        }
        uint8_t w = 0;
        if (q.kind <= 1 && late_on && q.late) w |= 1;   // (S181) the room's body too (kind 0: late_body_groups)
        if (q.kind == 1 && shmv_on && q.shmv) w |= 2;
        if (comes_on && q.comes) w |= 8;
        PolyKey k;
        if (dyn_on && poly_of(g, VT[i], k) && k.tq && std::binary_search(D.begin(), D.end(), GlowPoly{k.gp, k.tq, k.i})) w |= 4;
        why[i] = w;
    }
}

// Show the bake: the view's polygons the map for the game keeps out of the bake outlined - his dynamic ones orange, the room's later
// versions violet, those that move in a room drawn with this map cyan, the items and the enemies pink; (22.12.2026, S182) what the
// game moves, shows or takes away in the room green (its own light is in the map, none of its shadow and bounce on the room); (S190) the
// sky white; baked - none (the walls and the floor the story picks before Regina comes in too: "entry"). Given to the view only when what decides them
// changes; the counts into bake_cnt_ (polygons)
void App::bake_outlines(Loaded& L) {
    outline_seen_ = true;
    if (pick_f_ != L.c.file) return;
    const std::vector<MTri>& VT = view_tris_;
    uint64_t dsig = 1469598103934665603ull;
    for (const GlowPoly& p : L.ed.look.dyn)
        dsig = (dsig ^ (((uint64_t)p.gp << 24) ^ ((uint64_t)(uint8_t)p.tq << 16) ^ (uint64_t)(uint32_t)p.i)) * 1099511628211ull;
    std::vector<int> key = {-178, (int)pick_gen_, (int)v3d_.gen(), (int)(dsig & 0x7FFFFFFF), (int)(dsig >> 33), (int)VT.size(),
                            (int)L.ed.pieces.size()};
    if (key == outline_key_) return;
    outline_key_ = key;
    std::vector<uint8_t> why;
    bake_out_flags(L, VT, why);
    View3D::Outline o[6];   // 0 items, enemies (pink), 1 later versions, 2 moving with this map, 3 his dynamic, 4 what moves, comes and goes (green), 5 the sky
    std::set<uint64_t> cnt[7];
    for (size_t i = 0; i < pick_tris_.size() && i < VT.size(); i++) {
        const PickTri& q = pick_tris_[i];
        auto put = [&q](View3D::Outline& s) {
            s.tris.insert(s.tris.end(), {q.a[0], q.a[1], q.a[2], q.a[0] + q.e1[0], q.a[1] + q.e1[1], q.a[2] + q.e1[2],
                                         q.a[0] + q.e2[0], q.a[1] + q.e2[1], q.a[2] + q.e2[2]});
        };
        const uint64_t pk = ((uint64_t)q.group << 32) | q.rec;
        if (q.kind >= 2) {
            put(o[0]);
            continue;
        }
        const uint8_t w = i < why.size() ? why[i] : 0;
        if (w & 16) { put(o[5]); cnt[4].insert(pk); }
        if ((w & 8) && !(w & 7)) { put(o[4]); cnt[5].insert(pk); }
        if (w & 4) { put(o[3]); cnt[1].insert(pk); }
        if (w & 1) { put(o[1]); cnt[2].insert(pk); }
        if (w & 2) { put(o[2]); cnt[3].insert(pk); }
        if (w & 23) cnt[6].insert(pk);
        else cnt[0].insert(pk);
    }
    for (int c = 0; c < 7; c++) bake_cnt_[c] = (int)cnt[c].size();
    static const float kCol[6][3] = {{1.0f, 0.45f, 0.85f}, {0.72f, 0.5f, 1.0f}, {0.3f, 0.9f, 1.0f}, {1.0f, 0.55f, 0.1f}, {0.45f, 0.95f, 0.5f}, {0.9f, 0.9f, 0.9f}};
    static const int kPx[6] = {1, 2, 2, 3, 1, 1};
    std::vector<View3D::Outline> out;
    for (int c = 0; c < 6; c++) {
        if (o[c].tris.empty()) continue;
        o[c].col[0] = kCol[c][0];
        o[c].col[1] = kCol[c][1];
        o[c].col[2] = kCol[c][2];
        o[c].col[3] = 1.0f;
        o[c].px = kPx[c];
        out.push_back(std::move(o[c]));
    }
    v3d_.set_outlines(out);
}

// the room's polygons picked in the view (g_rpick: Ctrl+click, Ctrl+double click an object) made dynamic (on) or baked again: a picked
// triangle found among the view's (pick_tris_: the corners the pick took them by) and keyed as the marks key a polygon of the room
// mesh (poly_of); a piece's copy from another room, an item, an enemy - not one of the room mesh (counted into not_room). An Undo
// step; Save writes it into the room's lights.json and (S177) bakes the map. Returns the polygons whose mark changed
int App::lx_dyn_set(Loaded& L, bool on, int* not_room) {
    if (not_room) *not_room = 0;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    if (!E.loaded || g_rpick_f != L.c.file || g_rpick.empty() || pick_f_ != L.c.file) return 0;
    int miss = 0;
    std::vector<GlowPoly> keys;
    for (const PolyKey& k : room_pick_keys(L, &miss)) keys.push_back(GlowPoly{k.gp, k.tq, k.i});
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::vector<GlowPoly> d = E.look.dyn;
    int changed = 0;
    for (const GlowPoly& p : keys) changed += std::binary_search(d.begin(), d.end(), p) != on;
    if (on) {
        d.insert(d.end(), keys.begin(), keys.end());
        std::sort(d.begin(), d.end());
        d.erase(std::unique(d.begin(), d.end()), d.end());
        if ((int)d.size() > kDynPolys) d.resize((size_t)kDynPolys);
    } else
        d.erase(std::remove_if(d.begin(), d.end(), [&keys](const GlowPoly& p) { return std::binary_search(keys.begin(), keys.end(), p); }),
                d.end());
    if (not_room) *not_room = miss;
    if (d == E.look.dyn) return 0;
    E.look.dyn = d;
    E.hist_next = strfmt(on ? "Dynamic: %d polygons" : "Baked again: %d polygons", changed);
    return changed;
}

// the Light sources page's row under the light maps: Show the bake (bake_outlines) and its counts; the polygons picked in the view
// made dynamic or baked again; his dynamic polygons of the room, all baked again
void App::bake_row(Loaded& L) {
    if (!L.c.file) return;
    RoomEdit& E = L.ed;
    const ImVec4 orange(1.0f, 0.6f, 0.2f, 1);
    if (bake_show_) {
        ImGui::PushTextWrapPos(0.0f);   // the panel's width: the lines wrap
        ImGui::TextDisabled("Baked %d polygons, %d of them with no shadow on the room (green)", bake_cnt_[0], bake_cnt_[5]);
        ImGui::TextDisabled("Not baked %d: yours %d, later versions %d, moving with this map %d%s", bake_cnt_[6], bake_cnt_[1], bake_cnt_[2], bake_cnt_[3],
                            bake_cnt_[4] ? strfmt(", the sky %d", bake_cnt_[4]).c_str() : "");
        ImGui::PopTextWrapPos();
    }
    if (!E.look.dyn.empty()) {   // the player's own ones out of the bake
        ImGui::TextColored(orange, "Not baked, yours: %d polygons", (int)E.look.dyn.size());
        ImGui::SameLine();
        if (ImGui::SmallButton("Bake them###lxdynclr")) {
            const int k = (int)E.look.dyn.size();
            E.look.dyn.clear();
            E.hist_next = strfmt("Baked again: all %d polygons", k);
            E.msg = strfmt("All %d polygons are baked again (Save writes it and bakes the map)", k);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All of them into the light map again");
    }
}

// (S178, S184) the picked polygons out of the light map's bake, or into it again
void App::bake_poly_buttons(Loaded& L) {
    RoomEdit& E = L.ed;
    if (ImGui::SmallButton("Do not bake###lxdynon")) {
        int miss = 0;
        const int k = lx_dyn_set(L, true, &miss);
        E.msg = strfmt("Not baked: %d polygons more (Save writes it and bakes the map)", k) +
                (miss ? strfmt("; %d picked triangles not of the room mesh", miss) : std::string());
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "The picked polygons out of the light map: no baked light and shadow on them, no baked shadow of theirs;\n"
                                "the game lights them by the room's lamps, live, as what it moves.\n"
                                "Kept in the room's lights.json (\"dynamic\"); Save writes it and bakes the map");
    ImGui::SameLine();
    if (ImGui::SmallButton("Bake###lxdynoff")) {
        int miss = 0;
        const int k = lx_dyn_set(L, false, &miss);
        E.msg = strfmt("Baked again: %d polygons (Save writes it and bakes the map)", k);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The picked polygons into the light map again");
}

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
        room_pick_sync(L);   // (S187) the polygons picked on the page left
        if (a.what < 0) act_ask(a.act);
        else if (!a.mid || !lights_fit_asked(L, a.id)) lights_add(L, a.id, a.at);   // (S187) the "+" fits the polygons picked too
    }
    ride_new(L);
    RideShift rs(*this, L);   // 25.12.2026 (S193): a ride shown - the lamps of its walls where they are now
    std::vector<int> ride_g;  // the lamps this frame's drag or turn changed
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
            // 20.12.2026 (S173, the player: "the box should scale as I edit in the collision mode: you drag one side and it moves
            // out"): its area - a square on each side of the box (along its own axis: X and Z on the level, the top and the bottom up
            // and down), a ring in its middle (moves it, on the view's grid; Shift: up / down); a sphere - the ring and a dot on its
            // level circle to the view's right (its radius)
            auto zdot = [&](int id, const float zat[3], uint8_t shape, uint8_t moves, bool up, bool grid) {
                ManipHandle h;
                h.id = id;
                for (int k = 0; k < 3; k++) h.at[k] = zat[k];
                h.shape = shape;
                h.col = IM_COL32(120, 220, 255, 255);
                h.moves = moves;
                h.snap = grid;
                h.snap_delta = moves == 4;
                h.prio = 22;
                h.r_px = 9;
                h.size = 5.5f;
                h.shift_up = up;
                spec.handles.push_back(h);
                draw.handles.push_back(h);
            };
            if (l.zone == 1) {
                const float m[3] = {(l.zbox[0] + l.zbox[3]) * 0.5f, (l.zbox[1] + l.zbox[4]) * 0.5f, (l.zbox[2] + l.zbox[5]) * 0.5f};
                for (int f = 0; f < 6; f++) {
                    float fa[3] = {m[0], m[1], m[2]};
                    fa[f / 2] = (float)l.zbox[(f % 2) ? 3 + f / 2 : f / 2];
                    zdot(kIdZone + f, fa, 0, f / 2 == 1 ? 2 : 0, false, true);
                }
                zdot(kIdZone + 6, m, 2, 4, true, true);
            } else if (l.zone == 2) {
                const float m[3] = {(float)l.zsph[0], (float)l.zsph[1], (float)l.zsph[2]};
                zdot(kIdZone + 6, m, 2, 4, true, true);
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
                const float p1[3] = {m[0] + rx * 1000, m[1], m[2] + rz * 1000};
                if (pr(m, s0x, s0y) && pr(p1, s1x, s1y) && s1x < s0x) {
                    rx = -rx;
                    rz = -rz;
                }
                const float ra[3] = {m[0] + rx * (float)l.zsph[3], m[1], m[2] + rz * (float)l.zsph[3]};
                zdot(kIdZone + 7, ra, 1, 0, false, false);
            }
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
    auto ride_note = [&] {   // (S193) the lamps before the change, where they stand, and what each hangs on
        ride_was_own_ = ride_hang(L, rs.on);
        ride_was_ = V;
        for (size_t i = 0; i < V.size() && i < rs.d.size() && rs.on; i++)
            for (int k = 0; k < 3; k++) ride_was_[i].pos[k] -= rs.d[i][(size_t)k];
    };
    // the drag writes its light (S37c: one of the picked - all of them)
    std::string tip;
    if (mo.phase == MP_BEGIN) {
        ride_note();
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
        else if (h >= MH_EXTRA + kIdZone && h <= MH_EXTRA + kIdZone + 7 && l.type == LT_DIR && l.zone) {   // (S173) its area
            const RoomLight& b0 = lights_back_[(size_t)dragged];   // the area at the press
            const int k = h - MH_EXTRA - kIdZone;
            if (k < 6 && l.zone == 1) {   // a side of the box: along its own axis, at least 0.1 m from the other side
                const int ax = k / 2, v = (int)std::lround(mo.at[ax]);
                if (k % 2) l.zbox[3 + ax] = lx_clamp(std::max(v, b0.zbox[ax] + 100), -32768, 32767);
                else l.zbox[ax] = lx_clamp(std::min(v, b0.zbox[3 + ax] - 100), -32768, 32767);
                tip = strfmt("Area %s x %s x %s m (X, height, Z)", pos_num(l.zbox[3] - l.zbox[0], 's').c_str(),
                             pos_num(l.zbox[4] - l.zbox[1], 's').c_str(), pos_num(l.zbox[5] - l.zbox[2], 's').c_str());
            } else if (k == 6) {   // its middle: the whole area, by the drag
                long d[3];
                for (int q = 0; q < 3; q++) d[q] = std::lround(mo.d[q]);
                for (int q = 0; q < 3; q++) {
                    if (l.zone == 1) {
                        l.zbox[q] = lx_clamp(b0.zbox[q] + d[q], -32768, 32767);
                        l.zbox[q + 3] = lx_clamp(b0.zbox[q + 3] + d[q], -32768, 32767);
                    } else l.zsph[q] = lx_clamp(b0.zsph[q] + d[q], -32768, 32767);
                }
                const int ax = mo.axis >= 0 ? mo.axis : (mo.d[0] == 0 && mo.d[2] == 0 && mo.d[1] != 0) ? 1 : -1;
                tip = "Area: " + drag_move_text(mo.d[0], -mo.d[1], mo.d[2], ax);
            } else if (k == 7 && l.zone == 2) {   // the sphere's radius: from its middle on the level, on the view's step
                const float dx = mo.at[0] - l.zsph[0], dz = mo.at[2] - l.zsph[2];
                const float step = io.KeyCtrl ? 1.0f : (float)std::max(1, snap_move_);
                l.zsph[3] = lx_clamp(std::lround(std::round(std::sqrt(dx * dx + dz * dz) / step) * step), 100, 65535);
                tip = "Area radius " + pos_num(l.zsph[3], 's') + " m";
            }
        }
    }
    // Q / E: the turn of a directional light, a spot or a capsule (S37c: the picked ones that turn, each by the same)
    if (picked && lights_sel_ >= 0 && lights_sel_ < (int)V.size() && lx_turns(V[(size_t)lights_sel_]) && spec.turn >= 0) {
        int dt = 0;
        if (mo.phase == MP_TURN && mo.turn >= 0) dt = mo.turn - spec.turn;
        else if (mo.key_turn >= 0) dt = mo.key_turn - spec.turn;
        if (dt) {
            const std::vector<int> T = G.size() > 1 ? G : std::vector<int>{lights_sel_};
            if (!lights_back_on_) {   // (S193) a turn by the keys: the same lamps of the ring's other sections too
                ride_note();
                ride_g = T;
            }
            for (int i : T)
                if (lx_turns(V[(size_t)i])) lx_set_turn(V[(size_t)i], lx_turn(V[(size_t)i]) + dt);
            if (mo.phase == MP_TURN) E.hist_next = T.size() > 1 ? strfmt("Turn %d lights", (int)T.size()) : "Turn " + lx_title(V, lights_sel_);
        }
    }
    if (mo.phase == MP_CANCEL && lights_back_on_) V = lights_back_;
    const bool ride_end = mo.phase == MP_END && lights_back_on_;   // (S193)
    if (lights_back_on_ && mo.phase != MP_CANCEL) ride_g = all;
    if (mo.phase == MP_END && lights_back_on_ && dragged >= 0 && dragged < (int)V.size()) {
        const int h = mo.handle;
        const std::string t = lx_title(V, dragged);
        const std::string ta = in_g ? strfmt("%d lights", (int)G.size()) : t;   // (S37c) a move, a turn, a range of the picked
        E.hist_next = h == MH_RING ? "Turn " + ta : h == MH_EXTRA + kIdRange ? "Range of " + ta : h == MH_EXTRA + kIdAim ? "Turn " + t
                      : h == MH_EXTRA + kIdEnd                             ? "Source of " + t
                      : h == MH_EXTRA + kIdBeamA || h == MH_EXTRA + kIdBeamB ? "Beam of " + t
                      : h >= MH_EXTRA + kIdZone && h <= MH_EXTRA + kIdZone + 7 ? "Area of " + t
                                                                           : "Move " + ta;
    }
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) {
        lights_back_on_ = false;
        lights_back_.clear();
    }
    // (S193) the lamps back where they stand; the same lamp of the ring's other sections goes along; let go - on the piece it is seen at
    if (rs.on || !ride_g.empty()) {
        const std::vector<RoomLight> shown = V;
        rs.off();
        if (!ride_g.empty() && ride_was_.size() == V.size()) {
            ride_follow(L, ride_was_, ride_was_own_, ride_g);
            if (!lights_back_on_) ride_done(L, ride_g, ride_was_, ride_was_own_, &shown);
        }
        if (ride_end) {
            ride_was_.clear();
            ride_was_own_.clear();
            ride_own_k_.clear();
        }
    }
    if (manip_.eats_rmb()) fly_used_ = true;
    const bool held = manip_.holds() || mo.handle != MH_NONE;
    // (S156) the room's polygon under the mouse with Ctrl (outlined green); (S185) the one pick of every page with Edit Mesh's keys
    // (ui_pick.cpp)
    MeshHit rh;
    bool rhov = false;
    const bool took = room_pick_mouse(L, hov, held || manip_.hot() != MH_NONE, x0, y0, rh, rhov);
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
        std::vector<int> P = lights_picked((int)V.size());   // sorted
        int np = (int)P.size();
        if (np > 0 && lights_sel_ >= 0 && lights_sel_ < (int)V.size()) {
            if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) || act == 'X') {
                E.hist_next = np > 1 ? strfmt("Delete %d lights", np) : "Delete " + lx_title(V, lights_sel_);
                {   // 25.12.2026 (S193): of a ring - on every section of it
                    std::set<int> D(P.begin(), P.end());
                    const std::vector<int> own = ride_hang(L, rs.on);
                    for (int i : P)
                        for (int m : ride_mates(V, own, i)) D.insert(m);
                    if ((int)D.size() > np) E.msg = strfmt("Deleted on every section of the ring: %d lights", (int)D.size());
                    P.assign(D.begin(), D.end());
                    np = (int)P.size();
                }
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
                    n.name = lx_copy_name(V, n.name);   // (S184)
                    n.pos[0] = lx_clamp((long)n.pos[0] + 500, -32768, 32767);
                    if (i == lights_sel_) act_copy = (int)V.size();
                    made.push_back((int)V.size());
                    ride_new_.push_back({(int)V.size(), 0, i});   // 25.12.2026 (S193)
                    V.push_back(n);
                }
                ride_new_f_ = L.c.file;
                ride_new_at_ = frame_no;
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
        // (S156) Esc with no light picked: the room's polygons picked - none
        if (np == 0 && keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !g_rpick.empty()) {
            rpick_none();
        }
    }
    rs.put();   // (S193) the lines and the bulbs - where they are now
    // the view's lines as the lights are now
    const int hov_now = lx_hov >= 0 ? lx_hov : room_list_k_ == 11 ? room_list_i_ : lx_row_hov;
    if (lx_key(V, lights_room_f_ == c.file ? lights_sel_ : -1, lights_room_f_ == c.file ? lights_grp_ : std::vector<int>(), hov_now, c.file) + ride_out(L) !=
        lights_lines_key_) {
        std::vector<float> lines;
        lights_lines(L, lines);
        v3d_.set_lines(lines);
    }
    if (bake_show_) bake_outlines(L);   // 21.12.2026 (S178): what stays out of the bake, outlined
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    {   // (S156) the room's polygons picked (filled green), the one under the mouse with Ctrl
        const ImU32 green = IM_COL32(90, 230, 120, 255);
        auto tri = [&](const float* v, float th, bool fill) {
            ImVec2 p[3];
            for (int k = 0; k < 3; k++) {
                float sx, sy;
                if (!v3d_.project(v[k * 3], v[k * 3 + 1], v[k * 3 + 2], sx, sy)) return;
                p[k] = ImVec2(x0 + sx, y0 + sy);
            }
            if (fill) dl->AddTriangleFilled(p[0], p[1], p[2], (green & 0x00FFFFFFu) | 0x38000000u);
            dl->AddPolyline(p, 3, green, ImDrawFlags_Closed, th);
        };
        for (size_t i = 0; i < g_rpick.size() && i < 6000; i++) tri(g_rpick[i].v, 1.0f, true);
        if (rhov)
            for (int q = 0; q < rh.fntri && q < 2; q++) tri(rh.ftri + q * 9, 2.0f, false);
    }
    ride_mark(dl, x0, y0);   // 25.12.2026 (S193): the piece under the mouse in Hangs on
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
        else if (manip_.hot() >= MH_EXTRA + kIdZone && manip_.hot() < MH_EXTRA + kIdZone + 6)   // (S173)
            tip = "The area's side: drag - it moves out or in";
        else if (manip_.hot() == MH_EXTRA + kIdZone + 6) tip = "The area: drag - it moves. Shift: up / down";
        else if (manip_.hot() == MH_EXTRA + kIdZone + 7) tip = "The area's radius: drag";
        else if (rhov)   // (S156)
            tip = std::string(g_rpick.empty() ? "Ctrl+click: pick this polygon - Add and Template then fit it"
                                              : strfmt("%d polygon%s picked - Add and Template fit them\nCtrl+click: this one alone", ppick_rn_,
                                                       ppick_rn_ == 1 ? "" : "s").c_str()) +
                  "\nShift: one more. Double click: its object (Alt: its group). Drag: a box";
    }
    if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
    return held || took;
}

// ---------------------------------------------------------------- add, the menus
// 15.12.2026 (S145, the player: "make several templates of light, else I set each lamp or screen up the same way every time, its
// numbers, its colour. Look at the rooms ST100, ST101, ST102, ST10D, ST10E, ST10C - the types of lamps I made there; pick the main
// 4-5 and make templates, so I pick one with a click - add this one, add that one - and it stands more or less as in those rooms:
// ST10D's spot switched to Rectangle that shines from above on an area, ST102's green point lamp with a capsule source, the cones
// from a point, the rectangle light of the monitors"): his lamps as Bake lights has them (RoomBake\lights, 14.12) - its type, its
// height over the floor's point (mm), its colour, reach and strength; a point's source; a spot's beam and rotation (as the studio
// shows it: X 90 - straight down)
struct LxTpl {
    const char* name;
    const char* tip;
    int type, up;
    int col[3], radius, strength;
    int shape, size, length;                     // a point: its source (0 a sphere, 1 a capsule), mm
    float yaw, pitch;                            // a point: the capsule's axis
    int beam;                                    // a spot: 0 round, 1 a rectangle
    float angle[2], soft;
    int area[2];                                 // a spot: its face, mm (0 0 - a point)
    float rot[3];
};
static const LxTpl kLxTpl[] = {
    {"Tube lamp", "A green tube light, as ST102's: a point lamp, its source a capsule 0.43 m long and 0.1 m thick, 2.43 m over the floor;\n"
                  "range 7.55 m",
     LT_POINT, 2430, {98, 120, 92}, 7550, 755, 1, 100, 430, 0, 0, 0, {30, 30}, 5, {0, 0}, {90, 0, 0}},
    {"Bulb", "An orange bulb, as ST10E's: a point lamp, its source a sphere of 0.15 m, 2.61 m over the floor; range 7 m",
     LT_POINT, 2610, {127, 78, 38}, 7000, 422, 0, 150, 0, 0, 0, 0, {30, 30}, 5, {0, 0}, {90, 0, 0}},
    {"Cone spot", "A warm cone from a point, as ST100's: a spot, round, 57 degrees, its soft edge 17, 2.49 m over the floor, shining\n"
                  "straight down; range 3.48 m",
     LT_SPOT, 2490, {255, 190, 87}, 3480, 860, 0, 0, 0, 0, 0, 0, {57, 65}, 17, {0, 0}, {90, 0, 0}},
    {"Monitor", "A screen's light, as ST10C's monitors: a spot, a rectangle face of 0.45 x 0.94 m, 30 degrees, its soft edge 7, 2.24 m\n"
                "over the floor, shining to a side and a little down (Rotate Y turns it to face the room); range 6.51 m",
     LT_SPOT, 2240, {184, 184, 147}, 6510, 269, 0, 0, 0, 0, 0, 1, {30, 30}, 7, {450, 940}, {90, 0, 66}},
    {"Area from above", "A rectangle over the room, as ST10D's: a spot 7.34 m over the floor shining straight down on 20 x 10 m\n"
                        "(4 and 13 degrees, its soft edge 5), a cool light; range 20 m",
     LT_SPOT, 7340, {39, 46, 47}, 20000, 2048, 0, 0, 0, 0, 0, 1, {4, 13}, 5, {20000, 10000}, {90, 0, 0}},
};
constexpr int kLxTplN = (int)(sizeof kLxTpl / sizeof kLxTpl[0]);

// ---------------------------------------------------------------- 17.12.2026 (S165) his own templates
// The player: "I'd like you to make it possible for me to pick some light source in some room and make a new template of it. It is
// added to the templates. Then I just take it from the templates and use it in any room." A template of his is one light as he
// set it (lights.json's fields: type, colour, range, strength, a point's source, a spot's beam and rotation, a directional's
// aim) and its height over the floor under it; added, it stands that high over the point (the floor the view looks at, or where
// he right-clicked), with the room's own record bytes as any new lamp has them. They follow the built-in ones wherever those are
// listed: the panel's Template row, Add a template here, Fit a template to the picked polygons, the Room tab's Template. His
// studio: RoomBake\lights\_templates.json (a public one: the package's rooms\_lights_templates.json) -
// {"format": "dc-light-templates-1", "templates": [{"name", "from" (the room), "made", "up" (mm), "light" (as lights.json has one)}]}
struct LxUser {
    std::string name, from, made;
    int up = 2000;
    RoomLight light;
};
static std::vector<LxUser> g_lxu;                 // his templates, as the file has them
static std::string g_lxu_path, g_lxu_err;         // the file read; what was wrong with it
static bool g_lxu_have = false;
static fs::file_time_type g_lxu_t{};
static double g_lxu_at = -1.0;                    // when the file was looked at (twice a second at most)
static int g_lxu_ask = -1;                        // the window to open: 0 a new one's name, 1 rename, 2 delete
static int g_lxu_idx = -1;                        // the template renamed or deleted
static char g_lxu_name[64] = {};                  // the name typed
static RoomLight g_lxu_src;                       // the light a new template is made of, as it was when asked
static std::string g_lxu_msg;                     // what was done, or what failed (under the Template row)

// a template's numbers as the built-in ones have them (lx_fit; name - the caller's string)
static LxTpl lx_tpl_of(const LxUser& u) {
    const RoomLight& l = u.light;
    LxTpl t{};
    t.name = u.name.c_str();
    t.tip = "";
    t.type = l.type;
    t.up = u.up;
    for (int k = 0; k < 3; k++) {
        t.col[k] = l.col[k];
        t.rot[k] = l.rot[k];
    }
    t.radius = l.radius;
    t.strength = l.strength;
    t.shape = l.shape;
    t.size = l.size;
    t.length = l.length;
    t.yaw = l.yaw;
    t.pitch = l.pitch;
    t.beam = l.beam;
    t.angle[0] = l.angle[0];
    t.angle[1] = l.angle[1];
    t.soft = l.soft;
    t.area[0] = l.area[0];
    t.area[1] = l.area[1];
    return t;
}

// what a template of his is (its button's and its menu item's tip)
static std::string lx_tpl_tip(const LxUser& u, bool fit) {
    const RoomLight& l = u.light;
    std::string s = strfmt("Your template, from %s%s%s: %s, colour %d %d %d", u.from.empty() ? "a room" : u.from.c_str(), u.made.empty() ? "" : ", ",
                           u.made.c_str(), lx_type_name(l.type), l.col[0], l.col[1], l.col[2]);
    if (light_is_lamp(l.type)) {
        s += strfmt(", range %.2f m, strength %d, %.2f m over the floor", (double)l.radius / 1000.0, l.strength, (double)u.up / 1000.0);
        if (l.type == LT_SPOT)
            s += strfmt(";\na %s beam, %.0f x %.0f degrees, its soft edge %.0f", l.beam == 1 ? "rectangle" : "round", (double)l.angle[0],
                        (double)l.angle[1], (double)l.soft);
        else if (l.shape == 1)
            s += strfmt(";\nits source a capsule %.2f m long and %.2f m thick", (double)l.length / 1000.0, (double)l.size / 1000.0);
        else if (l.size > 0)
            s += strfmt(";\nits source a sphere of %.2f m", (double)l.size / 1000.0);
    }
    s += fit ? "\nFitted to the polygons picked in the view: in their middle, shining the way they face"
             : "\n(right click in the view: Add a template here)";
    s += "\nRight click this button: Rename, Delete";
    return s;
}

static std::string lx_tpl_trim(const char* s) {
    std::string t(s ? s : "");
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
    size_t a = 0;
    while (a < t.size() && (t[a] == ' ' || t[a] == '\t')) a++;
    return t.substr(a);
}

// asks for a new template's name (the panel's window): the light as it is now, the name its title and the room's
static void lx_tpl_ask(const RoomLight& l, const std::string& title, const std::string& room) {
    g_lxu_src = l;
    g_lxu_src.name.clear();   // (S184) the template has its own
    g_lxu_src.ride = 0;       // 25.12.2026 (S193): it hangs on what is where it is put
    g_lxu_ask = 0;
    g_lxu_idx = -1;
    const std::string nm = room.empty() ? title : title + " " + room;
    snprintf(g_lxu_name, sizeof g_lxu_name, "%s", nm.c_str());
    g_lxu_msg.clear();
}

fs::path App::lights_tpl_file() {
    if (bakes_in_mod()) {
        const fs::path d = mod_rooms_dir();
        return d.empty() ? fs::path() : d / "_lights_templates.json";
    }
    const fs::path d = bake_dir();
    return d.empty() ? fs::path() : d / "lights" / "_templates.json";
}

void App::lights_tpl_read() {
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const fs::path f = lights_tpl_file();
    const std::string p = path_u8(f);
    if (p == g_lxu_path && g_lxu_at >= 0.0 && now - g_lxu_at < 0.5) return;   // twice a second at most
    g_lxu_at = now;
    std::error_code ec;
    const bool have = !f.empty() && fs::is_regular_file(f, ec);
    const fs::file_time_type t = have ? fs::last_write_time(f, ec) : fs::file_time_type{};
    if (p == g_lxu_path && have == g_lxu_have && t == g_lxu_t) return;
    g_lxu_path = p;
    g_lxu_have = have;
    g_lxu_t = t;
    g_lxu_err.clear();
    g_lxu.clear();
    if (!have) return;
    json j;
    if (!lx_read(f, j) || !j.is_object() || !j.contains("templates") || !j["templates"].is_array()) {
        g_lxu_err = "not readable";
        return;
    }
    for (const json& x : j["templates"]) {
        if (!x.is_object() || !x.contains("light")) continue;
        json w = json::object();
        w["lights"] = json::array({x["light"]});
        std::vector<RoomLight> one;
        std::string e;
        if (!lights_from_json(w, one, e) || one.size() != 1) continue;
        LxUser u;
        try {
            u.name = x.value("name", std::string("Template"));
            u.from = x.value("from", std::string());
            u.made = x.value("made", std::string());
            u.up = std::clamp(x.value("up", 2000), 0, 20000);
        } catch (...) {
            continue;
        }
        u.light = one[0];
        if (u.name.empty()) u.name = "Template";
        g_lxu.push_back(u);
    }
}

bool App::lights_tpl_write(std::string& err) {
    const fs::path f = lights_tpl_file();
    if (f.empty()) {
        err = bakes_in_mod() ? "no package to keep it in" : "no RoomBake folder";
        return false;
    }
    json arr = json::array();
    for (const LxUser& u : g_lxu) {
        json x;
        x["name"] = u.name;
        x["from"] = u.from;
        x["made"] = u.made;
        x["up"] = u.up;
        const json one = lights_json(u.from, std::vector<RoomLight>{u.light});
        x["light"] = one.at("lights").at(0);
        arr.push_back(x);
    }
    json j;
    j["format"] = "dc-light-templates-1";
    j["templates"] = arr;
    if (!bake_write(f, j, err)) return false;
    std::error_code ec;
    g_lxu_path = path_u8(f);
    g_lxu_have = true;
    g_lxu_t = fs::last_write_time(f, ec);
    g_lxu_err.clear();
    return true;
}

bool App::lights_tpl_make(Loaded& L, const RoomLight& l, const std::string& name, std::string& err) {
    lights_tpl_read();
    LxUser u;
    u.name = name.empty() ? std::string("Template") : name;
    u.from = L.c.file ? L.c.file->stem : std::string();
    u.made = now_stamp();
    u.light = l;
    u.light.game = LG_NEW;   // a template is a new light wherever it goes: its record - the room's
    u.light.on = true;
    memset(u.light.raw, 0, sizeof u.light.raw);
    if (light_is_lamp(l.type)) u.up = std::clamp((int)std::lround(lx_floor_below(L.c.room, l.pos) - (float)l.pos[1]), 0, 20000);
    const std::vector<LxUser> keep = g_lxu;
    bool put = false;
    for (LxUser& x : g_lxu)
        if (x.name == u.name) {
            x = u;
            put = true;
        }
    if (!put) g_lxu.push_back(u);
    if (!lights_tpl_write(err)) {
        g_lxu = keep;
        return false;
    }
    return true;
}

void App::lights_tpl_popups(Loaded& L) {
    const char* kNew = T("Make a template###lxutplnew", "Сделать шаблон###lxutplnew");
    const char* kRen = T("Rename the template###lxutplren", "Переименовать шаблон###lxutplren");
    const char* kDel = T("Delete the template###lxutpldel", "Удалить шаблон###lxutpldel");
    if (g_lxu_ask >= 0) {
        ImGui::OpenPopup(g_lxu_ask == 0 ? kNew : g_lxu_ask == 1 ? kRen : kDel);
        g_lxu_ask = -1;
    }
    const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kNew, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(T("A template of this light: its type, colour, range, strength, source or beam and its height over the\n"
                                 "floor. It joins the templates in every room: the Template row, Add a template here (right click).",
                                 "Шаблон этого света: тип, цвет, дальность, сила, источник или луч и высота над полом.\n"
                                 "Он встаёт к шаблонам во всех комнатах: ряд Template, Add a template here (правая кнопка)."));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320);
        const bool enter = ImGui::InputText(T("Name###lxutplname", "Имя###lxutplname"), g_lxu_name, sizeof g_lxu_name, ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string nm = lx_tpl_trim(g_lxu_name);
        bool same = false;
        for (const LxUser& u : g_lxu) same = same || u.name == nm;
        if (same)
            ImGui::TextDisabled("%s", T("A template of this name is there: Replace puts this one in its place",
                                        "Шаблон с таким именем уже есть: Replace поставит этот на его место"));
        ImGui::BeginDisabled(nm.empty());
        const bool ok = ImGui::Button(same ? T("Replace###lxutplsave", "Заменить###lxutplsave") : T("Save###lxutplsave", "Сохранить###lxutplsave"));
        ImGui::EndDisabled();
        ImGui::SameLine();
        const bool no = ImGui::Button(T("Cancel###lxutplno", "Отмена###lxutplno")) || esc;
        if ((ok || enter) && !nm.empty()) {
            std::string err;
            g_lxu_msg = lights_tpl_make(L, g_lxu_src, nm, err)
                            ? strfmt("Template \"%s\" made: it is in the Template row and in Add a template here", nm.c_str())
                            : "Template not made: " + err;
            ImGui::CloseCurrentPopup();
        } else if (no) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kRen, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool valid = g_lxu_idx >= 0 && g_lxu_idx < (int)g_lxu.size();
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320);
        const bool enter = ImGui::InputText(T("Name###lxutplname2", "Имя###lxutplname2"), g_lxu_name, sizeof g_lxu_name, ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string nm = lx_tpl_trim(g_lxu_name);
        bool same = false;
        for (int u = 0; u < (int)g_lxu.size(); u++) same = same || (u != g_lxu_idx && g_lxu[(size_t)u].name == nm);
        if (same) ImGui::TextDisabled("%s", T("Another template has this name", "Это имя уже у другого шаблона"));
        ImGui::BeginDisabled(nm.empty() || same || !valid);
        const bool ok = ImGui::Button(T("Rename###lxutplrenok", "Переименовать###lxutplrenok"));
        ImGui::EndDisabled();
        ImGui::SameLine();
        const bool no = ImGui::Button(T("Cancel###lxutplrenno", "Отмена###lxutplrenno")) || esc;
        if ((ok || enter) && valid && !nm.empty() && !same) {
            const std::string old = g_lxu[(size_t)g_lxu_idx].name;
            g_lxu[(size_t)g_lxu_idx].name = nm;
            std::string err;
            if (lights_tpl_write(err)) g_lxu_msg = strfmt("Template \"%s\" is now \"%s\"", old.c_str(), nm.c_str());
            else {
                g_lxu[(size_t)g_lxu_idx].name = old;
                g_lxu_msg = "Not renamed: " + err;
            }
            ImGui::CloseCurrentPopup();
        } else if (no || !valid) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kDel, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool valid = g_lxu_idx >= 0 && g_lxu_idx < (int)g_lxu.size();
        if (valid) {
            const std::string q = std::string(T("Delete the template \"", "Удалить шаблон \"")) + g_lxu[(size_t)g_lxu_idx].name +
                                  T("\"? The lights added from it stay.", "\"? Свет, добавленный из него, останется.");
            ImGui::TextUnformatted(q.c_str());
        }
        const bool ok = ImGui::Button(T("Delete###lxutpldelok", "Удалить###lxutpldelok"));
        ImGui::SameLine();
        const bool no = ImGui::Button(T("Cancel###lxutpldelno", "Отмена###lxutpldelno")) || esc;
        if (ok && valid) {
            const std::vector<LxUser> keep = g_lxu;
            const std::string nm = g_lxu[(size_t)g_lxu_idx].name;
            g_lxu.erase(g_lxu.begin() + g_lxu_idx);
            std::string err;
            if (lights_tpl_write(err)) g_lxu_msg = strfmt("Template \"%s\" deleted", nm.c_str());
            else {
                g_lxu = keep;
                g_lxu_msg = "Not deleted: " + err;
            }
            ImGui::CloseCurrentPopup();
        } else if (no || !valid) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- 16.12.2026 (S156) a template fitted to the polygons picked
// lx_fit: the template's light set to the room's polygons picked in the view (g_rpick) -
// - the way they face: each triangle's normal (its area along it) to the side the view saw at its pick; their sum along one way
//   (60 % of their area or more) and they lie flat across it (no deeper than a quarter of their width) - they face that way, else
//   they face all ways (a thing: a tube, a box)
// - a spot shines that way from the least rectangle round them seen so, 10 mm in front of the nearest of them: a rectangle's face
//   is that rectangle (the template's longer side along their longer one), a round beam stays the template's; of the rotations
//   that give it the least. Facing all ways: it shines down from under them
// - a point lamp 10 mm in front of them: a capsule along their longer side, its radius half their width, its round ends at their
//   ends; a sphere as wide as they are. Facing all ways: in the middle of the box round them along their own ways, a capsule along
//   its longest side, as thick as the next
// The rest is the template's: its colour, range, strength, a spot's beam angles and soft edge
namespace {

using LxV = std::array<double, 3>;
LxV lv_add(const LxV& a, const LxV& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
LxV lv_mul(const LxV& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double lv_dot(const LxV& a, const LxV& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
LxV lv_cross(const LxV& a, const LxV& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double lv_len(const LxV& a) { return std::sqrt(lv_dot(a, a)); }

// the least rectangle round the points p seen along n (of length 1; one of its sides lies along a side of their hull - each one
// tried): its sides' ways e1, e2 (across n) and lengths w1, w2, its middle c on the plane across n through the point of them
// furthest along n
struct LxRect {
    LxV c{}, e1{}, e2{};
    double w1 = 0, w2 = 0;
};
LxRect lx_fit_rect(const std::vector<LxV>& p, const LxV& n) {
    LxRect r;
    const LxV ax = std::fabs(n[0]) < 0.6 ? LxV{1.0, 0.0, 0.0} : LxV{0.0, 0.0, 1.0};   // a way across n: X, or Z where n is near X
    LxV a = lv_add(ax, lv_mul(n, -lv_dot(ax, n)));
    a = lv_mul(a, 1.0 / lv_len(a));
    const LxV b = lv_cross(n, a);
    using P2 = std::array<double, 2>;
    std::vector<P2> q;
    double zmax = -1e300;
    for (const LxV& v : p) {
        q.push_back({lv_dot(v, a), lv_dot(v, b)});
        zmax = std::max(zmax, lv_dot(v, n));
    }
    std::sort(q.begin(), q.end());
    q.erase(std::unique(q.begin(), q.end()), q.end());
    auto turn = [](const P2& o, const P2& u, const P2& w) { return (u[0] - o[0]) * (w[1] - o[1]) - (u[1] - o[1]) * (w[0] - o[0]); };
    std::vector<P2> h = q;   // their hull (Andrew's monotone chain)
    if (q.size() >= 3) {
        h.assign(2 * q.size(), P2{0.0, 0.0});
        size_t k = 0;
        for (size_t i = 0; i < q.size(); i++) {
            while (k >= 2 && turn(h[k - 2], h[k - 1], q[i]) <= 0) k--;
            h[k++] = q[i];
        }
        for (size_t i = q.size() - 1, lo = k + 1; i > 0; i--) {
            while (k >= lo && turn(h[k - 2], h[k - 1], q[i - 1]) <= 0) k--;
            h[k++] = q[i - 1];
        }
        h.resize(k - 1);
    }
    double best = -1, lo1 = 0, hi1 = 0, lo2 = 0, hi2 = 0;
    P2 d1{1.0, 0.0};
    for (size_t i = 0; i < h.size(); i++) {
        const P2& u = h[i];
        const P2& w = h[(i + 1) % h.size()];
        double dx = w[0] - u[0], dy = w[1] - u[1];
        const double l = std::hypot(dx, dy);
        if (l < 1e-9) continue;
        dx /= l;
        dy /= l;
        double a1 = 1e300, b1 = -1e300, a2 = 1e300, b2 = -1e300;
        for (const P2& v : h) {
            const double s = v[0] * dx + v[1] * dy, t = v[1] * dx - v[0] * dy;
            a1 = std::min(a1, s);
            b1 = std::max(b1, s);
            a2 = std::min(a2, t);
            b2 = std::max(b2, t);
        }
        const double ar = (b1 - a1) * (b2 - a2);
        if (best < 0 || ar < best - 1e-6) {
            best = ar;
            d1 = {dx, dy};
            lo1 = a1;
            hi1 = b1;
            lo2 = a2;
            hi2 = b2;
        }
    }
    if (best < 0 && !h.empty()) {   // one point
        lo1 = hi1 = h[0][0];
        lo2 = hi2 = h[0][1];
    }
    const P2 d2{-d1[1], d1[0]};
    r.e1 = lv_add(lv_mul(a, d1[0]), lv_mul(b, d1[1]));
    r.e2 = lv_add(lv_mul(a, d2[0]), lv_mul(b, d2[1]));
    r.w1 = hi1 - lo1;
    r.w2 = hi2 - lo2;
    r.c = lv_add(lv_add(lv_mul(r.e1, (lo1 + hi1) * 0.5), lv_mul(r.e2, (lo2 + hi2) * 0.5)), lv_mul(n, zmax));
    return r;
}

// the box round the points p along their own ways (the axes of their spread, by Jacobi's turns): its middle, its ways (the longest
// side first) and the lengths of its sides
struct LxBox {
    LxV c{}, ax[3]{};
    double w[3] = {0, 0, 0};
};
LxBox lx_fit_box(const std::vector<LxV>& p) {
    LxBox r;
    if (p.empty()) return r;
    LxV m{0.0, 0.0, 0.0};
    for (const LxV& v : p) m = lv_add(m, v);
    m = lv_mul(m, 1.0 / (double)p.size());
    double A[3][3] = {}, V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const LxV& v : p)
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) A[i][j] += (v[i] - m[i]) * (v[j] - m[j]);
    for (int it = 0; it < 60; it++) {
        int a = 0, b = 1;   // the largest off the diagonal
        if (std::fabs(A[0][2]) > std::fabs(A[a][b])) {
            a = 0;
            b = 2;
        }
        if (std::fabs(A[1][2]) > std::fabs(A[a][b])) {
            a = 1;
            b = 2;
        }
        if (std::fabs(A[a][b]) <= 1e-12 * (std::fabs(A[0][0]) + std::fabs(A[1][1]) + std::fabs(A[2][2]) + 1e-30)) break;
        const double th = 0.5 * std::atan2(2.0 * A[a][b], A[b][b] - A[a][a]);
        const double cs = std::cos(th), sn = std::sin(th);
        for (int k = 0; k < 3; k++) {
            const double x = A[k][a], y = A[k][b];
            A[k][a] = cs * x - sn * y;
            A[k][b] = sn * x + cs * y;
        }
        for (int k = 0; k < 3; k++) {
            const double x = A[a][k], y = A[b][k];
            A[a][k] = cs * x - sn * y;
            A[b][k] = sn * x + cs * y;
        }
        for (int k = 0; k < 3; k++) {
            const double x = V[k][a], y = V[k][b];
            V[k][a] = cs * x - sn * y;
            V[k][b] = sn * x + cs * y;
        }
    }
    struct Ax {
        LxV a;
        double lo, hi;
    };
    Ax x[3];
    for (int j = 0; j < 3; j++) {
        x[j].a = {V[0][j], V[1][j], V[2][j]};
        x[j].lo = 1e300;
        x[j].hi = -1e300;
        for (const LxV& v : p) {
            const double s = lv_dot(v, x[j].a);
            x[j].lo = std::min(x[j].lo, s);
            x[j].hi = std::max(x[j].hi, s);
        }
    }
    std::sort(x, x + 3, [](const Ax& u, const Ax& w) { return u.hi - u.lo > w.hi - w.lo; });
    for (int j = 0; j < 3; j++) {
        r.ax[j] = x[j].a;
        r.w[j] = x[j].hi - x[j].lo;
        r.c = lv_add(r.c, lv_mul(x[j].a, (x[j].lo + x[j].hi) * 0.5));
    }
    return r;
}

// the template tp set to the triangles t (as the view picked them): n's place, turn, face or source; how - what it did; false -
// why not
bool lx_fit(const std::vector<RoomPickTri>& t, const LxTpl& tp, RoomLight& n, std::string& how, std::string& why) {
    std::vector<LxV> P;
    LxV N{0.0, 0.0, 0.0};
    double S = 0;   // twice their area
    for (const RoomPickTri& q : t) {
        const LxV a{q.v[0], q.v[1], q.v[2]}, b{q.v[3], q.v[4], q.v[5]}, c{q.v[6], q.v[7], q.v[8]};
        P.push_back(a);
        P.push_back(b);
        P.push_back(c);
        const LxV x = lv_cross(lv_add(b, lv_mul(a, -1.0)), lv_add(c, lv_mul(a, -1.0)));
        S += lv_len(x);
        N = lv_add(N, lv_mul(x, q.s));
    }
    if (S < 2.0) {
        why = "The polygons picked have no area";
        return false;
    }
    const double nl = lv_len(N);
    LxV f{0.0, 1.0, 0.0};      // the way they face; all ways: down (Y down)
    LxRect r;                  // the rectangle round them seen that way
    bool one = nl >= 0.6 * S;  // their normals mostly one way ...
    if (one) {
        f = lv_mul(N, 1.0 / nl);
        r = lx_fit_rect(P, f);
        double lo = 1e300, hi = -1e300;
        for (const LxV& v : P) {
            lo = std::min(lo, lv_dot(v, f));
            hi = std::max(hi, lv_dot(v, f));
        }
        one = hi - lo <= 0.25 * std::max(std::min(r.w1, r.w2), 1.0);   // ... and they lie flat: a face, not a thing (a tube, a box)
        if (!one) f = LxV{0.0, 1.0, 0.0};
    }
    if (!one) r = lx_fit_rect(P, f);
    constexpr double kGap = 10;   // in front of them, mm
    const int nt = (int)t.size();
    auto put = [&](const LxV& c) {
        for (int k = 0; k < 3; k++) n.pos[k] = lx_clamp(std::lround(c[k]), -32768, 32767);
    };
    if (tp.type == LT_SPOT) {
        // its width along a side of the rectangle (a rectangle beam: the template's longer side along their longer one, a square -
        // either), of those the one with the least rotation
        const bool wide = tp.area[0] >= tp.area[1];
        const bool sq = std::fabs(r.w1 - r.w2) <= 0.02 * std::max(r.w1, r.w2);
        const float d[3] = {(float)f[0], (float)f[1], (float)f[2]};
        RoomLight best = n;
        double bs = 1e30, bw[2] = {r.w1, r.w2};
        for (int k = 0; k < 4; k++) {
            const bool first = k < 2;
            if (tp.beam == 1 && !sq && (first ? r.w1 > r.w2 : r.w2 > r.w1) != wide) continue;
            const LxV& e = first ? r.e1 : r.e2;
            const double sg = (k & 1) ? -1.0 : 1.0;
            const float u[3] = {(float)(e[0] * sg), (float)(e[1] * sg), (float)(e[2] * sg)};
            RoomLight c = n;
            light_set_frame(c, d, u);
            const double s = std::fabs(c.rot[0]) + std::fabs(c.rot[1]) + std::fabs(c.rot[2]);
            if (s < bs - 0.05) {
                bs = s;
                best = c;
                bw[0] = first ? r.w1 : r.w2;
                bw[1] = first ? r.w2 : r.w1;
            }
        }
        n.yaw = best.yaw;
        n.pitch = best.pitch;
        n.roll = best.roll;
        memcpy(n.rot, best.rot, sizeof n.rot);
        if (tp.beam == 1)
            for (int k = 0; k < 2; k++) n.area[k] = lx_clamp(std::lround(bw[k]), 10, LIGHT_SPAN_MAX);
        put(lv_add(r.c, lv_mul(f, kGap)));
        how = tp.beam == 1 ? strfmt("%s fitted to %d triangles: a face of %s x %s m", tp.name, nt, pos_num(n.area[0], 's').c_str(),
                                    pos_num(n.area[1], 's').c_str())
                           : strfmt("%s fitted to %d triangles: at their middle", tp.name, nt);
        how += one ? ", shining the way they face" : "; they face all ways - it shines down from under them";
        return true;
    }
    LxV c, ax;         // a point lamp: its middle, its long way
    double len, wid;   // their length and width
    if (one) {
        ax = r.w1 >= r.w2 ? r.e1 : r.e2;
        len = std::max(r.w1, r.w2);
        wid = std::min(r.w1, r.w2);
        c = lv_add(r.c, lv_mul(f, std::max(5.0, (tp.shape == 1 ? wid : len) * 0.5) + kGap));
    } else {
        const LxBox b = lx_fit_box(P);
        ax = b.ax[0];
        len = b.w[0];
        wid = b.w[1];
        c = b.c;
    }
    const double rad = std::max(5.0, (tp.shape == 1 ? wid : len) * 0.5);   // a capsule: half their width; a sphere: half their length
    n.size = lx_clamp(std::lround(rad), 5, LIGHT_SPAN_MAX);
    if (tp.shape == 1) {
        n.length = lx_clamp(std::lround(std::max(0.0, len - 2.0 * rad)), 0, LIGHT_SPAN_MAX);   // its round ends at their ends
        if (ax[2] < -1e-9 || (std::fabs(ax[2]) <= 1e-9 && ax[0] < 0)) ax = lv_mul(ax, -1.0);
        n.yaw = (float)std::lround(std::atan2(ax[0], ax[2]) * 1800.0 / kPi) / 10.0f + 0.0f;
        n.pitch = (float)std::lround(std::atan2(-ax[1], std::hypot(ax[0], ax[2])) * 1800.0 / kPi) / 10.0f + 0.0f;
    }
    put(c);
    how = tp.shape == 1 ? strfmt("%s fitted to %d triangles: a capsule - Size %s m, Length %s m", tp.name, nt, pos_num(n.size, 's').c_str(),
                                 pos_num(n.length, 's').c_str())
                        : strfmt("%s fitted to %d triangles: a sphere - Size %s m", tp.name, nt, pos_num(n.size, 's').c_str());
    how += one ? ", in front of them" : "; they face all ways - in their middle";
    return true;
}

}  // namespace

bool App::lights_add(Loaded& L, int type, const float at[3]) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    // (S145) 100 + n: template n (kLxTpl) - its type, its height over the point, its numbers
    const LxTpl* tp = type >= 100 && type - 100 < kLxTplN ? &kLxTpl[type - 100] : nullptr;
    if (tp) type = tp->type;
    // (S165) 200 + n: his template n (lights_tpl_file) - its light, its height over the point
    if (type >= 200) lights_tpl_read();
    const LxUser* ut = type >= 200 && type - 200 < (int)g_lxu.size() ? &g_lxu[(size_t)(type - 200)] : nullptr;
    if (ut) type = ut->light.type;
    RoomLight n;
    n.type = type < LT_POINT || type > LT_SPOT ? LT_POINT : type;
    n.game = LG_NEW;
    n.on = true;
    const float step = (float)std::max(1, snap_move_);
    n.pos[0] = lx_clamp(std::lround(std::round(at[0] / step) * step), -32768, 32767);
    n.pos[1] = lx_clamp(std::lround(at[1]) - (tp ? tp->up : ut ? ut->up : kNewUp), -32768, 32767);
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
    if (tp) {   // (S145) the template's numbers over those
        for (int k = 0; k < 3; k++) n.col[k] = tp->col[k];
        n.radius = tp->radius;
        n.strength = tp->strength;
        if (n.type == LT_POINT) {
            n.shape = tp->shape;
            n.size = tp->size;
            n.length = tp->length;
            n.yaw = tp->yaw;
            n.pitch = tp->pitch;
        } else {
            n.beam = tp->beam;
            n.angle[0] = tp->angle[0];
            n.angle[1] = tp->angle[1];
            n.soft = tp->soft;
            n.area[0] = tp->area[0];
            n.area[1] = tp->area[1];
            light_set_rot(n, tp->rot);
        }
    }
    if (ut) {   // (S165) his template's light over those: all of it but its place, its record and its being on
        const RoomLight keep = n;
        n = ut->light;
        n.game = keep.game;
        n.on = true;
        memcpy(n.pos, keep.pos, sizeof n.pos);
        memcpy(n.raw, keep.raw, sizeof n.raw);
    }
    E.lights.push_back(n);
    lights_sel_ = (int)E.lights.size() - 1;
    lights_room_f_ = L.c.file;
    if (manip_.busy()) manip_.reset();
    E.hist_next = std::string("Add ") + (tp ? std::string(tp->name) : ut ? ut->name : std::string(lx_type_name(n.type)));
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    std::vector<std::string> notes;
    if (lights_parse(L.c.room.lights, g, cen)) lights_build(g, E.lights, &notes);
    if (!notes.empty()) E.msg = "Added; " + notes.back();
    ride_new_.push_back({(int)E.lights.size() - 1, 1});   // 25.12.2026 (S193): what it hangs on - once its place is final (ride_new)
    ride_new_f_ = L.c.file;
    ride_new_at_ = frame_no;
    return true;
}

// (S156) template t fitted to the room's polygons picked in the view (lx_fit): added as lights_add adds it (picked), then set to them
bool App::lights_fit(Loaded& L, int t) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const bool own = t >= 100;   // (S165) 100 + n: his template n
    if (own) lights_tpl_read();
    if (own ? t - 100 >= (int)g_lxu.size() : (t < 0 || t >= kLxTplN)) return false;
    if (g_rpick_f != L.c.file || g_rpick.empty()) {
        say_no(E, "Pick the room's polygons first: Ctrl+click them in the view");
        return false;
    }
    const std::string own_name = own ? g_lxu[(size_t)(t - 100)].name : std::string();
    LxTpl tp = own ? lx_tpl_of(g_lxu[(size_t)(t - 100)]) : kLxTpl[t];
    if (own) tp.name = own_name.c_str();
    RoomLight f;
    std::string how, why;
    if (!lx_fit(g_rpick, tp, f, how, why)) {
        say_no(E, why);
        return false;
    }
    const float at[3] = {(float)f.pos[0], (float)f.pos[1] + (float)tp.up, (float)f.pos[2]};
    if (!lights_add(L, own ? 200 + (t - 100) : 100 + t, at) || E.lights.empty()) return false;
    RoomLight& n = E.lights.back();
    memcpy(n.pos, f.pos, sizeof n.pos);   // (lights_add puts its x and z on the step)
    if (n.type == LT_SPOT) {
        n.yaw = f.yaw;
        n.pitch = f.pitch;
        n.roll = f.roll;
        memcpy(n.rot, f.rot, sizeof n.rot);
        if (tp.beam == 1) memcpy(n.area, f.area, sizeof n.area);
    } else {
        n.size = f.size;
        if (tp.shape == 1) {
            n.length = f.length;
            n.yaw = f.yaw;
            n.pitch = f.pitch;
        }
    }
    E.hist_next = strfmt("Fit %s to %d triangles", tp.name, (int)g_rpick.size());
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    std::vector<std::string> notes;
    if (lights_parse(L.c.room.lights, g, cen)) lights_build(g, E.lights, &notes);
    E.msg = how + (notes.empty() ? std::string() : "; " + notes.back());
    return true;
}

// 21.12.2026 (S179, the player: "Add Point, Spot, Ambient, Directional - for some reason they are not set by the same logic as the
// templates when I pick some polygons; they just appear in the scene instead"): with the room's polygons picked in the view (Ctrl+
// click) the Add row fits its light to them as a template is fitted (lx_fit, lights_fit): a point - its source a sphere as big as
// they are, in front of them (they face all ways: in their middle); a spot - round as Add makes it, at their middle shining the way
// they face; a directional - shining the way they face, shown at their middle; an ambient - shown at their middle (it lights the
// whole room). Added and picked, one Undo step
static const char* lx_fit_type_tip(int type) {
    return type == LT_POINT  ? "Fitted to the polygons picked in the view, as a template is: a point light, its source a sphere as big\n"
                               "as they are, in front of them"
           : type == LT_SPOT ? "Fitted to the polygons picked in the view, as a template is: a round spot at their middle, shining the\n"
                               "way they face"
           : type == LT_DIR  ? "Fitted to the polygons picked in the view: a directional light shining the way they face, shown at\n"
                               "their middle"
                             : "Fitted to the polygons picked in the view: an ambient light shown at their middle (it lights the\n"
                               "whole room)";
}

bool App::lights_fit_type(Loaded& L, int type) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    if (g_rpick_f != L.c.file || g_rpick.empty()) {
        say_no(E, "Pick the room's polygons first: Ctrl+click them in the view");
        return false;
    }
    const char* name = type == LT_POINT ? "Point light" : type == LT_SPOT ? "Spot light" : type == LT_DIR ? "Directional light" : "Ambient light";
    // the light as Add makes it, a template for lx_fit: a point - a sphere; a spot - round, no face; an ambient or a directional
    // light - a spot's place and way (lx_fit fits lamps)
    LxTpl tp{};
    tp.name = name;
    tp.tip = "";
    tp.type = type == LT_POINT ? LT_POINT : LT_SPOT;
    tp.up = kNewUp;
    tp.angle[0] = tp.angle[1] = 30.0f;
    tp.soft = 5.0f;
    tp.rot[0] = 90.0f;
    RoomLight f;
    std::string how, why;
    if (!lx_fit(g_rpick, tp, f, how, why)) {
        say_no(E, why);
        return false;
    }
    const float at[3] = {(float)f.pos[0], (float)f.pos[1] + (float)kNewUp, (float)f.pos[2]};
    if (!lights_add(L, type, at) || E.lights.empty()) return false;
    RoomLight& n = E.lights.back();
    memcpy(n.pos, f.pos, sizeof n.pos);   // (lights_add puts its x and z on the step)
    const int nt = (int)g_rpick.size();
    if (type == LT_POINT)
        n.size = f.size;
    else if (type == LT_SPOT) {
        n.yaw = f.yaw;
        n.pitch = f.pitch;
        n.roll = f.roll;
        memcpy(n.rot, f.rot, sizeof n.rot);
    } else if (type == LT_DIR) {
        float d[3], u[3], v[3];
        light_spot_axes(f, d, u, v);   // the way the fitted spot shines: the way they face
        const float down = std::asin(std::clamp(d[1], -1.0f, 1.0f)) * 180.0f / kPi;
        const float turn = std::fabs(d[0]) + std::fabs(d[2]) > 1e-6f ? std::atan2(d[0], d[2]) * 180.0f / kPi : 0.0f;
        lx_set_aim(n, std::round(turn * 10.0f) / 10.0f + 0.0f, std::round(down * 10.0f) / 10.0f + 0.0f);
        how = strfmt("%s fitted to %d triangles: %s", name, nt,
                     how.find("shining the way they face") != std::string::npos ? "shining the way they face, shown at their middle"
                                                                                : "they face all ways - it shines down, shown at their middle");
    } else
        how = strfmt("%s set at the middle of %d triangles (it lights the whole room)", name, nt);
    E.hist_next = strfmt("Fit %s to %d triangles", name, nt);
    int cen[3];
    lx_centre(L.c.room, cen);
    RoomLights g;
    std::vector<std::string> notes;
    if (lights_parse(L.c.room.lights, g, cen)) lights_build(g, E.lights, &notes);
    E.msg = how + (notes.empty() ? std::string() : "; " + notes.back());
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
    if (ImGui::BeginMenu("Add a template here")) {   // (S145) his lamps of ST100, ST102, ST10C, ST10D, ST10E, each at its height
        for (int t = 0; t < kLxTplN; t++) {
            if (ImGui::MenuItem(kLxTpl[t].name)) lights_add(L, 100 + t, up);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kLxTpl[t].tip);
        }
        lights_tpl_read();   // (S165) his own after them
        if (!g_lxu.empty()) ImGui::Separator();
        for (int u = 0; u < (int)g_lxu.size(); u++) {
            if (ImGui::MenuItem((g_lxu[(size_t)u].name + "##lxumadd" + std::to_string(u)).c_str())) {
                lights_add(L, 200 + u, up);
                break;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lx_tpl_tip(g_lxu[(size_t)u], false).c_str());
        }
        ImGui::EndMenu();
    }
    // (S156) the room's polygons picked (Ctrl+click): a template fitted to them
    if (g_rpick_f == L.c.file && !g_rpick.empty() && ImGui::BeginMenu("Fit a template to the picked polygons")) {
        for (int t = 0; t < kLxTplN; t++) {
            if (ImGui::MenuItem(kLxTpl[t].name)) lights_fit(L, t);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kLxTpl[t].tip);
        }
        lights_tpl_read();   // (S165) his own lamps after them (an ambient or a directional light fits nothing)
        bool sep = false;
        for (int u = 0; u < (int)g_lxu.size(); u++) {
            if (!light_is_lamp(g_lxu[(size_t)u].light.type)) continue;
            if (!sep) ImGui::Separator();
            sep = true;
            if (ImGui::MenuItem((g_lxu[(size_t)u].name + "##lxumfit" + std::to_string(u)).c_str())) {
                lights_fit(L, 100 + u);
                break;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lx_tpl_tip(g_lxu[(size_t)u], true).c_str());
        }
        ImGui::EndMenu();
    }
    if (lights_room_f_ == L.c.file && lights_sel_ >= 0 && lights_sel_ < (int)E.lights.size()) {
        const int np = (int)lights_picked((int)E.lights.size()).size();   // (S37c) several: the menu is all of theirs
        const std::string del = np > 1 ? strfmt("Delete %d lights###lxdel", np) : "Delete " + lx_title(E.lights, lights_sel_) + "###lxdel";
        if (ImGui::MenuItem(del.c_str(), "Del")) act_ask('X');
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) act_ask('D');
        if (np <= 1 && ImGui::MenuItem(T("Make a template of it", "Сделать из него шаблон")))   // (S165) the panel's window asks its name
            lx_tpl_ask(E.lights[(size_t)lights_sel_], lx_title(E.lights, lights_sel_), L.c.file ? L.c.file->stem : std::string());
        if (ImGui::MenuItem(np > 1 ? "Look at them" : "Look at it", "F")) act_ask('F');
        if (ImGui::MenuItem("Pick none", "Esc")) {
            lights_sel_ = -1;
            lights_grp_.clear();
        }
    }
    ImGui::Separator();
}

// 22.12.2026 (S187, the audit 4.7: one rule): the Room tab's "+" of Light sources as the page's own Add and Template - with the room's
// polygons picked the new light fits them. false - none picked, or one that does not fit (his template of an ambient light)
bool App::lights_fit_asked(Loaded& L, int id) {
    if (g_rpick_f != L.c.file || g_rpick.empty()) return false;
    if (id < 100) {
        if (!lights_fit_type_on()) return false;
        lights_fit_type(L, id);
        return true;
    }
    if (id < 200) {
        lights_fit(L, id - 100);
        return true;
    }
    lights_tpl_read();
    if (id - 200 >= (int)g_lxu.size() || !light_is_lamp(g_lxu[(size_t)(id - 200)].light.type)) return false;
    lights_fit(L, id - 100);   // lights_fit: 100 + his own's number
    return true;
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
    if (ImGui::BeginMenu("Template")) {   // (S145) his lamps: lights_add takes 100 + n
        for (int t = 0; t < kLxTplN; t++) {
            item(100 + t, kLxTpl[t].name);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kLxTpl[t].tip);
        }
        lights_tpl_read();   // (S165) his own after them
        if (!g_lxu.empty()) ImGui::Separator();
        for (int u = 0; u < (int)g_lxu.size(); u++) {
            item(200 + u, (g_lxu[(size_t)u].name + "##lxuitem" + std::to_string(u)).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lx_tpl_tip(g_lxu[(size_t)u], false).c_str());
        }
        ImGui::EndMenu();
    }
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
    lights_tpl_popups(L);   // (S165) a new template's name, Rename, Delete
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
              "The room's polygons, with Ctrl held: click - one, Shift - one more or out, double click - its object too (Alt - its\n"
              "group), drag - a box; on nothing or Esc - none. The same ones are picked on Edit Mesh and Camera collision. Add and\n"
              "Template then fit them: in their middle, a rectangle's face as big as they are, shining the way they face\n\n"
              "The game's table: up to 32 lamps (point lights, spots), one ambient color (the ambient lights that are on add up),\n"
              "two directional lights. A lamp of the game keeps its number (the script's Light N); deleted, it stays in the\n"
              "table switched off. The source's shape and size and a capsule's turn are in lights.json only, and the game\n"
              "reads them there: a bigger source - softer shadows; a capsule stretches its shadows and highlights.\n"
              "A spot's beam is in lights.json only: the table holds a spot as a point lamp.\n"
              "Where an ambient or a directional light shows is the studio's only.\n"
              "The moon: with your lights the game's moon is your Directional 1 (2 when 1 is off) in any room, its Area and From its\n"
              "place cutting its light and shadow; none on - no moon. A room without your lights, or without their light map, keeps\n"
              "the game's own moon.");
    // 22.12.2026 (S184, the audit: "the lamps' list and the picked one's numbers are at the very bottom, about six lines of state over them, the
    // look's sliders twice"; the player: "I agree with all you propose to merge"): Bake lights and the one line of the map, the lamps with
    // their ticks, Add and Template, the picked one's numbers; under them, folded - the look (this room and all rooms in one table), what is
    // not baked, the emissive areas
    lights_bake_row(L);   // (S36) under the hint line, as the other panels; (S159, S182) and the light map ready for the game
    ImGui::Separator();
    const std::vector<RoomLight> ride_v = V;   // 25.12.2026 (S193): what is changed below of a ring's lamp goes to it on every section
    const std::vector<int> ride_o = ride_hang(L);
    struct RideFollow {
        App& a;
        Loaded& L;
        const std::vector<RoomLight>& v;
        const std::vector<int>& o;
        ~RideFollow() { a.ride_panel(L, v, o); }
    } ride_f{*this, L, ride_v, ride_o};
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
    // the lamps: a tick (on), a swatch of its color, its name, its kind
    const float fs = ImGui::GetFontSize();
    const ImGuiStyle& st = ImGui::GetStyle();
    ImGui::Text("Lights: %d", (int)V.size());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", (strfmt("The game's own table of the room holds %d lamp%s of these (32 at most)\n\n", g.n1 + g.n2, g.n1 + g.n2 == 1 ? "" : "s") +
                                 "The view's light: " + light_view_name() + (gb_status_.empty() ? std::string() : "\n" + gb_status_)).c_str());
    if (!lights_lit_ || (light_view() != 0 && light_view() != 6 && light_view() != 7)) {
        ImGui::SameLine();
        ImGui::TextDisabled("The view shows %s, not My light", light_view_name());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "These lights show with the tick My light over the view");
    }
    if (!V.empty()) {
        const ImVec2 l0 = ImGui::GetCursorScreenPos();
        const float lw = ImGui::GetContentRegionAvail().x, rh = fs + 2 + st.ItemSpacing.y;
        const float lh = list_h("lxlamps", rh * (float)V.size() + 10, rh * 10 + 10);   // its bottom edge drags, as the other lists
        ImGui::BeginChild("###lxlamps", ImVec2(0, lh), ImGuiChildFlags_Borders);
        int tick = -1;
        bool tick_on = false;
        for (int i = 0; i < (int)V.size(); i++) {
            const RoomLight& l = V[(size_t)i];
            ImGui::PushID(i);
            float hc[3];
            lx_hue(l, hc);
            bool on = l.on;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.FramePadding.x, 1));
            if (checkbox("##on", &on)) {
                tick = i;
                tick_on = on;
            }
            ImGui::PopStyleVar();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", l.on ? "On; a click - off (of several picked - all of them)" : "Off; a click - on (of several picked - all of them)");
            ImGui::SameLine();
            const ImVec4 sw = l.on ? ImVec4(hc[0], hc[1], hc[2], 1) : ImVec4(0.25f, 0.26f, 0.28f, 1);
            ImGui::ColorButton("##sw", sw, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoDragDrop, ImVec2(fs, fs));
            ImGui::SameLine();
            if (!l.on) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            const std::string t = lx_title(V, i) + "###row";
            const float kind_w = ImGui::CalcTextSize("directional").x + fs;
            if (ImGui::Selectable(t.c_str(), lights_is_picked(i), ImGuiSelectableFlags_AllowDoubleClick,
                                  ImVec2(std::max(fs * 4, ImGui::GetContentRegionAvail().x - kind_w), 0))) {
                lights_room_f_ = L.c.file;
                if (io.KeyCtrl) lights_toggle(i);   // (S37c) it joins the picked, or leaves them
                else if (io.KeyShift && lights_sel_ >= 0 && lights_sel_ < (int)V.size() && lights_sel_ != i) {   // all between (the arrows stay)
                    lights_grp_.clear();
                    for (int j = std::min(lights_sel_, i); j <= std::max(lights_sel_, i); j++) lights_grp_.push_back(j);
                } else {
                    lights_grp_.clear();
                    lights_sel_ = i;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) lx_name_focus = true;
                }
                if (manip_.busy()) manip_.reset();
            }
            if (ImGui::IsItemHovered()) {
                lx_row_hov = i;
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", "Double click: its name. Ctrl+click: several");
            }
            if (!l.on) ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextDisabled("%s", lx_type_short(l.type));
            ImGui::PopID();
        }
        ImGui::EndChild();
        list_grip("lxlamps", l0.x, l0.y + lh, lw, lh);
        if (tick >= 0) {   // of one of several picked: all of them
            const std::vector<int> P = lights_picked((int)V.size());
            if (P.size() > 1 && std::find(P.begin(), P.end(), tick) != P.end()) {
                for (int i : P) V[(size_t)i].on = tick_on;
                E.hist_next = strfmt("Switch %s %d lights", tick_on ? "on" : "off", (int)P.size());
            } else
                V[(size_t)tick].on = tick_on;
        }
    } else
        ImGui::TextDisabled("%s", "None here");
    ImGui::PushTextWrapPos(0);
    if (!gok) ImGui::TextColored(warn, "%s", "This room has no lamp table: nothing goes into the game");
    for (const std::string& s : notes) ImGui::TextColored(warn, "%s", s.c_str());
    ImGui::PopTextWrapPos();
    // add at the floor the view looks at; (S179) the room's polygons picked in the view: fitted to them, as a template is
    const bool fit = g_rpick_f == L.c.file && !g_rpick.empty();   // (S156) the room's polygons picked: a template (S179: and Add) fits them
    const bool afit = fit && lights_fit_type_on();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Add");
    static const char* kAdd[4] = {"Point", "Spot", "Ambient", "Directional"};
    static const int kAddT[4] = {LT_POINT, LT_SPOT, LT_AMBIENT, LT_DIR};
    for (int t = 0; t < 4; t++) {
        ImGui::SameLine();
        if (ImGui::Button(kAdd[t])) {
            if (afit)
                lights_fit_type(L, kAddT[t]);
            else {
                RoomAdd a;
                a.mid = true;
                room_add_mid(L, a);
                lights_add(L, kAddT[t], a.at);
            }
        }
        if (ImGui::IsItemHovered()) {
            if (afit)
                ImGui::SetTooltip("%s", lx_fit_type_tip(kAddT[t]));
            else
                ImGui::SetTooltip("A %s 2 m over the floor the view looks at (right click in the view: there)%s", lx_type_name(kAddT[t]),
                                  lights_fit_type_on() ? ";\nCtrl+click polygons there first - it fits them" : "");
        }
    }
    // (S145) the templates: his lamps of ST100, ST102, ST10C, ST10D, ST10E at the floor the view looks at, each at its own height;
    // the row wraps when the panel is narrow
    ImGui::AlignTextToFramePadding();
    const float x_max = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;   // the row's right edge
    ImGui::TextUnformatted("Template");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Lamps as you made them in ST100, ST102, ST10C, ST10D and ST10E: their type, colour, range, source or beam,\n"
                                "and their height over the floor the view looks at (right click in the view: Add a template here).\n"
                                "With the room's polygons picked in the view (Ctrl+click) it fits them: set in their middle, a rectangle's\n"
                                "face as big as they are, shining the way they face.\n"
                                "Your own templates follow them: pick a light and press Make a template (or right click it in the view);\n"
                                "right click one of yours here to rename or delete it");
    {
        for (int t = 0; t < kLxTplN; t++) {
            const float bw = ImGui::CalcTextSize(kLxTpl[t].name).x + ImGui::GetStyle().FramePadding.x * 2;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + bw <= x_max) ImGui::SameLine();
            if (ImGui::Button((std::string(kLxTpl[t].name) + "###lxtpl" + std::to_string(t)).c_str())) {
                if (fit) lights_fit(L, t);
                else {
                    RoomAdd a;
                    a.mid = true;
                    room_add_mid(L, a);
                    lights_add(L, 100 + t, a.at);
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n%s", kLxTpl[t].tip, fit ? "Fitted to the polygons picked in the view: in their middle, shining the way they face"
                                                               : "(right click in the view: there; Ctrl+click polygons there first - it fits them)");
        }
        // (S165) his own templates after the built-in ones: a click adds (or fits) one as those; the right click - Rename, Delete
        lights_tpl_read();
        for (int u = 0; u < (int)g_lxu.size(); u++) {
            const LxUser& ut = g_lxu[(size_t)u];
            const float bw = ImGui::CalcTextSize(ut.name.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + bw <= x_max) ImGui::SameLine();
            const bool ufit = fit && light_is_lamp(ut.light.type);
            if (ImGui::Button((ut.name + "###lxutpl" + std::to_string(u)).c_str())) {
                if (ufit) lights_fit(L, 100 + u);
                else {
                    RoomAdd a;
                    a.mid = true;
                    room_add_mid(L, a);
                    lights_add(L, 200 + u, a.at);
                }
                break;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lx_tpl_tip(ut, ufit).c_str());
            if (ImGui::BeginPopupContextItem(("lxutplctx" + std::to_string(u)).c_str())) {
                if (ImGui::MenuItem(T("Rename", "Переименовать"))) {
                    g_lxu_ask = 1;
                    g_lxu_idx = u;
                    snprintf(g_lxu_name, sizeof g_lxu_name, "%s", ut.name.c_str());
                }
                if (ImGui::MenuItem(T("Delete", "Удалить"))) {
                    g_lxu_ask = 2;
                    g_lxu_idx = u;
                }
                ImGui::EndPopup();
            }
        }
        if (!g_lxu_err.empty()) ImGui::TextDisabled("Your templates' file %s: %s", g_lxu_path.c_str(), g_lxu_err.c_str());
        if (!g_lxu_msg.empty()) ImGui::TextDisabled("%s", g_lxu_msg.c_str());
    }
    // (S156) the room's polygons picked in the view: one row of what is done with them here - Add and Template fit them, the light map
    // leaves them out or takes them (S178, S184: "Do not bake" - it was a second meaning of "Dynamic")
    if (fit) {
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Picked: %d polygon%s", ppick_rn_, ppick_rn_ == 1 ? "" : "s");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", lights_fit_type_on() ? "Add and Template fit them: in their middle, a rectangle's face as big as they are, shining the way they face"
                                                         : "A template fits them: in their middle, a rectangle's face as big as they are, shining the way they face");
        ImGui::SameLine();
        bake_poly_buttons(L);
        ImGui::SameLine();
        if (ImGui::SmallButton("None##lxpnone")) {
            rpick_none();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "No polygons picked (Ctrl+click on nothing in the view, Esc): Add and Template go to the floor the view looks at");
    } else {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", "Ctrl+click polygons in the view: Add and Template fit them; they can be left out of the light map");
        ImGui::PopTextWrapPos();
    }
    lights_one_panel(L);
    // the look, folded at first: 5 of the player's 55 rooms set numbers of their own
    RelightJob dj;   // the game's own numbers
    relight_game_defaults(dj);
    lights_base_read();
    int nown = 0;
    for (unsigned bit = LK_SHADOW; bit <= LK_FALLOFF; bit <<= 1) nown += (E.look.own & bit) ? 1 : 0;
    if (gok && ImGui::CollapsingHeader((nown ? strfmt("Look (%d set in this room)", nown) + "###lx_look" : std::string("Look###lx_look")).c_str())) {
        RoomLook k = E.look;
        if (look_table(k, dj)) E.look = k;
    }
    if (gok) lights_emis_section(L);
}

// 14.12.2026 (S129, the player: "mark the area of a texture that glows, as an emissive"): the room's emissive areas - the Emissive
// window draws them on a texture (the right button over the view: Emissive...); a click on one - it there, picked
void App::lights_emis_section(Loaded& L) {
    RoomEdit& E = L.ed;
    if (ImGui::CollapsingHeader(strfmt("Emissive (%d)###lx_emis", (int)E.look.glow.size()).c_str())) {
        if (ImGui::Button("Mark on a texture...##lx_em")) emis_open(L.c.file, -1, -1);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The Emissive window: the room's textures - a drag over one draws an area that glows\n"
                                    "(the right button over the view: Emissive...)");
        for (int i = 0; i < (int)E.look.glow.size(); i++) {
            const TexGlow& g = E.look.glow[(size_t)i];
            ImGui::PushID(i);
            const std::string t = strfmt("%d: %gx%g texels, power %.2f, on ", i + 1, g.rect[2] - g.rect[0], g.rect[3] - g.rect[1], g.power) +
                                  (g.only ? strfmt("%d polygon%s", (int)g.polys.size(), g.polys.size() == 1 ? "" : "s") : std::string("every polygon"));   // (S137)
            if (ImGui::Selectable(t.c_str(), emis_.open && emis_.pick == i)) {
                int part = -1, crop = -1;   // its texture: the one of the room's that has the most of it
                float best = 0.f;
                for (const auto& pc : emis_crops(L)) {
                    const TexCrop& c = part_crops(L, pc.first)[(size_t)pc.second];
                    if (!glow_tex(g, c.tpage, c.clut)) continue;
                    const float w = std::min(g.rect[2], (float)(c.u1 + 1)) - std::max(g.rect[0], (float)c.u0);
                    const float h = std::min(g.rect[3], (float)(c.v1 + 1)) - std::max(g.rect[1], (float)c.v0);
                    const float in = w > 0.f && h > 0.f ? w * h : 0.f;
                    if (part < 0 || in > best) {
                        part = pc.first;
                        crop = pc.second;
                        best = in;
                    }
                }
                emis_open(L.c.file, part, crop);
                emis_.pick = part >= 0 ? i : -1;
            }
            ImGui::PopID();
        }
        ImGui::TextDisabled("%s", "Shown with Light: My light or My light + original (the list over the view).\nSaved with the lights.");
    }
}

// the picked lamp's numbers; several picked - what they share
void App::lights_one_panel(Loaded& L) {
    std::vector<RoomLight>& V = L.ed.lights;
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
    if (lx_name_focus) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    if (!section_header((lx_title(V, lights_sel_) + "###lxpicked").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;
    ImGui::PushID("lxpicked");
    {   // 22.12.2026 (S184, the audit: "a lamp cannot be named"): its name, in the lists of the studio
        char nb[64];
        snprintf(nb, sizeof nb, "%s", l.name.c_str());
        const bool can = !l.name.empty() || lights_named(L);   // (S187, the review)
        if (lx_name_focus && can) ImGui::SetKeyboardFocusHere();
        lx_name_focus = false;
        ImGui::BeginDisabled(!can);
        if (ImGui::InputTextWithHint("Name", lx_title(V, lights_sel_, false).c_str(), nb, sizeof nb)) l.name = nb;
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", can ? "Your name of it in the studio's lists (kept in lights.json; the light map does not go by it)"
                                        : "The game's own lights as they are: names are kept once a light of the room is changed or added");
    }
    // the type
    int type = l.type;
    if (ImGui::Combo("Type", &type, "Point\0Ambient\0Directional\0Spot\0") && type != l.type) lx_set_type(l, type);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Point: light from its centre out to its range\nAmbient: no point - it lights all about the same, softly\n"
                                "Directional: parallel light from one side, as the sun; the light maps take its shadow\n"
                                "(walls, floor, ceiling and things hide it: in a closed room it comes in through the openings only;\n"
                                "with your lights the game's moon is Directional 1, or 2 when 1 is off; none on - no moon)\n"
                                "Spot: a beam from where it is - a cone, or a rectangle as a monitor's light; from a point or a face");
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
               l.type == LT_AMBIENT ? "1.00: the game's full ambient color"
               : light_is_lamp(l.type) ? "The color's own brightness, its hue kept: 1.00 - the game's full color, up to 1.99.\n"
                                         "The lamp's light is the color x Brightness x Strength"
                                       : "1.00: the game's full color; up to 1.99 brighter", 0,
               lx_rect[9]))
        lx_set_bright(l, bbase, b);
    if (!ImGui::IsItemActive()) memcpy(bbase, l.col, sizeof bbase);   // (the slider's or the box's: the group's)
    // 16.12.2026 (S154, the player: "Strength... is the main parameter. Better leave it as it is, not hidden in the More item"):
    // under Brightness (was in More)
    if (light_is_lamp(l.type)) {
        int s = l.strength;
        if (ImGui::DragInt("Strength", &s, 4.0f, 0, 65535)) l.strength = std::clamp(s, 0, 65535);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "How strong the lamp shines - the game's own number of the lamp (its record's +14).\n"
                                    "Its light is the color x Brightness x Strength: twice the number - twice the light;\n"
                                    "1024 with Brightness 1.00 - the full color at the lamp");
    } else if (l.type == LT_DIR) {
        float s = lx_len(l) / 4096.0f;
        if (ImGui::DragFloat("Strength", &s, 0.01f, 0.0f, 7.99f, "%.2f")) {
            float sh[3];
            lx_shine(l, sh);
            for (int k = 0; k < 3; k++) l.dir[k] = lx_clamp(std::lround(-sh[k] * s * 4096.0f), -32768, 32767);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "How strong it shines: the length of the game's vector (1.00 = 4096)");
    }
    if (light_is_lamp(l.type))   // (S168) a capsule's range - from its axis
        pos_field("Range", &l.radius, "s", 1, LIGHT_REACH_MAX,
                  l.type == LT_POINT && l.shape == 1 ? "How far it lights: from the capsule's axis, all along it" : "How far it lights");
    if (light_is_lamp(l.type)) {   // 25.12.2026 (S193): what it hangs on, on every section of a ring
        const size_t nv = V.size();
        ride_lamp_ui(L, {lights_sel_});
        if (V.size() != nv) {   // the others came or went: the list is another one
            ImGui::PopID();
            return;
        }
    }
    if (l.type == LT_DIR) {   // (S37i) all the way round, the number typed in too
        float yaw, down;
        lx_aim_deg(l, yaw, down);
        bool ch = lx_num("Turn (°)", &yaw, -180.0f, 180.0f, 1.0f, true, "%.1f", "Which way it shines, about the vertical");
        ch = lx_num("Down (°)", &down, -180.0f, 180.0f, 1.0f, true, "%.1f", "90: straight down, 0: level, -90: up; past 90 it turns over") || ch;
        if (ch) lx_set_aim(l, yaw, down);
        // 19.12.2026 (S170, the player in ST403, a sky of polygons over the place: "add an option for the directional light to take
        // its position in the scene into account ... I need it to light the place, not the sky ... change nothing in the other
        // scenes"): off - from far off, as the sun (S169: all the room shades it); on - from its place (Position)
        checkbox("From its place", &l.from_place);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "On: it shines from where it stands (Position), not from far off:\n"
                                    "only what is between its place and a surface shades it - a ceiling past it\n"
                                    "hides it no more; past its place (the plane through it, across its way)\n"
                                    "it lights nothing. Set its Position over the place.\n"
                                    "Off: from far off, as the sun - all the room shades it");
        // 20.12.2026 (S173, the player: "make an area too, where this directional light acts ... a box or a sphere, as I choose"):
        // Everywhere - as before; Box, Sphere - the bake and My light light only inside it (its first numbers: lx_zone_set)
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Area");
        const char* ztip = "Where it lights: Everywhere - all the room, as before; Box or Sphere - only inside it\n"
                           "(the light maps and My light). In the view: drag a side of the box - it moves out or in;\n"
                           "the ring in its middle moves it (Shift: up / down); a sphere - the ring and the dot on its circle (radius)";
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ztip);
        ImGui::SameLine();
        if (ImGui::RadioButton("Everywhere##zone", l.zone == 0)) l.zone = 0;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ztip);
        ImGui::SameLine();
        if (ImGui::RadioButton("Box##zone", l.zone == 1) && l.zone != 1) lx_zone_set(l, 1, L.c.room);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ztip);
        ImGui::SameLine();
        if (ImGui::RadioButton("Sphere##zone", l.zone == 2) && l.zone != 2) lx_zone_set(l, 2, L.c.room);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ztip);
        if (l.zone == 1) {
            int zm[3], zs[3];
            for (int k = 0; k < 3; k++) {
                zm[k] = (l.zbox[k] + l.zbox[k + 3]) / 2;
                zs[k] = l.zbox[k + 3] - l.zbox[k];
            }
            const bool cm = pos_field("Area middle", zm, "xyz", -32768, 32767, "Where the box stands (its middle)");
            const bool cs = pos_field("Area size", zs, "sss", 100, 65535, "The box's width (X), height and depth (Z)");
            if (cm || cs)
                for (int k = 0; k < 3; k++) {
                    l.zbox[k] = lx_clamp((long)zm[k] - zs[k] / 2, -32768, 32767);
                    l.zbox[k + 3] = lx_clamp((long)l.zbox[k] + zs[k], -32768, 32767);
                }
        } else if (l.zone == 2) {
            pos_field("Area middle", l.zsph, "xyz", -32768, 32767, "Where the sphere stands (its middle)");
            pos_field("Area radius", &l.zsph[3], "s", 100, 65535, "How far from its middle it lights");
        }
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
                                    "a capsule stretches its shadows and highlights along it.\n"
                                    "The light maps: a capsule lights evenly all along its length,\n"
                                    "its range and falloff from its axis - as a tube light");
        pos_field("Size", &l.size, "s", 0, LIGHT_SPAN_MAX,   // (S37e) no stop at 5 m
                  l.shape == 1 ? "The capsule's radius (0: the mod's default, 130 mm)" : "The sphere's radius (0: the mod's default, 130 mm)");
        lx_rect_item(lx_rect[3]);   // its value and label on the screen (the probe types into it)
        if (l.shape == 1) {
            pos_field("Length", &l.length, "s", 0, LIGHT_SPAN_MAX, "The capsule's length: it lights evenly all along it");   // (S37f) no stop at 20 m
            lx_rect_item(lx_rect[5]);                                                          // (the probe types into it)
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
    if (ImGui::TreeNode("More")) {   // (S154) Strength is under Brightness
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
    ImGui::SameLine();
    if (ImGui::Button(T("Make a template###lxutplmake", "Сделать шаблон###lxutplmake")))   // (S165) asks its name (lights_tpl_popups)
        lx_tpl_ask(l, lx_title(V, lights_sel_), L.c.file ? L.c.file->stem : std::string());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "A template of this light for every room: its type, colour, range, strength, source or beam and its height\n"
                                "over the floor. It follows the built-in ones in the Template row and in Add a template here");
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
        if (rect) lx_rect_item(rect);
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
        lx_rect_item(lx_rect[0]);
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
    if (lamps) {   // 16.12.2026 (S154): Strength under Brightness (was in More)
        bool same = true;
        for (int i : G) same = same && V[(size_t)i].strength == A.strength;
        int s = A.strength;
        if (ImGui::DragInt("Strength", &s, 4.0f, 0, 65535, same ? "%d" : "mixed"))
            for (int i : G) V[(size_t)i].strength = std::clamp(s, 0, 65535);
        tip_of(same, "How strong the lamps shine - the game's own number of each (its record's +14):\n"
                     "the light is the color x Brightness x Strength, twice the number - twice the light");
    } else if (dirs) {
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
        tip_of(same, "How strong they shine: the length of the game's vector (1.00 = 4096)");
    }
    if (lamps) mrow("Range", [](RoomLight& l) -> int& { return l.radius; }, 1, LIGHT_REACH_MAX, "How far they light", lx_rect[1]);
    if (lamps) {   // 25.12.2026 (S193)
        const size_t nv = V.size();
        ride_lamp_ui(L, G);
        if (V.size() != nv) {
            ImGui::PopID();
            return;
        }
    }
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
    k.own = LK_SHADOW | LK_PAINTED | LK_SMOOTH | (k.bounce >= 0.f ? LK_BOUNCE : 0u);   // (S123) the numbers given are the room's own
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
    static int vmi = 0;                  // (S123) the view of the light being shot
    static double vm_mean[4] = {0, 0, 0, 0};
    static std::vector<uint32_t> vm_px0;  // (S130) Original's pixels (My light + original's are not darker)
    static int vm_w0 = 0, vm_h0 = 0;
    static double vm_dark = -1;           // (S130) the share of My light + original's pixels darker than Original's by more than 3
    static double t0 = 0;
    const fs::path out = u8path(look_probe_);
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    auto line = [&](const std::string& s) { rep += s + "\n"; };
    auto look_s = [this](const RoomLook& k0) {   // (S123) as the view takes it: the base's numbers where it sets none
        const RoomLook k = look_eff(k0);
        return strfmt("shadows x%.2f, painted %.2f, smooth %.0f deg, reflected ", k.shadow, k.painted, k.smooth) +
               (k.bounce >= 0.f ? strfmt("%.2f", k.bounce) : std::string("the game's own")) + strfmt(", ambient x%.2f", k.ambient);
    };
    if (n == 1) {
        rep.clear();
        looks.clear();
        cams.clear();
        y0.clear();
        track.clear();
        li = ci = step = vset = 0;
        ti = tf = vmi = 0;
        vm_px0.clear();
        vm_dark = -1;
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
        tf = 0;
        step = 13;
        wait = 3;
        break;
    case 13: {   // 13.12.2026 (S123, the player: "in Room Look add a reset to the default values"): a click on Shadows' Reset (its own:
                 // typed above) - back to the base of all rooms, the other numbers stay the room's own
        ImGuiIO& io = ImGui::GetIO();
        const float* r = lk_rs[0];
        if (++tf == 1 && r[2] <= r[0]) {
            line("  FAIL Shadows' Reset is not on the screen");
            tf = 0;
            step = 15;
            break;
        }
        if (tf <= 4) io.AddMousePosEvent((r[0] + r[2]) * 0.5f, (r[1] + r[3]) * 0.5f);
        if (tf == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (tf == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (tf == 5) {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            step = 14;
            wait = 2;
        }
        break;
    }
    case 14: {
        const RoomLook e = look_eff(E.look), b = look_eff(RoomLook());
        const bool mine = (E.look.own & LK_SHADOW) != 0, rest = (E.look.own & (LK_PAINTED | LK_SMOOTH | LK_BOUNCE)) == (LK_PAINTED | LK_SMOOTH | LK_BOUNCE);
        line(strfmt("  %sShadows' Reset clicked (S123): its own %s, the view takes x%.2f (the base of all rooms x%.2f); the other three "
                    "still the room's own: %s; Shadows' row shows %s",
                    !mine && rest && std::fabs(e.shadow - b.shadow) < 1e-4f && lk_rs[0][2] <= lk_rs[0][0] ? "" : "FAIL ", mine ? "yes" : "no",
                    e.shadow, b.shadow, rest ? "yes" : "no", lk_rs[0][2] <= lk_rs[0][0] ? "\"base\"" : "its Reset still"));
        tf = 0;
        vmi = 0;
        step = 15;
        wait = 2;
        break;
    }
    case 15:   // (S123, the player: "the current lighting system, the new one I make in the studio, the game without my lighting; lit,
               // unlit"): each view of the list's light through the first view - its line, the view's brightness, a shot
        if (vmi >= 4) {
            line(strfmt("  %sOriginal and Unlit apart: the view's brightness %.1f and %.1f", std::fabs(vm_mean[0] - vm_mean[1]) > 0.5 ? "" : "FAIL ",
                        vm_mean[0], vm_mean[1]));
            // 14.12.2026 (S130, his pick: "the painted light + my lamps"): My light + original - Original's light and more, never less
            line(strfmt("  %sMy light + original over Original (S130): the view's brightness %.1f against %.1f, %.2f %% of its pixels "
                        "darker by more than 3",
                        vm_mean[2] > vm_mean[0] + 0.5 && vm_dark >= 0 && vm_dark < 0.005 ? "" : "FAIL ", vm_mean[2], vm_mean[0],
                        vm_dark < 0 ? -1.0 : vm_dark * 100.0));
            step = 20;
            break;
        }
        lights_lit_ = true;
        lights_lit_mode_ = vmi == 0 ? 3 : vmi == 1 ? 5 : vmi == 2 ? 6 : 0;   // (S130) My light + original, not the disc's lamps
        t0 = ImGui::GetTime();
        if (!cams.empty()) game_cam_look(views[(size_t)cams[0]]);
        step = 16;
        wait = 3;
        break;
    case 16: {   // its bake (the new light's two)
        const bool newl = lights_lit_mode_ == 0 || lights_lit_mode_ == 6;   // (S130)
        const bool ready = gb_ && gb_->done.load() && gb_mapsig_ == gb_->sig && gb_->sig == gb_want_ && gb_view_gen_ == view_gen_;
        const double secs = ImGui::GetTime() - t0;
        if (((newl && !gb_want_.empty() && !ready) || secs < 0.6) && secs < 300.0) {
            wait = 5;
            break;
        }
        step = 17;
        wait = 3;
        break;
    }
    case 17: {
        // (S130) the Light list's four: Original, Unlit, My light + original, My light
        static const char* const kName[4] = {"Original", "Unlit", "My light + original", "My light"};
        static const char* const kFile[4] = {"view_original.png", "view_unlit.png", "view_mixed.png", "view_yours.png"};
        static const char* const kLine[4] = {"the painted light", "each polygon's own colour", "the painted light + ", ""};
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        double s = 0;
        if (v3d_.read_rgba(px, w, h) && !px.empty()) {
            for (uint32_t p : px) s += 0.299 * (p & 255) + 0.587 * ((p >> 8) & 255) + 0.114 * ((p >> 16) & 255);
            s /= (double)px.size();
        }
        vm_mean[vmi] = s;
        auto lum = [](uint32_t p) { return 0.299 * (p & 255) + 0.587 * ((p >> 8) & 255) + 0.114 * ((p >> 16) & 255); };
        if (vmi == 0) {   // (S130) Original's pixels: My light + original's against them
            vm_px0 = px;
            vm_w0 = w;
            vm_h0 = h;
        } else if (vmi == 2 && !px.empty() && w == vm_w0 && h == vm_h0 && px.size() == vm_px0.size()) {
            size_t dark = 0;
            for (size_t k = 0; k < px.size(); k++)
                if (lum(px[k]) < lum(vm_px0[k]) - 3.0) dark++;
            vm_dark = (double)dark / (double)px.size();
        }
        const int vm = lights_lit_mode_;
        const bool good = v3d_.game_on && v3d_.game_unlit == (vm == 5) && v3d_.game_paint == (vm == 6) &&
                          (!*kLine[vmi] || gb_status_.rfind(kLine[vmi], 0) == 0);
        line(strfmt("  %s%s: the view's brightness %.1f, %s - %s", good ? "" : "FAIL ", kName[vmi], s, kFile[vmi], gb_status_.c_str()));
        snap_path = path_u8(out / kFile[vmi]);
        vmi++;
        step = 15;
        wait = 3;
        break;
    }
    default:   // done: the page's look as it was
        lights_lit_mode_ = 0;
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
    static int zone_b0[6] = {};                      // (S173) the area's box before its side was dragged
    static fs::path gm_mine;                         // (S37j) the probe's RoomBake while As in the game reads the real one
    static fs::path gm_aside;                        // (S116) the mod's bake of the room set aside meanwhile
    static double gm_t0 = 0;                         // (S37j) when its bake was asked for
    static int gm_pass = 0;                          // (S37j) 0 - the RoomBake's light file, 1 - --lights-game-mod's as the mod's
    static int emis_px = -1, emis_py = -1, emis_tri = -1, emis_src0 = 0;   // (S129) the emissive's pixel, its polygon, the source before
    static double emis_before = 0;                   // (S129) the pixel at power 0
    static int emis_px2 = -1, emis_py2 = -1, emis_tri2 = -1;   // (S137) another polygon of its texture in the view
    static double emis_before2 = 0;                  // (S137) its pixel at power 0
    static PolyKey emis_key, emis_key2;              // (S137) their polygons (poly_of)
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
    auto emis_mean_at = [&](int at_x, int at_y) {   // (S129) the 3 x 3 pixels of the view about the emissive's pixel; (S137) or another
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (at_x < 1 || at_y < 1 || !v3d_.read_rgba(px, w, h) || at_x + 1 >= w || at_y + 1 >= h || (int)px.size() < w * h) return -1.0;
        double s = 0;
        for (int y = at_y - 1; y <= at_y + 1; y++)
            for (int x = at_x - 1; x <= at_x + 1; x++) {
                const uint32_t p = px[(size_t)y * w + x];
                s += ((p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255)) / 3.0;
            }
        return s / 9.0;
    };
    auto emis_mean = [&]() { return emis_mean_at(emis_px, emis_py); };
    // (S123) the panel grew past the window: the panel scrolled to lx_rect's box i first, the step again a few frames later
    static int scrolled = -1;
    auto scroll_first = [&](int i) -> bool {
        if (scrolled == i) {
            scrolled = -1;
            return false;
        }
        scrolled = i;
        lx_scroll_to = i;
        wait = 4;
        return true;
    };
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
        if (scroll_first(0)) break;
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
        if (scroll_first(1)) break;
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
        if (scroll_first(2)) break;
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
        if (scroll_first(4)) break;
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
        if (scroll_first(3)) break;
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
        if (scroll_first(5)) break;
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
        step = 160;
        wait = 2;
        break;
    }
    case 160: {   // 20.12.2026 (S173): a directional light's area - in lights.json and back (no "zone" when everywhere); then in the view
        RoomLight z;   // a box 4 x 3 x 4 m about the capsule's place, the view looking at its x high side
        z.type = LT_DIR;
        z.game = LG_NEW;
        for (int k = 0; k < 3; k++) z.pos[k] = V[(size_t)first].pos[k];
        std::vector<RoomLight> m0 = {z};
        const bool none = lights_json(stem, m0).dump().find("\"zone\"") == std::string::npos;
        z.zone = 1;
        const int bx[6] = {z.pos[0] - 2000, z.pos[1] - 1500, z.pos[2] - 2000, z.pos[0] + 2000, z.pos[1] + 1500, z.pos[2] + 2000};
        memcpy(z.zbox, bx, sizeof bx);
        RoomLight s = z;
        s.zone = 2;
        for (int k = 0; k < 3; k++) s.zsph[k] = z.pos[k];
        s.zsph[3] = 2500;
        std::vector<RoomLight> m = {z, s}, back;
        std::string err;
        const bool rj = lights_from_json(json::parse(lights_json(stem, m).dump(1)), back, err) && back.size() == 2;
        ok(none && rj && back == m, strfmt("a directional light's area in lights.json and back: none written when everywhere (%s); a box "
                                           "%d..%d, a sphere radius %d mm: %s", none ? "yes" : "NO", bx[0], bx[3], s.zsph[3],
                                           rj && back == m ? "the same" : "NOT the same") + (err.empty() ? std::string() : " (" + err + ")"));
        V.push_back(z);
        lights_grp_.clear();
        lights_sel_ = (int)V.size() - 1;
        E.hist_next = "Probe: a directional light with an area";
        const float fx[3] = {(float)bx[3], (bx[1] + bx[4]) * 0.5f, (bx[2] + bx[5]) * 0.5f};
        const float eye[3] = {fx[0] - 1000.0f, fx[1] - 6000.0f, fx[2] - 9000.0f};
        if (!cap_view) {
            v3d_.eye_mm(cap_eye);
            v3d_.target_mm(cap_tgt);
            cap_view = true;
        }
        v3d_.look_from(eye, fx);
        step = 161;
        wait = 4;
        break;
    }
    case 161: {   // its x high side pressed and dragged 60 px to the right
        const RoomLight& l = V.back();
        float sx = 0, sy = 0;
        if (l.type != LT_DIR || l.zone != 1 ||
            !v3d_.project((float)l.zbox[3], (l.zbox[1] + l.zbox[4]) * 0.5f, (l.zbox[2] + l.zbox[5]) * 0.5f, sx, sy) || sx < 30 || sy < 30 ||
            sx + 100 > lx_view[2] || sy + 30 > lx_view[3]) {
            line(strfmt("FAIL the area's side is not on the screen (%.0f %.0f)", sx, sy));
            step = 91;
            break;
        }
        memcpy(zone_b0, l.zbox, sizeof zone_b0);
        feed_xy[0] = lx_view[0] + sx;
        feed_xy[1] = lx_view[1] + sy;
        feed = 3;
        feed_at = n;
        feed_handle = 0;
        step = 162;
        wait = 17;
        break;
    }
    case 162: {
        const RoomLight& l = V.back();
        const bool rest = l.zbox[0] == zone_b0[0] && l.zbox[1] == zone_b0[1] && l.zbox[2] == zone_b0[2] && l.zbox[4] == zone_b0[4] &&
                          l.zbox[5] == zone_b0[5];
        ok(feed_handle == MH_EXTRA + kIdZone + 1 && l.zbox[3] > zone_b0[3] + 200 && rest,
           strfmt("its area's x high side dragged 60 px in the view (pressed %s): x %d..%d -> %d..%d mm, the other sides %s",
                  feed_handle == MH_EXTRA + kIdZone + 1 ? "that side" : strfmt("handle %d", feed_handle).c_str(), zone_b0[0], zone_b0[3],
                  l.zbox[0], l.zbox[3], rest ? "as they were" : "MOVED"));
        snap_path = path_u8(out / "lights_zone_box.png");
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
        lights_bake_write(L);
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
        lights_bake_write(L);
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
        lights_bake_write(L);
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
        g_lm_probe_real = true;   // (S173) no map written into it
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
        step = gm_pass ? 112 : 114;   // (S129) the emissive's checks after the first pass (then --lights-game-mod's, 113)
        wait = 3;
        break;
    }
    case 114: {   // 14.12.2026 (S129, the player: "mark the area of a texture that glows, as an emissive"): a polygon of the map in the
                  // view, an area over all of its texture's page at power 0 (the look then this mod's: the game bakes from 3)
        emis_px = emis_py = emis_tri = -1;
        emis_src0 = lights_game_src(L);
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        const bool have = v3d_.read_rgba(px, w, h) && w > 16 && h > 16 && (int)px.size() >= w * h;
        // (S137) a polygon the marks key (poly_of) and another polygon of its texture (the check that an area of some polygons
        // glows on one of its texture, not on the other): the grid's polygons, each one of a polygon's texture also through its middle
        // on the screen; none - the first polygon alone
        const std::vector<BakeGroup> egr = bake_groups(L.c);
        emis_px2 = emis_py2 = emis_tri2 = -1;
        auto emis_ok = [&](int x, int y, int want) {   // the polygon of the map the check can take at that pixel of the view, else -1
            if (x < 2 || y < 2 || x >= w - 2 || y >= h - 2) return -1;
            const uint32_t p = px[(size_t)y * w + x];
            const double lum = ((p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255)) / 3.0;
            if (lum < 24.0 || lum > 170.0) return -1;
            const std::vector<int> ids = v3d_.ids_in_box(x - 1, y - 1, x + 2, y + 2);
            if (ids.size() != 1 || (want >= 0 && ids[0] != want)) return -1;
            const int id = ids[0];
            if (id < 0 || id >= (int)view_tris_.size() || id >= (int)gb_poly_.size() || id >= (int)gb_flag_.size()) return -1;
            if (gb_poly_[(size_t)id] <= 0 || (gb_flag_[(size_t)id] & 15) || view_tris_[(size_t)id].tpage == 0xFFFF) return -1;
            if (id < (int)view_fx_.size() && view_fx_[(size_t)id].sn) return -1;
            return id;
        };
        struct EmCand {
            int x, y, id;
            PolyKey k;
        };
        std::vector<EmCand> ec;
        for (int gy = 1; have && gy < 12; gy++)
            for (int gx = 1; gx < 16; gx++) {
                const int x = gx * w / 16, y = gy * h / 12, id = emis_ok(x, y, -1);
                PolyKey k;
                if (id >= 0 && poly_of(egr, view_tris_[(size_t)id], k)) ec.push_back(EmCand{x, y, id, k});
            }
        int etries = 0;   // the polygons looked at through their middle (ids_in_box draws the view's numbers each time)
        for (size_t a = 0; a < ec.size() && emis_tri2 < 0; a++) {
            const MTri& ta = view_tris_[(size_t)ec[a].id];
            EmCand b{-1, -1, -1, PolyKey()};
            for (size_t j = a + 1; j < ec.size() && b.id < 0; j++)
                if (view_tris_[(size_t)ec[j].id].tpage == ta.tpage && view_tris_[(size_t)ec[j].id].clut == ta.clut && !(ec[j].k == ec[a].k)) b = ec[j];
            for (size_t j = 0; j < view_tris_.size() && b.id < 0 && etries < 400; j++) {
                const MTri& t = view_tris_[j];
                PolyKey k;
                if ((int)j == ec[a].id || t.tpage != ta.tpage || t.clut != ta.clut || !poly_of(egr, t, k) || k == ec[a].k) continue;
                float sx = 0, sy = 0;
                if (!v3d_.project((t.v[0].x + t.v[1].x + t.v[2].x) / 3.f, (t.v[0].y + t.v[1].y + t.v[2].y) / 3.f,
                                  (t.v[0].z + t.v[1].z + t.v[2].z) / 3.f, sx, sy))
                    continue;
                etries++;
                if (emis_ok((int)sx, (int)sy, (int)j) >= 0) b = EmCand{(int)sx, (int)sy, (int)j, k};
            }
            if (b.id < 0) continue;
            emis_px = ec[a].x;
            emis_py = ec[a].y;
            emis_tri = ec[a].id;
            emis_key = ec[a].k;
            emis_px2 = b.x;
            emis_py2 = b.y;
            emis_tri2 = b.id;
            emis_key2 = b.k;
        }
        if (emis_tri < 0 && !ec.empty()) {   // no two of one texture in the view: the first one alone
            emis_px = ec[0].x;
            emis_py = ec[0].y;
            emis_tri = ec[0].id;
            emis_key = ec[0].k;
        }
        if (emis_px < 0) {
            ok(false, "emissive: no polygon of the map in the view to check it on");
            step = !lights_game_mod_.empty() ? 113 : 112;
            wait = 3;
            break;
        }
        const MTri& t = view_tris_[(size_t)emis_tri];
        TexGlow g;
        g.tpage = t.tpage;
        g.clut = t.clut;
        g.rect[2] = g.rect[3] = 256.f;
        g.power = 0.f;
        emis_set(L, {g}, "Add emissive area");
        gm_t0 = ImGui::GetTime();
        line(strfmt("emissive: polygon %d at %d,%d of the view (page %04X, palette %04X), the game bakes from %d", emis_tri, emis_px, emis_py,
                    t.tpage, t.clut, emis_src0));
        line(emis_tri2 >= 0 ? strfmt("emissive glow: its polygon %s, another one of its texture %s - triangle %d at %d,%d", poly_name(emis_key).c_str(),
                                     poly_name(emis_key2).c_str(), emis_tri2, emis_px2, emis_py2)
                            : "emissive glow: its polygon " + poly_name(emis_key) + ", no other one of its texture in the view");
        step = 115;
        wait = 3;
        break;
    }
    case 115: {   // (S129) its bake done: the pixel at power 0, then power 2
        const bool ready = gb_ && gb_->done.load() && gb_mapsig_ == gb_->sig && gb_->sig == gb_want_ && gb_view_gen_ == view_gen_;
        if (!ready && ImGui::GetTime() - gm_t0 < 300.0) {
            wait = 10;
            break;
        }
        emis_before = emis_mean();
        emis_before2 = emis_tri2 >= 0 ? emis_mean_at(emis_px2, emis_py2) : -1.0;   // (S137)
        ok(ready && lights_game_src(L) == 3 && v3d_.emissive_n() == 1 && L.ed.look != L.ed.look_orig && emis_before >= 0.0,
           strfmt("emissive: an area at power 0 - the game bakes from %d, the view has %d area(s), the pixel %.1f after %.1f s",
                  lights_game_src(L), v3d_.emissive_n(), emis_before, ImGui::GetTime() - gm_t0));
        std::vector<TexGlow> g = L.ed.look.glow;
        if (!g.empty()) g[0].power = 2.f;
        emis_set(L, g, "Emissive area");
        step = 116;
        wait = 3;
        break;
    }
    case 116: {   // (S129) power 2: brighter; the file's "emissive" read back the same, Save writes it; the window on its texture
        const double after = emis_mean();
        ok(after > emis_before * 1.15 + 4.0, strfmt("emissive: power 2 - the pixel %.1f, at power 0 %.1f", after, emis_before));
        json j = json::object();
        look_to_json(j, L.ed.look);
        const bool rt = j.contains("emissive") && look_from_json(j).glow == L.ed.look.glow;
        const fs::path sd = out / "emissive_save";   // the probe's own folder, never the mods
        std::error_code ec;
        fs::create_directories(sd, ec);
        json sj;
        const bool has = lights_save(L, sd) && lx_read(sd / "lights.json", sj) && sj.contains("emissive") && look_from_json(sj).glow == L.ed.look.glow;
        fs::remove_all(sd, ec);
        ok(rt && has, std::string("emissive: lights.json \"emissive\" read back the same: ") + (rt ? "yes" : "no") + ", Save writes it: " + (has ? "yes" : "no"));
        int part = -1, crop = -1;
        const TexGlow g0 = L.ed.look.glow.empty() ? TexGlow() : L.ed.look.glow[0];
        for (const auto& pc : emis_crops(L)) {
            const TexCrop& c = part_crops(L, pc.first)[(size_t)pc.second];
            if (c.tpage == g0.tpage && c.clut == g0.clut) {
                part = pc.first;
                crop = pc.second;
                break;
            }
        }
        emis_open(L.c.file, part, crop);
        emis_.pick = 0;
        step = 117;
        wait = 3;
        break;
    }
    case 117: {   // (S129) the window drew its texture; then the area on another page: the pixel as at power 0
        ok(emis_.open && emis_.canvas[2] > 0 && emis_.canvas[3] > 0 && emis_.view[2] > 0,
           strfmt("emissive: the window drew the texture %.0fx%.0f px, a texel %.2f px", emis_.canvas[2], emis_.canvas[3], emis_.view[2]));
        snap_path = path_u8(out / "emissive_on.png");   // (S140) here: a section of the panel, drawn since the frame after it opened
        // 14.12.2026 (S137, the player: "only certain lamps should glow ... pick right in the room the lamps that glow"): the window
        // opened again on its texture, no area given - its first one picked; the area on the other polygon only (none in the view: on
        // no polygon)
        emis_open(L.c.file, emis_.part, emis_.crop);
        std::vector<TexGlow> g = L.ed.look.glow;
        if (!g.empty()) {
            g[0].only = true;
            g[0].polys.clear();
            if (emis_tri2 >= 0) g[0].polys.push_back(GlowPoly{emis_key2.gp, emis_key2.tq, emis_key2.i});
        }
        emis_set(L, g, "Emissive glow");
        step = 140;
        wait = 3;
        break;
    }
    case 140: {   // (S137) the area on the other polygon only: its own pixel as at power 0, the other one's brighter; "polys" in the file
        const double ea = emis_mean(), eb = emis_tri2 >= 0 ? emis_mean_at(emis_px2, emis_py2) : -1.0;
        ok(emis_.open && emis_.pick == 0, strfmt("emissive glow: the window opened on its texture picked its first area (%d)", emis_.pick));
        ok(std::fabs(ea - emis_before) <= 2.0 + emis_before * 0.02,
           strfmt("emissive glow: the area on another polygon only - the pixel %.1f, at power 0 %.1f", ea, emis_before));
        if (emis_tri2 >= 0)
            ok(eb > emis_before2 * 1.15 + 4.0, strfmt("emissive glow: that polygon (%s) of its texture glows - its pixel %.1f, at power 0 %.1f",
                                                      poly_name(emis_key2).c_str(), eb, emis_before2));
        else line("emissive glow: no other polygon of its texture in the view - that check left out");
        json j = json::object();
        look_to_json(j, L.ed.look);
        const bool has = !L.ed.look.glow.empty() && j.contains("emissive") && j["emissive"].is_array() && !j["emissive"].empty() &&
                         j["emissive"][0].contains("polys") && j["emissive"][0]["polys"].size() == L.ed.look.glow[0].polys.size();
        const bool rt = has && look_from_json(j).glow == L.ed.look.glow;
        ok(rt, "emissive glow: lights.json \"polys\" " + (has ? j["emissive"][0]["polys"].dump() : std::string("missing")) + ", read back the same: " +
                   (rt ? "yes" : "no"));
        std::vector<TexGlow> g = L.ed.look.glow;
        if (!g.empty()) g[0].polys = {GlowPoly{emis_key.gp, emis_key.tq, emis_key.i}};
        emis_set(L, g, "Emissive glow");
        step = 141;
        wait = 3;
        break;
    }
    case 141: {   // (S137) on its own polygon only: it glows, the other one of its texture as at power 0
        const double ea = emis_mean(), eb = emis_tri2 >= 0 ? emis_mean_at(emis_px2, emis_py2) : -1.0;
        ok(ea > emis_before * 1.15 + 4.0,
           strfmt("emissive glow: on its polygon only (%s) - the pixel %.1f, at power 0 %.1f", poly_name(emis_key).c_str(), ea, emis_before));
        if (emis_tri2 >= 0)
            ok(std::fabs(eb - emis_before2) <= 2.0 + emis_before2 * 0.02,
               strfmt("emissive glow: the other polygon (%s) of its texture does not - its pixel %.1f, at power 0 %.1f", poly_name(emis_key2).c_str(), eb,
                      emis_before2));
        snap_path = path_u8(out / "emissive_only.png");
        step = 142;
        wait = 3;
        break;
    }
    case 142: {   // (S137) on no polygon ("polys": [])
        std::vector<TexGlow> g = L.ed.look.glow;
        if (!g.empty()) g[0].polys.clear();
        emis_set(L, g, "Emissive glow");
        step = 143;
        wait = 3;
        break;
    }
    case 143: {   // (S137) on none: both as at power 0; the soft edge; Edit Mesh's ops and "polys" as a file has it; then as before
        const double ea = emis_mean(), eb = emis_tri2 >= 0 ? emis_mean_at(emis_px2, emis_py2) : -1.0;
        ok(std::fabs(ea - emis_before) <= 2.0 + emis_before * 0.02 && (emis_tri2 < 0 || std::fabs(eb - emis_before2) <= 2.0 + emis_before2 * 0.02),
           strfmt("emissive glow: on no polygon (\"polys\": []) - the pixels %.1f and %.1f, at power 0 %.1f and %.1f", ea, eb, emis_before, emis_before2));
        {   // a soft edge fades smoothly across its texels (glow_cover_at); glow_cover - at the texel's middle
            TexGlow q;
            q.rect[0] = 10;
            q.rect[1] = 20;
            q.rect[2] = 30;
            q.rect[3] = 28;
            q.soft = 2.f;
            const float a1 = glow_cover_at(q, 10.25f, 24.f), a2 = glow_cover_at(q, 10.5f, 24.f), a3 = glow_cover_at(q, 10.75f, 24.f);
            const float o1 = glow_cover_at(q, 9.9f, 24.f), m1 = glow_cover_at(q, 20.f, 24.f), c1 = glow_cover(q, 10, 24);
            ok(o1 == 0.f && m1 == 1.f && a2 == c1 && std::fabs(a1 - 0.04296875f) < 1e-5f && std::fabs(a2 - 0.15625f) < 1e-5f &&
                   std::fabs(a3 - 0.31640625f) < 1e-5f,
               strfmt("emissive glow: soft 2 at 0.25, 0.5, 0.75 of its edge texel %.4f %.4f %.4f (glow_cover %.4f), outside %.2f, inside %.2f", a1, a2,
                      a3, c1, o1, m1));
        }
        {   // Edit Mesh's ops (glow_pick) and "polys" as a file has it (a wrong entry left out, each once)
            TexGlow A;
            A.tpage = 7;
            A.clut = 0x7EFF;
            A.rect[2] = A.rect[3] = 16.f;
            TexGlow B = A, C = A;
            B.rect[0] = 20.f;
            B.rect[2] = 30.f;
            C.tpage = 8;
            auto mk = [](uint32_t gp, char t, int i, uint16_t tp) {
                GlowPolyTex q;
                q.p = GlowPoly{gp, t, i};
                q.tpage = tp;
                q.clut = 0x7EFF;
                return q;
            };
            const std::vector<GlowPolyTex> all = {mk(0x10001C, 'q', 0, 7), mk(0x10001C, 'q', 1, 7), mk(0x10001C, 'q', 2, 7), mk(0x100200, 't', 0, 8)};
            const std::vector<GlowPoly> p01 = {all[0].p, all[1].p}, p2 = {all[2].p}, p02 = {all[0].p, all[2].p};
            std::vector<TexGlow> G = {A, B, C};
            const int n0 = glow_pick(G, GLOW_ONLY, {all[1], all[0], all[1]}, all);
            const bool s0 = G[0].only && G[0].polys == p01 && G[1].only && G[1].polys == p01 && !G[2].only;
            const int n1 = glow_pick(G, GLOW_ALL, {all[0]}, all);
            const bool s1 = !G[0].only && G[0].polys.empty() && !G[1].only && G[1].polys.empty();
            const int n2 = glow_pick(G, GLOW_NOT, {all[0], all[1]}, all);
            const bool s2 = G[0].only && G[0].polys == p2 && G[1].polys == p2;
            const int n3 = glow_pick(G, GLOW_TOO, {all[0]}, all);
            const bool s3 = G[0].polys == p02 && G[1].polys == p02;
            const int n4 = glow_pick(G, GLOW_TOO, {all[3]}, all);   // the other texture's area glows on every polygon: as it is
            const json fj = json::parse(
                R"({"emissive": [{"tpage": 7, "clut": 32511, "rect": [0, 0, 4, 4], "polys": [{"gp": "10001C", "t": "q", "i": 3}, )"
                R"({"gp": "zz", "t": "q", "i": 1}, {"gp": "10001C", "t": "x", "i": 1}, {"gp": "10001C", "t": "t", "i": -1}, )"
                R"({"gp": "10001c", "t": "q", "i": 3}, {"gp": "10001C", "t": "t", "i": 0}]}, )"
                R"({"tpage": 7, "clut": 32511, "rect": [0, 0, 4, 4], "polys": []}, {"tpage": 7, "clut": 32511, "rect": [0, 0, 4, 4]}]})");
            const RoomLook fk = look_from_json(fj);
            const std::vector<GlowPoly> pr = {GlowPoly{0x10001C, 'q', 3}, GlowPoly{0x10001C, 't', 0}};
            const bool r0 = fk.glow.size() == 3 && fk.glow[0].only && fk.glow[0].polys == pr && fk.glow[1].only && fk.glow[1].polys.empty() &&
                            !fk.glow[2].only;
            json fj2 = json::object();
            look_to_json(fj2, fk);
            const bool r1 = r0 && look_from_json(fj2).glow == fk.glow && fj2["emissive"][1].contains("polys") && fj2["emissive"][1]["polys"].empty() &&
                            !fj2["emissive"][2].contains("polys") && fj2["emissive"][0]["polys"][0].value("gp", std::string()) == "10001C";
            ok(n0 == 2 && s0 && n1 == 2 && s1 && n2 == 2 && s2 && n3 == 2 && s3 && n4 == 0 && r0 && r1,
               strfmt("emissive glow: Edit Mesh's ops - only on the picked %d %s, on every polygon %d %s, not on the picked %d %s, on them too %d %s, "
                      "too on an area of every polygon %d; \"polys\" read %s, written back %s",
                      n0, s0 ? "yes" : "NO", n1, s1 ? "yes" : "NO", n2, s2 ? "yes" : "NO", n3, s3 ? "yes" : "NO", n4, r0 ? "yes" : "NO", r1 ? "yes" : "NO"));
        }
        emis_.open = false;
        std::vector<TexGlow> g = L.ed.look.glow;
        if (!g.empty()) {   // (S129's next check) on every polygon again, the area on another page
            g[0].only = false;
            g[0].polys.clear();
            g[0].tpage = (uint16_t)((g[0].tpage & ~0xFu) | ((g[0].tpage + 1) & 0xFu));
        }
        emis_set(L, g, "Emissive area");
        step = 118;
        wait = 3;
        break;
    }
    case 118: {   // (S129) another page's area leaves it; then none
        const double other = emis_mean();
        ok(std::fabs(other - emis_before) <= 2.0 + emis_before * 0.02,
           strfmt("emissive: the area on another page - the pixel %.1f, at power 0 %.1f", other, emis_before));
        emis_set(L, {}, "Delete emissive area");
        step = 119;
        wait = 3;
        break;
    }
    case 119: {   // (S129) none: the view and the game's source as before; the shape's numbers
        const int src = lights_game_src(L);
        ok(v3d_.emissive_n() == 0 && L.ed.look.glow.empty() && src == emis_src0,
           strfmt("emissive: none again - the view %d area(s), the game bakes from %d (before: %d)", v3d_.emissive_n(), src, emis_src0));
        TexGlow q;   // 20 x 8 texels from 10, 20
        q.rect[0] = 10;
        q.rect[1] = 20;
        q.rect[2] = 30;
        q.rect[3] = 28;
        q.round = 1.f;
        const float c1 = glow_cover(q, 10, 20), m1 = glow_cover(q, 20, 24);
        q.round = 0.f;
        const float c0 = glow_cover(q, 10, 20), o0 = glow_cover(q, 9, 20);
        q.soft = 2.f;
        const float e2 = glow_cover(q, 10, 24), i2 = glow_cover(q, 20, 24);
        ok(c1 == 0.f && m1 == 1.f && c0 == 1.f && o0 == 0.f && std::fabs(e2 - 0.15625f) < 1e-4f && i2 == 1.f,
           strfmt("emissive: the shape - a capsule's corner %.2f, middle %.2f; a box's corner %.2f, outside %.2f; soft 2 at its edge %.4f, inside %.2f",
                  c1, m1, c0, o0, e2, i2));
        step = !lights_game_mod_.empty() ? 113 : 112;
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
        g_lm_probe_real = false;   // (S173)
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
        step = 120;
        wait = 3;
        break;
    case 120: {   // 13.12.2026 (S123, the player: "set the base for all the rooms, then I go room by room"): the base of all rooms
                  // saved into the probe's own folder (never the real RoomBake or mods), read back, a room's look on it; then none again
        const fs::path bf = lights_base_file();
        const std::string home = path_u8(u8path(lights_probe_));
        if (bf.empty() || path_u8(bf).rfind(home, 0) != 0) {
            line("the base of all rooms: not checked - its file " + path_u8(bf) + " is not in the probe's folder");
            step = 20;
            break;
        }
        RoomLook b;
        b.own = LK_SHADOW | LK_AMBIENT;
        b.shadow = 2.f;
        b.ambient = 0.5f;
        lk_base_ = b;
        std::string err;
        const bool saved = lights_base_save(err);
        json j;
        const bool read = lx_read(bf, j) && j.contains("look");
        lk_base_ = RoomLook();   // the panel's edit gone: the file's comes back
        lk_base_file_ = RoomLook();
        lights_base_read();
        RoomLook room;   // a room that sets its painted shading only
        room.own = LK_PAINTED;
        room.painted = 0.25f;
        const RoomLook e = look_eff(room);
        ok(saved && read && lk_base_have_ && lk_base_ == b && lk_base_file_ == b && std::fabs(e.shadow - 2.f) < 1e-4f &&
               std::fabs(e.ambient - 0.5f) < 1e-4f && std::fabs(e.painted - 0.25f) < 1e-4f && e.smooth == 0.f,
           "the base of all rooms saved into " + bake_where(bf) + (err.empty() ? std::string() : " (" + err + ")") + ": " +
               (read ? j["look"].dump() : std::string("not read")) +
               strfmt("; read back; a room with its painted shading 0.25 only takes shadows x%.2f, ambient x%.2f, smooth %.0f", e.shadow,
                      e.ambient, e.smooth));
        lk_base_ = RoomLook();   // none set: the file goes
        err.clear();
        std::error_code ec;
        const bool gone = lights_base_save(err) && !fs::exists(bf, ec);
        lights_base_read();
        ok(gone && !lk_base_have_ && lk_base_.is_default() && std::fabs(look_eff(room).shadow - 1.f) < 1e-4f,
           "the base of all rooms set to none: the file gone, a room's numbers the game's own again");
        step = 20;
        wait = 2;
        break;
    }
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
