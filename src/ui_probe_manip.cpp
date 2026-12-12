// 02.11.2026 (STUDIO plan item 23, stage S1.0): --manip-probe <kind> (checks) - the view's manipulator as it works today, before
// the common manipulator of the Room view replaces the two of ui_edit.cpp (Enemies, Items, Placed pieces) and ui_scenario.cpp
// (Script). The first suitable object of the --select room is picked (enemy, item, piece; group: the first two enemies; actor,
// lamp, zone: the first such line of the script, its event shown; side (S37c): the first zone's sides) and the view put on it
// (F). Then ImGui's own mouse and keys (manip_probe_feed, from input_probe): each handle hovered (what lights up, as the mode
// numbers of S0: gizmo_ 1-6, scn_gz_ 4/6/7/10-13/20+k), dragged 40 px right and 40 px up at the view's steps 10, 100 and
// 500 mm (the ring at the turn steps 0, 128 and 512, and 0 with Shift), Q and E over the view, over the panel and with Ctrl,
// Ctrl + wheel, Esc and a right press in the middle of a drag. After each gesture: mm, turn, unsaved, the history's size and
// its newest step; the history undoes it before the next one. <shot>.manip.txt, one gesture a line, no timings, no pointers.
// The views hand over what they show through manip_seen_edit / manip_seen_scn and change nothing for it. Later kinds (cam,
// floor, wall, door, the room view) are rows of manip_kinds().
#include <imgui.h>
#include <imgui_internal.h>   // the panel's window by name, ClosePopupsExceptModals

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>

#include "core.h"
#include "scn_ops.h"
#include "script_edit.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

// what the view's manipulator showed in the frame before (image px from the image's corner; img, r0, r1 on the screen)
struct ManipSeen {
    int frame = -1;
    bool hovered = false, gz_ok = false, can_turn = false, q_ok = false;
    int hot = 0, turn = -1;
    float img[2] = {}, r0[2] = {}, r1[2] = {}, so[2] = {}, tip[3][2] = {}, len = 0, qs[4][2] = {}, qc[2] = {};
    std::vector<ImVec2> ring;
    std::vector<std::array<float, 2>> psc;
    bool own = false;                         // 02.11.2026 (S1.3): cameras, collision, a door's arrival (manip_seen_own)
    int own_mode = 0;                         // what the view holds, as it numbers it
    std::vector<std::array<float, 3>> pts;    // its handles: id, x, y
};

enum ProbeHandle { PH_AX0, PH_AX1, PH_AX2, PH_SQUARE, PH_RING, PH_MARK, PH_MIDDLE, PH_AREA, PH_C0, PH_C1, PH_C2, PH_C3,
                   PH_EYE, PH_TARGET, PH_BODY, PH_EDGE0, PH_KNOB0, PH_FLOOR, PH_S0, PH_S1, PH_S2, PH_S3 };
static const char* const kManipHandle[] = {"X axis", "Y axis", "Z axis", "square", "ring", "mark", "middle", "area", "corner 0", "corner 1",
                                           "corner 2", "corner 3", "eye", "target", "body", "edge 0", "knob 0", "floor elsewhere",
                                           "side 0", "side 1", "side 2", "side 3"};
enum ManipAct { MA_HOVER, MA_DRAG, MA_TURN, MA_ESC, MA_RMB, MA_KEY, MA_WHEEL, MA_CLICK };
enum ManipFind { MF_RECORD, MF_TWO, MF_ACTOR, MF_LAMP, MF_ZONE, MF_CAM, MF_FLOOR, MF_WALL, MF_DOOR };

struct ManipGesture {
    ManipAct act = MA_HOVER;
    int h = -1;          // ProbeHandle
    int step = 0;        // MA_DRAG: the view's step (mm); MA_TURN: the turn step (4096 a turn)
    char key = 0;        // MA_KEY: 'Q' or 'E'; MA_DRAG (s1_fix, S1C-1): pressed in the middle of the drag (f 7)
    int wheel = 0;       // MA_WHEEL: +1 up, -1 down
    bool panel = false, ctrl = false, shift = false;
    bool shift_mid = false;   // 02.11.2026 (S1.3): Shift pressed in the middle of the drag (f 7), let go after it
    bool shift_off = false;   // 08.11.2026 (S1 rest): Shift pressed in the middle (f 7), let go before the button (f 13; the mouse
                              // still from f 12): where shift_mid leaves it, or it jumped
    int px = 40;         // MA_DRAG...: the mouse's move, px right and as many up (02.11.2026, S1.2)
};

// a kind: its sheet, how its object is found, its handles (hovered; dragged at the view's steps; dragged at the turn steps)
// and the handle of the Esc and right press drags
struct ManipKind {
    const char* name;
    Kind sheet;
    int what;            // the edit sheets: 0 enemies, 1 items, 2 pieces; -1 the script; -2 a view of its own handles (S1.3)
    ManipFind find;
    std::vector<int> hover, move, turn;
    int mid;
};

static const std::vector<ManipKind>& manip_kinds() {
    static const std::vector<int> ph = {PH_AX0, PH_AX1, PH_AX2, PH_SQUARE, PH_RING, PH_MARK}, pm = {PH_AX0, PH_AX1, PH_AX2, PH_SQUARE, PH_MARK},
                                  pr = {PH_RING};
    static const std::vector<ManipKind> k = {
        {"enemy", K_ENEMIES, 0, MF_RECORD, ph, pm, pr, PH_SQUARE},
        {"item", K_ITEMS, 1, MF_RECORD, ph, pm, pr, PH_SQUARE},
        {"piece", K_PIECES, 2, MF_RECORD, ph, pm, pr, PH_SQUARE},
        {"group", K_ENEMIES, 0, MF_TWO, ph, pm, pr, PH_SQUARE},
        {"actor", K_SCRIPT, -1, MF_ACTOR, ph, pm, pr, PH_SQUARE},
        {"lamp", K_SCRIPT, -1, MF_LAMP, ph, pm, pr, PH_SQUARE},
        {"zone", K_SCRIPT, -1, MF_ZONE, {PH_MIDDLE, PH_C0, PH_C1, PH_C2, PH_C3, PH_AREA}, {PH_MIDDLE, PH_AREA}, {}, PH_MIDDLE},
        // 10.11.2026 (S37c): the zone's sides (its corners are nobody's: the zone kind's corner lines show nothing lit there)
        {"side", K_SCRIPT, -1, MF_ZONE, {PH_S0, PH_S1, PH_S2, PH_S3}, {PH_S0}, {}, PH_S0},
        // 02.11.2026 (S1.3): the first fixed camera's eye and target; the first floor, the first wall; the arrival of the room's
        // first door (its pick in the room it leads to)
        {"cam", K_CAMS, -2, MF_CAM, {PH_EYE, PH_TARGET}, {PH_EYE, PH_TARGET}, {}, PH_EYE},
        {"floor", K_COLL, -2, MF_FLOOR, {PH_BODY, PH_C0, PH_EDGE0, PH_KNOB0}, {PH_BODY, PH_C0, PH_EDGE0, PH_KNOB0}, {}, PH_BODY},
        {"wall", K_COLL, -2, MF_WALL, {PH_BODY, PH_C0, PH_EDGE0}, {PH_BODY, PH_C0, PH_EDGE0}, {}, PH_BODY},
        {"door", K_SCRIPT, -2, MF_DOOR, {PH_MARK, PH_RING}, {PH_MARK, PH_FLOOR}, {PH_RING}, PH_MARK},
    };
    return k;
}

