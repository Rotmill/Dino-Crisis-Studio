// The camera editor of a room: the Cameras view (01.11.2026, STUDIO_REVIEW_1101 4.2.12). The fixed cameras of the game (type 1,
// an eye and a target) as handles in the view, dragged on the plane of their height (Shift: the height), with a small frame of
// what each sees; the zones that switch to a camera in its colour (the mouse over one says whose); the exact numbers in the
// panel behind Numbers. The "Regina" mark: dragged over the floor, the view goes through the camera of the zone she stands in by
// the game's rule (func_80026B14), switching as she crosses zones; Esc or her box give the Studio's view back. Only the eye and
// the target change, every other byte of the records stays; Save to mods writes cameras.json (the build puts the records back
// into the room, convert.cpp). Checks: --cam-probe N, --regina-at x,z[,x2,z2].
// 11.11.2026 (S37o): the zones fainter and off by the panel's Zones; a drag keeps her under the mouse with the view still (through
// her camera when let go); the arrows walk her as the game's tank controls, the view switching as she goes. Check: --cams-walk.
// 11.11.2026 (S37p): her model where she stands instead of the marker (the panel's Model, off - the marker), turned her way, in
// the game's motions of what the arrows do. Check: --cams-walk (its steps 11-14).
// 11.11.2026 (S37q): the view's figures of a frame in one list (fig_add, fig_commit): her model here, View as Regina, the Script
// Timeline's actors in what the script plays (vm_actor_fig). Check: --stl-probe (figure lines, 2b_markers.png).
#include <imgui.h>
#include <imgui_internal.h>   // 11.11.2026 (S37o): SetKeyOwner - the arrow keys walk Regina, not the window's focus

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "i18n.h"
#include "scn_ops.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

constexpr int kRec = 68;   // one camera record

int nrec(const Bytes& b) { return (int)(b.size() / kRec); }
const uint8_t* rec(const Bytes& b, int i) { return &b[(size_t)i * kRec]; }

// the colour of camera n: its zones, lines, handles and its row in the panel
ImU32 cam_col(int n, int a = 255) {
    static const uint8_t pal[10][3] = {{255, 120, 90}, {120, 220, 110}, {255, 200, 60}, {190, 130, 255}, {255, 110, 190},
                                       {80, 220, 200}, {235, 150, 60}, {150, 170, 255}, {215, 230, 90}, {255, 160, 140}};
    const uint8_t* p = pal[n % 10];
    return IM_COL32(p[0], p[1], p[2], a);
}

// a fixed camera the page moves: type 1 (10.11.2026, S37k: and 34, 35 - the same eye at +52 and target at +44, cam_kind), its
// eye apart from its target
bool fixed(const uint8_t* p) {
    return (p[0] == 1 || p[0] == 34 || p[0] == 35) && (s16(p + 52) != s16(p + 44) || s16(p + 54) != s16(p + 46) || s16(p + 56) != s16(p + 48));
}

void get3(const uint8_t* p, int off, float o[3]) {
    for (int k = 0; k < 3; k++) o[k] = (float)s16(p + off + k * 2);
}

// one view of a fixed camera: the records that switch to it (the same camera, eye and target - a drag moves them all); dup -
// the n-th view of that camera number (the second one is "(2)", as the corner of the view says)
struct CamView {
    int first = -1, num = 0, dup = 1;
    std::vector<int> recs;
};

std::vector<CamView> cam_views(const Bytes& b) {
    std::vector<CamView> v;
    for (int i = 0; i < nrec(b); i++) {
        const uint8_t* p = rec(b, i);
        if (!fixed(p)) continue;
        int found = -1, dup = 1;
        for (int k = 0; k < (int)v.size() && found < 0; k++) {
            const uint8_t* q = rec(b, v[k].first);
            if (q[2] != p[2]) continue;
            if (memcmp(q + 44, p + 44, 14) == 0) found = k;
            else dup++;
        }
        if (found >= 0) { v[found].recs.push_back(i); continue; }
        CamView w;
        w.first = i;
        w.num = p[2];
        w.dup = dup;
        w.recs.push_back(i);
        v.push_back(w);
    }
    return v;
}

const CamView* view_with(const std::vector<CamView>& v, int r) {   // the view a record switches to (nullptr: not a fixed one)
    for (const CamView& w : v)
        if (std::find(w.recs.begin(), w.recs.end(), r) != w.recs.end()) return &w;
    return nullptr;
}

std::string view_name(const CamView& w) {
    return strfmt(T("Camera %d", "Камера %d"), w.num) + (w.dup > 1 ? strfmt(" (%d)", w.dup) : std::string());
}

// the eye (off 52) or the target (off 44) of every record of the view
void set3(Bytes& b, const CamView& w, int off, const int v[3]) {
    for (int i : w.recs)
        for (int k = 0; k < 3; k++) put16(&b[(size_t)i * kRec + off + k * 2], (uint16_t)(int16_t)std::clamp(v[k], -32768, 32767));
}

// the game's test of a point in a zone (func_80076920): four edges, the R3000's 32-bit products (mult, the low word), all
// inclusive - a zone of four equal corners holds every point
bool in_zone(const uint8_t* p, int px, int pz) {
    int x[4], z[4];
    for (int k = 0; k < 4; k++) { x[k] = s16(p + 4 + k * 4); z[k] = s16(p + 6 + k * 4); }
    auto m = [](int a, int b) { return (int32_t)(uint32_t)(uint64_t)((int64_t)a * b); };
    return m(z[1] - z[0], px - x[0]) >= m(x[1] - x[0], pz - z[0]) && m(x[3] - x[0], pz - z[0]) >= m(z[3] - z[0], px - x[0]) &&
           m(x[1] - x[2], pz - z[2]) >= m(z[1] - z[2], px - x[2]) && m(z[3] - z[2], px - x[2]) >= m(x[3] - x[2], pz - z[2]);
}

bool zone_flat(const uint8_t* p) {   // no area: drawn as nothing, said by no tooltip (the game's test still holds it)
    double a = 0;
    for (int k = 0; k < 4; k++) {
        const int e = (k + 1) % 4;
        a += (double)s16(p + 4 + k * 4) * s16(p + 6 + e * 4) - (double)s16(p + 4 + e * 4) * s16(p + 6 + k * 4);
    }
    return fabs(a) < 1;
}

// the record the game switches to with Regina at x, z on floor `level`, in camera phase `phase`, camera `cur` on (-1: none
// yet) - func_80026B14: the records in order, on her floor, not the camera on, the phase's bit set, her in the zone; the first
// one wins (type 0 picks a phase: no record of the disc has its phase bits). -1: the camera stays
int zone_pick(const Bytes& b, int x, int z, int level, int phase, int cur) {
    for (int i = 0; i < nrec(b); i++) {
        const uint8_t* p = rec(b, i);
        if (p[3] != level || p[2] == cur || (p[1] & (1 << phase) & 0xF) == 0 || p[0] == 0 || !in_zone(p, x, z)) continue;
        return i;
    }
    return -1;
}

int level_of(float y) { return std::clamp((int)lroundf(-y / 425.0f), 0, 255); }   // her floor byte: 425 mm a level

// 03.12.2026 (S100): the middle of a zone (its corners at p + 4: a camera record's, a door line's)
void zone_mid(const uint8_t* p, int& x, int& z) {
    int sx = 0, sz = 0;
    for (int k = 0; k < 4; k++) {
        sx += s16(p + 4 + k * 4);
        sz += s16(p + 6 + k * 4);
    }
    x = (int)lroundf(sx / 4.0f);
    z = (int)lroundf(sz / 4.0f);
}

// two door lines of one door: one floor, the middle of each in the other's zone - the story's ways of a door (its corners as they
// are or moved a little); a zone over the whole room holding a door's is not that door (the room's middle is not in the door's)
bool door_same(const ScriptAtom& a, const ScriptAtom& b) {
    if (a.b[22] != b.b[22]) return false;
    int ax, az, bx, bz;
    zone_mid(a.b.data(), ax, az);
    zone_mid(b.b.data(), bx, bz);
    return in_zone(a.b.data(), bx, bz) && in_zone(b.b.data(), ax, az);
}

// 11.11.2026 (S37o): the boxes of the Cameras view (settings.json, "ui": {"cams": {key: 1}} - off; on: the key goes): Zones
// ("zones_off"), (S37p) Model ("reg_marker": the marker instead of her model)
bool cams_off(const json& ui, const std::string& key) {
    return ui.is_object() && ui.contains("cams") && ui["cams"].is_object() && ui["cams"].value(key, 0) != 0;
}

void cams_off_put(json& ui, const std::string& key, bool off) {
    if (!ui.is_object()) ui = json::object();
    if (!ui.contains("cams") || !ui["cams"].is_object()) ui["cams"] = json::object();
    if (off) ui["cams"][key] = 1;
    else ui["cams"].erase(key);
    if (ui["cams"].empty()) ui.erase("cams");
}

bool zones_on(const json& ui) { return !cams_off(ui, "zones_off"); }
void zones_put(json& ui, bool on) { cams_off_put(ui, "zones_off", !on); }
bool model_on(const json& ui) { return !cams_off(ui, "reg_marker"); }
void model_put(json& ui, bool on) { cams_off_put(ui, "reg_marker", !on); }

// 11.11.2026 (S37p): Regina's model of CORE and her motions (its set with the most of them, in the game's order: 26 stand, 27
// walk, 28 run, 29 back; S37s: a turn on the spot is her stand - 15 and 16 are the ladder's)
bool regina_core(const FileContent* core, const ActorPart*& a, const MotionSet*& ms) {
    a = nullptr;
    ms = nullptr;
    if (!core) return false;
    for (const ActorPart& p : core->actors)
        if (p.kind == "regina" && p.model.bones.size() == 15 && !p.model.prims.empty()) {
            a = &p;
            break;
        }
    if (!a) return false;
    for (int si : a->motion_sets)
        if (si >= 0 && si < (int)core->motion_sets.size() && core->motion_sets[si].motions.size() > 29 &&
            (!ms || core->motion_sets[si].motions.size() > ms->motions.size()))
            ms = &core->motion_sets[si];
    return ms != nullptr;
}

// (S37p) a pose from a to b by w (0: a, 1: b), the angles by the shorter arc (as apply_pose, func_80066630)
FramePose pose_mix(const FramePose& a, const FramePose& b, float w) {
    FramePose f = b;
    if (a.ang.size() != b.ang.size()) return f;
    auto lerp = [&](int a0, int a1) { return (int16_t)lroundf(a0 + (a1 - a0) * w); };
    auto arc = [&](int a0, int a1) { return (int)lroundf(a0 + ((((a1 - a0) + 2048) & 4095) - 2048) * w) & 4095; };
    f.tx = lerp(a.tx, b.tx);
    f.ty = lerp(a.ty, b.ty);
    f.tz = lerp(a.tz, b.tz);
    f.ry = (int16_t)arc(a.ry, b.ry);
    for (size_t i = 0; i < f.ang.size(); i++) f.ang[i] = (uint16_t)arc(a.ang[i], b.ang[i]);
    return f;
}

// (S37p) a motion's pose at t (s, looped) as apply_pose: its keys by their holds (30 a second), the frames between blended
FramePose motion_pose(const Bytes& blk, const Motion& mo, int nb, float t) {
    if (mo.keys.empty()) return read_frame(blk, mo.data, nb);
    const float total = std::max(1, mo.ticks) / 30.0f;
    t = fmodf(t, total);
    if (t < 0) t += total;
    float acc = 0;
    size_t k = 0;
    for (; k < mo.keys.size(); k++) {
        const float d = mo.keys[k].hold / 30.0f;
        if (t < acc + d) break;
        acc += d;
    }
    if (k >= mo.keys.size()) k = mo.keys.size() - 1;
    const float frac = std::clamp((t - acc) / std::max(1e-4f, mo.keys[k].hold / 30.0f), 0.0f, 1.0f);
    const size_t k2 = (k + 1) % mo.keys.size();
    return pose_mix(read_frame(blk, mo.data + (uint32_t)mo.keys[k].frame * mo.fsize, nb),
                    read_frame(blk, mo.data + (uint32_t)mo.keys[k2].frame * mo.fsize, nb), frac);
}

// (S37q) a motion's pose at t (s) played once (func_80060B0C without its loop bit): its last frame held from its end on
FramePose motion_pose_once(const Bytes& blk, const Motion& mo, int nb, float t) {
    if (mo.keys.empty()) return read_frame(blk, mo.data, nb);
    float acc = 0;
    for (size_t k = 0; k + 1 < mo.keys.size(); k++) {
        const float d = mo.keys[k].hold / 30.0f;
        if (t < acc + d)
            return pose_mix(read_frame(blk, mo.data + (uint32_t)mo.keys[k].frame * mo.fsize, nb),
                            read_frame(blk, mo.data + (uint32_t)mo.keys[k + 1].frame * mo.fsize, nb),
                            std::clamp((t - acc) / std::max(1e-4f, d), 0.0f, 1.0f));
        acc += d;
    }
    return read_frame(blk, mo.data + (uint32_t)mo.keys.back().frame * mo.fsize, nb);
}

// (S37q) the motion record at a RAM address (+0 its keyframes, +4 its frame count, +8 its frame table) among a file's sets, of
// nb bones; mf - that file
bool motion_at(const FileContent* c, uint32_t addr, int nb, const FileContent*& mf, const MotionSet*& ms, const Motion*& mo) {
    addr &= 0x1FFFFFu;
    if (!c || !addr) return false;
    for (const MotionSet& s : c->motion_sets)
        for (const Motion& m : s.motions)
            if (((s.block_dest + m.hdr) & 0x1FFFFFu) == addr && (m.nbones ? m.nbones : s.nbones) == nb) {
                mf = c, ms = &s, mo = &m;
                return true;
            }
    return false;
}

// (S37q) a word at a RAM address of a file's blocks
bool ram_u32(const FileContent& c, uint32_t addr, uint32_t& v) {
    addr &= 0x1FFFFFu;
    for (const RamBlock& b : c.blocks) {
        const uint32_t d = b.dest & 0x1FFFFFu;
        if (addr >= d && addr + 4 <= d + b.data.size()) {
            memcpy(&v, b.data.data() + (addr - d), 4);
            return true;
        }
    }
    return false;
}

// (S37o) her walk: a wall of the collision (a box of the floor plan, on) of her floor `level`, `rad` wider (her body), that holds
// x1, z1 but not x0, z0 - a step from x0, z0 to there goes into it (out of one she stands in, she may)
bool wall_stops(const Collision& c, int level, float x0, float z0, float x1, float z1, float rad) {
    for (int r = 0; r < 17 && r < (int)c.walls.size(); r++)
        for (const WallRec& w : c.walls[r]) {
            if ((w.attr & 0x8000) || w.sx < 1 || w.sz < 1) continue;
            if (r > 0 ? r - 1 != level : (w.lvl_lo > level || (w.lvl_hi != 0 && level >= w.lvl_hi))) continue;   // (ui_coll.cpp)
            auto in = [&](float x, float z) { return x > w.x - rad && x < w.x + w.sx + rad && z > w.z - rad && z < w.z + w.sz + rad; };
            if (in(x1, z1) && !in(x0, z0)) return true;
        }
    return false;
}

// (S37o) the floor under x, z nearest her height near_y, within a step of 600 mm (floor_at of ui_edit.cpp, of these records);
// none there: y stays
bool walk_floor(const Collision& c, float x, float z, float near_y, float& y) {
    float best = 600.0f, h0 = 0;
    bool any = false;
    for (const auto& row : c.floors)
        for (const FloorRec& f : row) {
            if (!f.sx || !f.sz) continue;
            const float u = (x - f.x) / f.sx, v = (z - f.z) / f.sz;
            if (u < 0 || u > 1 || v < 0 || v > 1) continue;
            const float h = (1 - v) * ((1 - u) * f.h[0] + u * f.h[1]) + v * ((1 - u) * f.h[2] + u * f.h[3]);
            if (fabsf(h - near_y) <= best) { best = fabsf(h - near_y); h0 = h; any = true; }
        }
    if (any) y = h0;
    return any;
}

// what the view's lines are made of: the records, the picked camera, the one looked through (S37o: the zones on or off)
Bytes lines_key(const Bytes& b, int sel, int hide, bool zones) {
    Bytes k = b;
    for (int v : {sel, hide})
        for (int s = 0; s < 32; s += 8) k.push_back((uint8_t)((uint32_t)v >> s));
    k.push_back(zones ? 1 : 0);
    return k;
}

int hidden_view(const std::vector<CamView>& v, int looked) {   // the camera looked through: its eye is the view's own
    const CamView* w = looked >= 0 ? view_with(v, looked) : nullptr;
    return w ? w->first : -1;
}

float seg_dist(const ImVec2& p, const ImVec2& a, const ImVec2& b) {   // from a point to a segment on the screen (px)
    const float vx = b.x - a.x, vy = b.y - a.y, l2 = vx * vx + vy * vy;
    const float t = l2 > 0 ? std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / l2, 0.0f, 1.0f) : 0.0f;
    const float dx = a.x + vx * t - p.x, dy = a.y + vy * t - p.y;
    return sqrtf(dx * dx + dy * dy);
}

bool read_json(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}

// 08.11.2026 (S22c): the camera looked through, of these records (-1: none)
int looked_of(const Bytes& b, size_t ncams, int cam) { return nrec(b) == (int)ncams && cam >= 0 && cam < nrec(b) ? cam : -1; }

// an event shot's eye and target (the Script's 0x2E, 0x4C)
bool shot_pts(const ScriptAtom& a, float e[3], float t[3]) {
    bool ge = false, gt = false;
    for (const ScnPoint& p : scn_points(a)) {
        float* o = strcmp(p.name, "eye") == 0 ? e : strcmp(p.name, "target") == 0 ? t : nullptr;
        if (!o || p.at + 6 > (int)a.b.size()) continue;
        for (int k = 0; k < 3; k++) o[k] = (float)s16(&a.b[(size_t)p.at + k * 2]);
        (o == e ? ge : gt) = true;
    }
    return ge && gt;
}

}  // namespace

// 10.11.2026 (S37k, the player: "this is 506 as an example. You found three cameras here, but there are many more; many more
// views... why only three? ...you do not show all the cameras of the in-game views, and let look through them"): the game's
// camera handlers - the table at 0x80099228 by the record's type, run each frame with the record and Regina (r(n): the s16 at
// +n, R: her feet). Checked against the live eye and target of 65 quicksaves (types 1, 3, 4, 8, 9, 10, 17, 18, 31: within 2 mm)
int cam_kind(const uint8_t* p) {
    switch (p[0]) {
    case 0: return CAMK_NONE;                                           // no camera (the game's zone test skips it)
    case 1: case 34: case 35: return CAMK_FIXED;                        // the eye at +52, the target at +44
    case 3: return CAMK_FOLLOW;                                         // the eye at +44, looking at her
    case 4: case 31: return CAMK_TURN;                                  // turning about the point at +44 to look at her
    case 8: case 9: case 17: case 18: return CAMK_RAIL;                 // eye and target sliding after her
    case 26: case 36: return CAMK_RAIL;                                 // (S205) its eye along a line (ST201, ST202); the chase's, ahead of her (ST613)
    case 7: return CAMK_UNKNOWN;                                        // behind her back: no record of the disc is one
    default: return p[0] <= 36 ? CAMK_HOLD : CAMK_UNKNOWN;              // the view she came in with (10, 11, 19-21, 32, 33: moved
    }                                                                   // as she moves; the empty handlers: as it is)
}

// 15.12.2026 (S143): the run of a room's script places a moving room camera with them too (after Regina where the run has her) -
// moved into room_vm.cpp as they were (vm_cam_eval)
bool cam_eval(const uint8_t* p, const float R[3], float e[3], float t[3], int* end) { return vm_cam_eval(p, R, e, t, end); }

// a holding camera (0x80028038 and on): the view kept, the target and the eye moved by her step on these axes
void cam_hold_move(const uint8_t* p, const float d[3], float e[3], float t[3]) {
    int mt = 0, me = 0;   // bits x 1, y 2, z 4
    switch (p[0]) {
    case 10: mt = me = 6; break;
    case 11: mt = me = 3; break;
    case 19: mt = 7, me = 6; break;
    case 20: mt = 7, me = 3; break;
    case 32: case 34: mt = 6; break;   // (S205) 34 and 35 come on at their record's place, then hold as 32 and 33 (0x800289A0, 0x800289D4)
    case 33: case 35: mt = 3; break;
    default: break;   // 21 and the empty handlers: as it is
    }
    for (int k = 0; k < 3; k++) {
        if (mt & (1 << k)) t[k] += d[k];
        if (me & (1 << k)) e[k] += d[k];
    }
}

// 10.11.2026 (S37k): "Camera 4 (2)" - the n-th view of a camera number (as the Cameras editor, the Script view's events and its
// Camera shot block name them); kind: and what it does
std::string game_cam_name(const GameCam& v, bool kind) {
    std::string s = strfmt(T("Camera %d", "Камера %d"), v.num) + (v.dup > 1 ? strfmt(" (%d)", v.dup) : std::string());
    if (!kind) return s;
    switch (v.kind) {
    case CAMK_FOLLOW: s += T(" - follows Regina", " - следит за Региной"); break;
    case CAMK_TURN: s += T(" - turns after Regina", " - поворачивается за Региной"); break;
    case CAMK_RAIL: s += T(" - slides after Regina", " - едет за Региной"); break;
    case CAMK_HOLD: s += v.src >= 0 ? strfmt(T(" - keeps camera %d", " - держит вид камеры %d"), v.src) : std::string(T(" - keeps the view before it", " - держит прежний вид")); break;
    case CAMK_UNKNOWN: s += T(" - not decoded", " - не разобрана"); break;
    default: break;
    }
    return s;
}

std::string game_cam_tip(const GameCam& v) {
    switch (v.kind) {
    case CAMK_FOLLOW: return T("Its eye stays, it looks at Regina: shown with her at the middle of its zone (the mark).",
                               "Глаз на месте, смотрит на Регину: показана с ней в середине своей зоны (метка).");
    case CAMK_TURN: return T("It turns about a point to look at Regina: shown with her at the middle of its zone (the mark).",
                             "Поворачивается вокруг точки, глядя на Регину: показана с ней в середине своей зоны (метка).");
    case CAMK_RAIL: return T("It slides after Regina: shown with her at the middle of its zone (the mark).",
                             "Едет за Региной: показана с ней в середине своей зоны (метка).");
    case CAMK_HOLD:
        return v.src >= 0 ? strfmt(T("The game keeps the view she comes in with (some of these move it with her): here camera %d's,\n"
                                     "she coming from its zone; shown with her at the middle of this zone (the mark).",
                                     "Игра держит вид, с которым Регина вошла (некоторые сдвигают его вместе с ней): здесь вид\n"
                                     "камеры %d, она идёт из её зоны; показана с ней в середине этой зоны (метка)."), v.src)
                          : std::string(T("The game keeps the view she comes in with: no camera next to it to take it from.",
                                          "Игра держит вид, с которым Регина вошла: рядом нет камеры, чей вид взять."));
    case CAMK_UNKNOWN: return T("How this camera moves is not decoded yet: it cannot be looked through.",
                                "Как движется эта камера, ещё не разобрано: смотреть через неё нельзя.");
    default: return std::string();
    }
}

// every camera of the room as views: the records switching to the same camera with the same numbers - a fixed one wherever its
// zones are (as the page moves it), a moving one of the same kind on its floor where they touch; by number, the page's fixed ones
// first. A moving one with Regina at the middle of its zones on the floor there, a holding one with the view of the camera of
// the nearest zone, she coming in from it (the view's drop-down had it so, ui_view.cpp, until the Cameras page took it too)
const std::vector<GameCam>& App::game_cams(const FileContent& c, const Bytes* recs) {
    Bytes b;
    if (recs) b = *recs;
    else
        for (const CameraRec& r : cams_now(c)) b.insert(b.end(), r.raw, r.raw + kRec);
    Bytes key = b;
    const uintptr_t f = (uintptr_t)c.file;
    for (size_t s = 0; s < sizeof f; s++) key.push_back((uint8_t)(f >> (s * 8)));
    if (key == game_cams_key_) return game_cams_;
    game_cams_key_ = std::move(key);
    std::vector<GameCam>& views = game_cams_;
    views.clear();
    auto gap = [](const float* a, const float* q) {   // between two boxes (0: they touch)
        const float dx = std::max({0.0f, a[0] - q[2], q[0] - a[2]}), dz = std::max({0.0f, a[1] - q[3], q[1] - a[3]});
        return sqrtf(dx * dx + dz * dz);
    };
    for (int k = 0; k < nrec(b); k++) {
        const uint8_t* p = rec(b, k);
        const int kind = cam_kind(p);
        if (kind == CAMK_NONE) continue;
        float bx[4] = {1e9f, 1e9f, -1e9f, -1e9f};
        for (int i = 0; i < 4; i++) {
            const float zx = (float)s16(p + 4 + i * 4), zz = (float)s16(p + 6 + i * 4);
            bx[0] = std::min(bx[0], zx), bx[1] = std::min(bx[1], zz), bx[2] = std::max(bx[2], zx), bx[3] = std::max(bx[3], zz);
        }
        GameCam* in = nullptr;
        for (GameCam& v : views) {
            const uint8_t* q = rec(b, v.recs[0]);
            if (q[2] != p[2] || memcmp(q + 44, p + 44, 14) != 0) continue;
            if (kind == CAMK_FIXED ? v.kind == CAMK_FIXED : q[0] == p[0] && q[3] == p[3] && gap(v.b, bx) <= 64) {
                in = &v;
                break;
            }
        }
        if (in) {
            in->recs.push_back(k);
            in->b[0] = std::min(in->b[0], bx[0]), in->b[1] = std::min(in->b[1], bx[1]);
            in->b[2] = std::max(in->b[2], bx[2]), in->b[3] = std::max(in->b[3], bx[3]);
            continue;
        }
        GameCam v;
        v.recs.push_back(k);
        v.num = p[2], v.kind = kind, v.level = p[3], v.edit = fixed(p);
        memcpy(v.b, bx, sizeof bx);
        views.push_back(v);
    }
    for (GameCam& v : views) {   // Regina at the middle of its zones, on the floor there
        v.reg[0] = (v.b[0] + v.b[2]) / 2, v.reg[1] = -425.0f * v.level, v.reg[2] = (v.b[1] + v.b[3]) / 2;
        float o[3] = {v.reg[0], v.reg[1] - 600, v.reg[2]}, d[3] = {0, 1, 0}, h[3];
        if (floor_hit(c.room, o, d, h)) v.reg[1] = h[1];
        v.ok = cam_eval(rec(b, v.recs[0]), v.reg, v.eye, v.tgt);
    }
    for (GameCam& v : views) {   // a holding one: the camera of the nearest zone, where she comes in from it, then her step to the middle
        if (v.kind != CAMK_HOLD) continue;
        const GameCam* n = nullptr;
        float best = 1e9f;
        for (const GameCam& u : views)
            if (u.ok && u.kind != CAMK_HOLD && u.level == v.level && gap(u.b, v.b) < best) best = gap(u.b, v.b), n = &u;
        if (!n) continue;
        const float at[3] = {std::clamp((n->b[0] + n->b[2]) / 2, v.b[0], v.b[2]), v.reg[1], std::clamp((n->b[1] + n->b[3]) / 2, v.b[1], v.b[3])};
        if (!cam_eval(rec(b, n->recs[0]), at, v.eye, v.tgt)) continue;
        const float step[3] = {v.reg[0] - at[0], v.reg[1] - at[1], v.reg[2] - at[2]};
        cam_hold_move(rec(b, v.recs[0]), step, v.eye, v.tgt);
        v.ok = true;
        v.src = n->num;
        v.src_rec = n->recs[0];   // (S97) room_cam_at: the camera she comes in from
        memcpy(v.src_b, n->b, sizeof v.src_b);
    }
    std::stable_sort(views.begin(), views.end(), [](const GameCam& a, const GameCam& q) { return a.num != q.num ? a.num < q.num : a.edit > q.edit; });
    for (size_t i = 0; i < views.size(); i++)   // a camera with two views: the second one is "(2)" (the page's fixed ones first, as it names them)
        for (size_t k = 0; k < i; k++) views[i].dup += views[k].num == views[i].num;
    return views;
}

