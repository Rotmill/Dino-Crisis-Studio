// 08.11.2026 (review item 26 of STUDIO_REVIEW_1101: "a timeline for scenes - the camera's shots, the actors' moves, the waits -
// with a preview in the view"): the Script sheet's picked event run tick by tick by the room VM (room_vm.h) as Display's Script
// runs it - the room start first, then the event's subroutine, with the flags of the room state picked and Display's Wait ticks.
// Its commands and those of the subroutines it starts (0x01), continues as (0x05) or runs (0x0F) go on lanes: Camera (where the
// script holds the camera, its cuts; the room's camera changes thin), an actor each (Regina first), Wait (a Wait n is a bar of n
// ticks - its end drags n; a wait the game's code ends stands Wait ticks), Text (a message until its wait ends), Other (sounds,
// effects, pieces, flags, tasks). A key picks its line in the list (a line of another event opens that event); the playhead puts
// the actors and the camera of its tick in the view, Camera view looks through the game's camera there. Keys after a wait the
// game's code ends are hollow (~: the time is a guess). The room's pieces at the tick - Display's Script.
// 08.11.2026 (S22b2, D8 "one timeline"): the run is Display's Script's (scr_fresh; what runs there is the event's subroutine -
// run_sync) and the playhead is its tick (scr_tick_; Play - scr_advance in frame(), on any page; Play here stops at the event's end)
// 10.11.2026 (S37g, the player: "the timeline cannot be scaled ... to show five seconds over the whole length"): the strip shows a
// part of the event - the wheel over the lanes zooms about the mouse (Ctrl: finer), Shift+wheel and a right or middle drag move
// it along, the bar under the lanes shows it in the whole event (its middle drags it along, its ends zoom, a double click - the
// whole event); the ruler goes down to tenths of a second, the playhead put out of the part brings it there
#include <imgui.h>
#include <imgui_internal.h>   // (S37g) SetItemKeyOwner: the wheel over the lanes zooms, it does not scroll the strip's window

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "i18n.h"
#include "placement.h"
#include "scn_ops.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

enum Lane { L_CAM, L_ACTOR, L_WAIT, L_TEXT, L_OTHER };

std::string key_of(const ScriptAtom& a) { return a.old >= 0 ? strfmt("@%04X", (unsigned)a.old) : strfmt("#%d", a.nid); }

int lane_of(const VmEvent& e) {
    switch (e.kind) {
    case VmEvent::CAMERA: return L_CAM;
    case VmEvent::ACTOR: return e.slot >= 0 && e.slot < kVmActors ? L_ACTOR : L_OTHER;
    case VmEvent::WAIT: return L_WAIT;
    case VmEvent::TEXT: return L_TEXT;
    default: return L_OTHER;
    }
}

// a Wait n's n (0x02), -1 - not one
int frames_of(const std::vector<ScriptAtom>& at, int i) {
    if (i < 0 || i >= (int)at.size() || at[i].kind != ScriptAtom::OP || at[i].b.size() < 4 || at[i].b[0] != 0x02) return -1;
    return (int)le16(&at[i].b[2]);
}

// the events the timeline shows: of the event's commands, and the camera's visible ones of any task (its cuts)
bool shown_ev(int from, int to, const std::set<int>& mine, const VmEvent& e) {
    if (e.tick < from || e.tick > to) return false;
    return mine.count(e.atom) > 0 || (e.kind == VmEvent::CAMERA && e.visible);
}

std::string actor_name(int slot, int kind) {
    if (slot == 10) return T("Regina", "Регина");
    const std::string k = kind >= 0 ? actor_label(enemy_kind_name(kind)) : std::string(T("Actor", "Актёр"));
    return strfmt("%s %d", k.c_str(), slot);
}

// 11.11.2026 (S38g): an actor's event on its rows - 0 Transform (MOVE_BY, ROTATE_BY, PLACE, TURN, ACT, ROUTE, a SET or CALC of its
// place or turn: fields 3-8), 1 Motion (ANIMATE 0x24), 2 Other (created, removed, shown, hidden, its flags, given back, its head,
// the stage's roster)
int part_of(const VmEvent& e) {
    switch (e.op) {
    case 0x31: case 0x33: case 0x36: case 0x37: case 0x3A: case 0x5A: return 0;
    case 0x24: return 1;
    case 0x2A: case 0x2B: {
        const size_t p = e.text.find(" field ");
        const int f = p == std::string::npos ? -1 : atoi(e.text.c_str() + p + 7);
        return f >= 3 && f <= 8 ? 0 : 2;
    }
    default: return 2;
    }
}

// (S38g) the motion record at a RAM address among a file's sets: its set and number
bool motion_rec(const FileContent* c, uint32_t addr, int& set, int& num) {
    addr &= 0x1FFFFFu;
    if (!c || !addr) return false;
    for (size_t s = 0; s < c->motion_sets.size(); s++)
        for (size_t k = 0; k < c->motion_sets[s].motions.size(); k++)
            if (((c->motion_sets[s].block_dest + c->motion_sets[s].motions[k].hdr) & 0x1FFFFFu) == addr) {
                set = (int)s;
                num = (int)k;
                return true;
            }
    return false;
}

// (S38g) a word at a RAM address of a file's blocks (as ui_cams.cpp ram_u32)
bool ram_word(const FileContent& c, uint32_t addr, uint32_t& v) {
    addr &= 0x1FFFFFu;
    for (const RamBlock& b : c.blocks) {
        const uint32_t d = b.dest & 0x1FFFFFu;
        if (addr >= d && addr + 4 <= d + b.data.size()) {
            memcpy(&v, b.data.data() + (addr - d), 4);
            return true;
        }
    }
    return false;
}

}  // namespace

// 11.11.2026 (S37v) for Display's timeline (ui_script_vm.cpp scr_timeline): the lane of an event (0 the camera, 1 an actor, 2 Wait,
// 3 Text, 4 Other), an actor's name, the tick the bar of event k ends (Wait n: n frames on; a wait the game's code ends: its end; a
// message: its wait's end; -1 no bar)
int tl_lane_of(const VmEvent& e) { return lane_of(e); }

std::string tl_actor_name(int slot, int kind) { return actor_name(slot, kind); }

int tl_bar_end(const RoomTimeline& tl, int k, int t1, const std::vector<ScriptAtom>& atoms) {
    const VmEvent& e = tl.events[k];
    if (e.kind == VmEvent::WAIT && e.op == 0x02) {
        const int n = frames_of(atoms, e.atom);
        return n > 0 ? e.tick + n : -1;
    }
    const bool msg = e.kind == VmEvent::TEXT, gwait = e.kind == VmEvent::WAIT && e.text.rfind("waits", 0) == 0;
    if (!msg && !gwait) return -1;
    for (int j = k + 1; j < (int)tl.events.size() && tl.events[j].tick <= t1 + 1800; j++) {
        const VmEvent& f = tl.events[j];
        if (f.task != e.task || f.kind != VmEvent::WAIT) continue;
        if (msg && f.text.rfind("the message", 0) == 0) return f.tick;
        if (gwait && f.atom == e.atom && f.text.rfind("waits", 0) != 0) return f.tick;
    }
    return -1;
}

// 11.11.2026 (S38g) for both timelines: an actor's event on its rows when the actor's row is open (0 Transform, 1 Motion, 2 Other),
// -1 - not an actor's
int tl_actor_part(const VmEvent& e) { return lane_of(e) == L_ACTOR ? part_of(e) : -1; }

// 13.11.2026 (S54) for Display's timeline, the one player now: a Wait n's n (-1 not one), a command's key (its line on the Script page)
int tl_wait_frames(const std::vector<ScriptAtom>& at, int i) { return frames_of(at, i); }

std::string tl_key_of(const ScriptAtom& a) { return key_of(a); }

// 13.12.2026 (S125): the Script page's Timeline is Display's now - the keys it shows of the event picked, as here (shown_ev)
bool tl_shown_ev(int from, int to, const std::set<int>& mine, const VmEvent& e) { return shown_ev(from, to, mine, e); }

// (S38g) the word a Motion bar shows - the motion's name as the script's lines name it (the catalog's, else "<set>_NN"), or
// walking, running, stepping back; tip - what it is and how it plays
std::string App::tl_motion_word(Loaded& L, const FileContent* core, const VmSpan& s, std::string* tip) {
    if (s.play >= 2) {
        const char* w = s.play == 2 ? "walking" : s.play == 3 ? "running" : "stepping back";
        if (tip) *tip = strfmt("%s: its kind's own motion while the script moves it", w);
        return w;
    }
    const uint32_t mv = (uint32_t)s.motion;
    uint32_t addr = mv;
    int li = -1;   // a number of its spawn's motion list
    if (mv < 0x80000000u) {
        li = (int)mv;
        if (!s.mlist || li >= 64 || !ram_word(L.c, s.mlist + 4u * mv, addr)) addr = 0;
    }
    const FileContent* fc = nullptr;
    int set = -1, num = -1;
    if (addr && motion_rec(&L.c, addr, set, num)) fc = &L.c;
    else if (addr && motion_rec(core, addr, set, num)) fc = core;
    std::string w;
    if (fc) {
        const int lm = lib_.ready.load() ? lib_.motion_at(fc->file, set, num) : -1;
        w = lm >= 0 && lm < (int)lib_.motions.size() ? lib_.motions[lm].name : strfmt("%s_%02d", fc->motion_sets[set].name.c_str(), num);
    } else
        w = li >= 0 ? strfmt("list %d", li) : strfmt("%08X", mv);
    if (tip) {
        std::string t = w;
        if (fc) {
            int hold = 0;
            for (const MotionKey& k : fc->motion_sets[set].motions[num].keys) hold += k.hold;
            t += strfmt(" (%s's set %d motion %d, %.1f s; record %08X", fc == core ? "CORE" : "the room", set, num, hold / 30.0, addr | 0x80000000u);
        } else
            t += strfmt(" (%s: not in the room or CORE", li >= 0 ? strfmt("its list's %08X", addr).c_str() : strfmt("%08X", mv).c_str());
        if (li >= 0) t += strfmt(", number %d of its motion list", li);
        t += "): ";
        t += s.mflags & 0x20 ? "stopped at its start frame" : s.mflags & 1 ? "looped" : "once, its last frame held";
        if (s.mflags & 2) t += ", backwards";
        if (s.mflags & 4) t += ", double speed";
        if (s.mflags & 8) t += ", half speed";
        *tip = t;
    }
    return w;
}

// (S38g) the stretches of a run and their words: kept for the last two runs drawn (the words again once the catalog is in)
const App::TlSpans& App::tl_spans(Loaded& L, const std::shared_ptr<const RoomTimeline>& tl) {
    TlSpans* x = nullptr;
    for (TlSpans& q : tl_spans_)
        if (!q.run.expired() && !q.run.owner_before(tl) && !tl.owner_before(q.run)) x = &q;
    const bool lib = lib_.ready.load();
    if (!x) {
        x = tl_spans_[0].used <= tl_spans_[1].used ? &tl_spans_[0] : &tl_spans_[1];
        x->run = tl;
        x->s = tl ? room_spans(*tl) : VmSpans();
        x->lib = !lib;   // its words below
    }
    x->used = ImGui::GetFrameCount();
    if (x->lib != lib) {
        x->lib = lib;
        const FileContent* core = side_content("CORE.DAT");
        for (int n = 0; n < kVmActors; n++) {
            const std::vector<VmSpan>& V = x->s.play[n];
            x->word[n].assign(V.size(), std::string());
            x->tip[n].assign(V.size(), std::string());
            for (size_t i = 0; i < V.size(); i++) x->word[n][i] = tl_motion_word(L, core, V[i], &x->tip[n][i]);
        }
    }
    return *x;
}

