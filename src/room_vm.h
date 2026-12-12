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
    // the line puts its dinosaur in as before
    std::string door_scene;
};

struct VmScene {                       // STUDIO_NOTES_1106 8, P18
    std::string id;                    // "S%04X": the first command of the running task that takes the camera, raises the
                                       // letterbox or takes Regina (its old place in the script)
    int task = -1, sub = -1;
    int64_t at = -1;
    int from = 0, to = 0;              // ticks of the timeline (to: camera, letterbox and Regina given back, or the end)
    std::string why;                   // "camera" / "letterbox" / "regina"
};

// 09.11.2026 (S31, player: "most of them are one cutscene, the same... no repeats"): what Display's view shows at a tick, hashed -
// the sections it draws (as room_tris_vm), the camera and the bars; two starts whose looks are the same tick by tick look the same
struct VmLook {
    uint64_t sec = 0, cam = 0;         // the drawn sections (slot, group, where; a typed one at rest); the camera (record, the
    bool bars = false;                 // script's or not, eye and target to the mm); the letterbox (flag 2/2)
    bool operator==(const VmLook& o) const { return sec == o.sec && cam == o.cam && bars == o.bars; }
    bool operator!=(const VmLook& o) const { return !(*this == o); }
};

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
    // the state at a tick (0..end): the nearest keyframe run forward (at most keyframe_every ticks)
    VmState at(int tick) const;
    struct Impl;                       // keyframes and its own copy of what it runs (the timeline outlives the atoms)
    std::shared_ptr<const Impl> impl;
};

RoomTimeline room_timeline(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o);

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

// added 06.11: the golden checks of docs/script_vm/room_vm.md for a room ("ST612") and a sub (the CLI's roomvm): one line per
// check, "PASS ..." or "FAIL ..." with the numbers met; none for a room and sub without checks. Each check builds its own
// timeline (the room start first, then the sub; ext_wait 30)
std::vector<std::string> room_vm_golden(const std::string& room, int sub, const RoomInfo& r, const ScriptImage& orig,
                                        const std::vector<ScriptAtom>& atoms);

}  // namespace dc