void App::game_cam_look(const GameCam& g) {
    if (!g.ok) return;
    look_game(g.eye, g.tgt);   // (S98) on Edit Mesh the left view's
    view_cam_ = g.recs[0];
    view_regina_ = false;
    view_cam_reg_on_ = g.kind != CAMK_FIXED;
    memcpy(view_cam_reg_, g.reg, sizeof view_cam_reg_);
    view_walk_ = false;   // (S37u) a camera picked: the keys start her at its spot again
}

// 02.12.2026 (S97, the player: "why not put it into Edit Mesh... to look at the cameras there too, the animated ones, as they
// track the character or follow it... play that too, and the same functions for them"): the camera of record r as the game runs
// it with Regina at R - a fixed one as it is, the following, turning and sliding ones after her, a holding one with the view of the
// camera she comes in from (its view's source in game_cams, where she comes in from that zone), moved by her step from there.
// R null: where its view of game_cams shows her (the middle of its zones on the floor; at - that spot)
bool App::room_cam_at(const FileContent& c, int r, const float* R, float e[3], float t[3], float* at, int* end) {
    const std::vector<CameraRec> cams = cams_now(c);
    if (r < 0 || r >= (int)cams.size()) return false;
    const uint8_t* p = cams[r].raw;
    const GameCam* v = nullptr;
    for (const GameCam& g : game_cams(c))
        if (std::find(g.recs.begin(), g.recs.end(), r) != g.recs.end()) {
            v = &g;
            break;
        }
    if (!R) {
        if (!v || !v->ok) return false;
        memcpy(e, v->eye, sizeof v->eye);
        memcpy(t, v->tgt, sizeof v->tgt);
        if (at) memcpy(at, v->reg, sizeof v->reg);
        return true;
    }
    if (at) memcpy(at, R, 3 * sizeof(float));
    if (cam_eval(p, R, e, t, end)) return true;
    if (cam_kind(p) != CAMK_HOLD || !v || v->src_rec < 0 || v->src_rec >= (int)cams.size()) return false;
    const float in[3] = {std::clamp((v->src_b[0] + v->src_b[2]) / 2, v->b[0], v->b[2]), R[1],
                         std::clamp((v->src_b[1] + v->src_b[3]) / 2, v->b[1], v->b[3])};
    if (!cam_eval(cams[v->src_rec].raw, in, e, t)) return false;
    const float step[3] = {R[0] - in[0], R[1] - in[1], R[2] - in[2]};
    cam_hold_move(p, step, e, t);
    return true;
}

// 02.12.2026 (S97): Play of Edit Mesh - Regina walks to and fro along the line of the view of record cam_play_rec_ (cam_play_line; a
// tenth in from its ends; 54 mm a game frame, as she walks), the view through its camera after her as the game runs it
// (room_cam_at): the cut in front of it, its cut shape and its Hide here go with it (disp_cut_live). Her place and model are the
// walk's (view_walk): the arrows or W A S D take her over from where she is. It stops with another camera, Page through, another
// page or room
// (the review) the line: the longest of the lines between the middles of the opposite sides of the zones of all the records of the
// view (they take the same camera: one kind, the same numbers at +44 - game_cams); false: none 200 mm long, too small to walk
bool App::cam_play_line(const FileContent& c, int r, float u0[2], float u1[2]) {
    const std::vector<CameraRec> cams = cams_now(c);
    if (r < 0 || r >= (int)cams.size()) return false;
    std::vector<int> recs{r};
    for (const GameCam& g : game_cams(c))
        if (std::find(g.recs.begin(), g.recs.end(), r) != g.recs.end()) {
            recs = g.recs;
            break;
        }
    float best = 0;
    for (int k : recs) {
        if (k < 0 || k >= (int)cams.size()) continue;
        const uint8_t* p = cams[k].raw;
        float q[4][2];   // its zone's corners in order
        for (int i = 0; i < 4; i++) q[i][0] = (float)s16(p + 4 + i * 4), q[i][1] = (float)s16(p + 6 + i * 4);
        for (int s = 0; s < 2; s++) {   // the middles of sides 0-1 and 2-3, then of 1-2 and 3-0
            const float m0[2] = {(q[s][0] + q[s + 1][0]) / 2, (q[s][1] + q[s + 1][1]) / 2};
            const float m1[2] = {(q[s + 2][0] + q[(s + 3) & 3][0]) / 2, (q[s + 2][1] + q[(s + 3) & 3][1]) / 2};
            const float len = hypotf(m1[0] - m0[0], m1[1] - m0[1]);
            if (len > best) best = len, u0[0] = m0[0], u0[1] = m0[1], u1[0] = m1[0], u1[1] = m1[1];
        }
    }
    return best >= 200;
}

void App::cam_play_set(Loaded& L, int r, bool on) {
    cam_play_ = on && r >= 0;
    if (!cam_play_) return;   // she stays where it left her
    ensure_edit(L);
    cam_play_rec_ = r;
    cam_play_f_ = L.c.file;
    cam_play_s_ = -1;   // from where she is
    cam_play_dir_ = 1;
    cams_reg_end_ = 0;
}

bool App::cam_play_step(Loaded& L, const FileContent& c) {
    const int r = cam_play_rec_;
    const std::vector<CameraRec> cams = cams_now(c);
    if (!cam_play_ || !c.is_room || cam_play_f_ != c.file || r < 0 || r >= (int)cams.size() || view_cam_ != r || scr_on_ || sel_.k != K_DISPLAY) {
        cam_play_ = false;
        return false;
    }
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) {   // a key of the walk: she is the keys' from here
        const bool wasd = !io.KeyCtrl && !io.KeyAlt && !ImGui::IsMouseDown(ImGuiMouseButton_Right);
        for (ImGuiKey k : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
            if (ImGui::IsKeyDown(k)) cam_play_ = false;
        if (wasd)
            for (ImGuiKey k : {ImGuiKey_W, ImGuiKey_A, ImGuiKey_S, ImGuiKey_D})
                if (ImGui::IsKeyDown(k)) cam_play_ = false;
        if (!cam_play_) return false;
    }
    const uint8_t* p = cams[r].raw;
    float u0[2], u1[2];
    if (!cam_play_line(c, r, u0, u1)) {   // its zones too small to walk (its button is off then)
        cam_play_ = false;
        return false;
    }
    const float len = hypotf(u1[0] - u0[0], u1[1] - u0[1]);
    const float ux = (u1[0] - u0[0]) / len, uz = (u1[1] - u0[1]) / len, lo = len * 0.1f, hi = len * 0.9f;
    const bool on = view_walk_ && cams_reg_f_ == c.file;   // walked here before: from her place (her height a step before)
    if (cam_play_s_ < 0) {   // from her spot along the line (walked, else the view's mark), else its middle
        const float* at = on ? cams_reg_ : view_cam_reg_on_ ? view_cam_reg_ : nullptr;
        cam_play_s_ = at ? (at[0] - u0[0]) * ux + (at[2] - u0[1]) * uz : len / 2;
    }
    cam_play_s_ += cam_play_dir_ * 54.0f * std::clamp(io.DeltaTime, 0.0f, 0.1f) * 30.0f;
    if (cam_play_s_ > hi) cam_play_s_ = 2 * hi - cam_play_s_, cam_play_dir_ = -1;
    if (cam_play_s_ < lo) cam_play_s_ = 2 * lo - cam_play_s_, cam_play_dir_ = 1;
    cam_play_s_ = std::clamp(cam_play_s_, lo, hi);
    float R[3] = {u0[0] + ux * cam_play_s_, on ? cams_reg_[1] : -425.0f * p[3], u0[1] + uz * cam_play_s_};
    float o[3] = {R[0], R[1] - 600, R[2]}, d[3] = {0, 1, 0}, h[3];
    if (floor_hit(c.room, o, d, h)) R[1] = h[1];
    float E[3], T[3];
    if (!room_cam_at(c, r, R, E, T, nullptr, &cams_reg_end_)) {
        cam_play_ = false;
        return false;
    }
    memcpy(cams_reg_last_, R, sizeof cams_reg_last_);   // (the review) the camera is hers here: the keys' first step moves it from here
    memcpy(cams_reg_, R, sizeof cams_reg_);
    cams_reg_yaw_ = atan2f(ux, uz) + (cam_play_dir_ < 0 ? 3.14159265f : 0.0f);
    cams_reg_f_ = c.file;
    cams_reg_rec_ = cams_reg_cam_rec_ = r;
    cams_reg_sub_ = p[2];
    memset(cams_reg_off_, 0, sizeof cams_reg_off_);
    cams_reg_put(E, T);
    cams_regina_look();
    cams_walk_go_ = 1;   // her model walks
    cams_walk_run_ = false;
    view_walk_ = true;
    return true;
}

void App::cams_load(Loaded& L) {
    RoomEdit& E = L.ed;
    const auto& rc = L.c.room.cameras;
    E.cams_orig.resize(rc.size() * kRec);
    for (size_t i = 0; i < rc.size(); i++) memcpy(&E.cams_orig[i * kRec], rc[i].raw, kRec);
    // a cameras.json (saved here or written by hand): its records as the build makes them
    auto lay = [&](const fs::path& p, Bytes& out) {
        std::error_code ec;
        if (p.empty() || !fs::is_regular_file(p, ec)) return true;
        json j;
        if (!read_json(p, j) || !j.is_object() || !j.count("cameras") || !j["cameras"].is_array()) return false;
        try {
            Bytes b;
            for (auto& x : j["cameras"]) {
                const Bytes r = camera_rec_from_json(x);
                b.insert(b.end(), r.begin(), r.end());
            }
            out = std::move(b);
        } catch (...) { return false; }   // not readable: the game's (Convert all says what is wrong with it)
        return true;
    };
    lay(room_under_file(*L.c.file, "cameras.json"), E.cams_orig);   // 13.12.2026 (S124): a game mode - the game's under it
    E.cams = E.cams_orig;
    E.bad[4].clear();
    if (!lay(room_mods_dir(*L.c.file) / "cameras.json", E.cams)) part_bad(E, 4, "cameras.json", std::string());   // the work folder's; (S182) told
}

bool App::cams_save(Loaded& L, const fs::path& dir) {
    RoomEdit& E = L.ed;
    if (E.cams == E.cams_orig) return remove_gone(dir / "cameras.json");   // as in the game: the file leaves mods
    std::vector<CameraRec> recs(E.cams.size() / kRec);
    for (size_t i = 0; i < recs.size(); i++) memcpy(recs[i].raw, &E.cams[i * kRec], kRec);
    return write_text(dir / "cameras.json", room_cameras_json(L.c.file->stem, recs).dump(1), WF_DISK);
}

std::vector<CameraRec> App::cams_now(const FileContent& c) {
    auto it = c.file ? cache_.find(c.file) : cache_.end();
    if (it == cache_.end() || !it->second->ed.loaded || it->second->ed.cams.size() != c.room.cameras.size() * kRec) return c.room.cameras;
    std::vector<CameraRec> v(c.room.cameras.size());
    for (size_t i = 0; i < v.size(); i++) memcpy(v[i].raw, &it->second->ed.cams[i * kRec], kRec);
    return v;
}

int App::cams_phase(Loaded& L) {
    if (states_fresh(L) <= 0) return 0;
    const RoomEdit& E = L.ed;
    return E.states.list[E.state_view >= 0 && E.state_view < (int)E.states.list.size() ? E.state_view : 0].phase;
}

void App::cams_lines(Loaded& L, std::vector<float>& out) {
    ensure_edit(L);
    const Bytes& b = L.ed.cams;
    const std::vector<CamView> views = cam_views(b);
    const int looked = nrec(b) == (int)L.c.room.cameras.size() && view_cam_ >= 0 && view_cam_ < nrec(b) ? view_cam_ : -1;
    const int hide = hidden_view(views, looked);
    auto rgb = [](int n, float k, float c[3]) {
        const ImU32 u = cam_col(n);
        for (int s = 0; s < 3; s++) c[s] = ((u >> (s * 8)) & 255) / 255.0f * k;
    };
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, const float c[3]) {
        out.insert(out.end(), {x0, y0, z0, c[0], c[1], c[2], x1, y1, z1, c[0], c[1], c[2]});
    };
    const bool zones = zones_on(set_.ui);   // 11.11.2026 (S37o): dimmer; none with the panel's Zones off
    for (int i = 0; i < nrec(b) && zones; i++) {   // the zones on their floor, in their camera's colour
        const uint8_t* p = rec(b, i);
        float c[3];
        rgb(p[2], fixed(p) ? 0.8f : 0.45f, c);
        const float y = -425.0f * p[3] - 12;
        for (int k = 0; k < 4; k++) {
            const int e = (k + 1) % 4;
            seg(s16(p + 4 + k * 4), y, s16(p + 6 + k * 4), s16(p + 4 + e * 4), y, s16(p + 6 + e * 4), c);
        }
    }
    for (const CamView& w : views) {   // eye - target, down to its floor, the 4:3 frame it sees 600 mm ahead (53.13 degrees across)
        if (w.first == hide) continue;
        const uint8_t* p = rec(b, w.first);
        float e[3], t[3], c[3];
        get3(p, 52, e);
        get3(p, 44, t);
        rgb(w.num, 0.85f, c);
        if (w.first == cams_sel_) for (float& v : c) v = 0.45f + 0.55f * v;   // the picked one lighter
        seg(e[0], e[1], e[2], t[0], t[1], t[2], c);
        seg(e[0], e[1], e[2], e[0], -425.0f * p[3], e[2], c);
        float f[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
        const float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        if (fl < 1) continue;
        for (float& v : f) v /= fl;
        float r[3] = {-f[2], 0, f[0]};
        const float rl = sqrtf(r[0] * r[0] + r[2] * r[2]);
        if (rl < 1e-4f) { r[0] = 1; r[2] = 0; }
        else { r[0] /= rl; r[2] /= rl; }
        const float u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
        const float D = 600, hw = D * 0.5f, hh = D * 0.375f;
        float q[4][3];
        for (int k = 0; k < 4; k++) {
            const float sx = (k == 0 || k == 3) ? -hw : hw, sy = k < 2 ? hh : -hh;
            for (int a = 0; a < 3; a++) q[k][a] = e[a] + f[a] * D + r[a] * sx + u[a] * sy;
        }
        for (int k = 0; k < 4; k++) {
            const int n = (k + 1) % 4;
            seg(e[0], e[1], e[2], q[k][0], q[k][1], q[k][2], c);
            seg(q[k][0], q[k][1], q[k][2], q[n][0], q[n][1], q[n][2], c);
        }
    }
    cams_lines_key_ = lines_key(b, cams_sel_, hide, zones);
}

// 08.11.2026 (S22c, PLAN_43 S7): the Room tab's Cameras - a row a view (its first record), as the page's list names it
void App::cams_rows(Loaded& L, std::vector<DzRow>& out) {
    out.clear();
    ensure_edit(L);
    for (const CamView& w : cam_views(L.ed.cams)) {
        DzRow r;
        r.atom = w.first;
        r.title = view_name(w);
        out.push_back(r);
    }
}

// the cameras in the view of the room's other pages (their eye on in the Room tab): the zones of the fixed cameras on their floor,
// each view's eye - target, down to its floor and a cross at the eye (not the one looked through), the Script's event shots
// (0x2E, 0x4C): eye - target and a cross at the eye; in col, the one under the mouse (or under the Room tab's row) in hcol
void App::cams_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& out) {
    ensure_edit(L);
    const Bytes& b = L.ed.cams;
    const std::vector<CamView> views = cam_views(b);
    const int hide = hidden_view(views, looked_of(b, L.c.room.cameras.size(), view_cam_));
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, const float* c) {
        out.insert(out.end(), {x0, y0, z0, c[0], c[1], c[2], x1, y1, z1, c[0], c[1], c[2]});
    };
    auto cross = [&](const float e[3], const float* c) {
        const float s = 200;
        seg(e[0] - s, e[1], e[2], e[0] + s, e[1], e[2], c);
        seg(e[0], e[1], e[2] - s, e[0], e[1], e[2] + s, c);
        seg(e[0], e[1] - s, e[2], e[0], e[1] + s, e[2], c);
    };
    for (int i = 0; i < nrec(b); i++) {
        const uint8_t* p = rec(b, i);
        const CamView* w = view_with(views, i);
        if (!w || zone_flat(p)) continue;
        const float* c = hov == w->first ? hcol : col;
        const float y = -425.0f * p[3] - 12;
        for (int k = 0; k < 4; k++) {
            const int e = (k + 1) % 4;
            seg(s16(p + 4 + k * 4), y, s16(p + 6 + k * 4), s16(p + 4 + e * 4), y, s16(p + 6 + e * 4), c);
        }
    }
    for (const CamView& w : views) {
        if (w.first == hide) continue;
        const uint8_t* p = rec(b, w.first);
        float e[3], t[3];
        get3(p, 52, e);
        get3(p, 44, t);
        const float* c = hov == w.first ? hcol : col;
        seg(e[0], e[1], e[2], t[0], t[1], t[2], c);
        seg(e[0], e[1], e[2], e[0], -425.0f * p[3], e[2], c);
        cross(e, c);
    }
    // (S22f) the event shots no longer: they are the keys of a scene's Timeline (Script), not cameras of the room
}

// the points a click picks them at: id (a view's first record, kRoomShot + a shot's atom), x, y, z - the eyes and the targets
void App::cams_mark_pts(Loaded& L, std::vector<float>& out) {
    out.clear();
    ensure_edit(L);
    const Bytes& b = L.ed.cams;
    const std::vector<CamView> views = cam_views(b);
    const int hide = hidden_view(views, looked_of(b, L.c.room.cameras.size(), view_cam_));
    auto put = [&](int id, const float g[3]) { out.insert(out.end(), {(float)id, g[0], g[1], g[2]}); };
    for (const CamView& w : views) {
        if (w.first == hide) continue;
        float e[3], t[3];
        get3(rec(b, w.first), 52, e);
        get3(rec(b, w.first), 44, t);
        put(w.first, e);
        put(w.first, t);
    }
}

// the zone of a fixed camera at the view's point (the records in order, on their floor): its view's first record
bool App::cams_zone_hit(Loaded& L, float mx, float my, int& view, std::vector<int>* all) {
    view = -1;
    if (all) all->clear();
    ensure_edit(L);
    const Bytes& b = L.ed.cams;
    const std::vector<CamView> views = cam_views(b);
    for (int i = 0; i < nrec(b); i++) {
        const uint8_t* p = rec(b, i);
        const CamView* w = view_with(views, i);
        float gx, gz;
        if (!w || zone_flat(p) || !v3d_.ground(mx, my, -425.0f * p[3] - 12, gx, gz) || !in_zone(p, (int)lroundf(gx), (int)lroundf(gz)))
            continue;
        if (view < 0) view = w->first;
        if (!all) return true;
        if (std::find(all->begin(), all->end(), w->first) == all->end()) all->push_back(w->first);   // (S22e) each view once
    }
    return view >= 0;
}

bool App::cams_mid(Loaded& L, int idx, float g[3]) {
    ensure_edit(L);
    if (idx >= kRoomShot) {
        const int a = idx - kRoomShot;
        float t[3];
        return a < (int)L.ed.scn_atoms.size() && shot_pts(L.ed.scn_atoms[a], g, t);
    }
    const Bytes& b = L.ed.cams;
    if (idx < 0 || idx >= nrec(b)) return false;
    const uint8_t* p = rec(b, idx);
    g[0] = g[2] = 0;
    for (int k = 0; k < 4; k++) {
        g[0] += s16(p + 4 + k * 4) / 4.0f;
        g[2] += s16(p + 6 + k * 4) / 4.0f;
    }
    g[1] = -425.0f * p[3] - 12;
    return true;
}

void App::cams_look(Loaded& L, int r) {
    if (r < 0 || r >= nrec(L.ed.cams)) return;
    float e[3], t[3];
    get3(rec(L.ed.cams, r), 52, e);
    get3(rec(L.ed.cams, r), 44, t);
    v3d_.look_from(e, t);
    view_cam_ = r;
    view_regina_ = view_cam_reg_on_ = false;
    view_walk_ = false;   // (S37u) as a camera picked from the list
}

// 29.12.2026 (S205): her camera there at once
void App::cams_reg_put(const float e[3], const float t[3]) {
    memcpy(cams_reg_cam_, e, 3 * sizeof(float));
    memcpy(cams_reg_cam_ + 3, t, 3 * sizeof(float));
    memcpy(cams_reg_to_, cams_reg_cam_, sizeof cams_reg_to_);
    cams_reg_cam_ok_ = true;
    cams_glide_.on = false;
}

// 29.12.2026 (S205): a camera comes on (func_80026B14) - its record p with the bit 0x40 (nullptr: she did not walk there): from where the camera
// is now, on its way over too, at that record's speeds; else it cuts. DCME_CAM_GLIDE=0: they all cut (checks)
void App::cams_glide_start(const uint8_t* p) {
    static const char* const off = std::getenv("DCME_CAM_GLIDE");
    CamGlide& g = cams_glide_;
    g.on = p && (p[1] & 0x40) && !(off && *off == '0');
    if (!g.on) return;
    for (int k = 0; k < 2; k++) {   // 0 its eye, 1 its target
        g.go[k] = true;
        g.spd[k] = p[37 - k];
        g.acc[k] = p[39 - k];
    }
    for (int k = 0; k < 6; k++) g.at[k] = cams_reg_cam_[k];
    g.part = g.gone = 0;
}

// (S205) each frame after her walk, whether she goes on or stands: the ticks of a camera on its way; between two of them as far as the
// next one's step has come. Its place may go on with her (a camera that follows her): the point that is there goes with it. Another
// camera picked, the ME camera, another room or page: none
void App::cams_glide_run(const FileContent& c) {
    CamGlide& g = cams_glide_;
    if (!g.on) return;
    const bool hers = cams_reg_f_ == c.file && !view_regina_ && view_cam_ == cams_reg_cam_rec_ && (sel_.k == K_CAMS ? cams_regina_ && !cams_reg_drag_ : view_walk_);
    if (!hers) {
        g.on = false;
        return;
    }
    double to[6];
    for (int k = 0; k < 6; k++) to[k] = cams_reg_to_[k];
    const float ticks = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f) * 30.0f;
    g.part += ticks;
    g.gone += ticks;
    for (; g.part >= 1; g.part -= 1)
        for (int k = 0; k < 2; k++)
            if (g.go[k] && vm_cam_glide(g.at + k * 3, to + k * 3, g.spd[k], g.acc[k])) g.go[k] = false;
    for (int k = 0; k < 2; k++) {
        double n[3] = {to[k * 3], to[k * 3 + 1], to[k * 3 + 2]};
        if (g.go[k]) {
            const double* a = g.at + k * 3;
            int s = g.spd[k];
            memcpy(n, a, sizeof n);
            vm_cam_glide(n, to + k * 3, s, g.acc[k]);
            for (int i = 0; i < 3; i++) n[i] = a[i] + (n[i] - a[i]) * g.part;
        }
        for (int i = 0; i < 3; i++) cams_reg_cam_[k * 3 + i] = (float)n[i];
    }
    g.on = g.go[0] || g.go[1];
    cams_regina_look();
}