bool App::scn_tl_fresh(Loaded& L) {
    RoomEdit& E = L.ed;
    auto ok = [&]() {
        return L.c.is_room && L.c.room.script_size && E.scn_err.empty() && E.scn_ev >= 0 && E.scn_ev < (int)E.scn.regions.size() &&
               !E.scn.regions[E.scn_ev].subs.empty();
    };
    auto none = [&]() {
        stl_.tl.reset();
        stl_.f = nullptr;
        return false;
    };
    if (!ok()) return none();
    // 08.11.2026 (S22b2, D8): the run is Display's Script's - what runs there is the event's subroutine (run_sync in scr_fresh)
    if (!scr_fresh(L) || !scr_.tl || !ok()) return none();
    {
        const std::vector<int>& subs = E.scn.regions[E.scn_ev].subs;
        if (std::find(subs.begin(), subs.end(), scr_.tl->opt.start_sub) == subs.end()) {   // Display runs a routine of no event: this one's
            scr_start_ = subs[0];
            scr_tick_ = 0;
            scr_scene_ = -1;
            scr_play_ = false;
            if (!scr_fresh(L) || !scr_.tl || !ok()) return none();
        }
    }
    const std::string sig = scr_.sig + strfmt("|ev%d", E.scn_ev);
    if (stl_.f == L.c.file && stl_.sig == sig && stl_.tl == scr_.tl) return true;
    // 23.12.2026 (S188, the player in ST404: "there is one main cutscene there... and all of it is split into several separate
    // pieces"): an event that is a piece of a cutscene - its Timeline is that whole cutscene, every key of it, the playhead at the piece
    int piece = -1;
    if (scr_.tl->opt.by >= 0) {
        const auto it = scr_.tl->ran.find(scr_.tl->opt.start_sub);
        if (it != scr_.tl->ran.end() && it->second.scene >= 0 && it->second.scene < (int)scr_.tl->scenes.size()) piece = it->second.scene;
    }
    const bool same = stl_.f == L.c.file && stl_.ev == E.scn_ev && (stl_.piece >= 0) == (piece >= 0);
    ScnTl r;
    r.piece = piece;
    r.f = L.c.file;
    r.sig = sig;
    r.ev = E.scn_ev;
    r.tl = scr_.tl;
    r.ms = scr_.ms;
    r.sub = r.tl->opt.start_sub;
    // the event's commands and those of the subroutines it starts, continues as or runs - all the way down
    std::map<int, int> region_of;
    for (int g = 0; g < (int)E.scn.regions.size(); g++)
        for (int k : E.scn.regions[g].subs) region_of[k] = g;
    std::vector<int> todo = {E.scn_ev};
    if (piece >= 0) {   // (S188) and of the routine that takes the cutscene
        const auto it = region_of.find(r.tl->scenes[(size_t)piece].sub);
        if (it != region_of.end()) todo.push_back(it->second);
    }
    std::set<int> seen, subs;
    while (!todo.empty()) {
        const int g = todo.back();
        todo.pop_back();
        if (!seen.insert(g).second) continue;
        const ScnRegion& R = E.scn.regions[g];
        subs.insert(R.subs.begin(), R.subs.end());
        for (int i = R.first; i < R.end && i < (int)E.scn_atoms.size(); i++) {
            r.mine.insert(i);
            const ScriptAtom& a = E.scn_atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.size() < 4 || (a.b[0] != 0x01 && a.b[0] != 0x05 && a.b[0] != 0x0F)) continue;
            const auto it = region_of.find((int)(int16_t)le16(&a.b[2]));
            if (it != region_of.end()) todo.push_back(it->second);
        }
    }
    const RoomTimeline& tl = *r.tl;
    r.began = r.sub == 0 || tl.sub_tick >= 0;
    r.from = r.sub == 0 ? 0 : std::max(0, tl.sub_tick);
    // its end: the last thing the event's own lines do (a Wait to its end; a line done over and over - more than 12 times, a
    // loop - stretches it no more) and the scenes of its subroutines to their ends; with no scene, the first pass of the lines of
    // the subroutines it starts, 20 s at most past its own (a routine that runs on and on - a fan, a light, an idle walk - not more)
    const ScnRegion& G0 = E.scn.regions[E.scn_ev];
    int last = r.from, last_sub = r.from;
    std::map<int, int> times;
    for (const VmEvent& e : tl.events) {
        if (e.tick < r.from || !r.mine.count(e.atom)) continue;
        const bool own = e.atom >= G0.first && e.atom < G0.end;
        if (++times[e.atom] > (own ? 12 : 1)) continue;
        const int n = e.kind == VmEvent::WAIT && e.op == 0x02 ? std::max(0, frames_of(E.scn_atoms, e.atom)) : 0;
        (own ? last : last_sub) = std::max(own ? last : last_sub, e.tick + n);
    }
    bool scene = false;
    for (const VmScene& s : tl.scenes)
        if (s.from >= r.from && s.from <= last + 1800 && subs.count(s.sub)) {
            last = std::max(last, s.to);
            scene = true;
        }
    if (!scene) last = std::max(last, std::min(last_sub, last + 600));
    if (piece >= 0) {   // (S188)
        r.from = std::min(r.from, tl.scenes[(size_t)piece].from);
        last = tl.scenes[(size_t)piece].to;
    }
    r.to = std::clamp(std::max(last + 15, r.from + 60), r.from, std::max(r.from, tl.end));
    for (const VmEvent& e : tl.events)   // the actors of the lanes: their kinds where they first act
        if (lane_of(e) == L_ACTOR && shown_ev(r.from, r.to, r.mine, e) && r.mine.count(e.atom) && !r.kind.count(e.slot))
            r.kind[e.slot] = e.slot == 10 ? -1 : tl.at(e.tick).act[e.slot].kind;
    stl_ = std::move(r);
    stl_st_tick_ = -1;
    stl_cam_tick_ = -1;
    stl_drag_ = -1;
    if (piece >= 0 && !same && stl_want_tick_ < 0) {   // (S188) a piece picked: where it begins
        scr_tick_ = std::clamp(tl.sub_tick, stl_.from, stl_.to);
        scr_play_ = false;
    }
    if (scr_tick_ < stl_.from || scr_tick_ > stl_.to) {   // the playhead into the event (past the end of the same one - its end)
        scr_tick_ = same && scr_tick_ > stl_.to ? stl_.to : stl_.from;
        scr_play_ = false;
    }
    if (stl_want_tick_ >= 0) {   // a key of a subroutine the event starts opened its event: the playhead stays on that key
        scr_tick_ = std::clamp(stl_want_tick_, stl_.from, stl_.to);
        stl_want_tick_ = -1;
    }
    scr_jump_ = false;   // Display keeps this tick (not its cutscene's first)
    return true;
}

const VmState* App::stl_state() {
    if (!stl_.tl) return nullptr;
    if (stl_.tl == scr_.tl) return scr_state(scr_tick_);   // 08.11.2026 (S22b2): Display's run - its state at the tick
    const int t = std::clamp(scr_tick_, 0, stl_.tl->end);
    if (stl_st_tick_ != t) {
        stl_st_ = stl_.tl->at(t);
        stl_st_tick_ = t;
    }
    return &stl_st_;
}

void App::stl_camera(bool on) {
    if (on && !stl_look_saved_) {
        v3d_.eye_mm(stl_look_);
        v3d_.target_mm(stl_look_ + 3);
        stl_look_[6] = v3d_.fovy;
        stl_look_saved_ = true;
    }
    if (!on && stl_look_saved_) {
        v3d_.look_from(stl_look_, stl_look_ + 3);
        v3d_.fovy = stl_look_[6];
        stl_look_saved_ = false;
    }
    stl_cam_ = on;
    stl_cam_tick_ = -1;
}

void App::stl_pick(Loaded& L, int ei) {
    if (!stl_.tl || ei < 0 || ei >= (int)stl_.tl->events.size()) return;
    const VmEvent& e = stl_.tl->events[ei];
    scr_tick_ = std::clamp(e.tick, stl_.from, stl_.to);
    scr_play_ = false;
    scr_jump_ = false;
    RoomEdit& E = L.ed;
    if (!stl_.mine.count(e.atom) || e.atom < 0 || e.atom >= (int)E.scn_atoms.size()) return;
    const std::string key = key_of(E.scn_atoms[e.atom]);
    const ScnRegion& G = E.scn.regions[E.scn_ev];
    if (e.atom >= G.first && e.atom < G.end) {
        E.scn_sel = key;
        scn_scroll_ = true;
        scenario_refresh(L);
        return;
    }
    for (const ScnRegion& R : E.scn.regions)   // a line of a subroutine the event starts: that event, the line in it
        if (e.atom >= R.first && e.atom < R.end && !R.subs.empty()) {
            scn_sub_req_ = R.subs[0];
            scn_sel_req_ = key;
            scn_scroll_ = true;
            stl_want_tick_ = e.tick;
        }
}

bool App::stl_wait_set(Loaded& L, int atom, int frames) {
    RoomEdit& E = L.ed;
    if (frames_of(E.scn_atoms, atom) < 0) return false;
    frames = std::clamp(frames, 1, 65535);
    if (frames_of(E.scn_atoms, atom) == frames) return false;
    put16(&E.scn_atoms[atom].b[2], (uint16_t)frames);
    E.hist_next = strfmt(T("Wait %d frames", "Ждать %d кадров"), frames);
    return scenario_commit(L);
}

