// 06.11.2026 (R5/R6, player: "the studio must be able to do this" - page through a room's script and its scenes and see which
// pieces are shown, where they stand and what replaced what; plan room_display 5, STUDIO_NOTES_1106 8): the room script run
// tick by tick the way the game runs it (docs/script_vm, room_vm.md).
// The game: 10 tasks of 176 B at 0x800C5010; the runner func_80055640 runs tasks 0..9 in order once per tick (a tick = one
// runner call = the unit of WAIT); task 0 runs sub 0 when the room is entered, FORK 0x01 starts a sub in a free task (1..8,
// 0xFF - the first free), task 9 is the camera's. The section table: 36 x 136 B at gamectx 0x800B7850 + 0x7CDC (+0 R,
// +20 TR, +32 place, +40 turn, +46 type, +48 gate: bit 0 alive, bit 1 shown, +60 group, +64 parent, +72 / +74 sort).
// What the game's code decides and not the script - an actor's scripted move ending (its done flag of bank 3), a bank 3 flag
// no command of the script sets, a set-flag zone, a voice or a message ending - the studio cannot run: such a wait is
// released after VmOptions::ext_wait ticks (or at the tick set for that flag in raise_at), and every event after it is
// marked `estimated`. A bank 3 flag that a task of the script sets itself (25 03 ii 01, a task-to-task signal) and that is
// not the done flag of a move under way is waited for like a story flag: until that task sets it (room_vm.md).
#pragma once
#include "content.h"
#include "script_edit.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace dc {

constexpr int kVmTasks = 10, kVmSections = 36, kVmActors = 11;   // actor 10 - Regina

struct VmSection {
    bool alive = false;                // gate bit 0 (CREATE)
    bool shown = false;                // gate bit 1 (CREATE shows it; 0x48 SHOW/HIDE: shown only when the value is 1)
    uint32_t gp = 0;                   // its mesh group (RAM address & 0x1FFFFF)
    int gi = -1;                       // that group's index in the room mesh (MTri::group), -1 - not a group of the room
    int type = 0;                      // CREATE +2: != 0 - a stage routine moves it every tick (the studio shows it at rest)
    int sort_mode = 0, sort_slot = 0;  // +72 / +74 (CREATE +3 / +4, SETSORT 0x3C)
    int parent = -1;                   // ATTACH 0x54: the section it hangs on (-1 none)
    int place[3] = {0, 0, 0};          // mm, game axes (Y down)
    int turn[3] = {0, 0, 0};           // 4096 = 360
    int64_t at = -1;                   // the CREATE that made it: its old place in the script (a new command: -1 - its nid)
    // added 06.11 (room_vm.cpp): the parent of any category and the CREATE's own pose
    int parent_cat = 0, parent_num = -1;   // ATTACH 0x54 +1 / +2: 3 section, 2 actor, 4 effect object; 0 - none
    int rest_place[3] = {0, 0, 0};     // the CREATE's place and turn (a typed section is drawn there)
    int rest_turn[3] = {0, 0, 0};
    // 13.11.2026 (S54): the tick of the CREATE that made it, and a typed CREATE's data address (+18, 0x80xxxxxx; 0 - none): a
    // section of type 3 is posed by that animation (anim_pose) - its frame at the ticks since the CREATE (at rest when made at 0)
    int made = -1;
    uint32_t data = 0;
    // 13.11.2026 (S55): its last SHOW / HIDE (or a sort mode that took it in or out) ran in task 9 - a camera's shot of a
    // zone, not an event (vm_hid_by_camera: the probes tell a shot's hide from an event's; S102 - Page through's Always holds a
    // piece the game's model holds whatever hides it)
    bool cam_set = false;
    // 03.12.2026 (S102): the game's room model after the tick (pt_renderer.c md_steady_on; room_vm.cpp model_tick). taken - the
    // model holds a place it took from the table where this section stands: a section of the room's own (type 0, hung on
    // nothing) shown at the end of two ticks in a row, the same group, place and turn ("added"), or, as the room is built anew,
    // one whose slot a camera's shot leaves shown with its group (md_whole_load); its group not built then; held whatever hides
    // it after, until the game lets it go (let) or builds its group. built - its group is in the room build at the tick's flags
    // (the model's place at the room's zero). let - why the model's place here is let go: 1 the game blinks it (shown and hidden
    // four times within 240 ticks under one camera record: for the rest of the run), 2 moved away, or its slot taken or destroyed
    // by an event (back when a slot shows it there again; a place of the whole room - when its slot holds it there again), 3
    // turned at its place (for good), 4 its slot swapped to another group (back as 2), 5 two versions of one place; 0 - none, or
    // held. Without the model (VmState::model false) built is false, the rest the same
    bool taken = false;
    bool built = false;
    int let = 0;
};

