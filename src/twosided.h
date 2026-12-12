// twosided.h - which polygons the game draws from both sides (09.11.2026, S36, the player: "some of the textures are two-sided
// in the game, the studio does not show it").
// The game culls the back of a room's polygon as the console does (pt_renderer.c, DC_ONESIDED=2), but its own view keeps it for
//   TS_SEMI    a see-through polygon (its code's bit 1; DC_SEMI_TWOSIDED),
//   TS_ALPHA   a texture with a transparent texel (0x0000) in the polygon's UV window (gpu.c dc_tex_has_alpha: up to 32 x 32
//              samples, the edges in),
//   TS_HAZARD  the black-and-yellow marking (the same samples: 30 % bright yellow and 20 % dark; dc_tex_hazard),
//   TS_LIST    the player's list (dc_twosided_user.cfg: the window's FNV-1a 64 hash; a line with STxxx only in that room;
//              dc_tex_twosided) - the release sews it into the game's exe, the studio keeps a copy (twosided_list.inc made
//              by twosided_inc.py),
// and draws no back of a pair back to back (TS_PAIR: the same corners, page and palette, one's UV inside the other's, other
// groups, facing away from each other - the twin shows that side; uvn_build). Under a camera of the game in the original mode the
// console's culling: only the bake's own marks keep a back (View3D::gamecam_cull). 20.11.2026 (S77): a cutscene in Modern as in
// play - the game does so since 17.11 (DC_SCENE_CULL_AS_PLAY); before, the studio's scene view culled them in Modern too.
// 06.12.2026 (S106): the game culls so in all of Original again, a baked room too, and in a cutscene with the bars in Modern as well
// (DC_CUT_ORIG_ONESIDED: every texture one-sided there, the list too; only the Studio's marks keep a back); Modern without the bars
// as above.
// The window is the polygon's: a quad's two halves together.
#pragma once
#include <array>
#include <map>
#include <vector>

#include "core.h"

namespace dc {

enum { TS_SEMI = 1, TS_ALPHA = 2, TS_HAZARD = 4, TS_LIST = 8, TS_PAIR = 16 };

// the windows' TS_ALPHA / TS_HAZARD / TS_LIST kept between the calls while the video memory and the room stay (a drag remakes
// the view each frame: the texels are read once)
struct TsCache {
    uint64_t sig = 0;
    int room = -1;
    std::map<std::array<int, 6>, uint8_t> wins;
};
// a triangle's TS_* (0: one-sided); room_code: the room's number (ST10D - 0x10D; 0 - the list's lines of every room)
std::vector<uint8_t> two_sided_rule(const std::vector<MTri>& tris, const Vram& v, int room_code, TsCache* cache = nullptr);
// its back drawn in the game's own view
inline bool two_sided_back(uint8_t why) { return (why & (TS_SEMI | TS_ALPHA | TS_HAZARD | TS_LIST)) && !(why & TS_PAIR); }
int two_sided_room_code(const std::string& stem);   // "ST10D" -> 0x10D (0: not a room's name)
int two_sided_list_size();

}  // namespace dc