bool App::scn_timeline(Loaded& L) {
    RoomEdit& E = L.ed;
    const float y_start = ImGui::GetCursorPosY();
    bool committed = false;
    float grown_h = 0;   // (S22f) how much taller the rows were drawn than their own height (a tall strip or window)
    auto done = [&]() {
        stl_h_ = ImGui::GetCursorPosY() - y_start - grown_h;
        return committed;
    };
    if (!scn_tl_fresh(L)) {
        ImGui::TextDisabled("%s", T("Pick an event of the script", "Выбери событие скрипта"));
        stl_row_x1_ = ImGui::GetItemRectMax().x;   // (S22f) the right end of the first row: the dock's name and Pop out right of it
        return done();
    }
    if (!stl_.began) {
        ImGui::TextDisabled("%s", T("Not in this run: the room start (with the flags of the state picked) never starts it",
                                    "Не в этом прогоне: начало комнаты (с флагами выбранного состояния) его не запускает"));
        stl_row_x1_ = ImGui::GetItemRectMax().x;
        return done();
    }
    const std::shared_ptr<const RoomTimeline> keep = stl_.tl;   // a commit below runs it anew next frame
    const RoomTimeline& tl = *keep;
    const int t0 = stl_.from, t1 = stl_.to, nt = std::max(1, t1 - t0 + 1);
    ImGuiIO& io = ImGui::GetIO();
    // 08.11.2026 (S22b2): the playhead and Play are Display's Script's (scr_tick_, scr_play_; scr_advance moves it on in frame()):
    // Play here stops at the event's end; Display may put the tick out of this event - shown dim then, at its edge
    // Play, to the start, a tick back and on, to the end (16.11.2026, S69: tl_transport of ui_script_vm.cpp - the same buttons
    // as Display's timeline; Play stops at the event's end), the time, Camera view
    tl_transport("stl", t0, t1, tl.end, {}, t1, false);
    ImGui::SameLine();
    const bool out = scr_tick_ < t0 || scr_tick_ > t1;   // Display put the playhead out of this event
    if (out) ImGui::TextDisabled("tick %d, %s this event", scr_tick_, scr_tick_ < t0 ? "before" : "after");
    else ImGui::Text("%.1f / %.1f s", (scr_tick_ - t0) / 30.0, (t1 - t0) / 30.0);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text(T("Tick %d of the run (30 a second): the room start from tick 0, this event from tick %d",
                      "Такт %d прогона (30 в секунду): начало комнаты с такта 0, это событие с такта %d"),
                    scr_tick_, t0);
        ImGui::TextDisabled("%s", "The same run and tick as Edit Mesh's Script");
        ImGui::EndTooltip();
    }
    const VmState* st = stl_state();
    if (st && st->estimated) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.3f, 1), "~");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Before this a wait the game's code ends (an actor arriving, a voice, a message) stood Wait ticks:\n"
                                      "the time from there is a guess",
                                      "Раньше ожидание, которое заканчивает код игры (актёр дошёл, голос, сообщение), простояло Wait тактов:\n"
                                      "время дальше - догадка"));
    }
    ImGui::SameLine();
    bool cv = stl_cam_;
    if (checkbox(T("Camera view###stlcam", "Вид камеры###stlcam"), &cv)) stl_camera(cv);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The view looks through the game's camera at the playhead\n(off: the view comes back)",
                                  "Вид смотрит камерой игры на такте\n(выкл.: вид возвращается)"));
    // 11.11.2026 (S37q): the actors' models in the view (one switch with Model on Cameras)
    ImGui::SameLine();
    bool mdl = fig_models();
    if (checkbox(T("Models###stlmodels", "Модели###stlmodels"), &mdl)) fig_models_put(mdl);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The actors' models at the playhead, in the motions the script plays\n(off: markers - a post, a ring)",
                                  "Модели актёров на такте, в движениях скрипта\n(выкл.: метки - столбик, кольцо)"));
    ImGui::SameLine();
    scene_lamps_box("###stllamps");   // 25.12.2026 (S193)
    // 11.11.2026 (S38e): the room's placed actors in their rest pose beside the script's - off by default
    ImGui::SameLine();
    bool pla = placed_actors();
    if (checkbox(T("Placed actors###stlplaced", "Расставленные###stlplaced"), &pla)) placed_actors_put(pla);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The room's actors where Actors places them, in their rest pose, beside the script's\n(off: only the script's actors)",
                                  "Актёры комнаты там, где их ставит Actors, в исходной позе, рядом с актёрами скрипта\n(выкл.: только актёры скрипта)"));
    stl_row_x1_ = ImGui::GetItemRectMax().x;   // (S22f) the right end of the first row
    if (stl_cam_ && stl_cam_tick_ != scr_tick_ && scr_tick_ >= 0 && scr_tick_ < (int)tl.cams.size()) {
        const VmCamera& c = tl.cams[scr_tick_];
        float e[3] = {c.eye[0], c.eye[1], c.eye[2]}, t[3] = {c.target[0], c.target[1], c.target[2]};
        if (const VmState* sn = stl_state()) scr_room_cam(L, *sn, e, t);   // 02.12.2026 (S97): a moving camera of the room after Regina
        if (e[0] != t[0] || e[1] != t[1] || e[2] != t[2]) v3d_.game_cam(e, t, (float)c.h);
        stl_cam_tick_ = scr_tick_;
    }
    // the lanes: Camera, the actors (Regina first), Wait, Text, Other
    struct Row {
        int lane, slot, part;   // (S38g) part: an actor's open row - 0 Transform, 1 Motion, 2 Other; -1 its own (or not an actor's)
        std::string name;
    };
    std::vector<Row> rows = {{L_CAM, -1, -1, T("Camera", "Камера")}};
    std::set<int> slots;
    bool has[5] = {};
    std::vector<int> evs;
    for (int i = 0; i < (int)tl.events.size(); i++) {
        const VmEvent& e = tl.events[i];
        if (!shown_ev(stl_.from, stl_.to, stl_.mine, e)) continue;
        evs.push_back(i);
        const int ln = lane_of(e);
        has[ln] = true;
        if (ln == L_ACTOR) slots.insert(e.slot);
    }
    auto actor_rows = [&](int s, const std::string& name) {   // (S38g) open: its rows Transform, Motion, Other under it
        rows.push_back({L_ACTOR, s, -1, name});
        if (!tl_open_.count(s)) return;
        rows.push_back({L_ACTOR, s, 0, T("Transform", "Трансформ")});
        rows.push_back({L_ACTOR, s, 1, T("Motion", "Движение")});
        rows.push_back({L_ACTOR, s, 2, T("Other", "Прочее")});
    };
    if (slots.count(10)) actor_rows(10, actor_name(10, -1));
    for (int s : slots)
        if (s != 10) actor_rows(s, actor_name(s, stl_.kind.count(s) ? stl_.kind.at(s) : -1));
    if (has[L_WAIT]) rows.push_back({L_WAIT, -1, -1, T("Wait", "Ожидание")});
    if (has[L_TEXT]) rows.push_back({L_TEXT, -1, -1, T("Text", "Текст")});
    if (has[L_OTHER]) rows.push_back({L_OTHER, -1, -1, T("Other", "Прочее")});
    auto head_of = [&](int s) {   // (S38g) an actor's own row
        for (int r = 0; r < (int)rows.size(); r++)
            if (rows[r].lane == L_ACTOR && rows[r].slot == s && rows[r].part < 0) return r;
        return 0;
    };
    auto row_of = [&](const VmEvent& e) {   // (S38g) an open actor's event: its part's row
        const int ln = lane_of(e), pt = ln == L_ACTOR && tl_open_.count(e.slot) ? part_of(e) : -1;
        for (int r = 0; r < (int)rows.size(); r++)
            if (rows[r].lane == ln && (ln != L_ACTOR || (rows[r].slot == e.slot && rows[r].part == pt))) return r;
        return 0;
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = std::max(80.0f, ImGui::GetContentRegionAvail().x);
    const float th = ImGui::GetTextLineHeight(), rh0 = std::floor(th + 5), rul = std::floor(th + 2);
    const float nw = std::floor(std::min(110.0f, W * 0.28f));
    const int nr = (int)rows.size();
    const float hb = 7;   // (S37g) the bar under the lanes: the part of the event shown
    // 08.11.2026 (S22f): the strip at the bottom or its own window taller - the rows taller with it (up to twice their own); the
    // keys, the bars and the camera's band keep their size in the middle of a row
    const float rh = std::floor(std::clamp((ImGui::GetContentRegionAvail().y - rul - 4 - hb - 2) / (float)std::max(1, nr), rh0, rh0 * 2));
    const float mid = (rh - rh0) * 0.5f;   // a thing of a row of its own height: this much lower
    grown_h = (rh - rh0) * (float)nr;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float x0 = p0.x + nw, sw = std::max(10.0f, W - nw - 6), top = p0.y + rul, yb = top + rh * nr + 2, H = rul + rh * nr + 2 + hb + 2;
    // 10.11.2026 (S37g, the player: "the timeline cannot be scaled ... 115 seconds shown; to show five seconds over the whole
    // length"): the part of the event shown - vb its first tick, vn its span in ticks (stl_vb_ from the event's start, stl_vn_ 0 -
    // the whole event; another event opens whole). The wheel over the lanes zooms about the mouse (Ctrl: finer), Shift+wheel
    // and a right or middle drag move it along; the bar under the lanes shows it in the whole event: its middle drags it along,
    // its ends zoom, a double click - the whole event. The playhead put out of it brings it there; a drag past its ends moves it
    const std::string vsig = strfmt("%p/%d/%d", (const void*)stl_.f, stl_.ev, stl_.sub);
    if (vsig != stl_v_sig_) {
        stl_v_sig_ = vsig;
        stl_vb_ = stl_vn_ = 0;
        stl_bar_ = stl_pan_ = -1;
    }
    const double vmin = std::min(15.0, (double)nt);   // half a second at the most
    double vb = t0, vn = nt;
    auto v_fix = [&]() {   // the part kept in the event; vb, vn of it
        if (stl_vn_ <= 0 || stl_vn_ >= nt - 1e-6) stl_vn_ = stl_vb_ = 0;
        else {
            stl_vn_ = std::max(stl_vn_, vmin);
            stl_vb_ = std::clamp(stl_vb_, 0.0, nt - stl_vn_);
        }
        vb = t0 + stl_vb_;
        vn = stl_vn_ > 0 ? stl_vn_ : (double)nt;
    };
    v_fix();
    auto x_of = [&](double t) { return x0 + sw * (float)((t - vb) / vn); };
    auto tk_of = [&](float x) { return vb + (double)(x - x0) / sw * vn; };   // the tick (and its fraction) at x
    auto t_of = [&](float x) { return std::clamp((int)std::floor(tk_of(x)), t0, t1); };
    auto bar_at = [&](float& a, float& b) {   // the part on the bar (drawn at least 14 px wide)
        const float ta = x0 + sw * (float)(stl_vb_ / nt), tb = x0 + sw * (float)((stl_vb_ + vn) / nt), c = (ta + tb) * 0.5f;
        a = std::min(ta, c - 7);
        b = std::max(tb, c + 7);
    };
    auto bar_part = [&](float x) {   // 1 its left end, 2 its right end, 0 the rest (the part itself or past it)
        float a, b;
        bar_at(a, b);
        const float da = std::fabs(x - a), db = std::fabs(x - b);
        return std::min(da, db) > 4 ? 0 : da < db ? 1 : 2;
    };
    ImGui::InvisibleButton("###stl", ImVec2(W, H));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), pressed = ImGui::IsItemActivated();
    const bool hov_slow = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
    const ImVec2 m = io.MousePos;
    const bool on_lanes = hov && m.x >= x0 - 6;   // the lanes, the ruler, the bar (not the names)
    if (on_lanes) {   // (S37g) the wheel there is the strip's, not the scroll of its window
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
    }
    const int mrow = (int)std::floor((m.y - top) / rh);
    const bool on_bar = hov && m.y >= yb - 2 && m.y <= yb + hb + 3 && m.x >= x0 - 4 && m.x <= x0 + sw + 4;
    if (on_lanes) {
        const float wz = io.KeyShift ? 0.0f : io.MouseWheel, wa = io.MouseWheelH + (io.KeyShift ? io.MouseWheel : 0.0f);
        if (wz != 0) {   // zoom about the tick under the mouse
            const double at = tk_of(std::clamp(m.x, x0, x0 + sw));
            const double n2 = std::clamp(vn * std::pow(io.KeyCtrl ? 1.05 : 1.25, (double)-wz), vmin, (double)nt);
            stl_vb_ = at - t0 - (at - vb) * n2 / vn;
            stl_vn_ = n2;
            v_fix();
        }
        if (wa != 0 && stl_vn_ > 0) {   // along: a tenth of the part a step (up - earlier)
            stl_vb_ -= wa * vn * 0.1;
            v_fix();
        }
        if (!act && stl_pan_ < 0)
            stl_pan_ = ImGui::IsMouseClicked(ImGuiMouseButton_Right) ? ImGuiMouseButton_Right
                     : ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ? ImGuiMouseButton_Middle : -1;
    }
    if (stl_pan_ >= 0) {   // a right or middle drag moves it along
        if (!ImGui::IsMouseDown(stl_pan_)) stl_pan_ = -1;
        else if (io.MouseDelta.x != 0 && stl_vn_ > 0) {
            stl_vb_ -= io.MouseDelta.x / sw * vn;
            v_fix();
        }
    }
    // the playhead put out of the part (Play, |<, >|, a key, Display's list) brings the part there: Play - a page on, else the
    // playhead in its middle
    if (stl_vn_ > 0 && scr_tick_ != stl_v_tick_ && scr_tick_ >= t0 && scr_tick_ <= t1 && !stl_scrub_ &&
        (scr_tick_ + 0.5 < vb || scr_tick_ + 0.5 > vb + vn)) {
        stl_vb_ = scr_tick_ - t0 - (scr_play_ ? vn * 0.05 : vn * 0.5);
        v_fix();
    }
    stl_v_tick_ = scr_tick_;
    // the lanes' clip: the part's ends (the event's start or end - as far as the strip goes)
    const float cl0 = stl_vb_ > 0 ? x0 : x0 - 7, cl1 = stl_vn_ > 0 && stl_vb_ + stl_vn_ < nt - 1e-6 ? x0 + sw : p0.x + W;
    const bool in_lanes = m.x >= cl0 - 4 && m.x <= cl1 + 4;
    stl_geo_[0] = x0;
    stl_geo_[1] = sw;
    stl_geo_[2] = top;
    stl_geo_[3] = rh;
    stl_geo_[4] = yb;
    tl_dbg_[0][0] = p0.x + 30;   // (S38g) --stl-probe: a name's x, the rows' top, a row's height; the rows and their keys drawn
    tl_dbg_[0][1] = top;
    tl_dbg_[0][2] = rh;
    tl_dbg_rows_[0].clear();
    for (const Row& rw : rows) tl_dbg_rows_[0].push_back({rw.lane, rw.slot, rw.part, 0});
    dl->PushClipRect(p0, ImVec2(p0.x + W, p0.y + H), true);
    for (int r = 0; r < nr; r++) {
        const float y = top + rh * r;
        dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(x0 + sw, y + rh), r % 2 ? IM_COL32(255, 255, 255, 7) : IM_COL32(255, 255, 255, 15));
        const bool reg = rows[r].lane == L_ACTOR && rows[r].slot == 10, sub = rows[r].lane == L_ACTOR && rows[r].part >= 0;
        const ImU32 nc = reg ? IM_COL32(150, 225, 120, sub ? 190 : 255) : sub ? IM_COL32(175, 175, 185, 220) : IM_COL32(205, 205, 210, 255);
        dl->PushClipRect(ImVec2(p0.x, y), ImVec2(x0 - 4, y + rh), true);
        float tx = p0.x + 4;
        if (rows[r].lane == L_ACTOR && rows[r].part < 0) {   // (S38g) its arrow: right - one row, down - its rows open
            const bool open = tl_open_.count(rows[r].slot) > 0, lit = hov && mrow == r && m.x < x0 - 8;
            const float ax = p0.x + 8, ay = y + 2 + mid + th * 0.5f, a = std::floor(th * 0.3f);
            const ImU32 ac = lit ? IM_COL32(255, 255, 255, 255) : IM_COL32(170, 170, 180, 220);
            if (open) dl->AddTriangleFilled(ImVec2(ax - a, ay - a * 0.6f), ImVec2(ax + a, ay - a * 0.6f), ImVec2(ax, ay + a * 0.8f), ac);
            else dl->AddTriangleFilled(ImVec2(ax - a * 0.6f, ay - a), ImVec2(ax - a * 0.6f, ay + a), ImVec2(ax + a * 0.8f, ay), ac);
            tx = p0.x + 14;
        } else if (sub)
            tx = p0.x + 22;
        dl->AddText(ImVec2(tx, y + 2 + mid), nc, rows[r].name.c_str());
        dl->PopClipRect();
    }
    dl->PushClipRect(ImVec2(cl0, p0.y), ImVec2(cl1, top + rh * nr), true);
    // the ruler: seconds from the event's start (S37g: zoomed in - down to tenths of one)
    {
        const double px_t = sw / vn;   // pixels of a tick
        static const int steps[] = {3, 6, 15, 30, 60, 150, 300, 600, 900, 1800, 3600, 9000};   // 0.1 s .. 5 min
        auto lab_of = [](int s, int step) { return step % 30 ? strfmt("%.1f s", s / 30.0) : strfmt("%d s", s / 30); };
        const int last = std::min(t1 - t0, (int)std::ceil(vb - t0 + vn));
        int lab = 9000, minor = 0;
        for (int s : steps)
            if (px_t * s >= ImGui::CalcTextSize(lab_of(last - last % s, s).c_str()).x + 14) {
                lab = s;
                break;
            }
        for (int s : steps)
            if (lab % s == 0 && px_t * s >= 6) {
                minor = s;
                break;
            }
        if (!minor) minor = lab;
        for (int s = std::max(0, (int)std::floor((vb - t0) / minor) * minor); s <= last; s += minor) {
            const float x = x_of(t0 + s);
            const bool big = s % lab == 0;
            dl->AddLine(ImVec2(x, top - (big ? 5 : 2)), ImVec2(x, top), IM_COL32(150, 150, 160, 160));
            if (!big || x < cl0 - 0.5f) continue;   // (a label left of the part: not its tail at the edge)
            const std::string tx = lab_of(s, lab);
            if (x + 2 + ImGui::CalcTextSize(tx.c_str()).x < x0 + sw) dl->AddText(ImVec2(x + 2, p0.y - 1), IM_COL32(150, 150, 160, 200), tx.c_str());
        }
    }
    // the camera: where the script holds it (the studio's guess of its path dimmer), its cuts, the room's camera changing
    {
        const float y = top;
        for (int t = t0; t <= t1 && t < (int)tl.cams.size();) {
            if (!tl.cams[t].scripted) {
                t++;
                continue;
            }
            int u = t;
            while (u + 1 <= t1 && u + 1 < (int)tl.cams.size() && tl.cams[u + 1].scripted && tl.cams[u + 1].exact == tl.cams[t].exact) u++;
            dl->AddRectFilled(ImVec2(x_of(t), y + 4 + mid), ImVec2(std::max(x_of(t) + 1, x_of(u + 1)), y + rh0 - 4 + mid),
                              tl.cams[t].exact ? IM_COL32(60, 170, 190, 150) : IM_COL32(60, 170, 190, 70), 2);
            t = u + 1;
        }
        for (int t = std::max(t0, 1); t <= t1 && t < (int)tl.cams.size(); t++) {
            const VmCamera& c = tl.cams[t];
            if (c.cut) dl->AddLine(ImVec2(x_of(t), y + 2 + mid), ImVec2(x_of(t), y + rh0 - 2 + mid), IM_COL32(235, 250, 255, 220), 2);
            else if (!c.scripted && c.rec != tl.cams[t - 1].rec)
                dl->AddLine(ImVec2(x_of(t), y + 3 + mid), ImVec2(x_of(t), y + rh0 - 3 + mid), IM_COL32(170, 170, 180, 160), 1);
        }
    }
    // the bars (Wait n, a wait the game's code ends, a message open) and the keys; the one under the mouse
    const ImU32 lane_c[5] = {IM_COL32(110, 230, 240, 255), IM_COL32(255, 170, 90, 255), IM_COL32(240, 200, 90, 255), IM_COL32(200, 170, 255, 255),
                             IM_COL32(190, 190, 195, 255)};
    const ScnRegion& G = E.scn.regions[E.scn_ev];
    int hov_ev = -1, hov_end = -1;
    float hov_d = 6.0f;
    auto bar_end = [&](int k) {   // the tick a bar of event k ends (-1: no bar)
        const VmEvent& e = tl.events[k];
        if (e.kind == VmEvent::WAIT && e.op == 0x02) {
            const int n = stl_drag_ == e.atom ? stl_drag_v_ : frames_of(E.scn_atoms, e.atom);
            return n > 0 ? e.tick + n : -1;
        }
        const bool msg = e.kind == VmEvent::TEXT, gwait = e.kind == VmEvent::WAIT && e.text.rfind("waits", 0) == 0;
        if (!msg && !gwait) return -1;
        for (int j = k + 1; j < (int)tl.events.size() && tl.events[j].tick <= t1 + 1800; j++) {
            const VmEvent& f = tl.events[j];
            if (f.task != e.task || f.kind != VmEvent::WAIT) continue;
            if (msg && f.text.rfind("the message", 0) == 0) return f.tick;
            if (gwait && f.atom == e.atom && f.text.rfind("waits", 0) != 0) return f.tick;
        }
        return -1;
    };
    // 11.11.2026 (S38g): an open actor's bars - Transform: the script moves it to a point; Motion: what it plays (by name)
    int hov_span_r = -1, hov_span_i = -1;
    const VmSpan* hs = nullptr;
    const TlSpans* SP = tl_open_.empty() ? nullptr : &tl_spans(L, keep);
    if (SP)
        for (int r = 0; r < nr; r++) {
            const Row& rw = rows[r];
            if (rw.lane != L_ACTOR || (rw.part != 0 && rw.part != 1)) continue;
            const std::vector<VmSpan>& V = rw.part == 0 ? SP->s.move[rw.slot] : SP->s.play[rw.slot];
            const float y = top + rh * r;
            const ImU32 c = rw.slot == 10 ? IM_COL32(150, 225, 120, 255) : lane_c[L_ACTOR];
            for (int i = 0; i < (int)V.size(); i++) {
                const VmSpan& s = V[i];
                if (s.to < t0 || s.from > t1) continue;
                const float a = x_of(std::max(s.from, t0)), b = std::max(a + 2, x_of(std::min(s.to, t1) + 1));
                if (b < cl0 || a > cl1) continue;
                const bool own = rw.part == 0 || s.play == 1;   // a walk of a scripted move: dimmer
                dl->AddRectFilled(ImVec2(a, y + 3 + mid), ImVec2(b, y + rh0 - 3 + mid), (c & 0x00FFFFFF) | ((own ? 80u : 45u) << 24), 2);
                if (rw.part == 1 && i < (int)SP->word[rw.slot].size()) {
                    const std::string& w = SP->word[rw.slot][i];
                    const float la = std::max(a, x0) + 9;
                    if (la + ImGui::CalcTextSize(w.c_str()).x <= b - 3) dl->AddText(ImVec2(la, y + 2 + mid), IM_COL32(235, 238, 245, 230), w.c_str());
                }
                if (hov && in_lanes && mrow == r && m.x >= a && m.x < b) {
                    hov_span_r = r;
                    hov_span_i = i;
                    hs = &s;
                }
            }
        }
    for (int k : evs) {
        const VmEvent& e = tl.events[k];
        const int r = row_of(e), ln = rows[r].lane;
        const float y = top + rh * r, yc = y + rh * 0.5f, x = x_of(e.tick + 0.5);
        const bool mine = stl_.mine.count(e.atom) > 0;
        const bool picked = mine && e.atom < (int)E.scn_atoms.size() && key_of(E.scn_atoms[e.atom]) == E.scn_sel;
        ImU32 c = mine ? lane_c[ln] : IM_COL32(120, 120, 125, 220);
        if (ln == L_ACTOR && e.slot == 10) c = IM_COL32(150, 225, 120, 255);
        const int be = bar_end(k);
        if (be > e.tick) {
            const float xe = x_of(be);
            const ImU32 bc = (c & 0x00FFFFFF) | ((e.kind == VmEvent::WAIT && e.op == 0x02 ? 140u : 70u) << 24);
            dl->AddRectFilled(ImVec2(x_of(e.tick), y + 5 + mid), ImVec2(std::max(x_of(e.tick) + 2, xe), y + rh0 - 5 + mid), bc, 2);
            if (e.kind == VmEvent::WAIT && e.op == 0x02 && mine) {   // its end: drag n
                // (S37g) the frame of the press too: the strip is active from it, and the end was never taken by the mouse
                const bool at_end = hov && (!act || pressed) && in_lanes && mrow == r && std::fabs(m.x - xe) <= 4;
                const bool lit = stl_drag_ == e.atom || at_end;
                dl->AddRectFilled(ImVec2(xe - 2, y + 3 + mid), ImVec2(xe + 2, y + rh0 - 3 + mid), lit ? IM_COL32(255, 255, 255, 255) : c, 1);
                if (at_end) hov_end = k;
                if (e.atom == (int)stl_end_xy_[0]) {   // (S37g) --stl-probe: where the end it asks about is
                    stl_end_xy_[1] = xe;
                    stl_end_xy_[2] = y + rh * 0.5f;
                }
            }
            if (hov && in_lanes && mrow == r && m.x >= x_of(e.tick) - 5 && m.x <= xe && hov_d > 0.5f && hov_end != k) {
                hov_ev = k;
                hov_d = 0.5f;   // a bar under the mouse; a key within 0.5 px still wins
            }
        }
        const float s = picked ? 6.0f : 4.5f;
        const ImVec2 q[4] = {ImVec2(x, yc - s), ImVec2(x + s, yc), ImVec2(x, yc + s), ImVec2(x - s, yc)};
        dl->AddConvexPolyFilled(q, 4, IM_COL32(12, 13, 16, 230));
        const float s2 = s - 1.5f;
        const ImVec2 q2[4] = {ImVec2(x, yc - s2), ImVec2(x + s2, yc), ImVec2(x, yc + s2), ImVec2(x - s2, yc)};
        if (e.estimated) dl->AddPolyline(q2, 4, c, ImDrawFlags_Closed, 1.5f);   // after a wait the game's code ends: a guess
        else dl->AddConvexPolyFilled(q2, 4, c);
        if (picked) dl->AddPolyline(q, 4, IM_COL32(255, 255, 255, 255), ImDrawFlags_Closed, 1.5f);
        tl_dbg_rows_[0][r][3]++;
        if (rows[r].part >= 0) {   // (S38g) an open actor's key: a small dim one on its own row too
            const int hr = head_of(e.slot);
            const float hy = top + rh * hr + rh * 0.5f, s3 = 3.0f;
            const ImVec2 q3[4] = {ImVec2(x, hy - s3), ImVec2(x + s3, hy), ImVec2(x, hy + s3), ImVec2(x - s3, hy)};
            dl->AddConvexPolyFilled(q3, 4, (c & 0x00FFFFFF) | (150u << 24));
            tl_dbg_rows_[0][hr][3]++;
        }
        if (hov && in_lanes && mrow == r && std::fabs(m.x - x) < hov_d) {
            hov_d = std::fabs(m.x - x);
            hov_ev = k;
        }
    }
    int span_ev = -1;   // (S38g) the bar under the mouse (no key there): the command that began it
    if (hs && hov_ev < 0 && hov_end < 0) {
        const Row& rw = rows[hov_span_r];
        for (int k : evs) {
            const VmEvent& e = tl.events[k];
            if (lane_of(e) == L_ACTOR && e.slot == rw.slot && e.tick == hs->mtick &&
                (rw.part == 1 && hs->play == 1 ? e.op == 0x24 : e.op == 0x3A || e.op == 0x5A))
                span_ev = k;
        }
    }
    // the playhead (out of this event: at its edge, dim)
    {
        const float px = x_of(std::clamp(scr_tick_, t0, t1) + 0.5);
        const ImU32 pc = IM_COL32(255, 90, 80, out ? 110 : 255);
        dl->AddLine(ImVec2(px, p0.y), ImVec2(px, top + rh * nr), pc, 1.5f);
        const ImVec2 tri[3] = {ImVec2(px - 5, top - 6), ImVec2(px + 5, top - 6), ImVec2(px, top)};
        dl->AddConvexPolyFilled(tri, 3, pc);
    }
    dl->PopClipRect();   // the lanes'
    // (S37g) the bar: the whole event, the part shown on it lit (its ends drag the zoom)
    {
        float a, b;
        bar_at(a, b);
        const bool lit = stl_bar_ >= 0 || on_bar, zoomed = stl_vn_ > 0;
        dl->AddRectFilled(ImVec2(x0, yb), ImVec2(x0 + sw, yb + hb), IM_COL32(255, 255, 255, 14), 3);
        dl->AddRectFilled(ImVec2(a, yb), ImVec2(b, yb + hb), IM_COL32(150, 150, 160, zoomed ? (lit ? 235 : 160) : (lit ? 130 : 50)), 3);
        const ImU32 ec = IM_COL32(225, 225, 235, lit ? 255 : zoomed ? 190 : 90);
        dl->AddRectFilled(ImVec2(a, yb), ImVec2(a + 3, yb + hb), ec, 2);
        dl->AddRectFilled(ImVec2(b - 3, yb), ImVec2(b, yb + hb), ec, 2);
    }
    dl->PopClipRect();
    // the mouse: the bar (S37g), a Wait's end drags its frames, a key picks its line, elsewhere the playhead
    if (pressed) {
        if (on_bar) {
            stl_bar_ = bar_part(m.x);
            float a, b;
            bar_at(a, b);
            if (stl_bar_ == 0 && (m.x < a || m.x > b) && stl_vn_ > 0) {   // past the part: it comes there (its middle at the mouse)
                stl_vb_ = (m.x - x0) / sw * nt - vn * 0.5;
                v_fix();
            }
            stl_bar_x0_ = m.x;
            stl_bar_v0_[0] = stl_vb_;
            stl_bar_v0_[1] = vn;
        } else if (m.x < x0 - 8 && mrow >= 0 && mrow < nr && rows[mrow].lane == L_ACTOR && rows[mrow].part < 0) {   // (S38g) its rows open or shut
            const int s = rows[mrow].slot;
            if (!tl_open_.erase(s)) tl_open_.insert(s);
        } else if (hov_end >= 0) {
            stl_drag_ = tl.events[hov_end].atom;
            stl_drag_v0_ = stl_drag_v_ = std::max(1, frames_of(E.scn_atoms, stl_drag_));
            stl_drag_x0_ = tk_of(m.x);
        } else if (hov_ev >= 0) {
            stl_pick(L, hov_ev);
        } else if (span_ev >= 0) {   // (S38g) a bar of an open actor: the line that began it
            stl_pick(L, span_ev);
        } else {
            stl_scrub_ = true;
        }
    }
    if (on_bar && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // (S37g) the whole event
        stl_vb_ = stl_vn_ = 0;
        v_fix();
        stl_bar_ = -1;
    }
    auto edge_pan = [&]() {   // (S37g) the mouse past an end of the part: it moves along that way (the further, the faster)
        const float over = m.x < x0 ? m.x - x0 : m.x > x0 + sw ? m.x - x0 - sw : 0.0f;
        if (over == 0 || stl_vn_ <= 0) return;
        stl_vb_ += over / sw * vn * std::min(io.DeltaTime, 0.1f) * 10;
        v_fix();
    };
    if (act && stl_bar_ >= 0) {   // (S37g) the bar: its middle - along, an end - the zoom (the other end stays)
        const double d = (m.x - stl_bar_x0_) / sw * nt, a0 = stl_bar_v0_[0], n0 = stl_bar_v0_[1];
        if (stl_bar_ == 0) {
            if (n0 < nt) {
                stl_vb_ = a0 + d;
                stl_vn_ = n0;
            }
        } else if (stl_bar_ == 1) {
            const double a = std::clamp(a0 + d, 0.0, a0 + n0 - vmin);
            stl_vb_ = a;
            stl_vn_ = a0 + n0 - a;
        } else {
            stl_vb_ = a0;
            stl_vn_ = std::clamp(a0 + n0 + d, a0 + vmin, (double)nt) - a0;
        }
        v_fix();
        ImGui::SetMouseCursor(stl_bar_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
    }
    if (act && stl_drag_ >= 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) stl_drag_ = -1;   // back
        else {
            edge_pan();   // (S37g) the frames by the tick under the mouse: a zoom, a move along keep the end under it
            stl_drag_v_ = std::clamp(stl_drag_v0_ + (int)std::lround(tk_of(m.x) - stl_drag_x0_), 1, 65535);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImGui::SetTooltip(T("Wait %d frames (%.1f s)", "Ждать %d кадров (%.1f с)"), stl_drag_v_, stl_drag_v_ / 30.0);
        }
    }
    if (act && stl_scrub_) {
        edge_pan();   // (S37g) past an end of the part: the playhead at that end, the part moves along
        const int lo = std::max(t0, (int)std::ceil(vb - 0.5)), hi = std::max(lo, std::min(t1, (int)std::floor(vb + vn - 0.5)));
        scr_tick_ = std::clamp(t_of(m.x), lo, hi);
        scr_play_ = false;
        scr_jump_ = false;
    }
    if (!act) {
        if (stl_drag_ >= 0 && stl_drag_v_ != stl_drag_v0_) committed = stl_wait_set(L, stl_drag_, stl_drag_v_);
        stl_drag_ = -1;
        stl_scrub_ = false;
        stl_bar_ = -1;
    }
    if (!act && hov) {
        if (on_bar) {   // (S37g)
            const int pt = bar_part(m.x);
            if (pt || stl_vn_ > 0) ImGui::SetMouseCursor(pt ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("%s", T("The part of the event shown: drag it along, its ends - the zoom; double click - the whole event\n"
                                      "The wheel over the lanes zooms at the mouse (Ctrl: finer); Shift+wheel or a right drag - along",
                                      "Видимая часть события: тянуть - вдоль, её концы - масштаб; двойной щелчок - всё событие\n"
                                      "Колесо над дорожками - масштаб у мыши (Ctrl: мельче); Shift+колесо или правой кнопкой - вдоль"));
        } else if (hov_end >= 0) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const int n = frames_of(E.scn_atoms, tl.events[hov_end].atom);
            ImGui::SetTooltip(T("Wait %d frames (%.1f s)\nDrag: its length", "Ждать %d кадров (%.1f с)\nТянуть: длина"), n, n / 30.0);
        } else if (hov_ev >= 0) {
            const VmEvent& e = tl.events[hov_ev];
            std::string tip = strfmt("%.1f s: %s", (e.tick - t0) / 30.0, e.text.c_str());
            if (e.estimated) tip += T("\n~ after a wait the game's code ends: the time is a guess", "\n~ после ожидания, которое заканчивает код игры: время - догадка");
            if (stl_.mine.count(e.atom))
                tip += e.atom >= G.first && e.atom < G.end ? T("\nClick: its line", "\nЩелчок: его строка")
                                                           : T("\nClick: its line (in the event it starts)", "\nЩелчок: его строка (в событии, которое оно запускает)");
            else tip += T("\n(another event's)", "\n(другого события)");
            ImGui::SetTooltip("%s", tip.c_str());
        } else if (hs) {   // (S38g) a bar of an open actor
            const Row& rw = rows[hov_span_r];
            std::string tip = strfmt("%.1f-%.1f s: ", (std::max(hs->from, t0) - t0) / 30.0, (std::min(hs->to, t1) + 1 - t0) / 30.0);
            if (rw.part == 1) tip += hov_span_i < (int)SP->tip[rw.slot].size() ? SP->tip[rw.slot][hov_span_i] : std::string();
            else tip += T("the script moves it to a point", "скрипт ведёт его к точке");
            if (span_ev >= 0) tip += T("\nClick: its line", "\nЩелчок: его строка");
            ImGui::SetTooltip("%s", tip.c_str());
        } else if (mrow >= 0 && mrow < nr && m.x < x0) {
            const Row& rw = rows[mrow];
            if (rw.lane == L_ACTOR && rw.part < 0 && m.x < x0 - 8) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);   // (S38g) a click opens or shuts its rows
            ImGui::SetTooltip("%s", rw.lane == L_CAM ? T("Teal: the script holds the camera (dim: its path is a guess)\nWhite line: a cut\nGrey line: the room's camera changes",
                                                         "Бирюза: камеру держит скрипт (бледно: её путь - догадка)\nБелая черта: смена кадра\nСерая черта: смена камеры комнаты")
                                    : rw.lane == L_WAIT ? T("Bars: Wait N (drag the end: its length); dim - a wait the game's code ends",
                                                            "Полосы: Wait N (тянуть конец: длина); бледные - ожидание, которое заканчивает код игры")
                                    : rw.lane == L_TEXT ? T("A message, open until its wait ends", "Сообщение, открыто до конца своего ожидания")
                                    : rw.lane == L_OTHER ? T("Sounds, effects, pieces, flags, tasks", "Звуки, эффекты, куски, флаги, задачи")
                                    : rw.part == 0 ? T("Places, turns, moves by, walks to a point and routes\nBars: the script moves it to a point",
                                                       "Места, повороты, сдвиги, ход к точке и маршруты\nПолосы: скрипт ведёт его к точке")
                                    : rw.part == 1 ? T("The motions the script plays\nBars: what it plays - a motion of the script, or walking, running, "
                                                       "stepping back while the script moves it",
                                                       "Движения, которые играет скрипт\nПолосы: что он играет - движение скрипта или ходьба, бег, "
                                                       "шаг назад, пока скрипт его ведёт")
                                    : rw.part == 2 ? T("Created, removed, shown or hidden, its flags, back to its AI or the player, its head, the stage's roster",
                                                       "Создан, убран, показан или скрыт, его флаги, возврат ИИ или игроку, голова, состав сцены")
                                    : tl_open_.count(rw.slot) ? T("The actor's moves, motions, places (in the view at the playhead)\nClick: one row again",
                                                                  "Ходы, движения, места актёра (в виде на такте)\nЩелчок: снова одна строка")
                                                              : T("The actor's moves, motions, places (in the view at the playhead)\n"
                                                                  "Click: its rows - Transform, Motion, Other",
                                                                  "Ходы, движения, места актёра (в виде на такте)\n"
                                                                  "Щелчок: его строки - Трансформ, Движение, Прочее"));
        } else if (mrow < 0 && m.x >= x0 && hov_slow) {   // (S37g) the ruler
            ImGui::SetTooltip("%s", T("Wheel: zoom at the mouse (Ctrl: finer)\nShift+wheel or a right drag: along",
                                      "Колесо: масштаб у мыши (Ctrl: мельче)\nShift+колесо или правой кнопкой: вдоль"));
        }
    }
    return done();
}

