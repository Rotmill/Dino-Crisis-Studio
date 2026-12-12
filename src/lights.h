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
    uint8_t raw[20] = {};              // a point of the game: its record (the bytes not named above)
    bool operator==(const RoomLight& o) const;
    bool operator!=(const RoomLight& o) const { return !(*this == o); }
};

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
// (S37i) a directional light: its turn (0 along +Z, 90 along +X) and how far down it shines, degrees - its own aim when that
// gives the way of its dir (the game's vector), else worked out from dir (down -90..90); a set aim may go past 90 either way
void light_dir_aim(const RoomLight& L, float aim[2]);
// sets a directional light's aim and its dir's way (dir keeps its length; none - 4096)
void light_set_dir_aim(RoomLight& L, float turn, float down);

// 12.11.2026 (S38h, the player: "give me an option to make the light's shadows stronger, a slider"; "the polygons' edges are not
// smoothed by the light"; "without the new lighting the room looks better: the depth, the chiaroscuro"; "the seats' legs and the
// vent turned a flat grey, as if with no textures") - the room's look: lights.json "look" {shadow, painted, smooth, bounce}; the
// game's bake of the room takes it (pt_renderer.c lj_parse, gpu_vk_raster.cpp rl_finish); none - as before
struct RoomLook {
    float shadow = 1.f;    // the shadows' strength: 0 none, 1 as the lights give them, up to 10 deeper
    float painted = 0.f;   // how much of the painted light and shade (the polygons' corner colours) the tone keeps, 0..1
    float smooth = 0.f;    // the light smooth across the edges of polygons meeting at up to this angle, 0..90 degrees
    float bounce = -1.f;   // the share the walls pass on, 0..0.95 (-1: the game's own)
    bool is_default() const { return shadow == 1.f && painted == 0.f && smooth == 0.f && bounce < 0.f; }
    bool operator==(const RoomLook& o) const {
        return shadow == o.shadow && painted == o.painted && smooth == o.smooth && bounce == o.bounce;
    }
    bool operator!=(const RoomLook& o) const { return !(*this == o); }
};
// into a lights.json (the default look: none there) and out of it (none or not numbers: the default)
void look_to_json(json& j, const RoomLook& k);
RoomLook look_from_json(const json& j);

}  // namespace dc
