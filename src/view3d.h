// 3D-вид: меши комнат/дверей/оружия и скелетные модели; рисует в свою текстуру (показ — ImGui::Image).
#pragma once
#include <cmath>
#include <map>
#include <vector>

#include "core.h"
#include "gfx.h"

namespace dc {

class View3D {
public:
    ~View3D();
    bool init();
    void clear();
    // 06.10.2026: the decoded pages go (the video memory under a page/palette changed: a kind of another room put in its place)
    void forget_pages();
    // 06.11.2026 (player: "why does Two-sided not work"): what a mark does to a triangle in the view - its back drawn too where
    // the view culls backs; ghost - not drawn, found by ids_in_box. (Pull / Push move the geometry itself: the caller's tris)
    // (09.11.2026, S36: tex_two - the game's own view draws its back by its texture or see-through (twosided.h); not under a
    // camera of the game, gamecam_cull)
    // (12.11.2026, S45, player: "the Twins rule moves the polygons a little... they must stay at their original position"):
    // zback - a twin that loses, at its own place: drawn behind by depth only - its corners kZBack times farther from the eye
    // along their rays, the place on the screen the same; as the game pushes a twin that loses (DC_ROOM_DUP_PUSH, o[12] x 1.002)
    // (13.11.2026, S52, plan 4.9 p.2): mv - the move of its polygon the caller's tris have in them (game mm, the world's axes;
    // pull, push, a rule's, a layer's behind): drawn with the game's depth step of a Studio's depth decision (view3d.cpp dstep)
    // (20.11.2026, S77, a "one_sided" mark of Display: one - only its front, whatever makes it two-sided: no back of two_sided or
    // tex_two)
    // 09.12.2026 (S113): sn - the triangle of a polygon the bake's "smooth" smooths (smooth.h smooth_view): n - its corners' normals
    // (game axes, of length 1; the triangle's corners in its order) - the game's light by them (dc_raster.frag: no relight map, the
    // moon and the fixtures by the normal of its corners turned to the side of its face that looks at the eye)
    struct TriFx { bool two_sided = false, ghost = false, tex_two = false, zback = false, one = false; float mv[3] = {0, 0, 0}; bool sn = false; float n[3][3] = {}; };
    static constexpr float kZBack = 1.002f;
    bool gamecam_cull = false;   // (S36) a camera of the game: the console's culling, only two_sided keeps a back (S77: Original only;
                                 // S106: all of Original, baked or not, and a cutscene with the bars in Modern too, as the game since 06.12)
    void set_mesh(const std::vector<MTri>& tris, const Vram& v, bool keep_view = false, const std::vector<TriFx>* fx = nullptr);   // keep_view: camera and textures stay
    // 09.11.2026 (S33, the room map's 3D levels, ui_level.cpp): many rooms at once - triangles in game coordinates of the level
    // (mm, Y down; floats: a level is wider than a room's int16), each with a picture of pics (a 256 x 256 RGBA page the caller
    // decoded from its room's video memory; -1 - none, a shape in its vertex colour). ids_in_box gives a triangle's place in tris.
    // keep_view: the camera and the pictures made stay (pics may be empty then)
    struct LevelTri { float p[3][3] = {}; uint8_t u[3] = {0, 0, 0}, v[3] = {0, 0, 0}; uint32_t rgb[3] = {0x808080, 0x808080, 0x808080}; int pic = -1; bool semi = false; uint8_t mode = 0; };
    void set_level(const std::vector<LevelTri>& tris, const std::vector<std::vector<uint32_t>>& pics, bool keep_view = false);
    // 09.11.2026 (S35): the level's triangles moved where they are (their order and pictures stay): grp - the group (a room) of
    // each triangle of set_level's list by its place there, d - 3 floats a group: its shift from where set_level put it (game mm)
    void level_shift(const std::vector<int>& grp, const std::vector<float>& d);
    // 25.12.2026 (S193, the player of the lifts: "I must have a choice where to go ... and the segments put in or taken away"): a ride -
    // set_mesh's triangles moved where their pieces of the room are now, nothing made again (their pictures, their polygons of the light
    // map and their marks stay). of - each triangle's move by its place in set_mesh's list: its number in mv, -1 - it stands where
    // set_mesh put it, -2 - not drawn; mv - 12 floats a move: a turn (row-major), then a shift (game mm): p' = R p + T. Empty of - all
    // of them back. A new set_mesh starts with none. lof, ld - the light of the map goes along: each triangle's number in ld (3 floats:
    // from where set_mesh put it to the place whose polygon of the map it takes, game mm; -1, none - its own place). more - a triangle
    // drawn once more by another move (triangle, move): several things made at one place that went apart (ST60C's foam)
    void set_moves(const std::vector<int>& of, const std::vector<float>& mv, const std::vector<int>& lof = {}, const std::vector<float>& ld = {},
                   const std::vector<std::pair<int, int>>& more = {});
    // the light on the way: poly - each triangle's polygon of the map now (a ring put back to its other end takes the light of its
    // brightest place, as the game), empty - as set_game_light gave them (the caller sets it again after each); live - the lamps' row
    // where the lamps are now (set_game_light's GameLight::live), empty - it stays. (S194) stands - 1: a triangle that stands while
    // walls with lamps ride past, the light of its polygon goes after the lamps (the shader's rlFollow; the row's texel 15 + 8 b)
    void set_move_light(const std::vector<int>& poly, const std::vector<float>& live, const std::vector<uint8_t>& stands = {});
    // 06.11.2026 (player: box select): the triangles (their places in set_mesh's list) the last frame shows in a box of its
    // pixels (from the top left) - drawn again with their numbers: the solid ones and ghosts by depth, see-through ones in
    // front of them; the view's culling and transparent texels as in the picture
    std::vector<int> ids_in_box(int x0, int y0, int x1, int y1);
    // 06.12.2026 (S106, checks): each triangle's back by its place in set_mesh's list (n of them): -1 none made (one-sided, or a
    // ghost), 0 made but not drawn now (the view's culling off, its look, or a back of the game's own rule under gamecam_cull), 1 drawn
    std::vector<int8_t> back_states(size_t n) const;
    bool read_rgba(std::vector<uint32_t>& px, int& w, int& h);   // checks: the last frame's picture (rows from the top)
    int view_w() const { return vw_; }
    int view_h() const { return vh_; }
    void set_actor(const Model& m, const Vram& v);
    // 31.10.2026: pictures of mods over windows of the pages (the game draws them instead, convert.cpp convert_textures): page,
    // palette, window UV and its GL texture (the caller's); a triangle inside a window takes that picture. Empty - the game's
    // pages. The same list again changes nothing
    struct ModTex { uint16_t tpage = 0, clut = 0; uint8_t u0 = 0, v0 = 0, u1 = 0, v1 = 0; unsigned tex = 0; };
    void set_mod_tex(const std::vector<ModTex>& m);
    int mod_tris() const { return mod_tris_; }   // triangles that show a picture of mods
    // 01.11.2026 (STUDIO_REVIEW_1101 item 20): models of mods in place of the game's (ui_mods.cpp): triangles in game coordinates
    // (mm, Y down) with their own pictures and colours. skel: they follow pose_actor as the game moves them (dc_meshrep.cpp
    // retarget: the game's bones, the glTF's joints), 4 bones of the game a vertex (255 - the root); none - they stand as given.
    // set_mesh(keep_view) keeps them, clear() lets them go (gen() counts it)
    struct ModVtx { float p[3] = {0, 0, 0}, n[3] = {0, 0, 0}, uv[2] = {0, 0}; uint8_t c[4] = {128, 128, 128, 255}; uint8_t jb[4] = {255, 255, 255, 255}; float jw[4] = {1, 0, 0, 0}; };
    struct ModBatch { unsigned tex = 0; int first = 0, count = 0; float col[4] = {1, 1, 1, 1}; };
    struct ModSkel { std::vector<int> parent; std::vector<std::array<float, 3>> rest; float jpos[64][3] = {}; uint8_t jhave[64] = {}; };
    void set_mod_geo(std::vector<ModVtx> v, std::vector<ModBatch> b, const ModSkel* skel = nullptr);
    void hide_game(bool h) { hide_game_ = h; }   // the game's model is replaced by one of mods: not drawn
    int mod_geo_tris() const { return (int)(mods_v_.size() / 3); }
    unsigned gen() const { return gen_; }
    void pose_actor(const std::vector<BoneXf>& bones);     // скелет в текущей позе (родные координаты)
    void set_lines(const std::vector<float>& xyz_rgb);      // накладка: пары точек (x,y,z, r,g,b) в координатах игры
    void set_lines2(const std::vector<float>& xyz_rgb);     // 25.12.2026 (S193): one more such list over it (a scene's lamps), its own
    // 02.11.2026 (4.2 rest, F11): silhouette outlines over the picture - triangles in game coordinates (mm, Y down, 9 floats a
    // triangle), the line's colour (0-1, alpha its strength) and width (px); where only hidden parts are near, the line is at a
    // third of the strength; a dark rim outside it. Empty - nothing drawn, nothing made; clear() and a new size let them be
    // (13.11.2026, S52: mv - 9 floats a triangle as tris, each corner its polygon's TriFx::mv, or none: the mask through the
    // picture's depth with the same depth step as the picture)
    struct Outline { std::vector<float> tris, mv; float col[4] = {1, 1, 1, 1}; int px = 2; };
    void set_outlines(const std::vector<Outline>& o);
    int outlines() const { return (int)outl_.size(); }
    std::string outline_info() const;   // checks: each one's triangles, width, its box on the last frame; the mask made
    // 11.11.2026 (S37p, the player: "an option so that Regina's model shows instead of this marker, in the walk, in the
    // scene"): a figure over the view (the Cameras page's Regina) - triangles in game coordinates (mm, Y down) with their vertex
    // normals, the game's page, palette and UV (a picture of mods over its window, as set_mesh's); drawn after the room's solid
    // ones by the view's own light, no culling (a model's winding is mixed), solid in front of the room and a faint light shape
    // where the room hides it. clear() and forget_pages() let it go
    struct FigTri { float p[3][3] = {}, n[3][3] = {}; uint8_t u[3] = {0, 0, 0}, v[3] = {0, 0, 0}; uint16_t tpage = 0xFFFF, clut = 0; };
    void set_figure(const std::vector<FigTri>& tris, const Vram& v);
    void clear_figure() { fverts_.clear(); fbatches_.clear(); fdirty_ = true; }
    bool figure_on() const { return !fbatches_.empty(); }
    // 11.11.2026 (S38e): its faint light shape where the room hides it (off: a camera of the game - hidden as the game hides it)
    bool fig_ghost = true;
    // 09.11.2026 (S36, the player: "I'd like to see the result of the lighting"): what the game's table of lamps gives a thing of
    // the game standing at each point of what the view shows (the PS1's rule for Regina and the dinosaurs; the room's walls keep
    // the disc's own light in the game): the ambient, directional 1 or else the first lamp of set 1 that reaches, directional 2
    // or else the first of set 2, the side that faces the eye; each texel times that, at most 255 / 128. lit_on: drawn so.
    // (10.11.2026, S36: all - every lamp on adds its light, as a bake would; a spot's beam times its light)
    struct LitTable {
        float amb[3] = {0, 0, 0};                     // the ambient (byte / 256)
        int dir_on = 0;                               // bit 0 - directional 1, bit 1 - directional 2
        float dir[2][3] = {}, dcol[2][3] = {};        // the vector to the light (game, / 4096), its colour (byte / 32)
        int n = 0;                                    // the lamps on, in the table's order
        float pos[32][4] = {}, col[32][4] = {};       // place (game mm, Y down), reach (mm); colour x strength, its set (1 / 2)
        bool all = false;                             // every lamp on adds its light, not the PS1's two
        float spot[32][4] = {};                       // a spot: the way it shines (game axes); its beam: 0 none, 1 round, 2 a rectangle
        float span[32][4] = {};                       // a spot: across its width (game axes)
        float tans[32][4] = {};                       // a spot: tan of its half-angles (width, height), inside the soft edge (width, height)
        float half[32][4] = {};                       // a spot: half its face (width, height; mm)
    };
    void set_lit(const LitTable& t) { lt_ = t; }
    const LitTable& lit_table() const { return lt_; }   // (S36: the lights probe)
    bool lit_on = false;
    // 10.11.2026 (S37j, the player: "move the correct lighting into the studio completely, so that it shows the same as the game
    // shows it now"): the room as the game's shader draws it (dc_raster.frag) - the painted light (the texel x the vertex colour,
    // a raw texel as is, a shape its colour), the room's own light from the relight map over its polygons (relight.h: the texel x
    // the map, at most 255 / 128), the moon of a room with a sky and the light of the glowing fixtures over them; a see-through
    // texel - its painted light. game_on: drawn so (the triangles of set_mesh; set_game_light again after each set_mesh)
    struct GameLight {
        std::vector<int> poly;              // set_mesh's triangles: the polygon's number in the map (0 - its painted light)
        std::vector<uint8_t> flag;          // set_mesh's triangles: relight.h RL_* (glows, a screen, raw, no texture)
        int W = 0, H = 0, TH = 0;           // the map; the table of polygons (1024 x TH)
        std::vector<uint16_t> E;            // the map: W * H * 4 half floats
        std::vector<float> T;               // the table: 1024 * TH * 4 floats
        bool moon = false;
        float mdir[3] = {0, 0, 0};          // to the moon (game axes, of length 1)
        float mcol[3] = {0, 0, 0};          // its light (x the texel)
        int nglow = 0;                      // the fixtures (at most 64)
        float gpos[64][4] = {};             // a fixture's place (game mm, Y down), its reach (mm)
        float gcol[64][3] = {};             // its light (x the texel)
        float amb[3] = {0, 0, 0};           // (S125c) the bake's ambient (x the texel): the light of a back of the map's polygon
        std::vector<float> live;            // (S182) the room's lamps (relight_live_row: 1024 * 4 floats): the light of a polygon with
                                            // no patch in the map (what moves, comes or goes), as the game lights it; none - its paint
    };
    void set_game_light(const GameLight& g);
    // 25.12.2026 (S195): a new set_mesh under the map there already: its triangles' polygons and flags alone (a scene's mesh is made at every tick)
    void set_game_marks(const std::vector<int>& poly, const std::vector<uint8_t>& flag);
    void set_game_sky(const GameLight& g);   // its moon and fixtures only (the map and the triangles' marks stay)
    // 14.12.2026 (S129): the textures' emissive areas of the room's look (lights.json "emissive", lights.h TexGlow) - with uGame, a
    // polygon of the relight map whose texture has them glows there: its texel times their power added to its light (as the game)
    struct EmArea { uint16_t tpage = 0, clut = 0; float r[4] = {0, 0, 0, 0}; float round = 0, soft = 0, power = 1; };
    // 14.12.2026 (S137, the player: "only certain lamps should glow"): off - each triangle's (its place in set_mesh's list) areas of
    // its texture it does not glow with, bit n the n-th of them as the batch takes them (none: every triangle glows with all)
    void set_emissive(const std::vector<EmArea>& e, const std::vector<uint8_t>* off = nullptr);
    int emissive_n() const { return (int)em_.size(); }
    bool game_on = false;
    // 13.12.2026 (S123, the player: "lit, unlit"): game_on and this - each polygon's own colour (its texel as the page has it; no
    // texture - its vertex colour), no light and no shade
    bool game_unlit = false;
    // 14.12.2026 (S130, the player: "my light and the original light shown at once" - his pick: the painted light and my lamps over
    // it): game_on and this - a polygon of the relight map its painted light (as Original) and over it what the map's light has over
    // the bake's ambient (the lamps' light, their shadows, the bounces); its back (the side not baked) the painted light alone
    bool game_paint = false;
    // 16.12.2026 (S160, the player: "to look only at the maps, the lightmaps only"): game_on and this - every polygon of the room grey
    // (its texture's see-through texels kept): the relight map's light alone, the painted light where there is none
    bool game_lmonly = false;
    int game_relit() const { return game_relit_; }   // set_mesh's triangles that take the map
    unsigned mesh_gen() const { return mesh_gen_; }   // counts set_mesh (whose list set_game_light's poly and flag follow)
    // 10.11.2026 (S37k): --pick-at - what the view puts on set_mesh's triangle id: its page, palette, UV, the batch, the mean
    // texel of the picture it is drawn with under its UV (read back from the card)
    std::string tri_debug(int id);
    void render(int w, int h);
    unsigned texture() const { return color_; }
    void fit();
    // 06.10.2026: fit to a box in game coordinates (mm, Y down) - a room by its walkable floor, not by the sky around it
    void fit_box(const float mn[3], const float mx[3]);
    void orbit(float dx, float dy) { yaw_ -= dx * 0.01f; pitch_ += dy * 0.01f; if (pitch_ > 1.5f) pitch_ = 1.5f; if (pitch_ < -1.5f) pitch_ = -1.5f; }
    // 09.11.2026 (S33): the view's turn about its target (yaw 0: from -z of the game, +z up the picture) and its tilt (1.5: from above)
    void set_angles(float yaw, float pitch) { yaw_ = yaw; pitch_ = pitch > 1.5f ? 1.5f : pitch < -1.5f ? -1.5f : pitch; }
    void angles(float& yaw, float& pitch) const { yaw = yaw_; pitch = pitch_; }   // 09.11.2026 (S35: the probe)
    // 15.12.2026 (S144, the player: "the view I set in the viewport stays, whatever I switch to"): the point it turns about, how
    // far its eye is, its turn, and the box of what it showed (fit's middle and size) - its owner takes them and puts them back
    // (ui.cpp build_selection) on what it shows now: the same turn; a thing of about the same size (0.8 .. 1.25 of it: a costume)
    // - the same point (moved with the box's middle) and distance; another size - its point and distance scaled to it, so a
    // shotgun after Regina shows as she did
    struct Cam { float target[3] = {0, 0, 0}, dist = 5, yaw = 0.6f, pitch = 0.35f, center[3] = {0, 0, 0}, radius = 1; };
    Cam cam() const {
        Cam c;
        for (int k = 0; k < 3; k++) { c.target[k] = target_[k]; c.center[k] = center_[k]; }
        c.dist = dist_; c.yaw = yaw_; c.pitch = pitch_; c.radius = radius_;
        return c;
    }
    void set_cam(const Cam& c) {
        float s = c.radius > 1e-4f ? radius_ / c.radius : 1.0f;
        if (s > 0.8f && s < 1.25f) s = 1.0f;
        for (int k = 0; k < 3; k++) target_[k] = center_[k] + (c.target[k] - c.center[k]) * s;
        dist_ = c.dist * s < 0.05f ? 0.05f : c.dist * s;
        yaw_ = c.yaw;
        pitch_ = c.pitch;
    }
    void pan(float dx, float dy);
    void zoom(float steps) { dist_ *= powf(0.88f, steps); if (dist_ < 0.05f) dist_ = 0.05f; }
    // лицевая сторона полигонов игры в нашем виде (x, -y, -z) — по часовой (проверено: изнутри комнаты видно стены)
    bool textured = true, vcolors = true, wire = false, lit = true, grid = true, skeleton = false, cull = false, front_cw = true;
    // 10.11.2026 (S37k, the player: "an option to change how the room is shown: backface culling, wireframe, a see-through one...
    // in this state it is awkward to watch the room, to place the light: it is all closed, because of the two-sided textures"):
    // 0 Solid - as before; 1 No backs - only the faces turned to the eye (two-sided ones too: the room opens from outside);
    // 2 X-ray - every face see-through, from both sides; 3 Wireframe - the edges of all the faces, no fill. A click and a box
    // find what the picture's depth has (X-ray, Wireframe: the nearest face, as in Solid without culling)
    enum { LOOK_SOLID, LOOK_NO_BACKS, LOOK_XRAY, LOOK_WIRE };
    int look_mode = LOOK_SOLID;
    bool culls() const { return look_mode == LOOK_NO_BACKS ? true : look_mode == LOOK_SOLID ? cull : false; }
    bool backs_on() const { return look_mode == LOOK_SOLID; }   // a two-sided one's back drawn (and found by a click)
    int tris() const { return ntris_; }
    // 06.10.2026: правка расстановки мышью — точка игры (мм, Y вниз) → пиксель вида последнего кадра (от левого верхнего угла);
    // пиксель → точка на плоскости игры y = gy (луч камеры). false — за камерой / мимо плоскости
    bool project(float gx, float gy, float gz, float& sx, float& sy) const;
    bool ground(float sx, float sy, float gy, float& gx, float& gz) const;
    // 13.11.2026 (S53, box select): a polygon of the game (mm, Y down, n = 3 or 4 points) on the screen - its part before the
    // near plane (clipped there, so a polygon past the eye is found too); up to n + 1 points out in sx, sy, 0 - all behind the eye
    int project_poly(const float (*g)[3], int n, float* sx, float* sy) const;
    // 01.11.2026: the ray under a pixel of the last frame in game coordinates (mm, Y down): o + t d, d of length 1, t >= 0
    bool ray(float sx, float sy, float o[3], float d[3]) const;
    // 01.11.2026: look at a point of the game (mm, Y down) from the side the view has now; size_mm - how much around it fills
    // the view (0 - as far as now)
    void focus(float gx, float gy, float gz, float size_mm = 0);
    // 01.11.2026: the view from a fixed camera of the game: its eye and target (mm, Y down)
    void look_from(const float eye[3], const float target[3]);
    // 06.11.2026 (R6): through a camera of the game as the console draws its 320 x 240 picture - its eye and target (mm, Y
    // down) and projection distance h (the picture is 120 / h up and down of the middle; 0 - the usual 320); the view 4:3
    void game_cam(const float eye[3], const float target[3], float h) {
        look_from(eye, target);
        fovy = 2 * atanf(120.0f / (h > 1 ? h : 320.0f));
    }
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): flying - the view moves where it looks (m: ahead, to the right, up the world's up);
    // look turns it about its eye (pixels, as orbit); the point it turns about, its eye (mm, Y down)
    void fly(float fwd, float right, float up);
    void look(float dx, float dy);
    // 01.11.2026 (review): the point it turns about d m ahead, the eye staying (a flight turns about a near point, then about
    // what the middle of the view shows)
    void pivot_ahead(float d);
    void target_mm(float g[3]) const { g[0] = target_[0] * 1000.0f; g[1] = -target_[1] * 1000.0f; g[2] = -target_[2] * 1000.0f; }
    void eye_mm(float g[3]) const;
    float fovy = 0.8f;   // vertical field of view (radians): the Studio's own; a camera of the game - as the game shows it
    // 03.12.2026 (S103, the review): the near plane, mm of the game along the view: through a camera of the game the game's own,
    // H/2 of its shot (pt_renderer.c rr_znear: its camera clips every triangle there, the part nearer is not drawn); 0 - the
    // studio's (1% of the way to the point it turns about)
    float near_mm = 0;
    float size_m() const { return radius_ * 2; }

private:
    // (06.11.2026: id - the triangle's place in set_mesh's list, for ids_in_box)
    // (10.11.2026, S37j: gp - GameLight's polygon number + 65536 x its RL_* flags)
    // (12.11.2026, S45: zb - TriFx::zback, 1 - behind by depth; 09.12.2026, S113: + 2 - TriFx::sn, its corners' normals in n)
    // (13.11.2026, S52: mv, cen - TriFx::mv and its triangle's middle in the view's m: the depth step, dstep)
    // (14.12.2026, S137: emoff - set_emissive's areas of its texture it does not glow with, bit n the n-th)
    // (25.12.2026, S193: lm - set_moves: where it was baked, the view's m: its texel of the light map; only while something is moved)
    struct Vtx { float p[3]; float uv[2]; uint8_t c[4]; float n[3]; float id = 0; float gp = 0; float zb = 0; float mv[3] = {0, 0, 0}, cen[3] = {0, 0, 0}; float emoff = 0; float lm[3] = {0, 0, 0}; };
    // (06.11.2026: back - the reversed copy of a two-sided one, drawn while the view culls; ghost - not drawn, ids_in_box only)
    // (S36: texrule - a back of TriFx::tex_two only, gone under gamecam_cull)
    // (S47: opq - Opaque, MTri::opq: the page's texels 0000 drawn black, uOpq; a picture of mods keeps its own alpha)
    struct Batch { unsigned tex; int first, count; bool semi; int mode; bool back, ghost, mod = false, texrule = false, opq = false;
                   uint16_t tpage = 0xFFFF, clut = 0; float um[4] = {256, 256, 0, 0}; };   // mod - a picture of mods (no STP); (S129)
                   // its texture's page and the UV to its texels (a page: x 256; a picture of mods: x its size, + its corner)
    // where a triangle's picture comes from (one per 3 verts_): its page and palette, the game's UV, the decoded page
    struct TriSrc { uint16_t tpage, clut; uint8_t u[3], v[3]; unsigned page; bool semi; int mode; bool back = false, ghost = false, texrule = false, opq = false; };
    bool back_off(const Batch& b) const { return b.back && (!cull || !backs_on() || (b.texrule && gamecam_cull)); }
    unsigned page(const Vram& v, uint16_t tpage, uint16_t clut);
    unsigned put_page(uint64_t key, const uint32_t* px);   // a 256 x 256 RGBA page as a texture of pages_ (09.11.2026, S33)
    void rebatch();   // UV and batches of every triangle: a picture of mods (mods_) or its page
    void upload();
    void build_grid();
    bool unproject(float sx, float sy, float a[3], float b[3]) const;   // a pixel -> the near and far points (view space)
    LitTable lt_;   // (S36) set_lit's
    // (S37j) set_game_light's: the map (RGBA16F, linear), the table (RGBA32F), the fixtures (RGBA32F: place and reach in the
    // view's m, then the light); the moon in the view's space
    unsigned lm_tex_ = 0, lm_tab_ = 0, glow_tex_ = 0;
    int game_relit_ = 0, gn_ = 0;
    int live_row_ = -1;       // 22.12.2026 (S182): the lamps' row under the table of polygons (-1 - none)
    int game_th_ = 0;         // (S195) the table's rows
    bool game_map_ = false;   // 14.12.2026 (S139b): set_game_light got a map - the room's relight is live (uRelOn)
    unsigned mesh_gen_ = 0;
    bool gmoon_ = false;
    float gmdir_[3] = {0, 0, 0}, gmcol_[3] = {0, 0, 0};
    float gamb_[3] = {0, 0, 0};   // (S125c) set_game_light's ambient: the back of a polygon of the map (uGAmb)
    std::vector<EmArea> em_;      // (S129) set_emissive's areas
    std::vector<uint8_t> em_off_;   // (S137) and its triangles' areas they do not glow with
    unsigned em_gen_ = ~0u;          // (S137) the mesh (mesh_gen_) those went into verts_ for
    bool ok_ = false;
    unsigned prog_ = 0, lprog_ = 0, vao_ = 0, vbo_ = 0, lvao_ = 0, lvbo_ = 0;
    unsigned fbo_ = 0, color_ = 0, depth_ = 0;
    int fw_ = 0, fh_ = 0;
    std::vector<Vtx> verts_;
    std::vector<float> lbase_;   // 09.11.2026 (S35): set_level's places of verts_ (the view's metres), for level_shift
    std::vector<float> mbase_;   // 25.12.2026 (S193): set_mesh's places, normals and middles of verts_ (9 a vertex), for set_moves
    unsigned mbase_gen_ = 0;     // the mesh (mesh_gen_) they are of; 0 - nothing moved
    std::vector<std::pair<int, int>> mid_;   // (a triangle's number, its place in tsrc_), in order, for set_moves's more
    unsigned mid_gen_ = 0;
    std::vector<Batch> batches_;
    std::vector<TriSrc> tsrc_;
    std::vector<ModTex> mods_;
    int mod_tris_ = 0;
    std::map<uint64_t, unsigned> pages_;   // (09.11.2026, S33: a level's pictures - their own keys over 32 bits)
    std::vector<float> lines_, lines2_, grid_;
    int ntris_ = 0;
    // скелетная модель: исходные данные вершин
    struct SkinV { int vi; int bone; };
    std::vector<SkinV> skin_;
    std::vector<std::array<int16_t, 3>> sv_, sn_;
    std::vector<std::pair<int, int>> bone_links_;
    std::vector<float> bone_pts_;
    float center_[3] = {0, 0, 0}, radius_ = 1;
    float yaw_ = 0.6f, pitch_ = 0.35f, dist_ = 5, target_[3] = {0, 0, 0};
    float mvp_[16] = {};                 // матрица последнего кадра (project / ground)
    float zbz_ = 0;                      // (S45) the last frame's clip z of TriFx::zback: ids_in_box draws as the picture
    float deye_[3] = {0, 0, 0}, dp_ = 0;   // (S52) the last frame's eye (the view's m) and -P[14]: the depth step (dstep)
    int vw_ = 0, vh_ = 0;
    // 06.11.2026 (box select): the numbers' picture of ids_in_box (its own colour and depth, the view's size)
    unsigned ifbo_ = 0, itex_ = 0, idepth_ = 0;
    int iw_ = 0, ih_ = 0;
    void drop_ids();
    bool dirty_ = false;
    // 01.11.2026 (item 20): the models of mods - as given (game coordinates), as drawn (view), their batches and skeleton
    void pose_mods(const std::vector<BoneXf>& b);
    std::vector<ModVtx> mods_v_;
    std::vector<Vtx> mverts_;
    std::vector<ModBatch> mbatches_;
    ModSkel mskel_;
    bool mskel_on_ = false, mdirty_ = false, hide_game_ = false;
    unsigned mvao_ = 0, mvbo_ = 0, gen_ = 0;
    // 11.11.2026 (S37p): set_figure's vertices (the view's space), its batches by picture, its buffer
    struct FigBatch { unsigned tex = 0; int first = 0, count = 0; };
    std::vector<Vtx> fverts_;
    std::vector<FigBatch> fbatches_;
    unsigned fvao_ = 0, fvbo_ = 0;
    bool fdirty_ = false;
    // 02.11.2026 (4.2 rest, F11): the outlines - their triangles in view space (one buffer, each a range, its box), the mask
    // they are drawn into (the picture's depth shared: what is hidden), the programs; made at the first outline, the mask
    // again at a new size
    struct OutlineDraw { int first = 0, count = 0, px = 2; float col[4] = {1, 1, 1, 1}, lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0}; int box[4] = {0, 0, 0, 0}; };
    void draw_outlines(const float mvp[16], int w, int h);
    void drop_mask();
    std::vector<OutlineDraw> outl_;
    std::vector<float> overts_;
    bool odirty_ = false, mask_bad_ = false;
    unsigned oprog_ = 0, eprog_ = 0, ovao_ = 0, ovbo_ = 0, evao_ = 0, mfbo_ = 0, mtex_ = 0;
};

}  // namespace dc