void App::scn_tl_overlay(Loaded& L, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1) {
    if (!stl_on_ || !stl_.tl || stl_.f != L.c.file || stl_.ev != L.ed.scn_ev || !stl_.began || L.ed.scn_text) return;
    const VmState* s = stl_state();
    if (!s) return;
    tl_overlay(L, *stl_.tl, *s, &stl_.kind, !stl_cam_, stl_fig_why_, img_x, img_y, r0, r1);
}

// 11.11.2026 (S38e): the view shows the run's actors at the playhead (scn_tl_overlay's own check, on the Script page)
bool App::stl_actors_on(const Loaded& L) const {
    return sel_.k == K_SCRIPT && stl_on_ && stl_.tl && stl_.f == L.c.file && stl_.ev == L.ed.scn_ev && stl_.began && !L.ed.scn_text;
}

// (S38e) the room's placed actors with a run's (settings.json "ui": {"timeline": {"placed": 1}}; off - the key goes)
bool App::placed_actors() const {
    const json& u = set_.ui;
    return u.is_object() && u.contains("timeline") && u["timeline"].is_object() && u["timeline"].value("placed", 0) != 0;
}

void App::placed_actors_put(bool on, bool save) {
    json& u = set_.ui;
    if (!u.is_object()) u = json::object();
    if (!u.contains("timeline") || !u["timeline"].is_object()) u["timeline"] = json::object();
    if (on) u["timeline"]["placed"] = 1;
    else u["timeline"].erase("placed");
    if (u["timeline"].empty()) u.erase("timeline");
    if (save) save_settings();
}