static std::vector<ManipGesture> manip_gestures(const ManipKind& k) {
    std::vector<ManipGesture> g;
    auto add = [&](ManipAct act, int h, int step) {
        ManipGesture x;
        x.act = act;
        x.h = h;
        x.step = step;
        g.push_back(x);
        return &g.back();
    };
    if (k.what == -2) {   // 02.11.2026 (S1.3): the first handle at the three steps, the others at 100 mm; Shift at the press and
                          // in the middle; a click; the door: the ring and Q / E; Esc and a right press in a drag
        for (int h : k.hover) add(MA_HOVER, h, 0);
        for (size_t i = 0; i < k.move.size(); i++)
            for (int s : {10, 100, 500})
                if (s == 100 || (i == 0 && k.find != MF_DOOR)) add(MA_DRAG, k.move[i], s);
        for (int h : k.turn) {
            for (int s : {0, 128, 512}) add(MA_TURN, h, s);
            add(MA_TURN, h, 0)->shift = true;
        }
        if (k.find == MF_CAM) {
            add(MA_DRAG, PH_EYE, 100)->shift = true;
            add(MA_DRAG, PH_TARGET, 100)->shift = true;
            add(MA_DRAG, PH_EYE, 100)->shift_mid = true;
            add(MA_CLICK, PH_EYE, 100);
        } else if (k.find == MF_FLOOR || k.find == MF_WALL) {
            add(MA_DRAG, PH_BODY, 100)->shift = true;
            add(MA_DRAG, PH_BODY, 100)->shift_mid = true;
            add(MA_CLICK, PH_BODY, 100);
        } else {
            add(MA_CLICK, PH_FLOOR, 100);
            for (char c : {'Q', 'E'}) add(MA_KEY, -1, 0)->key = c;
            add(MA_DRAG, PH_MARK, 100)->shift_mid = true;   // 08.11.2026: Shift lifts no arrival (as the drag without it)
        }
        add(MA_ESC, k.mid, 100);
        add(MA_RMB, k.mid, 100);
        if (k.find == MF_DOOR) {   // s1_fix (ux4): the aim's drag from a press on the floor elsewhere, too
            add(MA_ESC, PH_FLOOR, 100);
            add(MA_RMB, PH_FLOOR, 100);
        }
        return g;
    }
    for (int h : k.hover) add(MA_HOVER, h, 0);
    for (int h : k.move)
        for (int s : {10, 100, 500}) add(MA_DRAG, h, s);
    for (int h : k.turn) {
        for (int s : {0, 128, 512}) add(MA_TURN, h, s);
        add(MA_TURN, h, 0)->shift = true;
    }
    for (bool panel : {false, true})
        for (char c : {'Q', 'E'}) {
            ManipGesture* x = add(MA_KEY, -1, 0);
            x->key = c;
            x->panel = panel;
        }
    for (char c : {'Q', 'E'}) {
        ManipGesture* x = add(MA_KEY, -1, 0);
        x->key = c;
        x->ctrl = true;
    }
    for (int w : {1, -1}) {
        ManipGesture* x = add(MA_WHEEL, -1, 0);
        x->wheel = w;
        x->ctrl = true;
    }
    add(MA_ESC, k.mid, 100);
    add(MA_RMB, k.mid, 100);
    // s1_fix (S1C-1): E in the middle of the square's drag - one record turns as it moves, in the drag's step (a group: kept)
    if (k.what >= 0) add(MA_DRAG, k.mid, 100)->key = 'E';
    // 02.11.2026 (S1.2, F3): the up arrow a little (within 200 mm of the floor): an actor stays on the floor, a lamp moves
    if (k.find == MF_ACTOR || k.find == MF_LAMP) add(MA_DRAG, PH_AX1, 10)->px = 10;
    // 08.11.2026 (S1 rest): Shift in the middle of a drag of the mark or the square - up / down; let go before the button - it
    // stays where it was (as let go after it); the square with Shift from the press
    if (k.find == MF_RECORD || k.find == MF_TWO || k.find == MF_ACTOR || k.find == MF_LAMP) {
        add(MA_DRAG, PH_MARK, 100)->shift_mid = true;
        add(MA_DRAG, PH_MARK, 100)->shift_off = true;
        add(MA_DRAG, PH_SQUARE, 100)->shift = true;
        add(MA_DRAG, PH_SQUARE, 100)->shift_mid = true;
        add(MA_DRAG, PH_SQUARE, 100)->shift_off = true;
    }
    if (k.find == MF_RECORD || k.find == MF_ACTOR)   // far enough up for an enemy's floor (200 mm) and an item's (425)
        for (bool off : {false, true}) {
            ManipGesture* x = add(MA_DRAG, PH_MARK, 100);
            x->px = 120;
            (off ? x->shift_off : x->shift_mid) = true;
        }
    return g;
}

static std::string manip_gesture_name(const ManipGesture& x) {
    switch (x.act) {
    case MA_HOVER: return strfmt("hover %s", kManipHandle[x.h]);
    case MA_DRAG: {   // 08.11.2026: one name of the parts (the earlier gestures read as they did)
        std::string t = strfmt("drag %s", kManipHandle[x.h]);
        if (x.px != 40) t += strfmt(" %d px", x.px);
        t += strfmt(", step %d mm", x.step);
        if (x.key) t += strfmt(", %c in the middle", x.key);
        else if (x.shift_off) t += ", Shift in the middle, let go before the button";
        else if (x.shift_mid) t += ", Shift in the middle";
        else if (x.shift) t += ", Shift";
        return t;
    }
    case MA_CLICK: return strfmt("click %s, step %d mm", kManipHandle[x.h], x.step);
    case MA_TURN: return strfmt("drag %s, turn step %d%s", kManipHandle[x.h], x.step, x.shift ? ", Shift" : "");
    case MA_ESC: return strfmt("drag %s, Esc in the middle", kManipHandle[x.h]);
    case MA_RMB: return strfmt("drag %s, right press in the middle", kManipHandle[x.h]);
    case MA_KEY: return strfmt("%s%c over the %s", x.ctrl ? "Ctrl+" : "", x.key, x.panel ? "panel" : "view");
    case MA_WHEEL: return strfmt("Ctrl+wheel %s over the view", x.wheel > 0 ? "up" : "down");
    }
    return "?";
}

struct ManipProbe {
    int kind = -1;
    ManipSeen seen;
    std::vector<ManipGesture> gs;
    size_t g = 0;                      // the gesture running
    int phase = 0, at = 0, last_undo = 0;
    std::string log, line, name;
    int snap_move0 = 0, snap_turn0 = 0;
    int pick = -1, pick2 = -1;         // the edit sheets: the record(s)
    std::string key;                   // the script: the line
    size_t undo0 = 0;
    bool unsaved0 = false;
    std::string mm_start, turn_start;
    // the gesture running: the screen point (and the drag), the state before it, what the view said in it
    float p[2] = {}, d[2] = {40, -40};
    std::string mm0, turn0;
    size_t u0 = 0;
    bool unsaved_before = false;
    int hot = -1, mode = -1, mode2 = -1, mode3 = -1;
    int coll[3] = {-1, -1, -1};          // S1.3: the floor or wall picked (kind, row, index)
    const DiscFile* door_from = nullptr; // S1.3: the door's room, the room it leads to, its line; the arrival at the start
    const DiscFile* door_to = nullptr;
    std::string door_key;
    bool door_placed = false;
    float door_at[3] = {};
    int door_turn = 0, restart = -1;
};

