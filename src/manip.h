// manip.h - the one move / turn tool of the room's 3D view (02.11.2026, STUDIO plan item 23 S1.1; STUDIO_REVIEW_1101 3.1,
// 4.3.23). The caller says where the picked thing is and what it can do (ManipSpec) and how its editor sees the frame
// (ManipEnv); the tool says what the mouse and the keys did (ManipOut) and the caller writes its own data. No App state, no UI
// strings. The place is always computed from the press and the mouse (never from the caller's live writes); a press drags only
// once the mouse has gone 3 px; Esc or a right press in a drag cancels it (the caller puts its data back, no history step).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ImDrawList;

namespace dc {

class View3D;
struct RoomInfo;

// the handles; MH_X..MH_CENTRE keep the numbers the edit sheets' gizmo_ had (1-6), the probes report them
enum ManipHandleId : int { MH_NONE = 0, MH_X = 1, MH_UP = 2, MH_Z = 3, MH_BODY = 4, MH_RING = 5, MH_CENTRE = 6, MH_EXTRA = 100 };

struct ManipHandle {                 // a point of the thing besides its pivot (Script: a zone's middle and corners, other points)
    int id = 0;                      // the caller's: corner 0..3, point k, eye 0 / target 1, knob n (reported as MH_EXTRA + id)
    float at[3] = {};                // game mm, Y down
    uint8_t shape = 0;               // 0 square, 1 dot, 2 ring
    uint32_t col = 0;                // IM_COL32
    uint8_t moves = 0;               // 0 the plane at its height, 1 along the floor, 2 up / down only (02.11.2026, S1.3: on the
                                     // upright plane through it that faces the view, by the mouse's move on it), 3 the plane at its
                                     // height by the mouse's own move on it from the press (a Script zone: from wherever it was
                                     // pressed), 4 (S1.3) the same plane, the point where the mouse meets it plus the press's offset
                                     // (a camera's eye or target)
    bool snap = true;                // false: raw mm, d the mouse's own move (collision keeps drag_result's own snapping)
    bool snap_delta = false;         // whole steps from where it was (a zone's middle) instead of onto the grid
    int prio = 50;                   // lower is tested first
    float r_px = 8;                  // hover radius (a square: each way, inclusive; a dot or a ring: the distance, exclusive)
    const char* label = nullptr;     // drawn beside it (a camera's number, a scene point's name)
    bool shift_up = false;           // (S1.3) Shift moves this one up / down, as spec.shift_up every extra (a floor's middle)
    float size = 0;                  // (s1_fix) a dot's or a ring's drawn radius, the hot or held one at least 7 (0: 4.5 / 7);
                                     // a label then sits above right of it over a dark copy (the cameras' look before S1.3)
    bool seg = false;                // (S37c) hovered along the line ends[0] - ends[1] on the image instead (a zone's side), drawn at
    float ends[2][3] = {};           // at; that line's ends (game mm, Y down); on the side of the line where inner is (the zone's
    float inner[3] = {};             // middle: its inside drags it whole) only within r_in px (1 at least: on the line), the other
    float r_in = 4.5f;               // way within r_px; the line's last seg_trim px at each end are not its (a zone's corners)
    float seg_trim = 0;
    bool steady = false;             // (S37d) moves 3 at a view along its plane: the mouse moves it a steady way, never off to the
                                     // horizon (a zone's middle and sides); see manip_plane_steady
};

struct ManipSpec {                   // the picked thing, this frame
    bool pivot = true;               // false: no arrows, square nor ring (no place: a roster enemy); the extras and Q / E still
    float at[3] = {};                // where the arrows sit (game mm, Y down)
    float spin[3] = {};              // what turns go around (a group's middle; = at for one thing)
    int turn = -1;                   // 0..4095 about the vertical; -1: no ring, no Q / E
    bool axes = true;                // X / up / Z arrows and the centre square
    bool stands = false;             // the body drag follows the game's floor
    int y_grid = 0;                  // the up arrow on its own grid (425: an item's floor)
    int y_stick = 0;                 // the up arrow sticks to the floor within this many mm (200: an enemy alone)
    bool shift_up = false;           // Shift moves the extras up / down (cameras, collision); edit and Script keep Shift for the box
    bool lift = true;                // (08.11.2026) Shift in a drag of the mark or the square: up / down (false: a door's arrival,
                                     // only on the floor)
    bool read_only = false;          // shown and lit, never pressed nor turned (a newer Studio's pieces)
    float r_centre = 8, r_axes = 8, r_ring = 7;            // hover radii (px): the square each way (<=), the arrows and the ring (<)
    int prio_centre = 30, prio_axes = 40, prio_ring = 50;  // the test order (lower first); equal: the nearest
    std::vector<ManipHandle> handles;
};

struct ManipEnv {                    // the frame as the editor sees it
    const View3D* view = nullptr;
    const RoomInfo* room = nullptr;  // the game's floor; null: no floor
    float img_x = 0, img_y = 0;      // the image's top left on the screen
    bool hovered = false;            // over the 3D image, no popup over it
    bool keys = false;               // the editor's keys: over the view or its panel, no text field, no popup, no Ctrl, not flying (F1)
    bool locked = false;             // a modal pick: no hover, no press, no keys
    bool flying = false;             // the right button holds the view (flies or pans): no Ctrl+wheel turn
    bool qe_block = false;           // the Q / E of a flight are not up yet
    int step_mm = 10;                // the view's step (snap_move_)
    int step_turn = 0;               // the turn step (snap_turn_, 4096 a turn; 0: free)
};

enum ManipPhase : uint8_t { MP_NONE, MP_CLICK, MP_BEGIN, MP_LIVE, MP_END, MP_CANCEL, MP_TURN };

struct ManipOut {
    ManipPhase phase = MP_NONE;      // MP_BEGIN: the drag starts (take the start state), its first values are written as MP_LIVE's
    int handle = MH_NONE;            // MH_X..MH_CENTRE, or MH_EXTRA + id
    float at0[3] = {}, at[3] = {};   // the dragged point at the press, now (snapped, clamped to s16)
    float d[3] = {};                 // at - at0
    int axis = -1;                   // the arrow dragged: 0 X, 1 up, 2 Z; -1 the floor or a plane
    bool moved = false;              // at / turn are new this frame (no ground under the mouse: nothing to write)
    bool on_floor = false;           // the body drag found the game's floor under the mouse
    int turn0 = -1, turn = -1;       // one thing: the turn at the press, now (onto the turn step; Q / E: turn_step)
    int dturn = 0;                   // a group: the turn from the press (-2048..2047, whole turn steps); Q / E: the step itself
    std::string tip;                 // the drag's value for the caller's tooltip
    bool anchor = false;             // (S1.3) Shift changed: the drag goes on from where the point is now (at0, d from here)
    bool lifted = false;             // (08.11.2026) Shift moved the mark or the square up / down in this drag: a group goes up by d.y,
                                     // and the rest of the drag is across at its height (no floor under the mouse)
    int key_turn = -1;               // (s1_fix) Q / E or Ctrl+wheel in a press of the arrows, the square or the mark: the turn
                                     // they give from spec.turn (-1: none); one record of the edit sheets takes it, as before S1.1
};

struct ManipGeo {                    // the pivot's handles on the image this frame (px from its top left)
    bool ok = false;                 // the pivot and the three arrow tips are in front of the eye
    float so[2] = {}, tip[3][2] = {}, len_mm = 1000;   // the square, the tips (the arrows ~95 px long), their length in mm
    std::vector<float> ring;         // x0 y0 x1 y1 ... of the 48-piece ring (empty: no turn)
};
ManipGeo manip_geo(const View3D& view, const ManipSpec& spec);
// (S36) an arrow's length in mm at a place (game mm, Y down): ~95 px on the image whichever way the view looks (50 mm .. 50 m)
float manip_len_mm(const View3D& view, const float at[3]);

class Manip {
public:
    ManipOut frame(const ManipEnv& env, const ManipSpec& spec, bool press_ok);   // press_ok: the caller leaves this press to the tool
    void grab(const ManipEnv& env, const ManipSpec& spec, int handle = MH_BODY); // a press on the thing's mark: drag it from here
    void draw(ImDrawList* dl, const ManipEnv& env, const ManipSpec& spec) const;
    bool busy() const { return p_.handle != MH_NONE; }       // pressed or dragging: the history waits (edit_history's settled)
    bool holds() const { return busy() || spent_; }          // the left press is the tool's (a cancelled one too, until let go)
    bool eats_rmb() const;           // a right press cancelled a drag: no menu, no flight until that press is up
    void eat_rmb();                  // (s1_fix) this right press cancelled the caller's own drag (the door pick's aim): the same
    int hot() const { return hot_; } // the handle under the mouse (MH_NONE)
    int handle() const { return p_.handle; }                 // the handle pressed or dragged (MH_NONE)
    void no_hot() { hot_ = MH_NONE; }                        // the caller's modal moment (Ctrl+D's copy following): nothing lit
    void reset();                    // the pick or the view changed: the press ends where the data is
    const ManipGeo& geo() const { return geo_; }             // what frame() saw
private:
    struct Press {
        int handle = MH_NONE;
        bool live = false, shift = false;
        float mouse0[2] = {}, at0[3] = {}, off[2] = {}, last[3] = {};
        float g0[2] = {};            // moves 3: the ground under the mouse at the press, on the extra's height (0 0: none there)
        float beyond = 0;               // (S37d) moves 3 steady: added to the steady distance (a low press: the pressed point's own)
        float go[2] = {};            // moves 4: the extra minus where the mouse met its height's plane at the press (0 0: none)
        float v0 = 0, vo = 0;        // moves 2: where the mouse met the upright plane at the press (its height; none: the
                                     // extra's), the extra's height minus that
        float bat[3] = {}, boff[2] = {};   // (08.11.2026) the body / square drag goes on from here (the press, then where it
                                     // was when Shift changed) with the mouse plus this offset; at0 and d stay the press's
        bool lifted = false;         // (08.11.2026) Shift moved it in this drag (ManipOut::lifted)
        int turn0 = 0;
    } p_;
    float ang0_ = 0;                 // the angle at the mouse at the last press (kept when no ground was under it, as before)
    int hot_ = MH_NONE;
    bool eat_rmb_ = false, spent_ = false;
    double eat_t_ = -1;              // (s1_fix) the time of the right press eat_rmb_ belongs to (a later press is not eaten)
    ManipGeo geo_;
    void start(const ManipEnv& env, const ManipSpec& spec, int handle, float mx, float my);
    void anchor(const View3D& v, const float at[3], float mx, float my);   // the extras' planes at the press (S1.3)
    int hit(const ManipEnv& env, const ManipSpec& spec, float mx, float my) const;
    void live(const ManipEnv& env, const ManipSpec& spec, float mx, float my, ManipOut& o);
};

struct ManipMember { int id = -1; float at[3] = {}; int turn = -1; };   // a group member at the start (turn -1: does not turn)
// every member of start moved by o.d (lift as group_place: 0 at its height, 1 onto the game's floor near its height + d.y,
// 2 up by d.y) or, for the ring and Q / E, turned about spin by o.dturn (its own turn too); not the way back of MP_CANCEL
void manip_group(const ManipOut& o, const float spin[3], const std::vector<ManipMember>& start, int lift, const RoomInfo* room,
                 std::vector<ManipMember>& now);
int manip_snap(float v, int step);   // onto the step's grid (halves away from zero), into -32760..32760
// (s1_fix) where the mouse meets the plane at g's height, or (upright) the upright plane through g that faces the view: the
// extras' own math (moves 2 to 4), which the --cam-probe and --coll-probe lines check
bool manip_plane(const View3D& v, float mx, float my, const float g[3], bool upright, float out[3]);
// (S37d) a steady handle's point on the plane at height y (x z out): the plane's own point under the mouse while the ray goes
// down onto it at 10 degrees or steeper; shallower (over the horizon too) the distance from the eye along the mouse's way grows
// on at the rate it had at 10 degrees, plus beyond. exact: the plane's own point. The --zone-probe lines check it
bool manip_plane_steady(const View3D& v, float mx, float my, float y, float beyond, float out[2], bool* exact = nullptr);

}  // namespace dc