// 02.12.2026 (S98): a camera of the game in the studio's view (v3d_, its picture at img_x, img_y) - a dot at its eye, a dashed line
// to where it looks, a cross there, its name over the dot: the run's camera at the playhead (tl_overlay), Edit Mesh's camera of
// Original right of the view through it (view_3d)
void App::cam_mark(ImDrawList* dl, const float eye[3], const float tgt[3], const std::string& name, float img_x, float img_y) {
    auto pr = [&](const float* p, ImVec2& o) {
        float sx, sy;
        if (!v3d_.project(p[0], p[1], p[2], sx, sy)) return false;
        o = ImVec2(img_x + sx, img_y + sy);
        return true;
    };
    const ImU32 cc = IM_COL32(110, 230, 240, 255), dark = IM_COL32(10, 11, 14, 200);
    ImVec2 e, t;
    const bool eo = pr(eye, e), to = pr(tgt, t);
    if (eo && to) {
        const float dx = t.x - e.x, dy = t.y - e.y, len = std::sqrt(dx * dx + dy * dy);
        for (float u = 0; u < len; u += 12) {
            const float v = std::min(len, u + 7);
            dl->AddLine(ImVec2(e.x + dx * u / len, e.y + dy * u / len), ImVec2(e.x + dx * v / len, e.y + dy * v / len), cc, 1.5f);
        }
    }
    if (to) {
        dl->AddLine(ImVec2(t.x - 5, t.y), ImVec2(t.x + 5, t.y), cc, 2);
        dl->AddLine(ImVec2(t.x, t.y - 5), ImVec2(t.x, t.y + 5), cc, 2);
    }
    if (eo) {
        dl->AddCircleFilled(e, 7, dark);
        dl->AddCircleFilled(e, 5, cc);
        const ImVec2 ts = ImGui::CalcTextSize(name.c_str());
        const ImVec2 tp(e.x - ts.x / 2, e.y - ts.y - 8);
        dl->AddRectFilled(ImVec2(tp.x - 3, tp.y - 1), ImVec2(tp.x + ts.x + 3, tp.y + ts.y + 1), IM_COL32(15, 16, 20, 200), 3);
        dl->AddText(tp, cc, name.c_str());
    }
}

