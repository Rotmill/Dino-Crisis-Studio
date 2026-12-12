// 06.11.2026: the room script run tick by tick (room_vm.h; what is modelled and what is not: docs/script_vm/room_vm.md).
// One tick = one call of the game's task runner func_80055640 (+ the gimmicks, the actors' scripted moves and the camera
// update that follow it in the world frame). The machine below keeps the task slots, the section table, the camera, the
// actors, the flags and the script variables as integers the way the game keeps them; keyframes of the whole machine let
// RoomTimeline::at() run any tick again (a straight run and a run from a keyframe are the same code).
#include "room_vm.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <set>

#include "pieces.h"
#include "roombake.h"

namespace dc {

namespace {

constexpr int kCmdCap = 4096;       // commands one task may run in one tick; then the studio makes it yield (end_why says so)
constexpr int kStack = 20;          // task stack entries (+0x5C..+0xAB, shared by CALL and PUSH)
constexpr int kFor = 8;             // FOR levels kept (the game has room for 6 before fields collide)
constexpr int kNest = 4;            // nested runs of task 9 (0x30 mode 0 runs the camera's sub inside a command)
constexpr int kEventCap = 300000;   // events kept per timeline
constexpr double kPi = 3.14159265358979323846;

int u8a(const Bytes& b, size_t o) { return o < b.size() ? b[o] : 0; }
int s8a(const Bytes& b, size_t o) { return o < b.size() ? (int)(int8_t)b[o] : 0; }
int u16a(const Bytes& b, size_t o) { return o + 1 < b.size() ? (int)(uint16_t)(b[o] | (b[o + 1] << 8)) : 0; }
int s16a(const Bytes& b, size_t o) { return o + 1 < b.size() ? (int)(int16_t)(b[o] | (b[o + 1] << 8)) : 0; }
int32_t s32a(const Bytes& b, size_t o) {
    return o + 3 < b.size() ? (int32_t)((uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24)) : 0;
}
int w16(int v) { return (int)(int16_t)(uint16_t)(v & 0xFFFF); }   // a store into an s16 field

struct Task {                        // one task slot (176 B at 0x800C5010 + 176 * k)
    uint8_t state = 0;               // +5: 0 free, 1 running, 2 waiting, 0x80 suspended
    uint16_t wait = 0;               // +0
    uint8_t cond = 0;                // +6
    int depth = 0, fdepth = 0;       // +7 CALL depth, +8 FOR depth
    int selcat = 0, selnum = 0;      // +10 / +11
    int16_t loc[12] = {};            // +12..+35: variables 8..19 = vectors A B C D
    uint32_t fcnt[kFor] = {};        // FOR counters (0 = 65536 passes)
    int fexit[kFor] = {}, fbody[kFor] = {};
    int pc = -1;                     // +88: the next command (atom index)
    int sub = -1;                    // the subroutine it was started with (or continues as)
    int began = -1;                  // 03.12.2026 (S101): the subroutine it was started with (a RESTART keeps it)
    int stack[kStack] = {};          // +92: return atoms / pushed values
    int sp = 0;                      // +172
    // the studio's own: what it stands on
    int poll_atom = -1, poll_tick = -1;   // a TESTFLAG met again in a later tick = a poll loop
    int ext_key = -1;                     // the flag it waits on (WAITFLAG / poll), -1 none (for the lanes: cleared by other commands)
    int wkey = -1, wfrom = -1;            // the flag its wait stands on until a test finds it set or the task ends, and since when
    bool wext = false;                    // that wait is one the game's code ends (a release is due for it)
    bool hang = false;                    // stands forever (zone type >= 12, 0x11)
    bool scene = false;                   // it took the camera, raised the letterbox or hands off, or holds Regina (cleared
                                          // when all of that is given back)
    bool extra = false;                   // the studio's start of VmOptions::start_sub runs in it
    int from = -1;                        // the tick its sub was started
    int hold = -1;                        // the SETFLAG it is held at: a second signal of a flag the task that waits on it
                                          // has not taken yet (taker)
    std::string blocked;
    std::vector<int> tclr;                // (S54) the flags its TESTFLAGs found clear in tick tclr_tick (a loop's: Go on)
    int tclr_tick = -1;
};

struct Sec {                         // one section record (136 B at gamectx + 0x7CDC + 136 * k)
    uint32_t flags = 0;              // +48: bit 0 alive, bit 1 shown
    uint32_t gp = 0;                 // +60 & 0x1FFFFF
    int type = 0, f2 = 0, st = 0, mode = 0, order = 0;   // +46, +47, +39, +72, +74
    int place[3] = {0, 0, 0}, turn[3] = {0, 0, 0};
    int rest_p[3] = {0, 0, 0}, rest_t[3] = {0, 0, 0};   // the CREATE's own place and turn
    int pcat = 0, pnum = -1;         // +64: ATTACH parent (3 section, 2 actor, 4 effect object)
    int tb[5] = {0, 0, 0, 0, 0};     // fields 27..31
    bool data = false;               // +68 non-zero: the CREATE carries 8 data bytes
    uint32_t ptr = 0;                // a typed CREATE whose +18 is a RAM pointer (0x80xxxxxx: the stage routine's data, not a turn)
    int64_t at = -1;
    uint32_t gone_gp = 0;            // the studio's own: the group a DESTROY took from this slot, and the tick (a DESTROY + CREATE
    int gone_tick = -1;              // in one tick is shown as a replacement)
    int made = -1;                   // (S54) the tick of its CREATE (its animation's ticks count from it)
    bool cam = false;                // (S55) its last SHOW / HIDE (or a sort mode taking it in or out) ran in task 9 (a camera's)
    // (S102) the game's room model (model_tick; VmSection::taken, ::built, ::let): who made it and who placed it last - 1 a
    // camera's shot (task 9), 2 an event or the start (pt_renderer.c s_ss_crk, s_ss_pmv; a CREATE: placed 0)
    int made_by = 0, placed_by = 0;
    bool taken = false, built = false;
    int let = 0;
};

// 03.12.2026 (S102, the fourth round's findings): a place of the game's room model taken from the table (pt_renderer.c MdPlace,
// not ident: the walk's "added" or md_whole_load's)
struct MPlace {
    uint32_t gp = 0;
    int pl[3] = {0, 0, 0}, rt[3] = {0, 0, 0};
    bool whole = false;              // md_whole_load's, of slot wk
    int wk = -1;
    int dead = 0;                    // 0 held; let go: 1 the game blinks it, 2 moved away or its slot taken or destroyed by an
                                     // event, 3 turned at its place, 4 its slot swapped to another group
    bool ver = false, isnew = false; // two versions of one place (both the script's); added this tick
    int bound = -1;                  // the slot that shows it at the end of this tick
    int lk = -1, lk_w = -100;        // the slot that showed it last, and the tick
    int vis_last = -1;               // shown at the end of the last tick (-1: not yet)
    int tog[4] = {0, 0, 0, 0}, tog_n = 0;   // the ticks it went shown or hidden under one camera record, the last four
};
constexpr size_t kModelPlaces = 128;   // MD_MAX
constexpr int kBlinkTicks = 240;       // MD_TOGW

struct Cam {                         // the camera struct 0x800B7904 (the fields the script reaches)
    int mode = 0, param = 0;         // +0x70 / +0x71
    int rec = -1, recsub = -1;       // the room camera in force (record index; its +2 = field 11)
    int phase = 0;                   // +0x83 (field 10)
    double eye[3] = {0, 0, 0}, tgt[3] = {0, 0, 0}, deye[3] = {0, 0, 0}, dtgt[3] = {0, 0, 0};
    int espd = 0, eacc = 0, eturn = 0, tspd = 0, tacc = 0, tturn = 0;
    bool orbit = false, odone = true;
    int ofr = 0, ostep[3] = {0, 0, 0};
    double pitch = 0, yaw = 0, dist = 0;
    int ang[3] = {0, 0, 0};          // fields 3..5
    int shake[2] = {0, 0};           // fields 12 / 13
    bool scripted = false, cut = false, exact = true;
    std::map<int, int32_t> extra;    // fields not modelled (stored as written)
};

struct Act {                         // one actor record (608 B; 10 = Regina)
    uint32_t flags = 0;              // +0x30: bit 0 live, bit 1 shown
    int kind = -1, variant = 0;
    double pos[3] = {0, 0, 0};
    int rot[3] = {0, 0, 0};
    int motion = -1, frame = 0, mflags = 0;
    uint32_t model = 0, mlist = 0;   // added 11.11 (S37q): as VmActor - the view's model, what it plays and since when
    int play = 0, mtick = 0;
    bool held = false, exact = true;
    bool moving = false;
    bool pend = false;               // a scripted move (0x3A / 0x5A) under way: the game's code raises flag 3/aflag when it ends
    int pend_from = -1;              // the tick that move began
    bool pend_walk = false;          // (S120) that move walks the actor (its end: the arrival), else its end is ext_wait after it began
    int amode = -1, aflag = -1;
    double tgt[3] = {0, 0, 0};
    double speed = 0;
    std::vector<std::array<int, 3>> route;
    size_t ri = 0;
    std::map<int, int32_t> extra;
};

struct Gim { bool on = false; int type = 0, param = 0, state = 0; int p[4] = {0, 0, 0, 0}; int from = 0; };

struct Mach {
    int tick = -1;                   // the last tick run (-1: the room entered, nothing run)
    Task t[kVmTasks];
    Sec s[kVmSections];
    Cam cam, saved;
    bool has_saved = false;
    Act a[kVmActors];
    Gim g[10];
    uint32_t glob[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    std::map<int, bool> flags;
    std::map<int, int> raise;        // flag -> the tick the game's code raises it (an external wait let go)
    std::map<int, int> raise_from;   // flag -> the tick its wait began
    int msg_until = -1, voice_until = -1, msg_from = -1, voice_from = -1;
    int msg_own = -1, voice_own = -1;  // the opener's own WAIT_MESSAGE it stays open for (own_wait_message), -1: ext_wait
    bool msg_timed = false;            // (S120) it closes by itself when its text has run (2/12 at TEXT; script_text_ticks)
    int msg_held = -1, voice_held = -1;   // (S120) the task an estimated end was held for (sync_hold), -1: none
    std::map<int, int> raise_held;        // (S120) flag -> the task its estimated release was held for
    uint32_t lock_added = 0;         // bank 1 bits a message forced on (cleared when it closes)
    int msg_answers = 0, msg_ask = -1;   // (S84) the open message asks a question of that many answers (0: none), at that atom
    std::map<int, int> asked;            // (S84) atom -> the times its question was answered in this run
    std::map<int64_t, int32_t> other;   // properties of categories 0, 4, 6, 7 (cat << 40 | num << 16 | field)
    bool estimated = false;
    bool cam_taken = false, regina_taken = false;
    int door_t0 = -1;                       // (S122) the tick the door scene of VmOptions::door_scene began; -1 not yet, -2 over
    bool extra_started = false;
    int extra_tick = -1;                    // the tick of the studio's start (-1: none yet)
    int extra_tries = 0;                    // starts again after a FORK of the room took the slot in the start's own tick
    int extra_wait = -1;                    // the tick the studio began to wait before starting it (-1: not waiting)
    int sub_tick = -1, sub_task = -1;       // RoomTimeline::sub_tick / sub_task
    uint64_t mk_sig = 0;                    // (S102) the room build the last tick's flags and phase gave (0 - none yet)
    // (S102, the fourth round) the game's room model: its places from the table; each slot's group, place and turn when it was
    // last shown, and the tick (the walk's "added": two ticks in a row); the camera record of the last tick; the group an
    // event's DESTROY took from a slot, with its place (s_ss_dkg: SLOT_GONE; a CREATE into the slot clears it)
    std::vector<MPlace> mp;
    uint32_t mcg[kVmSections] = {};
    int mcw[kVmSections] = {};
    int mcpl[kVmSections][3] = {}, mcrt[kVmSections][3] = {};
    bool mcam_ok = false;
    int mcam = -1;
    uint32_t dk_gp[kVmSections] = {};
    int dk_pl[kVmSections][3] = {};
};

bool flag(const Mach& m, int key) {
    auto it = m.flags.find(key);
    return it != m.flags.end() && it->second;
}

}  // namespace

struct RoomTimeline::Impl {
    std::vector<ScriptAtom> atoms;
    std::vector<int> dir;            // subroutine -> atom
    std::vector<int> jt;             // atom -> its jump target (atom), -1 none
    std::vector<CameraRec> cams;
    std::map<uint32_t, int> gi_of;   // group (gp) -> group index of the room mesh
    std::set<int> ext_flags;         // flags the game's code raises (set-flag zones 0x28 type 2: Regina walks in)
    std::map<int, int64_t> sets;     // flag -> the first SETFLAG 0x25 that sets it to 1 (its old place; a new command: -1 - nid)
    // (S84) flag -> the subs that can set it: a SETFLAG of it to 1 in their code, or a CALL / FORK / RESTART into such a sub
    // (gone_setters); an atom of no known sub - all subs can (-1)
    std::map<int, std::set<int>> setter_subs;
    VmOptions opt;
    int extra_sub = -1, extra_slot = -1, extra_at = -1;
    int door_atom = -1;              // (S122) the FOLLOWER line VmOptions::door_scene names (-1: none)
    bool extra_zone = false;         // a run zone (0x28 type 3) starts extra_sub: Regina walks in (not while a scene holds her)
    std::set<int> force_at;          // ticks the studio starts extra_sub although it waits (nothing else changed the tick before)
    std::vector<Mach> keys;
    // (S102) the game's room model (VmOptions::model): the script as it runs here, assembled, each camera record's routine, and the
    // models of the flag sets met (room_shot_seen), the latest 64
    bool model = false;
    Bytes msec;
    std::vector<int> mroots;
    std::set<uint32_t> mok;          // (S102, the fifth round) the groups the model may hold (md_group_ok; VmOptions::model_groups)
    mutable std::mutex mmu;
    mutable std::deque<std::shared_ptr<const RoomShotSeen>> mseen;
};

namespace {

using Impl = RoomTimeline::Impl;

struct Run {
    const Impl& I;
    Mach& m;
    std::vector<VmEvent>* ev = nullptr;        // null: a replay for at()
    std::vector<std::string>* probs = nullptr;
    std::vector<VmScene>* scenes = nullptr;
    int open = -1;                             // the scene open (index into scenes)
    int nest = 0;
    bool vis = false;                          // a visible event this tick
    std::vector<int>* asked = nullptr;         // 03.12.2026 (S101): RoomTimeline::asked (null: a replay for at())
    bool* sub_script = nullptr;                // (S101) RoomTimeline::sub_script (null: a replay for at())
    Run(const Impl& i, Mach& mm) : I(i), m(mm) {}
};

// (S101) a story flag a TESTFLAG / 0x52 tests: noted when the start did not name it and the run has not set it (banks 1-3 - the
// script's own scene state and its task signals - never)
void ask(Run& R, int key) {
    if (!R.asked || (key / 1000 >= 1 && key / 1000 <= 3) || R.m.flags.count(key)) return;
    if (std::find(R.asked->begin(), R.asked->end(), key) == R.asked->end() && R.asked->size() < 64) R.asked->push_back(key);
}

// (S102) the game's room model at these flags: one met before whose walks read these flags the same, else walked now
std::shared_ptr<const RoomShotSeen> model_at(const Impl& I, const std::map<int, bool>& flags) {
    if (!I.model) return nullptr;
    std::lock_guard<std::mutex> lk(I.mmu);
    for (auto it = I.mseen.begin(); it != I.mseen.end(); ++it)
        if (room_shot_same(**it, flags)) {
            std::shared_ptr<const RoomShotSeen> p = *it;
            if (it != I.mseen.begin()) {
                I.mseen.erase(it);
                I.mseen.push_front(p);
            }
            return p;
        }
    I.mseen.push_front(std::make_shared<const RoomShotSeen>(room_shot_seen(I.msec, I.mroots, flags)));
    if (I.mseen.size() > 64) I.mseen.pop_back();
    return I.mseen.front();
}

std::string where(const Run& R, int atom) {
    if (atom < 0 || atom >= (int)R.I.atoms.size()) return "@?";
    const ScriptAtom& a = R.I.atoms[atom];
    return a.old >= 0 ? strfmt("@%04X", (unsigned)a.old) : strfmt("#%d", a.nid);
}

// (S102) the routine whose code holds the atom, as the game finds it (s_ss_subpc: the last routine start at or before it); -1 none
int sub_of(const Run& R, int atom) {
    int best = -1, at = -1;
    for (size_t r = 0; r < R.I.dir.size(); r++)
        if (R.I.dir[r] >= 0 && R.I.dir[r] <= atom && R.I.dir[r] > at) {
            at = R.I.dir[r];
            best = (int)r;
        }
    return best;
}

void problem(Run& R, const std::string& s) {
    if (!R.probs) return;
    if (std::find(R.probs->begin(), R.probs->end(), s) == R.probs->end() && R.probs->size() < 200) R.probs->push_back(s);
}

void emit(Run& R, int k, int atom, VmEvent::Kind kind, bool vis, const std::string& text, int slot = -1, uint32_t go = 0,
          uint32_t gn = 0) {
    if (!R.ev) return;
    if (vis) R.vis = true;
    if ((int)R.ev->size() >= kEventCap) return;
    VmEvent e;
    e.tick = R.m.tick;
    e.task = k;
    e.atom = atom;
    if (atom >= 0 && atom < (int)R.I.atoms.size()) {
        const ScriptAtom& a = R.I.atoms[atom];
        e.at = a.old;
        e.nid = a.nid;   // (S81)
        e.op = a.b.empty() ? 0 : a.b[0];
    }
    e.kind = kind;
    e.slot = slot;
    e.gp_old = go;
    e.gp_new = gn;
    e.visible = vis;
    e.estimated = R.m.estimated;
    e.text = text;
    R.ev->push_back(std::move(e));
}

void set_flag(Run& R, int key, bool v) { R.m.flags[key] = v; }

void scene_take(Run& R, int k, int atom, const char* why) {
    if (!R.scenes || R.open >= 0 || atom < 0) return;
    const ScriptAtom& a = R.I.atoms[atom];
    VmScene s;
    s.id = a.old >= 0 ? strfmt("S%04X", (unsigned)a.old) : strfmt("N%d", a.nid);
    s.task = k;
    s.sub = k >= 0 ? R.m.t[k].sub : -1;
    s.at = a.old;
    s.from = R.m.tick;
    s.to = -1;
    s.why = why;
    R.scenes->push_back(s);
    R.open = (int)R.scenes->size() - 1;
}

// the task takes part in a scene (the camera, the letterbox, hands off, Regina held): the studio's start of start_sub does
// not replace it while that lasts (a PLACE of Regina alone opens a scene but does not count here)
void take(Run& R, int k, int atom, const char* why) {
    if (k >= 0 && k < kVmTasks) R.m.t[k].scene = true;
    scene_take(R, k, atom, why);
}

bool scene_on(const Mach& m) { return m.cam_taken || flag(m, 1002) || flag(m, 2002) || m.a[10].held; }

// the studio's start of start_sub lost its task (a FORK of the room took the slot, KILL, task 9 restarted by the camera);
// in the tick it started it is started again later (the room's own FORKs of that tick run after the start)
void extra_lost(Run& R, int k, int slot, int atom, const std::string& how) {
    Mach& m = R.m;
    const int sub = R.I.extra_sub;
    if (m.extra_tick == m.tick && m.extra_tries < 3) {
        m.extra_tries++;
        m.extra_started = false;
        m.sub_tick = m.sub_task = -1;
        emit(R, k, atom, VmEvent::TASK, false, strfmt("%s takes task %d in the tick the studio started sub %d there: the studio starts it again", how.c_str(), slot, sub), slot);
        return;
    }
    problem(R, strfmt("sub %d (started by the studio in task %d at tick %d) was ended at tick %d by %s", sub, slot, m.extra_tick, m.tick, how.c_str()));
    emit(R, k, atom, VmEvent::TASK, false, strfmt("%s ends sub %d (the studio started it in task %d at tick %d)", how.c_str(), sub, slot, m.extra_tick), slot);
}

// ------------------------------------------------------------------ camera

void cam_from_rec(Run& R, int rec) {
    Cam& c = R.m.cam;
    if (rec < 0 || rec >= (int)R.I.cams.size()) return;
    const uint8_t* r = R.I.cams[rec].raw;
    for (int i = 0; i < 3; i++) {
        c.eye[i] = c.deye[i] = (double)(int16_t)(r[52 + i * 2] | (r[53 + i * 2] << 8));
        c.tgt[i] = c.dtgt[i] = (double)(int16_t)(r[44 + i * 2] | (r[45 + i * 2] << 8));
    }
    c.rec = rec;
    c.recsub = r[2];
}

void run_task(Run& R, int k);

// `by`: the task whose command starts it (FORK, 0x30), -1 the studio
bool start_task(Run& R, int slot, int sub, int atom, int by = -1) {
    if (slot < 0 || slot >= kVmTasks) return false;
    const int a = sub >= 0 && sub < (int)R.I.dir.size() ? R.I.dir[sub] : -1;
    if (a < 0) {
        problem(R, strfmt("sub %d does not exist (started at %s)", sub, where(R, atom).c_str()));
        return false;
    }
    Mach& m = R.m;
    Task& t = m.t[slot];
    const bool mine = t.state && t.extra, self = by == slot;
    const bool fork = atom >= 0 && atom < (int)R.I.atoms.size() && !R.I.atoms[atom].b.empty() && R.I.atoms[atom].b[0] == 0x01;
    const std::string how = fork ? strfmt("FORK %s", where(R, atom).c_str()) : strfmt("the camera's restart of task 9 (%s)", where(R, atom).c_str());
    // the script starts start_sub itself (a FORK, the camera's task 9). Before the studio's start: if it still runs when the
    // studio comes to start it, the studio leaves it to the script (extra_start); replaced in the same tick (ST612 sub 20 by
    // the camera's FORK of sub 23) - the studio starts it. After the studio's start: the script runs it from here, and a copy
    // the studio started in another task ends
    const bool script_own = by >= 0 && R.I.extra_sub >= 0 && sub == R.I.extra_sub && m.extra_started;
    if (script_own) {
        if (mine) {
            emit(R, by, atom, VmEvent::TASK, false, strfmt("%s starts sub %d again in task %d: from here the script runs it", how.c_str(), sub, slot), slot);
        } else {
            for (int q = 0; q < kVmTasks; q++)
                if (q != slot && m.t[q].state && m.t[q].extra && m.t[q].sub == sub) {
                    emit(R, by, atom, VmEvent::TASK, false, strfmt("%s starts sub %d itself in task %d: the studio's copy in task %d ends", how.c_str(), sub, slot, q), q);
                    m.t[q] = Task();
                }
        }
    } else if (mine && !self) {
        extra_lost(R, by, slot, atom, strfmt("%s (sub %d)", how.c_str(), sub));
    }
    t.state = 1;
    t.pc = a;
    t.sp = 0;
    t.sub = sub;
    t.began = sub;   // (S101)
    t.wait = 0;
    t.ext_key = -1;
    t.wkey = t.wfrom = -1;
    t.wext = false;
    t.hang = false;
    t.poll_atom = -1;
    t.blocked.clear();
    t.scene = self && t.scene;
    t.extra = mine && self && !script_own;
    t.from = std::max(0, m.tick);
    return true;
}

// func_80026EB8: the camera mode; mode 0 / 9 run the room camera's sub in task 9 at once
void cam_mode(Run& R, int k, int atom, int mode, int param) {
    Cam& c = R.m.cam;
    c.mode = mode;
    c.param = param;
    c.orbit = false;
    c.odone = true;
    c.espd = c.eacc = c.eturn = c.tspd = c.tacc = c.tturn = 0;
    set_flag(R, 2020, false);
    c.exact = true;
    if (mode == 0 || mode == 9) {
        if (mode == 9 && param >= 0 && param < (int)R.I.cams.size()) c.rec = param;
        cam_from_rec(R, c.rec);
        c.cut = true;
        c.scripted = mode != 0;
        if (mode == 0) {
            R.m.cam_taken = false;
            if (param) c.exact = false;   // glide back to the room camera (law not decoded): shown as a cut
        }
        if (c.rec >= 0 && c.rec < (int)R.I.cams.size() && R.I.cams[c.rec].raw[0] != 0) {
            if (start_task(R, 9, c.recsub, atom, k)) {
                emit(R, k, atom, VmEvent::TASK, false, strfmt("task 9 runs the camera's sub %d at once", c.recsub));
                run_task(R, 9);
            }
        }
    } else {
        c.scripted = true;
        if (mode == 5 || mode == 6) c.exact = false;   // views tied to actor 0 (its pose is the game's)
    }
}

double ang4096(double a) { return a * 2.0 * kPi / 4096.0; }

void orbit_eye(Cam& c) {
    const double p = ang4096(c.pitch), y = ang4096(c.yaw);
    // eye = target + Ry(yaw) Rx(pitch) (0, 0, -dist)
    c.eye[0] = c.tgt[0] - c.dist * sin(y) * cos(p);
    c.eye[1] = c.tgt[1] + c.dist * sin(p);
    c.eye[2] = c.tgt[2] - c.dist * cos(y) * cos(p);
    for (int i = 0; i < 3; i++) c.deye[i] = c.eye[i];
}

void orbit_start(Cam& c) {
    const double dx = c.tgt[0] - c.eye[0], dy = c.tgt[1] - c.eye[1], dz = c.tgt[2] - c.eye[2];
    const double hz = sqrt(dx * dx + dz * dz);
    c.dist = sqrt(dx * dx + dy * dy + dz * dz);
    c.yaw = atan2(dx, dz) * 4096.0 / (2.0 * kPi);
    c.pitch = atan2(-dy, hz) * 4096.0 / (2.0 * kPi);
}

void glide(double* cur, const double* dst, int& spd, int acc, int turn, Cam& c) {
    double d[3] = {dst[0] - cur[0], dst[1] - cur[1], dst[2] - cur[2]};
    const double len = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 1e-6) return;
    spd = std::max(10, std::min(10000, spd + acc));
    if (turn != 0) c.exact = false;   // a curved flight (func_800265E4 not decoded): drawn straight
    if (len <= spd) {
        for (int i = 0; i < 3; i++) cur[i] = dst[i];
        return;
    }
    for (int i = 0; i < 3; i++) cur[i] += d[i] / len * spd;
}

void camera_step(Run& R) {
    Cam& c = R.m.cam;
    if (c.mode == 2) {
        glide(c.eye, c.deye, c.espd, c.eacc, c.eturn, c);
        glide(c.tgt, c.dtgt, c.tspd, c.tacc, c.tturn, c);
    } else if (c.mode == 4 && c.orbit) {
        if (!c.odone) {
            if (--c.ofr < 0) c.odone = true;
            else {
                c.pitch += c.ostep[0];
                c.yaw += c.ostep[1];
                c.dist += c.ostep[2];
            }
        }
        orbit_eye(c);
    }
}

// ------------------------------------------------------------------ properties (func_80055E20 / func_8005580C)

int64_t okey(int cat, int num, int f) { return ((int64_t)cat << 40) | ((int64_t)(num & 0xFFFFFF) << 16) | (f & 0xFFFF); }

int32_t getp(Run& R, int k, int cat, int num, int f) {
    Mach& m = R.m;
    switch (cat) {
    case 1:
        if (f >= 0 && f < 8) return (int32_t)m.glob[f];
        if (f >= 8 && f <= 19) {
            int i = f - 8;
            if (f == 12 || f == 13) i = 3;   // the getter's quirk: 12, 13 read +18; 18, 19 read +30
            if (f == 18 || f == 19) i = 9;
            return m.t[k].loc[i];
        }
        return 0;
    case 2: {
        if (num < 0 || num >= kVmActors) return 0;
        const Act& a = m.a[num];
        if (f == 0) return (int32_t)(a.flags & 1);   // the getter reads bit 0 only (block 0x800562C0: lw +48, & 1); SET writes all
        if (f == 1) return a.kind < 0 ? 0 : a.kind;
        if (f == 2) return a.variant;
        if (f >= 3 && f <= 5) return w16((int)lround(a.pos[f - 3]));
        if (f >= 6 && f <= 8) return w16(a.rot[f - 6]);
        auto it = a.extra.find(f);
        return it == a.extra.end() ? 0 : it->second;
    }
    case 3: {
        if (num < 0 || num >= kVmSections) return 0;
        const Sec& s = m.s[num];
        switch (f) {
        case 0: return (int32_t)(s.flags & 1);   // as for actors: bit 0 (alive) only
        case 1: return (int)(int8_t)s.type;
        case 2: return (int)(int8_t)s.f2;
        case 3: case 4: case 5: return s.place[f - 3];
        case 6: case 7: case 8: return s.turn[f - 6];
        case 10: return (int)(int8_t)s.st;
        case 14: return s.mode;
        case 15: return s.order;
        case 27: case 28: case 29: case 30: case 31: return s.tb[f - 27];
        default: return 0;
        }
    }
    case 5: {
        const Cam& c = m.cam;
        if (f >= 0 && f <= 2) return w16((int)lround(c.tgt[f]));
        if (f >= 3 && f <= 5) return w16(c.ang[f - 3]);
        if (f == 10) return c.phase;
        if (f == 11) return c.recsub < 0 ? 0 : c.recsub;
        if (f == 12 || f == 13) return c.shake[f - 12];
        if (f >= 15 && f <= 17) return w16((int)lround(c.eye[f - 15]));
        auto it = c.extra.find(f);
        return it == c.extra.end() ? 0 : it->second;
    }
    case 8: {
        if (num < 0 || num >= 10) return 0;
        const Gim& g = m.g[num];
        if (f == 0) return (int)(int8_t)g.state;
        if (f == 1) return g.on ? 1 : 0;
        if (f == 2) return g.param;
        return 0;
    }
    default: {
        auto it = m.other.find(okey(cat, num, f));
        const int32_t v = it == m.other.end() ? 0 : it->second;
        return cat == 4 && f == 0 ? (v & 1) : v;   // effect objects share the header: property 0 reads bit 0 only
    }
    }
}

// returns true when what is drawn changed
bool setp(Run& R, int k, int cat, int num, int f, int32_t v) {
    Mach& m = R.m;
    switch (cat) {
    case 1:
        if (f >= 0 && f < 8) m.glob[f] = (uint32_t)v;
        else if (f >= 8 && f <= 19) m.t[k].loc[f - 8] = (int16_t)v;
        return false;
    case 2: {
        if (num < 0 || num >= kVmActors) return false;
        Act& a = m.a[num];
        if (f == 0) { const bool was = (a.flags & 3) == 3; a.flags = (uint32_t)v; return was != ((a.flags & 3) == 3); }
        if (f == 1) { a.kind = v & 0xFF; return false; }
        if (f == 2) { a.variant = v & 0xFF; return false; }
        if (f >= 3 && f <= 5) { a.pos[f - 3] = w16(v); return (a.flags & 3) == 3; }
        if (f >= 6 && f <= 8) { a.rot[f - 6] = w16(v); return (a.flags & 3) == 3; }
        a.extra[f] = v;
        return false;
    }
    case 3: {
        if (num < 0 || num >= kVmSections) return false;
        Sec& s = m.s[num];
        const bool drawn = (s.flags & 3) == 3 && s.mode < 4;
        switch (f) {
        case 0: { s.flags = (uint32_t)v; s.cam = k == 9; return drawn != ((s.flags & 3) == 3 && s.mode < 4); }   // (S55) cam
        case 1: s.type = v & 0xFF; return false;
        case 2: s.f2 = v & 0xFF; return false;
        case 3: case 4: case 5: s.place[f - 3] = w16(v); return drawn;
        case 6: case 7: case 8: s.turn[f - 6] = w16(v); return drawn;
        case 10: s.st = v & 0xFF; return false;
        case 14: {
            s.mode = v & 0xFF;
            const bool now = (s.flags & 3) == 3 && s.mode < 4;
            if (now != drawn) s.cam = k == 9;   // (S55)
            return drawn != now;
        }
        case 15: s.order = v & 0xFFFF; return false;
        case 27: case 28: case 29: case 30: case 31: s.tb[f - 27] = v & 0xFF; return false;
        default: return false;
        }
    }
    case 5: {
        Cam& c = m.cam;
        if (f >= 0 && f <= 2) { c.tgt[f] = w16(v); return true; }
        if (f >= 3 && f <= 5) { c.ang[f - 3] = w16(v); return false; }
        if (f == 10) { c.phase = v & 0xFF; return false; }
        if (f == 11) { c.recsub = v & 0xFF; return false; }
        if (f == 12 || f == 13) { c.shake[f - 12] = w16(v); return true; }
        if (f >= 15 && f <= 17) { c.eye[f - 15] = w16(v); return true; }
        c.extra[f] = v;
        return false;
    }
    case 8: {
        if (num < 0 || num >= 10) return false;
        Gim& g = m.g[num];
        if (f == 0) {
            g.state = v & 0xFF;
            if (g.state == 2 && g.type != 2 && g.type != 4) g.on = false;   // the EXE state machines end on state 2
        } else if (f == 1) g.on = (v & 1) != 0;
        else if (f == 2) g.param = v & 0xFF;
        return false;
    }
    default:
        m.other[okey(cat, num, f)] = v;
        return false;
    }
}

int32_t calc(int32_t v, int32_t w, int op) {   // func_800565DC
    switch (op) {
    case 0: return (int32_t)((uint32_t)v + (uint32_t)w);
    case 1: return (int32_t)((uint32_t)v - (uint32_t)w);
    case 2: return (int32_t)((int64_t)v * w);
    case 3: return w == 0 ? v : v / w;   // the game traps (break 7) on 0
    case 4: return w == 0 ? v : v % w;
    case 5: return v | w;
    case 6: return v & w;
    case 7: return v ^ w;
    case 8: return ~v;
    case 9: return (int32_t)((uint32_t)v << (w & 31));
    case 10: case 11: return v >> (w & 31);
    default: return v;
    }
}

std::string obj_name(int cat, int num) {
    switch (cat) {
    case 1: return "variables";
    case 2: return num == 10 ? std::string("Regina") : strfmt("actor %d", num);
    case 3: return strfmt("k%d", num);
    case 4: return strfmt("object %d", num);
    case 5: return "camera";
    case 8: return strfmt("gimmick %d", num);
    default: return strfmt("cat %d/%d", cat, num);
    }
}

std::string sec_text(const Sec& s) {
    return strfmt("%06X at %d %d %d turn %d %d %d", s.gp, s.place[0], s.place[1], s.place[2], s.turn[0], s.turn[1], s.turn[2]);
}

std::string old_place(int64_t at) { return at >= 0 ? strfmt("@%04X", (unsigned)at) : strfmt("#%d", (int)(-1 - at)); }

// a flag the game's code raises (g2_20_27.md bank 3, g4_31_3C.md 0x3A): a set-flag zone's flag (Regina walks in), the
// done flag of a scripted move under way (0x3A / 0x5A: the actor sets it when the move ends), or a bank 3 flag no SETFLAG
// of the script sets. A bank 3 flag that the script sets itself (25 03 ii 01) is a task-to-task signal (g2_20_27.md
// "Task-to-task signal"): like a story flag only a task sets it. `from`: raised to the start of a move that names it
// (S84, gone_setters) a live task can still set flag `key` the script sets: a task (not one standing on that flag, not one that
// hangs) whose sub, the sub of the command it is at or of a return place on its stack is one that can set it (setter_subs)
bool live_setter(const Run& R, int key) {
    const auto it = R.I.setter_subs.find(key);
    if (it == R.I.setter_subs.end()) return false;
    const std::set<int>& can = it->second;
    if (can.count(-1)) return true;
    const std::vector<ScriptAtom>& A = R.I.atoms;
    auto sub_of = [&](int atom) { return atom >= 0 && atom < (int)A.size() ? A[atom].sub : -2; };
    for (int q = 0; q < kVmTasks; q++) {
        const Task& t = R.m.t[q];
        if (!t.state || t.hang || t.wkey == key || t.ext_key == key) continue;
        if (can.count(t.sub) || can.count(sub_of(t.pc))) return true;
        for (int j = 0; j < t.sp && j < kStack; j++)
            if (can.count(sub_of(t.stack[j]))) return true;
    }
    return false;
}

bool is_ext(const Run& R, int key, int* from = nullptr) {
    if (R.I.ext_flags.count(key)) return true;
    if (key / 1000 != 3) return false;
    bool ext = R.I.sets.count(key) == 0 || (R.I.opt.gone_setters && !live_setter(R, key));
    for (const Act& a : R.m.a)
        if (a.pend && a.aflag == key % 1000) {
            ext = true;
            if (from) *from = std::max(*from, a.pend_from);
        }
    return ext;
}

bool waited(const Mach& m, int key, int except = -1) {   // a live task stands on that flag
    for (int q = 0; q < kVmTasks; q++)
        if (q != except && m.t[q].state && m.t[q].wkey == key) return true;
    return false;
}

// a task stands on a flag (WAITFLAG, or a TESTFLAG poll loop) since tick `since`. One the game's code raises is let go
// ext_wait ticks after the wait began (or the move that raises it began), or at raise_at; any other only a task can set
void ext_flag_wait(Run& R, int k, int atom, int key, int since) {
    Mach& m = R.m;
    Task& t = m.t[k];
    if (t.wkey != key) {
        t.wkey = key;
        t.wfrom = since;
        t.wext = false;
        auto s = R.I.sets.find(key);
        if (!is_ext(R, key))
            emit(R, k, atom, VmEvent::WAIT, false, strfmt("waits for flag %d/%d (%s)", key / 1000, key % 1000,
                                                          s != R.I.sets.end() ? ("a task of the script sets it: SETFLAG " + old_place(s->second)).c_str()
                                                                              : "nothing in this room's script sets it"));
    }
    t.ext_key = key;
    t.blocked = strfmt("flag %d/%d", key / 1000, key % 1000);
    int from = t.wfrom;
    if (!is_ext(R, key, &from)) {
        t.wext = false;
        auto s = R.I.sets.find(key);
        if (s != R.I.sets.end()) t.blocked += " (the script sets it: " + old_place(s->second) + ")";
        return;
    }
    bool by_move = false;   // (S120) a scripted move under way names it: its end raises it (actors_step), not the wait
    for (const Act& a : m.a) by_move = by_move || (a.pend && a.aflag == key % 1000 && key / 1000 == 3);
    if (R.I.opt.raise_at.count(key)) {
        t.blocked += strfmt(" (raised at tick %d)", R.I.opt.raise_at.at(key));
    } else if (by_move) {
        t.blocked += " (the move that names it raises it when it ends)";
    } else if (!t.wext) {
        // a release a wait that has ended scheduled is not inherited: only one a task that still waits on it scheduled
        bool other = false;
        for (int q = 0; q < kVmTasks; q++) other = other || (q != k && m.t[q].state && m.t[q].wkey == key && m.t[q].wext);
        if (!m.raise.count(key) || !other) {
            m.raise[key] = from + std::max(1, R.I.opt.ext_wait);
            m.raise_from[key] = from;
        }
    }
    if (!t.wext) {
        t.wext = true;
        const auto s = R.I.sets.find(key);
        bool moved = R.I.ext_flags.count(key) > 0;   // raised for another reason: a set-flag zone, a scripted move that names it
        for (const Act& a : m.a) moved = moved || (a.pend && a.aflag == key % 1000);
        emit(R, k, atom, VmEvent::WAIT, false, strfmt("waits for flag %d/%d (the game's code raises it%s)", key / 1000, key % 1000,
                                                      s != R.I.sets.end() && !moved ? (": no live task can set it, SETFLAG " + old_place(s->second)).c_str() : ""));
    }
}

void clear_wait(Task& t) {
    t.ext_key = -1;
    t.blocked.clear();
    t.poll_atom = -1;
}

// a test found the flag set: the task's wait on it ends, and so does the release scheduled for it when no other task waits
void end_wait(Run& R, int k, int atom, int key) {
    Mach& m = R.m;
    Task& t = m.t[k];
    if (t.wkey != key && t.ext_key != key) return;
    emit(R, k, atom, VmEvent::WAIT, false, strfmt("flag %d/%d is set: the wait ends", key / 1000, key % 1000));
    t.wkey = t.wfrom = -1;
    t.wext = false;
    clear_wait(t);
    if (!waited(m, key)) {
        m.raise.erase(key);
        m.raise_from.erase(key);
    }
}

// flag 3/bit raised by the game's code: the moves that name it are over (a walk stands at its target, a route at its end)
void moves_done(Mach& m, int key) {
    if (key / 1000 != 3) return;
    for (Act& a : m.a) {
        if (a.aflag != key % 1000 || !(a.pend || a.moving)) continue;
        if (a.moving) {
            const double* p = a.route.empty() ? a.tgt : nullptr;
            for (int q = 0; q < 3; q++) a.pos[q] = p ? p[q] : a.route.back()[q];
        }
        a.moving = false;
        a.pend = false;
    }
}

// the ticks task k's own straight code takes from atom `from` to its next WAIT_MESSAGE 0x12, *at = that 0x12 (-1: a jump,
// a CALL, a wait on something else, another TEXT or an end comes first). A message or voice the script times its own
// motions over and then waits for is still open in the game when the task gets there: that wait keeps two signals of
// one flag apart (ST10D sub 13: TEXT @0F24, WAITs of 90 ticks, 0x12 @0F88 between SETFLAG 3/63 @0F7C and @0F8C).
// Closed by ext_wait (30) before it, the wait let the task through, the two signals fell into one tick and sub 14
// stood on the second forever (06.11.2026).
int own_wait_message(const Run& R, int k, int from, int* at) {
    const std::vector<ScriptAtom>& A = R.I.atoms;
    int ticks = 0;
    for (int i = from, n = 0; i >= 0 && i < (int)A.size() && n < 128; i++, n++) {
        if (A[i].kind != ScriptAtom::OP || A[i].b.empty()) return -1;
        const Bytes& b = A[i].b;
        switch (b[0]) {
        case 0x12:
            if (at) *at = i;
            return ticks;
        case 0x02: ticks += u16a(b, 2) ? u16a(b, 2) : 65536; break;
        case 0x03: ticks += 1; break;
        case 0x01: case 0x06: case 0x07:   // FORK into its own slot, KILL / SUSPEND of itself
            if (s8a(b, 1) == k) return -1;
            break;
        case 0x04: case 0x05: case 0x09: case 0x0A: case 0x0C: case 0x0E: case 0x0F: case 0x10: case 0x11:
        case 0x14: case 0x16: case 0x17: case 0x18: case 0x21: case 0x26: case 0x28:
            return -1;
        default: break;
        }
        if (ticks > 1800) return -1;
    }
    return -1;
}

// the task that stands right at a wait on bank 3 flag `key` (WAITFLAG 0x18, or a TESTFLAG + BRANCH poll loop) and clears
// it just after (25 03 ii 00): it takes a signal; -1 none
int taker(const Run& R, int key, int except) {
    const std::vector<ScriptAtom>& A = R.I.atoms;
    auto op_at = [&](int j) { return j >= 0 && j < (int)A.size() && A[j].kind == ScriptAtom::OP && !A[j].b.empty() ? (int)A[j].b[0] : -1; };
    auto key_at = [&](int j) { return u8a(A[j].b, 1) * 1000 + u8a(A[j].b, 2); };
    for (int q = 0; q < kVmTasks; q++) {
        const Task& w = R.m.t[q];
        if (q == except || w.state != 1) continue;
        int j = w.pc;
        if (op_at(j) == 0x03) j++;
        const int op = op_at(j);
        if (op == 0x18 && key_at(j) == key) j += 1;
        else if ((op == 0x26 || op == 0x14) && key_at(j) == key && op_at(j + 1) == 0x0E) j += 2;
        else continue;
        if (op_at(j) == 0x25 && key_at(j) == key && u8a(A[j].b, 3) == 0) return q;
    }
    return -1;
}

// 10.12.2026 (S120): bank 3 bits 0..31 are signals of one tick (pulse_clear), so a signal finds its task only when that task
// already stands at its wait (a later slot, the same tick); the game's scenes are timed so. Where the studio does not know a time
// - an external flag let go by ext_wait, a message the player closes, a voice - it keeps the scene in step: that wait lasts at
// least until every task of a later slot, on its own straight code, stands at its wait for the first signal the waiting task
// gives after it (ST202 sub 14: the camera's sub 18 in task 3 waits for 3/0 at @1880 from tick 212, task 1 sets it 85 ticks
// after its wait on the game's 3/63, let go at 126 by ext_wait: the camera missed it by a tick and lost the rest of its shots).
// The ticks (from the tick now run) task q's straight code takes to its next wait on a flag (WAITFLAG 0x18, or a TESTFLAG 0x26 /
// 0x14 + BRANCH 0x0E poll), *key that flag; -1: something else comes first (a jump, a CALL, a RETURN, a message wait, an end)
int flag_wait_ahead(const Run& R, int q, int* key) {
    const Task& t = R.m.t[q];
    const std::vector<ScriptAtom>& A = R.I.atoms;
    auto op_at = [&](int j) { return j >= 0 && j < (int)A.size() && A[j].kind == ScriptAtom::OP && !A[j].b.empty() ? (int)A[j].b[0] : -1; };
    if (!t.state || t.hang) return -1;
    int ticks = t.state == 2 ? std::max(0, (int)t.wait - 1) : 0;   // state 2 runs in the tick its wait counts down to 0
    for (int j = t.pc, n = 0; n < 256 && ticks <= 1800; n++, j++) {
        const int op = op_at(j);
        if (op < 0) return -1;
        const Bytes& b = A[j].b;
        if (op == 0x18 || ((op == 0x26 || op == 0x14) && op_at(j + 1) == 0x0E)) {
            *key = u8a(b, 1) * 1000 + u8a(b, 2);
            return ticks;
        }
        switch (op) {
        case 0x02: ticks += u16a(b, 2) ? u16a(b, 2) : 65536; break;
        case 0x03: ticks += 1; break;
        case 0x01: case 0x06: case 0x07:   // FORK into its own slot, KILL / SUSPEND of itself
            if (s8a(b, 1) == q) return -1;
            break;
        case 0x04: case 0x05: case 0x09: case 0x0A: case 0x0C: case 0x0E: case 0x0F: case 0x10: case 0x11: case 0x12: case 0x16: case 0x17:
            return -1;
        default: break;
        }
    }
    return -1;
}

// the tick (now or later) task k - standing at a wait the studio is about to let go by an estimate - should be let go: the first
// signal (bank 3 bit 0..31) it sets after that wait for each task of a later slot that gets to a wait on it on straight code
// finds that task there; *who - the task that holds it longest (-1: none)
int sync_hold(const Run& R, int k, int* who) {
    const Mach& m = R.m;
    const Task& t = m.t[k];
    const std::vector<ScriptAtom>& A = R.I.atoms;
    auto op_at = [&](int j) { return j >= 0 && j < (int)A.size() && A[j].kind == ScriptAtom::OP && !A[j].b.empty() ? (int)A[j].b[0] : -1; };
    *who = -1;
    if (k < 0 || k >= kVmTasks || t.state != 1 || t.hang) return m.tick;
    int j = t.pc;
    const int op0 = op_at(j);
    if (op0 == 0x12 || op0 == 0x18) j += 1;
    else if ((op0 == 0x26 || op0 == 0x14) && op_at(j + 1) == 0x0E) j += 2;
    else return m.tick;
    std::map<int, int> first;   // signal -> the ticks after the release k sets it
    int d = 0;
    for (int n = 0; n < 256 && d <= 1800; n++, j++) {
        const int op = op_at(j);
        if (op < 0) break;
        const Bytes& b = A[j].b;
        if (op == 0x25) {
            if (u8a(b, 1) == 3 && u8a(b, 2) < 32 && u8a(b, 3)) first.emplace(3000 + u8a(b, 2), d);
            continue;
        }
        if (op == 0x02) { d += u16a(b, 2) ? u16a(b, 2) : 65536; continue; }
        if (op == 0x03) { d += 1; continue; }
        if (op == 0x18 || op == 0x12 || op == 0x16 || op == 0x17 || ((op == 0x26 || op == 0x14) && op_at(j + 1) == 0x0E)) break;
        if (op == 0x04 || op == 0x05 || op == 0x09 || op == 0x0A || op == 0x0C || op == 0x0E || op == 0x0F || op == 0x10 || op == 0x11) break;
        if ((op == 0x01 || op == 0x06 || op == 0x07) && s8a(b, 1) == k) break;
    }
    int need = m.tick;
    for (int q = k + 1; q < kVmTasks && !first.empty(); q++) {
        int key = -1;
        const int a = flag_wait_ahead(R, q, &key);
        const auto f = first.find(key);
        if (a < 0 || f == first.end()) continue;
        if (m.tick + a - f->second > need) {
            need = m.tick + a - f->second;
            *who = q;
        }
    }
    return need;
}

// 10.12.2026 (S122, the player in ST604: "when the dinosaur appears in the doors, its cutscene plays... this camera is not
// there"): a FOLLOWER line's door scene as the game plays it (func_80059D80 steps 1..6, docs/script_vm/g6_51_5C.md), run when
// VmOptions::door_scene names the line, as if the camera had cut to its shot (+26) and a roster dinosaur had followed Regina in
// (none in the room yet): the dinosaur in, held and hidden, flags 1/2 and 1/5 on, sound 7; 5 ticks on sound 8; 2 on Regina
// stands; 3 on she is held; 17 on the dinosaur shows and plays its entrance, Regina is hidden, the camera looks from the line's
// eye (+36) at its target (+28) - the scene opens there, its one shot - and task 9 runs the line's scene sub (+27) at once; the
// entrance over (estimated: kDoorEntrance ticks, its motion's end is the game's) the camera goes back to the room's, Regina
// shows, the flags go off. true - over (the line done); false - it stands on the line
const int kDoorShow = 27, kDoorEntrance = 60;
bool door_step(Run& R, int k, int i, const Bytes& b) {
    Mach& m = R.m;
    const int slot = u8a(b, 1);
    Act& g = m.a[10];
    if (m.door_t0 < 0) {
        m.door_t0 = m.tick;
        Act a;
        a.flags = 1;   // live, hidden until its entrance
        a.kind = u8a(b, 2);
        a.variant = u8a(b, 3);
        a.pos[0] = s16a(b, 4); a.pos[1] = s16a(b, 6); a.pos[2] = s16a(b, 8);
        a.rot[1] = s16a(b, 10);
        a.model = (uint32_t)s32a(b, 12);
        a.mlist = (uint32_t)s32a(b, 16);
        a.held = true;
        a.exact = false;
        a.mtick = m.tick;
        m.a[slot] = a;
        set_flag(R, 1002, true);
        set_flag(R, 1005, true);
        emit(R, k, i, VmEvent::ACTOR, false, strfmt("actor %d kind %d follows Regina in at %d %d %d: its door scene, as if the camera cut to shot %d", slot,
                                                    a.kind, s16a(b, 4), s16a(b, 6), s16a(b, 8), u8a(b, 26)), slot);
        emit(R, k, i, VmEvent::SOUND, false, "sound 7 at the dinosaur (its door scene)", slot);
        return false;
    }
    const int n = m.tick - m.door_t0;
    Act& d = m.a[slot];
    if (n == 5) emit(R, k, i, VmEvent::SOUND, false, "sound 8 (the door scene)", slot);
    if (n == 7) {
        g.play = 0;
        g.mtick = m.tick;
        emit(R, k, i, VmEvent::ACTOR, false, "Regina stops (the door scene)", 10);
    }
    if (n == 10) {
        g.held = true;
        emit(R, k, i, VmEvent::ACTOR, false, "Regina held (the door scene)", 10);
    }
    if (n == kDoorShow) {
        d.flags |= 2u;
        d.play = d.kind == 2 ? 1 : 0;   // a raptor's entrance: one of its motions 8 / 9 / 11 (the first shown); another kind's - the game's
        d.motion = d.kind == 2 ? 8 : -1;
        d.mflags = 0;
        d.mtick = m.tick;
        g.flags &= ~2u;
        Cam& c = m.cam;
        c.mode = 2;
        c.param = 0;
        c.orbit = false;
        c.odone = true;
        c.espd = c.eacc = c.eturn = c.tspd = c.tacc = c.tturn = 0;
        for (int q = 0; q < 3; q++) {
            c.tgt[q] = c.dtgt[q] = s16a(b, 28 + q * 2);
            c.eye[q] = c.deye[q] = s16a(b, 36 + q * 2);
        }
        c.scripted = true;
        c.cut = true;
        c.exact = true;
        m.cam_taken = true;
        take(R, k, i, "camera");
        emit(R, k, i, VmEvent::CAMERA, true, strfmt("door scene camera: eye %d %d %d, target %d %d %d", s16a(b, 36), s16a(b, 38), s16a(b, 40),
                                                    s16a(b, 28), s16a(b, 30), s16a(b, 32)));
        emit(R, k, i, VmEvent::ACTOR, true, strfmt("actor %d shown: its entrance; Regina hidden", slot), slot);
        if (start_task(R, 9, u8a(b, 27), i, k)) {
            emit(R, k, i, VmEvent::TASK, false, strfmt("task 9 runs the door scene's sub %d at once", u8a(b, 27)));
            run_task(R, 9);
        }
        return false;
    }
    if (n < kDoorShow + kDoorEntrance) return false;
    m.estimated = true;
    d.held = false;
    d.play = 0;
    d.mtick = m.tick;
    g.held = false;
    g.flags |= 2u;
    set_flag(R, 1002, false);
    set_flag(R, 1005, false);
    m.door_t0 = -2;
    emit(R, k, i, VmEvent::CAMERA, true, strfmt("the door scene over (estimated: its entrance %d ticks): the camera back to the room's, Regina shown", kDoorEntrance));
    cam_mode(R, k, i, 0, 0);
    return true;
}

// ------------------------------------------------------------------ one command

int exec(Run& R, int k) {
    Mach& m = R.m;
    Task& t = m.t[k];
    const std::vector<ScriptAtom>& A = R.I.atoms;
    if (t.pc < 0 || t.pc >= (int)A.size() || A[t.pc].kind != ScriptAtom::OP || A[t.pc].b.empty()) {
        problem(R, strfmt("task %d (sub %d) ran into data at %s: ended", k, t.sub, where(R, t.pc).c_str()));
        emit(R, k, t.pc, VmEvent::TASK, false, strfmt("task %d ran into data (ended)", k));
        m.t[k] = Task();
        return 1;
    }
    const int i = t.pc;
    const Bytes& b = A[i].b;
    const int op = b[0];
    const int jt = R.I.jt[i];
    auto next = [&]() { t.pc = i + 1; return 0; };
    auto jump = [&](int to) {
        if (to < 0) {
            problem(R, strfmt("a jump at %s has no target: task %d ended", where(R, i).c_str(), k));
            m.t[k] = Task();
            return 1;
        }
        t.pc = to;
        return 0;
    };
    if (op != 0x03 && op != 0x02 && op != 0x26 && op != 0x14 && op != 0x0E && op != 0x0C && op != 0x18 && op != 0x12 && !t.blocked.empty())
        clear_wait(t);
    const int sc = t.selcat, sn = t.selnum;
    switch (op) {
    case 0x00: case 0x0B: case 0x0D: case 0x13:
    case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x70: case 0x71:
        return next();
    case 0x01: {   // FORK
        if (flag(m, 10009)) return next();
        int slot = s8a(b, 1);
        const int sub = s16a(b, 2);
        if (slot == -1) {
            slot = 8;
            for (int q = 1; q < kVmTasks; q++)
                if (m.t[q].state == 0) { slot = q; break; }
        }
        if (slot < 0 || slot >= kVmTasks) {
            problem(R, strfmt("FORK into slot %d at %s (outside the task table)", slot, where(R, i).c_str()));
            return next();
        }
        const bool own = slot == k;
        if (start_task(R, slot, sub, i, k)) {
            emit(R, k, i, VmEvent::TASK, false, strfmt("FORK sub %d into task %d%s", sub, slot, own ? " (its own: the sub's 2nd command)" : ""), slot);
            if (own) { t.pc = t.pc + 1; return 0; }
        }
        return next();
    }
    case 0x02:   // WAIT
        t.state = 2;
        t.wait = (uint16_t)u16a(b, 2);
        t.pc = i + 1;
        if (R.I.opt.wait_events) emit(R, k, i, VmEvent::WAIT, false, strfmt("wait %d ticks", (int)t.wait));   // 08.11: the timeline's bars
        return 1;
    case 0x03:
        t.pc = i + 1;
        return 1;
    case 0x04:   // RETURN
        if (t.depth != 0) {
            t.depth--;
            if (t.sp > 0) {
                t.sp--;
                t.pc = t.stack[t.sp];
                return 0;
            }
            if (t.sp == 0) {   // a stale CALL depth (a start into a busy slot keeps +7): the pop reads the PC field +0x58 -
                t.sp = -1;     // its own address - and the RETURN runs again (g1_flow.md "Stale CALL depth 1 is harmless")
                t.pc = i;
                return 0;
            }
            problem(R, strfmt("RETURN at %s with a stale CALL depth of 2 or more pops address 0 (the game crashes): task %d ended", where(R, i).c_str(), k));
            m.t[k] = Task();
            return 1;
        }
        emit(R, k, i, VmEvent::TASK, false, strfmt("task %d ends (sub %d)", k, t.sub));
        m.t[k] = Task();
        return 1;
    case 0x10:
        t.depth--;
        if (t.sp <= 0) {
            problem(R, strfmt("0x10 at the top level at %s (the game crashes)", where(R, i).c_str()));
            m.t[k] = Task();
            return 1;
        }
        t.sp--;
        t.pc = t.stack[t.sp];
        return 0;
    case 0x05: {   // RESTART
        if (flag(m, 10009)) return next();
        const int sub = s16a(b, 2);
        const int a = sub >= 0 && sub < (int)R.I.dir.size() ? R.I.dir[sub] : -1;
        if (a < 0) {
            problem(R, strfmt("RESTART to a missing sub %d at %s", sub, where(R, i).c_str()));
            m.t[k] = Task();
            return 1;
        }
        t.sp = 0;
        t.pc = a;
        t.sub = sub;
        t.wkey = t.wfrom = -1;   // it left the loop that stood on a flag: a release scheduled for that wait is not its own any more
        t.wext = false;
        t.poll_atom = -1;
        clear_wait(t);
        emit(R, k, i, VmEvent::TASK, false, strfmt("task %d continues as sub %d", k, sub));
        return 0;
    }
    case 0x06: {   // KILL
        const int slot = s8a(b, 1);
        if (slot == k) {
            problem(R, strfmt("KILL of its own task at %s (the game crashes): ended", where(R, i).c_str()));
            m.t[k] = Task();
            return 1;
        }
        if (slot >= 0 && slot < kVmTasks) {
            if (m.t[slot].state) emit(R, k, i, VmEvent::TASK, false, strfmt("KILL task %d (sub %d)", slot, m.t[slot].sub), slot);
            if (m.t[slot].state && m.t[slot].extra) extra_lost(R, k, slot, i, strfmt("KILL %s", where(R, i).c_str()));
            m.t[slot] = Task();
        }
        return next();
    }
    case 0x07: {
        const int slot = s8a(b, 1);
        if (slot >= 0 && slot < kVmTasks && (m.t[slot].state & 3)) {
            m.t[slot].state = 0x80;
            emit(R, k, i, VmEvent::TASK, false, strfmt("SUSPEND task %d", slot), slot);
        }
        return next();
    }
    case 0x08: {
        const int slot = s8a(b, 1);
        if (slot >= 0 && slot < kVmTasks && m.t[slot].state == 0x80) {
            m.t[slot].state = 1;
            emit(R, k, i, VmEvent::TASK, false, strfmt("RESUME task %d", slot), slot);
        }
        return next();
    }
    case 0x09: case 0x17: {   // FOR, FOR_VALUE
        const int d = t.fdepth;
        if (d < 0 || d >= kFor) {
            problem(R, strfmt("FOR nested too deep at %s", where(R, i).c_str()));
            m.t[k] = Task();
            return 1;
        }
        const uint32_t n = op == 0x09 ? (uint32_t)u16a(b, 4) : (uint32_t)(uint16_t)getp(R, k, sc, sn, s8a(b, 1));
        t.fcnt[d] = n == 0 ? 65536u : n;
        t.fexit[d] = jt;
        t.fbody[d] = i + 1;
        t.fdepth = d + 1;
        return next();
    }
    case 0x0A: {   // NEXT
        const int d = t.fdepth - 1;
        if (d < 0 || d >= kFor) {
            problem(R, strfmt("NEXT without FOR at %s", where(R, i).c_str()));
            m.t[k] = Task();
            return 1;
        }
        if (--t.fcnt[d] != 0) return jump(jt >= 0 ? jt : t.fbody[d]);
        t.fdepth = d;
        return jump(t.fexit[d] >= 0 ? t.fexit[d] : i + 1);
    }
    case 0x0C:
        return jump(jt);
    case 0x0E: {   // BRANCH
        const int n = s8a(b, 1);
        const bool take = n == 0 || ((t.cond >> (n & 31)) & 1);
        return take ? jump(jt) : next();
    }
    case 0x0F: {   // CALL
        const int sub = s16a(b, 2);
        const int a = sub >= 0 && sub < (int)R.I.dir.size() ? R.I.dir[sub] : -1;
        if (t.sp < 0) t.sp = 0;
        if (a < 0 || t.sp >= kStack) {
            problem(R, strfmt("CALL sub %d at %s: %s", sub, where(R, i).c_str(), a < 0 ? "no such sub" : "stack full"));
            return next();
        }
        t.depth++;
        t.stack[t.sp++] = i + 1;
        t.pc = a;
        return 0;
    }
    case 0x11:
        if (!t.hang) problem(R, strfmt("0x11 at %s hangs the game", where(R, i).c_str()));
        t.hang = true;
        t.blocked = "0x11 (the game hangs here)";
        return 1;
    case 0x12: {   // WAIT_MESSAGE
        const bool msg = flag(m, 2000), voice = flag(m, 2001);
        if (msg || voice) {
            const bool first = t.blocked.empty();
            t.blocked = msg ? "message" : "voice";
            if (msg && m.msg_until < 0) { m.msg_until = m.tick + std::max(1, R.I.opt.ext_wait); m.msg_from = m.tick; }
            if (voice && m.voice_until < 0) { m.voice_until = m.tick + std::max(1, R.I.opt.ext_wait); m.voice_from = m.tick; }
            if (first) emit(R, k, i, VmEvent::WAIT, false, strfmt("waits until the %s ends", t.blocked.c_str()));
            return 1;
        }
        if (!t.blocked.empty()) emit(R, k, i, VmEvent::WAIT, false, "the message / voice wait ends");
        clear_wait(t);
        return next();
    }
    case 0x14: case 0x26: {   // TESTFLAG
        const int key = u8a(b, 1) * 1000 + u8a(b, 2);
        ask(R, key);   // (S101)
        const bool v = flag(m, key);
        t.cond = v ? 0x02 : 0x40;
        if (!v) {   // (S54) found clear in this tick: a loop that stands on it - Go on offers it
            if (t.tclr_tick != m.tick) {
                t.tclr.clear();
                t.tclr_tick = m.tick;
            }
            if (std::find(t.tclr.begin(), t.tclr.end(), key) == t.tclr.end() && t.tclr.size() < 8) t.tclr.push_back(key);
        }
        if (v) {
            end_wait(R, k, i, key);
        } else if (t.poll_atom == i && t.poll_tick < m.tick) {
            ext_flag_wait(R, k, i, key, t.poll_tick);   // tested again in a later tick: a poll loop
        } else if (t.poll_atom != i) {
            t.poll_atom = i;
            t.poll_tick = m.tick;
        }
        return next();
    }
    case 0x15: case 0x29: {   // COMPARE
        const int32_t v = getp(R, k, sc, sn, u8a(b, 2)), n = s32a(b, 4);
        t.cond = v == n ? 0x2A : v < n ? 0x70 : 0x4C;
        return next();
    }
    case 0x16:   // WAIT_VALUE
        t.state = 2;
        t.wait = (uint16_t)getp(R, k, sc, sn, u8a(b, 1));
        t.pc = i + 1;
        return 1;
    case 0x18: {   // WAITFLAG
        const int key = u8a(b, 1) * 1000 + u8a(b, 2);
        if (flag(m, key)) {
            end_wait(R, k, i, key);
            clear_wait(t);
            return next();
        }
        ext_flag_wait(R, k, i, key, t.wkey == key ? t.wfrom : m.tick);
        return 1;
    }
    case 0x20: {   // ACTOR
        const int slot = u8a(b, 1), death = u8a(b, 4);
        if (death && flag(m, 4000 + death)) {
            emit(R, k, i, VmEvent::ACTOR, false, strfmt("actor %d not created (dead: flag 4/%d)", slot, death), slot);
            return next();
        }
        if (slot < kVmActors) {
            Act a;
            a.flags = 3;
            a.kind = u8a(b, 2);
            a.variant = u8a(b, 3);
            a.pos[0] = s16a(b, 8); a.pos[1] = s16a(b, 10); a.pos[2] = s16a(b, 12);
            a.rot[1] = s16a(b, 14);
            a.model = (uint32_t)s32a(b, 16);   // (S37q) the view's model and motion list
            a.mlist = (uint32_t)s32a(b, 20);
            a.mtick = m.tick;
            m.a[slot] = a;
            emit(R, k, i, VmEvent::ACTOR, true, strfmt("actor %d kind %d at %d %d %d turn %d", slot, a.kind, s16a(b, 8), s16a(b, 10), s16a(b, 12), a.rot[1]), slot);
        }
        return next();
    }
    case 0x21: {   // TEXT
        const int lock = u16a(b, 2);
        set_flag(R, 2000, true);
        for (int q = 0; q < 16; q++)
            if ((lock >> q) & 1)
                if (!flag(m, 1000 + q)) { set_flag(R, 1000 + q, true); m.lock_added |= 1u << q; }
        int at = -1, timed = -1;
        std::string q = "(text)";
        int answers = 0;
        for (const ScriptSym& s : A[i].syms)
            if (s.type == 2) {
                q = script_text_quote(A, s, 48);
                answers = script_text_answers(A, s);
                if (flag(m, 2012)) timed = script_text_ticks(A, s);   // (S120) 2/12 set: it closes by itself when its text has run
                break;
            }
        if (timed > 0) {
            m.msg_until = m.tick + timed;
            m.msg_own = -1;
        } else {
            const int base = std::max(1, R.I.opt.ext_wait), own = flag(m, 1007) ? -1 : own_wait_message(R, k, i + 1, &at);
            m.msg_until = m.tick + std::max(base, own + 1);
            m.msg_own = own + 1 > base ? at : -1;
        }
        m.msg_from = m.tick;
        m.msg_timed = timed > 0;
        m.msg_held = -1;
        m.msg_answers = R.I.opt.answers ? answers : 0;   // (S84) answered when it closes
        m.msg_ask = m.msg_answers ? i : -1;
        emit(R, k, i, VmEvent::TEXT, true, strfmt("TEXT %s%s%s%s", q.c_str(), (lock & 0x80) ? " (all tasks wait while it is open)" : "",
                                                  m.msg_timed ? strfmt(" (closes by itself in %d ticks)", timed).c_str()
                                                  : m.msg_own >= 0 ? strfmt(" (open until the task waits for it %s)", where(R, at).c_str()).c_str() : "",
                                                  answers ? strfmt(" (a question of %d answers)", answers).c_str() : ""));
        return next();
    }
    case 0x22:
        t.selcat = u8a(b, 1);
        t.selnum = u8a(b, 2);
        return next();
    case 0x23: {   // CREATE
        const int slot = u8a(b, 1);
        if (slot >= kVmSections) {
            problem(R, strfmt("CREATE into section %d at %s (outside the table)", slot, where(R, i).c_str()));
            return next();
        }
        Sec& s = m.s[slot];
        const bool was = (s.flags & 1) != 0;
        const uint32_t old = was ? s.gp : (s.gone_tick == m.tick ? s.gone_gp : 0);
        s.type = u8a(b, 2);
        s.mode = u8a(b, 3);
        s.order = u16a(b, 4);
        s.gp = (uint32_t)s32a(b, 8) & 0x1FFFFFu;
        for (int q = 0; q < 3; q++) {
            s.place[q] = s.rest_p[q] = s16a(b, 12 + q * 2);
            s.turn[q] = s.rest_t[q] = s16a(b, 18 + q * 2);
        }
        s.data = false;
        for (int q = 24; q < 32; q++) s.data = s.data || u8a(b, q) != 0;
        s.ptr = s.type != 0 && ((uint32_t)s32a(b, 18) >> 24) == 0x80 ? (uint32_t)s32a(b, 18) : 0;
        if (s.ptr) for (int q = 0; q < 3; q++) s.rest_t[q] = 0;   // drawn unturned: +18..+21 is the stage routine's data
        s.flags = 3;
        s.at = A[i].old >= 0 ? A[i].old : -1 - (int64_t)A[i].nid;
        s.made = m.tick;   // (S54)
        s.cam = k == 9;    // (S55)
        s.made_by = k == 9 ? 1 : 2;   // (S102) the game's model: s_ss_crk; a new tenant - not placed since, no event's DESTROY of it
        s.placed_by = 0;
        m.dk_gp[slot] = 0;
        std::string txt = s.ptr ? strfmt("k%d CREATE %06X at %d %d %d data %08X", slot, s.gp, s.place[0], s.place[1], s.place[2], s.ptr)
                                : strfmt("k%d CREATE %s", slot, sec_text(s).c_str());
        if (s.type == 3 && s.ptr) txt += " type 3 (its animation moves it from here)";   // (S54) Page through poses it
        else if (s.type) txt += strfmt(" type %d (the stage moves it; shown at rest)", (int)(int8_t)s.type);
        if (s.pcat) txt += strfmt(" (still attached to %s)", obj_name(s.pcat, s.pnum).c_str());
        if (was && old != s.gp) txt += strfmt(" REPLACED (was %06X)", old);
        else if (was) txt += " (over itself)";
        else if (old && old != s.gp) txt += strfmt(" REPLACED (was %06X, destroyed this tick)", old);
        s.gone_gp = 0;
        s.gone_tick = -1;
        emit(R, k, i, VmEvent::SECTION, true, txt, slot, old, s.gp);
        return next();
    }
    case 0x24: {   // ANIMATE (the number is an actor)
        if (sn < kVmActors) {
            Act& a = m.a[sn];
            a.held = true;
            a.motion = (int)(uint32_t)s32a(b, 4);
            a.frame = u8a(b, 2);
            a.mflags = u8a(b, 1);
            a.play = 1;   // (S37q) the view's model plays it from this tick
            a.mtick = m.tick;
            if (sn == 10) { m.regina_taken = true; take(R, k, i, "regina"); }
            emit(R, k, i, VmEvent::ACTOR, (a.flags & 3) == 3, strfmt("%s plays motion %X from frame %d", obj_name(2, sn).c_str(), (uint32_t)s32a(b, 4), a.frame), sn);
        }
        return next();
    }
    case 0x25: {   // SETFLAG
        const int key = u8a(b, 1) * 1000 + u8a(b, 2);
        const bool v = u8a(b, 3) != 0, was = flag(m, key);
        if (v && was && key / 1000 == 3) {
            // still set, and a task stands right at its wait and takes it: a second signal now would fall into the first
            // (in the game the two are apart, or that task would stand forever): held until it is taken
            const int w = taker(R, key, k);
            if (w >= 0) {
                if (t.hold != i) {
                    t.hold = i;
                    emit(R, k, i, VmEvent::WAIT, false, strfmt("flag %d/%d is still set: held until task %d takes it (estimated)", key / 1000, key % 1000, w));
                }
                m.estimated = true;
                t.blocked = strfmt("flag %d/%d (task %d takes it first)", key / 1000, key % 1000, w);
                return 1;
            }
        }
        t.hold = -1;
        set_flag(R, key, v);
        if (v) {   // the script raised it itself: a release the studio scheduled for it is not needed (it would raise it again)
            m.raise.erase(key);
            m.raise_from.erase(key);
        }
        bool vis = false;
        if (key == 2002 && v != was) vis = true;   // the letterbox
        if (key == 2002 && v) take(R, k, i, "letterbox");
        if (key == 1002) {
            m.regina_taken = v;
            if (v) take(R, k, i, "regina");
        }
        emit(R, k, i, VmEvent::FLAG, vis, strfmt("flag %d/%d = %d%s", key / 1000, key % 1000, v ? 1 : 0,
                                                 key == 2002 ? " (letterbox)" : key == 1002 ? " (hands off)" : key == 1007 ? " (tasks frozen)" : ""));
        return next();
    }
    case 0x27:
        m.glob[u8a(b, 1) & 7] = (uint32_t)R.I.opt.random;
        return next();
    case 0x28: {   // ZONE
        const int type = u8a(b, 2);
        if (type >= 12) {
            if (!t.hang) emit(R, k, i, VmEvent::WAIT, false, strfmt("zone type %d: the game's handler does not move on (stands)", type));
            t.hang = true;
            t.blocked = strfmt("zone type %d (stands)", type);
            return 1;
        }
        emit(R, k, i, VmEvent::OTHER, false, type == 3 ? strfmt("zone %d: run sub %d in task %d when Regina enters", u8a(b, 1), u16a(b, 30), u8a(b, 28))
                                                     : strfmt("zone %d type %d", u8a(b, 1), type));
        // (S101) the zone that runs start_sub, there before the studio's start: that start stands for Regina walking in
        if (R.sub_script && type == 3 && u16a(b, 30) == R.I.extra_sub && !m.extra_started) *R.sub_script = true;
        return next();
    }
    case 0x2A: case 0x2B: {   // SET, CALC
        const int f = u8a(b, 2);
        int32_t v = s32a(b, 4);
        if (op == 0x2B) v = calc(getp(R, k, sc, sn, f), v, u8a(b, 1));
        const int oldphase = m.cam.phase;
        const bool vis = setp(R, k, sc, sn, f, v);
        if (sc == 3 && sn < kVmSections) {
            const Sec& s = m.s[sn];
            const int32_t now = f == 0 ? (int32_t)s.flags : getp(R, k, sc, sn, f);   // field 0: the whole word written (it reads bit 0)
            emit(R, k, i, VmEvent::SECTION, vis, strfmt("k%d field %d = %d (%s)", sn, f, now, sec_text(s).c_str()), sn);
        } else if (sc == 5) {
            if (f == 10 && m.cam.phase != oldphase)
                emit(R, k, i, VmEvent::CAMERA, false, strfmt("camera phase %d", m.cam.phase));
            else if (f == 12 || f == 13)
                emit(R, k, i, VmEvent::CAMERA, true, strfmt("camera shake %d %d", m.cam.shake[0], m.cam.shake[1]));
            else
                emit(R, k, i, VmEvent::CAMERA, vis, strfmt("camera field %d = %d", f, v));
        } else if (sc == 2) {
            if (vis || f == 0) emit(R, k, i, VmEvent::ACTOR, vis, strfmt("%s field %d = %d", obj_name(2, sn).c_str(), f, v), sn);
        } else if (sc == 8) {
            emit(R, k, i, VmEvent::EFFECT, false, strfmt("gimmick %d field %d = %d", sn, f, v), sn);
        }
        return next();
    }
    case 0x2C: case 0x55: case 0x63: case 0x6A:
        emit(R, k, i, VmEvent::SOUND, false, op == 0x2C || op == 0x55 ? strfmt("sound %02X %02X %02X", u8a(b, 1), u8a(b, 2), u8a(b, 3))
                                                                       : strfmt("music %02X %02X %02X", u8a(b, 1), u8a(b, 2), u8a(b, 3)));
        return next();
    case 0x2D:
        emit(R, k, i, VmEvent::OTHER, false, strfmt("zone %d %s", u8a(b, 1), u8a(b, 2) ? "on" : "off"));
        return next();
    case 0x2E: {   // CAMERA_MOVE
        cam_mode(R, k, i, 2, 0);
        Cam& c = m.cam;
        c.tspd = s16a(b, 16);
        c.espd = s16a(b, 18);
        for (int q = 0; q < 3; q++) {
            c.dtgt[q] = s16a(b, 2 + q * 2);
            c.deye[q] = s16a(b, 8 + q * 2);
        }
        if (c.tspd == 0) for (int q = 0; q < 3; q++) c.tgt[q] = c.dtgt[q];
        if (c.espd == 0) for (int q = 0; q < 3; q++) c.eye[q] = c.deye[q];
        c.cut = c.tspd == 0 && c.espd == 0;
        m.cam_taken = true;
        take(R, k, i, "camera");
        emit(R, k, i, VmEvent::CAMERA, true, c.cut ? strfmt("camera cut: eye %d %d %d target %d %d %d", s16a(b, 8), s16a(b, 10), s16a(b, 12), s16a(b, 2), s16a(b, 4), s16a(b, 6))
                                                   : strfmt("camera glide (speed eye %d target %d): eye %d %d %d target %d %d %d", c.espd, c.tspd, s16a(b, 8), s16a(b, 10), s16a(b, 12), s16a(b, 2), s16a(b, 4), s16a(b, 6)));
        return next();
    }
    case 0x2F: {   // DESTROY
        const int cat = u8a(b, 1), num = u8a(b, 2);
        if (cat == 3 && num < kVmSections) {
            const bool was = (m.s[num].flags & 1) != 0;
            const bool drawn = (m.s[num].flags & 3) == 3;
            const uint32_t gp = m.s[num].gp;
            int pl[3];
            for (int q = 0; q < 3; q++) pl[q] = m.s[num].place[q];
            m.s[num] = Sec();
            if (was) { m.s[num].gone_gp = gp; m.s[num].gone_tick = m.tick; }
            if (was && k != 9 && sub_of(R, i) > 0) {   // (S102) an event's DESTROY (not a camera's shot, not the start's own code):
                m.dk_gp[num] = gp >= 0x100000u && gp + 12u < 0x200000u ? gp : 0u;   // the game's model, SLOT_GONE (s_ss_dkg)
                for (int q = 0; q < 3; q++) m.dk_pl[num][q] = pl[q];
            }
            if (was) emit(R, k, i, VmEvent::SECTION, drawn, strfmt("k%d DESTROY (%06X)", num, gp), num, gp, 0);
        } else if (cat == 2 && num < kVmActors) {
            if (num == 10) problem(R, strfmt("DESTROY of Regina at %s", where(R, i).c_str()));
            const bool was = (m.a[num].flags & 1) != 0;
            m.a[num] = Act();
            if (was) emit(R, k, i, VmEvent::ACTOR, true, strfmt("actor %d removed", num), num);
        } else if (cat == 8 && num < 10) {
            m.g[num] = Gim();
            emit(R, k, i, VmEvent::EFFECT, false, strfmt("gimmick %d removed", num), num);
        } else if (cat == 4) {
            emit(R, k, i, VmEvent::EFFECT, false, strfmt("object %d removed", num), num);
        }
        return next();
    }
    case 0x30: {   // CAMERA_MODE
        const int mode = u8a(b, 1), param = u8a(b, 2);
        emit(R, k, i, VmEvent::CAMERA, true, mode == 0 ? std::string("camera back to the room cameras") : strfmt("camera mode %d (%d)", mode, param));
        if (mode != 0) {
            m.cam_taken = true;
            take(R, k, i, "camera");
        }
        cam_mode(R, k, i, mode, param);
        if (k == 9 && (mode == 0 || mode == 9)) return 1;   // task 9 itself was replaced by the camera's sub
        return next();
    }
    case 0x31: case 0x33: {   // MOVE_BY, ROTATE_BY
        const int base = op == 0x31 ? 0 : 6;
        bool vis = false;
        if (sc == 3 && sn < kVmSections) {
            Sec& s = m.s[sn];
            int* v = op == 0x31 ? s.place : s.turn;
            for (int q = 0; q < 3; q++) v[q] = w16(v[q] + t.loc[base + q]);
            vis = (s.flags & 3) == 3;
            emit(R, k, i, VmEvent::SECTION, vis, strfmt("k%d %s %d %d %d -> %d %d %d", sn, op == 0x31 ? "MOVE_BY" : "ROTATE_BY", t.loc[base], t.loc[base + 1],
                                                         t.loc[base + 2], v[0], v[1], v[2]), sn);
        } else if (sc == 2 && sn < kVmActors) {
            Act& a = m.a[sn];
            for (int q = 0; q < 3; q++) {
                if (op == 0x31) a.pos[q] = w16((int)lround(a.pos[q]) + t.loc[q]);
                else a.rot[q] = w16(a.rot[q] + t.loc[6 + q]);
            }
            emit(R, k, i, VmEvent::ACTOR, (a.flags & 3) == 3, strfmt("%s %s", obj_name(2, sn).c_str(), op == 0x31 ? "MOVE_BY" : "ROTATE_BY"), sn);
        } else if (op == 0x31 && (sc == 4 || sc == 7)) {
            for (int q = 0; q < 3; q++) m.other[okey(sc, sn, sc == 7 ? q : 3 + q)] += t.loc[q];
        }
        return next();
    }
    case 0x32:
        for (int q = 0; q < 3; q++) t.loc[q] = (int16_t)(t.loc[q] + t.loc[3 + q]);
        return next();
    case 0x34:
        for (int q = 0; q < 3; q++) t.loc[6 + q] = (int16_t)(t.loc[6 + q] + t.loc[9 + q]);
        return next();
    case 0x35:
        emit(R, k, i, VmEvent::EFFECT, true, strfmt("fade %02X %02X %02X", u8a(b, 1), u8a(b, 2), u8a(b, 3)));
        return next();
    case 0x36: case 0x37: {   // PLACE, TURN
        const int f0 = op == 0x36 ? 3 : 6;
        bool vis = false;
        for (int q = 0; q < 3; q++) vis = setp(R, k, sc, sn, f0 + q, s16a(b, 2 + q * 2)) || vis;
        if (op == 0x36 && sc == 3 && sn >= 0 && sn < kVmSections) m.s[sn].placed_by = k == 9 ? 1 : 2;   // (S102) s_ss_pmv
        if (sc == 2 && sn < kVmActors) {
            Act& a = m.a[sn];
            if (op == 0x36) {
                a.moving = false;
                a.exact = true;
                if (a.play >= 2) { a.play = 0; a.mtick = m.tick; }   // (S37q) put there: a scripted walk ends
            }
            if (sn == 10 && op == 0x36) { m.regina_taken = true; scene_take(R, k, i, "regina"); }
        }
        if (sc == 2 || sc == 3)
            emit(R, k, i, sc == 3 ? VmEvent::SECTION : VmEvent::ACTOR, vis, strfmt("%s %s %d %d %d", obj_name(sc, sn).c_str(), op == 0x36 ? "PLACE" : "TURN",
                                                                                   s16a(b, 2), s16a(b, 4), s16a(b, 6)), sn);
        return next();
    }
    case 0x38:
        if (t.sp < 0) t.sp = 0;
        if (t.sp < kStack) t.stack[t.sp++] = getp(R, k, sc, sn, u8a(b, 1));
        return next();
    case 0x39:
        if (t.sp > 0) {
            const bool vis = setp(R, k, sc, sn, u8a(b, 1), t.stack[--t.sp]);
            if (vis) emit(R, k, i, sc == 3 ? VmEvent::SECTION : VmEvent::OTHER, true, strfmt("%s field %d restored", obj_name(sc, sn).c_str(), u8a(b, 1)), sn);
        }
        return next();
    case 0x3A: case 0x5A: {   // ACT, ROUTE (the number is an actor)
        if (sn < kVmActors) {
            Act& a = m.a[sn];
            a.held = true;
            a.route.clear();
            a.ri = 0;
            if (op == 0x3A) {
                a.amode = u8a(b, 2);
                a.aflag = u8a(b, 3);
                a.tgt[0] = s16a(b, 4); a.tgt[1] = s16a(b, 6); a.tgt[2] = s16a(b, 8);
                const bool human = sn == 10 || a.kind == 1;
                const int md = a.amode;
                const bool run = human ? (md == 2 || md == 9) : md == 2;
                const bool walk = human ? (md == 1 || md == 2 || md == 3 || md == 7 || md == 8 || md == 9 || md == 10 || md == 12 || md == 13 || md == 15)
                                        : (md == 1 || md == 2 || md == 3);
                a.speed = run ? 130 : 54;
                a.moving = walk;
                if (human && (md == 6 || md == 14)) {   // turn to face the point
                    a.rot[1] = ((int)lround(atan2(a.tgt[0] - a.pos[0], a.tgt[2] - a.pos[2]) * 4096.0 / (2.0 * kPi))) & 4095;
                    a.exact = false;
                }
                if (md == 5 && human) a.moving = false;
                a.pend = !(md == 5 && human);   // mode 5 of Regina / a human does not set the done flag (g4_31_3C.md)
                // (S37q) what the view's model plays: Regina and a person walk, run or step back while a mode moves them, else
                // stand (0, 12 and 14 keep their motion); another kind walks or runs while it moves
                const int was = a.play;
                if (human) {
                    if (md != 0 && md != 12 && md != 14) a.play = !a.moving ? 0 : run ? 3 : (md == 3 || md == 13) ? 4 : 2;
                } else if (a.moving) a.play = md == 2 ? 3 : 2;
                if (a.play != was) a.mtick = m.tick;
            } else {
                a.amode = u8a(b, 1);
                a.aflag = u8a(b, 2);
                const int n = u8a(b, 3);
                for (int q = 0; q < n && 4 + q * 8 + 6 <= (int)b.size(); q++) a.route.push_back({s16a(b, 4 + q * 8), s16a(b, 6 + q * 8), s16a(b, 8 + q * 8)});
                a.speed = 54;
                a.moving = !a.route.empty();
                if (a.moving) for (int q = 0; q < 3; q++) a.tgt[q] = a.route[0][q];
                a.pend = true;
                if (a.moving && a.play != 2) { a.play = 2; a.mtick = m.tick; }   // (S37q) walking the route
            }
            a.pend_from = m.tick;
            a.pend_walk = a.moving;   // (S120)
            if (sn == 10) { m.regina_taken = true; take(R, k, i, "regina"); }
            emit(R, k, i, VmEvent::ACTOR, (a.flags & 3) == 3, op == 0x3A ? strfmt("%s act mode %d to %d %d %d, done flag 3/%d", obj_name(2, sn).c_str(), a.amode, (int)a.tgt[0], (int)a.tgt[1], (int)a.tgt[2], a.aflag)
                                                                         : strfmt("%s route of %d points, done flag 3/%d", obj_name(2, sn).c_str(), (int)a.route.size(), a.aflag), sn);
        }
        return next();
    }
    case 0x3B: {   // RELEASE
        if (sn < kVmActors) {
            Act& a = m.a[sn];
            a.held = false;
            a.moving = false;
            a.pend = false;   // routine 1 again: the scripted move will not end and raise its done flag
            if (a.play != 0) { a.play = 0; a.mtick = m.tick; }   // (S37q) the view's model: standing
            if (sn == 10) {
                a.flags |= 2;
                m.regina_taken = false;
            }
            emit(R, k, i, VmEvent::ACTOR, false, strfmt("%s back to %s", obj_name(2, sn).c_str(), sn == 10 ? "the player" : "its AI"), sn);
        }
        return next();
    }
    case 0x3C: {   // SETSORT
        const int slot = u8a(b, 1);
        if (slot < kVmSections) {
            Sec& s = m.s[slot];
            const bool drawn = (s.flags & 3) == 3 && s.mode < 4;
            s.mode = u8a(b, 2);
            s.order = u16a(b, 4);
            const bool now = (s.flags & 3) == 3 && s.mode < 4;
            if (now != drawn) s.cam = k == 9;   // (S55)
            emit(R, k, i, VmEvent::SECTION, drawn != now, strfmt("k%d SETSORT mode %d order %d%s", slot, s.mode, s.order, s.mode >= 4 ? " (not drawn)" : ""), slot);
        }
        return next();
    }
    case 0x3D:
        if (sn < kVmActors) emit(R, k, i, VmEvent::ACTOR, false, strfmt("%s head / look %02X %02X %02X", obj_name(2, sn).c_str(), u8a(b, 1), u8a(b, 2), u8a(b, 3)), sn);
        return next();
    case 0x3E: {
        set_flag(R, 2001, true);
        int at = -1;
        const int base = std::max(1, R.I.opt.ext_wait), own = flag(m, 1007) ? -1 : own_wait_message(R, k, i + 1, &at);
        m.voice_until = m.tick + std::max(base, own + 1);
        m.voice_from = m.tick;
        m.voice_own = own + 1 > base ? at : -1;
        m.voice_held = -1;   // (S120)
        emit(R, k, i, VmEvent::SOUND, false, strfmt("voice %d%s", u16a(b, 2),
                                                    m.voice_own >= 0 ? strfmt(" (plays until the task waits for it %s)", where(R, at).c_str()).c_str() : ""));
        return next();
    }
    case 0x42:
        emit(R, k, i, VmEvent::EFFECT, true, strfmt("effect object %d type %d", u8a(b, 1), u8a(b, 2)), u8a(b, 1));
        return next();
    case 0x43: case 0x44: case 0x45: case 0x46: {
        const int base = (op - 0x43) * 3;
        for (int q = 0; q < 3; q++) t.loc[base + q] = (int16_t)s16a(b, 2 + q * 2);
        return next();
    }
    case 0x48: {   // SHOW
        const int cat = u8a(b, 1), num = u8a(b, 2), v = u8a(b, 3);
        if (cat == 3 && num < kVmSections) {
            Sec& s = m.s[num];
            if (s.flags & 1) {
                const bool drawn = (s.flags & 3) == 3 && s.mode < 4;
                s.flags = v == 1 ? 3u : 1u;
                s.cam = k == 9;   // (S55) a camera's shot (task 9) or an event's own
                const bool now = (s.flags & 3) == 3 && s.mode < 4;
                emit(R, k, i, VmEvent::SECTION, drawn != now, strfmt("k%d %s (%06X)", num, v == 1 ? "SHOW" : "HIDE", s.gp), num);
            }
        } else if (cat == 2 && num < kVmActors) {
            Act& a = m.a[num];
            if (a.flags & 1) {
                const bool was = (a.flags & 2) != 0;
                a.flags = v == 1 ? 3u : 1u;
                emit(R, k, i, VmEvent::ACTOR, was != (v == 1), strfmt("%s %s", obj_name(2, num).c_str(), v == 1 ? "shown" : "hidden"), num);
            }
        } else if (cat == 4) {
            emit(R, k, i, VmEvent::EFFECT, true, strfmt("object %d %s", num, v == 1 ? "shown" : "hidden"), num);
        }
        return next();
    }
    case 0x4B: {   // CAMERA_ORBIT
        cam_mode(R, k, i, 4, 0);
        Cam& c = m.cam;
        c.ofr = u16a(b, 4);
        c.ostep[0] = s16a(b, 6);
        c.ostep[1] = s16a(b, 8);
        c.ostep[2] = s16a(b, 10);
        c.orbit = true;
        c.odone = false;
        orbit_start(c);
        m.cam_taken = true;
        take(R, k, i, "camera");
        emit(R, k, i, VmEvent::CAMERA, true, strfmt("camera orbit %d ticks: pitch %d yaw %d distance %d per tick", c.ofr, c.ostep[0], c.ostep[1], c.ostep[2]));
        return next();
    }
    case 0x4C: {   // CAMERA_MOVE (fly)
        cam_mode(R, k, i, 2, 0);
        Cam& c = m.cam;
        c.tspd = s16a(b, 8); c.tacc = s16a(b, 10); c.tturn = s16a(b, 14);
        c.espd = s16a(b, 24); c.eacc = s16a(b, 26); c.eturn = s16a(b, 30);
        for (int q = 0; q < 3; q++) {
            c.dtgt[q] = s16a(b, 2 + q * 2);
            c.deye[q] = s16a(b, 18 + q * 2);
        }
        if (c.tspd == 0) for (int q = 0; q < 3; q++) c.tgt[q] = c.dtgt[q];
        if (c.espd == 0) for (int q = 0; q < 3; q++) c.eye[q] = c.deye[q];
        c.cut = c.tspd == 0 && c.espd == 0;
        m.cam_taken = true;
        take(R, k, i, "camera");
        emit(R, k, i, VmEvent::CAMERA, true, c.cut ? strfmt("camera cut: eye %d %d %d target %d %d %d", s16a(b, 18), s16a(b, 20), s16a(b, 22), s16a(b, 2), s16a(b, 4), s16a(b, 6))
                                                   : strfmt("camera fly (speed eye %d target %d%s): eye %d %d %d target %d %d %d", c.espd, c.tspd, (c.eturn || c.tturn) ? ", curved" : "",
                                                            s16a(b, 18), s16a(b, 20), s16a(b, 22), s16a(b, 2), s16a(b, 4), s16a(b, 6)));
        return next();
    }
    case 0x4D: {
        Cam& c = m.cam;
        const int w = u8a(b, 1);
        if (w & 1) c.tspd = s16a(b, 2);
        if (w & 2) c.tacc = s16a(b, 4);
        if (w & 4) c.espd = s16a(b, 2);
        if (w & 8) c.eacc = s16a(b, 4);
        emit(R, k, i, VmEvent::CAMERA, false, strfmt("camera speeds (%X): %d / %d", w, s16a(b, 2), s16a(b, 4)));
        return next();
    }
    case 0x51: {   // PROP_OP_PROP
        const int f = u8a(b, 2);
        const int32_t v = calc(getp(R, k, sc, sn, f), getp(R, k, u8a(b, 3), u8a(b, 4), u8a(b, 5)), u8a(b, 1));
        const bool vis = setp(R, k, sc, sn, f, v);
        if (sc == 3) emit(R, k, i, VmEvent::SECTION, vis, strfmt("k%d field %d = %d", sn, f, v), sn);
        return next();
    }
    case 0x52:
        ask(R, 11000 + u8a(b, 1));   // (S101)
        t.cond = flag(m, 11000 + u8a(b, 1)) ? 0x02 : 0x40;
        return next();
    case 0x54: {   // ATTACH
        const int pc = u8a(b, 1), pn = u8a(b, 2);
        if (sc == 3 && sn < kVmSections && (pc == 2 || pc == 3 || pc == 4)) {
            m.s[sn].pcat = pc;
            m.s[sn].pnum = pn;
            emit(R, k, i, VmEvent::SECTION, (m.s[sn].flags & 3) == 3, strfmt("k%d ATTACH to %s", sn, obj_name(pc, pn).c_str()), sn);
        }
        return next();
    }
    case 0x58: {   // GIMMICK
        int slot = u8a(b, 1);
        if (slot == 0xFF) {
            slot = -1;
            for (int q = 9; q >= 0; q--)
                if (!m.g[q].on) { slot = q; break; }
        }
        if (slot >= 0 && slot < 10) {
            Gim g;
            g.on = true;
            g.type = u8a(b, 2);
            g.param = u8a(b, 3);
            for (int q = 0; q < 4; q++) g.p[q] = u8a(b, 4 + q);
            g.from = m.tick;
            m.g[slot] = g;
            std::string what;
            if (g.type == 2) what = strfmt(": k%d spins about Y by 64 per tick (not while flag 2/2)", g.p[0]);
            else if (g.type == 4) what = strfmt(": laser fence k%d / k%d blink every tick while flag 0/%d is clear", g.p[0], g.p[0] + 1, g.p[1]);
            else what = " (stage code: not run by the studio)";
            emit(R, k, i, VmEvent::EFFECT, g.type == 2 || g.type == 4, strfmt("gimmick %d type %d%s", slot, g.type, what.c_str()), slot);
        }
        return next();
    }
    case 0x59: case 0x5B: {   // ROSTER_DINO, FOLLOWER: the game decides whether it comes
        const int slot = u8a(b, 1);
        if (op == 0x5B && i == R.I.door_atom && m.door_t0 != -2 && slot < kVmActors) return door_step(R, k, i, b) ? next() : 1;   // (S122)
        if (slot < kVmActors && !(op == 0x5B && (m.a[slot].flags & 1))) {
            Act a;
            a.flags = 3;
            a.kind = u8a(b, 2);
            a.variant = u8a(b, 3);
            a.exact = false;
            if (op == 0x5B) { a.pos[0] = s16a(b, 4); a.pos[1] = s16a(b, 6); a.pos[2] = s16a(b, 8); a.rot[1] = s16a(b, 10); }
            a.model = (uint32_t)s32a(b, op == 0x59 ? 4 : 12);   // (S37q) the view's model and motion list
            a.mlist = (uint32_t)s32a(b, op == 0x59 ? 8 : 16);
            a.mtick = m.tick;
            m.a[slot] = a;
            emit(R, k, i, VmEvent::ACTOR, true, op == 0x59 ? strfmt("~actor %d kind %d from the stage roster (place: the game's)", slot, a.kind)
                                                           : strfmt("~actor %d kind %d follows Regina in at %d %d %d (if it was following)", slot, a.kind, s16a(b, 4), s16a(b, 6), s16a(b, 8)), slot);
        }
        return next();
    }
    case 0x5C:
        t.cond = 0x40;   // live roster dinosaurs in a room: the game's state (the studio says no)
        return next();
    case 0x49:
        t.cond = 0x40;
        return next();
    case 0x6D: {   // CAMERA_SAVE
        if (u8a(b, 1) == 1) {
            m.saved = m.cam;
            m.has_saved = true;
            emit(R, k, i, VmEvent::CAMERA, false, "camera saved");
        } else {
            if (m.has_saved) m.cam = m.saved;
            m.cam.cut = true;
            m.cam_taken = m.cam.scripted;
            emit(R, k, i, VmEvent::CAMERA, true, "camera restored");
        }
        return next();
    }
    case 0x3F: case 0x41: case 0x6C:
        emit(R, k, i, VmEvent::OTHER, false, strfmt("collision %02X %02X %02X %02X", op, u8a(b, 1), u8a(b, 2), u8a(b, 3)));
        return next();
    default:
        if (op >= 0x72) {
            problem(R, strfmt("unknown opcode %02X at %s (task %d): ended", op, where(R, i).c_str(), k));
            m.t[k] = Task();
            return 1;
        }
        return next();   // 0x40 0x47 0x4A 0x4E..0x50 0x53 0x56 0x57 0x5D..0x6F: nothing the studio draws
    }
}

void run_task(Run& R, int k) {
    if (R.nest >= kNest) return;
    R.nest++;
    int n = 0;
    for (;;) {
        if (n++ >= kCmdCap) {
            problem(R, strfmt("task %d (sub %d) ran %d commands in one tick at %s: the studio made it yield", k, R.m.t[k].sub, kCmdCap, where(R, R.m.t[k].pc).c_str()));
            break;
        }
        if (exec(R, k)) break;
    }
    R.nest--;
}

void run_slot(Run& R, int k) {
    Task& t = R.m.t[k];
    if (t.state == 2) {
        t.wait = (uint16_t)(t.wait - 1);
        if (t.wait != 0) return;
        t.state = 1;
    }
    if (t.state != 1) return;
    run_task(R, k);
}

void actors_step(Run& R) {
    for (int n = 0; n < kVmActors; n++) {
        Act& a = R.m.a[n];
        if (!a.moving) continue;
        const double dx = a.tgt[0] - a.pos[0], dz = a.tgt[2] - a.pos[2];
        const double d = sqrt(dx * dx + dz * dz);
        a.exact = false;
        if (d <= a.speed) {
            a.pos[0] = a.tgt[0];
            a.pos[2] = a.tgt[2];
            a.pos[1] = a.tgt[1];
            if (!a.route.empty() && a.ri + 1 < a.route.size()) {
                a.ri++;
                for (int q = 0; q < 3; q++) a.tgt[q] = a.route[a.ri][q];
            } else {
                a.moving = false;
                if (a.play >= 2) { a.play = 0; a.mtick = R.m.tick; }   // (S37q) arrived: standing (mode 12 keeps its own motion)
            }
            continue;
        }
        a.pos[0] += dx / d * a.speed;
        a.pos[2] += dz / d * a.speed;
        a.rot[1] = ((int)lround(atan2(dx, dz) * 4096.0 / (2.0 * kPi))) & 4095;
    }
    // 10.12.2026 (S120): a scripted move's end raises its done flag in the game's actor update, after the task runner (the dev,
    // ST60B: func_80053D30 / func_8005451C set 3/17 or 3/16 between the two clears of func_8004A554) - whether a task waits on it
    // or not: a walk when the actor arrives, any other mode ext_wait ticks after it began (its time is not modelled). A flag of
    // bits 16..31 then reaches the next tick's tasks once, one of bits 0..15 none (zeroed before the camera, as in the game)
    Mach& m = R.m;
    for (int n = 0; n < kVmActors; n++) {
        Act& a = m.a[n];
        if (!a.pend || a.moving || a.aflag < 0) continue;
        if (!a.pend_walk && m.tick < a.pend_from + std::max(1, R.I.opt.ext_wait)) continue;
        const int key = 3000 + a.aflag;
        a.pend = false;
        m.flags[key] = true;
        m.estimated = true;
        m.raise.erase(key);
        m.raise_from.erase(key);
        emit(R, -1, -1, VmEvent::WAIT, false, strfmt("flag 3/%d raised by the game's code: %s's move ends (estimated: %s, %d ticks)", a.aflag,
                                                     obj_name(2, n).c_str(), a.pend_walk ? "it arrives" : "ext_wait", m.tick - a.pend_from));
    }
}

void gimmicks(Run& R) {
    Mach& m = R.m;
    for (int q = 0; q < 10; q++) {
        Gim& g = m.g[q];
        if (!g.on) continue;
        if (g.type == 2) {
            const int k = g.p[0];
            if (k < kVmSections && !flag(m, 2002) && (m.s[k].flags & 1)) {
                m.s[k].turn[1] = w16(m.s[k].turn[1] + 0x40);
                if ((m.s[k].flags & 3) == 3) R.vis = R.ev ? true : R.vis;
            }
        } else if (g.type == 4) {
            const int k = g.p[0];
            const bool off = flag(m, g.p[1]);
            for (int j = 0; j < 2; j++) {
                if (k + j >= kVmSections || !(m.s[k + j].flags & 1)) continue;
                const bool show = !off && ((m.tick - g.from) & 1) == j;
                m.s[k + j].flags = show ? 3u : 1u;
            }
        }
    }
}

void externals(Run& R) {
    Mach& m = R.m;
    const int T = m.tick;
    for (auto& kv : R.I.opt.raise_at)
        if (kv.second == T && !flag(m, kv.first)) {
            m.flags[kv.first] = true;
            m.raise.erase(kv.first);
            m.raise_from.erase(kv.first);
            moves_done(m, kv.first);
            emit(R, -1, -1, VmEvent::WAIT, false, strfmt("flag %d/%d raised by the game's code (raise_at)", kv.first / 1000, kv.first % 1000));
        }
    for (auto it = m.raise.begin(); it != m.raise.end();) {
        if (it->second > T) { ++it; continue; }
        const int key = it->first;
        // not raised when it is set already, when no task stands on it any more (its waiter ended, was killed or replaced,
        // or waits on another flag now) or when it is no longer the game's (the move that would raise it was given back)
        if (flag(m, key) || !waited(m, key) || !is_ext(R, key)) {
            m.raise_from.erase(key);
            m.raise_held.erase(key);
            it = m.raise.erase(it);
            continue;
        }
        int hold = T, by = -1;   // (S120) an estimate: not before the signals its waiter gives next find their tasks
        for (int q = 0; q < kVmTasks; q++)
            if (m.t[q].state == 1 && m.t[q].wkey == key) {
                int w = -1;
                const int h = sync_hold(R, q, &w);
                if (h > hold) { hold = h; by = w; }
            }
        if (hold > T) {
            it->second = hold;
            m.raise_held[key] = by;
            ++it;
            continue;
        }
        m.flags[key] = true;
        m.estimated = true;
        moves_done(m, key);
        const int from = m.raise_from.count(key) ? m.raise_from[key] : T;
        const auto hd = m.raise_held.find(key);
        emit(R, -1, -1, VmEvent::WAIT, false, strfmt("flag %d/%d raised by the game's code (estimated: after %d ticks, ext_wait%s)", key / 1000, key % 1000, T - from,
                                                     hd != m.raise_held.end() ? strfmt("; held until task %d stands at its wait", hd->second).c_str() : ""));
        m.raise_from.erase(key);
        m.raise_held.erase(key);
        it = m.raise.erase(it);
    }
    // (S120) a message the player closes and a voice are estimates too: held so that the signals the tasks waiting for them (0x12)
    // give next find their tasks (a timed message closes when its text has run, held by nothing)
    auto line_hold = [&](int* by) {
        int hold = T;
        for (int q = 0; q < kVmTasks; q++) {
            const Task& w = m.t[q];
            if (w.state != 1 || w.pc < 0 || w.pc >= (int)R.I.atoms.size() || R.I.atoms[w.pc].kind != ScriptAtom::OP || R.I.atoms[w.pc].b.empty() ||
                R.I.atoms[w.pc].b[0] != 0x12)
                continue;
            int who = -1;
            const int h = sync_hold(R, q, &who);
            if (h > hold) { hold = h; *by = who; }
        }
        return hold;
    };
    if (m.msg_until >= 0 && m.msg_until <= T && !m.msg_timed && (m.voice_until < 0 || m.voice_until <= T)) {
        int by = -1;
        const int hold = line_hold(&by);
        if (hold > T) { m.msg_until = hold; m.msg_held = by; }
    }
    if (m.msg_until >= 0 && m.msg_until <= T) {
        m.flags[2000] = false;
        for (int q = 0; q < 16; q++)
            if ((m.lock_added >> q) & 1) m.flags[1000 + q] = false;
        m.lock_added = 0;
        m.msg_until = -1;
        if (!m.msg_timed) m.estimated = true;
        const std::string held = m.msg_held >= 0 ? strfmt("; held until task %d stands at its wait", m.msg_held) : "";
        emit(R, -1, -1, VmEvent::TEXT, true, m.msg_timed ? strfmt("the message closes by itself (its text ran %d ticks, flag 2/12 at TEXT)", T - m.msg_from)
             : m.msg_own >= 0
             ? strfmt("the message closes (estimated: after %d ticks, a tick after its task waits for it %s%s)", T - m.msg_from, where(R, m.msg_own).c_str(), held.c_str())
             : strfmt("the message closes (estimated: after %d ticks, ext_wait%s)", T - m.msg_from, held.c_str()));
        m.msg_timed = false;
        m.msg_held = -1;
        m.msg_own = -1;
        if (m.msg_answers > 0) {
            // 21.11.2026 (S84, the player in ST30B: "the cutscene where Regina stands at the levers is not there" - sub 16 goes on
            // to it only with yes to "There's a switch. Will you press it?"): the game sets flag 2/(4 + the answer) (ST30B: yes -
            // 2/4; "Left Center Right Cancel": cancel - 2/7). The studio answers the first (yes: what the script goes on with) and,
            // when the same question comes again, the last (no, cancel: out of a loop that asks again)
            const int n = m.msg_answers, again = m.asked[m.msg_ask]++, pick = again ? n - 1 : 0;
            for (int q = 0; q < 5; q++) m.flags[2004 + q] = false;
            m.flags[2004 + pick] = true;
            emit(R, -1, -1, VmEvent::TEXT, true, strfmt("the player answers %d of %d (flag 2/%d): the studio's pick - %s", pick + 1, n, 4 + pick,
                                                        again ? "the last, the same question again" : "the first"));
        }
        m.msg_answers = 0;
        m.msg_ask = -1;
    }
    if (m.voice_until >= 0 && m.voice_until <= T && m.msg_until < 0) {   // (S120) its end lets its waiters go: held as a message
        int by = -1;
        const int hold = line_hold(&by);
        if (hold > T) { m.voice_until = hold; m.voice_held = by; }
    }
    if (m.voice_until >= 0 && m.voice_until <= T) {
        m.flags[2001] = false;
        m.voice_until = -1;
        m.estimated = true;
        const std::string held = m.voice_held >= 0 ? strfmt("; held until task %d stands at its wait", m.voice_held) : "";
        emit(R, -1, -1, VmEvent::SOUND, false, m.voice_own >= 0
             ? strfmt("the voice ends (estimated: after %d ticks, a tick after its task waits for it %s%s)", T - m.voice_from, where(R, m.voice_own).c_str(), held.c_str())
             : strfmt("the voice ends (estimated: after %d ticks, ext_wait%s)", T - m.voice_from, held.c_str()));
        m.voice_own = -1;
        m.voice_held = -1;
    }
}

int extra_slot(const Run& R) {
    int slot = R.I.extra_slot;
    if (slot < 0 || slot >= kVmTasks) {
        slot = 8;
        for (int q = 1; q < 9; q++)
            if (R.m.t[q].state == 0) { slot = q; break; }
    }
    return slot;
}

// why the studio may not start start_sub in `slot` now ("" - it may): a task that runs a scene is not replaced while the
// scene lasts, and a zone's sub does not start while a scene holds Regina (she cannot walk into the zone)
std::string extra_hold(const Run& R, int slot) {
    const Mach& m = R.m;
    const Task& t = m.t[slot];
    if (t.state && t.scene && scene_on(m)) return strfmt("task %d (sub %d) runs a scene", slot, t.sub);
    if (R.I.extra_zone && (flag(m, 1002) || flag(m, 2002)))
        return strfmt("a scene holds Regina (%s): the zone that starts it cannot fire", flag(m, 1002) ? "hands off" : "letterbox");
    return "";
}

void extra_start(Run& R) {
    Mach& m = R.m;
    const int sub = R.I.extra_sub;
    for (int q = 0; q < kVmTasks; q++)   // (S101) or went on as another sub (a RESTART at once: ST10D sub 22 as 23)
        if (m.t[q].state && (m.t[q].sub == sub || m.t[q].began == sub)) {
            emit(R, -1, -1, VmEvent::TASK, false, m.t[q].sub == sub ? strfmt("sub %d already runs in task %d (the script started it)", sub, q)
                                                                    : strfmt("sub %d already ran in task %d (the script started it; it goes on as sub %d)", sub, q, m.t[q].sub), q);
            if (R.sub_script) *R.sub_script = true;   // (S101)
            m.extra_started = true;
            m.extra_wait = -1;
            m.sub_tick = m.t[q].from;
            m.sub_task = q;
            return;
        }
    const int slot = extra_slot(R);
    const std::string why = extra_hold(R, slot);
    const bool force = !why.empty() && R.I.force_at.count(m.tick) != 0;
    if (!why.empty() && !force) {
        if (m.extra_wait < 0) {
            m.extra_wait = m.tick;
            emit(R, -1, -1, VmEvent::TASK, false, strfmt("the studio waits to start sub %d in task %d: %s", sub, slot, why.c_str()), slot);
        }
        return;
    }
    if (force)
        problem(R, strfmt("sub %d: the studio started it at tick %d in task %d although %s (it waited from tick %d; nothing else changed)",
                          sub, m.tick, slot, why.c_str(), m.extra_wait));
    const Task& o = m.t[slot];
    std::string txt = strfmt("the studio starts sub %d in task %d", sub, slot);
    if (o.state) txt += strfmt(" (replaces sub %d, in it since tick %d)", o.sub, o.from);
    if (m.extra_wait >= 0) txt += strfmt(" (it waited from tick %d%s)", m.extra_wait, force ? ": started anyway, nothing else changed" : "");
    m.extra_started = true;
    m.extra_wait = -1;
    if (start_task(R, slot, sub, -1)) {
        m.t[slot].extra = true;
        m.extra_tick = m.tick;
        m.sub_tick = m.tick;
        m.sub_task = slot;
        emit(R, -1, -1, VmEvent::TASK, false, txt, slot);
    }
}

// (S102) one turn as the game's md_find sees it (its matrices within 0.01: about 6 of 4096 an axis)
bool turn_same(const int* a, const int* b) {
    for (int q = 0; q < 3; q++) {
        int d = ((a[q] - b[q]) % 4096 + 4096) % 4096;
        if (d > 2048) d = 4096 - d;
        if (d > 6) return false;
    }
    return true;
}

bool near3(const int* a, const int* b, int d) {
    for (int q = 0; q < 3; q++)
        if (a[q] - b[q] > d || b[q] - a[q] > d) return false;
    return true;
}

bool same3(const int* a, const int* b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }

// 03.12.2026 (S102): the game's room model after a tick, one walk a tick (pt_renderer.c md_prewalk with md_steady_on; VmSection::
// taken, ::built, ::let). The third round's findings: the model takes a slot's place from the table only for a group not in the
// room build ("added" and md_whole_load skip md_has_ident), drops a table place of a group the build takes in (ident = 3), and when
// the build changes (a flag it reads, the zone phase: rp_statesig) takes the whole room's table again - a slot some shot shows
// with its group, whatever stands shown now (md_whole_load: ST600's 113650 once 0/211 puts it out of the build). built follows
// the build at each tick's flags; the build's group a camera's walk no longer shows leaves its place at once (ident = 2) and the
// slot gets a table place only as above (ST600's 122DA8 once 0/208 hides slot 13 in every shot: added if the game still shows it
// two walks, else the script's). The fourth round's: the model keeps the places it let go (md_find finds them, md_whole_load
// does not take them again) and brings them back as the game does - a place of the whole room when its slot holds it on its
// place again, shown or not (md_whole_watch), one added when a slot shows it there ("back on its place"); a place the game blinks
// (shown and hidden four times within 240 walks under one camera record) it lets go for the rest of the run, one the game turns
// at its place for good (md_turned: no place at the new turn either); MOVED, MOVED_ANY, SLOT_TAKEN and SLOT_GONE as the game's
// (a camera's shot - task 9 - for its shot routines), two versions of one place added (isnew) as the game's. The fifth round's:
// the game's model has only the groups md_group_ok lets in (Impl::mok) - his bake's Always or Force with no Never, 3 to 8000
// polygons (an indicator, a switch or a lamp, the game leaves to the script), never one the script hangs on a section; any other
// group the walk skips whole (no place, no md_turned, no "added" count), md_whole_load does not take and the build does not hold
void model_tick(Run& R) {
    Mach& m = R.m;
    const std::shared_ptr<const RoomShotSeen> M = model_at(R.I, m.flags);
    const uint64_t msig = M ? (room_shot_sig(*M) ^ ((uint64_t)(uint32_t)(m.cam.phase + 2) * 0x9E3779B97F4A7C15ull)) | 1u : 0u;
    const bool anew = M && msig != m.mk_sig;   // the room built anew: the first tick, a flag the build reads, the phase
    m.mk_sig = msig;
    const int W = m.tick;
    const bool cam_same = m.mcam_ok && m.cam.rec == m.mcam;
    auto own = [](const Sec& s) { return (s.flags & 1) != 0 && (int8_t)s.type == 0 && s.pcat == 0; };
    auto ok = [&](uint32_t gp) { return R.I.mok.count(gp) > 0; };   // md_group_ok
    auto built = [&](uint32_t gp) { return M && room_shot_built(*M, gp); };
    auto find = [&](uint32_t gp, const int* pl, const int* rt) {
        for (size_t i = 0; i < m.mp.size(); i++)
            if (m.mp[i].gp == gp && near3(m.mp[i].pl, pl, 2) && turn_same(m.mp[i].rt, rt)) return (int)i;
        return -1;
    };
    auto add = [&](uint32_t gp, const int* pl, const int* rt) -> MPlace* {   // the pointer lives until the next add
        if (m.mp.size() >= kModelPlaces) return nullptr;
        m.mp.emplace_back();
        MPlace& P = m.mp.back();
        P.gp = gp;
        for (int q = 0; q < 3; q++) {
            P.pl[q] = pl[q];
            P.rt[q] = rt[q];
        }
        return &P;
    };
    if (anew) {
        // a table place of a group the build takes in leaves the model (ident = 3); the whole room's table (md_whole_load)
        m.mp.erase(std::remove_if(m.mp.begin(), m.mp.end(), [&](const MPlace& P) { return built(P.gp); }), m.mp.end());
        for (int k = 0; k < kVmSections; k++) {
            const Sec& s = m.s[k];
            if (!own(s) || !ok(s.gp) || built(s.gp) || !room_shot_whole(*M, k, s.gp) || find(s.gp, s.place, s.turn) >= 0) continue;
            bool at = false;   // the same place with another turn (M4c)
            for (const MPlace& P : m.mp) at = at || (P.gp == s.gp && near3(P.pl, s.place, 2));
            if (at) continue;
            MPlace* P = add(s.gp, s.place, s.turn);
            if (!P) break;
            P->whole = true;
            P->wk = k;
        }
    }
    // the walk: the place each shown slot of the room's own shows; a new place where a slot shows its group two ticks in a row
    for (MPlace& P : m.mp) P.bound = -1;
    for (int k = 0; k < kVmSections; k++) {
        const Sec& s = m.s[k];
        if ((s.flags & 3) != 3 || !own(s) || !ok(s.gp)) continue;
        const int i = find(s.gp, s.place, s.turn);
        if (i >= 0) {
            if (m.mp[i].bound < 0) m.mp[i].bound = k;
        } else {
            bool turned = false;   // md_turned: a place of its group here with another turn - the game turns it, no new place
            for (MPlace& P : m.mp)
                if (P.gp == s.gp && near3(P.pl, s.place, 2)) {
                    turned = true;
                    P.dead = 3;
                }
            if (!turned && !built(s.gp) && m.mcg[k] == s.gp && m.mcw[k] == W - 1 && same3(m.mcpl[k], s.place) && same3(m.mcrt[k], s.turn))
                if (MPlace* P = add(s.gp, s.place, s.turn)) {   // "added"
                    P->isnew = true;
                    P->bound = k;
                }
        }
        m.mcg[k] = s.gp;
        m.mcw[k] = W;
        for (int q = 0; q < 3; q++) {
            m.mcpl[k][q] = s.place[q];
            m.mcrt[k][q] = s.turn[q];
        }
    }
    // each place after the walk
    for (MPlace& P : m.mp) {
        if (P.dead == 2 && P.bound >= 0) P.dead = 0;   // back on its place
        if (!P.dead && P.bound < 0 && P.lk >= 0 && P.lk < kVmSections) {
            const Sec& q = m.s[P.lk];
            const bool alive = (q.flags & 1) != 0, away = !near3(q.place, P.pl, 2);
            const bool shot = q.made_by == 1 || q.placed_by == 1;   // ss_slot_by_shot, ss_slot_placed_by_shot
            if (alive && q.gp == P.gp && away && P.lk_w == W - 1 && cam_same) P.dead = 2;   // the game moved it away
            else if (alive && q.gp == P.gp && away && !P.whole && !shot) P.dead = 2;      // MOVED_ANY
            else if (alive && q.gp != P.gp && q.gp >= 0x100000u && q.gp + 12u < 0x200000u && away && !P.whole && !shot)
                P.dead = 2;   // SLOT_TAKEN: an event took its slot for another thing
        }
        if (!P.dead && P.bound < 0 && !P.whole)   // SLOT_GONE: an event destroyed a slot of it, and no slot of those holds it again
            for (int kd = 0; kd < kVmSections; kd++) {
                if (m.dk_gp[kd] != P.gp || !near3(m.dk_pl[kd], P.pl, 2)) continue;
                if ((m.s[kd].flags & 1) && m.s[kd].gp == P.gp) continue;
                P.dead = 2;
                break;
            }
        if (P.whole && P.wk >= 0 && P.wk < kVmSections && P.bound < 0 && P.dead != 1 && P.dead != 3 && (m.s[P.wk].flags & 1)) {
            const Sec& q = m.s[P.wk];   // md_whole_watch: its slot (an empty one - the story's)
            if (q.gp != P.gp) {
                if (q.made_by != 1 && !P.dead) P.dead = 4;   // the script swapped it (a camera's shot's set: it stays)
            } else if (!near3(q.place, P.pl, 2)) {
                if (!P.dead) P.dead = 2;
            } else if (!same3(q.turn, P.rt)) {
                if (!P.dead) P.dead = 3;
            } else if (P.dead == 2 || P.dead == 4) P.dead = 0;   // its slot holds it on its place again
        }
        const int vis = P.bound >= 0 ? 1 : 0;   // the game blinks it
        if (P.vis_last >= 0 && vis != P.vis_last && cam_same) {
            P.tog[P.tog_n & 3] = W;
            P.tog_n++;
            if (P.tog_n >= 4 && W - P.tog[P.tog_n & 3] <= kBlinkTicks && P.dead != 1) P.dead = 1;
        }
        P.vis_last = vis;
    }
    for (size_t i = 0; i < m.mp.size(); i++) {   // added where another group's place stands, not shown now: two versions
        MPlace& P = m.mp[i];
        if (!P.isnew) continue;
        for (size_t j = 0; j < m.mp.size(); j++) {
            MPlace& Q = m.mp[j];
            if (j == i || Q.dead || Q.gp == P.gp || Q.bound >= 0 || !near3(Q.pl, P.pl, 8)) continue;
            P.ver = Q.ver = true;
        }
        P.isnew = false;
    }
    for (size_t i = 0; i < m.mp.size(); i++) {   // shown together with the other one: not versions
        MPlace& P = m.mp[i];
        if (!P.ver || P.bound < 0) continue;
        for (size_t j = 0; j < m.mp.size(); j++) {
            MPlace& Q = m.mp[j];
            if (j == i || !Q.ver || Q.bound < 0 || Q.gp == P.gp || !near3(Q.pl, P.pl, 8)) continue;
            P.ver = Q.ver = false;
        }
    }
    for (MPlace& P : m.mp)
        if (P.bound >= 0) {
            P.lk = P.bound;
            P.lk_w = W;
        }
    m.mcam = m.cam.rec;
    m.mcam_ok = true;
    // each slot: the model holds its piece when a place it keeps stands where the slot has it (let - why one there is let go)
    for (int k = 0; k < kVmSections; k++) {
        Sec& s = m.s[k];
        s.built = M && (s.flags & 1) && ok(s.gp) && room_shot_built(*M, s.gp);   // the game's ident places: md_group_ok too
        s.taken = false;
        s.let = 0;
        if (!own(s) || !ok(s.gp)) continue;
        for (const MPlace& P : m.mp) {
            if (P.gp != s.gp || !near3(P.pl, s.place, 2) || !turn_same(P.rt, s.turn)) continue;
            if (!P.dead && !P.ver) {
                s.taken = true;
                s.let = 0;
                break;
            }
            if (!s.let) s.let = P.dead ? P.dead : 5;
        }
    }
}

// (S102, the fifth round) the groups the game's model may hold (pt_renderer.c md_group_ok): a group of the room mesh within the
// game's range, 3 to 8000 polygons (md_minpoly: an indicator lives by the script), none the script hangs on a section (att_scan:
// in one routine a CREATE of slot k with it, then 22 03 k right before 54 03), and with model_groups_on one his bake gives Always
// or Force with no Never (bk_group's always, never); note - what the CLI prints
std::set<uint32_t> model_groups_ok(const RoomInfo& r, const std::vector<ScriptAtom>& atoms, const std::vector<int>& dir,
                                   const VmOptions& o, std::string& note) {
    std::set<uint32_t> hung;
    for (int a0 : dir) {
        if (a0 < 0) continue;
        int a1 = (int)atoms.size();   // the routine's code: up to the next routine's start
        for (int d : dir)
            if (d > a0 && d < a1) a1 = d;
        uint32_t lastc[64] = {};
        for (int i = a0; i < a1; i++) {
            const ScriptAtom& a = atoms[(size_t)i];
            if (a.kind != ScriptAtom::OP || a.b.size() < 2) continue;
            if (a.b[0] == 0x23 && a.b.size() >= 12 && a.b[1] < 64) lastc[a.b[1]] = (uint32_t)s32a(a.b, 8) & 0x1FFFFFu;
            if (a.b[0] == 0x22 && a.b.size() == 4 && a.b[1] == 3 && a.b[2] < 64 && i + 1 < a1 && lastc[a.b[2]]) {
                const ScriptAtom& n = atoms[(size_t)i + 1];
                if (n.kind == ScriptAtom::OP && n.b.size() >= 2 && n.b[0] == 0x54 && n.b[1] == 3) hung.insert(lastc[a.b[2]]);
            }
        }
    }
    const std::set<uint32_t> bake(o.model_groups.begin(), o.model_groups.end());
    std::set<uint32_t> out;
    std::string h, few;
    int nb = 0;
    for (const MeshGroup& g : r.groups) {
        const uint32_t gp = (0x80100000u + g.hdr) & 0x1FFFFFu;
        if (gp < 0x100000u || gp + 12u >= 0x200000u) continue;
        if (hung.count(gp)) {
            h += strfmt(" %06X", gp);
            continue;
        }
        if (g.nt > 8000 || g.nq > 8000 || g.nt + g.nq < 3) {
            few += strfmt(" %06X", gp);
            continue;
        }
        if (o.model_groups_on && !bake.count(gp)) {
            nb++;
            continue;
        }
        out.insert(gp);
    }
    note = strfmt("the model may hold %zu of the room's %zu groups", out.size(), r.groups.size());
    if (o.model_groups_on) note += strfmt(" (%d not Always or Force in the bake, or Never)", nb);
    else note += " (no bake given: every group taken as Always)";
    if (!h.empty()) note += "; hung on a section:" + h;
    if (!few.empty()) note += "; under 3 polygons:" + few;
    return out;
}

// 10.12.2026 (S120; the player: the ST60B cutscene in the studio is not the one the game shows - its camera ran all 12 shots in
// ticks 191..227): bank 3 bits 0..31 are signals of one tick. The game's world tick func_8004A554 zeroes the halfword of bits
// 16..31 right after the task runner (0x8004A5B0 `sh zero, 0x9BAA(ctx)`) and the one of bits 0..15 after the gimmicks, the
// actors, the zones and the messages, before the camera (0x8004A614 `sh zero, 0x9BA8(ctx)`) - every tick, whether the tasks ran
// (1/7) or not. So a signal a task sets reaches the tasks after it in that tick's slot order, and one the game's code raises
// reaches the next tick's tasks once; bits 32..63 stay until a SETFLAG clears them or the room is entered. Seen in the dev
// (WORKS\WORK_2026-10-31_STUDIO\room_display\r56\st60b_cam_1210): 3/18 set 8 times by task 1 (once by task 3), each time taken
// by the camera's task 8 in the same tick and zeroed after the task runner
void pulse_clear(Mach& m, int from) {
    for (int q = from; q < from + 16; q++) {
        auto f = m.flags.find(3000 + q);
        if (f != m.flags.end()) f->second = false;
    }
}

void step(Run& R) {
    Mach& m = R.m;
    m.tick++;
    R.vis = false;
    m.cam.cut = false;
    if (!m.extra_started && R.I.extra_sub >= 0 && m.tick >= R.I.extra_at) extra_start(R);
    externals(R);
    if (!flag(m, 1007)) {
        m.glob[0] = (uint32_t)R.I.opt.random;
        for (int k = 0; k < kVmTasks; k++) run_slot(R, k);
    }
    pulse_clear(m, 16);   // (S120) bits 16..31: after the task runner
    if (!flag(m, 1014)) gimmicks(R);
    actors_step(R);
    pulse_clear(m, 0);    // (S120) bits 0..15: after the gimmicks and the actors, before the camera
    camera_step(R);
    auto f = m.flags.find(2021);
    if (f != m.flags.end()) f->second = false;
    if (!scene_on(m))   // camera, letterbox, hands off and Regina all given back: no task runs a scene any more
        for (Task& t : m.t) t.scene = false;
    model_tick(R);   // (S102) the game's room model after the tick
}

// everything that can still change (the tick and the studio's notes left out)
void fingerprint(const Mach& m, std::vector<int64_t>& o) {
    o.clear();
    for (const Task& t : m.t) {
        o.insert(o.end(), {t.state, t.wait, t.cond, t.depth, t.fdepth, t.selcat, t.selnum, t.pc, t.sp, t.ext_key, t.hang ? 1 : 0, t.wkey, t.wext ? 1 : 0});
        for (int16_t v : t.loc) o.push_back(v);
        for (int q = 0; q < t.fdepth && q < kFor; q++) o.push_back(t.fcnt[q]);
        for (int q = 0; q < t.sp && q < kStack; q++) o.push_back(t.stack[q]);
    }
    for (const Sec& s : m.s) {
        o.insert(o.end(), {(int64_t)s.flags, (int64_t)s.gp, s.type, s.mode, s.order, s.pcat, s.pnum, s.st});
        for (int q = 0; q < 3; q++) { o.push_back(s.place[q]); o.push_back(s.turn[q]); }
    }
    const Cam& c = m.cam;
    o.insert(o.end(), {c.mode, c.rec, c.phase, c.ofr, c.odone ? 1 : 0, c.shake[0], c.shake[1], c.espd, c.tspd});
    for (int q = 0; q < 3; q++) {
        o.push_back(llround(c.eye[q] * 16));
        o.push_back(llround(c.tgt[q] * 16));
    }
    for (const Act& a : m.a) {
        o.insert(o.end(), {(int64_t)a.flags, a.kind, a.moving ? 1 : 0, a.rot[1], a.motion, a.pend ? 1 : 0});
        for (int q = 0; q < 3; q++) o.push_back(llround(a.pos[q] * 16));
    }
    for (const Gim& g : m.g) o.insert(o.end(), {g.on ? 1 : 0, g.type, g.state});
    for (uint32_t v : m.glob) o.push_back(v);
    for (auto& kv : m.flags)
        if (kv.second) o.push_back(kv.first);
}

VmCamera cam_view(const Cam& c) {
    VmCamera v;
    v.rec = c.rec;
    v.scripted = c.scripted;
    v.mode = c.mode;
    for (int j = 0; j < 3; j++) {
        v.eye[j] = (float)c.eye[j];
        v.target[j] = (float)c.tgt[j];
    }
    v.cut = c.cut;
    v.exact = c.exact;
    v.shake[0] = c.shake[0];
    v.shake[1] = c.shake[1];
    v.orbit_left = c.orbit && !c.odone ? c.ofr : 0;
    return v;
}

// 09.11.2026 (S31): what Display's view shows after the tick (RoomTimeline::looks) - the sections room_tris_vm draws (alive, shown,
// sort mode < 4, a section parent shown; a group of the room mesh), each where it is drawn (a typed one at rest; under a section
// or an actor - that one's place too), the camera (its record, the script's or not, eye and target to the mm) and the bars
VmLook look_of(const Impl& I, const Mach& m, const VmCamera& c) {
    auto mix = [](uint64_t& h, int64_t v) {
        h ^= (uint64_t)v;
        h *= 1099511628211ull;
    };
    auto pose = [&](uint64_t& h, const Sec& q) {
        const bool typed = (int8_t)q.type != 0;
        for (int j = 0; j < 3; j++) {
            mix(h, typed ? q.rest_p[j] : q.place[j]);
            mix(h, typed ? q.rest_t[j] : q.turn[j]);
        }
    };
    VmLook L;
    uint64_t h = 1469598103934665603ull;
    for (int k = 0; k < kVmSections; k++) {
        const Sec& q = m.s[k];
        if ((q.flags & 3) != 3 || q.mode >= 4 || !I.gi_of.count(q.gp)) continue;
        const bool sp = q.pcat == 3 && q.pnum >= 0 && q.pnum < kVmSections;
        if (sp && (m.s[q.pnum].flags & 2) == 0) continue;
        mix(h, k);
        mix(h, q.gp);
        mix(h, q.pcat);
        mix(h, q.pnum);
        pose(h, q);
        if (sp && q.pnum != k) pose(h, m.s[q.pnum]);
        if (q.pcat == 2 && q.pnum >= 0 && q.pnum < kVmActors && (m.a[q.pnum].flags & 1)) {
            const Act& a = m.a[q.pnum];
            for (int j = 0; j < 3; j++) mix(h, std::llround(a.pos[j]));
            mix(h, a.rot[1]);
        }
    }
    L.sec = h;
    h = 1469598103934665603ull;
    mix(h, c.rec);
    mix(h, c.scripted ? 1 : 0);
    for (int j = 0; j < 3; j++) {
        mix(h, std::llround(c.eye[j]));
        mix(h, std::llround(c.target[j]));
    }
    mix(h, c.h);
    L.cam = h;
    L.bars = flag(m, 2002);
    return L;
}

VmState view(const Impl& I, const Mach& m) {
    VmState s;
    s.tick = std::max(0, m.tick);
    for (int k = 0; k < kVmSections; k++) {
        const Sec& q = m.s[k];
        VmSection& v = s.sec[k];
        v.alive = (q.flags & 1) != 0;
        v.shown = (q.flags & 2) != 0;
        v.gp = q.gp;
        auto it = I.gi_of.find(q.gp);
        v.gi = v.alive && it != I.gi_of.end() ? it->second : -1;
        v.type = (int)(int8_t)q.type;
        v.sort_mode = q.mode;
        v.sort_slot = q.order;
        v.parent = q.pcat == 3 ? q.pnum : -1;
        v.parent_cat = q.pcat;
        v.parent_num = q.pnum;
        for (int j = 0; j < 3; j++) {
            v.place[j] = q.place[j];
            v.turn[j] = q.turn[j];
            v.rest_place[j] = q.rest_p[j];
            v.rest_turn[j] = q.rest_t[j];
        }
        v.at = q.at;
        v.made = q.made;   // (S54)
        v.cam_set = q.cam;   // (S55)
        v.taken = q.taken;   // (S102)
        v.built = q.built;
        v.let = q.let;
        v.data = q.ptr;
    }
    s.model = I.model;   // (S102)
    s.cam = cam_view(m.cam);
    for (int n = 0; n < kVmActors; n++) {
        const Act& a = m.a[n];
        VmActor& v = s.act[n];
        v.live = (a.flags & 1) != 0;
        v.shown = (a.flags & 3) == 3;
        v.kind = a.kind;
        for (int j = 0; j < 3; j++) v.pos[j] = (float)a.pos[j];
        v.yaw = a.rot[1];
        v.motion = a.motion;
        v.frame = a.frame;
        v.exact = a.exact;
        v.held = a.held;
        v.model = a.model;   // (S37q)
        v.mlist = a.mlist;
        v.play = a.play;
        v.mtick = a.mtick;
        v.mflags = a.mflags;
        v.moving = a.moving;   // (S38g)
    }
    for (int k = 0; k < kVmTasks; k++) {
        const Task& t = m.t[k];
        VmTaskView& v = s.task[k];
        v.state = t.state;
        v.sub = t.state ? t.sub : -1;
        v.atom = t.state ? t.pc : -1;
        v.wait = t.state == 2 ? t.wait : 0;
        v.blocked = t.blocked;
    }
    s.flags = m.flags;
    s.phase = m.cam.phase;
    s.letterbox = flag(m, 2002);
    s.handsoff = flag(m, 1002);
    s.estimated = m.estimated;
    return s;
}

int resolve(const ScriptAtom& a, const std::map<int64_t, int>& by_old, const std::map<int, int>& by_nid) {
    for (const ScriptSym& s : a.syms) {
        if (s.at != 2 || s.type > 1) continue;
        if (s.tnew >= 0) {
            auto it = by_nid.find(s.tnew);
            return it == by_nid.end() ? -1 : it->second;
        }
        auto it = by_old.lower_bound((int64_t)s.target);
        return it == by_old.end() ? -1 : it->second;
    }
    return -1;
}

}  // namespace

VmState RoomTimeline::at(int tick) const {
    if (!impl || impl->keys.empty()) {
        VmState s;
        s.tick = tick;
        return s;
    }
    tick = std::max(0, std::min(tick, end));
    const std::vector<Mach>& K = impl->keys;
    size_t lo = 0;
    for (size_t q = 0; q < K.size(); q++)
        if (K[q].tick <= tick) lo = q;
        else break;
    Mach m = K[lo];
    Run R(*impl, m);
    while (m.tick < tick) step(R);
    return view(*impl, m);
}

// 11.11.2026 (S38g): the stretches of what each actor plays and of its scripted moves - the run once more from its first
// keyframe, as at() runs it (a replay: no events)
VmSpans room_spans(const RoomTimeline& tl) {
    VmSpans out;
    if (!tl.impl || tl.impl->keys.empty()) return out;
    Mach m = tl.impl->keys[0];
    Run R(*tl.impl, m);
    while (m.tick < tl.end) {
        const int was = m.tick;
        step(R);
        if (m.tick <= was) break;
        const int t = m.tick;
        for (int n = 0; n < kVmActors; n++) {
            const Act& a = m.a[n];
            if (!(a.flags & 1)) continue;
            if (a.play != 0) {
                const int mo = a.play == 1 ? a.motion : -1, mf = a.play == 1 ? a.mflags : 0;
                std::vector<VmSpan>& v = out.play[n];
                if (!v.empty() && v.back().to == t - 1 && v.back().play == a.play && v.back().mtick == a.mtick && v.back().motion == mo &&
                    v.back().mflags == mf)
                    v.back().to = t;
                else {
                    VmSpan s;
                    s.from = s.to = t;
                    s.play = a.play;
                    s.motion = mo;
                    s.mflags = mf;
                    s.mtick = a.mtick;
                    s.mlist = a.mlist;
                    v.push_back(s);
                }
            }
            if (a.moving) {
                std::vector<VmSpan>& v = out.move[n];
                if (!v.empty() && v.back().to == t - 1 && v.back().mtick == a.pend_from) v.back().to = t;
                else {
                    VmSpan s;
                    s.from = s.to = t;
                    s.mtick = a.pend_from;
                    v.push_back(s);
                }
            }
        }
    }
    return out;
}

RoomTimeline room_timeline(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o) {
    RoomTimeline t;
    t.opt = o;
    auto I = std::make_shared<RoomTimeline::Impl>();
    I->atoms = atoms;
    I->opt = o;
    I->opt.keyframe_every = std::max(1, o.keyframe_every);
    I->cams = r.cameras;
    I->dir = script_dir_atoms(orig, atoms);
    if (!o.door_scene.empty())   // (S122) the FOLLOWER line whose door scene this run plays
        for (size_t q = 0; q < atoms.size() && I->door_atom < 0; q++) {
            const ScriptAtom& a = atoms[q];
            if (a.kind == ScriptAtom::OP && a.b.size() >= 44 && a.b[0] == 0x5B &&
                (a.old >= 0 ? strfmt("S%04X", (unsigned)a.old) : strfmt("N%d", a.nid)) == o.door_scene)
                I->door_atom = (int)q;
        }
    for (size_t k = 0; k < r.groups.size(); k++) I->gi_of.emplace((0x80100000u + r.groups[k].hdr) & 0x1FFFFFu, (int)k);
    if (o.model) {   // (S102) the game's room model: the script as it runs here, assembled, and each camera record's routine
        std::string err;
        if (script_assemble(orig, atoms, I->msec, err)) {
            if (!o.model_roots.empty()) I->mroots = o.model_roots;   // the player's cameras
            else
                for (const CameraRec& c : r.cameras) I->mroots.push_back(c.raw[2]);
            auto p = std::make_shared<const RoomShotSeen>(room_shot_seen(I->msec, I->mroots, o.flags));
            if (p->ok) {
                I->model = true;
                I->mseen.push_front(p);
                I->mok = model_groups_ok(r, atoms, I->dir, o, t.model_note);   // (S102, the fifth round) md_group_ok
            }
        }
    }
    std::map<int64_t, int> by_old;
    std::map<int, int> by_nid;
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].kind == ScriptAtom::DIR) continue;
        if (atoms[i].old >= 0) by_old.emplace(atoms[i].old, (int)i);
        if (atoms[i].nid >= 0) by_nid.emplace(atoms[i].nid, (int)i);
    }
    I->jt.assign(atoms.size(), -1);
    std::set<uint32_t> named;
    bool forked = false, zoned = false;   // a FORK / a run zone of the script starts start_sub
    for (size_t i = 0; i < atoms.size(); i++) {
        const ScriptAtom& a = atoms[i];
        if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
        I->jt[i] = resolve(a, by_old, by_nid);
        const int op = a.b[0];
        if (op == 0x23 && a.b.size() >= 12) named.insert((uint32_t)s32a(a.b, 8) & 0x1FFFFFu);
        if (op == 0x28 && u8a(a.b, 2) == 2 && a.b.size() >= 32) I->ext_flags.insert(u8a(a.b, 28) * 1000 + u8a(a.b, 29));
        if (op == 0x25 && u8a(a.b, 3) != 0) I->sets.emplace(u8a(a.b, 1) * 1000 + u8a(a.b, 2), a.old >= 0 ? a.old : -1 - (int64_t)a.nid);
        if (o.start_sub > 0) {
            forked = forked || (op == 0x01 && s16a(a.b, 2) == o.start_sub);
            zoned = zoned || (op == 0x28 && u8a(a.b, 2) == 3 && u16a(a.b, 30) == o.start_sub);
        }
        if (o.start_sub > 0 && I->extra_slot < 0) {
            if (op == 0x01 && s16a(a.b, 2) == o.start_sub && s8a(a.b, 1) >= 1 && s8a(a.b, 1) <= 9) I->extra_slot = s8a(a.b, 1);
            if (op == 0x28 && u8a(a.b, 2) == 3 && u16a(a.b, 30) == o.start_sub && u8a(a.b, 28) <= 9) I->extra_slot = u8a(a.b, 28);
        }
    }
    I->extra_zone = zoned && !forked;   // only Regina walking in starts it: never while a scene holds her
    if (I->opt.gone_setters && !I->sets.empty()) {
        // (S84) the subs that can set each flag the script sets: those whose own code reaches one of its SETFLAGs to 1 (it falls
        // through, jumps, goes on after a CALL), then those that CALL, FORK or RESTART into one of them
        std::vector<std::vector<int>> reach(atoms.size());   // command -> the subs whose code reaches it
        for (int s = 0; s < (int)I->dir.size(); s++) {
            if (I->dir[s] < 0) continue;
            std::vector<char> seen(atoms.size(), 0);
            std::vector<int> todo{I->dir[s]};
            while (!todo.empty()) {
                const int i = todo.back();
                todo.pop_back();
                if (i < 0 || i >= (int)atoms.size() || seen[(size_t)i]) continue;
                seen[(size_t)i] = 1;
                const ScriptAtom& a = atoms[(size_t)i];
                if (a.kind != ScriptAtom::OP || a.b.empty()) continue;   // data: the walk stops
                reach[(size_t)i].push_back(s);
                const int op = a.b[0];
                if (I->jt[(size_t)i] >= 0) todo.push_back(I->jt[(size_t)i]);
                if (op == 0x04 || op == 0x05 || op == 0x0C || op == 0x10 || op == 0x11 || (op == 0x0E && s8a(a.b, 1) == 0)) continue;
                todo.push_back(i + 1);
            }
        }
        std::map<int, std::set<int>> into;   // sub -> the subs whose code calls, forks or restarts into it
        for (size_t i = 0; i < atoms.size(); i++) {
            const ScriptAtom& a = atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
            const int op = a.b[0];
            if (op == 0x01 || op == 0x05 || op == 0x0F)
                for (int s : reach[i]) into[s16a(a.b, 2)].insert(s);
        }
        for (size_t i = 0; i < atoms.size(); i++) {
            const ScriptAtom& a = atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.size() < 4 || a.b[0] != 0x25 || u8a(a.b, 3) == 0 || u8a(a.b, 1) != 3) continue;
            std::set<int>& can = I->setter_subs[u8a(a.b, 1) * 1000 + u8a(a.b, 2)];
            if (reach[i].empty()) can.insert(-1);   // a SETFLAG no sub's code reaches (as the walk sees it): any task may (as before)
            std::vector<int> todo = reach[i];
            while (!todo.empty()) {
                const int s = todo.back();
                todo.pop_back();
                if (!can.insert(s).second) continue;
                const auto it = into.find(s);
                if (it != into.end()) todo.insert(todo.end(), it->second.begin(), it->second.end());
            }
        }
    }
    t.named.assign(named.begin(), named.end());
    if (o.start_sub > 0 && I->extra_slot < 0)   // a camera record's sub runs in task 9 (the camera's)
        for (const CameraRec& c : r.cameras)
            if (c.raw[0] != 0 && c.raw[2] == o.start_sub) { I->extra_slot = 9; break; }
    if (o.start_slot >= 0 && o.start_slot < kVmTasks) I->extra_slot = o.start_slot;

    Mach m;
    m.flags = o.flags;
    m.a[10].flags = 3;
    m.a[10].kind = 0;
    for (int q = 0; q < 3; q++) m.a[10].pos[q] = o.regina[q];
    m.a[10].rot[1] = o.regina_yaw;
    std::vector<VmEvent> evs;
    std::vector<std::string> probs;
    std::vector<VmScene> scenes;
    Run R(*I, m);
    R.ev = &evs;
    R.probs = &probs;
    R.scenes = &scenes;
    R.asked = &t.asked;   // (S101)
    R.sub_script = &t.sub_script;
    if (o.start_rec >= 0 && o.start_rec < (int)r.cameras.size()) cam_from_rec(R, o.start_rec);
    const bool room = o.start_sub <= 0 || o.room_start;
    if (I->dir.empty()) {
        t.end_why = "no script";
        t.impl = I;
        return t;
    }
    if (room) {
        start_task(R, 0, 0, -1);
        if (m.cam.rec >= 0 && r.cameras[m.cam.rec].raw[0] != 0) start_task(R, 9, m.cam.recsub, -1);
        if (o.start_sub > 0) {
            I->extra_sub = o.start_sub;
            I->extra_at = 1;
        } else {
            m.sub_tick = 0;
            m.sub_task = 0;
        }
    } else {
        int slot = I->extra_slot >= 0 ? I->extra_slot : 1;
        if (start_task(R, slot, o.start_sub, -1)) {
            m.sub_tick = 0;
            m.sub_task = slot;
        }
    }
    I->keys.push_back(m);
    std::vector<int64_t> fp, fp_prev;
    const int every = I->opt.keyframe_every;
    const int maxt = std::max(1, o.max_ticks);
    for (;;) {
        step(R);
        t.cams.push_back(cam_view(m.cam));
        t.looks.push_back(look_of(*I, m, t.cams.back()));   // 09.11.2026 (S31)
        if (R.vis) t.changes.push_back(m.tick);
        if (R.open >= 0 && !m.cam_taken && !flag(m, 2002) && !m.regina_taken) {
            scenes[R.open].to = m.tick;
            R.open = -1;
        }
        bool live = false;
        for (const Task& q : m.t) live = live || q.state != 0;
        const bool pending = I->extra_sub >= 0 && !m.extra_started;
        bool stop = false;
        if (!live && !pending) {
            t.end_why = "all tasks done";
            stop = true;
        } else if (m.tick + 1 >= maxt) {
            t.end_why = "max ticks";
            stop = true;
        } else {
            fingerprint(m, fp);
            bool future = !m.raise.empty() || m.msg_until >= 0 || m.voice_until >= 0;
            for (auto& kv : o.raise_at) future = future || kv.second > m.tick;
            future = future || m.door_t0 >= 0;   // (S122) a door scene under way: its steps come by the ticks
            if (!future && fp == fp_prev) {
                if (pending) {
                    // nothing else will change: the scene the studio's start waits on does not end - start it in the next tick
                    // (a tick of Impl, not of the machine: at() runs from a keyframe the same way)
                    if (m.extra_wait >= 0) I->force_at.insert(m.tick + 1);
                } else {
                    std::string w;
                    for (int k = 0; k < kVmTasks; k++) {
                        const Task& q = m.t[k];
                        if (!q.state) continue;
                        w += strfmt("%stask %d (sub %d) %s", w.empty() ? "" : "; ", k, q.sub,
                                    !q.blocked.empty() ? ("waits on " + q.blocked).c_str()
                                                       : q.state == 0x80 ? "suspended" : ("loops at " + where(R, q.pc)).c_str());
                        // (S54) Go on: the flag it waits on, then each one its loop tested clear in this tick
                        std::vector<int> fs = q.tclr_tick == m.tick ? q.tclr : std::vector<int>();
                        if (q.ext_key >= 0 && std::find(fs.begin(), fs.end(), q.ext_key) == fs.end()) fs.insert(fs.begin(), q.ext_key);
                        for (int f : fs) t.go_flags.push_back({k, f});
                    }
                    t.end_why = "every task waits on the game: " + w;
                    stop = true;
                }
            }
            fp_prev.swap(fp);
        }
        if (m.tick % every == 0) I->keys.push_back(m);
        if (stop) break;
    }
    if (I->extra_sub >= 0 && !m.extra_started) {
        const std::string why = extra_hold(R, extra_slot(R));
        problem(R, strfmt("the studio did not start sub %d by the last tick %d: %s%s", I->extra_sub, m.tick, why.empty() ? "the run ended first" : why.c_str(),
                          m.extra_wait >= 0 ? strfmt(" (it waited from tick %d)", m.extra_wait).c_str() : ""));
    }
    t.sub_tick = m.sub_tick;
    t.sub_task = m.sub_task;
    for (VmScene& s : scenes)
        if (s.to < 0) s.to = m.tick;
    if (!probs.empty()) {
        for (const std::string& p : probs)
            if (p.find("commands in one tick") != std::string::npos) { t.end_why += " (a task hit the command cap)"; break; }
    }
    t.end = m.tick;
    t.events = std::move(evs);
    t.scenes = std::move(scenes);
    t.problems = std::move(probs);
    t.impl = I;
    return t;
}

