// rides.h - 25.12.2026 (S193): THE ROOM'S RIDES. The player: "there are lifts in the game that work by running these wall polygons
// round, hiding and showing them in time, while the lift stands still"; "they are used for different moments of the story, and they
// have segments that lie one over another, the door of one floor, the door of another, at one place... all must go by the story, by
// the scripts of the game... I must have a choice where to go, to the first floor, to the second, and the segments put in or taken
// away. The same with the corridors".
// A ride - a run of the room's script (room_vm.h) in which big pieces of the room go on their way while she stands: the walls of a
// lift (ST60F, ST40C, ST409), the tunnel and the river running past (ST611, ST612, ST60C). Found by running the script as the game
// does - in through each door, each answer to its questions, the story flags it tests - no list of rooms.
#pragma once
#include <functional>

#include "room_vm.h"

namespace dc {

// a big piece, as the game takes it for the light that rides along (gpu_vk_raster.cpp dc_lmst_ride_make): its polygons, its box, mm
constexpr int kRidePolys = 8, kRideBox[3] = {2000, 1500, 2000};

struct RoomRide {
    std::string id;                        // "S0804": the first command that moves its walls and is of no ride before it (its old place
                                           // in the script; "N3" a new one): each ride has its own
    VmOptions opt;                         // the run that shows it
    int from = 0, to = 0;                  // its ticks: the first and the last a big piece moves
    int in = 0, out = 0;                   // the room she came in from and the one the script lets her out to after it (0xSRR; 0 none)
    std::vector<int> slots;                // the sections of the big pieces that move
    std::vector<int> movers;               // the commands (atoms) that move them
    std::string story;                     // the story flags the run has set: "0/202 set"; empty - none
    std::string from_name, to_name;        // the floors' own words ("1F", "B1": the answers of the game's questions); empty - none
    int way[3] = {0, 0, 0};                // how a big piece goes at its fastest, mm a tick
    bool talk = false;                     // somebody speaks while it goes (a TEXT with no question): a scene of the story
    bool part = false;                     // only a part of a scene: its routine run by itself (the whole scene waits on a fight)
    bool back = false;                     // the way back of another one: `in` and `out` are changed over
    std::set<uint32_t> at_start, at_end;   // the groups of the big pieces that move, seen right before it and right after
};

struct RideRoom {                          // what the search needs of a room
    const FileContent* c = nullptr;
    const ScriptImage* im = nullptr;
    const std::vector<ScriptAtom>* atoms = nullptr;
    std::vector<VmDoorIn> doors;           // the doors that lead into it
    VmOptions base;                        // the options of every run (the roster, the block, the figures...)
    std::function<std::string(int)> floor; // the floor a room (0xSRR) is on by the game's map (ride_floor); empty - not on it
};

// every ride of the room, each once; runs - how many runs it took (at most `cap`)
std::vector<RoomRide> room_rides(const RideRoom& r, int* runs = nullptr, int cap = 260);
// the word of a floor of the game's map (iface_map.h: Facility 1F, 2F, B1, Outdoors, Outdoors B1, Facility B2, B3) for a room
std::string ride_floor(int room);
// the groups of the room that are big pieces (their index in RoomInfo::groups)
std::vector<char> ride_big_groups(const FileContent& c);

// 25.12.2026 (S193): the sections of a state another one paints over: the PS1 draws the pieces of a room by their order (CREATE +4,
// SETSORT: the larger the farther; the same - the larger slot first), so of two versions of a wall at one place (the shaft without a
// gate and the gate of a floor) the later one is seen. whole[k] - 1: all of section k is covered; off[k] - its triangles that are
// (ride_tri_key, in order), as the game leaves them out (its DC_ROOM_PAINTED, pt_renderer.c rv_build). cams - the slots whose order a
// camera's own routine sets (ride_cam_sorts): a trick of the fixed cameras, the game's rule leaves them alone. gone (S195) - the
// triangles the room's marks leave out (ride_tri_key, in order): not there - they paint over no one (the game's DC_ROOM_PAINTED_BAKE).
// only (S197) - of that section alone, whole[only] and no more; mesh - the groups' polygons kept from tick to tick (ride_mesh: of this
// very room): a run asked tick by tick takes a tenth of the time
struct RidePainted {
    char whole[kVmSections] = {};
    std::vector<uint64_t> off[kVmSections];
};
inline uint64_t ride_tri_key(const MTri& t) { return (uint64_t)t.rec << 2 | (uint64_t)(t.part & 3); }
struct RideMesh;
std::shared_ptr<RideMesh> ride_mesh();
RidePainted ride_painted(const FileContent& c, const VmState& s, const std::vector<char>* cams = nullptr, const std::vector<uint64_t>* gone = nullptr, int only = -1, RideMesh* mesh = nullptr);
std::vector<char> ride_cam_sorts(const RoomInfo& r, const std::vector<ScriptAtom>& atoms);

// 26.12.2026 (S202, the player in ST611, the T-Rex after the cart: "in the studio a piece of the wall is there together with the
// lift"): has the scene put another hall in the room's place - the share (0..1) of the plan of the big pieces the run began with
// (start) that big pieces not there then stand on now: the running tunnel where the station was. 0 - one of the former is drawn
// still. The room's own sections alone (type 0, hung on nothing), by the boxes of their groups at their places
float ride_hall_taken(const FileContent& c, const VmState& start, const VmState& now);
constexpr float kRideHall = 0.25f;     // of all the rooms' scenes: ST611's 0.49..0.92, the next ones 0.10 and 0.08 (a safe, a door in the room's view)

}  // namespace dc