struct VmCamera {
    int rec = -1;                      // the camera record in force (index into RoomInfo::cameras; 0xB796E)
    bool scripted = false;             // the script holds the camera (0x2E / 0x4C / 0x4B / 0x30 mode != 0)
    int mode = 0;                      // 0x30
    float eye[3] = {0, 0, 0}, target[3] = {0, 0, 0};   // world mm (Y down): from the record (+52 eye, +44 target) or the script
    int h = 0;                         // projection distance; 0 - unknown (the record's)
    bool cut = false;                  // it cut this tick
    bool exact = true;                 // false - its path is a guess (a glide or fly law not decoded)
    // added 06.11 (room_vm.cpp)
    int shake[2] = {0, 0};             // camera fields 12 / 13 (SET 22 05 00 + 2A 00 0C / 0D)
    int orbit_left = 0;                // 0x4B: ticks of the orbit still to run (0 - none or done)
};

struct RoomTimeline;
bool vm_cam_cut(const RoomTimeline& t, int tick);   // 25.12.2026 (S193): the picture was cut in this tick: another camera, or the same one put elsewhere

struct VmActor {
    bool live = false, shown = false;
    int kind = -1;                     // the spawn's kind (0x20 / 0x59 / 0x5B), -1 unknown
    float pos[3] = {0, 0, 0};          // mm
    int yaw = 0;                       // 4096 = 360
    int motion = -1, frame = 0;        // 0x24 ANIMATE: motion index and its frame
    bool exact = true;
    bool held = false;                 // added 06.11: the script holds it (0x24 / 0x3A / 0x5A) until 0x3B gives it back
    // added 11.11 (S37q, the view's models): the spawn's model and motion list (RAM addresses: 0x20 +16 / +20, 0x59 +4 / +8, 0x5B
    // +12 / +16) and what it plays - play 0 its kind's standing, 1 the 0x24 motion (motion, frame; mflags: 1 loop, 2 backwards,
    // 4 double, 8 half speed, 0x20 stopped), 2 walking, 3 running, 4 stepping back (a scripted move: its kind's own motion);
    // mtick - the tick that began
    uint32_t model = 0, mlist = 0;
    int play = 0, mtick = 0, mflags = 0;
    bool moving = false;               // 11.11.2026 (S38g): a scripted move (0x3A / 0x5A) takes it to a point (the Timeline's Transform bars)
    // 23.12.2026 (S188, the player in ST404: "Regina stands not there at all, climbs not so"): its pose after the tick as the game
    // makes it (VmOptions::figs; room_vm.cpp pose_*): the model's root part off its place (in its own axes, mm) and the turns of
    // its parts (3 a part, 4096 = 360); posed false - no figures given or none known: the view poses it by play as before. body -
    // where that root part (the pelvis) stands in the room, mm (its place when not posed): a motion may carry it half a metre off
    bool posed = false;
    int root[3] = {0, 0, 0};
    std::vector<uint16_t> ang;
    float body[3] = {0, 0, 0};
};

// 25.12.2026 (S193, the player: "I want the lamps to ride with this scenery... and respawn"): a lamp of the game's table by its number,
// after the tick - the scripts (0x5F, a field of category 7, MOVE_BY) and the lifts' code move and recolour them; moved - one did
struct VmLamp {
    int pos[3] = {0, 0, 0}, col[3] = {128, 128, 128};
    bool on = true, moved = false;
};

struct VmTaskView {                    // for the lanes: what a task is doing
    int state = 0;                     // 0 free, 1 running, 2 waiting, 0x80 suspended
    int sub = -1;                      // the subroutine it was started with
    int atom = -1;                     // its next command (index into atoms)
    int wait = 0;                      // ticks left of a WAIT
    std::string blocked;               // an external wait it stands on ("flag 3/32", "voice", "actor 10 arrives"), "" - none
};