bool vm_hid_by_camera(const VmState& s, int k) {   // 13.11.2026 (S55), as room_tris_vm tells a drawn section
    if (k < 0 || k >= kVmSections) return false;
    const VmSection& q = s.sec[k];
    if (!q.alive) return false;
    if (!q.shown || q.sort_mode >= 4) return q.cam_set;
    const int p = q.parent_cat == 3 ? q.parent_num : -1;   // drawn by itself: hidden only by its parent
    if (p < 0 || p >= kVmSections || p == k || s.sec[p].shown) return false;
    return s.sec[p].cam_set;
}

std::vector<MTri> room_tris_vm(const FileContent& c, const RoomTimeline& t, const VmState& s, std::vector<int>* src,
                               std::vector<MTri>* hid, std::vector<int>* hid_src, bool body,
                               const std::map<int64_t, const std::vector<MTri>*>* own) {
    if (src) src->clear();
    if (hid) hid->clear();
    if (hid_src) hid_src->clear();
    const MeshPart* mp = nullptr;
    for (auto& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) { mp = &m; break; }
    if (!mp) return {};
    const std::set<uint32_t> named(t.named.begin(), t.named.end());
    std::vector<uint32_t> gp_of(mp->hdrs.size());
    for (size_t k = 0; k < mp->hdrs.size(); k++) gp_of[k] = (mp->block_dest + mp->hdrs[k]) & 0x1FFFFFu;
    struct W { float M[9]; float T[3]; };
    W w[kVmSections];
    bool have[kVmSections] = {};
    // the world matrix of section k: place + R(turn); a child: the parent's world times its own (a chain, depth capped)
    std::function<void(int, W&, int)> world = [&](int k, W& out, int depth) {
        const VmSection& q = s.sec[k];
        const int* p = q.type != 0 ? q.rest_place : q.place;
        const int* r = q.type != 0 ? q.rest_turn : q.turn;
        float L[9], pl[3] = {(float)p[0], (float)p[1], (float)p[2]};
        piece_rot(r[0], r[1], r[2], L);
        // 13.11.2026 (S54, the player: "the board breaks in the cutscene"): a section the game moves by an animation (type 3,
        // its CREATE's +18 the animation's address) - posed by it: its frame at the ticks since the CREATE; one made at the
        // room start (tick 0) - at rest, as Display draws it
        if (q.type == 3 && q.data) anim_pose(c, q.data, p[0], p[1], p[2], q.made > 0 ? s.tick - q.made : -1, L, pl);
        W P;
        bool par = false;
        if (q.parent_cat == 3 && q.parent_num >= 0 && q.parent_num < kVmSections && q.parent_num != k && depth < 8 && s.sec[q.parent_num].alive) {
            world(q.parent_num, P, depth + 1);
            par = true;
        } else if (q.parent_cat == 2 && q.parent_num >= 0 && q.parent_num < kVmActors && s.act[q.parent_num].live) {
            piece_rot(0, s.act[q.parent_num].yaw, 0, P.M);
            for (int j = 0; j < 3; j++) P.T[j] = s.act[q.parent_num].pos[j];
            par = true;
        }
        if (!par) {
            memcpy(out.M, L, sizeof(L));
            for (int j = 0; j < 3; j++) out.T[j] = pl[j];
            return;
        }
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) out.M[a * 3 + b] = P.M[a * 3] * L[b] + P.M[a * 3 + 1] * L[3 + b] + P.M[a * 3 + 2] * L[6 + b];
            out.T[a] = P.T[a] + P.M[a * 3] * pl[0] + P.M[a * 3 + 1] * pl[1] + P.M[a * 3 + 2] * pl[2];
        }
    };
    std::map<int, std::vector<int>> by_gi, off_gi;   // each group's drawn sections; its live ones not drawn (for hid)
    std::vector<std::pair<int, const std::vector<MTri>*>> own_on, own_off;   // (S57) the sections with triangles of their own
    for (int k = 0; k < kVmSections; k++) {
        const VmSection& q = s.sec[k];
        if (!q.alive) continue;
        const std::vector<MTri>* mine = nullptr;   // (S57) a piece of picked polygons or of another room: its own, never its group
        if (own)
            if (const auto ot = own->find(q.at); ot != own->end()) mine = ot->second;
        if (!mine && (q.gi < 0 || q.gi >= (int)mp->hdrs.size())) continue;
        const bool drawn = q.shown && q.sort_mode < 4 &&
                           !(q.parent_cat == 3 && q.parent_num >= 0 && q.parent_num < kVmSections && !s.sec[q.parent_num].shown);
        if (!drawn && !hid) continue;
        world(k, w[k], 0);
        have[k] = true;
        if (mine) (drawn ? own_on : own_off).push_back({k, mine});
        else (drawn ? by_gi : off_gi)[q.gi].push_back(k);
    }
    auto clamp16 = [](float f) { return (int16_t)std::max(-32768.0f, std::min(32767.0f, roundf(f))); };
    auto placed = [&](int k, const MTri& tr) {   // tr of section k where it stands
        const W& m = w[k];
        MTri u = tr;
        for (int v = 0; v < 3; v++) {
            const float x = tr.v[v].x, y = tr.v[v].y, z = tr.v[v].z;
            u.v[v].x = clamp16(m.T[0] + m.M[0] * x + m.M[1] * y + m.M[2] * z);
            u.v[v].y = clamp16(m.T[1] + m.M[3] * x + m.M[4] * y + m.M[5] * z);
            u.v[v].z = clamp16(m.T[2] + m.M[6] * x + m.M[7] * y + m.M[8] * z);
        }
        return u;
    };
    std::vector<MTri> out;
    out.reserve(mp->tris.size());
    for (const MTri& tr : mp->tris) {
        const int g = tr.group;
        const uint32_t gp = g < (int)gp_of.size() ? gp_of[g] : 0;
        if (body && !named.count(gp)) {
            out.push_back(tr);
            if (src) src->push_back(-1);
        }
        auto it = by_gi.find(g);
        if (it != by_gi.end())
            for (int k : it->second) {
                if (!have[k]) continue;
                out.push_back(placed(k, tr));
                if (src) src->push_back(k);
            }
        auto jt = hid ? off_gi.find(g) : off_gi.end();
        if (jt != off_gi.end())
            for (int k : jt->second) {
                hid->push_back(placed(k, tr));
                if (hid_src) hid_src->push_back(k);
            }
    }
    // (S57) the pieces with triangles of their own where their sections stand, after the room's (as room_tris_placed puts
    // the pieces of other rooms)
    auto own_put = [&](int k, const MTri& tr) {
        MTri u = placed(k, tr);
        u.group = 0xFFFF;
        u.rec = 0;
        return u;
    };
    for (const auto& kv : own_on)
        for (const MTri& tr : *kv.second) {
            out.push_back(own_put(kv.first, tr));
            if (src) src->push_back(kv.first);
        }
    if (hid)
        for (const auto& kv : own_off)
            for (const MTri& tr : *kv.second) {
                hid->push_back(own_put(kv.first, tr));
                if (hid_src) hid_src->push_back(kv.first);
            }
    return out;
}