static float manip_seg(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / l2 : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    return hypotf(px - (ax + t * dx), py - (ay + t * dy));
}

// how far a point is from what lights up under the mouse (the square, the axes, the ring, the points, the zone's handles)
static float manip_clear(const ManipSeen& s, float x, float y) {
    float c = 1e9f;
    auto box = [&](float bx, float by) { c = std::min(c, std::max(fabsf(x - bx), fabsf(y - by)) - 8.0f); };
    if (s.gz_ok) {
        box(s.so[0], s.so[1]);
        for (int k = 0; k < 3; k++) c = std::min(c, manip_seg(x, y, s.so[0], s.so[1], s.tip[k][0], s.tip[k][1]) - 8.0f);
        for (size_t k = 0; k + 1 < s.ring.size(); k++) c = std::min(c, manip_seg(x, y, s.ring[k].x, s.ring[k].y, s.ring[k + 1].x, s.ring[k + 1].y) - 7.0f);
    }
    for (auto& q : s.psc) box(q[0], q[1]);
    if (s.q_ok) {
        box(s.qc[0], s.qc[1]);
        for (int k = 0; k < 4; k++) box(s.qs[k][0], s.qs[k][1]);
    }
    return c;
}

static bool manip_in_quad(const float q[4][2], float x, float y) {
    int pos = 0, neg = 0;
    for (int k = 0; k < 4; k++) {
        const float* a = q[k];
        const float* b = q[(k + 1) & 3];
        const float c = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
        if (c > 0) pos++;
        else if (c < 0) neg++;
    }
    return !(pos && neg);
}

static std::string manip_key(const ScriptAtom& a) { return a.old >= 0 ? strfmt("@%04X", (unsigned)a.old) : strfmt("#%d", a.nid); }

static void manip_atoms(const ScnNode& n, std::vector<int>& out) {   // every atom of a node and its blocks (atoms_of of ui_scenario.cpp)
    if (n.atom >= 0) out.push_back(n.atom);
    if (n.atom2 >= 0) out.push_back(n.atom2);
    for (int c : n.cond) out.push_back(c);
    for (auto& x : n.a) manip_atoms(x, out);
    for (auto& x : n.b) manip_atoms(x, out);
}

static std::vector<int> manip_event_atoms(const RoomEdit& E, int r) {
    std::vector<int> ids;
    if (r >= 0 && r < (int)E.scn.regions.size())
        for (auto& n : E.scn.regions[r].nodes) manip_atoms(n, ids);
    return ids;
}

static float manip_rd(const ScriptAtom& a, int at) { return at >= 0 && at + 1 < (int)a.b.size() ? (float)s16(&a.b[at]) : 0.0f; }

void App::manip_seen_edit(bool hovered, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1, int hot, bool gz_ok, const float so[2],
                          const float tip[3][2], const std::vector<ImVec2>& ring, float len_mm, bool can_turn, int turn) {
    if (!manip_) return;
    ManipSeen& s = manip_.probe->seen;
    s = ManipSeen();
    s.frame = frame_no;
    s.hovered = hovered;
    s.gz_ok = gz_ok;
    s.can_turn = can_turn;
    s.hot = hot;
    s.turn = turn;
    s.img[0] = img_x; s.img[1] = img_y;
    s.r0[0] = r0.x; s.r0[1] = r0.y; s.r1[0] = r1.x; s.r1[1] = r1.y;
    s.so[0] = so[0]; s.so[1] = so[1];
    for (int k = 0; k < 3; k++) { s.tip[k][0] = tip[k][0]; s.tip[k][1] = tip[k][1]; }
    s.len = len_mm;
    s.ring = ring;
}

void App::manip_seen_scn(bool hovered, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1, int hot, bool gz_ok, const float so[2],
                         const float tip[3][2], const std::vector<ImVec2>& ring, float len_mm, bool can_turn, bool q_ok, const float qs[4][2],
                         const float qc[2], const std::vector<std::array<float, 2>>& psc) {
    if (!manip_) return;
    manip_seen_edit(hovered, img_x, img_y, r0, r1, hot, gz_ok, so, tip, ring, len_mm, can_turn, -1);
    ManipSeen& s = manip_.probe->seen;
    s.q_ok = q_ok;
    for (int k = 0; k < 4; k++) { s.qs[k][0] = qs[k][0]; s.qs[k][1] = qs[k][1]; }
    s.qc[0] = qc[0]; s.qc[1] = qc[1];
    s.psc = psc;
}

void App::manip_seen_own(bool hovered, float img_x, float img_y, float vw, float vh, int hot, int mode, const std::vector<std::array<float, 3>>& pts,
                         const std::vector<ImVec2>& ring, const float* so) {
    if (!manip_) return;
    ManipSeen& s = manip_.probe->seen;
    s = ManipSeen();
    s.frame = frame_no;
    s.hovered = hovered;
    s.own = true;
    s.hot = hot;
    s.own_mode = mode;
    s.img[0] = s.r0[0] = img_x;
    s.img[1] = s.r0[1] = img_y;
    s.r1[0] = img_x + vw;
    s.r1[1] = img_y + vh;
    s.pts = pts;
    if (so) {   // the ring about a middle (no arrows: the tips at the middle)
        s.gz_ok = s.can_turn = true;
        s.so[0] = so[0];
        s.so[1] = so[1];
        for (int k = 0; k < 3; k++) { s.tip[k][0] = so[0]; s.tip[k][1] = so[1]; }
        s.ring = ring;
    }
}