struct VmState {
    int tick = 0;
    VmSection sec[kVmSections];
    VmCamera cam;
    VmActor act[kVmActors];
    VmTaskView task[kVmTasks];
    std::map<int, bool> flags;         // bank * 1000 + bit (as room_states)
    int phase = 0;                     // the camera records' phase (22 05 00 00 + 2A 00 0A)
    bool letterbox = false;            // flag 2/2
    bool handsoff = false;             // flag 1/2
    bool estimated = false;            // a wait the game's code releases was let go by ext_wait before this tick
    bool model = false;                // 03.12.2026 (S102): VmSection::taken and ::built follow the game's room model (VmOptions::model)
    std::vector<VmLamp> lamps;         // 25.12.2026 (S193): the game's lamps
};

struct VmEvent {
    enum Kind : uint8_t { SECTION, CAMERA, ACTOR, FLAG, WAIT, TASK, TEXT, SOUND, EFFECT, OTHER };
    int tick = 0;
    int task = -1;
    int atom = -1;                     // the command (index into atoms)
    int64_t at = -1;                   // its old place in the script (-1: a new command)
    int nid = -1;                      // 21.11.2026 (S81): a new command's number (script.txt #N), else -1
    int op = 0;
    Kind kind = OTHER;
    int slot = -1;                     // section or actor slot
    uint32_t gp_old = 0, gp_new = 0;   // a CREATE over a live section: what replaced what
    bool visible = false;              // changes what is drawn (a section created, destroyed, shown, hidden or moved; a cut)
    bool estimated = false;            // after a wait the game's code releases (default length)
    std::string text;                  // one English line for the list: "k16 CREATE 112074 at 1200 0 -3400 (was 111A84)"
};

// 23.12.2026 (S188, the player in ST404: "this cutscene plays quite wrongly... Regina stands not there, climbs not so"): what the
// actors of a run are made of and play - the models (their parts), the motion records and the motion lists of the room's file and
// of CORE - for the game's own law of motions (func_80061094, func_80060B0C, func_800607FC). Made once a room (vm_figs), read only
struct VmClip {                        // a motion record: its keys (the last closes it), its frames by their numbers
    int nb = 0;
    std::vector<MotionKey> keys;
    std::vector<FramePose> fr;
};
struct VmFigs {
    std::map<uint32_t, std::vector<Bone>> models;     // a model's address (& 0x1FFFFF) -> its parts
    std::map<std::pair<uint32_t, int>, int> at;       // a motion record's address (& 0x1FFFFF) and its parts -> clips
    std::vector<VmClip> clips;
    std::vector<Bone> regina;                         // her model of CORE (15 parts); none - she has no pose
    int reg[8] = {-1, -1, -1, -1, -1, -1, -1, -1};    // her motion list (actor +540) by its entries: 1 stand, 2 walk, 4 back, 5 run
    std::vector<std::pair<uint32_t, Bytes>> ram;      // the blocks the motion lists are in (address & 0x1FFFFF)
    int clip(uint32_t addr, int nb) const;            // the clip of a motion record at that address, of nb parts; -1 none
    bool word(uint32_t addr, uint32_t& v) const;      // a word at a RAM address of the blocks
};
std::shared_ptr<const VmFigs> vm_figs(const FileContent& room, const FileContent* core);