namespace {

// (S101) the scene commands of the script, command by command (room_scene_subs): take the camera, raise the letterbox, take
// Regina (0x3A / 0x24 / 0x36 after a SELECT of her in the same sub)
std::vector<char> scene_cmds(const std::vector<ScriptAtom>& atoms) {
    std::vector<char> out(atoms.size(), 0);
    int sel_sub = -2, selcat = -1, selnum = -1;
    for (size_t i = 0; i < atoms.size(); i++) {
        const ScriptAtom& a = atoms[i];
        if (a.kind != ScriptAtom::OP || a.b.empty() || a.sub < 0) continue;
        if (a.sub != sel_sub) { sel_sub = a.sub; selcat = selnum = -1; }
        const Bytes& b = a.b;
        const int op = b[0];
        if (op == 0x22) { selcat = u8a(b, 1); selnum = u8a(b, 2); continue; }
        bool scene = op == 0x2E || op == 0x4C || op == 0x4B || (op == 0x30 && u8a(b, 1) != 0);
        scene = scene || (op == 0x25 && u8a(b, 1) == 2 && u8a(b, 2) == 2 && u8a(b, 3) == 1);
        scene = scene || (op == 0x25 && u8a(b, 1) == 1 && u8a(b, 2) == 2 && u8a(b, 3) == 1);
        scene = scene || ((op == 0x3A || op == 0x24) && selnum == 10) || (op == 0x36 && selcat == 2 && selnum == 10);
        out[i] = scene ? 1 : 0;
    }
    return out;
}

}  // namespace

