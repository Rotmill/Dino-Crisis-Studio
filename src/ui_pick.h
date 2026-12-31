// ui_pick.h - one pick of the room's polygons for every page of a room (ui_pick.cpp; 22.12.2026, S185)
#pragma once
#include <cstdint>
#include <vector>

namespace dc {
struct DiscFile;

// a triangle of the room picked in the view of Light sources or Camera collision (a quad: both of its)
struct RoomPickTri {
    float v[9] = {};      // its corners as the view has them (game mm, Y down)
    float s = 1.0f;       // +1: the view saw the side its corners turn round (Newell's), -1: the other - a template shines that way
    uint16_t group = 0;   // MeshHit's: the group; the kind (0 the room, 1 a piece, 2 an item's model)
    uint8_t kind = 0;
};
extern std::vector<RoomPickTri> g_rpick;
extern const DiscFile* g_rpick_f;   // the room it is of

bool rpick_same(const RoomPickTri& a, const RoomPickTri& b);                               // the same corners
bool rpick_same(const std::vector<RoomPickTri>& a, const std::vector<RoomPickTri>& b);     // the same ones in the same order
void rpick_toggle(const std::vector<RoomPickTri>& s, bool add_only);   // s added; all of them in it (and add_only not set) - taken away
RoomPickTri rpick_of(const float* v, const float eye[3], uint16_t group = 0, uint8_t kind = 0);   // the triangle v as the eye sees it
bool rpick_has(const RoomPickTri& t);   // (S187) it is one of the picked
void rpick_none();           // nothing picked (a double click after it adds to nothing)
double rpick_click_time();   // when the last click on a polygon was (the checks wait it out)

// a box on the screen (x0 y0 - x1 y1) over a part of a polygon drawn there with n corners x, y: a corner in the box, an edge of it
// across the box, the box inside it
bool box_hits_poly(const float* x, const float* y, int n, float x0, float y0, float x1, float y1);
}  // namespace dc