void App::manip_probe_tick() {
    if (manip_arg_.empty() || manip_step_ >= 100) return;
    if (!manip_) {
        manip_.probe = std::make_shared<ManipProbe>();
        manip_step_ = 1;
        for (int k = 0; k < (int)manip_kinds().size(); k++)
            if (manip_arg_ == manip_kinds()[k].name) manip_.probe->kind = k;
        manip_.probe->snap_move0 = snap_move_;
        manip_.probe->snap_turn0 = snap_turn_;
    }
    ManipProbe& P = *manip_.probe;
    auto say = [&](const std::string& t) {
        P.log += t;
        write_text(u8path(shot_path + ".manip.txt"), P.log);
    };
    auto next = [&](int ph) { P.phase = ph; P.at = frame_no; };
    auto finish = [&]() {
        snap_move_ = P.snap_move0;
        snap_turn_ = P.snap_turn0;
        manip_step_ = 98;
        P.at = frame_no;
    };
    if (manip_step_ == 98) {   // the mouse away (manip_probe_feed), then the shot
        if (frame_no - P.at >= 3) manip_step_ = 100;
        return;
    }
    if (P.kind < 0) {
        say("--manip-probe " + manip_arg_ + ": not a kind (enemy, item, piece, group, actor, lamp, zone, side, cam, floor, wall, door)\n");
        finish();
        return;
    }
    if (frame_no > 9000) {
        say(strfmt("FAIL: timed out at gesture %d\n", (int)P.g + 1));
        finish();
        return;
    }
    const ManipKind& KR = manip_kinds()[P.kind];
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (!L || !L->c.is_room) {
        if (frame_no > shot_after) { say("not a room (--select)\n"); finish(); }
        return;
    }
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    const bool own = KR.what == -2;   // 02.11.2026 (S1.3): cameras, collision, a door's arrival
    const bool scn = KR.what == -1;
    const int what = std::max(0, KR.what);
    json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
    const ManipSeen& s = P.seen;
    const int f = frame_no - P.at;
    const char* rk = what == 2 ? "ry" : "rotation";

    // ---- the object's state as text: mm (x, y down, z) and turn (4096 a turn); a group - both of it, a zone - its corners
    auto find_atom = [&]() -> const ScriptAtom* {
        for (const ScriptAtom& a : E.scn_atoms)
            if (a.kind == ScriptAtom::OP && manip_key(a) == P.key) return &a;
        return nullptr;
    };
    auto rec_mm = [&](int i) {
        float x, y, z;
        if (i < 0 || i >= (int)arr.size() || !placement_point(arr[i], what == 1, x, y, z)) return std::string("?");
        return strfmt("%ld %ld %ld", lroundf(x), lroundf(y), lroundf(z));
    };
    auto rec_turn = [&](int i) {
        if (i < 0 || i >= (int)arr.size()) return std::string("?");
        if (what == 1) return i == edit_sel_ && s.turn >= 0 ? std::to_string(s.turn) : std::string("?");   // an item's: as the view shows it
        const json& e = arr[i];
        return e.count(rk) && e[rk].is_number() ? std::to_string(e[rk].get<int>() & 4095) : std::string("-");
    };
    // S1.3: a camera's eye and target, a floor's or wall's rectangle (and the heights), the arrival; the section's bytes as a hash
    auto hash = [](const Bytes& b) {
        uint32_t h = 2166136261u;
        for (uint8_t v : b) h = (h ^ v) * 16777619u;
        return h;
    };
    auto own_mm = [&]() -> std::string {
        if (KR.find == MF_CAM) {
            if (P.pick < 0 || (size_t)(P.pick + 1) * 68 > E.cams.size()) return "no camera";
            const uint8_t* p = &E.cams[(size_t)P.pick * 68];
            return strfmt("eye %d %d %d, target %d %d %d, bytes %08X", s16(p + 52), s16(p + 54), s16(p + 56), s16(p + 44), s16(p + 46), s16(p + 48),
                          hash(E.cams));
        }
        if (KR.find == MF_DOOR) {
            if (!door_pick_.on) return "no pick";
            if (!door_pick_.placed) return "not placed";
            return strfmt("%.0f %.0f %.0f", door_pick_.at[0], door_pick_.at[1], door_pick_.at[2]);
        }
        Collision c;
        if (E.coll.size() < 272 || !parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), c)) return "no collision";
        const int* k = P.coll;
        if (k[1] < 0 || k[1] > 16) return "none";
        if (k[0] == 0) {
            if (k[2] < 0 || k[2] >= (int)c.floors[k[1]].size()) return "gone";
            const FloorRec& fr = c.floors[k[1]][k[2]];
            return strfmt("%d %d %d %d, heights %d %d %d %d, bytes %08X", fr.x, fr.z, fr.sx, fr.sz, fr.h[0], fr.h[1], fr.h[2], fr.h[3], hash(E.coll));
        }
        if (k[2] < 0 || k[2] >= (int)c.walls[k[1]].size()) return "gone";
        const WallRec& w = c.walls[k[1]][k[2]];
        return strfmt("%d %d %d %d, bytes %08X", w.x, w.z, w.sx, w.sz, hash(E.coll));
    };
    auto coll_text = [&](const int* k) { return k[0] < 0 ? std::string("none") : strfmt("%s %d %d", k[0] ? "wall" : "floor", k[1], k[2]); };
    auto mm = [&]() {
        if (own) return own_mm();
        if (!scn) return P.pick2 >= 0 ? "#" + std::to_string(P.pick) + " " + rec_mm(P.pick) + ", #" + std::to_string(P.pick2) + " " + rec_mm(P.pick2)
                                      : rec_mm(P.pick);
        const ScriptAtom* a = find_atom();
        if (!a) return std::string("no line");
        const int q = scn_quad_at(*a);
        if (q >= 0) {
            std::string t;
            for (int k = 0; k < 4; k++) t += strfmt(k ? ", %.0f %.0f" : "%.0f %.0f", manip_rd(*a, q + k * 4), manip_rd(*a, q + k * 4 + 2));
            return t;
        }
        const auto ps = scn_points(*a);
        if (ps.empty() || ps[0].atom >= 0) return std::string("no point");
        return strfmt("%.0f %.0f %.0f", manip_rd(*a, ps[0].at), manip_rd(*a, ps[0].at + 2), manip_rd(*a, ps[0].at + 4));
    };
    auto turn = [&]() {
        if (own) return KR.find == MF_DOOR && door_pick_.on ? std::to_string(door_pick_.turn) : std::string("-");
        if (!scn) return P.pick2 >= 0 ? rec_turn(P.pick) + ", " + rec_turn(P.pick2) : rec_turn(P.pick);
        const ScriptAtom* a = find_atom();
        if (!a) return std::string("no line");
        const auto ps = scn_points(*a);
        if (ps.empty() || ps[0].turn_at < 0 || ps[0].atom >= 0) return std::string("-");
        return std::to_string((int)le16(&a->b[ps[0].turn_at]) & 4095);
    };
    auto picked_now = [&]() {
        if (own)
            return KR.find == MF_CAM ? (cams_sel_ >= 0 ? strfmt("camera record %d", cams_sel_) : std::string("none"))
                 : KR.find == MF_DOOR ? std::string(door_pick_.on ? "the arrival" : "no pick")
                                      : coll_text(coll_pick_);
        if (scn) return E.scn_sel;
        std::string t = edit_sel_ >= 0 ? "#" + std::to_string(edit_sel_) : std::string("none");
        if (!edit_group_.empty()) t += strfmt(" (a group of %d)", (int)edit_group_.size());
        return t;
    };
    auto pick_again = [&]() {
        if (own) {
            if (KR.find == MF_CAM) cams_sel_ = P.pick;
            else if (KR.find != MF_DOOR) {
                memcpy(coll_pick_, P.coll, sizeof(P.coll));
                coll_pick_f_ = L->c.file;
            }
            return;
        }
        if (scn) {
            E.scn_sel = P.key;
            scenario_refresh(*L);
            return;
        }
        edit_file_ = L->c.file;
        edit_items_ = what;
        std::vector<int> g = {P.pick};
        if (P.pick2 >= 0) g.push_back(P.pick2);
        pick_set(g, P.pick);
        placement_refresh(*L, what);
    };
    std::string picked0;   // what the probe picked, as picked_now says it
    if (P.phase >= 3) {
        picked0 = scn ? P.key : "#" + std::to_string(P.pick);
        if (P.pick2 >= 0) picked0 += " (a group of 2)";
        if (own)
            picked0 = KR.find == MF_CAM ? strfmt("camera record %d", P.pick) : KR.find == MF_DOOR ? std::string("the arrival") : coll_text(P.coll);
    }

    // ---- where the handles are (image px): the marks a press picks, a free spot of a mark or a zone, the handle's point
    auto edit_marks = [&](int i, std::vector<std::array<float, 2>>& out) {   // the foot, the middle and the top of the post (pick_at)
        float x, y, z;
        if (i < 0 || i >= (int)arr.size() || !placement_point(arr[i], what == 1, x, y, z)) return;
        for (float up : {0.0f, what == 1 ? 300.0f : 900.0f, what == 1 ? 600.0f : what == 2 ? 900.0f : 1800.0f}) {
            float sx, sy;
            if (v3d_.project(x, y - up, z, sx, sy)) out.push_back({sx, sy});
        }
    };
    auto scn_marks = [&](int i, std::vector<std::array<float, 2>>& out) {   // a line's points: the foot, the middle and the top (mark_at)
        const ScriptAtom& a = E.scn_atoms[i];
        if (a.kind != ScriptAtom::OP || a.b.empty()) return;
        for (const ScnPoint& p : scn_points(a)) {
            const ScriptAtom& h = p.atom >= 0 && p.atom < (int)E.scn_atoms.size() ? E.scn_atoms[p.atom] : a;
            const float x = manip_rd(h, p.at), y = manip_rd(h, p.at + 2), z = manip_rd(h, p.at + 4);
            for (float up : {0.0f, p.turn_at >= 0 ? 900.0f : 300.0f, p.turn_at >= 0 ? 1800.0f : 600.0f}) {
                float sx, sy;
                if (v3d_.project(x, y - up, z, sx, sy)) out.push_back({sx, sy});
            }
        }
    };
    const float vw = s.r1[0] - s.r0[0], vh = s.r1[1] - s.r0[1];
    auto in_view = [&](float x, float y) { return x >= 4 && y >= 4 && x <= vw - 4 && y <= vh - 4; };
    // a spot near the object's marks, nearer to them than to any other mark, clear of every handle: a press there picks the
    // object and drags it by its mark
    auto mark_spot = [&](float out[2]) {
        std::vector<std::array<float, 2>> mine, other;
        if (scn) {
            for (int i : manip_event_atoms(E, E.scn_ev)) {
                if (i < 0 || i >= (int)E.scn_atoms.size()) continue;
                scn_marks(i, manip_key(E.scn_atoms[i]) == P.key ? mine : other);
            }
        } else {
            for (int i = 0; i < (int)arr.size(); i++) {
                const json& e = arr[i];
                if (e.value("removed", false) || (what == 2 && (!e.value("placed", false) || e.value("lead", i) != i))) continue;
                edit_marks(i, i == P.pick || i == P.pick2 ? mine : other);
            }
        }
        float best = 2.0f;
        bool found = false;
        for (auto& a : mine)
            for (float r : {11.0f, 14.0f})
                for (int k = 0; k < 16; k++) {
                    const float x = a[0] + r * cosf(k * 0.39269908f), y = a[1] + r * sinf(k * 0.39269908f);
                    if (!in_view(x, y)) continue;
                    float dm = 1e9f, dother = 1e9f;
                    for (auto& m : mine) dm = std::min(dm, hypotf(x - m[0], y - m[1]));
                    for (auto& o : other) dother = std::min(dother, hypotf(x - o[0], y - o[1]));
                    if (dm > 16.0f || dother <= dm + 2.0f) continue;
                    const float c = manip_clear(s, x, y);
                    if (c > best) { best = c; out[0] = x; out[1] = y; found = true; }
                }
        return found;
    };
    // a spot inside the zone, clear of its handles, no point of the event within 20 px: a press there drags the zone
    auto area_spot = [&](float out[2]) {
        std::vector<std::array<float, 2>> pts;
        for (int i : manip_event_atoms(E, E.scn_ev))
            if (i >= 0 && i < (int)E.scn_atoms.size()) scn_marks(i, pts);
        float best = 2.0f;
        bool found = false;
        for (int k = 0; k < 4; k++)
            for (int e = 0; e < 2; e++) {
                const float tx = e ? (s.qs[k][0] + s.qs[(k + 1) & 3][0]) * 0.5f : s.qs[k][0], ty = e ? (s.qs[k][1] + s.qs[(k + 1) & 3][1]) * 0.5f : s.qs[k][1];
                for (float fr : {0.35f, 0.5f, 0.65f}) {
                    const float x = s.qc[0] + (tx - s.qc[0]) * fr, y = s.qc[1] + (ty - s.qc[1]) * fr;
                    if (!in_view(x, y) || !manip_in_quad(s.qs, x, y)) continue;
                    bool near_pt = false;
                    for (auto& q : pts) near_pt = near_pt || hypotf(x - q[0], y - q[1]) < 20.0f;
                    if (near_pt) continue;
                    const float c = manip_clear(s, x, y);
                    if (c > best) { best = c; out[0] = x; out[1] = y; found = true; }
                }
            }
        return found;
    };
    // S1.3: a handle the view handed over by its id; a floor spot well away from the arrival (a press there places it again)
    auto own_pt = [&](int id, float out[2]) {
        for (auto& q : s.pts)
            if ((int)q[0] == id) { out[0] = q[1]; out[1] = q[2]; return true; }
        return false;
    };
    auto floor_spot = [&](float out[2]) {
        float foot[2], post[2], o[3], d[3], p[3];
        if (!own_pt(2, foot) || !own_pt(1, post)) return false;
        for (int r = 4; r <= 14; r++)
            for (int k = 0, n = r * 8; k < n; k++) {
                const float x = vw / 2 + cosf(k * 6.2831853f / n) * r * vw / 32, y = vh / 2 + sinf(k * 6.2831853f / n) * r * vh / 32;
                if (!in_view(x, y) || !in_view(x + 40, y - 40) || y < 80 || y > vh - 80) continue;
                if (hypotf(x - foot[0], y - foot[1]) < 150 || hypotf(x - post[0], y - post[1]) < 150) continue;
                if (v3d_.ray(x, y, o, d) && floor_hit(L->c.room, o, d, p)) { out[0] = x; out[1] = y; return true; }
            }
        return false;
    };
    auto handle_pt = [&](int h, float out[2]) {
        bool ok = false;
        if (s.own && h != PH_RING) {
            switch (h) {
            case PH_EYE: ok = own_pt(P.pick * 2 + 1, out); break;
            case PH_TARGET: ok = own_pt(P.pick * 2 + 2, out); break;
            case PH_BODY: ok = own_pt(10, out); break;
            case PH_C0: ok = own_pt(20, out); break;
            case PH_EDGE0: ok = own_pt(30, out); break;
            case PH_KNOB0: ok = own_pt(40, out); break;
            case PH_MARK: ok = own_pt(1, out); break;
            case PH_FLOOR: ok = floor_spot(out); break;
            default: break;
            }
            return ok && in_view(out[0], out[1]);
        }
        switch (h) {
        case PH_AX0: case PH_AX1: case PH_AX2:
            if ((ok = s.gz_ok)) {
                const int k = h - PH_AX0;
                out[0] = s.so[0] + (s.tip[k][0] - s.so[0]) * 0.55f;
                out[1] = s.so[1] + (s.tip[k][1] - s.so[1]) * 0.55f;
            }
            break;
        case PH_SQUARE:
            if ((ok = s.gz_ok)) { out[0] = s.so[0]; out[1] = s.so[1]; }
            break;
        case PH_RING: {   // the middle of the ring's piece farthest from the axes
            float best = -1;
            if (s.gz_ok)
                for (size_t k = 0; k + 1 < s.ring.size(); k++) {
                    const float x = (s.ring[k].x + s.ring[k + 1].x) * 0.5f, y = (s.ring[k].y + s.ring[k + 1].y) * 0.5f;
                    if (!in_view(x, y)) continue;
                    float dax = 1e9f;
                    for (int j = 0; j < 3; j++) dax = std::min(dax, manip_seg(x, y, s.so[0], s.so[1], s.tip[j][0], s.tip[j][1]));
                    dax = std::min(dax, std::max(fabsf(x - s.so[0]), fabsf(y - s.so[1])));
                    if (dax > best) { best = dax; out[0] = x; out[1] = y; ok = true; }
                }
            break;
        }
        case PH_MARK: ok = s.gz_ok && mark_spot(out); break;
        case PH_MIDDLE:
            if ((ok = s.q_ok)) { out[0] = s.qc[0]; out[1] = s.qc[1]; }
            break;
        case PH_AREA: ok = s.q_ok && area_spot(out); break;
        case PH_C0: case PH_C1: case PH_C2: case PH_C3:
            if ((ok = s.q_ok)) { out[0] = s.qs[h - PH_C0][0]; out[1] = s.qs[h - PH_C0][1]; }
            break;
        case PH_S0: case PH_S1: case PH_S2: case PH_S3:   // S37c: a side's dot, its middle
            if ((ok = s.q_ok)) {
                const int k = h - PH_S0, j = (k + 1) & 3;
                out[0] = (s.qs[k][0] + s.qs[j][0]) * 0.5f;
                out[1] = (s.qs[k][1] + s.qs[j][1]) * 0.5f;
            }
            break;
        default: break;
        }
        return ok && in_view(out[0], out[1]);
    };
    auto panel_pt = [&](float out[2]) {   // the middle of the panel next to the view (its child window "place")
        ImGuiContext& g = *GImGui;
        for (int i = 0; i < g.Windows.Size; i++) {
            const ImGuiWindow* w = g.Windows[i];
            const char* n = strstr(w->Name, "/place_");
            if (w->WasActive && n && !strchr(n + 1, '/')) {   // the panel itself, not a child of it
                out[0] = w->Pos.x + w->Size.x * 0.5f;
                out[1] = w->Pos.y + w->Size.y * 0.5f;
                return true;
            }
        }
        return false;
    };

    switch (P.phase) {
    case 0: {   // the sheet, the object
        if (frame_no < std::max(60, shot_after - 600)) return;
        if (sel_.k != KR.sheet) {
            if (f > 90) { say(strfmt("%s: the sheet did not open\n", L->c.file->stem.c_str())); finish(); return; }
            if (f == 0 || f % 30 == 0) { select(Sel{L->c.file, KR.sheet, -1, -1}); open_req_ = L->c.file; }
            return;
        }
        if (own && KR.find == MF_CAM) {   // S1.3: the first fixed camera (type 1, its eye not its target): its first record
            int first = -1;
            for (size_t i = 0; (i + 1) * 68 <= E.cams.size() && first < 0; i++) {
                const uint8_t* p = &E.cams[i * 68];
                if (p[0] == 1 && (s16(p + 52) != s16(p + 44) || s16(p + 54) != s16(p + 46) || s16(p + 56) != s16(p + 48))) first = (int)i;
            }
            if (first < 0) {
                say(strfmt("--manip-probe cam: %s has no fixed camera\n", L->c.file->stem.c_str()));
                finish();
                return;
            }
            P.pick = first;
            cams_sel_ = first;
            say(strfmt("--manip-probe cam: %s, Cameras, record %d (camera %d)\n", L->c.file->stem.c_str(), first, E.cams[(size_t)first * 68 + 2]));
            next(1);
            return;
        }
        if (own && KR.find != MF_DOOR) {   // S1.3: the first floor (wall) of the section, by rows
            Collision c;
            if (E.coll.size() < 272 || !parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), c)) {
                say(strfmt("--manip-probe %s: %s has no collision\n", KR.name, L->c.file->stem.c_str()));
                finish();
                return;
            }
            const int kind = KR.find == MF_WALL ? 1 : 0;
            for (int r = 0; r < 17 && P.coll[0] < 0; r++)
                if (!(kind ? c.walls[r].empty() : c.floors[r].empty())) { P.coll[0] = kind; P.coll[1] = r; P.coll[2] = 0; }
            if (P.coll[0] < 0) {
                say(strfmt("--manip-probe %s: %s has no %s\n", KR.name, L->c.file->stem.c_str(), kind ? "wall" : "floor"));
                finish();
                return;
            }
            memcpy(coll_pick_, P.coll, sizeof(P.coll));
            coll_pick_f_ = L->c.file;
            say(strfmt("--manip-probe %s: %s, Collision, %s 0 of row %d\n", KR.name, L->c.file->stem.c_str(), kind ? "wall" : "floor", P.coll[1]));
            next(1);
            return;
        }
        if (own) {   // S1.3: the room's first door: its arrival picked in the room it leads to
            if (!scenario_sync(*L) || E.scn_atoms.empty()) {
                if (f > 300) { say(strfmt("%s: the script did not read\n", L->c.file->stem.c_str())); finish(); }
                return;
            }
            const ScriptAtom* door = nullptr;
            for (const ScriptAtom& a : E.scn_atoms)
                if (!door && door_line(a)) door = &a;
            const DiscFile* to = door ? room_file(le16(&door->b[28])) : nullptr;
            if (!to) {
                say(strfmt("--manip-probe door: %s has no door to a room\n", L->c.file->stem.c_str()));
                finish();
                return;
            }
            P.door_from = L->c.file;
            P.door_to = to;
            P.door_key = scn_key(*door);
            door_pick_begin(P.door_from, P.door_key, to, false);
            if (!door_pick_.on) {
                say("--manip-probe door: the pick did not start\n");
                finish();
                return;
            }
            say(strfmt("--manip-probe door: %s, Script, door %s -> %s, its arrival\n", P.door_from->stem.c_str(), P.door_key.c_str(), to->stem.c_str()));
            next(1);
            return;
        }
        if (scn) {
            if (E.scn_atoms.empty() || E.scn.regions.empty()) {
                if (f > 300) { say(strfmt("%s: the script did not read\n", L->c.file->stem.c_str())); finish(); }
                return;
            }
            int found = -1, reg = -1;
            for (int i = 0; i < (int)E.scn_atoms.size() && found < 0; i++) {
                const ScriptAtom& a = E.scn_atoms[i];
                if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
                bool ok = false;
                if (KR.find == MF_ZONE) ok = scn_quad_at(a) >= 0;
                else {
                    const auto ps = scn_points(a);
                    if (ps.empty() || ps[0].atom >= 0) continue;
                    ok = KR.find == MF_ACTOR ? a.b[0] == 0x20 && ps[0].turn_at >= 0 : a.b[0] == 0x5F && a.b.size() > 2 && a.b[2] == 0;
                }
                if (!ok) continue;
                for (int r = 0; r < (int)E.scn.regions.size() && reg < 0; r++) {
                    if (E.scn.regions[r].subs.empty()) continue;
                    const std::vector<int> ids = manip_event_atoms(E, r);
                    if (std::find(ids.begin(), ids.end(), i) != ids.end()) reg = r;
                }
                if (reg >= 0) found = i;
            }
            if (found < 0) {
                say(strfmt("--manip-probe %s: %s has no %s line in an event\n", KR.name, L->c.file->stem.c_str(),
                           KR.find == MF_ACTOR ? "actor (20)" : KR.find == MF_LAMP ? "lamp (5F mode 0)" : "zone"));
                finish();
                return;
            }
            P.key = manip_key(E.scn_atoms[found]);
            E.scn_ev = reg;
            E.scn_sel = P.key;
            scenario_refresh(*L);
            say(strfmt("--manip-probe %s: %s, Script, line %s (%02X) of event %d (sub %d)\n", KR.name, L->c.file->stem.c_str(), P.key.c_str(),
                       E.scn_atoms[found].b[0], reg, E.scn.regions[reg].subs[0]));
        } else {
            std::vector<int> g;
            const size_t want = KR.find == MF_TWO ? 2 : 1;
            for (int i = 0; i < (int)arr.size() && g.size() < want; i++) {
                const json& e = arr[i];
                float x, y, z;
                if (e.value("removed", false) || !placement_point(e, what == 1, x, y, z)) continue;
                if (what == 2 && (!e.value("placed", false) || e.value("lead", i) != i)) continue;
                g.push_back(i);
            }
            if (g.size() < want) {
                say(strfmt("--manip-probe %s: %s has fewer than %d placed %s\n", KR.name, L->c.file->stem.c_str(), (int)want,
                           what == 1 ? "items" : what == 2 ? "pieces" : "enemies"));
                finish();
                return;
            }
            P.pick = g[0];
            P.pick2 = g.size() > 1 ? g[1] : -1;
            pick_again();
            say(strfmt("--manip-probe %s: %s, %s, %s #%d%s\n", KR.name, L->c.file->stem.c_str(), what == 1 ? "Items" : what == 2 ? "Placed pieces" : "Enemies",
                       what == 1 ? "item" : what == 2 ? "piece" : "enemy", P.pick, P.pick2 >= 0 ? strfmt(" and #%d", P.pick2).c_str() : ""));
        }
        next(1);
        return;
    }
    case 1:   // the view drew the manipulator: the mouse onto it, F (manip_probe_feed)
        if (f < 3 || s.frame < frame_no - 2) {
            if (f > 300) { say("the view showed no manipulator\n"); finish(); }
            return;
        }
        P.p[0] = (s.r0[0] + s.r1[0]) * 0.5f;
        P.p[1] = (s.r0[1] + s.r1[1]) * 0.5f;
        next(2);
        return;
    case 2:   // F pressed at f 2: the view on the object
        // S1.3: the door: no F; the arrival at the first pixel of the floor around the view's middle (as --door-probe)
        if (own && KR.find == MF_DOOR && f == 20) {
            const float w = s.r1[0] - s.r0[0], h = s.r1[1] - s.r0[1];
            bool ok = false;
            for (int r = 0; r <= 14 && !ok; r++)
                for (int k = 0, n = std::max(1, r * 8); k < n && !ok; k++)
                    ok = door_pick_place(L->c, w / 2 + cosf(k * 6.2831853f / n) * r * w / 32, h / 2 + sinf(k * 6.2831853f / n) * r * h / 32);
            if (!ok) { say("no floor under the view\n"); finish(); return; }
            P.door_placed = true;
            for (int k = 0; k < 3; k++) P.door_at[k] = door_pick_.at[k];
            P.door_turn = door_pick_.turn;
        }
        if (f < 40) return;
        P.mm_start = mm();
        P.turn_start = turn();
        P.undo0 = E.undo.size();
        P.unsaved0 = E.unsaved();
        say(strfmt("start: mm %s | turn %s | unsaved %d | undo %d | the view's step %d mm, turn step %d | handles shown: %s\n", P.mm_start.c_str(),
                   P.turn_start.c_str(), (int)P.unsaved0, (int)P.undo0, P.snap_move0, P.snap_turn0,
                   s.gz_ok || s.q_ok || !s.pts.empty() ? (s.can_turn ? "yes, with the ring" : "yes") : "NO"));
        P.gs = manip_gestures(KR);
        P.g = 0;
        next(3);
        return;
    case 3: {   // the next gesture: the steps of the view's corner for it, its point, the state before it
        if (f < 2) return;
        if (P.g >= P.gs.size()) {
            say(strfmt("end: %d gestures; the state as at the start: %s; undo %d\n", (int)P.gs.size(),
                       mm() == P.mm_start && turn() == P.turn_start && E.unsaved() == P.unsaved0 ? "yes" : "NO", (int)E.undo.size()));
            finish();
            return;
        }
        const ManipGesture& x = P.gs[P.g];
        snap_move_ = x.act == MA_DRAG || x.act == MA_CLICK ? x.step : 100;
        snap_turn_ = x.act == MA_TURN ? x.step : 0;
        P.name = manip_gesture_name(x);
        float pt[2] = {0, 0};
        bool ok;
        if (x.act == MA_KEY || x.act == MA_WHEEL) {
            if (x.panel) ok = panel_pt(pt);
            else {   // the view's left middle, clear of the handles
                ok = vw > 100 && vh > 100;
                pt[0] = s.r0[0] + 40;
                pt[1] = (s.r0[1] + s.r1[1]) * 0.5f;
            }
        } else {
            ok = handle_pt(x.h, pt);
            pt[0] += s.img[0];
            pt[1] += s.img[1];
        }
        if (!ok) {
            say(P.name + ": not shown\n");
            P.g++;
            next(3);
            return;
        }
        P.p[0] = pt[0];
        P.p[1] = pt[1];
        P.d[0] = (float)x.px;
        P.d[1] = (float)-x.px;
        P.mm0 = mm();
        P.turn0 = turn();
        P.u0 = E.undo.size();
        P.unsaved_before = E.unsaved();
        P.hot = P.mode = P.mode2 = P.mode3 = -1;
        next(4);
        return;
    }
    case 4: {   // the gesture (manip_probe_feed); what the view says in it
        const ManipGesture& x = P.gs[P.g];
        const int eh = manip_.handle();   // 02.11.2026 (S1.1): the tool's handle as the gizmo_ number it was (1-6); S1.2: the
        const int mode = own ? s.own_mode : scn ? scn_gz_number(eh, true) : (eh >= MH_X && eh <= MH_CENTRE ? eh : 0);   // Script's as scn_gz_'s
        const bool drag = x.act == MA_DRAG || x.act == MA_TURN || x.act == MA_ESC || x.act == MA_RMB || x.act == MA_CLICK;
        if (x.act == MA_HOVER) {   // the mouse there since f 1: the view's frame 2 says what is hot
            if (f < 3) return;
            say(strfmt("%s: hot %d\n", P.name.c_str(), s.frame == frame_no - 1 ? s.hot : -1));
            P.g++;
            next(3);
            return;
        }
        if (drag) {
            if (f == 3) { P.hot = s.frame == frame_no - 1 ? s.hot : -1; P.mode = mode; }   // pressed at f 2
            if (f == 8) P.mode2 = mode;    // after Esc / the right press (f 7)
            if (f == 10) P.mode3 = mode;   // after the right button let go (f 9)
            if (f < 19) return;            // let go at f 14
        } else if (f < 9) return;          // the key at f 3
        std::vector<std::string> parts;   // "<gesture>: a | b | c"
        if (drag) {
            std::string h = strfmt("hot %d mode %d", P.hot, P.mode);
            if (x.act == MA_ESC) h += strfmt(", after Esc %d", P.mode2);
            if (x.act == MA_RMB) h += strfmt(", after the right press %d, let go %d", P.mode2, P.mode3);
            parts.push_back(h);
        }
        const std::string m1 = mm(), t1 = turn();
        parts.push_back("mm " + P.mm0 + (m1 == P.mm0 ? " kept" : " -> " + m1));
        parts.push_back("turn " + P.turn0 + (t1 == P.turn0 ? " kept" : " -> " + t1));
        parts.push_back(strfmt("unsaved %d -> %d", (int)P.unsaved_before, (int)E.unsaved()));
        parts.push_back(strfmt("undo %d -> %d", (int)P.u0, (int)E.undo.size()));
        if (E.undo.size() != P.u0) parts.back() += " \"" + (E.undo.empty() ? std::string() : E.undo.back().what) + "\"";
        if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            parts.push_back("a menu opened (closed by the probe)");
            ImGui::ClosePopupsExceptModals();
        }
        if (picked_now() != picked0) parts.push_back("picked now " + picked_now());
        std::string t = P.name + ": ";
        for (size_t k = 0; k < parts.size(); k++) t += (k ? " | " : "") + parts[k];
        P.line = t;
        P.last_undo = 0;
        next(5);
        return;
    }
    case 5:   // back through the history (one undo every 3 frames), the pick again
        if (f - P.last_undo < 3) return;
        if (own && KR.find == MF_DOOR) {   // S1.3: the arrival as at the start (the pick again, if it ended)
            if (!door_pick_.on) {
                if (P.restart < 0) {
                    door_pick_begin(P.door_from, P.door_key, P.door_to, false);
                    P.restart = f;
                } else if (f - P.restart > 300) {
                    say(P.line + " | NOT back: the pick did not start again\n");
                    finish();
                }
                return;
            }
            if (P.restart >= 0 && f - P.restart < 20) return;   // the room's view again
            P.restart = -1;
            door_pick_.placed = P.door_placed;
            for (int k = 0; k < 3; k++) door_pick_.at[k] = P.door_at[k];
            door_pick_.turn = P.door_turn;
            door_pick_.held = door_pick_.bar_press = false;
            door_pick_.why.clear();
        } else if (E.undo.size() > P.undo0) {
            hist_undo();
            P.last_undo = f;
            return;
        }
        if (picked_now() != picked0) {
            pick_again();
            P.last_undo = f;
            return;
        }
        {
            const bool back = mm() == P.mm_start && turn() == P.turn_start && E.unsaved() == P.unsaved0;
            say(P.line + (back ? " | undone\n" : " | NOT back: mm " + mm() + " | turn " + turn() + strfmt(" | unsaved %d\n", (int)E.unsaved())));
        }
        P.g++;
        next(3);
        return;
    default: return;
    }
}