std::vector<int> room_scene_subs(const ScriptImage& orig, const std::vector<ScriptAtom>& atoms) {
    (void)orig;
    std::set<int> out;
    const std::vector<char> sc = scene_cmds(atoms);
    for (size_t i = 0; i < atoms.size(); i++)
        if (sc[i]) out.insert(atoms[i].sub);
    return std::vector<int>(out.begin(), out.end());
}

bool room_sub_moment(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const VmOptions& o,
                     std::map<int, bool>& out, std::string* why, const RoomTimeline* base, int tries, int* runs, bool* stopped) {
    const VmOptions o0 = o;   // out may be o.flags
    const int sub = o0.start_sub;
    if (runs) *runs = 0;
    if (stopped) *stopped = false;
    const std::vector<int> dir = script_dir_atoms(orig, atoms);
    if (sub <= 0 || sub >= (int)dir.size() || dir[sub] < 0) return false;
    for (const CameraRec& c : r.cameras)
        if (c.raw[0] != 0 && c.raw[2] == sub) return false;   // a camera's record runs it (task 9)
    std::map<int64_t, int> by_old;
    std::map<int, int> by_nid;
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].kind == ScriptAtom::DIR) continue;
        if (atoms[i].old >= 0) by_old.emplace(atoms[i].old, (int)i);
        if (atoms[i].nid >= 0) by_nid.emplace(atoms[i].nid, (int)i);
    }
    // the code a task started with sub s runs, as far as told without running (falling through, jumping, calling - a call
    // comes back), and the subs it goes on as (RESTART: the task's sub from then)
    auto walk = [&](int s, std::vector<char>& code, std::set<int>& as) {
        as.insert(s);
        std::vector<int> todo{dir[s]};
        while (!todo.empty()) {
            const int i = todo.back();
            todo.pop_back();
            if (i < 0 || i >= (int)atoms.size() || code[(size_t)i]) continue;
            code[(size_t)i] = 1;
            const ScriptAtom& a = atoms[(size_t)i];
            if (a.kind != ScriptAtom::OP || a.b.empty()) continue;   // data: the walk stops
            const int op = a.b[0];
            const int to = resolve(a, by_old, by_nid);
            if (to >= 0) todo.push_back(to);
            if ((op == 0x0F || op == 0x05) && a.b.size() >= 4) {
                const int n = s16a(a.b, 2);
                if (n >= 0 && n < (int)dir.size() && dir[n] >= 0) {
                    todo.push_back(dir[n]);
                    if (op == 0x05) as.insert(n);
                }
            }
            if (op == 0x04 || op == 0x05 || op == 0x0C || op == 0x10 || op == 0x11 || (op == 0x0E && s8a(a.b, 1) == 0)) continue;
            todo.push_back(i + 1);
        }
    };
    // the way in: a FORK of the room start's own code (sub 0 and the cameras' subs; not a routine it forks - one that starts
    // a helper of its scene: ST10D's sub 10 forks 8 and 9 into its own cutscene) or a run zone anywhere (Regina walks in)
    std::vector<char> root(atoms.size(), 0);
    {
        std::set<int> ras;
        if (dir[0] >= 0) walk(0, root, ras);
        for (const CameraRec& c : r.cameras)
            if (c.raw[0] != 0 && (size_t)c.raw[2] < dir.size() && dir[c.raw[2]] >= 0) walk(c.raw[2], root, ras);
    }
    bool entry = false;
    for (size_t i = 0; i < atoms.size() && !entry; i++) {
        const ScriptAtom& a = atoms[i];
        if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
        const Bytes& b = a.b;
        entry = (root[i] && b[0] == 0x01 && b.size() >= 4 && s16a(b, 2) == sub) ||
                (b[0] == 0x28 && b.size() >= 32 && u8a(b, 2) == 3 && u16a(b, 30) == sub);
    }
    if (!entry) return false;
    std::set<int> as;
    std::vector<char> code(atoms.size(), 0);
    walk(sub, code, as);
    const std::vector<char> sc = scene_cmds(atoms);
    bool cap = false;
    for (size_t i = 0; i < atoms.size() && !cap; i++) cap = code[i] && sc[i];
    if (!cap) return false;
    // a run shows a scene of the sub's task from its start (as Display's census takes a routine's scenes); own - one the sub
    // (or a sub it went on as) opened
    auto shows = [&](const RoomTimeline& tl, bool own) {
        if (tl.sub_tick < 0) return false;
        for (const VmScene& x : tl.scenes)
            if (x.task == tl.sub_task && x.from >= tl.sub_tick && (!own || as.count(x.sub))) return true;
        return false;
    };
    VmOptions q = o0;
    q.keyframe_every = 1 << 20;   // its scenes and tested flags only: no keyframes kept
    RoomTimeline b0;
    if (!base) {
        b0 = room_timeline(r, orig, atoms, q);
        if (runs) (*runs)++;
        base = &b0;
    }
    if (shows(*base, false)) return false;
    // breadth first: each flag a run tested set, then two, then three (the flags the runs with them set tested). The first
    // run where the sub comes in the game's own way (RoomTimeline::sub_script) and shows its scene; else the first that shows
    // it by the studio's start only
    constexpr int kMaxSet = 3;
    std::vector<int> late;   // the first set that shows it by the studio's start only
    bool have_late = false;
    std::set<std::vector<int>> seen;
    std::deque<std::vector<int>> wait;
    auto more = [&](const std::vector<int>& have, const std::vector<int>& asked) {
        if ((int)have.size() >= kMaxSet) return;
        for (int k : asked) {
            if (std::find(have.begin(), have.end(), k) != have.end()) continue;
            std::vector<int> n = have;
            n.push_back(k);
            std::sort(n.begin(), n.end());
            if (seen.insert(n).second) wait.push_back(n);
        }
    };
    auto found = [&](const std::vector<int>& set) {
        out = o0.flags;
        for (int k : set) out[k] = true;
        if (why) {
            std::string w;
            for (int k : set) w += strfmt("%s%d/%d set", w.empty() ? "" : ", ", k / 1000, k % 1000);
            *why = w;
        }
        return true;
    };
    more({}, base->asked);
    for (int made = 0; !wait.empty() && made < tries; made++) {
        const std::vector<int> set = wait.front();
        wait.pop_front();
        VmOptions t = q;
        for (int k : set) t.flags[k] = true;
        const RoomTimeline tl = room_timeline(r, orig, atoms, t);
        if (runs) (*runs)++;
        if (shows(tl, true)) {
            if (tl.sub_script) return found(set);
            if (!have_late) {
                late = set;
                have_late = true;
            }
        }
        more(set, tl.asked);
    }
    if (stopped) *stopped = !wait.empty();   // (the loop ends at tries or with nothing left to try)
    return have_late && found(late);
}