struct VmOptions {
    int start_sub = 0;                 // the subroutine to page through: 0 - the room start (task 0)
    bool room_start = true;            // start_sub != 0: run the room start (sub 0) first, then start start_sub in a free task
    std::map<int, bool> flags;         // the flags at the start (a room_states state); not named - clear
    int start_rec = 0;                 // the camera record before the script takes the camera
    float regina[3] = {0, 0, 0};       // Regina at the start (a player save; else 0)
    int regina_yaw = 0;
    int ext_wait = 30;                 // ticks an external wait stands before the studio releases it
    std::map<int, int> raise_at;       // flag (bank * 1000 + bit) -> the tick the game's code raises it (instead of ext_wait)
    int random = 0;                    // the value the random variable reads
    int max_ticks = 3600;
    int keyframe_every = 30;
    // added 06.11: the task start_sub runs in (-1: the slot a FORK or a run zone of the script names, else the first free 1..8).
    // The studio starts start_sub from tick 1, but not over a task that runs a scene (camera, letterbox, hands off, Regina
    // held) while that scene lasts, nor, for a sub a run zone starts, while hands off or the letterbox is on (Regina cannot
    // walk into a zone then); when a FORK of the room takes the slot in the tick it started, it is started again later.
    // When the script starts start_sub itself (a FORK, the camera's task 9), the script runs it and the studio does not
    int start_slot = -1;
    // added 08.11 (review item 26, the Script sheet's timeline): a WAIT n (0x02) is an event too (kind WAIT, op 0x02, not
    // visible) - the timeline draws it as a bar of n ticks; off - as before (Display's lists stay as they were)
    bool wait_events = false;
    // 21.11.2026 (S84, the player in ST30B: "the cutscene where Regina stands at the levers is not there"): the studio answers
    // the question of a text (its code 08xx) when the message closes - the first answer (yes), the last when the same question
    // comes again (no, cancel); off - none answered (as before S84; roomvm answers=0)
    bool answers = true;
    // (S84) a bank 3 flag the script sets (25 03 ii 01) is a task-to-task signal only while a live task can still set it - its
    // sub, a sub it is in, or one they call, fork or restart into holds such a SETFLAG; when none can, the game's code raises it
    // as a flag no SETFLAG sets (ST30B: the lever's effect 0x42 type 15 / 16 raises 3/62, set by the room start's own code only);
    // off - a flag the script sets anywhere is never the game's (as before S84; roomvm gone=0)
    bool gone_setters = true;
    // 03.12.2026 (S102, Page through's Always): the game's room model tick by tick - the script as it runs, assembled, walked as
    // the game builds the room at each tick's flags (roombake.h room_shot_seen; VmSection::taken, ::built); off, or a script that
    // does not assemble - VmState::model false (roomvm model=1)
    bool model = false;
    // (S102) the camera records' routines the model walks (CameraRec::raw[2], one a record); empty - the room's records. Page
    // through passes the player's cameras (RoomEdit::cams), as the game runs them
    std::vector<int> model_roots;
    // (S102, the fifth round) the groups the bake lets the model hold (pt_renderer.c md_group_ok: a piece of the group Always or
    // Force, none Never) - Page through passes his bake's (model_groups_on); off (the CLI) - every group of the room. Either way
    // the model takes only a group of the room mesh with 3 to 8000 polygons that the script never hangs on a section (att_scan:
    // a CREATE of slot k, then 22 03 k right before 54 03 in one routine); any other group it neither takes nor lets go
    std::vector<uint32_t> model_groups;
    bool model_groups_on = false;
    // 10.12.2026 (S122, the player in ST604: "when the dinosaur appears in the doors, its cutscene plays... this camera is not
    // there"; "the functionality must be there so I can fix exactly these cameras that happen when the dinosaurs appear, and the
    // scenes"): the id of a FOLLOWER line (0x5B: "S0EDC", a new one "N3") whose door scene the run plays when the line runs - as
    // if the camera had cut to the line's shot and a roster dinosaur had followed Regina in (room_vm.cpp door_step); "" - none:
    // the line as followers says (S143)
    std::string door_scene;
    // 15.12.2026 (S143, the player: "in the cutscenes the characters sometimes stand not at all where they should, and the cameras
    // behave not as in the game"; "apply these fixes to all the rooms, globally"): the room Regina came in from - the game's
    // property 0/7 (0x800C132C, 0xSRR: the door code puts the room she leaves there), the scripts compare it (ST102's room start
    // plays its raptor with sub 8, the camera from her side, when she came from ST103, else with sub 7); with it regina /
    // regina_yaw are where that door puts her and start_rec the camera that holds her there (vm_enter), a sub a run zone starts
    // has her walk into the zone (the room's camera that holds her there), and a moving room camera is where the game puts it for
    // her (vm_cam_eval: a flight of the script starts there). 0 - none (as before S143)
    int from_room = 0;
    // (S143) a FOLLOWER line (0x5B) puts its dinosaur in only when one followed Regina in from the next room (the game: a live
    // roster dinosaur of that room close behind her, func_80059D80) - the studio has none: false - nobody follows (door_scene plays
    // one line's door scene); true - every line puts its own in (as before S143)
    bool followers = false;
    // (S143) the stage's dinosaurs at its start (the roster in its overlay STn.BIN, placement.cpp roster_offsets: 10 records of 24
    // bytes; a stage of two versions - the first) and the room block as the game loads it (at 0x80100000: the place lists of
    // ROSTER_DINO's lines). With the roster ROSTER_DINO (0x59) puts in the dinosaur the game takes - the live one of its room
    // nearest to where Regina came in, at its place - and nothing when there is none; null - as before S143 (one, its place the
    // game's, ~)
    std::shared_ptr<const Bytes> roster, block;
    // 23.12.2026 (S188, the player in ST404: "there is one main cutscene there... all of it is split into several separate pieces"):
    // start_sub is a routine other routines go on as (RESTART) or start (FORK) in the middle of what they do - its run is theirs:
    // the studio starts routine `by` (0: the room start alone) as it would start_sub, never start_sub itself; RoomTimeline::sub_tick
    // is the tick that run comes to it (-1: it does not). -1 - start_sub by itself, as before
    int by = -1;
    bool until_sub = false;            // (S188) with `by`: the run ends once it came to start_sub (room_sub_part's tries)
    // (S188) the count of button presses (0x47; 14 rooms: she hangs over an edge, a raptor holds her): true - the player presses as
    // fast as the game counts (a press every 2 ticks), so she makes it; false - no press at all: the other end of the scene
    bool mash = true;
    // (S188) the figures of the room (vm_figs): actors in the game's own poses, the standing foot holding its place
    std::shared_ptr<const VmFigs> figs;
    // 25.12.2026 (S193, the player: "I must have a choice where to go, to the first floor, to the second"): the answer to a question of
    // the run - its TEXT (its old place in the script; a new one: -1 - its number) -> the answer, from 0; not named - as `answers` says
    std::map<int64_t, int> pick;
    std::vector<char> big;             // (S193) the groups (their index in the room mesh) whose moves the run notes (RoomTimeline::goes); empty - none
};

