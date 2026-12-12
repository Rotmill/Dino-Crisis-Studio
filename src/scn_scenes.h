// 14.10.2026 (player 10.10: "enemies come by the scenario the way the game does it: through a door, jumping in through a
// window, with their own scene - take the game's scenes"): an enemy's entrance as a block of ordinary script commands, so
// it works in any room and in the release as it is. Two scenes of the game, rebuilt from what their code does:
// - come in: the follower scene of 0x5B (func_80059D80 steps 1..6): sounds 7 and 8 at the opening, Regina stops and is
//   hidden, the camera cuts to a fixed view, the raptor appears and plays its entrance (AI state 1 / 0x25 - RELEASE 0x3B
//   with 0x25 gives exactly that word), then the room cameras and the player's control come back. 0x5B itself needs a
//   roster dinosaur of the room next door that was close to Regina - this one comes every time.
// - leap in: the window of ST10A sub 8: the raptor outside, walls ignored (actor field 16 = 0x8000), the camera cut,
//   "leap to" a point inside (0x3A raptor mode 4), shown after 10 frames with the glass sound 144, then back to its AI.
// Both stand inside "If the raptor's death flag is clear": killed once, it does not come again (like the game's own).
#pragma once
#include <set>
#include "scenario.h"
#include "scn_ops.h"

namespace dc {

enum ScnSceneKind { SCENE_COME_IN = 0, SCENE_LEAP_IN = 1, SCENE_COUNT };

struct ScnScene {
    int kind = SCENE_COME_IN;
    int slot = -1;                 // actor slot 0..9
    int death_flag = 0;            // bit of flag bank 4
    int signal = -1;               // bit of flag bank 3 (room signals): "arrived" of the moves
    uint8_t dkind = 2, variant = 0, ai = 1;
    uint16_t hp = 0;
    uint32_t model = 0, motions = 0;
    int place[3] = {0, 0, 0}, turn = 0;   // where the raptor appears (the door / outside the window)
    int land[3] = {0, 0, 0};              // leap in: where it lands
    int eye[3] = {0, 0, 0}, target[3] = {0, 0, 0};   // the scene camera
    // a fighter of its kind ("ROOM MODEL MOTIONS", species_fighter): its motions come in on build; empty - the room's own
    // raptor already is one. Without it a scene's raptor (ST10D: 3 motions) would twist and fly once it hunts
    std::string from;
};

const char* scn_scene_name(int kind);
// values that fit the room (death_flag is the caller's: it must be free in the whole game). false + err: not possible here.
// model 0: the room has no raptor - the caller names a fighter of another room (model, motions, from): the build brings
// its body and motions in, as for any enemy in any room
// 01.11.2026 (STUDIO_REVIEW_1101 4.1): near - a point clicked in the view (mm, Y down): the raptor comes in through the door
// nearest to it (no door: at the point), leaps in at it; nullptr - the room's first door
bool scn_scene_defaults(const std::vector<ScriptAtom>& atoms, int kind, ScnScene& s, std::string& err, const float* near = nullptr);
// 10.12.2026 (S121): the bits of flag bank 3 (the room's signals: 64 bits, zeroed when a room is entered) the room's lines
// use - the flag lines that test, wait for, set or clear one (0x14 0x18 0x25 0x26), the done flags of scripted moves (0x3A +3,
// 0x5A +2: the game's code raises them when the move ends) and the flags of zones (0x28: type 2 sets one, 7 examine, 11 switch)
std::set<int> room_signals_used(const std::vector<ScriptAtom>& atoms);
// a lasting signal of the room none of them uses, from the top (63 .. 32); -1 - every one taken. Bits 0..31 live one tick: the
// game zeroes them every tick (func_8004A554: 16..31 right after the task runner, 0..15 after the actors), so a signal there
// reaches only the tasks after its setter in that tick. The enemy scenes and the flag blocks take their signals here
int room_signal_free(const std::vector<ScriptAtom>& atoms);
// the scene as a tree node; its atoms are appended to `atoms`
ScnNode scn_scene_build(std::vector<ScriptAtom>& atoms, const ScnScene& s);

// The studio shows such a block as ONE line with plain fields (player 14.10: "a constructor a non-programmer understands";
// "everything still there if wanted" - its commands open with More). Found again by its shape, so script.txt needs nothing.
bool scn_scene_detect(const std::vector<ScriptAtom>& atoms, const ScnNode& n, ScnScene& s);
// what to show and drag in the 3D view: the raptor (place and turn), where it lands, the camera (atom = the line holding it)
std::vector<ScnPoint> scn_scene_points(const std::vector<ScriptAtom>& atoms, const ScnNode& n);
// the copies of the raptor's place inside a block (where it holds, where the sounds play) follow its place; every block
void scn_scenes_fix(Scenario& s, std::vector<ScriptAtom>& atoms);
// the plain fields of the studio back into the block's lines (place, turn, temper, HP, where it lands, the camera)
void scn_scene_apply(std::vector<ScriptAtom>& atoms, const ScnNode& n, const ScnScene& s);
// the scene as a new event (a wait, the scene, End) started at the picked line of `region` ("Start event", a free task
// slot): it never holds up the event it is added to (room start goes on setting the room up)
bool scn_scene_add(Scenario& s, std::vector<ScriptAtom>& atoms, int region, const std::string& key, const ScnScene& sc,
                   int wait, std::string& err);

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): ready blocks - one entry of "+ Add" puts in the lines the game's own scripts use for
// the same thing (the rooms and places each pattern was copied from: scn_scenes.cpp)
enum ScnBlockKind { BLK_WAIT, BLK_FLAG_SET, BLK_FLAG_CLEAR, BLK_MESSAGE, BLK_ITEM_GIVE, BLK_ITEM_TAKE, BLK_CAMERA, BLK_CHANCE,
                    BLK_MUSIC,   // 02.11.2026 (4.2 rest, 17f): room music (0x6A)
                    BLK_COUNT };

