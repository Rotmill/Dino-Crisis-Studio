// Placed pieces of a room: CREATE (0x23) commands of the room script that put a mesh group at its own place and turn
// (doors, hatches, boxes, fans, pipes...). 06.10.2026, player: "the dynamic objects stand in the middle by default - put them
// where the game puts them, and that position is what we will edit". Command layout (memory dc_room_placed_pieces):
// +1 slot, +2 animation, +3 OT mode, +4 u16 OT slot, +8 mesh group (RAM address), +12..+17 place s16 x3, +18..+23 turn
// s16 x3 (4096 = 360), +24/+28 animation pointers. The game puts a piece at  place + R*point  with R = Rx*Ry*Rz (the same as
// the runtime, pt_renderer.c bp_rot). A CREATE with no place and no turn is the room body, already in room coordinates.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "content.h"
#include "gltf.h"
#include "script_edit.h"   // 11.11.2026 (S38d): PieceFrom

namespace dc {

// pieces from the script text (script.txt view, so saved edits count):
// [{ "at": command offset, "sub": subroutine, "slot", "group": "8011A84C", "gi": group index in the room mesh (-1 - not in
//    it), "x","y","z" (mm, game Y down), "rx","ry","rz" (4096 = 360), "anim": byte, "placed": place or turn non-zero }]
// 08.11.2026 (STUDIO_REVIEW_1101 item 25): also "ot_mode", "ot_slot" (+3, +4); a new command of the text (label #N) has
// "at" = kNewPieceAt + N; a piece of another room - the line "from ROOM GROUP" right after its CREATE (script_edit.h) - has
// "from": "ROOM GROUP" and gi -1 (its group bytes are 0 until the build puts that room's group here)
constexpr uint32_t kNewPieceAt = 0x40000000u;
json room_pieces(const FileContent& c, const std::string& script_text);
// room triangles as the game shows them: a group the script puts at a place - moved and turned there (put twice - twice);
// groups no CREATE names stay as they are
// (an entry with "off": its group is named, the entry draws nothing - a state of the room without it, room_states.h)
// 01.11.2026 (4.2.10): src - for each triangle the entry of pieces that put it there (the first at that place), -1 - the room
// as it is (a click in the view tells a piece by it)
// 08.11.2026 (STUDIO_REVIEW_1101 item 25): foreign - the triangles of the pieces of other rooms ("ROOM GROUP" -> its group's
// triangles in its own coordinates, the pages and palettes the build gives them): such an entry ("from") is drawn at its place
// after the room's own ones, as no group of this room (group 0xFFFF)
// 12.11.2026 (S44, collroom.h): own - the room's triangles to place instead of the game's (each with its group: a model of the
// room in its mods folder, the parts it does not have as the game's)
// 13.11.2026 (S53): posed - a piece of anim type 3 (its animation's address in its CREATE) drawn as it rests after the
// animation (the view; the bake and the collision do not take it)
std::vector<MTri> room_tris_placed(const FileContent& c, const json& pieces, std::vector<int>* src = nullptr,
                                   const std::map<std::string, std::vector<MTri>>* foreign = nullptr,
                                   const std::vector<MTri>* own = nullptr, bool posed = false);
// 29.11.2026 (S91): the groups of the room mesh (MTri::group) no entry of pieces names - no CREATE of the script, no item model,
// no "was" of a replaced mesh ("off" and deleted entries name theirs too): the ones room_tris_placed draws at the room's zero as
// the room's body (the game's md_nm_scan names the same)
std::set<int> room_unnamed_groups(const FileContent& c, const json& pieces);
// 13.11.2026 (S54, the player: "the board breaks in the cutscene"): a piece of anim type 3 posed by its animation (ptr - the
// animation's address, its CREATE's +18) at its place x y z: age - ticks since the CREATE (the frame of that tick), -1 - at
// rest (the last entry's frame). R - the turn (row-major, as room_tris_placed's matrices), T - the place; false - no such
// animation (R and T not written)
bool anim_pose(const FileContent& c, uint32_t ptr, int x, int y, int z, int age, float R[9], float T[3]);
// 08.11.2026 (item 25): the room mesh group at that address of room c (a piece of it for another room): its index among the
// room part's groups, its triangles (own coordinates), its bytes as the build copies them (12-byte header, triangles of 40,
// quads of 52); false - c has no such group
bool piece_group(const FileContent& c, uint32_t group, int* gi = nullptr, std::vector<MTri>* tris = nullptr, uint32_t* len = nullptr);
// 11.11.2026 (S38d): the copy of a piece of picked polygons (script_edit.h PieceFrom; without polygons - its whole groups) of room
// c: its group's bytes as the build puts them (a 12-byte header - pointers 0, the build sets them; the triangles of 40 bytes, then
// the quads of 52), its triangles (own coordinates: group 0, rec in grp), mid - the middle of their box taken off their corners
// (with polygons; else 0); uv - the polygon textures of the mod on them (polygon_uv.json, of this room). false - no such group or
// polygon (err)
struct PolyUV;
bool piece_from_build(const FileContent& c, const PieceFrom& f, Bytes* grp, std::vector<MTri>* tris, int mid[3], std::string* err = nullptr,
                      const std::vector<PolyUV>* uv = nullptr);
// write place and turn of the pieces back into their command lines (bytes +12..+23); false - a line is gone
bool pieces_to_script(const json& pieces, std::string& script_text, std::string& err);
// 10.11.2026 (S36, the player: "duplicate, replace and delete pieces of the scene ... copy the whole chairs and put them in place
// of the two cut ones"). A CREATE of the game deleted: its line a 4-byte NOP (0D 00 00 00 - the script's offsets and jumps stay)
// with the command in its comment ("; deleted piece: 23 ... | its comment"); room_pieces gives it as an entry with "deleted"
// and "off", not "placed" (its group stays named: drawn nowhere, not as the room body); restored from that comment. A new
// command (#N) deleted - its line goes, and "from" under it. A mesh replaced: the CREATE's +8..+11 and "was GROUP" (the game's
// one, the first) in its comment - the entry's "was_gi" keeps that group named; back to it - the mark goes; "from" under it goes
bool piece_line_delete(std::string& script_text, uint32_t at, std::string& err);
bool piece_line_restore(std::string& script_text, uint32_t at, std::string& err);
bool piece_line_group(std::string& script_text, uint32_t at, uint32_t group, std::string& err);
// the bytes of the command at `at` ("@XXXX" or "#N"; a deleted one's - from its comment), "from ROOM GROUP" under it ("" - none)
bool piece_line_bytes(const std::string& script_text, uint32_t at, std::vector<uint8_t>& b, std::string* from = nullptr);
// the other lines naming section `slot` (SELECT 22 03 k, DESTROY 2F 03 k, SETSORT 3C k, SHOW 48 03 k, ATTACH to it 54 03 k):
// their "@XXXX" / "#N" and what they do
std::vector<std::string> piece_slot_uses(const std::string& script_text, int slot);
// 06.10.2026 (player: "the item placeholders are at their places, but the models still stand in the middle - spawn them
// where the game does"). Item models as the game puts them (zone handler 0x800574E0 -> func_8001A638): the model group of
// the item record at the middle of the zone diagonal (corners 0 and 2), Y 0, turn 0 (weapons and ammo, id < 11: Z 3072),
// then the script's own edits of that section right after the item: SELECT 3 s (22 03 s 00), 36 (place), 37 (turn),
// 2A (fields 3..8 = x y z rx ry rz). A zone moved in the Studio moves those x/z edits with it (as the save does).
// items: the room's item records (Items panel, with copies and removed). Entries like room_pieces plus "item": true.
json room_item_models(const FileContent& c, const std::string& script_text, const json& items);
void piece_rot(int rx, int ry, int rz, float M[9]);

}  // namespace dc