// 25.12.2026 (S193): a big piece of the room moved in a tick: its section, its group, by how much (mm), turned or not, by which command
struct VmGo {
    int tick = 0, slot = -1, gi = -1, by = -1;
    int d[3] = {0, 0, 0};
    bool turned = false;
    bool seen = false;          // the script shows it (hidden by a camera's own routine: shown still)
};

// 25.12.2026 (S193): a big piece put into the room (its CREATE ran: gi, at, its place) or taken out of it (gi -1) in a tick
struct VmBig {
    int tick = 0, slot = -1, gi = -1;
    int64_t at = -1;
    int p[3] = {0, 0, 0};
};

// 25.12.2026 (S193): a question the run asked: its TEXT (as VmOptions::pick names it), the tick, its answers' words, the one given
struct VmAsk {
    int64_t at = -1;
    int tick = 0, sub = -1, answer = -1;
    std::vector<std::string> words;
};

struct VmScene {                       // STUDIO_NOTES_1106 8, P18
    std::string id;                    // "S%04X": the first command of the running task that takes the camera, raises the
                                       // letterbox or takes Regina (its old place in the script)
    int task = -1, sub = -1;
    int64_t at = -1;
    int from = 0, to = 0;              // ticks of the timeline (to: camera, letterbox and Regina given back, or the end)
    std::string why;                   // "camera" / "letterbox" / "regina"
    // 23.12.2026 (S188): every command that takes the camera, the letterbox or Regina while it runs, each once (the first opens it),
    // its tick: the game finds the bake's entry of a scene by any of them, the first met (pt_renderer.c g4_match_id)
    struct Take {
        int64_t at = -1;
        int nid = -1, tick = 0;
    };
    std::vector<Take> takes;
};

// 09.11.2026 (S31, player: "most of them are one cutscene, the same... no repeats"): what Display's view shows at a tick, hashed -
// the sections it draws (as room_tris_vm), the camera and the bars; two starts whose looks are the same tick by tick look the same
struct VmLook {
    uint64_t sec = 0, cam = 0;         // the drawn sections (slot, group, where; a typed one at rest); the camera (record, the
    bool bars = false;                 // script's or not, eye and target to the mm); the letterbox (flag 2/2)
    bool operator==(const VmLook& o) const { return sec == o.sec && cam == o.cam && bars == o.bars; }
    bool operator!=(const VmLook& o) const { return !(*this == o); }
};

// 23.12.2026 (S188): a routine the run ran, its first time: the task, the tick, how it began (0x01 a FORK, 0x05 a RESTART, 0x0F a
// CALL, 0 - the room start, a camera's own or the studio's start), the routine whose command that was (-1 none) and the scene open
// then (index into RoomTimeline::scenes; -1 none)
struct VmRan { int task = -1, tick = -1, how = 0, by = -1, scene = -1; };