// (S98) a room's camera (its record's index) by its name in the game, as the panel's list and the view through it name it
std::string App::cam_name_of(Loaded& L, int cam) {
    for (const GameCam& g : game_cams(L.c))
        if (std::find(g.recs.begin(), g.recs.end(), cam) != g.recs.end()) return game_cam_name(g, false);
    const std::vector<CameraRec> cams = cams_now(L.c);
    return cam >= 0 && cam < (int)cams.size() ? strfmt(T("Camera %d", "Камера %d"), (int)cams[(size_t)cam].raw[2]) : std::string(T("Camera", "Камера"));
}

// (S37v: the Script page's view, and Display's paging through - scr_overlay) a run's actors at a tick: their models in what the
// script plays (Models), else markers; and its camera there (cam). lanes - the actors with a lane (orange, the others grey); why -
// the figures' notes (the checks), or none
void App::tl_overlay(Loaded& L, const RoomTimeline& tl, const VmState& st, const std::map<int, int>* lanes, bool cam, std::string* why,
                     float img_x, float img_y, const ImVec2& r0, const ImVec2& r1) {
    const VmState* s = &st;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(r0, r1, true);
    auto pr = [&](float x, float y, float z, ImVec2& o) {
        float sx, sy;
        if (!v3d_.project(x, y, z, sx, sy)) return false;
        o = ImVec2(img_x + sx, img_y + sy);
        return true;
    };
    auto label = [&](const ImVec2& at, const std::string& t, ImU32 c) {
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const ImVec2 tp(at.x - ts.x / 2, at.y - ts.y - 8);
        dl->AddRectFilled(ImVec2(tp.x - 3, tp.y - 1), ImVec2(tp.x + ts.x + 3, tp.y + ts.y + 1), IM_COL32(15, 16, 20, 200), 3);
        dl->AddText(tp, c, t.c_str());
    };
    const ImU32 dark = IM_COL32(10, 11, 14, 200);
    const bool models = fig_models();
    for (int k = 0; k < kVmActors; k++) {   // the actors where the run has them at the playhead: a ring, where it faces, a post
        const VmActor& a = s->act[k];
        if (why) why[k].clear();
        if (!a.live || !a.shown) continue;
        if (k == 10 && cams_reg_f_ == L.c.file && (view_walk_ || view_regina_)) continue;   // (S54) the player walks his own Regina
        const bool lane = lanes && lanes->count(k) > 0;
        const ImU32 c = k == 10 ? IM_COL32(150, 225, 120, 255) : lane ? IM_COL32(255, 170, 90, 255) : IM_COL32(200, 200, 205, 170);
        // 11.11.2026 (S37q, the player: "where Regina herself shows, and other characters, put [the models] there"): its model
        // in what the script plays there instead, its name over its head (the Models box; no model found - the marker)
        float top = 0;
        if (models && vm_actor_fig(L, k, a, s->tick, &top, why ? &why[k] : nullptr)) {
            ImVec2 h;
            const float* at = a.posed ? a.body : a.pos;   // (S188) over it, not over its place: a motion carries it away from there
            if (pr(at[0], top - 120, at[2], h)) label(h, actor_name(k, a.kind) + (a.exact ? "" : " ~"), c);
            continue;
        }
        ImVec2 f, h;
        if (!pr(a.pos[0], a.pos[1], a.pos[2], f) || !pr(a.pos[0], a.pos[1] - 1700, a.pos[2], h)) continue;
        ImVec2 ring[16];
        bool ok = true;
        for (int i = 0; i < 16 && ok; i++) {
            const float an = i * 6.2831853f / 16;
            ok = pr(a.pos[0] + 350 * sinf(an), a.pos[1], a.pos[2] + 350 * cosf(an), ring[i]);
        }
        if (ok) {
            dl->AddPolyline(ring, 16, dark, ImDrawFlags_Closed, 4.0f);
            dl->AddPolyline(ring, 16, c, ImDrawFlags_Closed, 2.0f);
        }
        const float yr = a.yaw * 6.2831853f / 4096.0f;
        ImVec2 d;
        if (pr(a.pos[0] + 700 * sinf(yr), a.pos[1], a.pos[2] + 700 * cosf(yr), d)) {
            dl->AddLine(f, d, dark, 4);
            dl->AddLine(f, d, c, 2);
        }
        dl->AddLine(f, h, dark, 5);
        dl->AddLine(f, h, c, 3);
        dl->AddCircleFilled(h, 5, c);
        label(h, actor_name(k, a.kind) + (a.exact ? "" : " ~"), c);
    }
    if (cam && scr_tick_ >= 0 && scr_tick_ < (int)tl.cams.size()) {   // the game's camera at the playhead: its eye, where it looks
        const VmCamera& c = tl.cams[scr_tick_];
        // 02.12.2026 (S98): a room's camera by its name in the game, as the view on the left and the panel's list name it (not the
        // record's index: "Camera 0" here was "Camera 1" there); its mark as Edit Mesh's camera of Original has it
        const std::string nm = c.scripted ? std::string(T("Camera", "Камера")) : cam_name_of(L, c.rec);
        cam_mark(dl, c.eye, c.target, nm + (c.exact ? "" : " ~"), img_x, img_y);
    }
    dl->PopClipRect();
}

