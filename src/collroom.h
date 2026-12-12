// 12.11.2026 (S44; the player: "выгрузить локацию, комнату, и поправить ее ... что-то добавить, что-то убавить, будет ли это
// работать в игре?"): the walls of a room from your model of it. The model in the room's mods folder (Replace... puts it there;
// the nodes group_NN, as Export writes them) against the game's, both placed as the room's script places its pieces: where
// yours has a thing the game's has not (150 mm to 1.7 m over a floor of the room), new walls - the thing's plan, in boxes; where
// the game's had the thing a wall stands for and yours has not, that wall goes off. The floors stay as they are. Save to mods
// writes the walls into collision.json, the build puts them into the room (the game reads them as any wall of Collision).
#pragma once
#include "core.h"

namespace dc {

// the triangles of the parts of the room in the model file (game mm, Y down, each part in its own place as the game takes it -
// dc_meshrep.cpp build_mesh: the mesh nodes under a node named group_NN, all of them when the room has one part); parts_in -
// the parts the file has (the others stay the game's). false - not read, err says why
bool collroom_read(const fs::path& file, int parts, std::vector<MTri>& tris, std::vector<int>& parts_in, std::string& err);

struct CrPlan {
    std::vector<int> levels;                    // the levels with floors (the rows 1..16 of the collision)
    std::vector<WallRec> add;                   // the new walls (at the end of row 0)
    std::vector<std::pair<int, int>> off;       // the walls that go off (row, index): their thing is gone
    std::vector<std::pair<int, int>> part;      // the walls whose thing is partly gone (left as they are: resize by hand)
    std::vector<std::pair<int, int>> held;      // the walls whose thing is gone, but the script switches them (left on)
    std::vector<std::array<int, 4>> explained;  // the walls the game's model explains: row, index, cells of its things, cells
    int things = 0;                             // the new things (a wall each, or boxes of it: 12 at most)
    double add_m2 = 0, wall_m2 = 0, gone_m2 = 0;   // the floor the new things take, their walls take; the gone things gave back
    size_t cells_old = 0, cells_new = 0;        // the cells (25 mm) where things stand: of the game's model, of yours
    int cell = 25;                              // the cell, mm (larger in a very large room)
};
// c - the room's collision as edited; old_tris / new_tris - the room placed with the game's model and with yours (pieces.h
// room_tris_placed); script_walls - the walls the room's script switches (0x3F, the numbers of the section)
void collroom_plan(const Collision& c, const std::vector<MTri>& old_tris, const std::vector<MTri>& new_tris,
                   const std::vector<int>& script_walls, CrPlan& plan);

}  // namespace dc