struct RoomTimeline {
    VmOptions opt;
    std::vector<VmEvent> events;       // by tick
    std::vector<int> changes;          // ticks where what is drawn changed (Next / Previous change)
    std::vector<VmScene> scenes;
    int end = 0;                       // the last tick run
    std::string end_why;               // "all tasks done", "max ticks", "every task waits on the game", ...
    // 13.11.2026 (S54, Go on): every task waits on the game - the flags they stand on (a flag wait; each flag a looping task
    // tested clear in the last tick): raise_at one of them past the end and the run goes on from there
    std::vector<std::pair<int, int>> go_flags;   // (task, flag bank * 1000 + bit)
    std::vector<uint32_t> named;       // every group (gp) a CREATE of the script names: not the room body
    // added 06.11: what the run met that the game would not survive or the studio cannot follow (a task that ran into data,
    // an unknown opcode >= 0x72, the command cap of 4096 per task per tick, a jump without a target, KILL of its own task...)
    std::vector<std::string> problems;
    // added 06.11: the tick and task where start_sub began (by the studio's start or by the script itself); -1 - it never began
    int sub_tick = -1, sub_task = -1;
    // added 07.11: the camera after each tick 0..end (cams[t] is at(t).cam): the shots and flights of a scene without at()
    std::vector<VmCamera> cams;
    std::vector<VmLook> looks;         // 09.11.2026 (S31): as cams - what Display's view shows after each tick
    // 03.12.2026 (S101): the story flags a TESTFLAG / 0x52 of the run tested that the start did not name and the run had not set
    // by then (banks 1-3, the script's own scene state and task signals, never), in the order first tested; at most 64
    std::vector<int> asked;
    // (S101) the room start running, start_sub came in the game's own way: the script itself had started it when the studio
    // came to (a FORK, the camera's task 9), or a run zone of it was there before the studio's start (that start stands for
    // Regina walking in); false - only the studio's start ran it
    bool sub_script = false;
    // (S102) the model's groups (VmOptions::model_groups): how many of the room's it may hold, and the ones it may not for the
    // mesh or the script - "hung on a section: 12DB88; under 3 polygons: 10A0F4" (roomvm model=1 prints it); empty - no model
    std::string model_note;
    std::map<int, VmRan> ran;          // 23.12.2026 (S188): the routines the run ran
    bool mash = false;                 // (S188) the run counts button presses (0x47): VmOptions::mash gives its end
    std::vector<VmAsk> questions;      // 25.12.2026 (S193): the questions it asked, in order
    std::vector<VmGo> goes;            // (S193) the moves of the big pieces (VmOptions::big), tick by tick
    std::vector<VmBig> bigs;           // (S193) and when each of them came into the room and went (before that tick's moves)
    // the state at a tick (0..end): the nearest keyframe run forward (at most keyframe_every ticks)
    VmState at(int tick) const;
    struct Impl;                       // keyframes and its own copy of what it runs (the timeline outlives the atoms)
    std::shared_ptr<const Impl> impl;
};

RoomTimeline room_timeline(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o);