// checks (S205): DCME_PROBE_CAM_GLIDE with --shot, a room's Edit Mesh - for each record of the room a place in its zone and the nearest one
// in the zone of a record of another camera with no wall between: she stands there, W takes her over; from the change on each frame the
// ticks gone, the left view's eye and target, their place by the record and her feet - <shot>.glide.txt (the game's own arithmetic over it:
// outside). The records that go over first, at most 24; the first of them stands as the camera changes, the next walks on, by turns
void App::cams_glide_probe(Loaded& L) {
    struct Way { int from = -1, to = -1; float a[3] = {0, 0, 0}, b[3] = {0, 0, 0}, d = 1e9f; };
    static std::vector<Way> ways;
    static std::string log;
    static size_t w = 0;
    static int at = 0, t = 0, was = -1;
    int& step = cams_glide_step_;
    if (step >= 100) return;
    if (step < 0) step = 0;
    ImGuiIO& io = ImGui::GetIO();
    auto say = [&](const std::string& s) { log += s + "\n"; };
    auto end = [&]() {
        say("END");
        write_text(u8path(shot_path + ".glide.txt"), log);
        io.AddKeyEvent(ImGuiKey_W, false);
        step = 100;
    };
    if (step == 0) {
        if (frame_no < 60 || sel_.k != K_DISPLAY || !cam_pane_ || !L.ed.loaded) {
            if (ImGui::GetTime() > 120) say("the room did not come"), end();
            return;
        }
        const Bytes& b = L.ed.cams;
        const int ph = cams_phase(L);
        Collision own;
        const Collision* cc = L.ed.coll.size() >= 272 && parse_collision(L.ed.coll, 0, 0, (uint32_t)L.ed.coll.size(), own) ? &own : nullptr;
        std::vector<std::array<float, 3>> spots;   // the floor in steps of 250 mm where a camera's zone is, and the record there
        std::vector<int> of;
        for (int r = 0; r < nrec(b); r++) {
            const uint8_t* p = rec(b, r);
            if (zone_flat(p) || p[0] == 0) continue;
            int lo[2] = {1 << 20, 1 << 20}, hi[2] = {-(1 << 20), -(1 << 20)};
            for (int k = 0; k < 4; k++)
                for (int q = 0; q < 2; q++) lo[q] = std::min(lo[q], (int)s16(p + 4 + k * 4 + q * 2)), hi[q] = std::max(hi[q], (int)s16(p + 4 + k * 4 + q * 2));
            for (int x = lo[0] + 125; x < hi[0]; x += 250)
                for (int z = lo[1] + 125; z < hi[1]; z += 250) {
                    float y = -425.0f * p[3];
                    if (cc && !walk_floor(*cc, (float)x, (float)z, y, y)) continue;
                    if (level_of(y) != p[3] || zone_pick(b, x, z, p[3], ph, -1) != r) continue;
                    spots.push_back({(float)x, y, (float)z});
                    of.push_back(r);
                }
        }
        for (int r = 0; r < nrec(b); r++) {
            Way v;
            for (size_t i = 0; i < spots.size(); i++) {
                const int num = rec(b, of[i])[2];
                if (num == rec(b, r)[2]) continue;
                for (size_t k = 0; k < spots.size(); k++) {
                    const float d = hypotf(spots[i][0] - spots[k][0], spots[i][2] - spots[k][2]);
                    if (d < 400 || d >= v.d || fabsf(spots[i][1] - spots[k][1]) > 60) continue;
                    if (zone_pick(b, (int)spots[k][0], (int)spots[k][2], level_of(spots[k][1]), ph, num) != r) continue;
                    if (cc && wall_stops(*cc, level_of(spots[i][1]), spots[i][0], spots[i][2], spots[k][0], spots[k][2], 200.0f)) continue;
                    v.from = of[i], v.to = r, v.d = d;
                    memcpy(v.a, spots[i].data(), sizeof v.a);
                    memcpy(v.b, spots[k].data(), sizeof v.b);
                }
            }
            if (v.to >= 0) ways.push_back(v);
            else say(strfmt("none %d type %d camera %d", r, rec(b, r)[0], rec(b, r)[2]));
        }
        std::stable_sort(ways.begin(), ways.end(), [&](const Way& x, const Way& y) { return (rec(b, x.to)[1] & 0x40) > (rec(b, y.to)[1] & 0x40); });
        if (ways.size() > 24) ways.resize(24);
        say(strfmt("room %s phase %d ways %d", L.c.file->stem.c_str(), ph, (int)ways.size()));
        w = 0;
        step = 1;
    }
    if (w >= ways.size()) {
        end();
        return;
    }
    const Way& v = ways[w];
    const uint8_t* p = rec(L.ed.cams, v.to);
    const float yaw = atan2f(v.b[0] - v.a[0], v.b[2] - v.a[2]);
    if (step == 1) {   // she stands in the zone she comes from
        const float put[4] = {v.a[0], v.a[1], v.a[2], yaw};
        door_walk_put(L, put, false);
        at = frame_no;
        step = 2;
    } else if (step == 2 && frame_no - at >= 3) {
        was = cams_reg_sub_;
        say(strfmt("way %d from %d (type %d camera %d) to %d (type %d camera %d flags %02X speeds %d %d %d %d) %s", (int)w, cams_reg_rec_,
                   rec(L.ed.cams, std::max(0, cams_reg_rec_))[0], was, v.to, p[0], p[2], p[1], p[36], p[37], p[38], p[39], w % 2 ? "walks on" : "stands"));
        say("before " + strfmt("%.3f %.3f %.3f %.3f %.3f %.3f", pane_cam_[0], pane_cam_[1], pane_cam_[2], pane_cam_[3], pane_cam_[4], pane_cam_[5]));
        io.AddKeyEvent(ImGuiKey_W, true);
        at = frame_no;
        t = 0;
        step = 3;
    } else if (step == 3 || step == 4) {
        cams_reg_yaw_ = atan2f(v.b[0] - cams_reg_[0], v.b[2] - cams_reg_[2]);
        if (step == 3 && cams_reg_sub_ != was) step = 4, at = frame_no;   // the camera changed in this frame
        if (step == 4) {
            t++;
            if (t == 1 && w % 2 == 0) io.AddKeyEvent(ImGuiKey_W, false);
            if (t == 1) say("from " + strfmt("%.3f %.3f %.3f %.3f %.3f %.3f", cams_glide_.at[0], cams_glide_.at[1], cams_glide_.at[2], cams_glide_.at[3], cams_glide_.at[4], cams_glide_.at[5]));
            say(strfmt("f %d rec %d on %d ticks %.4f at %.3f %.3f %.3f %.3f %.3f %.3f to %.3f %.3f %.3f %.3f %.3f %.3f her %.1f %.1f %.1f", t, cams_reg_cam_rec_, (int)cams_glide_.on,
                       cams_glide_.gone, pane_cam_[0], pane_cam_[1], pane_cam_[2], pane_cam_[3], pane_cam_[4], pane_cam_[5], cams_reg_to_[0], cams_reg_to_[1],
                       cams_reg_to_[2], cams_reg_to_[3], cams_reg_to_[4], cams_reg_to_[5], cams_reg_[0], cams_reg_[1], cams_reg_[2]));
            if ((p[1] & 0x40) && w < 4 && (t == 6 || t == 16 || t == 26)) snap_path = shot_path + strfmt(".w%d_%d.png", (int)w, t);
        }
        if ((step == 4 && !cams_glide_.on && t >= 12) || frame_no - at > 400) {
            if (step == 3) say("no change");
            io.AddKeyEvent(ImGuiKey_W, false);
            w++;
            step = 1;
        }
    }
}

void App::cams_regina_step(Loaded& L, bool apply, bool walk) {
    const Bytes& b = L.ed.cams;
    const int r = zone_pick(b, (int)lroundf(cams_reg_[0]), (int)lroundf(cams_reg_[2]), level_of(cams_reg_[1]), cams_phase(L), cams_reg_sub_);
    float d[3];   // her step since the last one
    for (int k = 0; k < 3; k++) d[k] = cams_reg_[k] - cams_reg_last_[k], cams_reg_last_[k] = cams_reg_[k];
    if (r >= 0) {   // (else: in no zone of another camera - the camera stays)
        cams_reg_rec_ = r;
        cams_reg_sub_ = rec(b, r)[2];
        cams_reg_end_ = 0;
        memset(cams_reg_off_, 0, sizeof cams_reg_off_);
    }
    if (cams_reg_rec_ < 0 || cams_reg_rec_ >= nrec(b)) return;
    // 10.11.2026 (S37k): the camera on as the game runs it at each step of hers - a fixed one as it is, the following, turning
    // and sliding ones after her, a holding one keeps the view she came in with (some move it with her); not decoded: as it is.
    // 11.11.2026 (S37o): kept apart from the view (cams_reg_cam_) - a drag runs it at each step under a still view, the view
    // goes through it when let go
    // 29.12.2026 (S205): that is where it goes to (cams_reg_to_); as it comes on it is there at once, or goes over (cams_glide_start)
    const uint8_t* p = rec(b, cams_reg_rec_);
    float e[3], t[3];
    const bool had = cams_reg_cam_ok_, at = cam_eval(p, cams_reg_, e, t, &cams_reg_end_);
    if (at) {
        if (r < 0 && (p[0] == 34 || p[0] == 35)) {   // on already: its target goes with her
            float none[3] = {0, 0, 0};
            cam_hold_move(p, d, none, cams_reg_off_);
        }
        for (int k = 0; k < 3; k++) cams_reg_to_[k] = e[k], cams_reg_to_[3 + k] = t[k] + cams_reg_off_[k];
    } else if (cam_kind(p) == CAMK_HOLD && had) cam_hold_move(p, d, cams_reg_to_, cams_reg_to_ + 3);
    if (at || (cam_kind(p) == CAMK_HOLD && had)) {
        cams_reg_cam_ok_ = true;
        cams_reg_cam_rec_ = cams_reg_rec_;
        if (r >= 0) cams_glide_start(walk && had ? p : nullptr);
        if (!cams_glide_.on) memcpy(cams_reg_cam_, cams_reg_to_, sizeof cams_reg_cam_);
    }
    if (apply) cams_regina_look();
}

void App::cams_regina_look() {
    if (!cams_reg_cam_ok_) return;
    look_game(cams_reg_cam_, cams_reg_cam_ + 3);   // (S98) on Edit Mesh the left view's
    view_cam_ = cams_reg_look_ = cams_reg_cam_rec_;
    view_regina_ = view_cam_reg_on_ = false;   // (her own mark is the Cameras view's)
}

void App::cams_regina_set(Loaded& L, bool on) {
    if (on == cams_regina_) return;
    cams_reg_drag_ = false;
    if (!on) {   // the Studio's view as it was before her
        cams_regina_ = false;
        if (cams_reg_look_ >= 0 && view_cam_ == cams_reg_look_) {
            v3d_.look_from(cams_free_, cams_free_ + 3);
            view_cam_ = -1;
        }
        cams_reg_look_ = -1;
        return;
    }
    v3d_.eye_mm(cams_free_);
    v3d_.target_mm(cams_free_ + 3);
    cams_regina_ = true;
    cams_reg_rec_ = cams_reg_sub_ = cams_reg_look_ = cams_reg_cam_rec_ = -1;
    cams_reg_cam_ok_ = false;
    const bool first = cams_reg_f_ != L.c.file;
    if (first) {   // first time in this room: the middle of the picked camera's zone (else the first camera's)
        cams_reg_f_ = L.c.file;
        const std::vector<CamView> views = cam_views(L.ed.cams);
        int r = views.empty() ? (nrec(L.ed.cams) ? 0 : -1) : views[0].first;
        for (const CamView& w : views)
            if (w.first == cams_sel_) r = w.first;
        cams_reg_[0] = cams_reg_[1] = cams_reg_[2] = 0;
        if (r >= 0) {
            const uint8_t* p = rec(L.ed.cams, r);
            for (int k = 0; k < 4; k++) { cams_reg_[0] += s16(p + 4 + k * 4) / 4.0f; cams_reg_[2] += s16(p + 6 + k * 4) / 4.0f; }
            cams_reg_[1] = -425.0f * p[3];
        }
        float o[3] = {cams_reg_[0], cams_reg_[1] - 600, cams_reg_[2]}, d[3] = {0, 1, 0}, p[3];
        if (floor_hit(L.c.room, o, d, p)) cams_reg_[1] = p[1];
    }
    memcpy(cams_reg_last_, cams_reg_, sizeof cams_reg_last_);
    cams_regina_step(L);
    if (first) {   // (S37o) facing away from the camera she is seen through (else the Studio's view): Up walks her into the picture
        const float* v = cams_reg_cam_ok_ ? cams_reg_cam_ : cams_free_;
        cams_reg_yaw_ = atan2f(v[3] - v[0], v[5] - v[2]);
    }
}

void App::cams_panel(Loaded& L) {
    RoomEdit& E = L.ed;
    edit_bar(L, 4, E.dirty_cams);
    const std::vector<CamView> views = cam_views(E.cams);
    // 10.11.2026 (S37k, the player: "why only three cameras? ...you do not show all the cameras of the in-game views, and let look
    // through them"): every camera of the room, as the view's drop-down has them - the fixed ones moved here, the rest read only
    const std::vector<GameCam> all = game_cams(L.c, &E.cams);
    auto of_rec = [&](int r) -> const GameCam* {
        for (const GameCam& g : all)
            if (std::find(g.recs.begin(), g.recs.end(), r) != g.recs.end()) return &g;
        return nullptr;
    };
    // 01.11.2026 (batch1, review): the hint line of the other editors, the rest under (?)
    // 08.11.2026 (S19, D5): the one hint line of every view (move_hint), the (?) in the same groups
    if (cams_regina_)   // 11.11.2026 (S37o): with Regina on - hers (the arrows, the drag)
        hint_line(T("Arrows or W A S D: walk (Shift: run). Drag her: put her down. Esc: the Studio's view",
                    "Стрелки или W A S D: ходьба (Shift: бег). Тяни её: перенести. Esc: вид студии"),
                  T("Arrows or W A S D: Up (W) forward, Down (S) back, Left and Right (A, D) turn - on the spot she turns standing;\n"
                    "Shift: run - as in the game, at its speeds. The right button held: W A S D fly the view, as everywhere.\n"
                    "The walls stop her, the floor takes her up and down, the view switches to the camera of each zone.\n\n"
                    "Drag her or click the floor: she goes there, the view stays still; let go - the view through her camera.\n"
                    "In a drag: Esc or right click - back.\n\n"
                    "Esc or the Regina box: the Studio's view.",
                    "Стрелки или W A S D: вверх (W) - вперёд, вниз (S) - назад, влево и вправо (A, D) - поворот, на месте - стоя;\n"
                    "Shift: бег - как в игре, с её скоростями. С зажатой правой кнопкой W A S D двигают вид, как везде.\n"
                    "Стены её останавливают, пол поднимает и опускает, вид переключается на камеру каждой зоны.\n\n"
                    "Тяни её или щёлкни по полу: она идёт туда, вид стоит; отпусти - вид через её камеру.\n"
                    "При перетаскивании: Esc или правый щелчок - назад.\n\n"
                    "Esc или галочка Регина: вид студии."));
    else
        hint_line(T(move_hint(true, false, nullptr, "cameras here").c_str(), "Тяни глаз или цель в виде; Shift: высота"),
                  T("Pick: click a camera's zone; Esc: none\n\n"
                    "Move: drag an eye (a dot) or a target (a ring) - at its height; Shift in a drag: height\n"
                    "In a drag: Ctrl - no step; Esc or right click - back; the step of the drags: the corner of the view\n\n"
                    "View: F looks at the picked camera; Look through: the view as the game shows it\n"
                    "From view (Ctrl+Shift+F): the camera takes the eye and target of the view\n\n"
                    "Right click: the cameras of the zone there, Look through, From view",
                    "Тяни глаз (точку) или цель (кольцо) в виде: сдвиг в их плоскости, с Shift: вверх и вниз.\n"
                    "При перетаскивании: Esc или правый щелчок - отмена. Шаг перетаскивания: в углу вида.\n"
                    "Щелчок по зоне камеры: выбрать эту камеру. F: показать выбранную камеру. Esc: снять выбор.\n"
                    "Смотреть через неё: вид, как в игре. По виду (Ctrl+Shift+F): камера берёт глаз и цель вида.\n"
                    "Правый щелчок в виде: камеры зоны там, Смотреть через неё, По виду."));
    // 11.11.2026 (S37o, the player: "these highlights... cannot be reset, they stop you seeing the room at all... make it less
    // noticeable, and give a way to turn it off at all"): the zones fainter, and off by this box (kept in settings.json)
    bool zon = zones_on(set_.ui);
    if (checkbox(T("Zones###camzones", "Зоны###camzones"), &zon)) {
        zones_put(set_.ui, zon);
        save_settings();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The zones that switch the view to each camera, in its colour.\n"
                                  "Off: the room as it is; a click still picks the camera of the zone there.",
                                  "Зоны, переключающие вид на каждую камеру, - её цветом.\n"
                                  "Выключено: комната как есть; щелчок всё равно выбирает камеру зоны там."));
    ImGui::SameLine(0, ImGui::GetFontSize() * 1.5f);
    bool reg = cams_regina_;
    if (checkbox(T("Regina###camreg", "Регина###camreg"), &reg)) cams_regina_set(L, reg);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Regina in the room: the view goes through the camera of the zone she stands in, as in the game.\n"
                                  "Arrows or W A S D: walk (Shift: run). Drag: put her elsewhere.\n"
                                  "Esc or this box: the Studio's view.",
                                  "Регина в комнате: вид идёт через камеру зоны, где она стоит, как в игре.\n"
                                  "Стрелки или W A S D: ходьба (Shift: бег). Тяни: перенести.\n"
                                  "Esc или эта галочка: вид студии."));
    // 11.11.2026 (S37p, the player: "an option so that Regina's model shows instead of this marker... to turn it on and off"):
    // her model or the marker (kept in settings.json)
    if (cams_regina_) {
        ImGui::SameLine(0, ImGui::GetFontSize() * 1.5f);
        bool mdl = model_on(set_.ui);
        if (checkbox(T("Models###camregmodel", "Модели###camregmodel"), &mdl)) {   // (S65) "Models", as on the timelines: one switch
            model_put(set_.ui, mdl);
            save_settings();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Regina's model where she stands, in the game's motions as she walks.\n"
                                      "Off: the marker (a post, a ring, an arrow).",
                                      "Модель Регины там, где она стоит, в движениях игры при ходьбе.\n"
                                      "Выключено: метка (столбик, кольцо, стрелка)."));
    }
    if (cams_regina_) {   // (S37o: her camera on a line of its own)
        const GameCam* g = cams_reg_rec_ >= 0 ? of_rec(cams_reg_rec_) : nullptr;
        if (!g) ImGui::TextDisabled("%s", T("in no zone", "ни в одной зоне"));
        else if (g->kind == CAMK_HOLD)   // (whichever view she came in with)
            ImGui::TextDisabled("%s", (game_cam_name(*g, false) + T(" - keeps the view she came in with", " - держит вид, с которым она вошла")).c_str());
        else ImGui::TextDisabled("%s", game_cam_name(*g, true).c_str());
    }
    ImGui::Separator();
    if (all.empty()) ImGui::TextDisabled("%s", T("No cameras in this room", "В этой комнате нет камер"));
    const float q = ImGui::GetFontSize() * 0.8f;
    for (const GameCam& g : all) {
        const CamView* wp = g.edit ? view_with(views, g.recs[0]) : nullptr;
        if (!wp || wp->first != g.recs[0]) {   // a moving one (or one not decoded): read only, a click looks through it
            ImGui::PushID(g.recs[0]);
            ImGui::ColorButton("##col", ImGui::ColorConvertU32ToFloat4(cam_col(g.num)), ImGuiColorEditFlags_NoTooltip, ImVec2(q, q));
            ImGui::SameLine();
            ImGui::BeginDisabled(!g.ok);
            if (ImGui::Selectable(game_cam_name(g, true).c_str(), std::find(g.recs.begin(), g.recs.end(), view_cam_) != g.recs.end()))
                game_cam_look(g);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                std::string t = game_cam_tip(g);
                if (!t.empty()) t += "\n";
                t += g.ok ? strfmt(T("Zones: %d. Click: look through it. Read only: the page moves the fixed cameras.",
                                     "Зон: %d. Щелчок: смотреть через неё. Только чтение: здесь двигаются неподвижные камеры."), (int)g.recs.size())
                          : strfmt(T("Zones: %d. Read only.", "Зон: %d. Только чтение."), (int)g.recs.size());
                ImGui::SetTooltip("%s", t.c_str());
            }
            if (cams_regina_ && of_rec(cams_reg_rec_) == &g) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", T("Regina", "Регина"));
            }
            ImGui::PopID();
            continue;
        }
        const CamView& w = *wp;
        ImGui::PushID(w.first);
        ImGui::ColorButton("##col", ImGui::ColorConvertU32ToFloat4(cam_col(w.num)), ImGuiColorEditFlags_NoTooltip, ImVec2(q, q));
        ImGui::SameLine();
        const bool picked = cams_sel_ == w.first;
        // 08.11.2026 (S22f, the player: "I pick other cameras, nothing changes in the viewport"): a click picks it and looks
        // through it (was: a double click)
        if (ImGui::Selectable(view_name(w).c_str(), picked)) {
            cams_sel_ = w.first;
            cams_look(L, w.first);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(T("Zones: %d. Click: look through it", "Зон: %d. Щелчок: смотреть через неё"), (int)w.recs.size());
        if (cams_regina_ && view_with(views, cams_reg_rec_) == &w) {   // 01.11.2026 (batch1, review): the camera of her zone
            ImGui::SameLine();
            ImGui::TextDisabled("%s", T("Regina", "Регина"));
        }
        if (picked) {
            ImGui::Indent();
            if (ImGui::SmallButton(T("Look through", "Смотреть через неё"))) cams_look(L, w.first);
            ImGui::SameLine();
            // 01.11.2026 (batch1, review: "no way to aim a camera by the view"): the view's eye and target into the camera, one step,
            // then through it
            if (ImGui::SmallButton(T("From view", "По виду"))) cams_from_view(L, w.first);   // (02.11.2026, F8: one way with the keys and the menu)
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("The camera's eye and target where the view has them now (Undo brings them back). Ctrl+Shift+F",
                                          "Глаз и цель камеры - как у вида сейчас (Undo вернёт). Ctrl+Shift+F"));
            if (units_probe_ > 0 && units_probe_ < 100) ImGui::SetNextItemOpen(true);   // 02.11.2026 (4.2.22): --units-probe types here
            if (ImGui::TreeNode(T("More###camnum", "Ещё###camnum"))) {
                const uint8_t* p = rec(E.cams, w.first);
                int e[3], t[3];
                for (int k = 0; k < 3; k++) { e[k] = s16(p + 52 + k * 2); t[k] = s16(p + 44 + k * 2); }
                // 02.11.2026 (4.2.22): the one position field - metres, up positive (the records stay the game's mm, Y down)
                if (pos_field(T("Eye###ce", "Глаз###ce"), e, "xyz")) set3(E.cams, w, 52, e);
                if (pos_field(T("Target###ct", "Цель###ct"), t, "xyz")) set3(E.cams, w, 44, t);
                std::string rs;
                for (int i : w.recs) rs += strfmt(" %d", i);
                ImGui::TextDisabled(T("Floor %d; records%s", "Этаж %d; записи%s"), rec(E.cams, w.first)[3], rs.c_str());
                ImGui::TreePop();
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
}

// 03.12.2026 (S99, the player on Edit Mesh in Modern: "I see nothing where I can, first, pick a camera from a list in this mode,
// and second, adjust it. All of it shows only if I switch to Cameras, then pick a camera, then switch to Edit Mesh... so that
// everything can be edited at once, with no extra steps and switches... just merge Cameras with Edit Mesh"): a room with mesh
// groups has its cameras on Edit Mesh - its Cameras page opens Edit Mesh with Cameras unfolded (select, layer_pick); the old page
// stays for the old checks only (cams_page_keep_)
bool App::cams_merged(const DiscFile* f) {
    if (!f || cams_page_keep_) return false;
    Loaded* L = load(f);
    return L && L->c.is_room && !L->c.room.groups.empty();
}

// the first record of the view of the fixed camera Edit Mesh's Original looks through (-1: Modern, a moving one, Page through)
int App::disp_cam_first(Loaded& L) {
    if (view_cam_ < 0 || scr_on_ || sel_.k != K_DISPLAY || sel_.f != L.c.file) return -1;
    ensure_edit(L);
    const std::vector<CamView> views = cam_views(L.ed.cams);
    const int looked = looked_of(L.ed.cams, L.c.room.cameras.size(), view_cam_);
    const CamView* w = looked >= 0 ? view_with(views, looked) : nullptr;
    return w ? w->first : -1;
}

// Edit Mesh's Cameras: every camera of the room in both modes (in Modern too); a click - Original through it (the view on the
// left), the studio's view on the right stays; the picked fixed one is moved right there (From view, its eye and target) and in the
// studio's view (disp_cam_handles); a moving one - Play, as the list of S97 had it. gviews: game_cams(L.c), copied
void App::disp_cams(Loaded& L, const std::vector<GameCam>& gviews) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const std::vector<CamView> views = cam_views(E.cams);
    disp_cams_rect_.clear();
    disp_cams_rows_ = 0;
    if (disp_cams_open_ && !pop_[kPopCat + kCatCams].on) ImGui::SetNextItemOpen(true);   // the Cameras page or a camera of the Room tab
    disp_cams_open_ = false;
    if (!cat_begin(kCatCams, strfmt("Cameras (%d)###dcams", (int)gviews.size()), ImGuiTreeNodeFlags_DefaultOpen)) {
        cat_end(kCatCams);
        return;
    }
    disp_cams_frame_ = frame_no;
    ImGui::BeginDisabled(scr_on_);   // Page through: the view on the left is the run's camera at the tick
    if (gviews.empty()) ImGui::TextDisabled("No cameras in this room");
    const ImGuiStyle& st = ImGui::GetStyle();
    const float q = ImGui::GetFontSize() * 0.8f;
    for (const GameCam& g : gviews) {
        const CamView* wp = g.edit ? view_with(views, g.recs[0]) : nullptr;
        const bool edit = wp && wp->first == g.recs[0];
        const bool here = view_cam_ >= 0 && std::find(g.recs.begin(), g.recs.end(), disp_shot_) != g.recs.end();
        ImGui::PushID(g.recs[0]);
        ImGui::ColorButton("##col", ImGui::ColorConvertU32ToFloat4(cam_col(g.num)), ImGuiColorEditFlags_NoTooltip, ImVec2(q, q));
        ImGui::SameLine();
        const bool can_play = here && !scr_on_ && g.ok && g.kind != CAMK_FIXED;
        const float play_w = can_play ? ImGui::CalcTextSize("Play").x + st.FramePadding.x * 2 + st.ItemSpacing.x : 0.0f;
        std::string name = game_cam_name(g, true);
        if (here && disp_rec_of(L, disp_shot_) != disp_shot_) name += strfmt(" (record %d)", disp_rec_of(L, disp_shot_));
        ImGui::BeginDisabled(!g.ok);
        const bool hit = ImGui::Selectable(strfmt("%s###dcrow", name.c_str()).c_str(), here, 0,
                                           ImVec2(std::max(40.0f, ImGui::GetContentRegionAvail().x - play_w), 0));
        ImGui::EndDisabled();
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        disp_cams_rect_[g.recs[0]] = {r0.x, r0.y, r1.x, r1.y};
        disp_cams_rows_++;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            // 03.12.2026 (S100): the walk through it and the doors (view_walk, door_walk_step)
            const char* walk = "Through it the arrows or W A S D walk Regina (Shift: run): a door's zone she steps into takes her\n"
                               "to the room it leads to; a door of several ways asks which one";
            std::string t;
            if (scr_on_) t = "In Page through the view on the left is the run's camera at the tick";
            else if (!g.ok) t = game_cam_tip(g);
            else if (g.kind != CAMK_FIXED)
                t = game_cam_tip(g) + "\nClick: look through it on the left, the studio's view on the right stays;\n"
                                      "the cut in front of it is its, and Where: Camera N of the Marks.\n" + walk;
            else
                t = strfmt("Click: look through it on the left, the studio's view on the right stays;\n"
                           "the cut in front of it is its, and Where: Camera N of the Marks. Zones: %d.\n%s\n",
                           (int)g.recs.size(), walk) +
                    (edit ? "Picked: move its eye (the dot) or target (the ring) in the studio's view (Shift: height),\n"
                            "From view or its numbers here"
                          : "Read only");
            if (!t.empty()) ImGui::SetTooltip("%s", t.c_str());
        }
        if (hit) {
            disp_shot_ = g.recs[0];
            disp_look(L, g.recs[0]);
            if (edit) {
                cams_sel_ = wp->first;   // (the Room tab's row of it lit)
                cams_room_f_ = L.c.file;
            }
        }
        if (can_play) {   // (S97) she walks through its zone, the camera after her
            ImGui::SameLine();
            float pl0[2], pl1[2];
            const bool walk = cam_play_line(L.c, disp_shot_, pl0, pl1);   // its zones long enough to walk
            const bool on = cam_play_ && cam_play_rec_ == disp_shot_;
            if (on) push_on_color();
            ImGui::BeginDisabled(!walk);
            if (ImGui::Button("Play###dcplay")) cam_play_set(L, disp_shot_, !on);
            ImGui::EndDisabled();
            if (on) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (walk)
                    ImGui::SetTooltip("Regina walks to and fro through its zone, the camera after her as in the game: the view on the\n"
                                      "left, the cut in front of it and its cut shape go with it. Click again to stop.\n"
                                      "The arrows or W A S D take her over");
                else
                    ImGui::SetTooltip("Its zone is too small to walk through");
            }
        }
        if (here && edit) {   // the picked fixed one: moved here and in the studio's view
            ImGui::Indent();
            // (the review) From view and the handles only while the camera's view is beside the studio's: a view too narrow for two
            // looks through the camera itself (its numbers move it, that view follows: ui_view.cpp one_look_key_)
            const bool two = cam_pane_ && pane_shown_;
            if (two) {
                if (ImGui::SmallButton("From view###dcfrom")) cams_from_view(L, wp->first);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("The camera's eye and target where the studio's view (on the right) has them now (Undo brings them back). Ctrl+Shift+F");
            }
            const uint8_t* p = rec(E.cams, wp->first);
            int e[3], t[3];
            for (int k = 0; k < 3; k++) {
                e[k] = s16(p + 52 + k * 2);
                t[k] = s16(p + 44 + k * 2);
            }
            if (pos_field("Eye###ce", e, "xyz")) set3(E.cams, *wp, 52, e);   // every record of its view
            if (pos_field("Target###ct", t, "xyz")) set3(E.cams, *wp, 44, t);
            ImGui::PushTextWrapPos(0);
            if (two) ImGui::TextDisabled("Drag its eye (the dot) or target (the ring) in the studio's view; Shift: height");
            else if (!cam_pane_) ImGui::TextDisabled("Widen the studio's view for the camera's view beside it, its handles and From view");
            ImGui::PopTextWrapPos();
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    ImGui::EndDisabled();
    bool zon = zones_on(set_.ui);   // the Cameras page's Zones (one switch, settings.json)
    if (checkbox("Zones###dcamzones", &zon)) {
        zones_put(set_.ui, zon);
        save_settings();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The picked camera's zones in the studio's view, in its colour:\nRegina standing in them, the game looks through it");
    cat_end(kCatCams);
}

// the zones of the camera Original looks through, in the studio's view (Zones on): a light fill and an outline in its colour
void App::disp_cam_zones(Loaded& L, float img_x, float img_y) {
    disp_cam_zone_n_ = 0;
    if (!zones_on(set_.ui) || view_cam_ < 0 || scr_on_) return;
    ensure_edit(L);
    const Bytes& b = L.ed.cams;
    const int looked = looked_of(b, L.c.room.cameras.size(), view_cam_);
    if (looked < 0) return;
    std::vector<int> recs{looked};
    for (const GameCam& g : game_cams(L.c))   // every record of its view
        if (std::find(g.recs.begin(), g.recs.end(), looked) != g.recs.end()) {
            recs = g.recs;
            break;
        }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i : recs) {
        if (i < 0 || i >= nrec(b)) continue;
        const uint8_t* p = rec(b, i);
        if (zone_flat(p)) continue;
        const float y = -425.0f * p[3] - 12;
        ImVec2 qd[4];
        bool ok = true;
        for (int k = 0; k < 4 && ok; k++) {
            float sx, sy;
            ok = v3d_.project((float)s16(p + 4 + k * 4), y, (float)s16(p + 6 + k * 4), sx, sy);
            qd[k] = ImVec2(img_x + sx, img_y + sy);
        }
        if (!ok) continue;
        dl->AddConvexPolyFilled(qd, 4, cam_col(p[2], 22));
        dl->AddPolyline(qd, 4, cam_col(p[2], 200), ImDrawFlags_Closed, 1.5f);
        disp_cam_zone_n_++;
    }
    disp_cam_zone_frame_ = frame_no;
}

