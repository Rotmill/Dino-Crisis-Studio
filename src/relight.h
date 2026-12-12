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

// what the game bakes from (rl_job_new)
struct RelightJob {
    int room = 0;                        // the room's number (ST10D - 0x10D)
    std::vector<float> v12;              // 4 corners a polygon, room mm (Y down; a triangle's 4th corner = its 3rd)
    std::vector<uint8_t> meta;           // pt_renderer.c dc_lm_model: 1 drawn, 2 moves, 4 quad, 8 see-through, 16 transparent
                                         // texels, 32 two-sided (the bake), 64 hidden (the bake)
    std::vector<uint32_t> mat;           // tpage | clut << 16 (0xFFFFFFFF - untextured)
    std::vector<uint8_t> col;            // its 4 corners' colours, RGB (the blood of ST50C red, as the game draws it)
    float amb[3] = {0, 0, 0};
    float dir[2][6] = {};                // colour / 32, the vector / 4096
    int ndir = 0;
    std::vector<std::array<float, 32>> lamps;   // dc_relight_lights' records (place, colour x strength, reach, shape)
    int src = 1;                         // 1 auto-light, 2 the studio's bake, 3 the mod's lights.json
    float bounce = 0.5f;                 // the share bounced (DC_ROOM_RELIGHT_BOUNCE)
    int bounces = 2;                     // how many bounces (DC_ROOM_RELIGHT_BOUNCES)
    int rays = 64;                       // DC_ROOM_RELIGHT_BOUNCE_RAYS
    int tint = 1;                        // DC_ROOM_RELIGHT_TINT
    float gin = 24.f;                    // DC_ROOM_RELIGHT_EDGE, _EDGE_IN: the bounce's gather points that far inside the edges
    float tau = 48.f;                    // DC_ROOM_LIGHT_BAKE_TEXEL
    // 12.11.2026 (S38h): the room's look (lights.json "look"; gpu_vk_raster.cpp LmMap) - 1, 0, 0 as before
    float shadow = 1.f;                  // the shadows' strength: 0 none, 1 as the lights give them, up to 10 deeper
    float painted = 0.f;                 // how much of the painted shading (the corners' colours) the tone keeps, 0..1
    float smooth = 0.f;                  // the light smooth across the edges of polygons meeting at up to this angle, degrees
    std::string bake_dir;                // RoomBake (its tint\STxxx.dctint - the materials' tone, only read)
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
    long long ntex = 0, nray = 0, nbray = 0;
    double ms = 0.0, msBounce = 0.0;
    std::vector<uint16_t> E;             // W * H * 4
    std::vector<float> T;                // 1024 * TH * 4: number i - 4 texels at x = (i % 256) * 4, row i / 256
};

// the bake on the calling thread (several threads inside); cancel turned 1 - it stops. false - stopped or nothing to bake
bool relight_bake(const RelightJob& in, RelightMap& out, const std::atomic<int>* cancel = nullptr);

// the room's light from the studio's list, as the game reads it from lights.json (pt_renderer.c lj_parse, dc_relight_lights)
void relight_lights(const std::vector<RoomLight>& list, RelightJob& J);

// what the game's shader knows of a polygon's texture (gpu.c dc_tex_class, the polygon's command): its window glows (the list
// "glows" - it keeps its painted light and takes no light of the fixtures), a screen (material 7 - its painted light), a raw
// texture (the texel as is), no texture (its vertex colour)
enum { RL_GLOWS = 1, RL_SCREEN = 2, RL_RAW = 4, RL_FLAT = 8 };

// the polygons of the view's triangles (a quad's halves - one polygon, as the game's record): tri_poly - each triangle's polygon
// number (1..; 0 - none: skip[i] != 0); tri_flag - its RL_* (every triangle; room - the room's number for the lists' lines of
// one room); two[i] - the bake's two-sided mark; vram - for the transparent texels and the texture windows
void relight_model(const std::vector<MTri>& tris, const std::vector<uint8_t>& skip, const std::vector<uint8_t>& two,
                   const Vram& vram, int room, RelightJob& J, std::vector<int>& tri_poly, std::vector<uint8_t>& tri_flag);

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