// 15.12.2026 (S143): a door of another room that leads into this one - the room it is in (0xSRR: what the game's property 0/7
// holds after it), its name, where it puts Regina here (game mm), her facing (4096 = 360), its lock (a locked one is not the
// studio's pick while an open one is there)
struct VmDoorIn { int from = 0; std::string stem; int x = 0, y = 0, z = 0, rot = 0; bool locked = false; };
// (S143) the door Regina comes in through when nobody picked one, for a run of routine `sub` (0: the room start) or of a FOLLOWER
// line's door scene (door: its id, VmOptions::door_scene): the room the line's dinosaur follows her from (its +20); else the first
// room the run compares "the room she came from" with (0x29 / 0x15 of property 7 after a SELECT of category 0 - the routine's own
// code first, then the routines it starts: FORK, CALL, RESTART; the room start's after); else the first open door. -1: no door
// leads in. stage: this room's (1..9)
int vm_entry_pick(const std::vector<ScriptAtom>& atoms, int sub, const std::string& door, int stage, const std::vector<VmDoorIn>& doors);
// (S143) the camera record the game switches to with Regina at x, z on floor `level` (425 mm a level) in camera phase `phase`
// (func_80026B14: the records in order - on her floor, the phase's bit set, not a phase selector, she in its zone; the first
// wins; as ui_cams.cpp zone_pick); -1 - none
int vm_rec_at(const std::vector<CameraRec>& cams, int x, int z, int level, int phase);
// (S143) Regina comes in through door d: from_room, regina, regina_yaw - and start_rec the record that holds her there (it stays
// when none does)
void vm_enter(VmOptions& o, const VmDoorIn& d, const std::vector<CameraRec>& cams, int phase);
// (S143) a room's number as the game keeps it (0xSRR) from its name ("ST10D" -> 0x10D); 0 - not a room's name
int vm_room_code(const std::string& stem);
// (S143) the game's camera handlers (the table at 0x80099228 by the record's type, run each frame with the record and Regina's
// feet R): where a camera record puts the eye and the target; false - a record that holds a view, one not decoded, an eye on its
// target. Moved here from ui_cams.cpp (its cam_eval is this now): the run of a room's script places a moving room camera with it.
// 29.12.2026 (S205): 26 and 36 too (ST201, ST202, ST613). end: the end of its line a 36 looks from - 0 none yet: taken here by where
// she is; the game keeps it until the camera changes (nullptr: by where she is each time)
bool vm_cam_eval(const uint8_t* rec, const float R[3], float eye[3], float tgt[3], int* end = nullptr);
// 29.12.2026 (S205): a game tick of a camera's point going to its place (func_800269C4, func_80026698): its speed (mm a tick) grows by
// acc, held in 10..10000, and it steps so far straight at the place; true - there. A flight of the script goes so, and a camera of the
// room that does not cut: a record with the bit 0x40 (its speeds: the eye's +37, the target's +36; what they gain a tick: +39, +38)
bool vm_cam_glide(double cur[3], const double dst[3], int& spd, int acc);

// 11.11.2026 (S38g, the player: "split an object's action - its move, its transform, and the motions it plays ... a click on the
// arrow or on the actor's name in the timeline opens it into three"): what each actor plays and where the script moves it, tick
// by tick over the whole run (the Timeline's Motion and Transform rows). play: a stretch of one thing played (play 1 the 0x24
// motion - motion, mflags; 2 walking, 3 running, 4 stepping back while a scripted move takes it), mtick the tick it began, mlist
// its spawn's motion list; move: a scripted move to a point under way, mtick the tick of its command. from..to - ticks of the
// run (the state after each, as at())
struct VmSpan { int from = 0, to = 0, play = 0, motion = -1, mflags = 0, mtick = 0; uint32_t mlist = 0; };
struct VmSpans { std::vector<VmSpan> play[kVmActors], move[kVmActors]; };
VmSpans room_spans(const RoomTimeline& tl);

// the room as drawn at a state: the groups no CREATE of the script names (the room body) as they are, and every shown
// section's group at its place and turn (a child: through its parent's chain; a typed section: at rest). src[i]: the
// section slot that put triangle i there (-1: the room body). 07.11.2026: hid - the live sections the state does not draw
// (hidden, sorted out, under a hidden parent) the same way, where they stand; hid_src - their slots
// 13.11.2026 (S54): a section of type 3 the game moves by an animation - posed by it at the state's tick (anim_pose); body
// false - the sections only (Page through puts them over Display's room: its body, item models, pieces of other rooms)
// 13.11.2026 (S55): section k is not drawn at this state only because a camera's shot hid it - its own last SHOW / HIDE (or
// its parent's, when the parent is the hidden one) ran in task 9; false for one an event hid, a live drawn one or none
bool vm_hid_by_camera(const VmState& s, int k);
// 13.11.2026 (S57, the player: "there must be one static room, the cameras go about it and the script switches the dynamic
// objects, that is all"): own - a section's CREATE (VmSection::at) -> the triangles it draws instead of its group's. A piece of
// picked polygons names the group they came from (ST204: the shell 104FDC), a piece of another room none: that whole group was
// drawn at each such piece - the shell two and three times over in Page through (App::scr_own: their triangles about their
// middle, as the build copies them; drawn with group 0xFFFF and record 0, as room_tris_placed draws them)
std::vector<MTri> room_tris_vm(const FileContent& c, const RoomTimeline& t, const VmState& s, std::vector<int>* src = nullptr,
                               std::vector<MTri>* hid = nullptr, std::vector<int>* hid_src = nullptr, bool body = true,
                               const std::map<int64_t, const std::vector<MTri>*>* own = nullptr);

