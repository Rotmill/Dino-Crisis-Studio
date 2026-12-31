#pragma once
// 26.12.2026 (S199, the player: "Why do you say that if I change a wall or a floor in the studio the new polygons will have a live shade,
// when in the studio I bake all the static?"; "I need no separate button for baking the ambient occlusion. It must all be baked by the one
// button, Bake lights"; "the ambient occlusion must not be baked on the dynamic pieces of the rooms either - by the same rules as Bake
// lights"): the contact shadows of a room (the soft shade in its corners), baked of the very polygons its light map is baked of. The law
// is the game's own (dc_aobake.h, one file in both): what moves, comes or goes, is of a later version or left out by the player neither
// has a shade nor throws one - the game shades it live. The file goes beside the light map: the mod's rooms\STxxx\shade.dcao beside
// light.dclm, RoomBake\lights\STxxx.dcao beside STxxx.dclm; the game takes it first. The shade depends on the polygons alone: a lamp moved
// or a light's colour changed bakes no shade
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "core.h"
#include "relight.h"

namespace dc {

fs::path shade_file(const fs::path& lightmap);   // the shade's file of that light map's
uint64_t shade_geo(const RelightJob& J);         // of all the shade is baked from (J: room, v12, meta, sn); 0 - no polygon of it has any
uint64_t shade_key(const fs::path& p);           // the geo of the file there; 0 - none, or not one the game takes

struct ShadeInfo {
    int npatch = 0, nconst = 0, W = 0, H = 0;    // the polygons with a shade of the map, of them all light; the map's size
    double ms = 0.0;
};
// the bake on the calling thread (half of the cores inside, below normal); id - each polygon's record as the light map's file has it;
// out - the file. false - stopped, or no polygon to shade (the whole room is dynamic)
bool shade_bake(const RelightJob& J, const std::vector<LightMapPoly>& id, Bytes& out, ShadeInfo& info, const std::atomic<int>* cancel);

}  // namespace dc