void App::manip_probe_feed() {
    if (!manip_ || manip_step_ <= 0 || manip_step_ >= 100) return;
    ImGuiIO& io = ImGui::GetIO();
    if (manip_step_ == 98) { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); return; }   // done: the mouse away, the shot clean
    ManipProbe& P = *manip_.probe;
    const int f = frame_no + 1 - P.at;   // the frame about to run, as manip_probe_tick counts it
    if (P.phase == 2) {   // F with the mouse over the view (S1.3: not in a door's pick)
        const bool f_key = P.kind < 0 || manip_kinds()[P.kind].find != MF_DOOR;
        if (f == 1 || f == 2) io.AddMousePosEvent(P.p[0], P.p[1]);
        if (f == 2 && f_key) io.AddKeyEvent(ImGuiKey_F, true);
        if (f == 3 && f_key) io.AddKeyEvent(ImGuiKey_F, false);
        return;
    }
    if (P.phase != 4 || P.g >= P.gs.size()) return;
    const ManipGesture& x = P.gs[P.g];
    switch (x.act) {
    case MA_HOVER:
        if (f >= 1 && f <= 3) io.AddMousePosEvent(P.p[0], P.p[1]);
        return;
    case MA_DRAG: case MA_TURN: case MA_ESC: case MA_RMB:
        if (x.shift && f == 1) io.AddKeyEvent(ImGuiMod_Shift, true);
        if (f == 1 || f == 2) io.AddMousePosEvent(P.p[0], P.p[1]);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f >= 3 && f <= 12) io.AddMousePosEvent(P.p[0] + P.d[0] * (f - 2) / 10.0f, P.p[1] + P.d[1] * (f - 2) / 10.0f);
        if (x.act == MA_ESC && f == 7) io.AddKeyEvent(ImGuiKey_Escape, true);
        if (x.act == MA_ESC && f == 8) io.AddKeyEvent(ImGuiKey_Escape, false);
        if (x.act == MA_RMB && f == 7) io.AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        if (x.act == MA_RMB && f == 9) io.AddMouseButtonEvent(ImGuiMouseButton_Right, false);
        if (f == 14) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (x.shift && f == 15) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (x.shift_mid && f == 7) io.AddKeyEvent(ImGuiMod_Shift, true);   // S1.3
        if (x.shift_mid && f == 15) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (x.shift_off && f == 7) io.AddKeyEvent(ImGuiMod_Shift, true);    // 08.11.2026
        if (x.shift_off && f == 13) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (x.act == MA_DRAG && x.key && (f == 7 || f == 8)) io.AddKeyEvent(x.key == 'Q' ? ImGuiKey_Q : ImGuiKey_E, f == 7);   // s1_fix
        return;
    case MA_CLICK:   // S1.3: pressed and let go where it was
        if (f == 1 || f == 2) io.AddMousePosEvent(P.p[0], P.p[1]);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        return;
    case MA_KEY: case MA_WHEEL:
        if (f == 1) io.AddMousePosEvent(P.p[0], P.p[1]);
        if (x.ctrl && f == 2) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (x.act == MA_KEY && (f == 3 || f == 4)) io.AddKeyEvent(x.key == 'Q' ? ImGuiKey_Q : ImGuiKey_E, f == 3);
        if (x.act == MA_WHEEL && f == 3) io.AddMouseWheelEvent(0.0f, (float)x.wheel);
        if (x.ctrl && f == 5) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        return;
    }
}

}  // namespace dc
