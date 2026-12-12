// 21.11.2026 (S86): the camera collision made from the room's own faces, few simple shapes (the player on S82's: "a mess"; what he
// wants: "the same as I did by hand, simplified, but more correct and fitted to the room's geometry", boxes at any angle, octagons,
// boxes with chamfers, no holes the camera could fall through, nothing for the sky). It follows the prototype line by line:
// WORK_2026-11-21_CAMCOLL\v5\proto6.py (v8).
//  - the room's stories: its walkable levels (the DAT's floors), a level 2.2 m or more over a story's floor starts the next one;
//  - each story's outline: its floor columns from above closed over small gaps, a polygon whose edges sit on the room's walls;
//    walls along it (none where another story's free space goes on just outside: a bridge's edge, the opening of a pit), its
//    floor, its ceiling (none under the sky);
//  - each thing standing on its floor or hanging from its ceiling: one convex shape - a box turned by the thing's own faces, cut
//    by its slanted faces and by 45-degree chamfers; a thing a box fits badly (an L, a T) is split along its planes, two shapes
//    one box fits almost as well are joined. No shape eats the free space of a story (the game's ray test is two-sided)
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dc {

struct CaFloor {   // a floor of the room's DAT: its rect, the mean of its corners' heights (Y down)
    int type = 0;
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0, y = 0;
};
struct CaWall {    // a wall of the room's DAT (type 0: no actor goes there)
    int type = 0;
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
};
struct CaPart {    // a part of the result: its name and its faces (convex, corners in order)
    std::string name;
    std::vector<std::vector<std::array<float, 3>>> faces;
    std::vector<uint32_t> groups;   // (with tags) the pieces a shape holds alone, sorted: on only while one of them shows; none - always
};
struct CaAutoReport {
    float yaw = 0;                         // the room's turn round Y (radians)
    int stories = 0, sky = 0, shapes = 0, faces = 0;   // sky: the stories with no ceiling
    std::string log;                       // what it did, a line each (English)
};
// tris: 9 numbers a triangle (the game's millimetres, Y down); floors, walls: the room's DAT collision. out: each story's outline
// ("auto shape outline", "auto shape outline 2" ...), then a part a shape ("auto shape 1" ...). false - err: why.
// tags (if given): a triangle each, 0 - the room's own, else the group of a piece shown only at times; a shape whose thing is made
// of such pieces' faces alone (the story's own floor and ceiling left out, the room's own faces a tenth at most) gets their groups
// (up to 8); the outlines - always on
bool ca_auto(const std::vector<float>& tris, const std::vector<CaFloor>& floors, const std::vector<CaWall>& walls,
             std::vector<CaPart>& out, CaAutoReport* rep = nullptr, std::string* err = nullptr,
             const std::vector<uint32_t>* tags = nullptr);

// 21.11.2026 (S89, the player: "I pick an edge, press Chamfer, then set its size; or I pick several edges, press Chamfer, chamfers
// come everywhere and I set their size all at once"): the chamfers of one closed convex shape (faces: corners in order, the game's
// mm). Each edge (by its ends) is cut off by a plane set back `size` mm along both its faces; an edge its faces meet flat at
// (under 10 degrees), or one not of the shape - none. out: the shape's faces (outward); done: the edges cut. false - why (not
// closed, not convex, none of the edges a corner of it, the size eats it)
struct CaEdgeAt {
    std::array<float, 3> a, b;
};
bool ca_chamfer(const std::vector<std::vector<std::array<float, 3>>>& faces, const std::vector<CaEdgeAt>& edges, float size,
                std::vector<std::vector<std::array<float, 3>>>& out, int* done = nullptr, std::string* why = nullptr);

// 21.11.2026 (S89, the player: "pick the whole object and click Make collision for this object - a simplified one: a cube, a
// turned cube, or a cube with chamfers"): one convex shape round the triangles (9 numbers each): a box turned by their upright
// faces or by its least area from above (square to the room when that is within 3% of it), then up to 4 cuts - by their slanted
// faces or the box's 45-degree chamfers - that each take off at least 4% of the box. out: its faces (outward). (S89b) room: the
// room's turn round Y (ca_room_yaw; it was the world's square, not a turned room's)
struct CaObject {
    float yaw = 0;                    // the box's turn round Y (radians)
    int cuts = 0;
    double box_vol = 0, vol = 0;      // mm^3
};
bool ca_fit_object(const std::vector<float>& tris, std::vector<std::vector<std::array<float, 3>>>& out, CaObject* rep = nullptr,
                   std::string* err = nullptr, float room = 0.0f);
// (S89b) the room's turn round Y (radians, within 45 degrees either way; under half a degree - none) from its upright faces, as Make
// automatically finds it: triangles 9 numbers each
double ca_room_yaw(const std::vector<float>& tris);

}  // namespace dc
