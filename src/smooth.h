// smooth.h - the bake key "smooth": faceted round objects of the rooms smoothed by one rule for every room (09.12.2026, S113).
// The player (slot 12, ST113): "all this should not be local. These are general changes you apply to the whole game. And as needed
// you pass it to the studio, so that it bakes it there into all the rooms where needed. And so that nothing has to pick up and
// change the static geometry on the fly in real time". The rule is the game's reference
// (WORK_2026-12-08_SLOTS\tools\smooth_ref.py, its numbers and records one for one):
//  object  - the polygons of one group of the room mesh with one texture page (tpage & 0x19F) and one palette (clut)
//  lit     - a polygon whose corner colours are not all 0x808080
//  normal  - by the winding: a triangle (v1-v0)x(v2-v0); a quad the sum of (v0,v1,v2) and (v1,v3,v2)
//  pairs   - at every corner point (exact x, y, z) every two lit polygons of the object with a corner there, by the angle of their
//            normals: flat < 2 deg, bent 2..75, a corner >= 75; a step - their colours there differ by > 6 in a channel
//  pieces  - the polygons of the object joined by shared corner points
//  a faceted round piece - >= 12 polygons, >= 8 lit, >= 70 % of its pairs bent, >= 20 % of the bent pairs (and >= 10) steps
//  smoothed object - its faceted round pieces hold >= 50 % of its polygons
// 14.12.2026 (S139; the player, slot 7, ST103: "a corpse, for some reason not smoothed" - its corner colours are smooth on the disc,
// no steps, so the rule above did not take it, and the new light showed its faces by their own normals; the game session's
// WORK_2026-12-14_FP\FOR_STUDIO_SMOOTH.md, its smooth_rule2.py A):
//  a round piece - as a faceted one by its shape alone: >= 12 polygons, >= 8 lit, >= 70 % of its pairs bent (no steps)
//  an object with normals - its round pieces hold >= 50 % of its polygons (every smoothed object is one)
// Every polygon of an object with normals: "nrm" - a corner's normal, the sum of the unit normals of the object's polygons at that
// point within 135 deg of its own, by their angles there, x4096; "rgb" - a smoothed object's: a corner's colour, the average of the
// object's lit polygons' corner colours at that point, each by its polygon's angle at that corner (+0.001; none lit - its own), the
// others': its own colours (= "org"); "org" - its own corner colours: the game takes "rgb" and "nrm" only while the polygon's
// colours in memory are still these (pt_renderer.c bk_smooth_of)
//   "smooth": [{"gp": "10A420", "t": "t" | "q", "i": N, "rgb": [[r,g,b] x 3 | 4], "org": [...], "nrm": [[x,y,z] ...]}, ...]
//   sorted by gp, t, i (the polygon as the bake's other keys address it); none - no key
#pragma once
#include <map>
#include <string>
#include <vector>

#include "roombake.h"

namespace dc {

struct SmoothRec {
    PolyKey k;
    int nv = 3;                                   // 3 a triangle, 4 a quad (corners in the record's order)
    uint8_t rgb[4][3] = {}, org[4][3] = {};
    int16_t nrm[4][3] = {};
};
struct SmoothObj {                                // an object with normals (a report line; a smoothed one's - the reference's)
    uint32_t gp = 0;
    uint16_t tpage = 0, clut = 0;                 // tpage & 0x19F
    int n = 0, good = 0, nchg = 0;                // its polygons, those in faceted round pieces, its corners recoloured
    int shape = 0;                                // 14.12.2026 (S139): its polygons in round pieces (by the shape alone)
    bool rgb = true;                              // smoothed: its colours too; false - its normals only
};

// the rule over the room mesh of c (its block as analysed: the disc's room or the DAT the game reads); sorted by gp, t, i
std::vector<SmoothRec> smooth_room(const FileContent& c, std::vector<SmoothObj>* objs = nullptr);

// the room's DAT the game reads: the own files of mods, then the packages that are on, in the game's order - the last one wins
// (App::room_dat_won); "" - none there, the game reads the disc's room
fs::path dat_game_reads(const fs::path& mods, const std::string& file_name);

// the rule over the room the game reads (mods empty - the disc's); from - "disc" or that DAT's path; false - not a room mesh
bool smooth_room_read(Disc& d, const DiscFile& f, const fs::path& mods, std::vector<SmoothRec>& out, std::vector<SmoothObj>* objs,
                      std::string* from, std::string* err);

json smooth_json(const std::vector<SmoothRec>& r);
std::map<PolyKey, SmoothRec> smooth_read(const json& bake, int* bad = nullptr);   // a bake's key; bad - its entries not read
bool smooth_put(json& bake, const std::vector<SmoothRec>& r);   // the key set (none: taken out); true - the bake changed
// the reference's report line and "; N in round pieces"; an object with its normals only: "... (N in round pieces), normals only"
std::string smooth_line(const std::string& stem, const SmoothObj& o);

// an MTri's corner j in its polygon's record: a triangle and a quad's half (0,1,2) as they are, the other half (1,3,2)
inline int smooth_corner(int part, int j) {
    static const int q2[3] = {1, 3, 2};
    return part == 2 ? q2[j] : j;
}

// the bake's "smooth" on a view's triangles, as the game takes it (pt_renderer.c bk_smooth_of, bk_smooth_nrm): a polygon of the
// room mesh (poly_of over g) whose corners' colours are all still its "org" - in every triangle of it - gets its "rgb"; but for a
// see-through one (the game: the colours only) the normals of its corners too: nt[i] (game axes, of length 1), turned as the
// triangle is turned against its own in base (the room mesh's: a piece at its place). use[i] == 0 - not the room's (an item's
// box, an enemy). The count of the triangles recoloured
struct SmoothTri { bool on = false; float n[3][3] = {}; };
int smooth_view(const std::map<PolyKey, SmoothRec>& sm, const std::vector<BakeGroup>& g, const std::vector<MTri>& base,
                std::vector<MTri>& tris, std::vector<SmoothTri>& nt, const std::vector<uint8_t>* use = nullptr);

}  // namespace dc