// --stl-probe <dir> (checks), with --select ST10D --item script --scn-sub N: the timeline on, its lanes; a key clicked (the
// camera's, else an actor's); the playhead in the scene with Camera view, the view back; a Wait made 15 frames longer, Undo;
// (S37g) the zoom by the mouse - the wheel, Shift+wheel, the playhead dragged past the part's end, the bar's end, a Wait's end
// dragged at 5 s shown, Undo, a double click on the bar; (S38g) the first actor's row opened by a click on its name (its rows,
// their keys, its bars), a click again; stl_probe.txt and studio shots in <dir>
void App::stl_probe() {
    const fs::path dir = u8path(stl_probe_);
    const int n = ++stl_probe_n_;
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (!L) {
        if (n > 600) stl_probe_n_ = -1000;
        return;
    }
    RoomEdit& E = L->ed;
    auto line = [&](const std::string& s) { stl_log_ += s + "\n"; };
    auto placed_tris = [&]() {   // 11.11.2026 (S38e): the view's triangles of the room's placed actors (pick_fill: kind 4)
        int k = 0;
        if (pick_f_ == L->c.file)
            for (const PickTri& p : pick_tris_) k += p.kind == 4;
        return k;
    };
    auto lanes = [&](const char* when) {
        if (!stl_.tl) {
            line(std::string(when) + ": no run");
            return;
        }
        const RoomTimeline& tl = *stl_.tl;
        line(strfmt("%s: event %d (sub %d), ticks %d-%d (%.1f s), the run %d ticks in %.0f ms, began %d", when, stl_.ev, stl_.sub, stl_.from,
                    stl_.to, (stl_.to - stl_.from) / 30.0, tl.end, stl_.ms, (int)stl_.began));
        line("  S38f: as the game plays it - " + (scr_.story.empty() ? std::string("the state's flags as they are") : scr_.story));
        int nk[5] = {};
        std::map<int, int> per;
        for (const VmEvent& e : tl.events)
            if (shown_ev(stl_.from, stl_.to, stl_.mine, e)) {
                nk[lane_of(e)]++;
                if (lane_of(e) == L_ACTOR) per[e.slot]++;
            }
        line(strfmt("  keys: camera %d, actors %d, wait %d, text %d, other %d", nk[0], nk[1], nk[2], nk[3], nk[4]));
        std::map<int, std::array<int, 3>> pp;   // (S38g) its keys by its rows: Transform, Motion, Other
        for (const VmEvent& e : tl.events)
            if (shown_ev(stl_.from, stl_.to, stl_.mine, e) && lane_of(e) == L_ACTOR) pp[e.slot][part_of(e)]++;
        for (auto& kv : per)
            line(strfmt("  lane %s: %d keys (transform %d, motion %d, other %d)",
                        actor_name(kv.first, stl_.kind.count(kv.first) ? stl_.kind.at(kv.first) : -1).c_str(), kv.second, pp[kv.first][0],
                        pp[kv.first][1], pp[kv.first][2]));
        int held = 0, cuts = 0;
        for (int t = stl_.from; t <= stl_.to && t < (int)tl.cams.size(); t++) {
            held += tl.cams[t].scripted;
            cuts += tl.cams[t].cut;
        }
        line(strfmt("  camera: the script holds it %d ticks, cuts %d", held, cuts));
        int k = 0;
        for (const VmEvent& e : tl.events)
            if (shown_ev(stl_.from, stl_.to, stl_.mine, e) && stl_.mine.count(e.atom) && k++ < 16) line(strfmt("    %5d %s%s", e.tick, e.text.c_str(), e.estimated ? " ~" : ""));
    };
    auto first_wait = [&]() {
        if (!stl_.tl) return -1;
        const ScnRegion& G = E.scn.regions[E.scn_ev];
        for (const VmEvent& e : stl_.tl->events)
            if (e.kind == VmEvent::WAIT && e.op == 0x02 && e.atom >= G.first && e.atom < G.end && shown_ev(stl_.from, stl_.to, stl_.mine, e)) return e.atom;
        return -1;
    };
    static int wait_atom = -1, wait_v = -1;
    if (n == 20) stl_on_ = true;
    if (n == 40) {
        lanes("on");
        snap_path = path_u8(dir / "1_timeline.png");
    }
    if (n == 44 && stl_.tl) {   // a key of the event: the camera's, else an actor's
        int pick = -1;
        for (int pass = 0; pass < 2 && pick < 0; pass++)
            for (int i = 0; i < (int)stl_.tl->events.size() && pick < 0; i++) {
                const VmEvent& e = stl_.tl->events[i];
                if (shown_ev(stl_.from, stl_.to, stl_.mine, e) && stl_.mine.count(e.atom) && (pass == 0 ? e.kind == VmEvent::CAMERA && e.visible : lane_of(e) == L_ACTOR)) pick = i;
            }
        if (pick >= 0) {
            line(strfmt("click the key at tick %d: %s", stl_.tl->events[pick].tick, stl_.tl->events[pick].text.c_str()));
            stl_pick(*L, pick);
        } else line("no key to click");
    }
    if (n == 48) {
        line(strfmt("the list picks %s (event %d), the playhead at tick %d", E.scn_sel.c_str(), E.scn_ev, scr_tick_));
        int t = (stl_.from + stl_.to) / 2;   // the playhead into the event's scene (its middle), Camera view on
        if (stl_.tl)
            for (const VmScene& s : stl_.tl->scenes)
                if (s.from >= stl_.from && s.from <= stl_.to) {
                    t = (s.from + s.to) / 2;
                    break;
                }
        scr_tick_ = t;
        stl_camera(true);
    }
    if (n == 60) {
        float e[3], g[3];
        v3d_.eye_mm(e);
        v3d_.target_mm(g);
        const VmState* s = stl_state();
        if (stl_.tl && scr_tick_ < (int)stl_.tl->cams.size()) {
            const VmCamera& c = stl_.tl->cams[scr_tick_];
            line(strfmt("tick %d: the game's camera eye %.0f %.0f %.0f target %.0f %.0f %.0f%s; the view's eye %.0f %.0f %.0f target %.0f %.0f %.0f",
                        scr_tick_, c.eye[0], c.eye[1], c.eye[2], c.target[0], c.target[1], c.target[2], c.scripted ? " (the script's)" : "", e[0], e[1],
                        e[2], g[0], g[1], g[2]));
        }
        if (s)
            for (int k = 0; k < kVmActors; k++)
                if (s->act[k].live) {
                    line(strfmt("  %s at %.0f %.0f %.0f turn %d%s", actor_name(k, s->act[k].kind).c_str(), s->act[k].pos[0],
                                s->act[k].pos[1], s->act[k].pos[2], s->act[k].yaw, s->act[k].shown ? "" : " (hidden)"));
                    // 11.11.2026 (S37q): its model and what it plays (the overlay's words of the frame before)
                    line(strfmt("    play %d from tick %d (motion %X frame %d bits %02X), the spawn's model %08X, list %08X", s->act[k].play,
                                s->act[k].mtick, (uint32_t)s->act[k].motion, s->act[k].frame, s->act[k].mflags, s->act[k].model, s->act[k].mlist));
                    if (!stl_fig_why_[k].empty()) line("    figure: " + stl_fig_why_[k]);
                }
        line(strfmt("  the view's figure: %d triangles, Models %s", v3d_.figure_on() ? (int)figs_set_.size() : 0, fig_models() ? "on" : "off"));
        // 11.11.2026 (S38e): the room's placed actors out of the view while it shows the run's
        int live = 0;
        if (s)
            for (int k = 0; k < kVmActors; k++) live += s->act[k].live && s->act[k].shown;
        const int pt = placed_tris();
        line(strfmt("  S38e: the room's %d placed actors in the view: %d triangles, Placed actors %s, the run's actors shown %d (%s)",
                    (int)E.enemies.size(), pt, placed_actors() ? "on" : "off", live,
                    !stl_actors_on(*L) ? "BAD: the view shows no run" : placed_actors() ? "Placed actors on - not checked" : pt == 0 ? "ok" : "BAD"));
        snap_path = path_u8(dir / "2_camera_view.png");
    }
    static bool fig_was = true, pla_was = false;
    if (n == 61) {   // 11.11.2026 (S37q): Models off - the markers again (2b_markers.png); on again before the view goes back
        fig_was = fig_models();
        fig_models_put(false, false);
        pla_was = placed_actors();   // (S38e) and the room's placed actors shown
        placed_actors_put(true, false);
    }
    if (n == 63) {
        line(strfmt("Models off: the view's figure %s", v3d_.figure_on() ? "STILL there" : "gone, the markers"));
        const int pt = placed_tris();
        line(strfmt("Placed actors on: %d triangles of the room's %d placed actors (%s)", pt, (int)E.enemies.size(),
                    E.enemies.empty() ? "none in the room" : pt > 0 ? "ok" : "BAD"));
        snap_path = path_u8(dir / "2b_markers.png");
    }
    if (n == 66) {
        fig_models_put(fig_was, false);
        placed_actors_put(pla_was, false);
    }
    if (n == 64) {
        stl_camera(false);
        float e[3];
        v3d_.eye_mm(e);
        line(strfmt("Camera view off: the view's eye %.0f %.0f %.0f (it was %.0f %.0f %.0f)", e[0], e[1], e[2], stl_look_[0], stl_look_[1], stl_look_[2]));
    }
    if (n == 68) {
        // 11.11.2026 (S38e): Placed actors as it was (off) - they left the view again
        const int pt = placed_tris();
        line(strfmt("Placed actors %s again: %d triangles (%s)", placed_actors() ? "on" : "off", pt,
                    placed_actors() || !stl_actors_on(*L) ? "not checked" : pt == 0 ? "ok" : "BAD"));
        snap_path = path_u8(dir / "3_view_back.png");
        wait_atom = first_wait();
        wait_v = frames_of(E.scn_atoms, wait_atom);
        if (wait_atom >= 0) {
            const int to0 = stl_.to;
            const bool ok = stl_wait_set(*L, wait_atom, wait_v + 15);
            line(strfmt("Wait %s: %d -> %d frames: %s (the event ended at tick %d)", key_of(E.scn_atoms[wait_atom]).c_str(), wait_v, wait_v + 15,
                        ok ? "applied" : "NOT applied", to0));
        } else line("no Wait n in the event");
    }
    if (n == 74 && wait_atom >= 0) {
        line(strfmt("  now: %d frames, the script %s", frames_of(E.scn_atoms, wait_atom), E.dirty_script ? "changed" : "as the game's"));
        lanes("after the longer Wait");
        hist_undo();
    }
    if (n == 80) {
        if (wait_atom >= 0) line(strfmt("Undo: %d frames, the script %s", frames_of(E.scn_atoms, wait_atom), E.dirty_script ? "changed" : "as the game's"));
        lanes("after Undo");
    }
    // (S37g) the zoom, by the mouse as the player's: the wheel at the lanes' middle, Shift+wheel along, the playhead dragged on
    // the ruler past the part's right end, the bar's right end dragged, 5 s shown about the first Wait's end and that end dragged
    // 60 px, a double click on the bar
    ImGuiIO& io = ImGui::GetIO();
    const float* g = stl_geo_;
    const int ntk = stl_.to - stl_.from + 1;
    auto vn_now = [&]() { return stl_vn_ > 0 ? stl_vn_ : (double)ntk; };
    auto part = [&](const char* when) {
        line(strfmt("%s: ticks %.1f-%.1f of the event's 0-%d shown (%.2f s)%s", when, stl_vb_, stl_vb_ + vn_now(), ntk, vn_now() / 30.0,
                    stl_vn_ > 0 ? "" : ", the whole event"));
    };
    auto at_x = [&](float x) { return stl_vb_ + (double)(x - g[0]) / g[1] * vn_now(); };   // the tick past the event's start at x
    static double z_at = 0, z_vb = 0, z_vn = 0;
    static float bx = 0, ex = 0, ey = 0;
    static int w_tick = -1, w_frames = -1;
    const float mx = g[0] + g[1] * 0.5f, my = g[2] + g[3] * 0.5f;   // the lanes' middle (the Camera row)
    if (n == 82) {
        part("before the zoom");
        io.AddMousePosEvent(mx, my);
    }
    if (n == 84) {
        z_at = at_x(mx);
        io.AddMouseWheelEvent(0, 10);
    }
    if (n == 88) {
        part("the wheel 10 steps up at the lanes' middle");
        line(strfmt("  the tick under the mouse: %.2f before, %.2f now; the span x%.3f (1.25^-10 = 0.107)", z_at, at_x(mx), vn_now() / ntk));
        snap_path = path_u8(dir / "4_zoomed.png");
        z_vb = stl_vb_;
        z_vn = vn_now();
    }
    if (n == 90) io.AddKeyEvent(ImGuiMod_Shift, true);
    if (n == 91) io.AddMouseWheelEvent(0, -3);
    if (n == 93) io.AddKeyEvent(ImGuiMod_Shift, false);
    if (n == 95) {
        part("Shift+wheel 3 steps down");
        line(strfmt("  moved %.1f ticks later (3 tenths of the part: %.1f)", stl_vb_ - z_vb, z_vn * 0.3));
        z_vb = stl_vb_;
        io.AddMousePosEvent(g[0] + g[1] * 0.8f, g[2] - 4);   // the ruler
    }
    if (n == 97) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 98 && n <= 101) io.AddMousePosEvent(g[0] + g[1] * 0.8f + (g[1] * 0.2f + 60) * (n - 97) / 4.0f, g[2] - 4);
    if (n == 122) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 124) {
        part("the playhead dragged on the ruler 60 px past the part's right end, held 20 frames");
        line(strfmt("  the part moved %.1f ticks later; the playhead at tick %d of the event (the part's last whole tick %d)", stl_vb_ - z_vb,
                    scr_tick_ - stl_.from, (int)std::floor(stl_vb_ + vn_now() - 0.5)));
        const float ta = g[0] + g[1] * (float)(stl_vb_ / ntk), tb = g[0] + g[1] * (float)((stl_vb_ + vn_now()) / ntk);
        bx = std::max(tb, (ta + tb) * 0.5f + 7) - 2;   // the bar's right end (as the strip draws it)
        z_vb = stl_vb_;
        z_vn = vn_now();
        io.AddMousePosEvent(bx, g[4] + 3);
    }
    if (n == 126) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 127 && n <= 131) io.AddMousePosEvent(bx + g[1] * 0.02f * (n - 126), g[4] + 3);
    if (n == 132) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 134) {
        part("the bar's right end dragged right a tenth of the bar");
        line(strfmt("  the span %.1f -> %.1f ticks (a tenth of the event: %.1f), the start %.1f -> %.1f", z_vn, vn_now(), ntk * 0.1, z_vb, stl_vb_));
        w_tick = -1;   // 5 s about the first Wait's end
        if (wait_atom >= 0 && stl_.tl)
            for (const VmEvent& e : stl_.tl->events)
                if (e.atom == wait_atom && e.kind == VmEvent::WAIT && e.op == 0x02 && shown_ev(stl_.from, stl_.to, stl_.mine, e)) {
                    w_tick = e.tick;
                    break;
                }
        w_frames = wait_atom >= 0 ? frames_of(E.scn_atoms, wait_atom) : -1;
        if (w_tick >= 0) {
            stl_vn_ = 150;
            stl_vb_ = w_tick + w_frames - stl_.from - 75;
            stl_end_xy_[0] = (float)wait_atom;
        } else line("  no Wait n to drag at the zoom");
    }
    if (n == 137 && w_tick >= 0) {
        part(strfmt("5 s about the end of the Wait at tick %d (%d frames)", w_tick, w_frames).c_str());
        snap_path = path_u8(dir / "5_five_seconds.png");
        ex = stl_end_xy_[1];
        ey = stl_end_xy_[2];
        line(strfmt("  its end drawn at x %.0f (the lanes %.0f-%.0f)", ex, g[0], g[0] + g[1]));
        io.AddMousePosEvent(ex, ey);
    }
    if (n == 139 && w_tick >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 140 && n <= 145 && w_tick >= 0) io.AddMousePosEvent(ex + 10.0f * (n - 139), ey);
    if (n == 146 && w_tick >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 149 && w_tick >= 0) {
        line(strfmt("the Wait's end dragged 60 px at 5 s shown: %d -> %d frames (60 px there: %.1f ticks), the script %s", w_frames,
                    frames_of(E.scn_atoms, wait_atom), 60.0 / g[1] * vn_now(), E.dirty_script ? "changed" : "as the game's"));
        part("  then");
        hist_undo();
    }
    if (n == 152 && w_tick >= 0) line(strfmt("  Undo: %d frames, the script %s", frames_of(E.scn_atoms, wait_atom), E.dirty_script ? "changed" : "as the game's"));
    if (n == 154) {
        stl_end_xy_[0] = -1;
        io.AddMousePosEvent(g[0] + g[1] * 0.5f, g[4] + 3);   // the bar's middle
    }
    if (n == 156 || n == 158) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 157 || n == 159) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 162) {
        part("a double click on the bar");
        snap_path = path_u8(dir / "6_whole.png");
    }
    // 11.11.2026 (S38g): the first actor's row opened by a click on its name - its rows Transform, Motion, Other, its keys there by
    // its events' parts, a small one each on its own row, its bars (what it plays, by name; where the script moves it); a click
    // again - one row
    static int o_slot = -1, o_rows = 0, o_hr = -1;
    if (n == 164) {
        o_slot = -1;
        o_rows = (int)tl_dbg_rows_[0].size();
        for (int r = 0; r < o_rows && o_slot < 0; r++)
            if (tl_dbg_rows_[0][r][0] == L_ACTOR && tl_dbg_rows_[0][r][2] < 0) {
                o_slot = tl_dbg_rows_[0][r][1];
                o_hr = r;
            }
        if (o_slot >= 0 && !tl_open_.count(o_slot)) io.AddMousePosEvent(tl_dbg_[0][0], tl_dbg_[0][1] + tl_dbg_[0][2] * (o_hr + 0.5f));
        else {
            line(o_slot < 0 ? "S38g: no actor's row (not checked)" : "S38g: its row open already (not checked)");
            o_slot = -1;
        }
    }
    if (n == 166 && o_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 167 && o_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 168 && o_slot >= 0) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);   // the picture without a tooltip
    if (n == 170 && o_slot >= 0) {
        const std::vector<std::array<int, 4>>& DR = tl_dbg_rows_[0];
        int want[3] = {}, got[3] = {-1, -1, -1}, head = -1;
        if (stl_.tl)
            for (const VmEvent& e : stl_.tl->events)
                if (shown_ev(stl_.from, stl_.to, stl_.mine, e) && lane_of(e) == L_ACTOR && e.slot == o_slot) want[part_of(e)]++;
        for (const std::array<int, 4>& q : DR)
            if (q[0] == L_ACTOR && q[1] == o_slot) (q[2] < 0 ? head : got[q[2]]) = q[3];
        const bool open = tl_open_.count(o_slot) > 0, rows_ok = (int)DR.size() == o_rows + 3;
        const bool keys_ok = got[0] == want[0] && got[1] == want[1] && got[2] == want[2] && head == want[0] + want[1] + want[2];
        line(strfmt("S38g: a click on %s's name: %s, rows %d -> %d (%s); keys drawn - transform %d, motion %d, other %d, small ones on its own "
                    "row %d; its events' parts %d, %d, %d (%s)",
                    actor_name(o_slot, stl_.kind.count(o_slot) ? stl_.kind.at(o_slot) : -1).c_str(), open ? "open" : "NOT open", o_rows, (int)DR.size(),
                    open && rows_ok ? "ok" : "BAD", got[0], got[1], got[2], head, want[0], want[1], want[2], keys_ok ? "ok" : "BAD"));
        if (stl_.tl) {
            const TlSpans& SPN = tl_spans(*L, stl_.tl);
            int np = 0, nm = 0;
            for (const VmSpan& s : SPN.s.play[o_slot]) np += s.to >= stl_.from && s.from <= stl_.to;
            for (const VmSpan& s : SPN.s.move[o_slot]) nm += s.to >= stl_.from && s.from <= stl_.to;
            line(strfmt("  its bars in the event: motion %d, transform %d (the run: motion %d, transform %d)", np, nm, (int)SPN.s.play[o_slot].size(),
                        (int)SPN.s.move[o_slot].size()));
            int kk = 0;
            for (size_t i = 0; i < SPN.s.play[o_slot].size() && kk < 8; i++) {
                const VmSpan& s = SPN.s.play[o_slot][i];
                if (s.to < stl_.from || s.from > stl_.to) continue;
                kk++;
                line(strfmt("    motion ticks %d-%d: %s - %s", s.from, s.to, i < SPN.word[o_slot].size() ? SPN.word[o_slot][i].c_str() : "?",
                            i < SPN.tip[o_slot].size() ? SPN.tip[o_slot][i].c_str() : "?"));
            }
            kk = 0;
            for (const VmSpan& s : SPN.s.move[o_slot])
                if (s.to >= stl_.from && s.from <= stl_.to && kk++ < 6) line(strfmt("    transform ticks %d-%d (the move of tick %d)", s.from, s.to, s.mtick));
        }
        snap_path = path_u8(dir / "7_rows_open.png");
        // its name again: the strip grew with its rows (as tall as its rows - its top went up), the name moved
        for (int r = 0; r < (int)DR.size(); r++)
            if (DR[r][0] == L_ACTOR && DR[r][1] == o_slot && DR[r][2] < 0) io.AddMousePosEvent(tl_dbg_[0][0], tl_dbg_[0][1] + tl_dbg_[0][2] * (r + 0.5f));
    }
    if (n == 172 && o_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 173 && o_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 176 && o_slot >= 0) {
        const bool shut = !tl_open_.count(o_slot), rows_ok = (int)tl_dbg_rows_[0].size() == o_rows;
        line(strfmt("S38g: a click again: %s, rows %d (%s)", shut ? "one row" : "STILL open", (int)tl_dbg_rows_[0].size(), shut && rows_ok ? "ok" : "BAD"));
    }
    if (n == 178) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        if (FILE* t = fopen(path_u8(dir / "stl_probe.txt").c_str(), "w")) {
            fputs(stl_log_.c_str(), t);
            fclose(t);
        }
        stl_probe_n_ = -1000;
    }
}

