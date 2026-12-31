// Room display bake (06.11.2026, player: "I set everything up right in the studio, then it goes to the main session so that it
// bakes it into the mod, and the rooms finally show right in any mode"). The keys the game and the studio share
// (WORK_2026-10-31_STUDIO/room_display/ROOM_DISPLAY_PLAN.md, section 4): a group of the room mesh - gp (its RAM address &
// 0x1FFFFF, 6 hex digits) and sig (FNV-1a 32 over x, y, z of its vertices); a polygon - (gp, t | q, i). The game's export
// (4.1, RoomBake/export) is read, the bake (4.2, RoomBake/display) written: UTF-8 without BOM, through .tmp and a rename.
#pragma once
#include <array>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "content.h"
#include "gltf.h"

namespace dc {

uint32_t fnv1a32(const uint8_t* p, size_t n, uint32_t h = 0x811C9DC5u);

// a group of the room mesh in RoomInfo::groups order (MTri::group of the room part)
struct BakeGroup {
    uint32_t gp = 0, hdr = 0, tri_off = 0, quad_off = 0, sig = 0;
    uint16_t nt = 0, nq = 0;
};
std::vector<BakeGroup> bake_groups(const FileContent& c);   // empty - no room mesh
// 25.12.2026 (S190): the sky of the room - a group of its mesh whose corners go from one edge of the game's coordinates to the other (x
// from below -30000 to above 30000, as the block has them: a room places it moved), as the game tells it (pt_renderer.c sky_sync,
// 24.12.2026; the player there: "separate the sky ... in the light as a whole it must not count ... as in the original, about the same
// tone, and that is all"). One dome of 72 polygons in 13 rooms; no other group goes so far. The groups in bake_groups' order, all but
// the sky's emptied (poly_of finds the sky's polygons alone); none - no sky. DCME_BAKE_SKY=1 - none: baked and lit as the walls, as before
std::vector<BakeGroup> sky_groups(const FileContent& c);

// a polygon: tq 't' (a triangle, 40 B) or 'q' (a quad, 52 B), i - its record in the group's array; tq 0, i -1 - the whole group
struct PolyKey {
    uint32_t gp = 0;
    char tq = 0;
    int i = -1;
    bool operator<(const PolyKey& o) const { return gp != o.gp ? gp < o.gp : tq != o.tq ? tq < o.tq : i < o.i; }
    bool operator==(const PolyKey& o) const { return gp == o.gp && tq == o.tq && i == o.i; }
};
bool poly_of(const std::vector<BakeGroup>& g, const MTri& t, PolyKey& k);   // false - not a polygon of the room mesh
std::string hex_up(uint32_t v, int digits);    // 0x101770, 6 -> "101770"
bool hex_parse(const std::string& s, uint32_t& v);
std::string room_st(const std::string& stem);  // "ST10D" -> "10D"; "" - not a room file
json poly_json(const PolyKey& k);              // {"gp", "t", "i"}; the whole group - gp only
bool poly_from(const json& j, PolyKey& k);
std::string poly_name(const PolyKey& k);       // "101770 q5", "101770" (the whole group)

// the game's export 4.1 as read
struct ExpDecision {
    PolyKey k;
    std::string rule, modes, act;
    std::vector<int> shots;
    double value = 0;
    bool dry = false;
};
struct RoomExport {
    bool ok = false;
    std::string err, made, fnv;    // fnv: FNV-1a 32 of the file's bytes, 8 hex digits
    json j;
    std::vector<ExpDecision> dec;
    std::map<std::string, std::string> rules;
    std::set<std::string> unread, no_preview;
};
bool read_export(const fs::path& f, RoomExport& e);

bool rule_on(const std::string& v);                 // "0" and "" - off
std::string mark_of_act(const std::string& act);    // drop -> hide, side -> side_only, the others as they are
bool mode_has(const std::string& modes, int mode);  // modes "orig" | "modern" | "both"; mode 0 Original, 1 Modern
bool shots_have(const json& shots, int shot);       // an empty list (or none) - every shot

// The player's work on a room (what the Display view edits, in the room's history). One room for both modes (player 06.11:
// "not two instances, one etalon"): Original and Modern only look at it, Original through a camera of the game.
//   {"pieces": [{"gp", "show": always | never}], "marks": [{"gp", "t", "i", "mark", "value"}], "rules": {ENV: value} - only the
//    ones the player set, "cut": [{"shot", "gp", "t", "i", "cut": true - not drawn in the shot, false - drawn}] and "shot_cut":
//    {"<shot>": {"near", "radius", "shape"}} - Original's cut in front of the camera of a shot, "scenes": [...]}
// 07.11.2026 (player: "a shape of a box or a cylinder in front of each camera... a timeline of the shots, groups of polygons
// with Hide / Show keys"): "shape": {"kind": "box" | "cylinder", "depth", "width", "height" (mm), "on"} - not drawn while the
// camera looks: a polygon with any part in front of its eye up to depth along its view and within width / 2 across (a box:
// height / 2 up and down; up - the game's -Y square to the view); a room camera's in shot_cut (orig_cut in the file), a shot
// of a scene's in its scene: "scenes": [{"id", ..., "shots": [{"cut": "0FE4" (the old place of the command that cut to it) |
// "#3" (its number in the scene), the shape's fields}], "groups": [{"name", "polys": [{"gp", "t", "i"}], "keys": [{"tick" (of
// the scene, 0 - its first), "cut" + "after" (ticks after that cut - the game finds the shot by it), "hide"}]}]}] - a group
// is hidden from a key "hide": true to the next "hide": false while the scene runs (before its first key - drawn)
// 19.11.2026 (S76): a key's "one_sided": true - from it the group's polygons have only their front drawn, whatever makes them
// two-sided (a two_sided mark, two_sided_tex, the game's own rule: see-through, transparent texels); none - as the room has
// it. Each key holds the group's whole state from its tick: the last key at the tick or before it gives "hide" and "one_sided"
// The file (4.2) is that plus made, groups (gp -> sig of this disc), from_export / export_fnv, base ("modern" - the export's
// Modern set, "room" - every group the script places), every rule's value (the game's where the player set none, "rules_set" -
// the ones he set), after his marks the marks of the decisions of the rules on (each with "from": the rule; none on a polygon
// he marked; their modes and shots as the game's) and "orig_cut" - [{"shot", "off", "near", "radius", "cut": [...], "keep": [...]}]
// (S96: and "one": [...], "two": [...] - the sides in the shot, "shot_sides" below)
// 06.11.2026 (player: "a real shift of the geometry... and so it is baked"): a mark that moves (pull, push, twin_lose) has in the
// file "move": [x, y, z] - mm added to each corner of its record in its group's own coordinates (ui_rooms.cpp bake_moves; the
// player's own in his doc too, the Pull / Push / Move of the view); two_sided - its back drawn. 08.11.2026: "home" - Original
// position: as the disc has it, no move of the rules (their other decisions of it stay: it is no polygon of the player's) or his
// own (Pull / Push take it off); in the file with "move" [0, 0, 0] - the game adds a polygon's moves up. 22.12.2026 (S183): no
// Twin winner (twin_win) any more: a file with it reads as his Push of what it put behind (bake_doc_of_file)
// 20.11.2026 (S77, the player: "on the Two-sided button... clicked once - two-sided, clicked again - one-sided"): a mark
// "one_sided" - only its front drawn, whatever makes it two-sided (two_sided_tex, the game's own rule: see-through, transparent
// texels, the marking, the player's list), in both modes; of the kind of two_sided (a polygon has one of them)
// 12.11.2026 (S39): "layers" {gp: 0-9} - the pieces' layers, "poly_layers" [{gp, t, i, layer}] - a polygon's own, "layers_on" /
// "layers_hide" false - off / the covered behind, none hidden; in the doc and the file as set. The file's marks "from": "layer" -
// hide (covered whole by a higher layer's polygons) or twin_lose with "move" (6 mm behind the one over it). A piece's hides are in
// force while a piece of a higher layer is in the room (the game's bk_layer_lift); 10.12.2026 (S117): a hide with "by" {gp, t, i}
// - covered whole by its own piece's polygons alone (a polygon's own layer over its twin in the piece), "by" the one of them over
// it (its gp the mark's own) - in force while the piece is drawn, whatever the other pieces
// 02.12.2026 (S96, the player: "for a given camera... to say that in this view these polygons are hidden or one-sided. As I can do
// now with the cutscenes"): "shot_sides" [{"shot", "gp", "t", "i", "side": "one" | "two"}] - a polygon's (or a whole group's) side
// in one shot of Original only (In camera N of the Marks; its Hide there - "cut" of the shot): "one" only its front, whatever makes
// it two-sided (its two_sided mark, two_sided_tex, a cutscene's side, the game's own rule), "two" its back too, whatever makes it
// one-sided (its one_sided mark, one_sided_tex, a cutscene's side, the game's own rule); its "cut" there over both. A polygon has
// one side in a shot; the key only while it has one. In the file - "one": [...], "two": [...] of the shot's entry of "orig_cut"
json bake_doc_new();
json bake_doc_of_file(const json& file);   // the file read back: the player's part (marks with "from" left out)
// 13.11.2026 (S58, the player: "in the room's textures - to set whether a texture is two-sided or not"): "two_sided_tex"
// [{"tpage": "XXXX", "clut": "XXXX"}] - the room's two-sided textures (a texture of the room's Textures is its page and palette,
// content.cpp crops_for_mesh): every textured polygon of the room with that page and palette - the room's, its pieces', the
// Studio's own - has its back drawn, in both modes and under the game's cameras, as a Two-sided mark of its own (the game:
// pt_renderer.c bk_tex_two). In the doc and the file as set
std::set<std::pair<uint16_t, uint16_t>> two_sided_tex(const json& doc);
bool two_sided_tex_has(const json& doc, uint16_t tpage, uint16_t clut);
void two_sided_tex_set(json& doc, uint16_t tpage, uint16_t clut, bool on);   // the key goes when the last one does; on - out of one_sided_tex
// 20.11.2026 (S78, the player: "the same switch in the textures' editor: two-sided or not, or one-sided"): "one_sided_tex"
// [{"tpage": "XXXX", "clut": "XXXX"}] - the room's one-sided textures: every textured polygon of the room with that page and
// palette has only its front drawn, whatever the game's own rule makes it two-sided (see-through, transparent texels, the
// marking, the player's list), in both modes and under the game's cameras; a polygon's own Two-sided mark still draws its back
// (its mark over its texture's). A texture is in one of the two lists at most. In the doc and the file as set
std::set<std::pair<uint16_t, uint16_t>> one_sided_tex(const json& doc);
void one_sided_tex_set(json& doc, uint16_t tpage, uint16_t clut, bool on);   // the key goes when the last one does; on - out of two_sided_tex
// 20.11.2026 (S79, the player: "to set apart that in the cutscenes a texture, or all the textures in this room, are one-sided or
// two-sided... or a particular cutscene picked, and in this cutscene the textures are one-sided or two-sided"): the sides of the
// room's textures in its cutscenes. A cutscene's entry of "scenes" (by "id"; one made for it has the "id" only) and "all_scenes"
// {} (every cutscene of the room) hold "two_sided_tex" and "one_sided_tex" as the room's (two_sided_tex_set, one_sided_tex_set on
// them) and "tex_all": "two_sided" | "one_sided" - every polygon of the room (textured or not: the room's, its pieces', the
// Studio's own). While a cutscene runs, the first that has a say: its group's One-sided key at the tick (only its front), the
// cutscene's texture, its "tex_all", every cutscene's texture, their "tex_all" (S80, the player: "It is just a rule, and it acts.
// And by default my marks stand until I change them" - over a polygon's own marks too), a polygon's own One-sided mark (only its
// front) or Two-sided mark (the player's, no "from": its back), the room's texture (two_sided_tex / one_sided_tex; its
// one_sided_tex under a polygon's own Two-sided mark), the game's own rule. In the doc and the file as set
int tex_all_side(const json& scope);                 // "tex_all": 0 none, 1 one-sided, 2 two-sided
void tex_all_side_set(json& scope, int side);        // 0 - the key goes
const json* scene_entry_find(const json& doc, const std::string& id);   // scenes[] by "id", nullptr - none
json* scene_entry_make(json& doc, const std::string& id);               // made {"id"} when none
const json* all_scenes_find(const json& doc);        // "all_scenes", nullptr - none
json* all_scenes_make(json& doc);
void scene_sides_tidy(json& doc);                    // a cutscene's entry with its "id" only goes, "all_scenes" empty goes
struct SceneSides {                                  // of a cutscene: [0] its own, [1] every cutscene's
    std::set<std::pair<uint16_t, uint16_t>> one[2], two[2];
    int all[2] = {0, 0};
    bool any() const;
    int side(uint16_t tpage, uint16_t clut, bool textured) const;   // 0 - none of them (the room's), 1 one-sided, 2 two-sided
};
SceneSides scene_sides(const json& doc, const std::string& id);    // id "" - no cutscene: none
// 21.11.2026 (S81, the main session from the player's ST109: the game met none of a cutscene's commands at the places the bake
// named - the bake took their places on the disc, the game runs the script the studio built into STxxx.DAT; the player: "if
// something in the studio is out of date, it is to be brought up to date in the studio", "no more guessing on the fly"): a
// cutscene's "id" and the "cut" of its shots and of its groups' keys in the FILE name the places of their commands in the
// script built (ConvertReport::places). In the studio (the doc) they stay by the command's place on the disc ("S0610", "06D0",
// "06D0.2") or a new command's number ("N3"): a change of the script moves no setting of the player's. places: such a name
// without its "S" and its tail ("0610", "N3") -> the place built ("0690"). bake_places_out names the file's so and writes
// "script_places" {the file's name: the studio's} of those that differ ("S0690": "S0610", "0750": "06D0"; none - no key); a
// name whose command the script built has not stays as it is ("~" + it where a command built is named so: the game finds none).
// bake_places_in names them back ("script_places" goes; a file without it - the studio's names, as every bake before S81).
// bake_places_rekey: a bake file renamed so - 1 written, 0 the same (or no cutscenes), -1 not read or not written
using ScriptPlaces = std::map<std::string, std::string>;
void bake_places_out(json& file, const ScriptPlaces& places);
void bake_places_in(json& file);
int bake_places_rekey(const fs::path& f, const ScriptPlaces& places, json* now, std::string& err);
bool export_has_modern(const RoomExport* e);
// dec (09.11.2026, S28): the decisions to bake in place of the export's (the export's with those the calculation made on the
// room's saves, ui_rooms.cpp disp_save_room)
json bake_file(const json& doc, const std::string& st, const std::vector<BakeGroup>& g, const RoomExport* e,
               const std::map<std::string, std::string>& game_rules, const json& orig_cut, const std::string& made,
               const std::vector<ExpDecision>* dec = nullptr);
bool bake_read(const fs::path& f, json& file, std::string& err);
// .tmp, then a rename; 22.12.2026 (S182): one there that does not read goes aside first (kept: its name then, else "")
bool bake_write(const fs::path& f, const json& file, std::string& err, std::string* kept = nullptr);
// Not baked, Baked (07.11.2026: the dev game takes it - its why says when made with no export or from the rules only), Out of
// date, Not taken (base not "room") - why
// calc_fnv, calc_n (09.11.2026, S28): the FNV and the number of the decisions the calculation makes now on the room's saves
// ("" - none made): a bake made with other ones of them is Out of date
std::string bake_state(const json* file, const RoomExport* e, const std::vector<BakeGroup>& g, std::string& why,
                       const std::string& calc_fnv = std::string(), int calc_n = 0);
std::string now_stamp();   // "2026-11-07 12:00:00", local time

// 03.12.2026 (S104, the player in ST103: "to pick just the polygons and set them that the texture is two-sided... or in a piece
// too some function, to pick all the polygons of this piece and edit them"): the polygons of a piece's copy (a "from" entry of
// pieces.h: one group the build puts at the end of the room block for each "from" text, convert.cpp) have keys of their own in
// the Studio - gp piece_copy_gp of the "from" text (upper case, script_edit.h piece_from_text): past the room's 21 bits, its low
// 21 bits on 1F0000..1FFFFF (no mesh group of the game is there: the game masks a gp so, a key of the doc read by it finds no
// group); tq and i - its record among the copy's triangles or quads. The doc keeps them so; the file (Save) has the group the
// build put there instead, with its sig in "groups" and "piece_copies" {that group: the "from" text} (read back so). What has
// no such group (the room does not build, the copy went into the memory for mods, the piece took other polygons since) is held
// in "piece_copies_held" [{"at": the JSON pointer of its array, "item"}]: the game reads neither key
uint32_t piece_copy_gp(const std::string& from);
inline bool piece_copy_key(uint32_t gp) { return gp > 0x1FFFFFu; }
inline bool copy_key_of(const MTri& t, PolyKey& k) {   // a polygon of a copy (MTri::cgp, ci): its key; false - none
    if (t.group != 0xFFFF || !t.cgp) return false;
    k.gp = t.cgp;
    k.tq = t.part ? 'q' : 't';
    k.i = t.ci;
    return true;
}
void piece_copy_name_set(uint32_t gp, const std::string& name);   // poly_name of its polygons: "piece 12 q5" (the pieces' slots)
// the signature of a group's bytes d as the game checks it (bk_check): x, y, z of each corner (6 bytes at +8n) of its triangles
// (40 B each, from tri_off) in order, then of its quads (52 B each, from quad_off); bake_groups and the build's copies take it
uint32_t bake_sig(const Bytes& d, uint32_t tri_off, uint32_t nt, uint32_t quad_off, uint32_t nq);
// the doc's copies in the file: their keys (piece_copy_gp) -> the build's group (gp 0 - none: its entries held) and its sig
struct CopyOut {
    std::string from;   // the "from" text
    uint32_t gp = 0, sig = 0;
    bool unbuilt = false;   // 05.12.2026 (S104, review): gp 0 - the room the game reads has no such copy yet (not the memory for mods)
};
// every entry of the file's arrays with a copy's gp: that group's (its sig into "groups", "piece_copies") or held; "layers" of a
// copy - its group's or held too. Returns the entries held
int bake_copies_out(json& file, const std::map<uint32_t, CopyOut>& copies);
void bake_copies_in(json& file);   // the file's keys of the copies back to the doc's, the held ones in place (bake_doc_of_file)
// 05.12.2026 (S104): the copies' keys the entries of a file of the doc have (bake_file, before bake_copies_out)
std::set<uint32_t> bake_copy_keys(const json& file);

// 08.11.2026 (R8, contract 4.3 v1): the collision of a room as edits of the disc's records - RoomBake\collision\STxxx.json,
// the game applies it in G5 (instead of a room of mods\rooms). "sig" - FNV-1a 32 of the disc's collision by rows 0..16 (the
// row's floors, 20 bytes each, then its walls, 16 bytes each): the edits are for that collision only. "floors" and "walls" -
// per row: {row, i, set} the changed fields of record i of the row on the disc (core.h names), {row, add} a new record at
// the end of the row (in the order of the file), {row, del} a record off in place (the numbers do not shift; how - G5)
uint32_t collision_sig(const Collision& c);
// the studio's edits (its Delete erases, its new records go to the end of a row) read as edits of the disc's records: the
// cheapest reading, a record kept in place first; made - "" for none
json collision_bake(const std::string& st, const Collision& disc, const Collision& edited, const std::string& made);
// the edits applied as the game would: the sets, the records off, the adds; out - the records left (those off taken out), as
// the studio holds them. false - not for this collision (sig) or a bad edit (err)
bool collision_bake_apply(const Collision& disc, const json& bake, Collision& out, std::string& err);
bool collision_same(const Collision& a, const Collision& b);   // the same records in every row

// 13.11.2026 (S49, the player: "what is dynamic, what hides there and what does not"; the main session's rule of 13.11 - its
// Python sample WORK_2026-11-12_WAVE\round_2200\dynscan.py, the game's pt_renderer.c dyn_build): which groups of a room the
// STORY changes, read from the room script. Routines: init = 0 and what it CALLs / RESTARTs; shot = the cameras' own (byte +2
// of a camera record) and what they call or fork, and the observer tasks that read the camera; event = the rest. The start
// states - init played for each answer of its flag tests (up to 6). A group's letters (dynscan's):
//   a - init leaves it visible in some flag states, not in all (a version of the room chosen at entry)
//   b - an event routine creates it;  c - an event routine takes its slot (DESTROY 3, or a CREATE there: a swap)
//   e - an event shows or hides its slot and no shot routine does
//   H - an event hides it, visible at the start, for good;  S - an event shows its slot, hidden or empty at the start
//   P - an event creates it in a slot, then hides the slot (a prop of a scene)
// H, S, P - the game keeps the rules of 1.07 for these (its narrow rule); a, b, c, e - the studio says them, the game does not
// act on them. never: a slot a shot routine hides, no shot routine and no event shows, and the routines of every camera hide it
// (or it is hidden or empty at the start in every state) - its groups are never seen in the game (ST10B's chairs).
struct RoomDyn {
    bool ok = false;
    std::string err;
    int subs = 0, n_init = 0, n_shot = 0, n_event = 0, states = 0, flag_tests = 0;
    std::map<uint32_t, std::string> why;               // gp -> its letters, sorted as dynscan prints them ("Hce")
    std::map<uint32_t, std::set<int>> slots, by;       // gp -> the slots it stands in; the event routines that change it
    std::set<int> shots, inits;                        // the shot routines; init's
    std::set<int> cam_toggle;                          // slots a shot routine shows or hides
    std::map<int, std::set<int>> ev_toggle;            // slot -> the event routines that show or hide it
    std::map<int, std::set<uint32_t>> never;           // slot -> its groups: hidden in every shot that touches it, no event shows it
    std::map<uint32_t, std::set<int>> never_of;        // gp -> those slots of its
    // a slot's own letters (a piece of the Pieces list is a slot: two pieces of one group are two slots, a piece the studio cut out
    // of a group points at that group until the build): a - what the slot shows at entry differs between the start states (a
    // CREATE in a branch of a flag test); b, c, e, H, S, P - as the groups', of the slot
    std::map<int, std::string> slot_why;
    // 26.12.2026 (S200, the player: "nothing dynamic is to be baked, by the same rules"; ST10D's fans, ST105's shutter, ST200's hatch
    // were baked as standing: the story file came from runs of the script that did not come to every routine): slot -> the groups the
    // script moves or turns there while she is in the room -> the routines that do; letter m. MOVE_BY 31, ROTATE_BY 33, PLACE 36,
    // TURN 37, SET 2A / CALC 2B / POP 39 / 51 of the place or the turn (properties 3..8) on SELECT 3 slot, in a routine the game comes to
    // (the start, the cameras', a run zone's, a follower's and what these start: the later acts keep routines nobody starts). Not a move:
    // what the start itself puts in its place (but what it adds to round after round is one), what a camera's routine places for its own
    // view, the whole scene put elsewhere in a tick together with her (ST405, ST509), a tremble of less than a patch of the light map
    // (ST408's engine, 5 mm). The group: the one the routine, or the one that starts it, made in that slot before; else every group put
    // there but the room's own walls a camera's routine puts at the room's zero (ST50A). With them what hangs on a piece that moves
    // (ATTACH 54) and what is made with an animation (a type but 0). Not here: the walls the lift of the stages 4, 6 and 9 runs round
    // (58 of type 16h: slots 0..2, 0..4) - there is one at each place all the time, the light of what stands counts on them (ST40C's
    // platform got a third darker without them); the story file's word stays
    std::map<int, std::map<uint32_t, std::set<int>>> moved;
    // 26.12.2026 (S203, the player of the big lift, ST60F: "there are corpses baked into its floor that are not there at the moment ... it is
    // to be baked without the corpses"): what the start of the room leaves in its slots, way by way (dyn_start). start - the pieces (at: the
    // place and the turn of the CREATE); start_ways - each different end of the start, a mark a piece: 1 it stands in its slot, 2 only a
    // routine the start sets off (FORK) may put it up, 0 neither. Empty: no way ends, or too many
    struct StartPiece {
        int slot = 0;
        uint32_t gp = 0;
        std::array<int16_t, 6> at{};
        bool operator<(const StartPiece& o) const { return std::tie(slot, gp, at) < std::tie(o.slot, o.gp, o.at); }
    };
    std::vector<StartPiece> start;
    std::vector<std::vector<uint8_t>> start_ways;
};
// sec - the script section (the directory of routines first, offsets from the section's start); cam_subs - the routine of
// each camera record (its byte +2; 0 - none)
RoomDyn room_dyn(const Bytes& sec, const std::vector<int>& cam_subs, int stage);   // stage: RoomInfo::stage (the lift of its own)
// 26.12.2026 (S203): the pieces of the start that come and go with the story, slot -> groups: on a way of the start without the piece nothing
// takes its place - no piece of another version of the room (one that never stands together with it) over half of its floor. A thing: ST60F's
// corpses, ST308's puddle, what lies on ST607's shelf. A wall or a floor the story picks one of (ST106, ST406, ST509) is not one: there is one
// at that place always, the version she meets is baked. By the boxes of the groups at their places
std::map<int, std::set<uint32_t>> room_start_goes(const FileContent& c, const RoomDyn& d);
// the section and the cameras' routines of a room block as it is (c.room: parse_room)
bool room_dyn_inputs(const Bytes& blk, const RoomInfo& r, Bytes& sec, std::vector<int>& cam_subs);
std::string room_dyn_narrow(const RoomDyn& d);         // "10001C:H 101034:S ..." - the narrow marks (dynscan's NARROW line)
// the letters in words, one line each (for a tooltip); "" - none
std::string room_dyn_words(const RoomDyn& d, uint32_t gp);
bool room_dyn_never(const RoomDyn& d, uint32_t gp);          // never seen in any of its slots
std::string room_dyn_label(const RoomDyn& d, uint32_t gp);   // short: "hides", "shows", "prop", "swap", "moves", "flags", "story", "never"; "" - static
std::string room_dyn_slot_label(const RoomDyn& d, int slot);   // the same of a slot (a piece of the Pieces list)
std::string room_dyn_slot_words(const RoomDyn& d, int slot);   // its letters in words, one line each; "" - none

// 03.12.2026 (S102; the second round's findings: a walk read straight through whatever the flags, a slot an event makes): what
// the game's room model takes from the room's script at the given flags (pt_renderer.c dc_room_script_build), walked as the game
// walks it (rb_run): each command once a walk, TESTFLAG 0x26 at the flags (bank * 1000 + bit, as VmState::flags; absent - clear)
// and BRANCH 0x0E by it, CALL / FORK / RESTART into their routines (8 deep), CREATE puts its group in its slot shown, DESTROY 3
// empties the slot, SHOW 3 shows or hides it; an unknown command and a zone 0x28 of type 12 or more end a walk.
//   made - the assembled set: the groups CREATEd with no place and no turn by the start (routine 0) and then the cameras'
//     routines, one walk for all, less a group the start's straight part (up to a FORK, RESTART or WAITFLAG) takes out of its
//     slot (DESTROY 3, a CREATE over it) and leaves in no slot, unless a fork of the start makes it (rb_init_swap_apply);
//   slot_gp, slot_any, shown, noted - each camera record with a routine (the first 64): the start, then the routine, each its own
//     walk: (slot, group) left shown, (slot, group) left in the slot, the groups left shown, the groups left in a slot; with no
//     camera's routine the start alone gives slot_gp and slot_any and nothing is noted (the game drops no assembled group then).
// The game counts the cameras of the zone phase in force and holds an Always group a camera of another phase shows (rsv_hold):
// every camera counts here. Not followed: a story fork's or an ended episode's groups (sf_*, sd_*), the versions of a placed piece
struct RoomShotSeen {
    bool ok = false, routines = false;
    std::set<uint32_t> made, shown, noted;
    std::set<std::pair<int, uint32_t>> slot_gp, slot_any;
    std::vector<std::pair<int, bool>> asked;   // the flags the walks read, with the values they had
};
RoomShotSeen room_shot_seen(const Bytes& sec, const std::vector<int>& cam_roots, const std::map<int, bool>& flags);
bool room_shot_same(const RoomShotSeen& s, const std::map<int, bool>& flags);   // the flags its walks read read the same in these
// a number of the model those flags give (the flags its walks read, with their values; never 0): one number - one model
uint64_t room_shot_sig(const RoomShotSeen& s);
// (S102, the third round) the model's place of group gp at the room's zero ("ident", md_has_ident): assembled, and no shot leaves
// it only hidden (rsv_lookup != 0). No script read (!ok): false
bool room_shot_built(const RoomShotSeen& s, uint32_t gp);
// (S102) the whole room's table load (md_whole_load) takes the section of slot k with group gp: some camera's shot leaves the slot
// shown with it and every shot that leaves a group there leaves that one (not s_ss_mixed); its group not built - the caller's test
bool room_shot_whole(const RoomShotSeen& s, int k, uint32_t gp);

// 29.11.2026 (S91, ST504): the room's body the game does not draw at the room's zero, as its md_body_put (pt_renderer.c). Of the
// groups no piece names (unnamed - pieces.h room_unnamed_groups of the script's pieces and the item models; groups - bake_groups
// of c): gp -> 2 - a model the game places itself (its polygons around the room's origin: the box within 500 of it in x and in z,
// at most 4000 across, of a group laid out as the room block's; or under 3 polygons), no copy of it at the room's zero, Show or
// not; 1 - the game draws such a group only as the player set it up (the bake keeps it Always or Force, and Force or any mark of
// his - no "from", of any kind, on any polygon of it or on the whole group), he has not. A Never group is not in it. bake - the
// doc or the file ("pieces", "marks"; a scene's pieces do not make the room's body); not the game's live checks (a slot of the
// table holding it, a group the script builds or ties to a section, the bake's signature of the group)
std::map<uint32_t, int> room_body_out(const FileContent& c, const std::vector<BakeGroup>& groups, const std::set<int>& unnamed,
                                      const json& bake);

}  // namespace dc
