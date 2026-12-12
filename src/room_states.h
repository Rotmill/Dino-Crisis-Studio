// 01.11.2026 (player: "rooms change their state, several versions of the same sections: see all of them at once and switch
// between them - one state at one moment of the story, the others at another, where the room was wrecked or the like"):
// the versions of a room the game builds. The game picks the shots of a room by its phase (camera record +1, low 4 bits: the
// shot works only if mask & (1 << phase); the room start sets 0, the script sets it with 22 05 00 00 + 2A 00 0A 00 <v>) and
// the sections of a shot by flags (TESTFLAG + BRANCH in the routines of the start and of the shots). A state: the start's
// routine and each live shot's routine replayed as the game's own room build does (runtime pt_renderer.c rb_run), the CREATEs
// a shot leaves shown. Shots of another phase over the same places are left out, over other places kept (rp_classify).
#pragma once
#include "script_edit.h"

#include <map>
#include <set>
#include <string>

namespace dc {

// 13.11.2026 (S50): a CREATE a state's replays leave in a slot, shown or hidden (one entry a command: shown in any replay - shown)
struct RoomPiece {
    int slot = -1;
    int64_t at = 0;
    uint32_t gp = 0;
    bool vis = false;
};

struct RoomState {
    std::vector<std::pair<int, bool>> flags;   // the flags set (bank * 1000 + bit); all others clear
    int phase = 0;
    std::vector<int> shots;                    // camera records replayed (indices into RoomInfo::cameras)
    // CREATEs left shown: the old place in the script; a new command (label #N) - pieces.h kNewPieceAt + N, as the pieces'
    // "at" (13.11.2026, S50: it was -1 - N, and a state picked hid the player's new pieces)
    std::set<int64_t> shown;
    std::set<uint32_t> groups;                 // their groups (address & 0x1FFFFF)
    std::vector<RoomPiece> pieces;             // (S50) every CREATE left in a slot, shown or hidden
};

// 13.11.2026 (S50, the player: "an easy timeline or a drop-down list - the start state, then the wrecked state, if the game has
// two states; or a state that changes bit by bit, as in the room with the tyrannosaur: while it runs after Regina it wrecks the
// place, its pieces replaced one after another... super casual, super simple"): the scenes of a room - each event routine (not
// the room start, not a camera's own, not a part another routine calls) walked from a state as the room build walks (calls in
// place, jumps, the state's flags and what the walk sets), its CREATE / DESTROY / SHOW of the room's slots in that order. A step:
// the slot commands next to each other in the script (one moment of the game), kept when the picture changes
struct RoomStep {
    std::set<int64_t> shown;                   // the CREATEs shown after it (as RoomState::shown)
    std::set<int64_t> made;                    // the CREATEs it makes or shows (the view marks them)
    std::vector<int> slots;                    // the slots it changes
    int64_t at = -1;                           // its first command (as RoomState::shown)
    int creates = 0, destroys = 0, shows = 0, hides = 0;
    int sub = -1;                              // the routine it is of
};
struct RoomScene {
    int sub = -1;                              // its routine; -1 - all of them one after another (the room's events in order)
    std::vector<RoomStep> steps;               // [0] - the state before it
    std::set<int> slots;                       // every slot it changes
};
std::vector<RoomScene> room_scenes(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const RoomState& st);

struct RoomStates {
    std::vector<RoomState> list;               // distinct by `shown`; the first sets the fewest flags (the room as first met)
    std::set<int64_t> met;                     // every CREATE the replays ran into
    std::set<int64_t> any;                     // (S53) every CREATE some state leaves shown (the room in any of them)
    int tried = 0;                            // flag combinations replayed (up to 3 flags set at once)
    bool capped = false;                       // more combinations than were tried
};

RoomStates room_states(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms);
// the flags of the state as the scenario writes them: "0/60 set, 9/12 clear"
std::string room_state_flags(const RoomState& s);

// 11.11.2026 (S38f, the player in ST106: "in Display I play the cutscenes and there are none with Gail - where are they?"): the
// moment of the story a routine plays in. When with `base` the room start (sub 0 and what it runs in its task) leaves an actor
// `sub` commands (SELECT 2 n in it and what it runs and starts, n not made there) out of the room at its end: the fewest flags
// set more under which the room start starts `sub` (FORK; or a routine it starts may) with all of them there. out - base and
// them, why - "0/22 set, 0/26 set, 0/33 set". false - nothing to set (its actors there, or no such flags): out - base
bool room_sub_flags(const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, int sub, const std::map<int, bool>& base,
                    std::map<int, bool>& out, std::string* why = nullptr);

}  // namespace dc