// --one-timeline <dir> (checks, S22b2), with --select ST --item script --scn-sub N: the Script page's Timeline and Display's
// Script are one run and one playhead - the tick put on the Script page is Display's; a start picked in Display's list picks
// its event on the Script page; Play moves the one tick 30 a second; the first event picked again runs on Display.
// one_timeline_probe.txt and studio shots in <dir>
void App::one_probe() {
    const fs::path dir = u8path(one_probe_);
    const int n = ++one_probe_n_;
    static const DiscFile* from = nullptr;
    static int ev0 = -1, mid = -1, other = -1, tick0 = -1;
    auto line = [&](const std::string& s) { one_log_ += s + "\n"; };
    auto verdict = [](bool b) { return b ? "ok" : "BAD"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "one_timeline_probe.txt").c_str(), "w")) {
            fputs(one_log_.c_str(), t);
            fclose(t);
        }
        one_probe_n_ = -1000;
    };
    auto page = [&]() { return sel_.k == K_SCRIPT ? "Script" : sel_.k == K_DISPLAY ? "Display" : "another"; };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n < 30) return;
    if (n == 30) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room || sel_.k != K_SCRIPT) {
            line("no room's Script page (--select <room> --item script --scn-sub N)");
            finish();
            return;
        }
        stl_on_ = true;   // the Timeline on
    }
    Loaded* L = from ? load(from) : nullptr;
    if (!L) return;
    RoomEdit& E = L->ed;
    auto region_of = [&](int s) {
        for (int g = 0; g < (int)E.scn.regions.size(); g++)
            for (int k : E.scn.regions[g].subs)
                if (k == s) return g;
        return -1;
    };
    auto say = [&](const char* when) {
        line(strfmt("%s (the page %s): the Timeline - event %d (sub %d), ticks %d-%d; what runs - sub %d (event %d); the Script page's "
                    "event %d; the tick %d%s; one run: %s",
                    when, page(), stl_.ev, stl_.sub, stl_.from, stl_.to, scr_start_, region_of(scr_start_), E.scn_ev, scr_tick_,
                    scr_play_ ? ", playing" : "", stl_.tl && stl_.tl == scr_.tl ? "yes" : "no"));
    };
    if (n == 44) {
        ev0 = E.scn_ev;
        say("the Script page");
        line(strfmt("  Display's run is the Timeline's, what runs is of the event: %s",
                    verdict(stl_.tl && stl_.tl == scr_.tl && region_of(scr_start_) == E.scn_ev)));
        mid = (stl_.from + stl_.to) / 2;
        scr_tick_ = mid;   // the playhead to the event's middle (as a scrub there)
        line(strfmt("the playhead to tick %d", mid));
    }
    if (n == 48) snap_path = path_u8(dir / "1_script.png");
    if (n == 50) {   // to Display, Page through on
        keep_view_next_ = true;
        select(Sel{from, K_DISPLAY, -1, -1});
        scr_on_ = true;
    }
    if (n == 66) {
        say("Display");
        line(strfmt("  the tick is the Script page's (%d): %s; what runs is the same: %s", mid, verdict(scr_tick_ == mid),
                    verdict(region_of(scr_start_) == ev0)));
        snap_path = path_u8(dir / "2_display.png");
        other = -1;   // another start picked in Display's list: the room start, else the first routine of another event
        if (ev0 >= 0 && region_of(0) != ev0) other = 0;
        for (int g = 0; g < (int)E.scn.regions.size() && other < 0; g++)
            if (g != ev0 && !E.scn.regions[g].subs.empty()) other = E.scn.regions[g].subs[0];
        if (other >= 0) {
            line(strfmt("Display's list picks sub %d (event %d)", other, region_of(other)));
            scr_pick(other, std::string());
        } else line("no other start to pick (not checked)");
    }
    if (n == 80 && other >= 0) {
        say("Display");
        line(strfmt("  the Script page's event follows (event %d): %s", region_of(other),
                    verdict(E.scn_ev == region_of(other) && scr_start_ == other)));
        snap_path = path_u8(dir / "3_display_other.png");
    }
    if (n == 82) {   // back to the Script page
        keep_view_next_ = true;
        select(Sel{from, K_SCRIPT, -1, -1});
    }
    if (n == 96) {
        say("the Script page");
        if (other >= 0)
            line(strfmt("  the Timeline shows that run: %s", verdict(stl_.tl && stl_.tl == scr_.tl && stl_.ev == E.scn_ev && stl_.sub == other &&
                                                                     scr_tick_ >= stl_.from && scr_tick_ <= stl_.to)));
        snap_path = path_u8(dir / "4_script_follows.png");
    }
    if (n == 98) {   // the Timeline's Play (as its button)
        if (scr_tick_ < stl_.from || scr_tick_ >= stl_.to) scr_tick_ = stl_.from;
        scr_play_ = true;
        scr_play_t_ = 0;
        scr_play_to_ = stl_.to;
        scr_jump_ = false;
        tick0 = scr_tick_;
    }
    if (n == 128) {
        const int want = std::min(tick0 + 30, stl_.to);
        say("Play, 30 frames later");
        line(strfmt("  the tick %d -> %d (want %d, 30 ticks a second): %s", tick0, scr_tick_, want,
                    verdict(scr_tick_ - want <= 1 && want - scr_tick_ <= 1)));
        snap_path = path_u8(dir / "5_play.png");
    }
    if (n == 132) {   // the first event picked again in the Script page's list
        scr_play_ = false;
        if (ev0 >= 0) {
            E.scn_ev = ev0;
            E.scn_sel.clear();
            scenario_refresh(*L);
        }
    }
    if (n == 146) {
        say("the Script page, the first event again");
        bool mine = false;
        if (ev0 >= 0 && ev0 < (int)E.scn.regions.size())
            for (int k : E.scn.regions[ev0].subs) mine = mine || k == scr_start_;
        line(strfmt("  what runs follows the event (sub %d of event %d): %s", scr_start_, ev0,
                    verdict(mine && stl_.ev == ev0 && stl_.tl && stl_.tl == scr_.tl && scr_tick_ >= stl_.from && scr_tick_ <= stl_.to)));
        snap_path = path_u8(dir / "6_event_again.png");
    }
    if (n == 150) finish();
}

}  // namespace dc