// ------------------------------------------------------------------ golden checks (docs/script_vm/room_vm.md)

namespace {

struct Gold {
    const RoomInfo& r;
    const ScriptImage& im;
    const std::vector<ScriptAtom>& A;
    std::vector<std::string> out;
    RoomTimeline run(int sub, int ticks = 3600, int rec = 0, std::map<int, bool> flags = {}) const {
        VmOptions o;
        o.start_sub = sub;
        o.room_start = true;
        o.max_ticks = ticks;
        o.start_rec = rec;
        o.flags = flags;
        return room_timeline(r, im, A, o);
    }
    // the first camera record (not a phase selector) whose sub CREATEs `slot` with group `gp`: the camera Regina stands in
    int rec_creating(int slot, uint32_t gp, int* sub = nullptr) const {
        for (const ScriptAtom& a : A)
            if (a.kind == ScriptAtom::OP && a.b.size() >= 12 && a.b[0] == 0x23 && a.b[1] == slot && ((uint32_t)s32a(a.b, 8) & 0x1FFFFFu) == gp)
                for (size_t c = 0; c < r.cameras.size(); c++)
                    if (r.cameras[c].raw[0] != 0 && r.cameras[c].raw[2] == a.sub) {
                        if (sub) *sub = a.sub;
                        return (int)c;
                    }
        return 0;
    }
    int esub(const VmEvent& e) const { return e.atom >= 0 && e.atom < (int)A.size() ? A[e.atom].sub : -1; }
    void line(bool ok, const std::string& s) { out.push_back(std::string(ok ? "PASS " : "FAIL ") + s); }
};

int ev_at(const RoomTimeline& t, int64_t at, const char* has, int from = 0) {
    for (int q = from; q < (int)t.events.size(); q++)
        if (t.events[q].at == at && t.events[q].text.find(has) != std::string::npos) return q;
    return -1;
}

}  // namespace