// the picked fixed camera's eye (a dot) and target (a ring) as handles of Edit Mesh's tool in the studio's view: a press takes
// them (not a pick, a box or the view's turn), the drag starts at 3 px, Shift up and down, Esc or the right button back
void App::disp_cam_handles(Loaded& L, ManipSpec& spec) {
    const int cf = disp_cam_first(L);
    if (cf < 0) return;
    const uint8_t* p = rec(L.ed.cams, cf);
    for (int part = 0; part < 2; part++) {
        ManipHandle h;
        h.id = cf * 2 + part;
        get3(p, part ? 44 : 52, h.at);
        h.shape = part ? 2 : 1;
        h.col = IM_COL32(110, 230, 240, 255);   // its mark's colour (cam_mark)
        h.moves = 4;   // the plane of its height, the mouse's point plus the press's offset (as the Cameras page)
        h.snap = false;   // (the review) whole mm: Edit Mesh shows no Step to snap to
        h.r_px = 10;
        h.size = 7.0f;
        h.shift_up = true;
        spec.handles.push_back(h);
    }
    disp_cam_hand_frame_ = frame_no;
}

// a drag of one of them: every record of its view (as the Cameras page), one step named by the camera; Esc or the right button -
// the cameras as at the press
void App::disp_cam_drag(Loaded& L, const ManipOut& mo) {
    RoomEdit& E = L.ed;
    const std::vector<CamView> views = cam_views(E.cams);
    const CamView* w = mo.handle >= MH_EXTRA ? view_with(views, (mo.handle - MH_EXTRA) / 2) : nullptr;
    const int off = mo.handle >= MH_EXTRA && (mo.handle - MH_EXTRA) % 2 ? 44 : 52;
    if (mo.phase == MP_BEGIN) cams_back_ = E.cams;
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && w) {
        const int v[3] = {(int)lroundf(mo.at[0]), (int)lroundf(mo.at[1]), (int)lroundf(mo.at[2])};
        set3(E.cams, *w, off, v);
    }
    if (mo.phase == MP_CANCEL && !cams_back_.empty()) E.cams = cams_back_;
    if (mo.phase == MP_CANCEL && manip_.eats_rmb()) fly_used_ = true;   // the right press that cancelled opens no menu when let go
    if (mo.phase == MP_END && w) E.hist_next = strfmt(off == 44 ? "Move %s target" : "Move %s eye", view_name(*w).c_str());
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) cams_back_.clear();
}

// the tooltip of the camera's handle under the mouse, or of its drag (its place); "" - none of them
std::string App::disp_cam_tip(Loaded& L) {
    const int h = manip_.busy() ? manip_.handle() : manip_.hot();
    if (h < MH_EXTRA) return std::string();
    const std::vector<CamView> views = cam_views(L.ed.cams);
    const CamView* w = view_with(views, (h - MH_EXTRA) / 2);
    if (!w) return std::string();
    const bool tgt = (h - MH_EXTRA) % 2 != 0;
    if (manip_.busy()) {
        const uint8_t* p = rec(L.ed.cams, w->first);
        int v[3];
        for (int k = 0; k < 3; k++) v[k] = s16(p + (tgt ? 44 : 52) + k * 2);
        return view_name(*w) + (tgt ? ": target " : ": eye ") + pos_text(v, "xyz");
    }
    return view_name(*w) + (tgt ? ": its target" : ": its eye") + ". Drag: move it; Shift: height.\nIn a drag Esc or the right button: back";
}

// 02.11.2026 (4.2 batch1 F8, review: "no camera from view"): the view's eye and target into that camera (every record of its
// view), one step of the history, then the view through it - the button From view, Ctrl+Shift+F and the right button's item
bool App::cams_from_view(Loaded& L, int first) {
    RoomEdit& E = L.ed;
    const std::vector<CamView> views = cam_views(E.cams);
    const CamView* w = view_with(views, first);
    if (!w) return false;
    float e[3], t[3];
    v3d_.eye_mm(e);
    v3d_.target_mm(t);
    const int ei[3] = {(int)lroundf(e[0]), (int)lroundf(e[1]), (int)lroundf(e[2])};
    const int ti[3] = {(int)lroundf(t[0]), (int)lroundf(t[1]), (int)lroundf(t[2])};
    if (ei[0] == ti[0] && ei[1] == ti[1] && ei[2] == ti[2]) return false;   // it would be no fixed camera
    set3(E.cams, *w, 52, ei);
    set3(E.cams, *w, 44, ti);
    E.hist_next = strfmt(T("Camera %d from the view", "По виду: Камера %d"), w->num);   // 02.11.2026 (b2b fixes): a noun first in Russian
    if (sel_.k == K_DISPLAY)   // 03.12.2026 (S99): Edit Mesh's Original - through it on the left (its record kept), the studio's view stays
        disp_look(L, std::find(w->recs.begin(), w->recs.end(), view_cam_) != w->recs.end() ? view_cam_ : w->first);
    else
        cams_look(L, w->first);
    return true;
}

// 02.11.2026 (4.2 batch1 F8): the right button's camera items in the view - the cameras whose zones hold the point (picked by
// a click there too), then for the picked one Look through and From view
void App::cams_menu(Loaded& L) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const std::vector<CamView> views = cam_views(E.cams);
    const int px = (int)lroundf(add_at_[0]), pz = (int)lroundf(add_at_[2]);
    std::vector<const CamView*> here;
    for (int i = 0; i < nrec(E.cams); i++) {
        const uint8_t* p = rec(E.cams, i);
        const CamView* w = view_with(views, i);
        if (w && !zone_flat(p) && in_zone(p, px, pz) && std::find(here.begin(), here.end(), w) == here.end()) here.push_back(w);
    }
    for (const CamView* w : here)
        if (ImGui::MenuItem(view_name(*w).c_str(), nullptr, cams_sel_ == w->first)) cams_sel_ = w->first;
    // 10.11.2026 (S37k): the moving cameras of the zone there - read only, looked through
    int moving = 0;
    for (const GameCam& g : std::vector<GameCam>(game_cams(L.c, &E.cams))) {
        bool in = false;
        for (int i : g.recs) in = in || (!zone_flat(rec(E.cams, i)) && in_zone(rec(E.cams, i), px, pz));
        if (g.edit || !in) continue;
        moving++;
        if (ImGui::MenuItem(strfmt(T("Look through %s###camg%d", "Смотреть через: %s###camg%d"), game_cam_name(g, true).c_str(), g.recs[0]).c_str(),
                            nullptr, false, g.ok))
            game_cam_look(g);
    }
    if (!here.empty() || moving) ImGui::Separator();
    const CamView* s = cams_sel_ >= 0 ? view_with(views, cams_sel_) : nullptr;
    const char* why = T("Pick a camera first: click its zone", "Сначала выбери камеру: щелчок по её зоне");
    if (ImGui::MenuItem(s ? strfmt(T("Look through %s###camlook", "Смотреть через: %s###camlook"), view_name(*s).c_str()).c_str()
                          : T("Look through###camlook", "Смотреть через неё###camlook"), nullptr, false, s != nullptr))
        cams_look(L, s->first);
    if (!s && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
    if (ImGui::MenuItem(s ? strfmt(T("%s from the view###camfv", "%s по виду###camfv"), view_name(*s).c_str()).c_str()
                          : T("Camera from the view###camfv", "Камера по виду###camfv"), "Ctrl+Shift+F", false, s != nullptr))
        cams_from_view(L, s->first);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", s ? T("Its eye and target where the view has them now", "Её глаз и цель - как у вида сейчас") : why);
    ImGui::Separator();
}

bool App::cams_viewport(const FileContent& c, bool hov, float x0, float y0, float vw, float vh) {
    Loaded* L = load(sel_.f);
    if (!L) return false;
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    ImGuiIO& io = ImGui::GetIO();
    cams_probes(*L);
    cams_keys_probe(*L, x0, y0, vw, vh);   // 02.11.2026 (4.2 batch1 F8): --cam-keys
    cams_walk_probe(*L, c, x0, y0, vw, vh);   // 11.11.2026 (S37o): --cams-walk
    const std::vector<CamView> views = cam_views(E.cams);
    const int looked = nrec(E.cams) == (int)c.room.cameras.size() && view_cam_ >= 0 && view_cam_ < nrec(E.cams) ? view_cam_ : -1;
    if (cams_sel_ >= 0 && !view_with(views, cams_sel_)) cams_sel_ = -1;
    if (cams_regina_ && cams_reg_f_ != c.file) cams_regina_ = cams_reg_drag_ = false;   // another room
    // the view left her camera (turned, moved, another camera picked, F): the Studio's view as it is now
    if (cams_regina_ && cams_reg_look_ >= 0 && view_cam_ != cams_reg_look_) {
        cams_regina_ = cams_reg_drag_ = false;
        cams_reg_look_ = -1;
    }
    // the camera looked through changed (a drag, its numbers, Undo): through it as it is now
    if (looked >= 0) {
        const uint8_t* p = rec(E.cams, looked);
        if (cams_look_idx_ == looked && memcmp(cams_look_key_, p + 44, 14) != 0) {
            float e[3], t[3];   // (S37k) as the game runs it: a moving one with her where she walks, else at its mark
            if (cam_eval(p, cams_regina_ && cams_reg_look_ == looked ? cams_reg_ : view_cam_reg_, e, t)) v3d_.look_from(e, t);
        }
        cams_look_idx_ = looked;
        memcpy(cams_look_key_, p + 44, 14);
    } else cams_look_idx_ = -1;
    const int hide = hidden_view(views, looked);
    const bool zones = zones_on(set_.ui);
    if (lines_key(E.cams, cams_sel_, hide, zones) != cams_lines_key_) {
        std::vector<float> lines;
        cams_lines(*L, lines);
        v3d_.set_lines(lines);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    const float mx = io.MousePos.x - x0, my = io.MousePos.y - y0;
    auto pr = [&](float gx, float gy, float gz, ImVec2& o) {
        float sx, sy;
        if (!v3d_.project(gx, gy, gz, sx, sy)) return false;
        o = ImVec2(x0 + sx, y0 + sy);
        return true;
    };
    const ImU32 dark = IM_COL32(10, 11, 14, 220);
    // the zones: a light fill in their camera's colour; under the mouse brighter, whose they are in the tooltip. 11.11.2026 (S37o,
    // the player: "they stop you seeing the room at all"): fainter, and none with the panel's Zones off (a click still picks the
    // camera of the zone there)
    std::string zone_tip;
    int zone_hov = -1;
    for (int i = 0; i < nrec(E.cams); i++) {
        const uint8_t* p = rec(E.cams, i);
        if (zone_flat(p)) continue;
        const float y = -425.0f * p[3] - 12;
        ImVec2 q[4];
        bool ok = true;
        for (int k = 0; k < 4 && ok; k++) ok = pr(s16(p + 4 + k * 4), y, s16(p + 6 + k * 4), q[k]);
        float gx, gz;
        const bool in = hov && v3d_.ground(mx, my, y, gx, gz) && in_zone(p, (int)lroundf(gx), (int)lroundf(gz));
        if (ok && zones) dl->AddConvexPolyFilled(q, 4, cam_col(p[2], in ? 52 : 16));
        if (!in) continue;
        if (zone_hov < 0) zone_hov = i;
        if (!zones) continue;
        const CamView* w = view_with(views, i);
        std::string nm = w ? view_name(*w) : strfmt(T("Camera %d (no view)", "Камера %d (без вида)"), p[2]);
        if (!w)   // (S37k) a moving one: its name and what it does
            for (const GameCam& g : game_cams(c, &E.cams))
                if (std::find(g.recs.begin(), g.recs.end(), i) != g.recs.end()) nm = game_cam_name(g, true);
        if (zone_tip.find(nm) == std::string::npos) zone_tip += (zone_tip.empty() ? "" : "\n") + nm;
    }
    // the handles: the eye a dot with the camera's number, the target a ring. 02.11.2026 (item 23, S1.3): on the common tool - a
    // press picks the camera and the drag starts at 3 px (F4); Shift up and down, read in the drag (it goes on from where the
    // point is); Esc or a right press puts it back, no step (F5); the one under the mouse yellow over a dark outline (F6)
    const ManipEnv env = manip_env(hov, x0, y0);
    ManipSpec spec;
    spec.pivot = false;
    spec.shift_up = true;
    std::vector<std::string> nums;   // the labels (reserved: their text stays put until drawn)
    nums.reserve(views.size());
    for (const CamView& w : views) {
        if (w.first == hide) continue;
        nums.push_back(strfmt("%d", w.num));
        for (int part = 0; part < 2; part++) {
            ManipHandle h;
            h.id = w.first * 2 + part;
            get3(rec(E.cams, w.first), part ? 44 : 52, h.at);
            h.shape = part ? 2 : 1;
            h.col = cam_col(w.num);
            h.moves = 4;   // the plane of its height, the mouse's point plus the press's offset (as before)
            h.r_px = 10;
            h.label = part ? nullptr : nums.back().c_str();
            h.size = w.first == cams_sel_ ? 7.0f : 5.5f;   // s1_fix (E6): the picked camera's dot and ring larger, as before S1.3
            spec.handles.push_back(h);
        }
    }
    if (!manip_.busy()) cams_back_.clear();   // s1_fix (E5): a drag's start only (a reset in a drag leaves none behind)
    const ManipOut mo = manip_.frame(env, spec, !cams_reg_drag_);
    const int mact = manip_.busy() ? manip_.handle() : manip_.hot();
    const int hh = mact >= MH_EXTRA ? (mact - MH_EXTRA) / 2 : -1, hpart = mact >= MH_EXTRA ? (mact - MH_EXTRA) % 2 : 0;
    const int probe_hot = manip_.hot() >= MH_EXTRA ? manip_.hot() - MH_EXTRA + 1 : 0;   // --manip-probe cam
    cams_drag_ = manip_.busy() ? hh : -1;
    cams_drag_part_ = hpart;
    if (cams_drag_ >= 0) cams_sel_ = cams_drag_;   // F4: the press picks it
    const CamView* dw = mo.handle >= MH_EXTRA ? view_with(views, (mo.handle - MH_EXTRA) / 2) : nullptr;
    const int doff = mo.handle >= MH_EXTRA && (mo.handle - MH_EXTRA) % 2 ? 44 : 52;
    if (mo.phase == MP_BEGIN) cams_back_ = E.cams;
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && dw) {
        const int v[3] = {(int)lroundf(mo.at[0]), (int)lroundf(mo.at[1]), (int)lroundf(mo.at[2])};
        set3(E.cams, *dw, doff, v);   // every record of the view
    }
    if (mo.phase == MP_CANCEL && !cams_back_.empty()) E.cams = cams_back_;
    if (mo.phase == MP_END && dw)   // F2: the step named by the camera
        E.hist_next = strfmt(doff == 44 ? T("Move %s target", "Сдвиг цели: %s") : T("Move %s eye", "Сдвиг глаза: %s"), view_name(*dw).c_str());
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) cams_back_.clear();
    if (manip_.eats_rmb()) fly_used_ = true;   // F5: the right press that cancelled opens no menu when let go
    // the picked camera: its eye and target larger (h.size above; s1_fix: no ring through its number)
    manip_.draw(dl, env, spec);
    // Regina: a post of her height, a ring at her feet (11.11.2026, S37p: or her model, the panel's Model)
    bool reg_hov = false;
    if (cams_regina_) {
        const float x = cams_reg_[0], y = cams_reg_[1], z = cams_reg_[2];
        const bool mark = !cams_fig_shown_;   // (S37p) her model shown: no marker; its places still take the mouse
        const ImU32 col = IM_COL32(255, 255, 255, 255);
        ImVec2 ring[17], a, b;
        int n = 0;
        for (int k = 0; k <= 16 && pr(x + 300 * cosf(k * 0.3926991f), y - 8, z + 300 * sinf(k * 0.3926991f), ring[k]); k++) n = k + 1;
        if (n == 17 && mark) { dl->AddPolyline(ring, n, dark, 0, 4.0f); dl->AddPolyline(ring, n, col, 0, 2.0f); }
        // 11.11.2026 (S37o): where she faces - the arrows walk her that way (an arrow out of her ring)
        const float fx = sinf(cams_reg_yaw_), fz = cosf(cams_reg_yaw_);
        ImVec2 f0, f1, w0, w1;
        if (mark && pr(x + 300 * fx, y - 8, z + 300 * fz, f0) && pr(x + 750 * fx, y - 8, z + 750 * fz, f1) &&
            pr(x + 580 * fx + 110 * fz, y - 8, z + 580 * fz - 110 * fx, w0) && pr(x + 580 * fx - 110 * fz, y - 8, z + 580 * fz + 110 * fx, w1)) {
            const ImVec2 head[3] = {w0, f1, w1};
            dl->AddLine(f0, f1, dark, 5.0f);
            dl->AddPolyline(head, 3, dark, 0, 5.0f);
            dl->AddLine(f0, f1, col, 3.0f);
            dl->AddPolyline(head, 3, col, 0, 3.0f);
        }
        if (pr(x, y, z, a) && pr(x, y - 1700, z, b)) {
            if (mark) {
                dl->AddLine(a, b, dark, 5.0f);
                dl->AddLine(a, b, col, 3.0f);
                dl->AddCircleFilled(b, 5.0f, col);
            }
            float tol = 8.0f;   // (S37p) her model takes the mouse as wide as her body (250 mm each side at her waist)
            ImVec2 m0, m1, m2;
            if (!mark && pr(x, y - 900, z, m0) && pr(x + 250, y - 900, z, m1) && pr(x, y - 900, z + 250, m2))
                tol = std::max({tol, std::hypot(m1.x - m0.x, m1.y - m0.y), std::hypot(m2.x - m0.x, m2.y - m0.y)});
            reg_hov = hov && hh < 0 && seg_dist(io.MousePos, a, b) < tol;
        }
        float gx, gz;
        if (!reg_hov && hov && hh < 0 && v3d_.ground(mx, my, y, gx, gz) && (gx - x) * (gx - x) + (gz - z) * (gz - z) < 350.0f * 350.0f)
            reg_hov = true;
    }
    bool took = manip_.holds() || mo.handle != MH_NONE;   // the press is the tool's (this frame's let go or cancel too)
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !manip_.holds()) {
        if (cams_regina_) {   // her mark taken, or put where the floor was clicked
            // 11.11.2026 (S37o, the player: "the drag works badly: it drifts from the mouse; at the switches between cameras it may
            // fly off to one side"): the view stays still while she is dragged, her mark where the mouse took it; the game's
            // camera rule follows her on the way, the view goes through the camera of her zone when let go
            if (cams_glide_.on) cams_reg_put(cams_reg_to_, cams_reg_to_ + 3);   // (S205) taken on a camera's way over: it is there
            memcpy(cams_reg_back_, cams_reg_, sizeof cams_reg_);
            memcpy(cams_reg_back_ + 3, cams_reg_cam_, sizeof cams_reg_cam_);
            cams_reg_back_i_[0] = cams_reg_rec_, cams_reg_back_i_[1] = cams_reg_sub_, cams_reg_back_i_[2] = cams_reg_cam_rec_;
            cams_reg_back_i_[3] = cams_reg_cam_ok_ ? 1 : 0;
            if (!reg_hov) {
                float o[3], d[3], p[3], gx, gz;
                if (v3d_.ray(mx, my, o, d) && floor_hit(c.room, o, d, p)) for (int k = 0; k < 3; k++) cams_reg_[k] = p[k];
                else if (v3d_.ground(mx, my, cams_reg_[1], gx, gz)) { cams_reg_[0] = gx; cams_reg_[2] = gz; }
                cams_regina_step(*L, false);
            }
            float gx, gz;   // her feet less the mouse's point on her floor: kept the whole drag
            cams_reg_grab_[0] = cams_reg_grab_[1] = 0;
            if (v3d_.ground(mx, my, cams_reg_[1], gx, gz)) cams_reg_grab_[0] = cams_reg_[0] - gx, cams_reg_grab_[1] = cams_reg_[2] - gz;
            cams_reg_drag_ = true;
            took = true;
        } else if (zone_hov >= 0 && !cyc_.again) {   // a zone clicked: its camera picked (a drag still turns the view; S22e: a
                                                     // click again on the spot - room_cycle's)
            if (const CamView* w = view_with(views, zone_hov)) {
                cams_sel_ = w->first;
                if (view_cam_ >= 0) cams_look(*L, w->first);   // (S22f) through a camera: the view goes through the zone's camera
            }
        }
    }
    if (cams_drag_ >= 0)   // the drag's value: where the point is now
        if (const CamView* w = view_with(views, cams_drag_)) {
            float g[3];
            get3(rec(E.cams, w->first), cams_drag_part_ ? 44 : 52, g);
            const int gi[3] = {(int)g[0], (int)g[1], (int)g[2]};   // 02.11.2026 (4.2.22): metres, up positive, as the field
            ImGui::SetTooltip("%s: %s %s", view_name(*w).c_str(), cams_drag_part_ ? T("target", "цель") : T("eye", "глаз"), pos_text(gi, "xyz").c_str());
        }
    bool esc_took = false;   // (S37o) the Esc that put her back does nothing else
    if (cams_reg_eat_) {   // (S37o) a drag put back: the press stays hers until let go (the view does not turn)
        took = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) cams_reg_eat_ = false;
    }
    if (cams_reg_drag_) {
        took = true;
        const bool rmb = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (!cams_regina_) cams_reg_drag_ = false;
        else if (rmb || (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {   // (S37o) back where she was
            memcpy(cams_reg_, cams_reg_back_, sizeof cams_reg_);
            memcpy(cams_reg_last_, cams_reg_back_, sizeof cams_reg_last_);
            cams_reg_put(cams_reg_back_ + 3, cams_reg_back_ + 6);
            cams_reg_rec_ = cams_reg_back_i_[0], cams_reg_sub_ = cams_reg_back_i_[1], cams_reg_cam_rec_ = cams_reg_back_i_[2];
            cams_reg_cam_ok_ = cams_reg_back_i_[3] != 0;
            cams_reg_drag_ = false;
            cams_reg_eat_ = ImGui::IsMouseDown(ImGuiMouseButton_Left);
            esc_took = true;
            if (rmb) fly_used_ = true;   // (the right press that put her back opens no menu when let go)
        } else {
            // (S37o) the mouse's point on her floor plus where it took her; on the way there in steps of 100 mm: onto the floor at
            // each (a step up to 600 mm, else the floor below), the game's camera rule at each - the view stays still
            float gx, gz;
            if ((io.MouseDelta.x != 0 || io.MouseDelta.y != 0) && v3d_.ground(mx, my, cams_reg_[1], gx, gz)) {
                const float sx = cams_reg_[0], sz = cams_reg_[2], dx = gx + cams_reg_grab_[0] - sx, dz = gz + cams_reg_grab_[1] - sz;
                const int n = std::clamp((int)ceilf(sqrtf(dx * dx + dz * dz) / 100.0f), 1, 500);
                for (int st = 1; st <= n; st++) {
                    cams_reg_[0] = sx + dx * st / n;
                    cams_reg_[2] = sz + dz * st / n;
                    float o[3] = {cams_reg_[0], cams_reg_[1] - 600, cams_reg_[2]}, d[3] = {0, 1, 0}, p[3];
                    if (floor_hit(c.room, o, d, p)) cams_reg_[1] = p[1];
                    cams_regina_step(*L, false);
                }
            }
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // let go: the view through the camera of her zone
                cams_reg_drag_ = false;
                cams_regina_look();
            } else {   // where the view goes when let go
                std::string nm = T("In no zone: the view stays", "Ни в одной зоне: вид не меняется");
                if (cams_reg_rec_ >= 0)
                    for (const GameCam& g : game_cams(c, &E.cams))
                        if (std::find(g.recs.begin(), g.recs.end(), cams_reg_rec_) != g.recs.end()) nm = game_cam_name(g, true);
                ImGui::SetTooltip("%s\n%s", nm.c_str(), T("Let go: the view through it. Esc or right click: back", "Отпусти: вид через неё. Esc или правый щелчок: назад"));
            }
        }
    }
    // 11.11.2026 (S37o, the player: "make moving on the arrows, besides the drag, to just walk over the room as in the original,
    // and the cameras will switch"): the arrows walk her
    cams_walk_go_ = cams_walk_turn_ = 0;   // (S37p) none this frame unless the arrows walk her
    cams_walk_run_ = false;
    if (cams_regina_ && !cams_reg_drag_ && !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) cams_regina_walk(*L, c);
    cams_glide_run(c);   // (S205) a camera on its way over
    // F5: the Esc that cancelled a drag does nothing else
    const bool esc_free = mo.phase != MP_CANCEL && !manip_.holds() && !esc_took && !cams_reg_drag_;
    if (cams_regina_ && esc_free && !io.WantTextInput && !popup_was_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        cams_regina_set(*L, false);
    // 01.11.2026 (batch1, review: Esc and the Edit menu's Pick none did nothing here): no camera picked; F - the picked camera's
    // eye and target in the view (not the whole room)
    else if (cams_sel_ >= 0 && esc_free) {
        const bool keys = (hov || panel_hov_) && !io.WantTextInput;
        if ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act_req_ == 'N') cams_sel_ = -1;
        // 02.11.2026 (4.2 batch1 F8): Ctrl+Shift+F - the picked camera from the view, as its button
        else if (keys && io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F, false)) cams_from_view(*L, cams_sel_);
        else if (keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            float e[3], t[3];
            get3(rec(E.cams, cams_sel_), 52, e);
            get3(rec(E.cams, cams_sel_), 44, t);
            const float dx = e[0] - t[0], dy = e[1] - t[1], dz = e[2] - t[2];
            v3d_.focus((e[0] + t[0]) / 2, (e[1] + t[1]) / 2, (e[2] + t[2]) / 2, std::max(1500.0f, 1.6f * sqrtf(dx * dx + dy * dy + dz * dz)));
            view_cam_ = -1;
            view_regina_ = false;
            focus_done_ = true;
        }
    }
    if (act_req_ == 'N') act_req_ = 0;
    if (hov && !manip_.holds() && !cams_reg_drag_) {
        if (hh >= 0) {
            const CamView* w = view_with(views, hh);
            if (w)
                ImGui::SetTooltip("%s: %s", view_name(*w).c_str(),
                                  hpart ? T("target. Drag: move; Shift: height", "цель. Тянуть: сдвиг; Shift: высота")
                                        : T("eye. Drag: move; Shift: height", "глаз. Тянуть: сдвиг; Shift: высота"));
        } else if (reg_hov) ImGui::SetTooltip("%s", T("Regina: drag her over the floor; the arrows or W A S D walk her", "Регина: тяни её по полу; стрелки или W A S D - ходьба"));
        else if (!zone_tip.empty()) ImGui::SetTooltip("%s", zone_tip.c_str());
    }
    if (manip_) {   // 02.11.2026 (S1.3): --manip-probe cam - the eyes and targets (record * 2 + 1, + 2), read only
        std::vector<std::array<float, 3>> pts;
        for (const ManipHandle& h : spec.handles) {
            float sx, sy;
            if (v3d_.project(h.at[0], h.at[1], h.at[2], sx, sy)) pts.push_back({(float)(h.id + 1), sx, sy});
        }
        manip_seen_own(hov, x0, y0, vw, vh, probe_hot, cams_drag_ >= 0 ? cams_drag_ * 2 + cams_drag_part_ + 1 : 0, pts, {}, nullptr);
    }
    cams_figure(*L);   // 11.11.2026 (S37p): her model where she stands (the panel's Model; else the marker), drawn the next frame
    dl->PopClipRect();
    return took;
}

