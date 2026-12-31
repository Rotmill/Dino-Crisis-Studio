// relight.h - a room's own light as the game bakes it (10.11.2026, S37j, the player: "you need to move the correct lighting into
// the studio completely, so that it shows the same as the game shows it now").
// The game (gpu_vk_raster.cpp lm_bake / rl_finish) bakes the room's light file - the auto-light of RoomBake\lights, the studio's
// bake or the mod's lights.json - into a map over the room's polygons: the ambient and the directional lights, the lamps with the
// walls' shadows and their penumbra, the spots' beams, the light bounced off the room (one or more bounces) and the materials'
// tone (RoomBake\tint\STxxx.dctint: DCTINT1 or, since 10.11 night, DCTINT2 - by the polygons' painted colour). The studio runs the same code (relight_game.inc, made by relight_inc.py from the game's
// source) on the polygons of its view, and its Lit view "As in the game" draws the texel x that light, as the game's shader does.
#pragma once
#include <array>
#include <atomic>
#include <string>
#include <vector>

#include "core.h"

namespace dc {

struct RoomLight;

// 17.12.2026 (S164): an end of an edge two polygons share, where the texture's step and the painted colour's step were measured
// (relight.cpp rl_seams; rl_finish): at - its corner's place (the ends at one place - one number, the list sorted by it), na nb -
// polygon * 4 + corner (polygons from 0) of the two sides, t = ln(the texture's brightness by the edge na / nb), v = ln(the
// corners' painted brightness na / nb)
struct RlSeamEnd { int at = 0, na = 0, nb = 0; float t = 0.f, v = 0.f; };

// what the game bakes from (rl_job_new)
struct RelightJob {
    int room = 0;                        // the room's number (ST10D - 0x10D)
    std::vector<float> v12;              // 4 corners a polygon, room mm (Y down; a triangle's 4th corner = its 3rd)
    std::vector<uint8_t> meta;           // pt_renderer.c dc_lm_model: 1 drawn, 2 moves, 4 quad, 8 see-through, 16 transparent
                                         // texels, 32 two-sided (the bake), 64 hidden (the bake); (S189) 8 - only where the game
                                         // blends a texel of it (relight_solid), the game's own bake - by the command alone
    std::vector<int> own;                // (S182) a polygon of meta 128: the thing it is of (1..), 0 - the room's; empty - none such
    std::vector<uint32_t> mat;           // tpage | clut << 16 (0xFFFFFFFF - untextured)
    std::vector<uint8_t> col;            // its 4 corners' colours, RGB (the blood of ST50C red, as the game draws it)
    std::vector<RlSeamEnd> seam;         // (S164) the texture seams' edge ends (relight.cpp rl_seams; empty - none)
    float amb[3] = {0, 0, 0};
    float dir[2][6] = {};                // colour / 32, the vector / 4096
    int ndir = 0;
    float dirp[2][4] = {};               // (S170) each directional light's place (room mm) and 1 - it shines from there (from_place)
    float dirz[2][8] = {};               // (S173) each directional light's area: [0] 0 none, 1 a box ([1..3] its low corner, [4..6]
                                         // its high one), 2 a sphere ([1..3] its middle, [4] its radius); room mm, Y down
    std::vector<std::array<float, 32>> lamps;   // dc_relight_lights' records (place, colour x strength, reach, shape)
    int src = 1;                         // 1 auto-light, 2 the studio's bake, 3 the mod's lights.json
    float bounce = 0.5f;                 // the share bounced (DC_ROOM_RELIGHT_BOUNCE)
    int bounces = 2;                     // how many bounces (DC_ROOM_RELIGHT_BOUNCES)
    int rays = 64;                       // DC_ROOM_RELIGHT_BOUNCE_RAYS
    int tint = 1;                        // DC_ROOM_RELIGHT_TINT
    float gin = 24.f;                    // DC_ROOM_RELIGHT_EDGE, _EDGE_IN: the bounce's gather points that far inside the edges
    float tau = 48.f;                    // DC_ROOM_LIGHT_BAKE_TEXEL
    // 16.12.2026 (S160, the player: "the shadows are baked in too low a resolution ... literally a pixel staircase ... no staircases
    // anywhere, all soft and smooth"): the polygons whose light runs sharp over their texels (the edges of shadows, of a spot's beam)
    // baked again with their texel tau / fine, the sharpest first, while the map keeps within texmax texels (the game's own bake:
    // 1.5 million); fine 1 - none (DCME_RELIGHT_FINE, _FINE_EDGE, _TEXMAX, _TEXEL - checks)
    float fine = 4.f;
    long long texmax = 6000000;
    // 16.12.2026 (S162, the player: "when I move a light in the studio the light and shadows do not change at all ... it must update in
    // real time, as before, in fractions of a second"): a texel's rays a lamp at most (0 - DCME_RELIGHT_SAMP, 64; the view's live
    // light 16)
    int samp = 0;
    // 12.11.2026 (S38h): the room's look (lights.json "look"; gpu_vk_raster.cpp LmMap) - 1, 0, 0 as before
    float shadow = 1.f;                  // the shadows' strength: 0 none, 1 as the lights give them, up to 10 deeper
    float painted = 0.f;                 // how much of the painted shading (the corners' colours) the tone keeps, 0..1
    float smooth = 0.f;                  // the light smooth across the edges of polygons meeting at up to this angle, degrees
    float falloff = 0.f;                 // (S161) the lamps' falloff: 0 the game's straight line, 1 physical (Karis's window)
    // 16.12.2026 (S154): the things the bake's "smooth" smooths - 12 a polygon (its 4 corners, a triangle's 4th = its 3rd): the
    // corners' normals the view has from "nrm" (smooth_fx); zeros - none; empty - no such thing. The bake lights them by these
    std::vector<float> sn;
    std::string bake_dir;                // RoomBake (its tint\STxxx.dctint - the materials' tone, only read)
    // 17.12.2026 (S167, the player in ST309: "I cannot take polygons out of the emissive I put on: some parts of the pipes and two
    // boxes stay white"): each polygon's emissive areas (ui_lights.cpp glow_class) - 1: an area of its texture over its texels
    // glows on other polygons alone (Emissive glow: taken out of it), 2: one glows on it, 0: none; empty - no polygon taken out.
    // The game painted its lamps' texture bright, the material tone of that texture made a taken-out polygon white whatever its
    // light: its tone is no brighter than the room's (relight_game.inc rl_finish)
    std::vector<uint8_t> notone;
};

// the map (gpu_vk_raster.cpp LmMap): the light in half floats, a polygon's place in it by its number (1..tot)
struct RelightMap {
    int W = 0, H = 0, TH = 0, tot = 0, npatch = 0, nocc = 0, nlamps = 0, bounces = 0, rays = 0, threads = 0;
    int ntint = 0, ntintFile = 0, ntintHere = 0, src = 0;
    float tau = 0.f, tintNorm = 0.f;
    float gin = 0.f;                     // the gather points that far inside the edges
    int nbad = 0;                        // of them inside other geometry (their neighbours' light)
    float shadow = 1.f, painted = 0.f, smooth = 0.f;   // (S38h) the room's look it was baked with
    int nstitch = 0;                     // (S38h) the polygon edges its smooth edges stitched (the game's rl_stitch)
    int ntonev = 0;                      // (S38j) the polygons whose tone runs across flat neighbours' corners (the game's rl_tone_verts)
    int nsurf = 0, nsurfPoly = 0;        // (S163) the tone's surfaces of two polygons or more, the polygons in them
    long long ntex = 0, nray = 0, nbray = 0;
    double ms = 0.0, msBounce = 0.0;
    int nfine = 0;                       // (S160) the polygons baked with their texel finer (the edges of shadows)
    long long ntex1 = 0;                 // (S160) the texels of the first map (before them)
    int nnotone = 0;                     // (S167) the polygons taken out of an emissive area
    int nntlow = 0;                      // (S167) of them toned down to the room (their tone made them brighter)
    std::vector<uint16_t> E;             // W * H * 4
    std::vector<float> T;                // 1024 * TH * 4: number i - 4 texels at x = (i % 256) * 4, row i / 256
    std::vector<float> live;             // (S182) relight_live_row's
};

// 26.12.2026 (S201): two-sided polygons of this room join into one surface across tones of their own (relight_game.inc
// rl_tone_surfaces): a map of it baked before 26.12 has the step between them
bool relight_two_tone(const RelightJob& in);

// the bake on the calling thread (several threads inside); cancel turned 1 - it stops. false - stopped or nothing to bake
bool relight_bake(const RelightJob& in, RelightMap& out, const std::atomic<int>* cancel = nullptr);

// 22.12.2026 (S182, the player: "without the dynamic parts is just how the light map must be baked; they are dynamic because they
// appear and disappear"): what the map has no place for (it moves, comes or goes) the game lights by the room's lamps live - the
// ambient, the map's mean light (the reflected part), the directional lights and every lamp by its falloff, beam, face and cosine,
// with no shadow of the walls. row - the lamps as the game lays them under its table of polygons (gpu_vk_raster.cpp rl_chr_row: 1024
// texels of 4 floats) with the room's tone on them (rl_chr_tone: the painted light over the auto-light by RoomBake\tint); E - the map
void relight_live_row(const RelightJob& J, const std::vector<uint16_t>& E, std::vector<float>& row);

// 16.12.2026 (S159, the player: "The game must not bake on entering a room ... just take the light maps ready ... at its start
// apply it all once"; to the studio's proposal that the studio writes the maps and the game applies them: "Your proposal is right.
// That is how it should be, do it"): the room's light map as the studio bakes it (My light), ready for the game - DCSTLM01 v1, as
// the main session (the game) set it, little-endian, the file ends right after E:
//   0 "DCSTLM01"; 8 u32 version 1; 12 room; 16 tot (numbers 1..tot, at most 65534: the number rides in 16 bits of a vertex's
//   mark); 20 W; 24 H; 28 TH = (tot + 1 + 255) / 256; 32 f32 tau; 36 u8[20] SHA-1 of the bytes of the lights file it is baked
//   from; 56 u8[20] SHA-1 of the base of all rooms the bake took (none - zeros); 76 u32 the studio's mesh signature, 80 u32
//   npatch (the game's log only); 84 u32[3] zeros;
//   96: tot records of 56 bytes by number: f32 v[12] - corners 0..3 in the room (mm, Y down, in the record's order; a
//   triangle's 4th = its 3rd; a quad whole, its corner 3 the second half's v[1]), u32 rec, u8 meta (dc_lm_model's bits), u8 half,
//   u8 live (25.12.2026, S194; before it 0) - 1: left out of the bake by the player, no patch of its own, but it stands in the room: a
//   lamp may hang on it (dc_lampride.h) as on one with a patch, u8 zero; then f32 T[1024 * TH * 4] (as the game's LmMap::T); then
//   u16 E[W * H * 3] (half RGB, as lm_save keeps a map)
struct LightMapPoly {   // which record of the room a polygon of the map is, as the game sees it
    uint32_t rec = 0;    // its address: 0x100000 + its offset in the room block (a piece's copy: its record in the copy the build
                         // put into the room); 0 - none the game reads
    uint8_t half = 0;    // 0 the whole polygon (a triangle, a whole quad); 1, 2 - a quad's half without its pair
    uint8_t live = 0;    // (S194) 1 - no patch, but it stands in the room: a lamp may hang on it
};
struct LightMapKey {
    std::string lights_sha1, base_sha1;   // hex (40 characters); the base's "" - none
    uint32_t sig = 0;                     // the studio's mesh signature
    int npatch = 0;
};
bool lightmap_write(const fs::path& p, const RelightJob& J, const std::vector<LightMapPoly>& id, int W, int H, int TH, float tau,
                    const std::vector<uint16_t>& E, const std::vector<float>& T, const LightMapKey& k, std::string& err);
bool lightmap_key(const fs::path& p, LightMapKey& k);   // the key of the map file there (false: none, or not one)
// 22.12.2026 (S182): the same light under another key - the very bake, its lights' file or the base of all rooms written again since
// with nothing of it changed, or signed by an older studio: nothing is baked again
bool lightmap_rekey(const fs::path& p, const LightMapKey& k);
// 16.12.2026 (S161): a map file's light back (its W, H, TH, tau, E with 4 halves a texel, T); tot - the polygons the bake has
// (25.12.2026, S195) tot 0 - as many as the file has; v12, rec - each polygon's 4 corners (mm, as it was baked) and its record (LightMapPoly)
bool lightmap_read(const fs::path& p, int tot, int& W, int& H, int& TH, float& tau, std::vector<uint16_t>& E, std::vector<float>& T,
                   std::string& err, std::vector<float>* v12 = nullptr, std::vector<uint32_t>* rec = nullptr);
std::string relight_bake_tag();   // (S161) the bake's own mark in the maps' signature

// the room's light from the studio's list, as the game reads it from lights.json (pt_renderer.c lj_parse, dc_relight_lights)
void relight_lights(const std::vector<RoomLight>& list, RelightJob& J);

// what the game's shader knows of a polygon's texture (gpu.c dc_tex_class, the polygon's command): its window glows (the list
// "glows" - it keeps its painted light and takes no light of the fixtures), a screen (material 7 - its painted light), a raw
// texture (the texel as is), no texture (its vertex colour)
// (19.12.2026, S172) RL_GLOW_ROOM - with RL_GLOWS: the line of the list that matched is bound to a room (gpu.c texlist_roomed:
// a one-colour or shared window, make_cfg.py) - it keeps its painted light, it does not glow by itself (view3d.cpp uGlS)
// (25.12.2026, S190) RL_SKY - the sky (roombake.h sky_groups; the view's caller sets it): as the game paints it, no light on it
enum { RL_GLOWS = 1, RL_SCREEN = 2, RL_RAW = 4, RL_FLAT = 8, RL_GLOW_ROOM = 16, RL_SKY = 32 };

// the polygons of the view's triangles (a quad's halves - one polygon, as the game's record): tri_poly - each triangle's polygon
// number (1..; 0 - none: skip[i] != 0); tri_flag - its RL_* (every triangle; room - the room's number for the lists' lines of
// one room); two[i] - the bake's two-sided mark; vram - for the transparent texels and the texture windows
// 20.12.2026 (S174): late[i] - a later version of the room (ui_edit.cpp pick_fill: a piece its first state does not show). Its
// polygon stays in the map's table with the bake's "hidden" bit (meta 64, relight_game.inc lm_bake: it shades nothing, bounces
// nothing, takes no patch): the room as first met carries no shadow of it, and when the game shows it, it is lit by the room's
// lamps live (dc_raster.frag: a polygon of the map with no patch)
// 22.12.2026 (S182): late[i] 2 - what the game moves, shows or takes away while Regina is in the room: "own light only" (meta 128; in
// the file 64) - none of its shadow and bounce on the room (nothing is left of it when it is gone); its own patch stays, lit where it
// stands with the walls' shadows and its own. thing[i] - which thing the triangle is of (1..; RelightJob::own)
// 24.12.2026 (S189, the player in ST609: "I was setting the light here, and one polygon stands out for some reason"): solid[i] - a
// polygon with the GPU's see-through command that the game draws solid all the same: the PS1 blends only the texels with the STP
// bit, and none of its texels has it (the wall over ST609's door: 11B574 quad 109, page 00A7 among its neighbours' 0087; 343 such
// polygons in 31 rooms). The bake took the command's word and gave it no patch of the map, so the view and the game lit it as a
// thing that moves (view3d.cpp rlObj, the game's rlObjLit): by the lamps live with no shadow, in the hue of its painted colour
// (green there). A polygon with a blended texel, or none drawn at all (a page the game fills later) - see-through as before.
// relight_model asks it by itself; DCME_BAKE_STP=0 - by the command, as before
void relight_solid(const std::vector<MTri>& tris, const Vram& vram, std::vector<uint8_t>& solid);
void relight_marks(const std::vector<MTri>& tris, const Vram& vram, int room, std::vector<uint8_t>& tri_flag);   // (S195) the RL_* flags alone
void relight_model(const std::vector<MTri>& tris, const std::vector<uint8_t>& skip, const std::vector<uint8_t>& two,
                   const std::vector<uint8_t>& late, const Vram& vram, int room, RelightJob& J, std::vector<int>& tri_poly,
                   std::vector<uint8_t>& tri_flag, const std::vector<int>& thing = std::vector<int>());

// the bake's settings as the game has them (its DC_ROOM_RELIGHT_BOUNCE, _BOUNCES, _BOUNCE_RAYS, _TINT, _EDGE readers: 0.5, 2, 64,
// 1, 24); the tone per painted colour (DC_ROOM_RELIGHT_TINT_SPLIT, 0.3) and the light with no not-a-number (DC_LM_NAN_FIX) - the
// game's code reads them itself (10.11 night, S37l)
void relight_game_defaults(RelightJob& J);

// a glowing fixture of the room as the game lights the room with it (DC_GLOW_ROOM_FIXED: pt_renderer.c glfix_refresh - the room's
// 'glows' triangles joined into fixtures; gpu_vk_raster.cpp gl_room_mesh, gl_room_out - its colour from its texels as seen from
// the side it is largest from, its power and reach by that area): the place (room mm, Y down), the reach (mm) and the light its
// shader adds (gC: x the texel x (1 - d / reach)^2 x the side's term)
struct GlowFixture {
    float pos[3] = {0, 0, 0};
    float reach = 0;
    float col[3] = {0, 0, 0};
    float area = 0;                      // its triangles' area (the order: the largest first, as the game's)
    float side = 0;                      // the area seen from its largest side (its power's and reach's size)
};

// the fixtures of the room's model: use[i] - a triangle of the room's block (the game builds them from the room's block, not from
// the items' models or the enemies); room - the room's number (the list's lines of one room); str, rad - glow_light_str and
// glow_light_rad of dc_post_user.cfg. Only those that give light (the game makes them light only where its walk draws them)
void relight_fixtures(const std::vector<MTri>& tris, const std::vector<uint8_t>& use, const Vram& vram, int room,
                      std::vector<GlowFixture>& out, float str = 0.6f, float rad = 2200.f);

// a half float back (the map's light)
float relight_half(uint16_t h);

}  // namespace dc
