// polyuv.h - the texture of a room polygon (10.11.2026, S37; the player: "there are, very rarely, polygons with no texture - I
// would like to put textures on them: a polygon, when clicked, shows where it is and its UV unwrap, so that I pick the texture I
// need and drag the unwrapped polygon over it to the right place; or just assign the texture picked").
// No polygon of a room mesh on the disc has the texture bit clear (CLI untex): the "untextured" ones are textured with all their
// corners on one texel (a zero area, often with a page and palette of their own). The game draws a room polygon from its record in
// the room block (pt_renderer.c md_draw reads the records as the file has them), so the record's u, v, page and palette written in
// the room's DAT reach the game with no change of the game:
//   triangle 40 B: 3 corners of 8 B (s16 x, y, z, u8 u, v), +24 u16 tpage, +26 u16 clut, +28 the colours (+31 the GPU command)
//   quad 52 B: 4 corners of 8 B, +32 u16 tpage, +34 u16 clut, +36 the colours (+39 the command); drawn as 0-1-2 and 1-3-2
// A polygon is found by its record's offset and its corners (xyz): one whose corners are not those (another file under the same
// name) is left as it is. A piece's polygon is a record of its mesh: every copy of that mesh in the room changes with it.
// The file: <mods>\rooms\STxxx\polygon_uv.json (dc-polygon-uv-1); a polygon as in the game is not in it.
// 11.11.2026 (S37x, the player: "the texture is right in Display - a white lamp; on the Lights page it is lost, no longer white as
// assigned"): Glows - the command's raw-texture bit (the game draws the texel as it is, no shading; its Room Lighting leaves such a
// polygon as it is, dc_raster.frag F_RAW); its colours 128 (the studio's plain view draws it so too).
// 12.11.2026 (S47, the player: "the textures go black here, but they are not alpha textures - no mask, just such a colour; the mod
// took it for alpha and made them see-through... an option in the material: an opaque material, a colour, not a mask"): Opaque -
// its texels the PS1 leaves see-through (0000) are black (as 8000) in the studio's view and pick. Kept in polygon_uv.json only: a
// record has no free byte for it (the colours' top bytes the PS1 does not draw are not 0 on the disc - 84388 of 193635 records,
// CLI polyflags), so the room's file the build writes is not changed by it. The game reads it (13.11.2026, exe B36F8109:
// pt_renderer.c po_load - the mods' polygon_uv.json, its texels 0000 black).
#pragma once
#include "gltf.h"

namespace dc {

struct PolyUV {
    uint32_t rec = 0;          // the record's offset in the room block
    int n = 3;                 // 3 - a triangle (40 B), 4 - a quad (52 B)
    uint16_t tpage = 0, clut = 0;
    uint8_t uv[8] = {};        // u, v of each corner in the record's order
    int16_t xyz[12] = {};      // the corners as the game has them (the polygon is found by them)
    int8_t raw = -1;           // (S37x) Glows: 1 - the texel as it is (the raw-texture bit), 0 - shaded, -1 - as the record has it
    uint8_t opq = 0;           // (S47) Opaque: 1 - its black texels (0000) a colour, not a mask (polygon_uv.json only)
    bool operator==(const PolyUV& o) const;
    bool operator!=(const PolyUV& o) const { return !(*this == o); }
};

// the record at rec as blk has it (false: outside the block, not a textured polygon of n corners; why says which)
bool poly_read(const Bytes& blk, uint32_t rec, int n, PolyUV& p, std::string* why = nullptr);
// u, v, tpage and clut of each entry written into its record; the polygons changed back (notes: the ones left as they are)
int polys_patch(Bytes& blk, const std::vector<PolyUV>& list, std::vector<std::string>& notes);
json polys_json(const std::string& stem, const std::vector<PolyUV>& list);
bool polys_from_json(const json& j, std::vector<PolyUV>& list, std::string& err);
// the view's triangles 0..n of the room mesh (MTri::rec, part) with the edited u, v, page and palette (a quad's halves by part)
void polys_apply(const std::vector<PolyUV>& list, std::vector<MTri>& tris, size_t n);

}  // namespace dc