// 11.11.2026 (S37o): the arrows walk Regina as the game's tank controls at its speeds (the dev's moverec: 54 mm a frame walking,
// 130 running, about 40 back; a turn of 64 of 4096 a frame standing, 32 on the move; 30 frames a second): Up forward (Shift:
// run), Down back, Left and Right turn her. The walls of her floor stop her (along one she slides), the floor takes her up and
// down (a step up to 600 mm; no floor there - her height stays) - the room's collision as edited; the game's camera rule at
// each step of 50 mm, the view through it - the cameras switch as she walks. true: an arrow held. (S37s, the player: "put the
// WASD keys on her too") W, S, A, D as Up, Down, Left, Right - not with Ctrl or Alt held (the Studio's keys) nor the right
// button (W A S D fly the view then)
bool App::cams_regina_walk(Loaded& L, const FileContent& c) {
    return regina_walk(L, c, nullptr, [&] { cams_regina_step(L, true, true); });
}

// 11.11.2026 (S37u): the walk above of her place cams_reg_ and way cams_reg_yaw_, for the Cameras page and the camera views of
// the other pages (view_walk): start - once a key is down, before she moves or turns; step - at each step of 50 mm
bool App::regina_walk(Loaded& L, const FileContent& c, const std::function<void()>& start, const std::function<void()>& step) {
    ImGuiIO& io = ImGui::GetIO();
    const ImGuiID id = ImGui::GetID("##camwalk");
    for (ImGuiKey k : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow}) ImGui::SetKeyOwner(k, id);   // not the focus's
    const bool wasd = !io.KeyCtrl && !io.KeyAlt && !ImGui::IsMouseDown(ImGuiMouseButton_Right);
    auto down = [&](ImGuiKey arrow, ImGuiKey letter) { return ImGui::IsKeyDown(arrow) || (wasd && ImGui::IsKeyDown(letter)); };
    const int go = (int)down(ImGuiKey_UpArrow, ImGuiKey_W) - (int)down(ImGuiKey_DownArrow, ImGuiKey_S);
    const int turn = (int)down(ImGuiKey_RightArrow, ImGuiKey_D) - (int)down(ImGuiKey_LeftArrow, ImGuiKey_A);
    cams_walk_go_ = go, cams_walk_turn_ = turn, cams_walk_run_ = io.KeyShift;   // 11.11.2026 (S37p): her model's motion
    if (!go && !turn) return false;
    if (start) start();
    const float frames = std::clamp(io.DeltaTime, 0.0f, 0.1f) * 30.0f;   // the game's frames of this one
    if (turn) cams_reg_yaw_ = remainderf(cams_reg_yaw_ + turn * (go ? 32.0f : 64.0f) * frames * (6.2831853f / 4096.0f), 6.2831853f);
    if (!go) return true;
    const float dist = (go > 0 ? (io.KeyShift ? 130.0f : 54.0f) : -40.0f) * frames;
    Collision own;
    const Collision* cc = L.ed.coll.size() >= 272 && parse_collision(L.ed.coll, 0, 0, (uint32_t)L.ed.coll.size(), own) ? &own
                          : c.room.coll.ok                                                                             ? &c.room.coll
                                                                                                                       : nullptr;
    const int n = std::max(1, (int)ceilf(fabsf(dist) / 50.0f));
    const float sx = sinf(cams_reg_yaw_) * dist / n, sz = cosf(cams_reg_yaw_) * dist / n;
    auto to = [&](float x, float z) {   // a step there: not into a wall; onto the floor there
        if (cc && wall_stops(*cc, level_of(cams_reg_[1]), cams_reg_[0], cams_reg_[2], x, z, 200.0f)) return false;
        if (cc) walk_floor(*cc, x, z, cams_reg_[1], cams_reg_[1]);
        cams_reg_[0] = x;
        cams_reg_[2] = z;
        return true;
    };
    for (int s = 0; s < n; s++) {
        const float x = cams_reg_[0], z = cams_reg_[2];
        if (!to(x + sx, z + sz) && !to(x + sx, z) && !to(x, z + sz)) break;   // along a wall, else she stops
        if (step) step();
    }
    return true;
}

// 11.11.2026 (S37u, the player: "Regina cannot be moved in the modes where I look through the cameras, and I would like to turn,
// walk and go between them"): through a camera of the game or the ME camera, on every page of the room's view but Cameras (its
// own walk there), the arrows and W A S D walk her as on Cameras (regina_walk). Through a camera of the game she starts at its
// spot of her (a moving one), else at the middle of its zone, facing into the picture; at each step the camera of her zone, as the
// game's rule (cams_regina_step) - the cameras switch as she goes. The ME camera follows her (look_as_regina), turning with her.
// Her place is the Cameras page's (cams_reg_), her model walks as there (cams_figure); a camera picked from the list starts her
// at its spot again
void App::view_walk(Loaded& L, const FileContent& c) {
    cams_walk_go_ = cams_walk_turn_ = 0;   // her model's motion: none unless the keys walk her
    cams_walk_run_ = false;
    if (view_cam_ < 0 && !view_regina_) {
        view_walk_ = false;
        cam_play_ = false;   // (S97)
        return;
    }
    if (cam_play_ && cam_play_step(L, c)) return;   // 02.12.2026 (S97): Play of Edit Mesh walks her (a key of the walk stops it)
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) || !L.c.is_room || !L.c.file) return;
    ensure_edit(L);
    const bool me = view_regina_;
    if (me) {   // the ME camera: she is where it shows her
        memcpy(cams_reg_, regina_at_, sizeof cams_reg_);
        cams_reg_yaw_ = regina_at_[3];
        cams_reg_f_ = L.c.file;
    }
    const Bytes& b = L.ed.cams;
    float prev[3];          // 03.12.2026 (S100): her place before each step - a door's zone stepped into takes her through it
    float hit[3] = {0, 0, 0};
    bool through = false;   // a door taken this frame: she stops at its step
    memcpy(prev, cams_reg_, sizeof prev);
    auto start = [&]() {
        if (me || (view_walk_ && cams_reg_f_ == L.c.file) || view_cam_ >= nrec(b)) return;   // on from where she is
        const uint8_t* p = rec(b, view_cam_);
        if (view_cam_reg_on_) memcpy(cams_reg_, view_cam_reg_, sizeof cams_reg_);
        else {   // the middle of its zone, as the Cameras page puts her the first time
            cams_reg_[0] = cams_reg_[2] = 0;
            for (int k = 0; k < 4; k++) {
                cams_reg_[0] += s16(p + 4 + k * 4) / 4.0f;
                cams_reg_[2] += s16(p + 6 + k * 4) / 4.0f;
            }
            cams_reg_[1] = -425.0f * p[3];
            float o[3] = {cams_reg_[0], cams_reg_[1] - 600, cams_reg_[2]}, d[3] = {0, 1, 0}, q[3];
            if (floor_hit(L.c.room, o, d, q)) cams_reg_[1] = q[1];
        }
        cams_reg_yaw_ = view_heading();   // into the picture: Up walks her away from the camera
        memcpy(cams_reg_last_, cams_reg_, sizeof cams_reg_last_);
        cams_reg_rec_ = view_cam_;
        cams_reg_sub_ = p[2];
        float e[3], t[3];
        game_view_eye(e, t);   // the view as it is: a holding camera goes on from it (S98: the left one)
        cams_reg_put(e, t);
        memset(cams_reg_off_, 0, sizeof cams_reg_off_);
        cams_reg_end_ = 0;
        cams_reg_cam_rec_ = cams_reg_look_ = view_cam_;
        cams_reg_f_ = L.c.file;
        memcpy(prev, cams_reg_, sizeof prev);   // (S100) she starts here
    };
    if (!regina_walk(L, c, start, [&] {
            if (through) return;
            if (!me) cams_regina_step(L, true, true);   // the camera of her zone, the view through it
            if (door_walk_step(L, prev, me)) {   // (S100) Edit Mesh: a door's zone stepped into
                through = true;
                memcpy(hit, cams_reg_, sizeof hit);
            }
            memcpy(prev, cams_reg_, sizeof prev);
        }))
        return;
    if (through) memcpy(cams_reg_, hit, sizeof hit);   // (her steps after it this frame not taken)
    view_walk_ = true;
    if (me) look_as_regina(cams_reg_[0], cams_reg_[1], cams_reg_[2], cams_reg_yaw_);   // the ME camera behind her, her way
}

// 03.12.2026 (S100): the door lines of the room (dz_rows) on the floor of p[1] with p in their zone, as the game tests a point in a
// zone (in_zone); a zone of no area none (the game's test holds every point in it: the disc has one, ST50F's, of four zero corners)
std::vector<int> App::door_lines_at(Loaded& L, const float p[3]) {
    std::vector<int> rows, out;
    if (!dz_rows(L, true, rows)) return out;
    const int lv = level_of(p[1]), x = (int)lroundf(p[0]), z = (int)lroundf(p[2]);
    for (int i : rows) {
        const ScriptAtom& a = L.ed.scn_atoms[(size_t)i];
        if (a.b[22] == lv && !zone_flat(a.b.data()) && in_zone(a.b.data(), x, z)) out.push_back(i);
    }
    return out;
}

// her step from prev to cams_reg_ (view_walk, Edit Mesh): the door lines she steps into - in their zone now, not before - but a line
// of a door she is at already (a line of it held her before: a step inside it); with the lines of their door (door_same) taken
// (door_walk_take). true: a door taken - gone (one way) or the choice (several)
bool App::door_walk_step(Loaded& L, const float prev[3], bool me) {
    if (sel_.k != K_DISPLAY || door_go_f_ || !door_ways_.empty()) return false;
    std::vector<int> rows;
    if (!dz_rows(L, true, rows) || rows.empty()) return false;
    const std::vector<ScriptAtom>& at = L.ed.scn_atoms;
    auto holds = [&](int i, const float* p) {
        const ScriptAtom& a = at[(size_t)i];
        return a.b[22] == level_of(p[1]) && !zone_flat(a.b.data()) && in_zone(a.b.data(), (int)lroundf(p[0]), (int)lroundf(p[2]));
    };
    std::vector<int> was, in;
    for (int i : rows)
        if (holds(i, prev)) was.push_back(i);
    for (int i : rows) {
        if (!holds(i, cams_reg_) || std::find(was.begin(), was.end(), i) != was.end()) continue;
        if (std::none_of(was.begin(), was.end(), [&](int j) { return door_same(at[(size_t)i], at[(size_t)j]); })) in.push_back(i);
    }
    if (in.empty()) return false;
    std::vector<int> door = in;   // and the lines of the same door: the story's other ways of it
    for (int j : rows)
        if (std::find(door.begin(), door.end(), j) == door.end() && !zone_flat(at[(size_t)j].b.data()) &&
            std::any_of(in.begin(), in.end(), [&](int i) { return door_same(at[(size_t)i], at[(size_t)j]); }))
            door.push_back(j);
    door_walk_take(L, door, me);
    return true;
}

// a door's lines: their ways (where to and the arrival) once each, in the script's order
std::vector<App::DoorWay> App::door_ways_of(Loaded& L, std::vector<int> door) {
    std::sort(door.begin(), door.end());
    std::vector<DoorWay> ways;
    for (int i : door) {
        const ScriptAtom& a = L.ed.scn_atoms[(size_t)i];
        DoorWay w;
        w.to = le16(&a.b[28]);
        w.zone = a.b[1];
        for (int k = 0; k < 4; k++) w.at[k] = s16(&a.b[30 + k * 2]);
        w.key = scn_key(a);
        if (std::none_of(ways.begin(), ways.end(), [&](const DoorWay& o) { return o.to == w.to && !memcmp(o.at, w.at, sizeof w.at); }))
            ways.push_back(w);
    }
    return ways;
}

// a door taken: one way - gone at once, several - the choice
void App::door_walk_take(Loaded& L, const std::vector<int>& door, bool me) {
    const std::vector<DoorWay> ways = door_ways_of(L, door);
    if (ways.empty()) return;
    if (ways.size() == 1) {
        door_walk_go(ways[0], me);
        return;
    }
    door_ways_ = ways;
    door_ways_f_ = L.c.file;
    door_ways_me_ = me;
    door_ways_open_ = true;
}

// a way taken: its room's Edit Mesh at the next frame's start (frame), she arrives there as its view is built (view_3d:
// door_walk_arrive); a room not on this disc or with no Edit Mesh (no mesh groups) - said on the panel, she stays
void App::door_walk_go(const DoorWay& w, bool me) {
    const DiscFile* f = room_file(w.to);
    const Loaded* LT = f ? load(f) : nullptr;
    if (!LT || !LT->c.is_room || LT->c.room.groups.empty()) {
        disp_msg_ = f ? strfmt("Door %d leads to %s: it has no Edit Mesh", w.zone, room_label(w.to).c_str())
                      : strfmt("Door %d leads to %s", w.zone, room_label(w.to).c_str());
        return;
    }
    door_go_ = w;
    door_go_f_ = f;
    door_go_me_ = me;
    door_go_sel_ = false;
}

// she at x y z facing at[3] (radians, the walk's way): the ME camera behind her (me), else the view through the camera of her zone as
// the game picks it there (cams_regina_step); in no camera's zone - the camera of the zone nearest to her (her floor's first), as its
// record has it if it neither follows her nor turns after her
void App::door_walk_put(Loaded& L, const float at[4], bool me) {
    ensure_edit(L);
    memcpy(cams_reg_, at, sizeof cams_reg_);
    cams_reg_yaw_ = remainderf(at[3], 6.2831853f);
    memcpy(cams_reg_last_, cams_reg_, sizeof cams_reg_last_);
    cams_reg_f_ = L.c.file;
    cam_play_ = false;
    scene_free_ = false;
    view_cam_reg_on_ = false;
    if (me) {
        look_as_regina(cams_reg_[0], cams_reg_[1], cams_reg_[2], cams_reg_yaw_);
        view_walk_ = true;
        return;
    }
    const Bytes& b = L.ed.cams;
    cams_reg_rec_ = cams_reg_sub_ = cams_reg_cam_rec_ = -1;
    cams_reg_cam_ok_ = false;
    cams_reg_end_ = 0;
    memset(cams_reg_off_, 0, sizeof cams_reg_off_);
    cams_regina_step(L, false);
    if (cams_reg_rec_ < 0) {
        const int lv = level_of(cams_reg_[1]);
        float best = 1e30f;
        int r = -1;
        for (int i = 0; i < nrec(b); i++) {
            const uint8_t* p = rec(b, i);
            if (p[0] == 0 || cam_kind(p) == CAMK_NONE || zone_flat(p)) continue;
            int mx, mz;
            zone_mid(p, mx, mz);
            const float d = hypotf(mx - cams_reg_[0], mz - cams_reg_[2]) + (p[3] == lv ? 0.0f : 1e7f);
            if (d < best) best = d, r = i;
        }
        if (r >= 0) {
            cams_reg_rec_ = r;
            cams_reg_sub_ = rec(b, r)[2];
            cams_regina_step(L, false);
        }
    }
    if (cams_reg_rec_ >= 0 && !cams_reg_cam_ok_) {   // one that keeps the view she comes in with: its record's
        float e[3], t[3];
        get3(rec(b, cams_reg_rec_), 52, e);
        get3(rec(b, cams_reg_rec_), 44, t);
        cams_reg_put(e, t);
        cams_reg_cam_rec_ = cams_reg_rec_;
    }
    cams_regina_look();
    view_walk_ = view_cam_ >= 0;
}

// the way taken (door_go_), its room's Edit Mesh built now: she at its arrival, facing as it says (the game's 4096 a turn)
void App::door_walk_arrive(Loaded& L) {
    const float at[4] = {(float)door_go_.at[0], (float)door_go_.at[1], (float)door_go_.at[2], door_go_.at[3] * (6.2831853f / 4096.0f)};
    door_walk_put(L, at, door_go_me_);
    door_came_ = door_go_;
    door_came_frame_ = frame_no;
    memcpy(door_came_at_, at, sizeof door_came_at_);
}