// 25.12.2026 (S193): where section k stands at the state - its turn (row-major) and place in the room, through its parents, as
// room_tris_vm puts it; rest - as its CREATE put it (an animated one: at rest): where Display draws its piece. drawn - the state
// draws it (shown, its sort mode, its parent shown)
void vm_section_pose(const FileContent& c, const VmState& s, int k, float M[9], float T[3], bool rest = false);
bool vm_section_drawn(const VmState& s, int k);

// subroutines that hold a scene command (take the camera, raise the letterbox, take Regina), found without running
std::vector<int> room_scene_subs(const ScriptImage& orig, const std::vector<ScriptAtom>& atoms);

// 03.12.2026 (S101, the player in ST10D: "several cutscenes are not there... some cutscenes are there, some are not"): the story
// moment of a sub the room start starts (a FORK of its own code - sub 0 and the cameras' subs - or a run zone anywhere) whose own
// cutscene a run from o does not show: a routine the start runs first tests a flag and gives the task to another sub, or the
// sub's own test skips its scene. Runs again with flags the runs tested set (the asked flags of each run, set only - a flag the
// start names is not changed; up to 3 at once, at most `tries` runs, breadth first): true when one shows the sub's own scene (a
// scene of the task it runs in from its start, opened by the sub or a sub it goes on as) - the first where the sub comes in the
// game's own way (RoomTimeline::sub_script), else the first by the studio's start; out = o.flags with those flags set, why =
// "0/42 set, 0/57 set". False: the sub holds no scene command of its own, a camera's record runs it (task 9), the start does not
// start it, a run from o shows a scene of its task already (as Display's census takes a routine's), or no tried flags do. base:
// the run from o when the caller has it (else it is run here); runs: the runs made here; stopped: the search stopped at `tries`
// with flags still to try (its answer, if any, the first by the studio's start)
bool room_sub_moment(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o,
                     std::map<int, bool>& out, std::string* why = nullptr, const RoomTimeline* base = nullptr, int tries = 48,
                     int* runs = nullptr, bool* stopped = nullptr);

// 23.12.2026 (S188, the player in ST404: "one main cutscene... split into several separate pieces"): how the script comes to each
// routine: outer - the room start, the cameras' own, a run zone's, a FORK of the room start's (the cameras') own code (not of a
// routine it goes on as); the rest only other routines come to: a RESTART (restart), a FORK (fork), a CALL (call) of theirs
struct VmWays {
    std::set<int> outer;
    std::map<int, std::set<int>> restart, fork, call;   // routine -> the routines whose code does it
    // only a RESTART comes to it: a piece of what goes on as it (ST404's 5, 6, 7) - never by itself in the game
    bool goes_on(int s) const { return !outer.count(s) && restart.count(s) && !fork.count(s) && !call.count(s); }
    // only routines that run start it or go on as it: a piece when they do in the middle of their scene
    bool inner(int s) const { return !outer.count(s) && !call.count(s) && (restart.count(s) || fork.count(s)); }
};
VmWays room_ways(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms);
// (S188) the run that comes to routine o.start_sub as the game does (VmOptions::by): up the RESTARTs, FORKs and CALLs to the nearest
// routine the game starts by itself, with the flags the runs tested set (as room_sub_moment: up to 3 at once, `tries` runs at most)
// and, in a run that counts button presses, with none too. false: no tried run comes to it
struct VmPart {
    int by = -1;
    std::map<int, bool> flags;         // over o.flags
    bool mash = true;
    std::string story;                 // the flags' words: "0/188 set"
    int tick = -1, task = -1;
};
bool room_sub_part(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o, VmPart& out,
                   int tries = 48, int* runs = nullptr);

// added 06.11: the golden checks of docs/script_vm/room_vm.md for a room ("ST612") and a sub (the CLI's roomvm): one line per
// check, "PASS ..." or "FAIL ..." with the numbers met; none for a room and sub without checks. Each check builds its own
// timeline (the room start first, then the sub; ext_wait 30)
std::vector<std::string> room_vm_golden(const std::string& room, int sub, const RoomInfo& r, const ScriptImage& orig,
                                        const std::vector<ScriptAtom>& atoms);

}  // namespace dc
