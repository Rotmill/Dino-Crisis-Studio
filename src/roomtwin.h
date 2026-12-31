#pragma once
// 25.12.2026 (S197, the player: "move the emissive polygons I marked and set from ST605 to ST615", "from floor 6 to stage 8 I moved the
// light, but the settings of the emissive polygons did not come"): one room before and after (ST605 and ST615, the rooms of stages 7 to
// 9 and the ones they copy) - the same walls and pictures, but the meshes at other addresses, the pictures on other pages of the video
// memory and with other palettes. What his light keeps by those numbers goes from one to the other by what it is: the emissive areas (a
// texture's page and palette, the polygons it glows on), his dynamic polygons, the pieces his lamps hang on. A polygon is known by its
// corners, a texture by the polygons it is on in both rooms, else by its texels (a copy that keeps them where they were: as it is)
#include <map>
#include <string>
#include <vector>

#include "content.h"
#include "lights.h"

namespace dc {

struct RoomTwin {
    struct Tex {              // the texture of one polygon and of the same polygon there
        uint16_t tpage = 0, clut = 0;
        int du = 0, dv = 0;   // how far its texels are moved on their page
        bool operator<(const Tex& o) const {
            return tpage != o.tpage ? tpage < o.tpage : clut != o.clut ? clut < o.clut : du != o.du ? du < o.du : dv < o.dv;
        }
    };
    struct Pair {             // a polygon of both rooms
        GlowPoly a, b;
        uint16_t tpage = 0, clut = 0;                 // its texture here
        int u0 = 0, v0 = 0, u1 = 0, v1 = 0;           // its texels here
        bool same_uv = false;                         // one move of its texels for all of its corners: `to`
        Tex to;
    };
    std::map<uint32_t, uint32_t> gp;                  // a group (its header's address & 0x1FFFFF) -> the same one there
    std::map<GlowPoly, GlowPoly> poly;                // a polygon -> the same one there
    std::vector<Pair> pairs;
    int polys = 0;                                    // of this room, in all
    bool same() const { return polys > 0 && (int)pairs.size() * 10 >= polys * 6; }   // one room: 6 of 10 of its polygons are there (ST605, ST615 - 87 %)
};
RoomTwin room_twin(const FileContent& from, const FileContent& to);

struct TwinMoved {
    int areas = 0, polys = 0, dyn = 0, rides = 0;     // moved: the emissive areas, their polygons, his dynamic polygons, the lamps' pieces
    int lost_polys = 0;                               // polygons (of areas, dynamic) that room has not got
    std::vector<std::string> lost;                    // the areas it has no such texture for, in words
};
// the room look's emissive areas and dynamic polygons, the lamps' pieces - as the other room has them; what it has not got is left out
TwinMoved twin_move(const RoomTwin& t, const FileContent& from, const FileContent& to, RoomLook& look, std::vector<RoomLight>& lights);

}  // namespace dc