// the choice of a door of several ways (door_walk_take), over Edit Mesh's view: a button a way - its room (a room twice: where she
// arrives there too), 1 to 9 the same; Stay here or Esc - she stays where she is (out of the door and in again: the choice again).
// Gone with its room's Edit Mesh
void App::door_walk_ui() {
    const char* id = "Through the door###doorways";
    if (!door_ways_.empty() && (sel_.f != door_ways_f_ || sel_.k != K_DISPLAY)) {
        door_ways_.clear();
        door_ways_open_ = false;
    }
    if (door_ways_open_) {
        ImGui::OpenPopup(id);
        door_ways_open_ = false;
    }
    // (the review) another popup opened over it closes it (ImGui keeps one popup a level: the unsaved changes' one on a quit, say):
    // as Stay here - out of the door and in again gives the choice again (else no door of the room would take her any more)
    if (!door_ways_.empty() && !ImGui::IsPopupOpen(id)) door_ways_.clear();
    ImGui::SetNextWindowPos(ImVec2(door_mid_[0], door_mid_[1]), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    if (door_ways_.empty()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    door_ways_frame_ = frame_no;
    ImGui::Text("Door %d has %d ways. Where to take Regina?", door_ways_[0].zone, (int)door_ways_.size());
    std::vector<std::string> labs;
    float bw = ImGui::CalcTextSize("Stay here").x;
    for (size_t i = 0; i < door_ways_.size(); i++) {
        const DoorWay& w = door_ways_[i];
        std::string lab = room_label(w.to);
        if (std::count_if(door_ways_.begin(), door_ways_.end(), [&](const DoorWay& o) { return o.to == w.to; }) > 1)
            lab += ", arrives at " + pos_text(w.at, "xyz");
        if (i < 9) lab = strfmt("%d   ", (int)i + 1) + lab;
        bw = std::max(bw, ImGui::CalcTextSize(lab.c_str()).x);
        labs.push_back(lab);
    }
    bw += ImGui::GetStyle().FramePadding.x * 2;
    int pick = -1;
    for (size_t i = 0; i < door_ways_.size(); i++) {
        const DoorWay& w = door_ways_[i];
        if (ImGui::Button(strfmt("%s###way%d", labs[i].c_str(), (int)i).c_str(), ImVec2(bw, 0))) pick = (int)i;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Its line %s: she arrives at %s, facing %d of 4096", w.key.c_str(), pos_text(w.at, "xyz").c_str(), w.at[3]);
        if (i < 9 && (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_1 + (int)i), false) || ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_Keypad1 + (int)i), false)))
            pick = (int)i;
    }
    ImGui::Spacing();
    const bool stay = ImGui::Button("Stay here###waystay", ImVec2(bw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("She stays where she is (Esc). Out of the door and in again: this choice again");
    if (pick >= 0 || stay) {
        const DoorWay w = pick >= 0 ? door_ways_[(size_t)pick] : DoorWay();
        const bool me = door_ways_me_;
        door_ways_.clear();
        if (pick >= 0) door_walk_go(w, me);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// 03.12.2026 (S100): --doorwalk-probe <dir> (checks; --select ST10E --item display; its own copy of a RoomBake in <dir>): she at the
// arrival of the way back of a door of one way of this room (its line in the room it leads to), turned to the door, through the
// camera of her zone; W held - that room's Edit Mesh, she at the door's arrival, facing its way, the view through the camera of her
// zone, the walk on (doorwalk_1_arrived.png); W 0.4 s - she walks on there; turned back, W held - the door she came by, of two ways
// there: the choice, her walk stopped (doorwalk_2_choice.png); Esc - she stays in it; S - out of it, nothing; W - in again: the
// choice again; another popup opened over it - the choice gone, she stays (as Stay here); S out, W in - the choice again; 2 - the
// second way's room, she at its arrival (doorwalk_3_second.png); W 0.3 s - she walks on there; View as
// Regina (the ME camera) turned to a door of one way there, W held - its room's Edit Mesh, she at its arrival, the ME camera over
// her shoulder, the walk on (doorwalk_4_me_camera.png); W 0.3 s - she walks on there; doorwalk_probe.txt and the shots in <dir>
void App::dwalk_probe(Loaded& L) {
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(dwalk_probe_);
    auto line = [&](const std::string& s) { dwalk_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S100: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    static int step = 0, wait = 0, n = 0, came = -10;
    static float dt_sum = 0, P0[3] = {0, 0, 0};
    static bool out = false, outside = false;
    static DoorWay first, second, third;   // the way of the door of one way; the second way of the door of two; View as Regina's
    auto finish = [&]() {
        io.AddKeyEvent(ImGuiKey_W, false);
        io.AddKeyEvent(ImGuiKey_S, false);
        if (FILE* t = fopen(path_u8(dir / "doorwalk_probe.txt").c_str(), "w")) {
            fputs(dwalk_log_.c_str(), t);
            fclose(t);
        }
        dwalk_probe_n_ = -1000;
    };
    auto next = [&](int s, int w) {
        step = s;
        wait = w;
        n = 0;
        dt_sum = 0;
    };
    auto where = [&]() {
        return strfmt("%s at %.0f %.0f %.0f facing %.1f deg, record %d looked through", L.c.file->stem.c_str(), cams_reg_[0], cams_reg_[1],
                      cams_reg_[2], cams_reg_yaw_ * 57.29578f, view_cam_);
    };
    auto apart = [](float a, float b) { return fabsf(remainderf(a - b, 6.2831853f)) * 57.29578f; };   // degrees
    auto moved = [&]() { return hypotf(cams_reg_[0] - P0[0], cams_reg_[2] - P0[2]); };
    auto ways_text = [&]() {
        std::string s;
        for (size_t i = 0; i < door_ways_.size(); i++)
            s += strfmt("%s%d %s (line %s, at %s)", i ? "; " : "", (int)i + 1, room_label(door_ways_[i].to).c_str(), door_ways_[i].key.c_str(),
                        pos_text(door_ways_[i].at, "xyz").c_str());
        return s;
    };
    auto arrived = [&](const DoorWay& w, const char* what) {   // she put at w's arrival in its room, the view through her camera
        line(strfmt("%s: %s; its line %s says %s, facing %d of 4096", what, where().c_str(), w.key.c_str(), pos_text(w.at, "xyz").c_str(), w.at[3]));
        check(sel_.k == K_DISPLAY && L.c.file == room_file(w.to) && sel_.f == L.c.file, strfmt("%s: Edit Mesh of %s", what, room_label(w.to).c_str()));
        float d = 0;
        for (int k = 0; k < 3; k++) d += (cams_reg_[k] - w.at[k]) * (cams_reg_[k] - w.at[k]);
        check(sqrtf(d) < 1 && apart(cams_reg_yaw_, w.at[3] * (6.2831853f / 4096.0f)) < 0.5f && cams_reg_f_ == L.c.file,
              "she at its arrival, facing its way");
        const int zr = zone_pick(L.ed.cams, (int)lroundf(cams_reg_[0]), (int)lroundf(cams_reg_[2]), level_of(cams_reg_[1]), cams_phase(L), -1);
        check(view_cam_ >= 0 && (zr < 0 || view_cam_ == zr) && disp_mode_ == 0 && disp_shot_ == view_cam_ && view_walk_ && (!cam_pane_ || pane_cam_ok_),
              strfmt("Original through the camera of her zone (record %d; the game's pick there %d), the walk on", view_cam_, zr));
        check(door_ways_.empty() && !door_go_f_ && disp_msg_.empty(), "no choice, nothing said");
    };
    // a door of one way of this room, its room with Edit Mesh and a way back here: she at that way's arrival, out of every door's
    // zone, turned round - this door straight ahead of her (50 mm to 3 m)
    auto find_start = [&](float start[4], DoorWay& way) {
        const DiscFile* room0 = L.c.file;
        std::vector<int> rows;
        if (!dz_rows(L, true, rows)) return false;
        for (int i : rows) {
            const ScriptAtom& a = L.ed.scn_atoms[(size_t)i];
            if (zone_flat(a.b.data())) continue;
            std::vector<int> door{i};
            for (int j : rows)
                if (j != i && door_same(a, L.ed.scn_atoms[(size_t)j])) door.push_back(j);
            const std::vector<DoorWay> ways = door_ways_of(L, door);
            const DiscFile* f1 = ways.size() == 1 ? room_file(ways[0].to) : nullptr;
            Loaded* L1 = f1 && f1 != room0 ? load(f1) : nullptr;
            std::vector<int> rows1;
            if (!L1 || !L1->c.is_room || L1->c.room.groups.empty() || !dz_rows(*L1, true, rows1)) continue;
            for (int j : rows1) {   // the way back: its arrival here, out of every door's zone; ahead of her turned round - this door
                const ScriptAtom& b1 = L1->ed.scn_atoms[(size_t)j];
                if (room_file(le16(&b1.b[28])) != room0) continue;
                const float p[4] = {(float)s16(&b1.b[30]), (float)s16(&b1.b[32]), (float)s16(&b1.b[34]),
                                    remainderf(s16(&b1.b[36]) * (6.2831853f / 4096.0f) + 3.14159265f, 6.2831853f)};
                if (!door_lines_at(L, p).empty()) continue;
                bool ahead = false;
                for (int s = 50; s <= 3000 && !ahead; s += 50)
                    ahead = a.b[22] == level_of(p[1]) &&
                            in_zone(a.b.data(), (int)lroundf(p[0] + sinf(p[3]) * s), (int)lroundf(p[2] + cosf(p[3]) * s));
                if (!ahead) continue;
                memcpy(start, p, 4 * sizeof(float));
                way = ways[0];
                line(strfmt("the door of one way: line %s (door %d) -> %s; she starts at the arrival of its way back (line %s of %s), turned to it",
                            way.key.c_str(), way.zone, room_label(way.to).c_str(), scn_key(b1).c_str(), f1->stem.c_str()));
                return true;
            }
        }
        return false;
    };
    const int raw = ++dwalk_probe_n_;
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        ensure_edit(L);
        scr_on_ = false;
        line("the probe's own RoomBake: " + path_u8(bake_over_));
        float start[4] = {0, 0, 0, 0};
        if (!find_start(start, first)) {
            check(false, "a door of one way here, its room's way back ahead of it");
            finish();
            return;
        }
        door_walk_put(L, start, false);
        line("start: " + where());
        next(1, 12);
        return;
    }
    if (raw < 10) return;
    if (wait > 0) {
        wait--;
        return;
    }
    n++;
    dt_sum += io.DeltaTime;
    if (step == 1) {
        check(view_cam_ >= 0 && disp_mode_ == 0 && view_walk_, "she at the start, Original through the camera of her zone, the walk on");
        memcpy(P0, cams_reg_, sizeof P0);
        came = door_came_frame_;
        io.AddKeyEvent(ImGuiKey_W, true);
        next(2, 0);
        return;
    }
    if (step == 2) {   // W held into the door of one way
        if (!door_ways_.empty()) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(false, "a door of one way: no choice (" + ways_text() + ")");
            finish();
            return;
        }
        if (door_go_f_) {
            io.AddKeyEvent(ImGuiKey_W, false);
            line(strfmt("W held: she stepped into it after %.0f mm, %.2f s: %s", moved(), dt_sum, where().c_str()));
            next(3, 0);
            return;
        }
        if (dt_sum > 8 || n > 2000) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(false, strfmt("W held 8 s: into the door (%.0f mm walked, %s)", moved(), where().c_str()));
            finish();
        }
        return;
    }
    if (step == 3) {   // its room built, she there
        if (door_came_frame_ > came) next(4, 12);
        else if (n > 30) {
            check(false, "its room's Edit Mesh within 30 frames");
            finish();
        }
        return;
    }
    if (step == 4) {
        arrived(first, "through the door of one way");
        snap_path = path_u8(dir / "doorwalk_1_arrived.png");
        memcpy(P0, cams_reg_, sizeof P0);
        io.AddKeyEvent(ImGuiKey_W, true);
        next(5, 0);
        return;
    }
    if (step == 5) {   // W 0.4 s: she walks on there
        if (dt_sum < 0.4f && !door_go_f_ && door_ways_.empty()) return;
        io.AddKeyEvent(ImGuiKey_W, false);
        next(6, 3);
        return;
    }
    if (step == 6) {
        check(moved() > 100 && L.c.file == room_file(first.to) && door_ways_.empty() && !door_go_f_,
              strfmt("W 0.4 s: she walks on there (%.0f mm), no door", moved()));
        cams_reg_yaw_ = remainderf(cams_reg_yaw_ + 3.14159265f, 6.2831853f);   // back to the door she came by
        line("turned back: " + where());
        memcpy(P0, cams_reg_, sizeof P0);
        io.AddKeyEvent(ImGuiKey_W, true);
        next(7, 0);
        return;
    }
    if (step == 7) {   // W held into the door of two ways
        if (door_go_f_) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(false, strfmt("the door she came by: the choice, not one way (to %s)", room_label(door_go_.to).c_str()));
            finish();
            return;
        }
        if (!door_ways_.empty()) {
            line(strfmt("W held: she stepped into it after %.0f mm: %s; its ways: %s", moved(), where().c_str(), ways_text().c_str()));
            memcpy(P0, cams_reg_, sizeof P0);
            next(8, 8);   // (W held on)
            return;
        }
        if (dt_sum > 8 || n > 2000) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(false, strfmt("W held 8 s: into the door she came by (%.0f mm walked, %s)", moved(), where().c_str()));
            finish();
        }
        return;
    }
    if (step == 8) {
        check(door_ways_.size() == 2 && door_ways_frame_ >= frame_no - 2 && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup),
              strfmt("the choice of its %d ways over the view", (int)door_ways_.size()));
        check(moved() < 1 && L.c.file == room_file(first.to), strfmt("her walk stops while it is open, W held (%.1f mm)", moved()));
        if (door_ways_.size() >= 2) second = door_ways_[1];
        snap_path = path_u8(dir / "doorwalk_2_choice.png");
        io.AddKeyEvent(ImGuiKey_W, false);
        next(9, 2);
        return;
    }
    if (step == 9) {   // Esc: Stay here
        if (n == 1) io.AddKeyEvent(ImGuiKey_Escape, true);
        if (n == 2) io.AddKeyEvent(ImGuiKey_Escape, false);
        if (n < 6) return;
        check(door_ways_.empty() && !door_go_f_ && door_ways_frame_ < frame_no - 1 && L.c.file == room_file(first.to) && moved() < 1,
              "Esc: the choice gone, she stays where she is");
        check(!door_lines_at(L, cams_reg_).empty(), "she stays in the door's zone");
        memcpy(P0, cams_reg_, sizeof P0);
        out = false;
        io.AddKeyEvent(ImGuiKey_S, true);
        next(10, 0);
        return;
    }
    if (step == 10) {   // S: out of the door
        if (!door_ways_.empty() || door_go_f_) {
            io.AddKeyEvent(ImGuiKey_S, false);
            check(false, "S out of the door: nothing (" + ways_text() + ")");
            finish();
            return;
        }
        if (!out && door_lines_at(L, cams_reg_).empty()) {
            out = true;
            dt_sum = 0;
        }
        if (out && dt_sum > 0.25f) {
            io.AddKeyEvent(ImGuiKey_S, false);
            next(11, 3);
            return;
        }
        if (!out && (n > 2000 || dt_sum > 8)) {
            io.AddKeyEvent(ImGuiKey_S, false);
            check(false, "S 8 s: out of the door");
            finish();
        }
        return;
    }
    if (step == 11) {
        check(door_ways_.empty() && !door_go_f_ && door_lines_at(L, cams_reg_).empty() && L.c.file == room_file(first.to),
              strfmt("S: out of the door (%.0f mm back), nothing - out takes her nowhere", moved()));
        memcpy(P0, cams_reg_, sizeof P0);
        io.AddKeyEvent(ImGuiKey_W, true);
        next(12, 0);
        return;
    }
    if (step == 12) {   // W: in again
        if (door_go_f_ || !door_ways_.empty() || dt_sum > 8 || n > 2000) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(!door_go_f_ && door_ways_.size() == 2, "W into it again: the choice again (" + ways_text() + ")");
            if (door_ways_.size() != 2) {
                finish();
                return;
            }
            if (!outside) {   // (the review) first another popup over it
                memcpy(P0, cams_reg_, sizeof P0);
                next(30, 4);
                return;
            }
            came = door_came_frame_;
            next(13, 4);
        }
        return;
    }
    if (step == 30) {   // (the review) another popup opened over the choice (as the unsaved changes' one on a quit) closes it
        const char* other = "dwalk probe popup";
        if (n == 1) {
            check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && door_ways_.size() == 2, "the choice open again");
            ImGui::OpenPopup(other);
            if (ImGui::BeginPopup(other)) {
                ImGui::TextUnformatted("probe");
                ImGui::EndPopup();
            }
            return;
        }
        if (n == 2) {
            if (ImGui::BeginPopup(other)) {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            return;
        }
        if (n < 6) return;
        check(door_ways_.empty() && !door_go_f_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && moved() < 1 && L.c.file == room_file(first.to),
              "another popup over the choice, closed: the choice gone, she stays where she is (as Stay here)");
        outside = true;
        memcpy(P0, cams_reg_, sizeof P0);
        out = false;
        io.AddKeyEvent(ImGuiKey_S, true);
        next(10, 0);   // S out of the door, W in again: the choice again
        return;
    }
    if (step == 13) {   // 2: the second way
        if (n == 1) io.AddKeyEvent(ImGuiKey_2, true);
        if (n == 2) io.AddKeyEvent(ImGuiKey_2, false);
        if (door_came_frame_ > came) next(14, 12);
        else if (n > 40) {
            check(false, "2: the second way's room within 40 frames");
            finish();
        }
        return;
    }
    if (step == 14) {
        arrived(second, "2 in the choice: the second way");
        snap_path = path_u8(dir / "doorwalk_3_second.png");
        memcpy(P0, cams_reg_, sizeof P0);
        io.AddKeyEvent(ImGuiKey_W, true);
        next(15, 0);
        return;
    }
    if (step == 15) {   // W 0.3 s: she walks on there
        if (dt_sum < 0.3f && !door_go_f_ && door_ways_.empty()) return;
        io.AddKeyEvent(ImGuiKey_W, false);
        next(16, 3);
        return;
    }
    if (step == 16) {
        check(moved() > 60 && L.c.file == room_file(second.to) && door_ways_.empty() && !door_go_f_,
              strfmt("W 0.3 s: she walks on there (%.0f mm), no door", moved()));
        line("there: " + where());
        float start[4] = {0, 0, 0, 0};   // View as Regina (the ME camera) at a door of one way of this room
        if (!find_start(start, third)) {
            check(false, "View as Regina: a door of one way here, its room's way back ahead of it");
            finish();
            return;
        }
        look_as_regina(start[0], start[1], start[2], start[3]);
        next(17, 12);
        return;
    }
    if (step == 17) {
        check(view_regina_ && view_cam_ < 0 && disp_mode_ == 1, "View as Regina: the ME camera over her shoulder (Modern)");
        line("start: " + where());
        memcpy(P0, regina_at_, sizeof P0);
        came = door_came_frame_;
        io.AddKeyEvent(ImGuiKey_W, true);
        next(18, 0);
        return;
    }
    if (step == 18) {   // W held into the door of one way, the ME camera
        if (!door_ways_.empty() || door_go_f_ || dt_sum > 8 || n > 2000) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(door_ways_.empty() && door_go_f_, strfmt("View as Regina, W held: into the door of one way (%.0f mm walked, %s)", moved(), where().c_str()));
            if (!door_go_f_ || !door_ways_.empty()) {
                finish();
                return;
            }
            next(19, 0);
        }
        return;
    }
    if (step == 19) {
        if (door_came_frame_ > came) next(20, 12);
        else if (n > 30) {
            check(false, "View as Regina: its room's Edit Mesh within 30 frames");
            finish();
        }
        return;
    }
    if (step == 20) {
        line(strfmt("View as Regina through the door: %s; its line %s says %s, facing %d of 4096", where().c_str(), third.key.c_str(),
                    pos_text(third.at, "xyz").c_str(), third.at[3]));
        check(sel_.k == K_DISPLAY && L.c.file == room_file(third.to) && sel_.f == L.c.file, strfmt("View as Regina: Edit Mesh of %s", room_label(third.to).c_str()));
        float d = 0;
        for (int k = 0; k < 3; k++) d += (regina_at_[k] - third.at[k]) * (regina_at_[k] - third.at[k]);
        check(sqrtf(d) < 1 && apart(regina_at_[3], third.at[3] * (6.2831853f / 4096.0f)) < 0.5f, "she at its arrival, facing its way");
        check(view_regina_ && view_cam_ < 0 && disp_mode_ == 1 && view_walk_, "the ME camera over her shoulder there, the walk on");
        check(door_ways_.empty() && !door_go_f_ && disp_msg_.empty(), "no choice, nothing said");
        snap_path = path_u8(dir / "doorwalk_4_me_camera.png");
        memcpy(P0, regina_at_, sizeof P0);
        io.AddKeyEvent(ImGuiKey_W, true);
        next(21, 0);
        return;
    }
    if (step == 21) {   // W 0.3 s: she walks on there
        if (dt_sum < 0.3f && !door_go_f_ && door_ways_.empty()) return;
        io.AddKeyEvent(ImGuiKey_W, false);
        next(22, 3);
        return;
    }
    if (step == 22) {
        const float m = hypotf(regina_at_[0] - P0[0], regina_at_[2] - P0[2]);
        check(m > 60 && view_regina_ && L.c.file == room_file(third.to) && door_ways_.empty() && !door_go_f_,
              strfmt("View as Regina, W 0.3 s: she walks on there (%.0f mm), no door", m));
        line("end: " + where());
        finish();
    }
}

// 11.11.2026 (S37u): --poly-probe <dir> --item coll (checks; the room picked, ST10D): the view through the first camera of the list;
// W: she starts at its spot of her (a moving one) or the middle of its zone and walks into the picture (1_walk_start.png); W held
// toward the middle of another camera's zone (her way set at it each frame, as a player steers): the view goes through the camera
// of her zone (2_walk_switched.png); D: she turns on the spot, the camera stays; the ME camera at her: W - it goes with her
// (3_me_walk.png), A - it turns with her. true: done
bool App::view_walk_probe(Loaded& L, int n, const fs::path& dir, const std::function<void(const std::string&)>& line,
                          const std::function<void(bool, const std::string&)>& check) {
    static int stg = 0, at = 0, rec0 = -1, ti = 0, cam_a = -1, last_t = 0;
    static float st0[3] = {0, 0, 0}, yaw0 = 0, yaw_a = 0, e0[3] = {0, 0, 0}, r0[4] = {0, 0, 0, 0}, head_a = 0, near_d = 0;
    static std::vector<std::array<float, 3>> tg;   // the middles of the zones of other cameras she walks to
    ImGuiIO& io = ImGui::GetIO();
    const std::vector<GameCam> views = game_cams(L.c);
    auto cam_of = [&](int r) {   // the camera (of the list) a record is of
        for (size_t i = 0; i < views.size(); i++)
            if (std::find(views[i].recs.begin(), views[i].recs.end(), r) != views[i].recs.end()) return (int)i;
        return -1;
    };
    auto name_of = [&](int r) {
        const int i = cam_of(r);
        return i >= 0 ? game_cam_name(views[i], true) : strfmt("record %d", r);
    };
    auto flat = [](const float* a, const float* q) { return sqrtf((a[0] - q[0]) * (a[0] - q[0]) + (a[2] - q[2]) * (a[2] - q[2])); };
    auto deg = [](float r) { return r * 57.29578f; };
    auto next = [&](int s) {
        stg = s;
        at = n;
    };
    const int t = n - at;
    const Bytes& b = L.ed.cams;
    if (stg == 0) {   // the first camera of the list that looks
        int v = -1;
        for (size_t i = 0; i < views.size() && v < 0; i++)
            if (views[i].ok) v = (int)i;
        if (v < 0) {
            check(false, "a camera of the game to look through: none");
            return true;
        }
        game_cam_look(views[v]);
        line(strfmt("room %s: the view through %s (record %d, %s)", L.c.file->stem.c_str(), game_cam_name(views[v], true).c_str(), view_cam_,
                    view_cam_reg_on_ ? "a moving one: her spot shown" : "a fixed one"));
        next(1);
        return false;
    }
    if (stg == 1) {   // W: she starts there and walks into the picture
        if (t == 3) {
            if (view_cam_reg_on_) memcpy(st0, view_cam_reg_, sizeof st0);
            else if (view_cam_ >= 0 && view_cam_ < nrec(b)) {
                const uint8_t* p = rec(b, view_cam_);
                st0[0] = st0[2] = 0;
                for (int k = 0; k < 4; k++) {
                    st0[0] += s16(p + 4 + k * 4) / 4.0f;
                    st0[2] += s16(p + 6 + k * 4) / 4.0f;
                }
                st0[1] = -425.0f * p[3];
            }
            yaw0 = view_heading();
            check(!view_walk_, "before a key: not walked yet (the camera's own spot of her)");
            io.AddKeyEvent(ImGuiKey_W, true);
        }
        if (t == 13) io.AddKeyEvent(ImGuiKey_W, false);
        if (t == 17) {
            const float d = flat(cams_reg_, st0), dx = cams_reg_[0] - st0[0], dz = cams_reg_[2] - st0[2];
            const float along = d > 0 ? (dx * sinf(yaw0) + dz * cosf(yaw0)) / d : 0.0f;
            check(view_walk_ && cams_reg_f_ == L.c.file && d > 10 && d < 1500 && along > 0.95f,
                  strfmt("W in the camera's view: she started at %.0f %.0f %.0f and went %.0f mm into the picture (along the view's way %.2f)",
                         st0[0], st0[1], st0[2], d, along));
            line(strfmt("  her model: %s (motion %d)", cams_fig_shown_ ? "shown" : "the marker", cams_fig_m_));
            snap_path = path_u8(dir / "1_walk_start.png");
            // the middles of other cameras' zones, nearest first: where she walks to next
            rec0 = view_cam_;
            tg.clear();
            const int lv = level_of(cams_reg_[1]), ph = cams_phase(L);
            std::vector<std::pair<float, std::array<float, 3>>> all;
            for (int r = 0; r < nrec(b); r++) {
                const uint8_t* p = rec(b, r);
                float m[3] = {0, cams_reg_[1], 0};
                for (int k = 0; k < 4; k++) {
                    m[0] += s16(p + 4 + k * 4) / 4.0f;
                    m[2] += s16(p + 6 + k * 4) / 4.0f;
                }
                const int z = zone_pick(b, (int)lroundf(m[0]), (int)lroundf(m[2]), lv, ph, -1);
                if (z < 0 || cam_of(z) == cam_of(rec0) || cam_of(z) < 0) continue;
                all.push_back({flat(m, cams_reg_), {m[0], m[1], m[2]}});
            }
            std::sort(all.begin(), all.end(), [](const auto& a, const auto& q) { return a.first < q.first; });
            for (size_t i = 0; i < all.size() && i < 6; i++) tg.push_back(all[i].second);
            line(strfmt("  %d zone(s) of other cameras to walk to (the nearest %.0f mm away)", (int)tg.size(), all.empty() ? 0.0f : all[0].first));
            ti = 0;
            next(2);
        }
        return false;
    }
    if (stg == 2) {   // W held toward a zone of another camera, steered at it each frame, until the view's camera changes
        if (ti >= (int)tg.size()) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(false, strfmt("the cameras switch as she walks: she reached no zone of another camera (from %s)", name_of(rec0).c_str()));
            next(3);
            return false;
        }
        const float* g = tg[(size_t)ti].data();
        if (t == 1) {
            io.AddKeyEvent(ImGuiKey_W, true);
            near_d = flat(cams_reg_, g);
            last_t = t;
        }
        cams_reg_yaw_ = atan2f(g[0] - cams_reg_[0], g[2] - cams_reg_[2]);
        if (t > 2 && cam_of(view_cam_) != cam_of(rec0) && view_cam_ >= 0) {
            io.AddKeyEvent(ImGuiKey_W, false);
            check(view_walk_ && !view_regina_, strfmt("the cameras switch as she walks: from %s to %s, she at %.0f %.0f %.0f after %d frames",
                                                      name_of(rec0).c_str(), name_of(view_cam_).c_str(), cams_reg_[0], cams_reg_[1], cams_reg_[2], t));
            snap_path = path_u8(dir / "2_walk_switched.png");
            next(3);
            return false;
        }
        if (t - last_t >= 30) {   // no nearer in a second: a wall - the next zone
            const float d = flat(cams_reg_, g);
            if (d > near_d - 30.0f || t > 600) {
                line(strfmt("  zone %d: stopped %.0f mm from its middle (a wall), the next one", ti, d));
                ti++;
                at = n;   // its frame 1 the next one (W stays down)
                return false;
            }
            near_d = d;
            last_t = t;
        }
        return false;
    }
    if (stg == 3) {   // D: a turn on the spot, the camera stays
        if (t == 3) {
            yaw_a = cams_reg_yaw_;
            cam_a = view_cam_;
            io.AddKeyEvent(ImGuiKey_D, true);
        }
        if (t == 18) io.AddKeyEvent(ImGuiKey_D, false);
        if (t == 22) {
            const float dy = remainderf(cams_reg_yaw_ - yaw_a, 6.2831853f);
            check(dy > 0.05f && dy < 3.0f && view_cam_ == cam_a, strfmt("D: she turned %+.1f deg on the spot, the camera the same (%s)", deg(dy), name_of(view_cam_).c_str()));
            next(4);
        }
        return false;
    }
    if (stg == 4) {   // the ME camera: W - it goes with her; A - it turns with her
        if (t == 1) look_as_regina(cams_reg_[0], cams_reg_[1], cams_reg_[2], cams_reg_yaw_);
        if (t == 4) {
            v3d_.eye_mm(e0);
            memcpy(r0, regina_at_, sizeof r0);
            io.AddKeyEvent(ImGuiKey_W, true);
        }
        if (t == 24) io.AddKeyEvent(ImGuiKey_W, false);
        if (t == 28) {
            float e[3];
            v3d_.eye_mm(e);
            const float dh = flat(regina_at_, r0), de = flat(e, e0);
            check(view_regina_ && view_walk_ && dh > 30 && fabsf(de - dh) < 0.1f * dh + 20,
                  strfmt("the ME camera: W - she went %.0f mm, the camera %.0f mm with her", dh, de));
            snap_path = path_u8(dir / "3_me_walk.png");
        }
        if (t == 30) {
            yaw_a = regina_at_[3];
            head_a = view_heading();
            io.AddKeyEvent(ImGuiKey_A, true);
        }
        if (t == 45) io.AddKeyEvent(ImGuiKey_A, false);
        if (t == 49) {
            const float dy = remainderf(regina_at_[3] - yaw_a, 6.2831853f), dv = remainderf(view_heading() - head_a, 6.2831853f);
            check(view_regina_ && dy < -0.05f && fabsf(dv - dy) < 0.05f, strfmt("the ME camera: A - she turned %+.1f deg, the camera %+.1f deg with her", deg(dy), deg(dv)));
            line(strfmt("  her model: %s (motion %d)", cams_fig_shown_ ? "shown" : "the marker", cams_fig_m_));
            next(5);
        }
        return false;
    }
    if (t == 2) view_fit(L.c);
    return t >= 4;
}

// 11.11.2026 (S37p, the player: "add an option so that Regina's model shows, instead of this marker, in the walk, in the scene,
// to turn it on and off"): her model of CORE where she stands, turned her way (its +z her facing, as the room view turns an
// actor by its course), in the game's motion of what the arrows do - 26 standing (and while dragged, and in a turn on the spot:
// S37s, the player - 15 and 16 are the ladder's), 27 walking, 28 running (Shift), 29 back -
// 0.2 s from one to the next; lit by the view's own light, solid in front of the room, faint through it (View3D::set_figure)
bool App::cams_figure(Loaded& L) {
    // (S37u) on the other pages: walked by the keys in a camera's view (view_walk)
    const FileContent* core = (sel_.k == K_CAMS ? cams_regina_ : view_walk_) && cams_reg_f_ == L.c.file && model_on(set_.ui) ? side_content("CORE.DAT") : nullptr;
    const ActorPart* a = nullptr;
    const MotionSet* ms = nullptr;
    if (!regina_core(core, a, ms)) {   // (S37q: nothing added - the view's figure goes, fig_commit)
        cams_fig_shown_ = false;
        cams_fig_m_ = -1;
        return false;
    }
    const int m = cams_reg_drag_ ? 26
                  : cams_walk_go_ > 0 ? (cams_walk_run_ ? 28 : 27)
                  : cams_walk_go_ < 0 ? 29
                                      : 26;   // standing, a turn on the spot too (S37s)
    if (m != cams_fig_m_) {   // from the pose shown (the first time: at once)
        cams_fig_from_ = cams_fig_now_;
        cams_fig_mix_ = cams_fig_m_ >= 0 ? 0.0f : 1.0f;
        cams_fig_m_ = m;
        cams_fig_t_ = 0;
    }
    const Bytes& blk = ms->ext ? *ms->ext : core->blocks[ms->block].data;
    const Model& md = a->model;
    FramePose f = motion_pose(blk, ms->motions[m], (int)md.bones.size(), cams_fig_t_);
    if (cams_fig_mix_ < 1) f = pose_mix(cams_fig_from_, f, cams_fig_mix_);
    cams_fig_now_ = f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    cams_fig_t_ += dt;
    cams_fig_mix_ = std::min(1.0f, cams_fig_mix_ + dt / 0.2f);
    std::vector<BoneXf> bx;
    pose_bones(md, f, bx, false);
    float low = 0, top = 0, toe[2] = {0, 0};
    fig_add(L, md, bx, cams_reg_, cams_reg_yaw_, &low, &top, toe);   // (S37q) with the view's other figures of the frame
    const float cy = cosf(cams_reg_yaw_), sy = sinf(cams_reg_yaw_);
    cams_fig_low_ = low - cams_reg_[1];
    cams_fig_top_ = low - top;
    cams_fig_toes_ = atan2f(sy * toe[1] - cy * toe[0], sy * toe[0] + cy * toe[1]) * 57.29578f;
    cams_fig_shown_ = true;
    return true;
}