struct ScnBlock {
    int kind = BLK_WAIT;
    int frames = 30;          // wait, camera shot: how long (30 per second)
    int flag = -1;            // set / clear flag: bank * 1000 + bit (-1: none picked yet)
    int item = 0;             // give / take: the bit of flag bank 11 the item is held by (the item table's b: its own number)
    int camera = 0;           // camera shot: the record of the room's camera list (0x30 mode 9 takes its place in the list)
    bool hands_off = true;    // camera shot: the player's control off and the enemies standing by meanwhile
    bool glide = false;       // camera shot: glide back to the room camera (0x30 mode 0 with 1)
    int chance = 50;          // with chance: percent, 1..99
    bool pause = true;        // message: the game paused until the player closes it
    ScriptSym text;           // message: the text - an old place (target) or a new text atom (tnew); at and type are the builder's
    // 02.11.2026 (4.2 rest, 17f): room music - the value of the game's music table (group << 4 | variant; 0x0FFF: none), the room
    // (stage << 8 | room, -1: none picked), the music started as the player comes in (0x8000)
    int music = 0x0FFF;
    int room = -1;
    bool on_entry = true;
};

const char* scn_block_name(int kind);
// the lines of a block as tree nodes, in order (atoms appended to `atoms`); a chance block ends with its If - the lines it
// holds go into it. false + err: a value does not fit
bool scn_block_build(std::vector<ScriptAtom>& atoms, const ScnBlock& b, std::vector<ScnNode>& out, std::string& err);
// a chance block found again by its shape: ns[i] is its If and the three lines before it make the random number; its percent
// (-1: not one). The game's rooms have none (their random tests jump on other conditions)
int scn_chance_at(const std::vector<ScriptAtom>& atoms, const std::vector<ScnNode>& ns, int i);
// 02.11.2026 (4.2 rest, b2b): the lines a chance block's If takes with it when it is deleted - the three before it and the line
// right after it that picks the object picked before the block again (its builder puts one there when a later line needs it);
// `before` - the object picked before the block (category, number) as the event's lines go. Empty: ns[i] is not a chance block
std::vector<int> scn_chance_lines(const std::vector<ScriptAtom>& atoms, const std::vector<ScnNode>& ns, int i, std::pair<int, int> before);

}  // namespace dc
