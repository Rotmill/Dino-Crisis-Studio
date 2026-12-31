// lights.h - the room's lamps (09.11.2026, S32; the player: "the real light sources the mod has in the room: show them as a bulb
// under their own filter, edit the whole transform, the type - a point with a centre, an ambient light with no visible point that
// lights all softly, a directional one - the size of the source (a sphere or a stretched capsule) and the colour; by default all
// as the mod has them now").
// The game's table is the room block's section ptr[0] (ctx+348 in the game), 36 + 20 * lamps bytes:
//   head +0 u16 the lamps of set 1, +2 u16 of set 2, +6 flags (bit 0 - directional 1 on, bit 1 - directional 2 on), +8..10 the
//   ambient colour (GTE BK: byte << 4, 255 = full), +12 / +18 s16 x3 the two directional lights (the vector points to the light,
//   its length is the strength), +24 / +30 their colours (byte << 7, 128 = full); the other bytes stay as the game has them.
//   record +0..2 colour (128 = full), +3 on (0 off; 1 in set 1, 0x41 in set 2), +4/+6/+8 s16 the place (room mm, Y down),
//   +10 s16 the reach, +14 u16 the strength; +12, +16, +18 stay.
// An object of the game takes directional 1 instead of the lamps of set 1 while it is on (directional 2 - set 2).
// The game finds a lamp by its number (script op 0x5F moves or recolours lamp N): a lamp of the game keeps its number - one
// deleted or made another type stays in the table switched off, a new one goes to the end (set 2). The mod's renderer takes up
// to 32 lamps with a reach of 1..20000. What the table cannot hold - the size and the shape of a source, the turn of a point
// lamp, where the studio shows an ambient or a directional light, a third directional - stays in lights.json only.
// 09.11.2026 (S34): the game reads lights.json (<mods>\rooms\STxxx, the format dc-lights-*): a point's source by its number
// (game N), a new one by the table's record of the same place and reach; size 0 - the mod's default softness (130 mm); a
// capsule's middle at pos; the moon of a room with sky - directional 1, 2 when 1 is off, else the first one on past them.
// 10.11.2026 (S36, the player: "one more type of light, a cone ... and from some area ... the cone made a square, as the light of a
// monitor"): a spot - in the game's table a lamp as a point one (place, colour, reach, strength); its beam (where it shines, round or
// a rectangle, the half-angles, the soft edge, the face it shines from) - in lights.json only.
#pragma once
#include "gltf.h"