// 11.11.2026 (S37q, the player: "if somewhere else Regina herself shows, and other characters, put them there" - not the doors'
// posts): a model in a pose at its feet, turned its way, into the frame's figures (lit by the view's own light, solid in front
// of the room, faint through it: View3D::set_figure)
void App::fig_add(Loaded& L, const Model& md, const std::vector<BoneXf>& bx, const float at[3], float yaw, float* low, float* top, float* toe) {
    const int fr = ImGui::GetFrameCount();
    if (figs_fr_ != fr) {   // a new frame's first: the list again
        figs_.clear();
        figs_fr_ = fr;
    }
    figs_f_ = L.c.file;
    const float cy = cosf(yaw), sy = sinf(yaw);
    const M3 R{{cy, 0, sy, 0, 1, 0, -sy, 0, cy}};   // piece_rot(0, its course, 0)
    std::vector<std::array<float, 3>> wp(md.verts.size()), wn(md.verts.size(), std::array<float, 3>{0, -1, 0});
    std::vector<uint8_t> used(md.verts.size(), 0);   // only the vertices of its polygons (CORE's model has others, metres off)
    for (const APrim& p : md.prims)
        for (int k = 0; k < 3; k++)
            if (p.vi[k] < used.size()) used[p.vi[k]] = 1;
    float lo = -1e9f, hi = 1e9f;
    for (size_t i = 0; i < md.verts.size(); i++) {
        const int b = i < md.vbone.size() ? md.vbone[i] : 0;
        if (!used[i] || b < 0 || b >= (int)bx.size()) continue;
        const float v[3] = {(float)md.verts[i][0], (float)md.verts[i][1], (float)md.verts[i][2]};
        float w[3], o[3];
        mulv(bx[b].r, v, w);   // from its bone's joint
        if (toe && (b == 11 || b == 14)) {   // (Regina's feet) where the toes go from the ankles (checks)
            mulv(R, w, o);
            toe[0] += o[0], toe[1] += o[2];
        }
        for (int k = 0; k < 3; k++) w[k] += bx[b].t[k];
        mulv(R, w, o);
        wp[i] = {at[0] + o[0], at[1] + o[1], at[2] + o[2]};
        lo = std::max(lo, wp[i][1]);
        hi = std::min(hi, wp[i][1]);
        if (i < md.norms.size()) {
            const float n[3] = {(float)md.norms[i][0], (float)md.norms[i][1], (float)md.norms[i][2]};
            mulv(bx[b].r, n, w);
            mulv(R, w, o);
            wn[i] = {o[0], o[1], o[2]};
        }
    }
    figs_.reserve(figs_.size() + md.prims.size());
    for (const APrim& p : md.prims) {
        View3D::FigTri t;
        memset(&t, 0, sizeof t);   // the same figure is the same bytes (fig_commit sends a still one once)
        bool ok = true;
        for (int k = 0; k < 3 && ok; k++) {
            const int vi = p.vi[k];
            if (vi >= (int)wp.size()) {
                ok = false;
                break;
            }
            memcpy(t.p[k], wp[vi].data(), sizeof t.p[k]);
            memcpy(t.n[k], wn[vi].data(), sizeof t.n[k]);
            t.u[k] = (uint8_t)(p.uv[k] & 0xFF);
            t.v[k] = (uint8_t)(p.uv[k] >> 8);
        }
        if (!ok) continue;
        t.tpage = p.tpage;
        t.clut = p.clut;
        figs_.push_back(t);
    }
    if (low) *low = lo;
    if (top) *top = hi;
}

// (S37q) the figures the frame before added into the view (the same as last time: nothing to send); none - the view's goes
void App::fig_commit() { fig_commit_to(v3d_, figs_set_); }

// 11.11.2026 (S38e, the player: "by default, when I play the scene, let the characters show in the view from the camera too,
// as now in the studio's view"): the same figures into another view - Display's view through the game's camera
// (scr_scene_view; drawn before the free view in a frame, it gets the same list of the frame before)
void App::fig_commit_to(View3D& v, std::vector<View3D::FigTri>& set) {
    if (figs_.empty() || figs_fr_ < ImGui::GetFrameCount() - 1) {
        if (v.figure_on()) v.clear_figure();
        set.clear();
        return;
    }
    if (v.figure_on() && figs_.size() == set.size() && !memcmp(figs_.data(), set.data(), figs_.size() * sizeof(View3D::FigTri)))
        return;
    Loaded* L = load(figs_f_);
    if (!L) return;
    v.set_figure(figs_, room_vram(*L));
    set = figs_;
}

bool App::fig_models() const { return model_on(set_.ui); }

void App::fig_models_put(bool on, bool save) {
    model_put(set_.ui, on);
    if (save) save_settings();
}

// (S37q) View as Regina, a moving camera's spot of her: her model of CORE standing (26), its idle looped by the clock
bool App::regina_stand_fig(Loaded& L, const float at[3], float yaw) {
    const FileContent* core = side_content("CORE.DAT");
    const ActorPart* a = nullptr;
    const MotionSet* ms = nullptr;
    if (!regina_core(core, a, ms)) return false;
    const Bytes& blk = ms->ext ? *ms->ext : core->blocks[ms->block].data;
    std::vector<BoneXf> bx;
    pose_bones(a->model, motion_pose(blk, ms->motions[26], (int)a->model.bones.size(), (float)ImGui::GetTime()), bx, false);
    fig_add(L, a->model, bx, at, yaw);
    return true;
}

// (S37q) a Timeline actor at the playhead: its model - Regina's of CORE, else its spawn's in the room file (or CORE) - in what
// the run has it play: the 0x24 motion (a record's address in the room file or CORE, or a number of its spawn's motion list)
// from the tick it began, by its bits (1 loop, else once and its last frame held; 2 backwards; 4 double, 8 half speed; 0x20 the
// pose of its start frame); else its kind's own, looped: Regina's 26 standing, 27 walking, 28 running, 29 back (CORE's set), a
// person's list 0 standing, 1 walking, 2 running (people's table 0x8009D004 of the game: +4 0, +8 1, +20 2), a raptor's 5
// walking, 23 running (g4_31_3C.md), another kind's 0; no motion found - its rest pose. 23.12.2026 (S188, the player in ST404:
// "Regina stands not there at all, climbs not so"): the run has its pose as the game makes it (VmActor::posed: from pose to pose by
// the motion's own steps, the root part carried where the motion carries it) - that one
bool App::vm_actor_fig(Loaded& L, int k, const VmActor& a, int tick, float* top, std::string* why) {
    const FileContent* core = side_content("CORE.DAT");
    const Model* md = nullptr;
    const ActorPart* ra = nullptr;
    const MotionSet* rs = nullptr;
    std::string who;
    if (k == 10) {
        if (!regina_core(core, ra, rs)) {
            if (why) *why = "no Regina in CORE: the marker";
            return false;
        }
        md = &ra->model;
        who = "Regina of CORE";
    } else {
        for (const FileContent* c : {(const FileContent*)&L.c, core})
            if (c && a.model && !md)
                for (const ActorPart& p : c->actors)
                    if (((p.block_dest + p.model.hdr) & 0x1FFFFFu) == (a.model & 0x1FFFFFu) && !p.model.prims.empty()) {
                        md = &p.model;
                        who = strfmt("%s of %s", p.name.c_str(), c == core ? "CORE" : "the room");
                        break;
                    }
        if (!md) {
            if (why) *why = strfmt("no model at %08X: the marker", a.model);
            return false;
        }
    }
    const int nb = (int)md->bones.size();
    if (a.posed && (int)a.ang.size() == nb * 3) {   // (S188)
        FramePose f{};
        f.tx = (int16_t)a.root[0];
        f.ty = (int16_t)a.root[1];
        f.tz = (int16_t)a.root[2];
        f.ang = a.ang;
        std::vector<BoneXf> bx;
        pose_bones(*md, f, bx, true);
        float low = 0, hi = 0;
        fig_add(L, *md, bx, a.pos, a.yaw * 6.2831853f / 4096.0f, &low, &hi);
        if (top) *top = hi;
        if (why)
            *why = strfmt("model %s (%d bones, %d polygons), the run's pose; pelvis %.0f %.0f %.0f, feet %.0f, top %.0f", who.c_str(), nb,
                          (int)md->prims.size(), a.body[0], a.body[1], a.body[2], low - a.pos[1], hi - a.pos[1]);
        return true;
    }
    const FileContent* mf = nullptr;
    const MotionSet* ms = nullptr;
    const Motion* mo = nullptr;
    auto by_addr = [&](uint32_t p) { return motion_at(&L.c, p, nb, mf, ms, mo) || motion_at(core, p, nb, mf, ms, mo); };
    auto by_list = [&](int i) {
        uint32_t p = 0;
        return a.mlist && i >= 0 && i < 64 && ram_u32(L.c, a.mlist + 4u * (uint32_t)i, p) && by_addr(p);
    };
    bool own = false;
    std::string what;
    if (a.play == 1 && a.motion != -1) {
        const uint32_t mv = (uint32_t)a.motion;
        own = mv >= 0x80000000u ? by_addr(mv) : k != 10 && by_list((int)mv);
        what = strfmt("0x24 motion %X%s", mv, own ? "" : " (not found)");
    }
    if (!own) {
        static const char* nm[4] = {"standing", "walking", "running", "back"};
        const int w = a.play == 2 ? 1 : a.play == 3 ? 2 : a.play == 4 ? 3 : 0;
        if (k == 10) {
            mf = core, ms = rs, mo = &rs->motions[w == 1 ? 27 : w == 2 ? 28 : w == 3 ? 29 : 26];
        } else if (a.kind == 1) by_list(w == 1 ? 1 : w == 2 ? 2 : 0);
        else if (a.kind == 2) by_list(w == 1 ? 5 : w == 2 ? 23 : 0);
        else by_list(0);
        what += std::string(what.empty() ? "" : ", ") + nm[w];
    }
    const Bytes* blk = !ms || !mf ? nullptr : ms->ext ? ms->ext : ms->block >= 0 && ms->block < (int)mf->blocks.size() ? &mf->blocks[ms->block].data : nullptr;
    std::vector<BoneXf> bx;
    float t = std::max(0, tick - a.mtick) / 30.0f;
    if (blk && mo) {
        FramePose f;
        if (own) {
            const float total = std::max(1, mo->ticks) / 30.0f, sp = (a.mflags & 4) ? 2.0f : (a.mflags & 8) ? 0.5f : 1.0f;
            float ts = 0;   // its start frame
            for (int q = 0; q < a.frame && q < (int)mo->keys.size(); q++) ts += mo->keys[q].hold / 30.0f;
            const bool loop = (a.mflags & 1) != 0;
            t = (a.mflags & 0x20) ? ts : ts + t * sp;
            t = loop ? fmodf(t, total) : std::min(t, total);
            if (a.mflags & 2) t = total - t;
            f = loop ? motion_pose(*blk, *mo, nb, t) : motion_pose_once(*blk, *mo, nb, t);
        } else f = motion_pose(*blk, *mo, nb, t);
        pose_bones(*md, f, bx, false);
        what += strfmt(": %s set %d motion %d at %.2f s", mf == core ? "CORE" : "the room's", (int)(ms - mf->motion_sets.data()),
                       (int)(mo - ms->motions.data()), t);
    } else {
        rest_bones(*md, bx);
        what += ": no motion found, its rest pose";
    }
    const float yaw = a.yaw * 6.2831853f / 4096.0f;
    float low = 0, hi = 0;
    fig_add(L, *md, bx, a.pos, yaw, &low, &hi);
    if (top) *top = hi;
    if (why) *why = strfmt("model %s (%d bones, %d polygons), %s; feet %.0f, top %.0f", who.c_str(), nb, (int)md->prims.size(), what.c_str(), low - a.pos[1], hi - a.pos[1]);
    return true;
}

// 11.11.2026 (S37o): --cams-walk <dir> (checks, --shot; the room picked, ST10D): Regina on as the first time in the room; the
// Zones box on and off (zones_on.png, zones_off.png); a drag of her by ImGui's mouse toward another camera's zone - her mark
// under the mouse all the way, the view still, through the camera of her zone when let go (drag.png); a drag put back by Esc;
// the arrows - a walk, a run, a turn each way standing, back, a long run into the walls (walk.png, walk_end.png), each switch
// of camera said; from where she first stands Shift+Up until the camera switches (walk_switch.png); walk.txt. The feed
// (input_probe) holds down what cams_walk_in_ says. (S37p) Her model: standing as the first time in the room, the Model box
// off and on (model_stand.png, marker.png); the motions of the arrows, 60 frames each (model_walk.png, model_run.png,
// model_back.png, model_turn.png, model_after.png); taken by the mouse at her chest (model_drag.png); seen from her side and
// from under the floor (model_side.png, model_under.png). (S37s) W A S D as the arrows: walk, run, back, a turn each way - a
// turn on the spot in her stand 26
void App::cams_walk_feed() {
    if (cams_walk_.empty() || cams_walk_step_ < 1 || cams_walk_step_ >= 100) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(cams_walk_xy_[0], cams_walk_xy_[1]);
    const int ch = cams_walk_in_ ^ cams_walk_sent_;
    if (ch & 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, (cams_walk_in_ & 1) != 0);
    static const ImGuiKey keys[10] = {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Escape, ImGuiMod_Shift,
                                      ImGuiKey_W, ImGuiKey_A, ImGuiKey_S, ImGuiKey_D};   // (S37s) 128 W, 256 A, 512 S, 1024 D
    for (int k = 0; k < 10; k++)
        if (ch & (2 << k)) io.AddKeyEvent(keys[k], (cams_walk_in_ & (2 << k)) != 0);
    cams_walk_sent_ = cams_walk_in_;
}