std::vector<std::string> room_vm_golden(const std::string& room, int sub, const RoomInfo& r, const ScriptImage& orig,
                                        const std::vector<ScriptAtom>& atoms) {
    Gold G{r, orig, atoms, {}};
    if (room == "ST612" && (sub == 20 || sub < 0)) {
        // 1: sub 20 - k15 z from -26000 by +1000 a tick until >= 23000, then k16 shown
        const RoomTimeline t = G.run(20, 600);
        std::vector<int> z;
        std::vector<char> a15, s16;
        for (int k = 0; k <= t.end; k++) {
            const VmState s = t.at(k);
            z.push_back(s.sec[15].place[2]);
            a15.push_back(s.sec[15].alive);
            s16.push_back(s.sec[16].alive && s.sec[16].shown);
        }
        int first = -1, last = -1, base = 0, steps = 0, k16 = -1;
        for (int k = 1; k < (int)z.size(); k++)
            if (a15[k - 1] && z[k] - z[k - 1] == 1000) { first = k; base = z[k - 1]; break; }
        if (first >= 0)
            for (int k = first; k < (int)z.size() && z[k] - z[k - 1] == 1000; k++) { last = k; steps++; }
        if (last >= 0)
            for (int k = first; k < (int)z.size(); k++)
                if (s16[k]) { k16 = k; break; }
        const bool ok = first >= 0 && base == -26000 && steps == 49 && z[last] == 23000 && k16 == last;
        G.line(ok, strfmt("ST612 sub 20: k15 z %d -> %d by +1000 a tick, %d steps (ticks %d..%d); k16 shown at tick %d (expected: -26000 -> 23000, 49 steps, k16 in the last step's tick)",
                          base, last >= 0 ? z[last] : 0, steps, first, last, k16));
    }
    if (room == "ST611" && (sub == 40 || sub < 0)) {
        // 2: sub 40 - the tunnel treadmill: k13 / k15 / k14 move z by -400 a tick, 10 ticks, then back to their CREATE z
        const RoomTimeline t = G.run(40, 600);
        int s0 = -1;
        for (const VmEvent& e : t.events)
            if (G.esub(e) == 40) { s0 = e.tick; break; }
        // the script (@30E0..@3170): z = 5000 / 21000 / -11000, turn y 2048; then forever FOR 10 {0x03 yield; MOVE_BY A = (0, 0, -400)}
        // and z = -7200 / -23200 / 8800 (the CREATE z) right after the 10th move, in the same tick
        const int ks[3] = {13, 15, 14}, start[3] = {5000, 21000, -11000}, base[3] = {-7200, -23200, 8800};
        int bad = 0, n = 0, turn = -99999;
        std::string first;
        for (int q = 1; q <= 40 && s0 >= 0 && s0 + q <= t.end; q++) {
            const VmState s = t.at(s0 + q);
            for (int j = 0; j < 3; j++) {
                const int want = q % 10 == 0 ? base[j] : (q < 10 ? start[j] : base[j]) - 400 * (q % 10);
                n++;
                if (s.sec[ks[j]].place[2] != want) {
                    if (!bad) first = strfmt(" (first: tick +%d k%d z %d, expected %d)", q, ks[j], s.sec[ks[j]].place[2], want);
                    bad++;
                }
            }
            if (q == 1) turn = s.sec[13].turn[1];
        }
        G.line(s0 >= 0 && bad == 0 && n == 120 && turn == 2048, strfmt("ST611 sub 40: from tick %d k13 / k15 / k14 at z 5000 / 21000 / -11000, then z -400 a tick and back to -7200 / -23200 / 8800 every 10th tick (n = 1..40): %d of %d right%s; k13 turn y %d (expected 2048)",
                                                      s0, n - bad, n, first.c_str(), turn));
    }
    if (room == "ST201" && (sub == 8 || sub < 0)) {
        // 3: sub 8 - k21 turn y +100 after 300 ticks
        const RoomTimeline t = G.run(8, 700);
        int s0 = -1;
        for (const VmEvent& e : t.events)
            if (G.esub(e) == 8) { s0 = e.tick; break; }
        const int a = s0 >= 0 ? t.at(s0).sec[21].turn[1] : 0, b = s0 >= 0 ? t.at(s0 + 300).sec[21].turn[1] : 0;
        G.line(s0 >= 0 && b - a == 100 && t.end >= s0 + 300, strfmt("ST201 sub 8: k21 turn y %d at tick %d, %d at tick %d: +%d (expected +100)", a, s0, b, s0 + 300, b - a));
    }
    if (room == "ST201" && (sub == 11 || sub < 0)) {
        // 5: sub 11 - REPLACED slot 18, 118734 -> 1035F0
        int cs = -1;
        const int rec = G.rec_creating(18, 0x118734, &cs);   // the camera whose sub puts 118734 in k18 (Regina in its zone)
        const RoomTimeline t = G.run(11, 600, rec);
        const VmEvent* hit = nullptr;
        for (const VmEvent& e : t.events)
            if (e.slot == 18 && e.gp_old == 0x118734 && e.gp_new == 0x1035F0 && e.text.find("REPLACED") != std::string::npos) { hit = &e; break; }
        G.line(hit != nullptr, (hit ? strfmt("ST201 sub 11: tick %d @%04X %s", hit->tick, (unsigned)hit->at, hit->text.c_str())
                                    : std::string("ST201 sub 11: no REPLACED event for k18 118734 -> 1035F0")) +
                                   strfmt(" (start camera record %d, its sub %d)", rec, cs));
    }
    if (room == "ST201" && (sub == 19 || sub < 0)) {
        // 6: sub 19 - the fans, 8 cuts, a glide, orbits of 100 and 80 ticks, mode 6 and mode 0, fan CREATEs in two pairs
        // entered as the story enters it: flag 0/58 set (0/60 still clear) - the room start sets phase 1 and FORKs sub 19
        // into task 2 itself (@029C); the camera: the record whose sub puts the fans 111A84 in k16
        int cs = -1;
        const int rec = G.rec_creating(16, 0x111A84, &cs);
        const RoomTimeline t = G.run(19, 3600, rec, {{58, true}});
        G.out.push_back(strfmt("INFO ST201 sub 19: flags 0/58 set, start camera record %d (its sub %d); ticks %d, end: %s", rec, cs, t.end + 1, t.end_why.c_str()));
        bool r16 = false, r17 = false;
        for (const VmEvent& e : t.events) {
            r16 = r16 || (e.slot == 16 && e.gp_old == 0x111A84 && e.gp_new == 0x112074);
            r17 = r17 || (e.slot == 17 && e.gp_old == 0x111A84 && e.gp_new == 0x112A40);
        }
        std::string k16;   // what k16 went through before the fan CREATE @1190 (the evidence when it fails)
        for (const VmEvent& e : t.events) {
            if (e.at == 0x1190 && e.op == 0x23) break;
            if (e.kind == VmEvent::SECTION && e.slot == 16 && (e.op == 0x23 || e.op == 0x2F)) k16 += strfmt(" [%d t%d @%04X %s]", e.tick, e.task, (unsigned)e.at, e.text.c_str());
        }
        G.line(r16 && r17, strfmt("ST201 sub 19: k16 111A84 -> 112074 %s, k17 111A84 -> 112A40 %s (DESTROY @1188 / @118C + CREATE @1190 / @11B0 in one tick); k16 before @1190:%s", r16 ? "REPLACED" : "missing",
                                  r17 ? "REPLACED" : "missing", k16.empty() ? " nothing" : k16.c_str()));
        const int cuts[8] = {0x0DB8, 0x0E0C, 0x0E68, 0x0EA4, 0x1028, 0x10C8, 0x1204, 0x1310};
        std::string miss;
        int nc = 0;
        for (int c : cuts) {
            if (ev_at(t, c, "camera cut") >= 0) nc++;
            else miss += strfmt(" @%04X", c);
        }
        G.line(nc == 8, strfmt("ST201 sub 19: camera cuts %d of 8%s%s", nc, miss.empty() ? "" : ", missing:", miss.c_str()));
        const int gl = std::max(ev_at(t, 0x114C, "glide"), ev_at(t, 0x114C, "fly"));
        G.line(gl >= 0, gl >= 0 ? strfmt("ST201 sub 19: @114C %s", t.events[gl].text.c_str()) : std::string("ST201 sub 19: no glide at @114C"));
        std::string orb;
        bool o100 = false, o80 = false;
        for (const VmEvent& e : t.events)
            if (e.text.rfind("camera orbit ", 0) == 0) {
                const int n = atoi(e.text.c_str() + 13);
                orb += strfmt(" @%04X %d", (unsigned)e.at, n);
                o100 = o100 || n == 100;
                o80 = o80 || n == 80;
            }
        G.line(o100 && o80, strfmt("ST201 sub 19: orbits (place, ticks):%s", orb.empty() ? " none" : orb.c_str()));
        const int m6 = ev_at(t, 0x0F2C, "camera mode 6"), m0 = ev_at(t, 0x13C0, "camera back");
        G.line(m6 >= 0 && m0 >= 0, strfmt("ST201 sub 19: mode 6 @0F2C %s (tick %d), mode 0 @13C0 %s (tick %d)", m6 >= 0 ? "met" : "missing", m6 >= 0 ? t.events[m6].tick : -1,
                                          m0 >= 0 ? "met" : "missing", m0 >= 0 ? t.events[m0].tick : -1));
        const int f1 = ev_at(t, 0x1190, "CREATE"), f2 = ev_at(t, 0x11B0, "CREATE"), f3 = ev_at(t, 0x1240, "CREATE"), f4 = ev_at(t, 0x1260, "CREATE");
        const bool ord = f1 >= 0 && f2 > f1 && f3 > f2 && f4 > f3 && t.events[f3].tick > t.events[f2].tick;
        G.line(ord, strfmt("ST201 sub 19: fan CREATEs @1190 tick %d, @11B0 tick %d, then @1240 tick %d, @1260 tick %d", f1 >= 0 ? t.events[f1].tick : -1,
                           f2 >= 0 ? t.events[f2].tick : -1, f3 >= 0 ? t.events[f3].tick : -1, f4 >= 0 ? t.events[f4].tick : -1));
        std::string sc;
        for (const VmScene& s : t.scenes) sc += strfmt(" %s (sub %d, %s, ticks %d..%d)", s.id.c_str(), s.sub, s.why.c_str(), s.from, s.to);
        // P18: the scene opens at the first command that takes the camera, the letterbox or Regina and closes when all
        // three are given back; it must span sub 19's cuts and end with the camera given back @13C0
        bool spans = false;
        for (const VmScene& s : t.scenes)
            spans = spans || (m0 >= 0 && f1 >= 0 && s.from <= t.events[f1].tick && s.to >= t.events[m0].tick);
        G.line(spans, strfmt("ST201 sub 19: scene ids:%s", sc.empty() ? " none" : sc.c_str()));
    }
    if (room == "ST10A") {
        // 4: the laser fence (GIMMICK type 4): its two sections and the blink period
        int gs = -1, k0 = -1, fl = -1;
        for (const ScriptAtom& a : atoms)
            if (a.kind == ScriptAtom::OP && a.b.size() >= 8 && a.b[0] == 0x58 && a.b[2] == 4) { gs = a.sub; k0 = a.b[4]; fl = a.b[5]; break; }
        if (gs >= 0 && (sub < 0 || sub == gs || sub == 0) && k0 >= 0 && k0 + 1 < kVmSections) {
            const RoomTimeline t = G.run(gs, 400);
            int g0 = -1;
            for (const VmEvent& e : t.events)
                if (e.op == 0x58 && e.text.find("type 4") != std::string::npos) { g0 = e.tick; break; }
            std::vector<int> pat;
            bool alt = true;
            for (int q = 0; g0 >= 0 && q < 20 && g0 + q <= t.end; q++) {
                const VmState s = t.at(g0 + q);
                const bool a = s.sec[k0].shown, b = s.sec[k0 + 1].shown;
                alt = alt && a != b && s.sec[k0].alive && s.sec[k0 + 1].alive;
                pat.push_back(a ? 1 : 0);
            }
            int period = -1;
            for (int p = 1; p <= 8 && period < 0; p++) {
                bool ok = pat.size() > (size_t)p;
                for (size_t q = p; q < pat.size(); q++) ok = ok && pat[q] == pat[q - p];
                if (ok) period = p;
            }
            std::string ps;
            for (int v : pat) ps += v ? "1" : "0";
            G.line(g0 >= 0 && alt && period == 2, strfmt("ST10A sub %d: laser fence k%d / k%d (off while flag 0/%d is set) from tick %d: k%d shown %s, the pair always opposite: %s; blink period %d ticks",
                                                        gs, k0, k0 + 1, fl, g0, k0, ps.c_str(), alt ? "yes" : "no", period));
        }
    }
    if (room == "ST202" && (sub == 14 || sub < 0)) {
        // 7: sub 14 forks 16 and 18: sub 16 DESTROYs and CREATEs again; sub 18 takes the camera and hides; waits on bank 3
        // entered as the story enters it: flag 0/70 set (the opening scene sub 11 seen, so the room start does not FORK it
        // into task 1, @06FC..@0704); zone 8 / FORK @240C start sub 14 in task 1 - the studio starts it there
        const RoomTimeline t = G.run(14, 3600, 0, {{70, true}});
        G.out.push_back(strfmt("INFO ST202 sub 14: flag 0/70 set; ticks %d, end: %s", t.end + 1, t.end_why.c_str()));
        std::map<int, int> destroyed;
        std::string rec;
        bool again = false;
        int cams = 0, hides = 0;
        for (const VmEvent& e : t.events) {
            const int s = G.esub(e);
            if (s == 16 && e.kind == VmEvent::SECTION && e.text.find("DESTROY") != std::string::npos) destroyed[e.slot] = e.tick;
            if (s == 16 && e.kind == VmEvent::SECTION && e.text.find("CREATE") != std::string::npos && destroyed.count(e.slot) && !again) {
                again = true;
                rec = strfmt("k%d DESTROY at tick %d, CREATE %06X at tick %d", e.slot, destroyed[e.slot], e.gp_new, e.tick);
            }
            if (s == 18 && e.kind == VmEvent::CAMERA) cams++;
            if (s == 18 && e.kind == VmEvent::SECTION && e.text.find("HIDE") != std::string::npos) hides++;
        }
        G.line(again, strfmt("ST202 sub 14 -> sub 16: %s", again ? rec.c_str() : "no DESTROY then CREATE of one slot"));
        G.line(cams > 0 && hides > 0, strfmt("ST202 sub 14 -> sub 18: camera commands %d, hides %d", cams, hides));
        const int fl[4] = {32, 63, 33, 62};
        std::string w;
        int okn = 0;
        for (int f : fl) {
            int waits = -1, raised = -1;
            for (const VmEvent& e : t.events) {
                if (waits < 0 && e.text.find(strfmt("waits for flag 3/%d ", f)) != std::string::npos) waits = e.tick;
                if (raised < 0 && e.text.find(strfmt("flag 3/%d raised by the game's code (estimated", f)) != std::string::npos) raised = e.tick;
            }
            okn += waits >= 0 && raised > waits;
            w += strfmt(" 3/%d wait %d release %d;", f, waits, raised);
        }
        G.line(okn == 4, strfmt("ST202 sub 14: external waits (tick of the wait, tick released by ext_wait 30):%s", w.c_str()));
    }
    return G.out;
}

}  // namespace dc