namespace dc {

enum { LT_POINT = 0, LT_AMBIENT = 1, LT_DIR = 2, LT_SPOT = 3 };
enum { LG_NEW = -1, LG_AMBIENT = -2, LG_DIR1 = -3, LG_DIR2 = -4 };   // RoomLight::game below 0
// LIGHT_SPAN_MAX (10.11.2026, S37d, the player: "let it stretch as the player wants, without a limit" - a spot's face stopped at
// 5 m; S37e, "yes, lift it" - a point's source, a sphere's or a capsule's radius, stopped at 5 m too; S37f, "yes, lift it" - a
// capsule's length stopped at 20 m): no cap of their own, the room's whole span (its places are the game's 16-bit mm)
enum { LIGHTS_MAX = 32, LIGHT_REACH_MAX = 20000, LIGHT_SPAN_MAX = 65535 };

struct RoomLight {
    int type = LT_POINT;
    int game = LG_NEW;                 // where it is from: the record's number (0..), LG_AMBIENT, LG_DIR1 / 2, LG_NEW
    bool on = true;
    int pos[3] = {0, 0, 0};            // room mm, Y down (an ambient or a directional light: where the studio shows it)
    int col[3] = {128, 128, 128};      // the game's bytes: a point and a directional 128 = full, the ambient 255 = full
    int radius = 3000;                 // a point: the reach, 1..20000
    int strength = 2048;               // a point: +14
    int dir[3] = {0, -4096, 0};        // a directional: the vector to the light (its length - the strength)
    float yaw = 0, pitch = 0;          // a point: the axis of its capsule; a spot: the way it shines (degrees, lights.json only)
    int shape = 0;                     // a point: 0 a sphere, 1 a capsule (lights.json only)
    int size = 0, length = 0;          // a point: the source's radius and the capsule's length, mm (lights.json only)
    float roll = 0;                    // a spot: its rectangle's turn about its axis, degrees (lights.json only)
    int beam = 0;                      // a spot: 0 round, 1 a rectangle (lights.json only)
    float angle[2] = {30, 30};         // a spot: the beam's half-angles, degrees 1..89 (round: [0]; a rectangle: its width, height)
    float soft = 5;                    // a spot: its soft edge, degrees (0..the half-angle)
    int area[2] = {0, 0};              // a spot: the face it shines from, mm (round: [0] its diameter; 0 0 - a point)
    float rot[3] = {90, 0, 0};         // (S37i) a spot: its rotation as the studio shows it (light_spot_rot; lights.json only)
    float aim[2] = {0, 90};            // (S37i) a directional: its turn and how far down it shines, degrees (light_dir_aim)
    bool from_place = false;           // (S170) a directional: it shines from its place (pos), not from far off - the bake lights
                                       // nothing past the plane through it, its shadows only from what is between (lights.json
                                       // "from_place", the studio's own, written only when on)
    int zone = 0;                      // (S173) a directional: where it lights - 0 everywhere, 1 a box, 2 a sphere (lights.json
    int zbox[6] = {0, 0, 0, 0, 0, 0};  // "zone", the studio's own, written only when set): the box - its low corner x, y, z and
    int zsph[4] = {0, 0, 0, 0};        // its high one (room mm, Y down); the sphere - its middle and radius
    uint8_t raw[20] = {};              // a point of the game: its record (the bytes not named above)
    std::string name;                  // 22.12.2026 (S184): the player's own name of it ("" - Lamp 3, New spot 1 ...; lights.json "name",
                                       // written only when given; not a part of the light - the light maps do not go by it)
    // 25.12.2026 (S193, the player of the lifts: "I want the lamps to ride with this scenery ... and respawn there"): the piece of the
    // room it hangs on when the game moves it: 0 - by the rule both have (dc_lampride.h: the piece it stands nearest to), 1 - none, it
    // stays, 2 - the piece ride_gp at ride_at (its group & 0x1FFFFF, its CREATE's place, mm). lights.json "ride", written only when set;
    // not a part of the light where it stands - the light maps do not go by it
    int ride = 0, ride_at[3] = {0, 0, 0};
    uint32_t ride_gp = 0;
    int uid = 0;                       // 27.12.2026 (S204): which lamp of the room in memory it is, whatever is changed in it (lights_number);
                                       // not a part of the light: not in lights.json, == does not go by it
    bool operator==(const RoomLight& o) const;
    bool operator!=(const RoomLight& o) const { return !(*this == o); }
};
// 22.12.2026 (S187, the review: naming a lamp and Save threw the room's light map away and none was baked instead): the same lights,
// whatever their names are (== goes by the names too: a name given is a change to save); (S193) and whatever they hang on
bool lights_same(const std::vector<RoomLight>& a, const std::vector<RoomLight>& b);

struct RoomLights {
    bool ok = false;
    int n1 = 0, n2 = 0;
    Bytes sec;                         // the section as the game has it
    std::vector<RoomLight> list;       // the lamps by number, the ambient light, the directional lights the table switches on
};

// the game's table (the section's bytes; size - the section's room in the block): false - not a table. centre: where an ambient
// or a directional light shows (the room's middle, a little over the floor)
bool lights_parse(const Bytes& sec, RoomLights& out, const int centre[3] = nullptr);
// the list into the section, over the game's table g; notes - what the table could not hold (English); from - the list's index
// each record of the table is written from (-1: none)
Bytes lights_build(const RoomLights& g, const std::vector<RoomLight>& list, std::vector<std::string>* notes = nullptr,
                   std::vector<int>* from = nullptr);
// lights.json and back (false - err says what is wrong)
json lights_json(const std::string& stem, const std::vector<RoomLight>& list);
bool lights_from_json(const json& j, std::vector<RoomLight>& list, std::string& err);
// true - the light has parts the table cannot hold (a point's source shape, size, turn; a spot's beam): lights.json keeps them
bool light_studio_only(const RoomLight& L);
// a lamp of the table: a point or a spot
inline bool light_is_lamp(int type) { return type == LT_POINT || type == LT_SPOT; }
// a spot: the way it shines (unit, game axes, Y down; yaw 0 along +Z, 90 along +X; pitch 90 up, -90 down), across its width,
// across its height (its roll turns those two about the first)
void light_spot_axes(const RoomLight& L, float d[3], float u[3], float v[3]);
// a spot's beam at the point p (game mm): 1 inside, 0 outside or behind its face, the soft edge between (its reach aside)
float light_spot_at(const RoomLight& L, const float p[3]);
// 10.11.2026 (S37i, the player: "in the Rectangle light turn and roll do the same, about one axis; I need to turn the lamp about
// three axes, 360 degrees"): the turn above (yaw, then pitch, then roll about the beam) loses an axis shining straight down - yaw
// and roll both spin it about the vertical. The studio shows a spot's rotation as three turns about the room's own axes (the
// view's: X, up Y, Z; each the right hand's way): first about X, then about Z, then about Y - as Maya's rotate order xzy. 0 0 0:
// it shines along +Z, its width along +X, its height down; X 90 - straight down; Y turns it about the vertical; Z leans it to a
// side. Two of them only meet with Z at +-90 (shining level, its width upright). The game still reads the turn: every rotation
// set gives it (light_set_rot); lights.json keeps both ("rot", the studio's own; "turn", the game's).
// a spot's rotation: its own rot when that gives its turn, else one worked out from the turn (each -180..180, Z -90..90)
void light_spot_rot(const RoomLight& L, float rot[3]);
// sets a spot's rot and the turn it gives
void light_set_rot(RoomLight& L, const float rot[3]);
// 16.12.2026 (S156): sets a spot's turn by its frame - d the way it shines, u across its width (game axes, Y down; u made square to
// d, its height across both as light_spot_axes has it): its rot to a tenth of a degree and the turn that gives (light_set_rot)
void light_set_frame(RoomLight& L, const float d[3], const float u[3]);
// (S37i) a directional light: its turn (0 along +Z, 90 along +X) and how far down it shines, degrees - its own aim when that
// gives the way of its dir (the game's vector), else worked out from dir (down -90..90); a set aim may go past 90 either way
void light_dir_aim(const RoomLight& L, float aim[2]);
// sets a directional light's aim and its dir's way (dir keeps its length; none - 4096)
void light_set_dir_aim(RoomLight& L, float turn, float down);

// 14.12.2026 (S129, the player: "I cannot mark a part of a material that should glow: the painted vertex shading of the game lights
// some places, and with my own light in the studio I cannot make that glow yet. Pick a texture, draw on it a rectangle or one with
// smoothed corners up to an oval - a 2D capsule - and all inside that shape lights the texture, as an emissive. The texture itself"):
// an area of a texture that glows - lights.json "emissive" (beside "look"), kept with the room's look. tpage, clut: the texture (a
// 15-bit page - its page alone); rect: u0, v0, u1, v1 in its page's texels (the edges between texels, 0..256, u1 > u0); round: its
// corners' radius, 0 square .. 1 half of its shorter side (a capsule: a square box - a circle); soft: its edge fading inward, in
// texels (0 - sharp, texel by texel); power: the glow, the texel's own colour times it added to its light
// 14.12.2026 (S137, the player: "only certain lamps should glow. The lamps are just a texture ... I would like to pick right in the
// room the lamps that glow, and the others stay unlit"): a polygon of the room mesh as the marks key it (roombake.h PolyKey: its
// group's header in memory & 0x1FFFFF, 't' a triangle or 'q' a quad, its record in the group's array)
struct GlowPoly {
    uint32_t gp = 0;
    char tq = 0;
    int i = 0;
    bool operator<(const GlowPoly& o) const { return gp != o.gp ? gp < o.gp : tq != o.tq ? tq < o.tq : i < o.i; }
    bool operator==(const GlowPoly& o) const { return gp == o.gp && tq == o.tq && i == o.i; }
};
struct TexGlow {
    uint16_t tpage = 0, clut = 0;
    float rect[4] = {0, 0, 0, 0};
    float round = 0.f, soft = 0.f, power = 1.f;
    // (S137) only: it glows on the polygons of polys alone (sorted, each once; lights.json "polys", may be empty - on none); else on
    // every polygon with its texture (no "polys")
    bool only = false;
    std::vector<GlowPoly> polys;
    bool operator==(const TexGlow& o) const {
        return tpage == o.tpage && clut == o.clut && rect[0] == o.rect[0] && rect[1] == o.rect[1] && rect[2] == o.rect[2] &&
               rect[3] == o.rect[3] && round == o.round && soft == o.soft && power == o.power && only == o.only && polys == o.polys;
    }
    bool operator!=(const TexGlow& o) const { return !(*this == o); }
};
constexpr int kGlowsTex = 8, kGlowsRoom = 64;   // the areas of one texture (the view's shader takes 8), of a room
constexpr int kGlowPolys = 4096;                // (S137) the polygons of one area
constexpr int kDynPolys = 16384;                // (S178) a room's dynamic polygons (RoomLook::dyn)
// the area is of this polygon's texture: its page's place and depth (a 15-bit page - any palette)
bool glow_tex(const TexGlow& g, uint16_t tpage, uint16_t clut);
// how much the texel (u, v) of its page glows, 0..1: its middle inside the shape - 1, outside - 0, the soft edge between: glow_cover_at
// its middle (a sharp area - the view's shader and the game take it so)
float glow_cover(const TexGlow& g, int u, int v);
// (S137) at a point of its page (in texels: texel u spans u..u + 1): a soft area (soft > 0) fades smoothly across its texels - the
// view's shader takes it at the point the fragment samples
float glow_cover_at(const TexGlow& g, float pu, float pv);
// (S137) it glows on that polygon (one of its texture): an area of every polygon, or that one among its polys
bool glow_on(const TexGlow& g, const GlowPoly& p);
// 17.12.2026 (S167, the player in ST309: "I cannot take polygons out of the emissive I put on: some parts of the pipes and two
// boxes stay white"): a triangle of the view and the room's emissive areas (the view's shader takes 8 of a texture) - 2: an area of
// its texture over its texels glows on it, 1: only such areas glowing on other polygons alone (Emissive glow: taken out), 0: none
// over its texels. have, p: its polygon as the marks key it
int glow_class(const std::vector<TexGlow>& G, const MTri& t, bool have, const GlowPoly& p);
// (S137) Edit Mesh's picked polygons and their textures (all: every polygon of the room with its texture); each area of a picked
// one's texture: GLOW_ONLY - it glows on the picked ones of its texture only; GLOW_TOO - on them too (an area of every polygon stays
// so); GLOW_NOT - not on them (an area of every polygon: on each one of its texture in all but them); GLOW_ALL - on every polygon with
// its texture again. Returns how many areas changed
struct GlowPolyTex {
    GlowPoly p;
    uint16_t tpage = 0, clut = 0;
};
enum { GLOW_ONLY = 0, GLOW_TOO = 1, GLOW_NOT = 2, GLOW_ALL = 3 };
int glow_pick(std::vector<TexGlow>& G, int op, const std::vector<GlowPolyTex>& picked, const std::vector<GlowPolyTex>& all);

// 12.11.2026 (S38h, the player: "give me an option to make the light's shadows stronger, a slider"; "the polygons' edges are not
// smoothed by the light"; "without the new lighting the room looks better: the depth, the chiaroscuro"; "the seats' legs and the
// vent turned a flat grey, as if with no textures") - the room's look: lights.json "look" {shadow, painted, smooth, bounce}; the
// game's bake of the room takes it (pt_renderer.c lj_parse, gpu_vk_raster.cpp rl_finish); none - as before
// 13.12.2026 (S123, the player: "a reset to the defaults in Room look"; "the defaults for all the rooms at once: take away all the
// baked vertex shading of the static, the ambient light for all the rooms at once, its intensity, the shadows' strength - the base,
// and then I go room by room adding the light sources"): own - the numbers the room sets itself; the others are the base's (all
// the rooms: lights\_base.json), their values here only shown (look_rebase); ambient - the room's ambient light times this
// 16.12.2026 (S153, the player: "make it so I can bake with several bounces of light"): bounces - how many times the light bounces
enum : unsigned { LK_SHADOW = 1u, LK_PAINTED = 2u, LK_SMOOTH = 4u, LK_BOUNCE = 8u, LK_AMBIENT = 16u, LK_BOUNCES = 32u, LK_FALLOFF = 64u,
                  LK_ALL = 127u };   // (S161) LK_FALLOFF
struct RoomLook {
    float shadow = 1.f;    // the shadows' strength: 0 none, 1 as the lights give them, up to 10 deeper
    float painted = 0.f;   // how much of the painted light and shade (the polygons' corner colours) the tone keeps, 0..1
    float smooth = 0.f;    // the light smooth across the edges of polygons meeting at up to this angle, 0..90 degrees
    float bounce = -1.f;   // the share the walls pass on, 0..0.95 (-1: the game's own)
    float ambient = 1.f;   // (S123) the ambient light: its ambient lights times this (1 as they give it, 0 none, up to 4)
    float bounces = -1.f;  // (S153) how many times the light bounces, 0..8 (-1: the game's own)
    float falloff = 0.f;   // (S161) the lamps' falloff: 0 the game's straight line, 1 physical (the inverse square), between mixed
    unsigned own = 0;      // (S123) LK_*: the numbers set here
    std::vector<TexGlow> glow;   // (S129) the areas of its textures that glow (lights.json "emissive"); not one of the numbers
    // 21.12.2026 (S178, the player: "a way to pick polygons and make them dynamic - not taken into the light map's bake"): his
    // dynamic polygons of the room mesh (lights.json "dynamic", sorted, each once): the map for the game keeps them out of the bake
    // as the later versions (meta bit 64: no patch, no shadow, no bounce; the game lights them by the room's lamps); not a number
    std::vector<GlowPoly> dyn;
    bool is_default() const { return own == 0; }   // (S123) none of its own: all of them the base's
    float get(unsigned bit) const {
        return bit == LK_SHADOW ? shadow : bit == LK_PAINTED ? painted : bit == LK_SMOOTH ? smooth : bit == LK_BOUNCE ? bounce
               : bit == LK_BOUNCES ? bounces : bit == LK_FALLOFF ? falloff : ambient;
    }
    void set(unsigned bit, float v) {
        (bit == LK_SHADOW ? shadow : bit == LK_PAINTED ? painted : bit == LK_SMOOTH ? smooth : bit == LK_BOUNCE ? bounce
         : bit == LK_BOUNCES ? bounces : bit == LK_FALLOFF ? falloff : ambient) = v;
    }
    bool operator==(const RoomLook& o) const {   // (S123) the numbers set here (what the others show is the base's)
        if (own != o.own || glow != o.glow || dyn != o.dyn) return false;   // (S129) its emissive areas too; (S178) its dynamic polygons
        for (unsigned b = LK_SHADOW; b <= LK_FALLOFF; b <<= 1)
            if ((own & b) && get(b) != o.get(b)) return false;
        return true;
    }
    bool operator!=(const RoomLook& o) const { return !(*this == o); }
};
// into a lights.json: (S123) only the numbers set here, "v": 2 (a number not there follows the base); none set - no "look";
// (S129) its emissive areas - "emissive" beside it (none - no "emissive"); (S178) its dynamic polygons - "dynamic" (none - no key)
void look_to_json(json& j, const RoomLook& k);
// out of it: the numbers there are set; (S123) a file of before ("v" none) - those apart from the game's own (1, 0, 0, none, 1)
RoomLook look_from_json(const json& j);
// (S123) the numbers k does not set: the base's (those it sets; the others the game's own)
RoomLook look_rebase(RoomLook k, const RoomLook& base);
// 27.12.2026 (S204; the game session dimmed two rooms by the player's word while the studio was open, and the studio would have put the
// lamps it had read before back over them; the player: "yes, teach it"): what lights.json keeps of the lights and the look
json lights_doc(const std::vector<RoomLight>& list, const RoomLook& k);
// each lamp of the room in memory has a number of its own (RoomLight::uid): a new one - none yet, or a copy with the number of the lamp it
// was made of - gets the next
void lights_number(std::vector<RoomLight>& list, int& next);
// f - the lamps read from the file again: the ones that are b's (as the file had them before) get b's numbers, the others new ones
void lights_number_as(const std::vector<RoomLight>& b, std::vector<RoomLight>& f, int& next);
// the lights changed outside the studio: b - as the studio had them from their file last, f - as the file has them now (numbered as b), m - as
// they are in the studio. What the studio did not change follows the file, what it did stays: number by number of each lamp and of each
// emissive area, one added or deleted on either side too. false - a number changed on both sides, each its own way: the studio's stays
bool lights_follow(const std::vector<RoomLight>& b, const RoomLook& bk, const std::vector<RoomLight>& f, const RoomLook& fk, std::vector<RoomLight>& m,
                   RoomLook& mk);

}  // namespace dc