void App::cams_walk_probe(Loaded& L, const FileContent& c, float x0, float y0, float vw, float vh) {
    if (cams_walk_.empty() || cams_walk_step_ >= 100) return;
    static std::string log;
    static float p0[3], e0[3], lastp[3], mp[2] = {0, 0}, from[2], goal[2], off[2], yaw0 = 0, ang0 = 0, drift = 0, tsum = 0, moved_before = 0;
    static int still = 1, last_rec = -2, stop_at = -1;
    static float mix0 = 0;          // (S37p) the blend a frame after a switch of motion
    static float yawk = 0;          // (S37s) her facing as a key of step 12 goes down
    static bool fig_was = true;     // (S37p) the Model box before the checks (put back at the end)
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(cams_walk_);
    const int f = frame_no - cams_walk_at_;
    auto say = [&](const std::string& s) {
        log += s;
        std::error_code ec;
        fs::create_directories(dir, ec);
        write_text(dir / "walk.txt", log);
    };
    auto next = [&](int step) {   // its frame 0 the next one
        cams_walk_step_ = step;
        cams_walk_at_ = frame_no + 1;
    };
    auto her_scr = [&](float& sx, float& sy) {   // her feet on the screen
        if (!v3d_.project(cams_reg_[0], cams_reg_[1], cams_reg_[2], sx, sy)) return false;
        sx += x0, sy += y0;
        return true;
    };
    auto facing_scr = [&]() {   // the angle of her facing on the screen (degrees, clockwise +: the screen's y goes down)
        float ax, ay, bx, by;
        if (!v3d_.project(cams_reg_[0], cams_reg_[1], cams_reg_[2], ax, ay) ||
            !v3d_.project(cams_reg_[0] + 600 * sinf(cams_reg_yaw_), cams_reg_[1], cams_reg_[2] + 600 * cosf(cams_reg_yaw_), bx, by))
            return 0.0f;
        return atan2f(by - ay, bx - ax) * 57.29578f;
    };
    auto where = [&]() {
        std::string nm = "-";
        for (const GameCam& v : game_cams(c, &L.ed.cams))
            if (std::find(v.recs.begin(), v.recs.end(), cams_reg_rec_) != v.recs.end()) nm = game_cam_name(v, true);
        const std::string lk = cams_reg_look_ >= 0 && view_cam_ == cams_reg_look_ ? strfmt("record %d", view_cam_) : std::string("no");
        return strfmt("at %.0f %.0f %.0f facing %.1f deg: record %d (%s), the view through %s", cams_reg_[0], cams_reg_[1], cams_reg_[2],
                      cams_reg_yaw_ * 57.29578f, cams_reg_rec_, nm.c_str(), lk.c_str());
    };
    auto switches = [&]() {   // each switch of her camera, as it happens
        if (cams_reg_rec_ != last_rec) {
            if (last_rec != -2) say("  switch " + where() + "\n");
            last_rec = cams_reg_rec_;
        }
    };
    auto in_wall = [&]() {   // her feet in a wall box of her floor (the collision as edited)
        Collision own;
        const Collision* cc = L.ed.coll.size() >= 272 && parse_collision(L.ed.coll, 0, 0, (uint32_t)L.ed.coll.size(), own) ? &own : &c.room.coll;
        return wall_stops(*cc, level_of(cams_reg_[1]), 1e9f, 1e9f, cams_reg_[0], cams_reg_[2], 0.0f);
    };
    float e[3], sx = 0, sy = 0;
    const int step = cams_walk_step_;
    if (step == 0) {   // the view settled: Regina on, as the first time in the room
        if (frame_no < 60) return;
        cams_regina_set(L, false);
        cams_reg_f_ = nullptr;
        cams_regina_set(L, true);
        say(strfmt("%s: Regina on: ", L.c.file->stem.c_str()) + where() + "\n");
        last_rec = cams_reg_rec_;
        next(1);
    } else if (step == 1) {   // the Zones box: on, off, on (the mouse off the view)
        cams_walk_xy_[0] = x0 - 40, cams_walk_xy_[1] = y0 + 40;
        if (f == 3) snap_path = path_u8(dir / "zones_on.png");
        if (f == 4) zones_put(set_.ui, false);
        if (f == 7) snap_path = path_u8(dir / "zones_off.png");
        if (f == 8) {
            zones_put(set_.ui, true);
            say(strfmt("zones: on, off, on again (zones_on.png, zones_off.png); the box now %s\n", zones_on(set_.ui) ? "on" : "OFF"));
            next(2);
        }
    } else if (step == 2) {   // a drag toward the middle of another camera's zone on her floor
        if (f == 0) {
            const int mine = cams_reg_rec_ >= 0 ? rec(L.ed.cams, cams_reg_rec_)[2] : -1;
            bool got = false;
            float tx = 0, ty = 0;
            for (int i = 0; i < nrec(L.ed.cams) && !got; i++) {
                const uint8_t* p = rec(L.ed.cams, i);
                if (zone_flat(p) || cam_kind(p) == CAMK_NONE || p[2] == mine || p[3] != level_of(cams_reg_[1])) continue;
                float m[3] = {0, cams_reg_[1], 0};
                for (int k = 0; k < 4; k++) m[0] += s16(p + 4 + k * 4) / 4.0f, m[2] += s16(p + 6 + k * 4) / 4.0f;
                got = in_zone(p, (int)lroundf(m[0]), (int)lroundf(m[2])) && v3d_.project(m[0], m[1], m[2], tx, ty) && tx > 40 && ty > 40 &&
                      tx < vw - 40 && ty < vh - 40;
            }
            if (!her_scr(sx, sy)) {
                say("drag: her feet are not on the screen\n");
                next(3);
                return;
            }
            from[0] = sx + 12, from[1] = sy;
            goal[0] = got ? x0 + tx : std::min(from[0] + 240, x0 + vw - 40);
            goal[1] = got ? y0 + ty : std::min(from[1] + 80, y0 + vh - 40);
            cams_walk_xy_[0] = from[0], cams_walk_xy_[1] = from[1];
            memcpy(p0, cams_reg_, sizeof p0);
            say(strfmt("drag: pressed at %.0f %.0f (her feet + 12 px), to %.0f %.0f (%s)\n", from[0], from[1], goal[0], goal[1],
                       got ? "the middle of another camera's zone" : "240 px right, 80 down"));
        }
        if (f == 3) cams_walk_in_ |= 1;   // the press
        if (f == 5) {   // her mark against the mouse at the press; the view
            her_scr(sx, sy);
            off[0] = sx - mp[0], off[1] = sy - mp[1];
            v3d_.eye_mm(e0);
            drift = 0, still = 1;
            say(strfmt("  taken: dragged %s, her feet %.1f %.1f px from the mouse; cameras changed %s\n", cams_reg_drag_ ? "yes" : "NO", off[0], off[1],
                       L.ed.cams == L.ed.cams_orig ? "no" : "YES"));
        }
        if (f >= 6 && f <= 48) {   // the way: her mark where the mouse took it (by the mouse of the frame before), the view still
            if (her_scr(sx, sy)) drift = std::max(drift, std::max(fabsf(sx - mp[0] - off[0]), fabsf(sy - mp[1] - off[1])));
            v3d_.eye_mm(e);
            if (fabsf(e[0] - e0[0]) + fabsf(e[1] - e0[1]) + fabsf(e[2] - e0[2]) > 1) still = 0;
            switches();
        }
        if (f >= 5 && f <= 44) {
            const float k = (f - 4) / 40.0f;
            cams_walk_xy_[0] = from[0] + (goal[0] - from[0]) * k, cams_walk_xy_[1] = from[1] + (goal[1] - from[1]) * k;
        }
        if (f == 48) cams_walk_in_ &= ~1;   // let go
        if (f == 52) {
            v3d_.eye_mm(e);
            const bool mine = cams_reg_cam_ok_ && view_cam_ == cams_reg_cam_rec_ &&
                              fabsf(e[0] - cams_reg_cam_[0]) + fabsf(e[1] - cams_reg_cam_[1]) + fabsf(e[2] - cams_reg_cam_[2]) < 2;
            const float d = sqrtf((cams_reg_[0] - p0[0]) * (cams_reg_[0] - p0[0]) + (cams_reg_[2] - p0[2]) * (cams_reg_[2] - p0[2]));
            say(strfmt("  moved %.0f mm; her mark off the mouse at most %.1f px; the view still the whole drag: %s; dragged after let go: %s\n"
                       "  let go: %s; the view through her camera: %s (drag.png)\n",
                       d, drift, still ? "yes" : "NO", cams_reg_drag_ ? "STILL" : "no", where().c_str(), mine ? "yes" : "NO"));
            snap_path = path_u8(dir / "drag.png");
            next(3);
        }
    } else if (step == 3) {   // a drag put back by Esc
        if (f == 0) {
            if (her_scr(sx, sy)) from[0] = sx + 12, from[1] = sy;
            cams_walk_xy_[0] = from[0], cams_walk_xy_[1] = from[1];
            memcpy(p0, cams_reg_, sizeof p0);
            last_rec = cams_reg_rec_;
        }
        if (f == 2) v3d_.eye_mm(e0);
        if (f == 3) cams_walk_in_ |= 1;
        if (f >= 5 && f <= 24) cams_walk_xy_[0] = from[0] - 160 * (f - 4) / 20.0f;
        if (f == 26) moved_before = sqrtf((cams_reg_[0] - p0[0]) * (cams_reg_[0] - p0[0]) + (cams_reg_[2] - p0[2]) * (cams_reg_[2] - p0[2]));
        if (f == 27) cams_walk_in_ |= 32;   // Esc
        if (f == 29) cams_walk_in_ &= ~32;
        if (f == 31) cams_walk_in_ &= ~1;
        if (f == 35) {
            v3d_.eye_mm(e);
            const float d = sqrtf((cams_reg_[0] - p0[0]) * (cams_reg_[0] - p0[0]) + (cams_reg_[2] - p0[2]) * (cams_reg_[2] - p0[2]));
            say(strfmt("Esc in a drag: moved %.0f mm before it; back where she was %s (%.1f mm off); dragged %s; Regina on %s; the view as it was %s; her"
                       " record %s\n",
                       moved_before, d < 1 ? "yes" : "NO", d, cams_reg_drag_ ? "STILL" : "no more", cams_regina_ ? "yes" : "NO",
                       fabsf(e[0] - e0[0]) + fabsf(e[1] - e0[1]) + fabsf(e[2] - e0[2]) < 1 ? "yes" : "NO", cams_reg_rec_ == last_rec ? "as before" : "CHANGED"));
            next(4);
        }
    } else if (step <= 9) {   // the arrows: 4 Up, 5 Shift+Up, 6 Right standing, 7 Left standing, 8 Down, 9 Shift+Up into the walls
        static const int keys[6] = {2, 2 | 64, 16, 8, 4, 2 | 64}, lens[6] = {90, 60, 30, 30, 30, 300};
        static const float spd[6] = {54, 130, 0, 0, -40, 130}, trn[6] = {0, 0, 64, -64, 0, 0};
        static const char* names[6] = {"walk (Up)", "run (Shift+Up)", "turn right standing (Right)", "turn left standing (Left)", "back (Down)",
                                       "a long run into the walls (Shift+Up)"};
        const int k = step - 4, len = lens[k];
        if (f == 0) {
            memcpy(p0, cams_reg_, sizeof p0);
            memcpy(lastp, cams_reg_, sizeof lastp);
            yaw0 = cams_reg_yaw_;
            tsum = 0, stop_at = -1, last_rec = cams_reg_rec_;
            cams_walk_xy_[0] = x0 - 40, cams_walk_xy_[1] = y0 + 40;   // the mouse off the view
            say(std::string(names[k]) + ": from " + where() + "\n");
        }
        if (f == 1) ang0 = facing_scr();
        if (f == 2) cams_walk_in_ = keys[k];
        const ImGuiKey main = (keys[k] & 2) ? ImGuiKey_UpArrow : (keys[k] & 4) ? ImGuiKey_DownArrow : (keys[k] & 8) ? ImGuiKey_LeftArrow : ImGuiKey_RightArrow;
        if (f >= 3 && ImGui::IsKeyDown(main)) {   // walked in this frame by its time
            tsum += std::clamp(io.DeltaTime, 0.0f, 0.1f);
            const float dd = fabsf(cams_reg_[0] - lastp[0]) + fabsf(cams_reg_[2] - lastp[2]);
            if (k == 5 && f > 6 && dd < 0.5f && stop_at < 0) stop_at = f;
            memcpy(lastp, cams_reg_, sizeof lastp);
        }
        switches();
        if (f == 2 + len) cams_walk_in_ = 0;
        if (f == 2 + len + 4) {
            const float fx = sinf(yaw0), fz = cosf(yaw0), dx = cams_reg_[0] - p0[0], dz = cams_reg_[2] - p0[2];
            const float along = dx * fx + dz * fz, side = dx * fz - dz * fx;
            const float turned = remainderf(cams_reg_yaw_ - yaw0, 6.2831853f) * 4096.0f / 6.2831853f;
            float scr = facing_scr() - ang0;
            if (scr > 180) scr -= 360;
            if (scr < -180) scr += 360;
            say(strfmt("  %d frames held, %.2f s: forward %.0f mm (the game's speed for that time: %.0f), sideways %.0f, height %+.0f; turned %.0f of 4096"
                       " (the game's: %.0f), on the screen %+.0f deg (clockwise +)\n  to %s\n",
                       len, tsum, along, spd[k] * 30 * tsum, side, -(cams_reg_[1] - p0[1]), turned, trn[k] * 30 * tsum, scr, where().c_str()));
            if (k == 5)
                say(strfmt("  stopped: %s; in a wall box now: %s\n", stop_at >= 0 ? strfmt("yes, from frame %d of %d", stop_at - 2, len).c_str() : "no (open all the way)",
                           in_wall() ? "YES" : "no"));
            if (k == 0) snap_path = path_u8(dir / "walk.png");
            if (k == 5) snap_path = path_u8(dir / "walk_end.png");
            next(step + 1);
        }
    } else if (step == 10) {   // the cameras switch as she walks: from where she first stands, Shift+Up into the picture
        if (f == 0) {
            cams_regina_set(L, false);
            cams_reg_f_ = nullptr;
            cams_regina_set(L, true);
            memcpy(p0, cams_reg_, sizeof p0);
            last_rec = cams_reg_rec_;
            stop_at = -1;
            cams_walk_xy_[0] = x0 - 40, cams_walk_xy_[1] = y0 + 40;
            // turned to the middle of the nearest zone of another camera on her floor
            const int mine = cams_reg_rec_ >= 0 ? rec(L.ed.cams, cams_reg_rec_)[2] : -1;
            float best = 1e18f, to[2] = {0, 0};
            for (int i = 0; i < nrec(L.ed.cams); i++) {
                const uint8_t* p = rec(L.ed.cams, i);
                if (zone_flat(p) || cam_kind(p) == CAMK_NONE || p[2] == mine || p[3] != level_of(cams_reg_[1])) continue;
                float m[2] = {0, 0};
                for (int k = 0; k < 4; k++) m[0] += s16(p + 4 + k * 4) / 4.0f, m[1] += s16(p + 6 + k * 4) / 4.0f;
                const float dd = (m[0] - cams_reg_[0]) * (m[0] - cams_reg_[0]) + (m[1] - cams_reg_[2]) * (m[1] - cams_reg_[2]);
                if (dd < best) best = dd, to[0] = m[0], to[1] = m[1];
            }
            if (best < 1e18f) cams_reg_yaw_ = atan2f(to[0] - cams_reg_[0], to[1] - cams_reg_[2]);
            say(strfmt("the cameras on the way (Shift+Up toward the middle of the nearest zone of another camera, %.0f %.0f, %.0f mm): from ", to[0],
                       to[1], sqrtf(best)) + where() + "\n");
        }
        if (f == 2) cams_walk_in_ = 2 | 64;
        if (f >= 3 && stop_at < 0 && cams_reg_rec_ != last_rec) {   // the first switch: the view through the new camera at once
            stop_at = f;
            v3d_.eye_mm(e);
            const bool mine = cams_reg_cam_ok_ && view_cam_ == cams_reg_rec_ &&
                              fabsf(e[0] - cams_reg_cam_[0]) + fabsf(e[1] - cams_reg_cam_[1]) + fabsf(e[2] - cams_reg_cam_[2]) < 2;
            say(strfmt("  switch after %d frames: ", f - 2) + where() + strfmt("; the view through the new camera at once: %s (walk_switch.png)\n", mine ? "yes" : "NO"));
            snap_path = path_u8(dir / "walk_switch.png");
        }
        if ((stop_at >= 0 && f == stop_at + 1) || f == 242) {
            cams_walk_in_ = 0;
            if (stop_at < 0) say("  no switch in 240 frames: " + where() + "\n");
            next(11);
        }
    } else if (step == 11) {   // (S37p) her model: as the first time in the room, standing; the Model box off (the marker) and on
        if (f == 0) {
            fig_was = model_on(set_.ui);
            model_put(set_.ui, true);
            cams_regina_set(L, false);
            cams_reg_f_ = nullptr;
            cams_regina_set(L, true);
            cams_fig_m_ = -1;   // her model as the first time too: standing at once (not blended from the run before)
            cams_walk_in_ = 0;
            cams_walk_xy_[0] = x0 - 40, cams_walk_xy_[1] = y0 + 40;
        }
        if (f == 8) {
            const FileContent* core = side_content("CORE.DAT");
            const ActorPart* ra = nullptr;
            const MotionSet* rs = nullptr;
            std::string got = "NO model of Regina in CORE";
            if (regina_core(core, ra, rs)) {
                const Bytes& blk = rs->ext ? *rs->ext : core->blocks[rs->block].data;
                auto end_turn = [&](int m) {   // a motion's root turn at its last key (degrees)
                    const Motion& o = rs->motions[m];
                    if (o.keys.empty()) return 0.0f;
                    const FramePose p = read_frame(blk, o.data + (uint32_t)o.keys.back().frame * o.fsize, 15);
                    return ((((int)p.ry + 2048) & 4095) - 2048) * 360.0f / 4096.0f;
                };
                got = strfmt("CORE's model (%d bones, %d polygons), its set %d of %d motions; the turns' root at their end: 15 %+.1f deg, 16 %+.1f"
                             " deg (her turn to the right: +)",
                             (int)ra->model.bones.size(), (int)ra->model.prims.size(), (int)(rs - core->motion_sets.data()), (int)rs->motions.size(),
                             end_turn(15), end_turn(16));
            }
            const int li = lib_.ready ? lib_.motion("CORE_27") : -1;
            const std::string lb = !lib_.ready ? std::string("the library not ready yet")
                                   : li < 0   ? std::string("NO CORE_27 in the library")
                                              : strfmt("the library's CORE_27: motion %d of set %d of %s", lib_.motions[li].at.motion, lib_.motions[li].at.set,
                                                       lib_.motions[li].at.f ? lib_.motions[li].at.f->stem.c_str() : "-");
            say(strfmt("model (the Model box %s): shown %s, motion %d (stand 26); soles %+.0f mm of her feet, height %.0f mm, toes %+.1f deg off her"
                       " facing (model_stand.png)\n  %s\n  %s\n",
                       model_on(set_.ui) ? "on" : "OFF", cams_fig_shown_ ? "yes" : "NO", cams_fig_m_, cams_fig_low_, cams_fig_top_, cams_fig_toes_,
                       got.c_str(), lb.c_str()));
            snap_path = path_u8(dir / "model_stand.png");
        }
        if (f == 9) model_put(set_.ui, false);
        if (f == 12) {
            say(strfmt("  the Model box off: the model shown %s; the marker instead (marker.png)\n", cams_fig_shown_ ? "STILL" : "no more"));
            snap_path = path_u8(dir / "marker.png");
        }
        if (f == 13) model_put(set_.ui, true);
        if (f == 16) {
            say(strfmt("  on again: shown %s\n", cams_fig_shown_ ? "yes" : "NO"));
            next(12);
        }
    } else if (step == 12) {   // (S37p) her model in the motions of the arrows, 60 frames each: Up, Shift+Up, Down, Right, none;
        // (S37s) then W, Shift+W, S, D, A - a turn on the spot in the stand 26
        static const int keys[10] = {2, 2 | 64, 4, 16, 0, 128, 128 | 64, 512, 1024, 256}, want[10] = {27, 28, 29, 26, 26, 27, 28, 29, 26, 26};
        static const char* names[10] = {"walk (Up)", "run (Shift+Up)", "back (Down)", "turn right on the spot (Right)", "let go",
                                        "walk (W)", "run (Shift+W)", "back (S)", "turn right on the spot (D)", "turn left on the spot (A)"};
        static const char* shots[10] = {"model_walk.png", "model_run.png", "model_back.png", "model_turn.png", "model_after.png",
                                        "", "", "", "model_turn_d.png", "model_turn_a.png"};
        const int k = f / 60, g = f % 60;
        if (k >= 10) next(13);
        else {
            if (g == 0) {
                cams_walk_in_ = keys[k];
                cams_walk_xy_[0] = x0 - 40, cams_walk_xy_[1] = y0 + 40;
                yawk = cams_reg_yaw_;
            }
            if (g == 2) mix0 = cams_fig_mix_;
            if (g == 50) {
                const float turned = remainderf(cams_reg_yaw_ - yawk, 6.2831853f) * 57.29578f;
                say(strfmt("%s: motion %d (the game's %d: %s), the blend from the one before %.2f a frame after the switch, %.2f now; soles %+.0f mm,"
                           " height %.0f mm, toes %+.1f deg; turned %+.1f deg (%s)\n  %s\n",
                           names[k], cams_fig_m_, want[k], cams_fig_m_ == want[k] ? "ok" : "WRONG", mix0, cams_fig_mix_, cams_fig_low_, cams_fig_top_,
                           cams_fig_toes_, turned, *shots[k] ? shots[k] : "-", where().c_str()));
                if (*shots[k]) snap_path = path_u8(dir / shots[k]);
            }
        }
        switches();
    } else if (step == 13) {   // (S37p) her model taken by the mouse at her chest and dragged 80 px to the right
        if (f == 0) {
            cams_walk_in_ = 0;
            memcpy(p0, cams_reg_, sizeof p0);
            if (!v3d_.project(cams_reg_[0], cams_reg_[1] - 1000, cams_reg_[2], sx, sy)) {
                say("drag of the model: her chest is not on the screen\n");
                next(14);
                return;
            }
            from[0] = x0 + sx, from[1] = y0 + sy;
            cams_walk_xy_[0] = from[0], cams_walk_xy_[1] = from[1];
        }
        if (f == 3) cams_walk_in_ |= 1;
        if (f == 5)
            say(strfmt("drag of the model: pressed at her chest %.0f %.0f: dragged %s, motion %d (stand 26)\n", from[0], from[1],
                       cams_reg_drag_ ? "yes" : "NO", cams_fig_m_));
        if (f >= 5 && f <= 24) cams_walk_xy_[0] = from[0] + 80 * (f - 4) / 20.0f;
        if (f == 26) cams_walk_in_ &= ~1;
        if (f == 30) {
            const float d = sqrtf((cams_reg_[0] - p0[0]) * (cams_reg_[0] - p0[0]) + (cams_reg_[2] - p0[2]) * (cams_reg_[2] - p0[2]));
            say(strfmt("  let go: moved %.0f mm; dragged %s; the model shown %s, motion %d; %s (model_drag.png)\n", d, cams_reg_drag_ ? "STILL" : "no more",
                       cams_fig_shown_ ? "yes" : "NO", cams_fig_m_, where().c_str()));
            snap_path = path_u8(dir / "model_drag.png");
            next(14);
        }
    } else if (step == 14) {   // (S37p) her model seen from her side, from under the floor, and through it (the floor's backs not
                               // culled: the room hides her there - her faint shape); the view moved, her camera kept
        static bool cull0 = true;
        const float x = cams_reg_[0], y = cams_reg_[1], z = cams_reg_[2], fx = sinf(cams_reg_yaw_), fz = cosf(cams_reg_yaw_);
        if (f == 1) {
            const float eye[3] = {x + 2600 * fz, y - 1100, z - 2600 * fx}, tg[3] = {x, y - 850, z};
            v3d_.look_from(eye, tg);
        }
        if (f == 3) snap_path = path_u8(dir / "model_side.png");
        if (f == 4) {
            const float eye[3] = {x + 1500 * fz, y + 1500, z - 1500 * fx}, tg[3] = {x, y - 850, z};
            v3d_.look_from(eye, tg);
        }
        if (f == 6) snap_path = path_u8(dir / "model_under.png");
        if (f == 7) {
            cull0 = v3d_.cull;
            v3d_.cull = false;
        }
        if (f == 9) snap_path = path_u8(dir / "model_through.png");
        if (f == 10) {
            v3d_.cull = cull0;
            cams_regina_look();
        }
        if (f == 12) {
            say(strfmt("views: from her side (model_side.png), from under the floor (model_under.png), through the floor with its backs drawn - her"
                       " faint shape (model_through.png); the view's culling back %s; Regina on %s, back: %s\n",
                       v3d_.cull == cull0 ? "yes" : "NO", cams_regina_ ? "yes" : "NO", where().c_str()));
            next(15);
        }
    } else {
        model_put(set_.ui, fig_was);
        say("done\n");
        cams_walk_step_ = 100;
    }
    mp[0] = io.MousePos.x, mp[1] = io.MousePos.y;   // the mouse this frame's handling goes by (her mark next frame)
}

// checks without a person (--shot): --cam-probe N - camera N's eye moved (a step), its target (a step), both undone, both
// redone, saved to the work folder and read back as the build reads it (the file also next to the shot); --regina-at x,z[,x2,z2]
// - the mark there (the camera of her zone looked through), then walked to x2, z2 in 100 mm steps, each switch said. Near the
// end of the run (the view settled); reports next to the shot: .cam.txt, .regina.txt
// 02.11.2026 (4.2 batch1 F8): --cam-keys N - camera N picked, the mouse over the middle of the view, Ctrl+Shift+F by ImGui's
// own input: the camera's eye and target must be the view's, one step of the history, no other byte changed; then Ctrl+Z: the
// records as before (<shot>.camkeys.txt)
void App::cams_keys_feed() {
    if (cam_keys_ < 0 || (cam_keys_step_ != 2 && cam_keys_step_ != 4)) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - cam_keys_at_;
    if (f >= 1 && f <= 8) io.AddMousePosEvent(cam_keys_xy_[0], cam_keys_xy_[1]);
    if (f == 2) {
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (cam_keys_step_ == 2) io.AddKeyEvent(ImGuiMod_Shift, true);
    }
    if (f == 3) io.AddKeyEvent(cam_keys_step_ == 2 ? ImGuiKey_F : ImGuiKey_Z, true);
    if (f == 4) io.AddKeyEvent(cam_keys_step_ == 2 ? ImGuiKey_F : ImGuiKey_Z, false);
    if (f == 5) {
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        io.AddKeyEvent(ImGuiMod_Shift, false);
    }
}

void App::cams_keys_probe(Loaded& L, float x0, float y0, float vw, float vh) {
    if (cam_keys_ < 0 || cam_keys_step_ >= 100) return;
    static Bytes orig;
    static int first = -1;
    static float ve[3], vt[3];
    static std::string log;
    RoomEdit& E = L.ed;
    const int f = frame_no - cam_keys_at_;
    auto pt = [&](const Bytes& b, int off) {
        const uint8_t* p = rec(b, first);
        return strfmt("%d %d %d", s16(p + off), s16(p + off + 2), s16(p + off + 4));
    };
    auto done = [&](const std::string& s) {
        log += s;
        write_text(u8path(shot_path + ".camkeys.txt"), log);
        cam_keys_step_ = 100;
    };
    if (cam_keys_step_ == 0) {
        if (frame_no < std::max(60, shot_after - 300)) return;
        for (const CamView& w : cam_views(E.cams))
            if (first < 0 && w.num == cam_keys_) first = w.first;
        if (first < 0) { done(strfmt("%s: no fixed camera %d\n", L.c.file->stem.c_str(), cam_keys_)); return; }
        cams_sel_ = first;
        orig = E.cams;
        log = strfmt("%s camera %d (record %d): eye %s, target %s\n", L.c.file->stem.c_str(), cam_keys_, first, pt(E.cams, 52).c_str(), pt(E.cams, 44).c_str());
        cam_keys_xy_[0] = x0 + vw * 0.5f;
        cam_keys_xy_[1] = y0 + vh * 0.5f;
        cam_keys_step_ = 1;
        cam_keys_at_ = frame_no;
        return;
    }
    if (cam_keys_step_ == 1) {   // the view as it is before the keys
        if (f < 2) return;
        v3d_.eye_mm(ve);
        v3d_.target_mm(vt);
        log += strfmt("the view: eye %.0f %.0f %.0f, target %.0f %.0f %.0f; undo steps %d\n", ve[0], ve[1], ve[2], vt[0], vt[1], vt[2], (int)E.undo.size());
        cam_keys_step_ = 2;
        cam_keys_at_ = frame_no;
        return;
    }
    if (f < 14) return;
    if (cam_keys_step_ == 2) {
        const std::string want_e = strfmt("%d %d %d", (int)lroundf(ve[0]), (int)lroundf(ve[1]), (int)lroundf(ve[2]));
        const std::string want_t = strfmt("%d %d %d", (int)lroundf(vt[0]), (int)lroundf(vt[1]), (int)lroundf(vt[2]));
        const std::vector<CamView> ov = cam_views(orig);
        const CamView* w = view_with(ov, first);
        int other = 0, recs = 0;
        for (int i = 0; i < nrec(E.cams) && E.cams.size() == orig.size(); i++) {
            const bool mine = w && std::find(w->recs.begin(), w->recs.end(), i) != w->recs.end();
            if (mine && memcmp(rec(E.cams, i) + 44, rec(orig, i) + 44, 14) != 0) recs++;
            for (int k = 0; k < kRec; k++)
                if ((!mine || k < 44 || k >= 58) && rec(E.cams, i)[k] != rec(orig, i)[k]) other++;
        }
        log += strfmt("Ctrl+Shift+F: eye %s, target %s; the view's: %s; records of the view changed %d of %d; bytes changed besides: %d; undo steps %d, step name: %s\n",
                      pt(E.cams, 52).c_str(), pt(E.cams, 44).c_str(), pt(E.cams, 52) == want_e && pt(E.cams, 44) == want_t ? "same" : "DIFFERENT", recs,
                      w ? (int)w->recs.size() : 0, other, (int)E.undo.size(), E.undo.empty() ? "" : E.undo.back().what.c_str());
        cam_keys_step_ = 4;
        cam_keys_at_ = frame_no;
        return;
    }
    done(strfmt("Ctrl+Z: eye %s, target %s; the records as before: %s\n", pt(E.cams, 52).c_str(), pt(E.cams, 44).c_str(), E.cams == orig ? "yes" : "NO"));
}

void App::cams_probes(Loaded& L) {
    if (cam_probe_ < 0 && !regina_probe_) return;
    static int base = -1, first = -1;
    static Bytes orig, moved;
    if (base < 0) {
        if (frame_no < std::max(30, shot_after - 100)) return;
        base = frame_no;
    }
    const int frame = frame_no - base + 1;
    RoomEdit& E = L.ed;
    auto out = [&](const char* ext, const std::string& s) {
        Bytes was;
        read_file(u8path(shot_path + ext), was);
        write_text(u8path(shot_path + ext), std::string(was.begin(), was.end()) + s);
    };
    auto hex = [&](const Bytes& b, int i) {
        std::string s;
        for (int k = 0; k < kRec; k++) s += strfmt("%02x", rec(b, i)[k]);
        return s;
    };
    auto pt = [&](int i, int off) {
        float g[3];
        get3(rec(E.cams, i), off, g);
        return strfmt("%.0f %.0f %.0f", g[0], g[1], g[2]);
    };
    const std::vector<CamView> views = cam_views(E.cams);
    if (cam_probe_ >= 0) {
        if (frame == 1) {
            write_text(u8path(shot_path + ".cam.txt"), "");
            const CamView* w = nullptr;
            for (const CamView& v : views)
                if (!w && v.num == cam_probe_) w = &v;
            if (!w) {
                out(".cam.txt", strfmt("%s: no fixed camera %d\n", L.c.file->stem.c_str(), cam_probe_));
                cam_probe_ = -1;
                return;
            }
            first = w->first;
            cams_sel_ = first;
            orig = E.cams;
            std::string rs;
            for (int i : w->recs) rs += strfmt(" %d", i);
            out(".cam.txt", strfmt("%s %s: records%s\neye %s, target %s\nrecord %d before %s\n", L.c.file->stem.c_str(), view_name(*w).c_str(), rs.c_str(),
                                   pt(first, 52).c_str(), pt(first, 44).c_str(), first, hex(E.cams, first).c_str()));
            float e[3], at[3], sx, sy, tx, ty;
            get3(rec(E.cams, first), 52, e);
            // the mouse's way: the eye's point on the screen back onto its plane, the point +1000 +500 on the floor's plane,
            // 500 up with Shift (s1_fix, E7: the drag's own planes, manip_plane)
            if (v3d_.project(e[0], e[1], e[2], sx, sy) && manip_plane(v3d_, sx, sy, e, false, at)) {
                std::string m = strfmt("drag: eye on the screen %.1f %.1f -> its plane %.0f %.0f %.0f (off %.2f mm)", sx, sy, at[0], at[1], at[2],
                                       sqrtf((at[0] - e[0]) * (at[0] - e[0]) + (at[2] - e[2]) * (at[2] - e[2])));
                if (v3d_.project(e[0] + 1000, e[1], e[2] + 500, tx, ty) && manip_plane(v3d_, tx, ty, e, false, at))
                    m += strfmt("; at +1000 +500 -> %+.0f %+.0f", at[0] - e[0], at[2] - e[2]);
                if (v3d_.project(e[0], e[1] - 500, e[2], tx, ty) && manip_plane(v3d_, tx, ty, e, true, at)) m += strfmt("; Shift 500 up -> %+.0f up", e[1] - at[1]);
                out(".cam.txt", m + "\n");
            }
            const int ne[3] = {(int)e[0] + 600, (int)e[1] - 300, (int)e[2] + 400};
            set3(E.cams, *w, 52, ne);
            out(".cam.txt", strfmt("step 1: eye -> %s\n", pt(first, 52).c_str()));
        }
        if (frame == 5 && first >= 0) {
            if (const CamView* w = view_with(views, first)) {
                float t[3];
                get3(rec(E.cams, first), 44, t);
                const int nt[3] = {(int)t[0] - 300, (int)t[1], (int)t[2] + 300};
                set3(E.cams, *w, 44, nt);
            }
            out(".cam.txt", strfmt("step 2: target -> %s\n", pt(first, 44).c_str()));
        }
        if ((frame == 9 || frame == 13 || frame == 17 || frame == 21) && first >= 0) {
            const bool undo = frame <= 13;
            if (frame == 9) {
                moved = E.cams;
                std::string steps;
                for (const EditSnap& s : E.undo) steps += " [" + s.what + "]";
                out(".cam.txt", strfmt("history:%s; unsaved %d\n", steps.c_str(), (int)E.dirty_cams));
            }
            if (undo) edit_undo(L);
            else edit_redo(L);
            out(".cam.txt", strfmt("%s -> %s; back %d, forward %d; unsaved %d; eye %s, target %s; as in the game %s, as moved %s\n", undo ? "undo" : "redo",
                                   E.msg.c_str(), (int)E.undo.size(), (int)E.redo.size(), (int)E.dirty_cams, pt(first, 52).c_str(), pt(first, 44).c_str(),
                                   E.cams == orig ? "yes" : "no", E.cams == moved ? "yes" : "no"));
        }
        if (frame == 25 && first >= 0) {
            const bool saved = save_edit(L, 4, false);
            const fs::path f = room_mods_dir(*L.c.file) / "cameras.json";
            json j;
            Bytes back;
            if (read_json(f, j) && j.count("cameras"))
                for (auto& x : j["cameras"]) {
                    const Bytes r = camera_rec_from_json(x);
                    back.insert(back.end(), r.begin(), r.end());
                }
            std::string diff;
            for (int i = 0; i < nrec(back) && i < nrec(orig); i++) {
                std::string offs;
                for (int k = 0; k < kRec; k++)
                    if (rec(back, i)[k] != rec(orig, i)[k]) offs += strfmt(" %d", k);
                if (!offs.empty()) diff += strfmt("  record %d, bytes%s\n", i, offs.c_str());
            }
            out(".cam.txt", strfmt("save: %s; unsaved after %d; read back %d records (game %d), same as the edit %s; changed from the game:\n%s"
                                   "record %d after %s\n",
                                   saved ? "ok" : E.msg.c_str(), (int)E.dirty_cams, nrec(back), nrec(orig), back == E.cams ? "yes" : "no", diff.c_str(), first,
                                   hex(E.cams, first).c_str()));
            Bytes fb;
            if (read_file(f, fb)) write_text(u8path(shot_path + ".cameras.json"), std::string(fb.begin(), fb.end()));
        }
    }
    if (regina_probe_ && frame == 31) {
        write_text(u8path(shot_path + ".regina.txt"), "");
        auto put = [&](float x, float z) {   // her feet on the floor there (the highest one), else at 0
            float o[3] = {x, -30000.0f, z}, d[3] = {0, 1, 0}, p[3];
            cams_reg_[0] = x;
            cams_reg_[2] = z;
            cams_reg_[1] = floor_hit(L.c.room, o, d, p) ? p[1] : 0.0f;
        };
        auto say = [&]() {
            const int r = cams_reg_rec_;
            const uint8_t* p = r >= 0 ? rec(E.cams, r) : nullptr;
            float e[3], t[3];   // (S37k) the view's eye and target: a moving camera after her
            v3d_.eye_mm(e);
            v3d_.target_mm(t);
            return strfmt("at %.0f %.0f (floor %.0f, level %d, phase %d): record %d, camera %d, type %d; looked through %s (view camera %d);"
                          " eye %.0f %.0f %.0f, target %.0f %.0f %.0f",
                          cams_reg_[0], cams_reg_[2], cams_reg_[1], level_of(cams_reg_[1]), cams_phase(L), r, p ? p[2] : -1, p ? p[0] : -1,
                          cams_reg_look_ >= 0 && cams_reg_look_ == r ? "yes" : "no", view_cam_, e[0], e[1], e[2], t[0], t[1], t[2]);
        };
        cams_regina_set(L, false);
        cams_reg_f_ = L.c.file;   // her place is the probe's
        put(regina_probe_at_[0], regina_probe_at_[1]);
        cams_regina_set(L, true);
        out(".regina.txt", say() + "\n");
        if (regina_probe_n_ >= 4) {   // walked to x2, z2 in 100 mm steps, as a drag moves her
            const float dx = regina_probe_at_[2] - regina_probe_at_[0], dz = regina_probe_at_[3] - regina_probe_at_[1];
            const int n = std::max(1, (int)(sqrtf(dx * dx + dz * dz) / 100.0f));
            for (int s = 1; s <= n; s++) {
                const int was = cams_reg_rec_;
                put(regina_probe_at_[0] + dx * s / n, regina_probe_at_[1] + dz * s / n);
                cams_regina_step(L);
                if (cams_reg_rec_ != was) out(".regina.txt", "switch " + say() + "\n");
            }
            out(".regina.txt", "end " + say() + "\n");
        }
        regina_probe_ = false;
    }
}

}  // namespace dc
