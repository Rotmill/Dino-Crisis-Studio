// 06.11.2026 (R5/R6 of plan room_display 5, STUDIO_NOTES_1106 8; player: "the studio must be able to do this", "I need this
// editor here and now"): the Script section of Display - the room's script run tick by tick as the game runs it (room_vm.h).
// Paging shows which pieces the script has shown at the tick, where they stand, what its last change took away or moved (cyan
// outlines, 30 ticks after it); the events, the tasks, the scenes. The room through the game's camera at the tick (a scene's)
// stands left of the free view; the player's marks and pieces of a scene go to the bake's scenes[] {id, from, to, pieces,
// marks} - ticks of the scene (0 - its first), both ends in. What the game's own code decides (an enemy's signal, a voice or a
// message ending, an actor arriving) the studio cannot run: such a wait stands Wait ticks and what follows it is marked ~.
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>

#include "export.h"
#include "pieces.h"
#include "placement.h"
#include "ui.h"

namespace dc {

namespace {

std::string jstr(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}
int jint(const json& o, const char* k, int d) {
    return o.is_object() && o.contains(k) && o[k].is_number_integer() ? o[k].get<int>() : d;
}
// the projection of a shot as the game drew it (its export), else the console's usual 320
int exp_h(const RoomExport& ex, int rec) {
    if (ex.ok && ex.j.contains("shots") && ex.j["shots"].is_array())
        for (const json& s : ex.j["shots"])
            if (jint(s, "rec", -2) == rec && jint(s, "h", 0) > 0) return jint(s, "h", 320);
    return 320;
}
// a move of a piece: a field set, MOVE_BY / ROTATE_BY, PLACE / TURN, a field restored (not CREATE, SHOW, HIDE, DESTROY,
// SETSORT, ATTACH)
bool is_move(const VmEvent& e) {
    if (e.kind != VmEvent::SECTION || e.gp_old || e.gp_new) return false;
    for (const char* w : {" field ", " MOVE_BY ", " ROTATE_BY ", " PLACE ", " TURN "})
        if (e.text.find(w) != std::string::npos) return true;
    return false;
}
// what the script does to one thing over and over is told apart by the thing and the kind of the deed: the text without its
// numbers and details (SHOW and HIDE - one deed)
std::string ev_stem(const VmEvent& e) {
    std::string w;
    for (char ch : e.text) {
        if (ch == '(' || ch == ':' || ch == '=') break;
        if (!isdigit((unsigned char)ch) && ch != '-') w += ch;
    }
    const size_t h = w.find("HIDE");
    if (h != std::string::npos) w.replace(h, 4, "SHOW");
    return strfmt("%d|%d|", (int)e.kind, e.slot) + w;
}
// worth it however often: a piece made over another or taken away, a cut of the camera
bool ev_always(const VmEvent& e) {
    if (e.kind == VmEvent::CAMERA) return e.text.rfind("camera cut", 0) == 0;
    return e.kind == VmEvent::SECTION && e.gp_old && e.gp_old != e.gp_new;
}
// what is done over and over, as the tooltip names it: "k12 moves", "k6 shown, hidden", "camera shake"
std::string ev_busy_name(const VmEvent& e) {
    if (e.kind == VmEvent::SECTION && e.slot >= 0) {
        if (is_move(e)) return strfmt("k%d moves", e.slot);
        if (e.text.find(" SHOW") != std::string::npos || e.text.find(" HIDE") != std::string::npos) return strfmt("k%d shown, hidden", e.slot);
        return strfmt("k%d", e.slot);
    }
    std::string w;   // the first two words
    int sp = 0;
    for (char ch : e.text) {
        if (ch == ' ' && ++sp == 2) break;
        if (ch != ':') w += ch;
    }
    return w;
}
double ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
const ImVec4 kDim(0.62f, 0.64f, 0.68f, 1), kWarn(1.0f, 0.62f, 0.3f, 1), kGold(1.0f, 0.86f, 0.4f, 1), kCyan(0.3f, 0.95f, 1.0f, 1);
// 07.11.2026: the shots, the groups' keys
const json& jarr(const json& o, const char* k) {
    static const json none = json::array();
    return o.is_object() && o.contains(k) && o[k].is_array() ? o[k] : none;
}
bool jbool(const json& o, const char* k, bool d) {
    return o.is_object() && o.contains(k) && o[k].is_boolean() ? o[k].get<bool>() : d;
}
float cam_dist(const float* a, const float* b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
// 19.11.2026 (S76, the player: "to make the texture one-sided on the picked polygons... just during a cutscene"): a group's key
// has two states from its tick on - "hide" and "one_sided" (true: only its front drawn, whatever makes it two-sided - a mark,
// the room's two-sided texture, the game's own rule; none - as the room has it). Each key holds both: the game takes the last
// key at the tick or before it. The studio sets, moves and takes away each state on its own (KeyCh: the changes of each)
struct KeyCh {
    std::vector<std::pair<int, bool>> c[2];   // 0 hide, 1 one-sided: (the tick of the run, its value from there), each a change
    std::map<int, json> src;                  // the key at each tick it had (the last there: the one the game takes)
};
bool ch_at(const std::vector<std::pair<int, bool>>& c, int t) {   // a state at the tick (before its first change - off)
    bool v = false;
    for (const auto& q : c) {
        if (q.first > t) break;
        v = q.second;
    }
    return v;
}
bool ch_has(const std::vector<std::pair<int, bool>>& c, int t) {   // it changes at the tick
    for (const auto& q : c)
        if (q.first == t) return true;
    return false;
}
void ch_norm(std::vector<std::pair<int, bool>>& c) {   // by the tick (the last at a tick), none that changes nothing
    std::stable_sort(c.begin(), c.end(), [](const std::pair<int, bool>& a, const std::pair<int, bool>& b) { return a.first < b.first; });
    std::vector<std::pair<int, bool>> out;
    bool v = false;
    for (size_t i = 0; i < c.size(); i++) {
        if (i + 1 < c.size() && c[i + 1].first == c[i].first) continue;
        if (c[i].second == v) continue;
        v = c[i].second;
        out.push_back(c[i]);
    }
    c = out;
}
// the keys of the scene (from - to) by their ticks: the last one at a tick (as the game: of two at one tick the later in the keys)
KeyCh keys_split(const json& g, const std::function<int(const json&)>& tick_of, int from, int to) {
    std::vector<std::pair<int, json>> v;
    for (const json& k : jarr(g, "keys")) v.push_back({tick_of(k), k});
    std::stable_sort(v.begin(), v.end(), [](const std::pair<int, json>& a, const std::pair<int, json>& b) { return a.first < b.first; });
    KeyCh K;
    for (const auto& q : v)
        if (q.first >= from && q.first <= to) K.src[q.first] = q.second;
    for (int ch = 0; ch < 2; ch++) {
        for (const auto& kv : K.src) K.c[ch].push_back({kv.first, jbool(kv.second, ch ? "one_sided" : "hide", false)});
        ch_norm(K.c[ch]);
    }
    return K;
}
// 03.12.2026 (S101, the player in ST10D: "as if I start editing it all over again"): an edit of a group's keys in this run of
// the scene (from - to) by what it changes - want, the changes the run has to have (each normalized, as keys_split's). At a tick
// where a state of want changes, the last key there takes both states (none there: a new one, make - its cut + after - at the end
// of the keys); at another tick the keys there that say otherwise go, the last first. Every other key stays as it is and where it
// is in the keys: they are one list for a cutscene id, and one id can have two runs (ST10D's S09E8 of the room start, 0-982, and
// of routine 10, 0-567) - a key this run does not meet (past its end, at a cut it has not) or one that changes nothing in it (two
// at one tick, a Show where it is shown) can be the other run's; their order is the game's (of two at one tick the later)
void keys_edit(json& g, const std::function<int(const json&)>& tick_of, int from, int to, const std::vector<std::pair<int, bool>> (&want)[2],
               const std::function<json(int)>& make) {
    json keys = jarr(g, "keys");
    std::map<int, std::vector<size_t>> at;   // the keys this run meets, at each tick in their order
    for (size_t i = 0; i < keys.size(); i++) {
        const int t = tick_of(keys[i]);
        if (t >= from && t <= to) at[t].push_back(i);
    }
    std::set<int> ticks;
    for (const auto& kv : at) ticks.insert(kv.first);
    for (int ch = 0; ch < 2; ch++)
        for (const auto& q : want[ch])
            if (q.first >= from && q.first <= to) ticks.insert(q.first);
    auto put = [](json& k, const bool* v) {
        k["hide"] = v[0];
        if (v[1]) k["one_sided"] = true;
        else k.erase("one_sided");
    };
    std::vector<char> gone(keys.size(), 0);
    json added = json::array();
    for (int t : ticks) {
        const bool v[2] = {ch_at(want[0], t), ch_at(want[1], t)};
        const auto it = at.find(t);
        std::vector<size_t> ks = it != at.end() ? it->second : std::vector<size_t>();
        auto says = [&](size_t i) { return jbool(keys[i], "hide", false) == v[0] && jbool(keys[i], "one_sided", false) == v[1]; };
        if (ch_has(want[0], t) || ch_has(want[1], t)) {
            if (ks.empty()) {
                json k = make(t);
                put(k, v);
                added.push_back(k);
            } else if (!says(ks.back()))
                put(keys[ks.back()], v);
        } else
            while (!ks.empty() && !says(ks.back())) {
                gone[ks.back()] = 1;
                ks.pop_back();
            }
    }
    json out = json::array();
    for (size_t i = 0; i < keys.size(); i++)
        if (!gone[i]) out.push_back(keys[i]);
    for (const json& k : added) out.push_back(k);
    g["keys"] = out;
}
const char* const kShapeWhy = "cut by the shape in front of the camera";   // disp_why_text
const char* const kKeyWhy = "hidden by its group's key";
// 03.12.2026 (S101, the player in ST10D: "some cutscenes are there, some are not... as if I start editing it all over again"):
// the camera record the runs start in (the census, Page through) - the room's first fixed camera (none: the first view that can
// be looked through), whatever camera the view looks through now. Since S97 the view looks through any camera, a moving one
// too, and a camera's own routine (task 9) starts others (ST10D: camera 0's routine 2 forks 11, the room start's cutscene goes
// on in it): the list and the cutscenes' ticks went with the camera picked
int start_rec_of(const std::vector<CameraRec>& cams, const std::vector<GameCam>& views) {
    for (int k = 0; k < (int)cams.size(); k++) {   // as ui_rooms.cpp fixed_rec: type 1 with an eye and a target
        const uint8_t* p = cams[k].raw;
        if (p[0] == 1 && (s16(p + 52) != s16(p + 44) || s16(p + 54) != s16(p + 46) || s16(p + 56) != s16(p + 48))) return k;
    }
    for (const GameCam& v : views)
        if (v.ok && !v.recs.empty() && v.recs[0] >= 0 && v.recs[0] < (int)cams.size()) return v.recs[0];
    return 0;
}
// (S101) the census's sig: of the room, the waits, the start camera, the flags, then its script (with_script false: all but the
// script - Page through takes a routine's story moment from the census of this room, camera and state, the one of the script
// just before it too while the census of an edit counts: the run again once it is done)
std::string cen_sig(const DiscFile* f, const std::string& script, const VmOptions& o, bool with_script = true,
                    const std::string& entry = std::string()) {
    std::string sig = strfmt("%s|%d|%d|f%p|", f ? f->name.c_str() : "", o.ext_wait, o.start_rec, (const void*)o.figs.get());   // (S188) the figures
    for (auto& kv : o.flags) sig += strfmt("%d=%d,", kv.first, (int)kv.second);
    sig += entry;   // (S143) where Regina comes in (entry_sig)
    if (with_script) sig += strfmt("#%zu", std::hash<std::string>{}(script));
    return sig;
}
// 15.12.2026 (S143): the runs' part of a sig for where Regina comes in - the doors into the room, the one picked (-2 the studio's,
// -1 none), the stage's roster read
std::string entry_sig(const std::vector<VmDoorIn>& doors, int pick, bool roster) {
    std::string s = strfmt("|e%d%s:", pick, roster ? "r" : "");
    for (const VmDoorIn& d : doors) s += strfmt("%X@%d,%d,%d,%d%s;", d.from, d.x, d.y, d.z, d.rot, d.locked ? "L" : "");
    return s;
}
// (S143) a door's key in Comes in from (App::scr_from_)
std::string door_key(const VmDoorIn& d) { return strfmt("%s@%d,%d", d.stem.c_str(), d.x, d.z); }
int stage_of(const DiscFile* f) { return f && f->stem.size() == 5 && f->stem[2] >= '1' && f->stem[2] <= '9' ? f->stem[2] - '0' : 0; }
constexpr int kMomentRuns = 400;   // (S101) the census's story-moment runs, all routines together (each a few milliseconds)

}  // namespace

// 07.11.2026 (player: "in every cutscene there are shots and flights of the camera - split it into them"): the shots - a new one
// where the script takes its camera or lets it go, gives it back or restores it, cuts it to a pose 250 mm away and more (not a
// cut that follows each tick) or jumps it 600 mm and more, or where the room's camera changes
void App::scr_shots_of(const RoomTimeline& tl, std::vector<ScrRun::Shot>& out, int& n_scripted) {
    out.clear();
    n_scripted = 0;
    const int nt = std::max(0, std::min((int)tl.cams.size(), tl.end + 1));
    std::vector<int> ev_cut(nt, -1), ev_take(nt, -1);
    std::vector<char> ev_back(nt, 0);
    for (int i = 0; i < (int)tl.events.size(); i++) {
        const VmEvent& e = tl.events[i];
        if (e.kind != VmEvent::CAMERA || e.tick < 0 || e.tick >= nt) continue;
        auto starts = [&](const char* p) { return e.text.rfind(p, 0) == 0; };
        const bool back = starts("camera back to the room cameras") || starts("camera restored") || starts("camera mode 9 ");
        const bool cut = back || starts("camera cut");
        if (cut && ev_cut[e.tick] < 0) ev_cut[e.tick] = i;
        if (back) ev_back[e.tick] = 1;
        if ((cut || starts("camera glide") || starts("camera fly") || starts("camera orbit") || starts("camera mode")) && ev_take[e.tick] < 0)
            ev_take[e.tick] = i;
    }
    std::vector<int> first;
    if (nt > 0) first.push_back(0);
    for (int t = 1; t < nt; t++) {
        const VmCamera &p = tl.cams[t - 1], &c = tl.cams[t];
        const float mv = std::max(cam_dist(p.eye, c.eye), cam_dist(p.target, c.target));
        bool b = p.scripted != c.scripted || (!c.scripted && c.rec != p.rec) || (c.scripted && mv > 600.0f);
        if (!b && ev_cut[t] >= 0 && (c.scripted || p.scripted) && (mv > 250.0f || ev_back[t])) b = true;
        if (b) first.push_back(t);
    }
    for (size_t k = 0; k < first.size(); k++) {
        ScrRun::Shot s;
        s.from = first[k];
        s.to = k + 1 < first.size() ? first[k + 1] - 1 : nt - 1;
        const VmCamera& c = tl.cams[s.from];
        s.scripted = c.scripted;
        s.rec = c.rec;
        const int ei = ev_cut[s.from] >= 0 ? ev_cut[s.from] : ev_take[s.from];
        if (ei >= 0) {
            s.at = tl.events[ei].at;
            s.nid = tl.events[ei].nid;   // (S81)
            s.tick_guess = tl.events[ei].estimated;
        }
        for (int t = s.from; t <= s.to && !s.path_guess; t++) s.path_guess = !tl.cams[t].exact;
        if (s.scripted)   // where its camera flies: it moves, or orbits
            for (int t = s.from + 1; t <= s.to; t++) {
                const VmCamera &p = tl.cams[t - 1], &q = tl.cams[t];
                if (std::max(cam_dist(p.eye, q.eye), cam_dist(p.target, q.target)) <= 0.5f && q.orbit_left <= 0) continue;
                if (!s.fly.empty() && t - s.fly.back().second <= 3) s.fly.back().second = t;
                else s.fly.push_back({t - 1, t});
            }
        n_scripted += s.scripted ? 1 : 0;
        out.push_back(s);
    }
}

// 23.12.2026 (S188, the player in ST404: "Regina stands not there at all, climbs not so"): what the runs pose the actors by, as the
// game does - the room's models, motions and motion lists, CORE's with Regina (room_vm.h vm_figs): made once a room; the room read
// again (other bytes) - made again
std::shared_ptr<const VmFigs> App::scr_figs(Loaded& L) {
    const FileContent* core = side_content("CORE.DAT");
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (size_t n = 0; n < L.c.blocks.size(); n++) {
        const RamBlock& b = L.c.blocks[n];
        const bool room = (int)n == (int)L.c.room_block;   // the script's bytes aside: a Save of its lines leaves the figures as they are
        const size_t s0 = room ? L.c.room.script_off : 0, s1 = room ? s0 + L.c.room.script_size : 0;
        mix(b.dest);
        mix(b.data.size());
        for (size_t i = 0, step = std::max<size_t>(1, b.data.size() / 64); i < b.data.size(); i += step)
            if (i < s0 || i >= s1) mix(b.data[i]);
    }
    const std::string k = strfmt("%s|%016llx|%p", L.c.file ? L.c.file->name.c_str() : "", (unsigned long long)h, (const void*)core);
    if (k != scr_figs_k_) {
        scr_figs_ = vm_figs(L.c, core);
        scr_figs_k_ = k;
    }
    return scr_figs_;
}

// (S188) the piece a routine is in the list's counting of the room as it is now (or as it was just before an edit of the script,
// while the counting of the edit runs); none - its run is its own
const App::ScrCensus::Part* App::scr_part(Loaded& L, int s) {
    if (s <= 0 || !scr_cen_ || !scr_cen_->err.empty() || !L.c.file) return nullptr;
    if (scr_cen_->sig.compare(0, L.c.file->name.size() + 1, L.c.file->name + "|")) return nullptr;
    return scr_cen_->part_of(s);
}

// 23.12.2026 (S188): the game plays a cutscene with the bake's entry of any command that takes it, the first met (the camera, the
// letterbox, Regina: pt_renderer.c g4_match_id), so an edit made on a piece of it - when that was an item of the list by itself -
// acts there. The piece is no item now: its entry becomes the cutscene's own, its ticks from the cutscene's first (in what is saved
// and in the history's states too: nothing to save nor a step by that alone; the file takes it with the next Save). Not one whose
// id is an item, nor when the cutscene has an entry of its own (the game takes that one)
void App::scr_edits_home(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!E.disp_on || !scr_cen_ || !scr_cen_->err.empty() || !L.c.file || scr_cen_->part.empty()) return;
    if (scr_cen_->sig.compare(0, L.c.file->name.size() + 1, L.c.file->name + "|")) return;
    if (!E.disp.is_object() || !E.disp.contains("scenes") || !E.disp["scenes"].is_array() || E.disp["scenes"].empty()) return;
    std::set<std::string> items;
    for (const ScrCensus::Scene& x : scr_cen_->scenes) {
        items.insert(x.id);
        for (const auto& t : x.twins) items.insert(t.first);
    }
    auto has = [](const json& e, const char* k) { return e.contains(k) && e[k].is_array() && !e[k].empty(); };
    auto plays = [&](const json& e) { return has(e, "groups") || has(e, "shots") || has(e, "pieces") || has(e, "marks"); };
    auto home = [&](json& D, const ScrCensus::Scene& x) {
        if (!D.is_object() || !D.contains("scenes") || !D["scenes"].is_array()) return false;
        json& S = D["scenes"];
        int own = -1, from = -1, base = 0;
        for (int i = 0; i < (int)S.size() && own < 0; i++)
            if (jstr(S[(size_t)i], "id") == x.id) own = i;
        if (own >= 0 && plays(S[(size_t)own])) return false;
        for (const auto& t : x.takes) {
            if (items.count(t.first)) continue;
            for (int i = 0; i < (int)S.size() && from < 0; i++)
                if (jstr(S[(size_t)i], "id") == t.first && plays(S[(size_t)i])) from = i;
            if (from >= 0) {
                base = t.second;
                break;
            }
        }
        if (from < 0) return false;
        json e = S[(size_t)from];
        if (base) {
            for (const char* k : {"from", "to"})
                if (e.contains(k) && e[k].is_number()) e[k] = jint(e, k, 0) + base;
            if (has(e, "groups"))
                for (json& g : e["groups"])
                    if (g.is_object() && has(g, "keys"))
                        for (json& k : g["keys"])
                            if (k.is_object() && k.contains("tick")) k["tick"] = jint(k, "tick", 0) + base;
        }
        e["id"] = x.id;
        if (own >= 0) {   // the cutscene's entry for the texture sides alone: with them
            for (auto it = S[(size_t)own].begin(); it != S[(size_t)own].end(); ++it)
                if (!e.contains(it.key())) e[it.key()] = it.value();
        }
        S[(size_t)from] = e;
        if (own >= 0) S.erase(S.begin() + own);
        return true;
    };
    for (const ScrCensus::Scene& x : scr_cen_->scenes) {
        if (x.parts.empty() || x.other || !x.door.empty() || !home(E.disp, x)) continue;
        home(E.disp_saved, x);
        home(E.hist_now.disp, x);
        home(E.saved.disp, x);
        for (EditSnap& s : E.undo) home(s.disp, x);
        for (EditSnap& s : E.redo) home(s.disp, x);
        fprintf(stderr, "scene edits: %s - an edit kept under a piece of cutscene %s is that cutscene's now, as the game plays it\n",
                L.c.file->stem.c_str(), x.id.c_str());
    }
}

// 07.11.2026: the census of the script (ScrCensus) - every start once, in a thread of its own (a run of 3600 ticks takes some
// milliseconds, the room's routines some tens of them): the same flags, waits and camera as Page through
bool App::scr_census(Loaded& L) {
    RoomEdit& E = L.ed;
    if (scr_cen_job_.valid() && scr_cen_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        std::shared_ptr<const ScrCensus> c = scr_cen_job_.get();
        if (c) scr_cen_ = c;
    }
    if (!L.c.is_room || !L.c.room.script_size || !E.scn_im_ok) return false;
    VmOptions o;
    o.room_start = true;
    o.ext_wait = std::clamp(scr_ext_, 1, 3600);
    if (E.state_view >= 0 && E.state_view < (int)E.states.list.size())
        for (const auto& fl : E.states.list[E.state_view].flags) o.flags[fl.first] = fl.second;
    o.start_rec = start_rec_of(L.c.room.cameras, game_cams(L.c));   // (S101) not the camera the view looks through
    o.keyframe_every = 1 << 20;   // nothing paged through: no keyframes
    // 15.12.2026 (S143): each run with Regina in through its door (the one picked in Comes in from, else the studio's for its
    // routine), the stage's roster and the room block (ROSTER_DINO as the game)
    const std::vector<VmDoorIn> doors = scr_doors(L);
    const int pick = scr_from_pick(L, doors), stage = stage_of(L.c.file), phase = cams_phase(L);
    o.roster = scr_roster(stage);
    o.figs = scr_figs(L);   // 23.12.2026 (S188): its actors in the game's poses, as Page through
    const std::string sig = cen_sig(L.c.file, E.script, o, true, entry_sig(doors, pick, o.roster != nullptr));
    if (scr_cen_ && scr_cen_->sig == sig) {
        scr_edits_home(L);   // (S188)
        return true;
    }
    if (scr_cen_job_.valid()) return false;   // one at a time: the one asked now - when it is done
    o.block = std::make_shared<const Bytes>(L.c.blocks[L.c.room_block].data);
    scr_cen_job_ = std::async(std::launch::async, [room = L.c.room, im = E.scn_im, text = E.script, o, sig, doors, pick, stage,
                                                   phase]() -> std::shared_ptr<const ScrCensus> {
        auto c = std::make_shared<ScrCensus>();
        c->sig = sig;
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<ScriptAtom> atoms;
        if (!script_from_text(im, text, atoms, c->err)) return c;
        // (S143) a run's door: the one picked, else the studio's for its routine (a door scene: the room its dinosaur follows from)
        auto enter = [&](VmOptions& q, int s, const std::string& door) {
            const int di = pick >= 0 ? pick : pick == -1 ? -1 : vm_entry_pick(atoms, s, door, stage, doors);
            if (di >= 0 && di < (int)doors.size()) vm_enter(q, doors[di], room.cameras, phase);
        };
        {   // 09.12.2026 (S115): the routines only a CALL runs, the routines that call them (ScrCensus::callers)
            std::set<int> other = {0};   // started otherwise: the room start, a camera's own, a run zone's, a FORK's, a RESTART's
            for (const auto& cr : room.cameras) other.insert(cr.raw[2]);
            int cur = -1;
            for (const ScriptAtom& a : atoms) {
                if (a.sub >= 0) cur = a.sub;
                if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
                if (a.b[0] == 0x28) {
                    if (a.b.size() >= 32 && a.b[2] == 3) other.insert((int16_t)(a.b[30] | a.b[31] << 8));
                    continue;
                }
                if (a.b[0] != 0x01 && a.b[0] != 0x05 && a.b[0] != 0x0F) continue;
                const int t = (int16_t)(a.b[2] | a.b[3] << 8);
                if (a.b[0] != 0x0F) other.insert(t);
                else if (cur >= 0 && t != cur) c->callers[t].push_back(cur);
            }
            for (int s : other) c->callers.erase(s);
            for (auto& kv : c->callers) {
                std::sort(kv.second.begin(), kv.second.end());
                kv.second.erase(std::unique(kv.second.begin(), kv.second.end()), kv.second.end());
            }
        }
        const int n = (int)script_dir_atoms(im, atoms).size();
        std::set<std::string> seen;
        std::map<std::string, int> item;   // (S31) a cutscene's id -> its item in the list (one that looks as another: that one's)
        std::set<int> cam_subs;            // (S31) the cameras' own routines: task 9 runs each with its camera (room_vm.cpp cam_mode)
        for (const auto& cr : room.cameras)
            if (cr.raw[0] != 0) cam_subs.insert(cr.raw[2]);
        // (S31) the looks of a run, the last one repeated to its end cut (one run ends when all is done, another at max ticks)
        auto trim = [](std::vector<VmLook> v) {
            while (v.size() > 1 && v[v.size() - 1] == v[v.size() - 2]) v.pop_back();
            return v;
        };
        auto look_at = [](const std::vector<VmLook>& v, size_t i) {
            static const VmLook none;
            return v.empty() ? none : v[std::min(i, v.size() - 1)];
        };
        auto span = [](const std::vector<VmLook>& v, int a, int b) {   // the looks of ticks a..b, hashed
            uint64_t h = 1469598103934665603ull;
            for (int t = std::max(0, a); t <= b && t < (int)v.size(); t++) {
                h = (h ^ v[t].sec) * 1099511628211ull;
                h = (h ^ v[t].cam) * 1099511628211ull;
                h = (h ^ (v[t].bars ? 1u : 0u)) * 1099511628211ull;
            }
            return h;
        };
        // 23.12.2026 (S188, the player in ST404: "there is one main cutscene there, when a part of the location collapses and Regina
        // falls and clings to the edge, and then climbs out. Or falls for good... all of it is split into several separate pieces. This
        // cutscene plays quite wrongly"): every start's run first. A routine others only go on as (RESTART; ST404's 5, 6, 7) never
        // starts by itself in the game: its run is the one that comes to it (room_sub_part) - with the flags that lead there, with
        // no button pressed when only the other end of the scene has it
        struct Start {
            int sub_tick = -1, sub_task = -1;
            int by = -1;                               // the routine its run starts with; -1 - itself
            bool mash = true;
            std::map<int, bool> flags;                 // its run's
            std::string visit, story;                  // the flags' words: its actors' visit; its own cutscene's moment
            std::vector<VmScene> scenes;
            std::vector<VmLook> looks;
            std::vector<ScrRun::Shot> shots;
            std::map<int, VmRan> ran;
        };
        const VmWays ways = getenv("DCME_LISTS_PLAIN") ? VmWays() : room_ways(room, im, atoms);   // (checks: every routine by itself)
        std::vector<Start> starts((size_t)std::max(1, n));
        auto keep = [](Start& r, VmOptions& q, RoomTimeline& tl) {   // what the list needs of a run
            int ns = 0;
            scr_shots_of(tl, r.shots, ns);
            r.sub_tick = tl.sub_tick;
            r.sub_task = tl.sub_task;
            r.flags = std::move(q.flags);
            r.scenes = std::move(tl.scenes);
            r.looks = std::move(tl.looks);
            r.ran = std::move(tl.ran);
        };
        int start_runs = 0, never_runs = 0;   // (S114) the story-moment runs: of the routines that start here, of those that do not
        for (int s = 0; s < (int)starts.size(); s++) {
            Start& r = starts[(size_t)s];
            VmOptions q = o;
            q.start_sub = s;
            enter(q, s, std::string());   // (S143)
            VmPart pt;
            if (s > 0 && ways.goes_on(s) && room_sub_part(room, im, atoms, q, pt)) {   // (S188)
                r.by = q.by = pt.by;
                r.mash = q.mash = pt.mash;
                for (const auto& kv : pt.flags) q.flags[kv.first] = kv.second;
                r.story = pt.story;
            }
            // 11.11.2026 (S38f, the player in ST106: "there are no cutscenes with Gail"): with its actors, as the game plays it
            // (one of another visit with no cutscene of its own: its view is not the room start's - kept, Other routines)
            if (s > 0 && r.by < 0) room_sub_flags(im, atoms, s, o.flags, q.flags, &r.visit);
            RoomTimeline tl = room_timeline(room, im, atoms, q);
            // 03.12.2026 (S101, the player in ST10D: "several cutscenes are missing... some are there, some are not"): a routine
            // the room start or a run zone starts, its own cutscene not played here - run in the story moment that plays it (the
            // flags the script tests before it; room_vm.h room_sub_moment). ST10D: routine 10 (0/42 set), 19 (11/48), 22 (0/42, 0/57)
            // 09.12.2026 (S114, the main session's task with the player's words: "show in the room's list of cutscenes the
            // cutscenes a room event starts (not CALL / FORK), the ones played once on entering too. The rule is general for all
            // rooms, no lists"): a routine that never starts here is looked for in a story moment too - its run zone is set only
            // in another one (ST405: routines 15 and 20, zone 6 set by the room start with 0/129, 0/135 and 0/146 set). Their own
            // runs, at most kMomentRuns: the routines that start take theirs as before
            if (s > 0 && r.by < 0) {
                int& used = tl.sub_tick >= 0 ? start_runs : never_runs;
                const int tries = std::min(48, kMomentRuns - used);
                std::map<int, bool> mf;
                int runs = 0;
                bool stopped = false;
                const bool got = room_sub_moment(room, im, atoms, q, mf, &r.story, &tl, tries, &runs, &stopped);
                used += runs;
                c->moment_runs += runs;
                if (stopped && tries < 48) c->moment_cap = true;   // the room's runs ran out, flags still to try
                if (got) {
                    std::vector<int> set;
                    for (const auto& kv : mf) {
                        const auto f = q.flags.find(kv.first);
                        if (kv.second && (f == q.flags.end() || !f->second)) set.push_back(kv.first);
                    }
                    c->moment[s] = {set, r.story};
                    q.flags = mf;
                    tl = room_timeline(room, im, atoms, q);
                } else
                    r.story.clear();
            }
            if (s > 0 && tl.sub_tick < 0) {   // it never starts (in a story moment neither, S114)
                c->never++;
                continue;
            }
            if (s > 0) c->runs.push_back(s);
            keep(r, q, tl);
        }
        // (S188) the pieces: a routine only others go on as or start, in the middle of a cutscene of a start - a piece of it, no item
        // of the list; picked (the Script page's event), it is that whole run at its own tick. The game's own starts first: a piece of
        // one is no start of another
        auto began = [&](int s) { return s == 0 || starts[(size_t)s].sub_tick >= 0; };
        auto own_of = [&](int s, const VmScene& x) {   // a start's cutscenes: the room start's - all, another's - its task's from it on
            return s == 0 || (x.task == starts[(size_t)s].sub_task && x.from >= starts[(size_t)s].sub_tick);
        };
        struct Piece { int top; std::string id; };
        std::map<int, Piece> piece;
        auto find_pieces = [&]() {
            piece.clear();
            for (int pass = 0; pass < 2; pass++)
                for (int s = 0; s < (int)starts.size(); s++) {
                    if (!began(s) || (pass == 0) == ways.inner(s) || piece.count(s)) continue;
                    const Start& r = starts[(size_t)s];
                    for (int i = 0; i < (int)r.scenes.size(); i++)
                        if (own_of(s, r.scenes[i]))
                            for (const auto& kv : r.ran)
                                if (kv.second.scene == i && kv.first != s && ways.inner(kv.first)) piece.emplace(kv.first, Piece{s, r.scenes[i].id});
                }
            for (int s = 1; s < (int)starts.size(); s++) {   // one its caller's run comes to in a cutscene listed: its other end (ST404's 7)
                const Start& r = starts[(size_t)s];
                const auto at = r.ran.find(s);
                if (r.by < 0 || !began(s) || piece.count(s) || at == r.ran.end() || at->second.scene < 0) continue;
                const VmScene& x = r.scenes[(size_t)at->second.scene];
                if (own_of(s, x)) continue;
                int top = -1;
                for (int u = 0; u < (int)starts.size() && top < 0; u++) {
                    if (u == s || !began(u) || piece.count(u)) continue;
                    for (const VmScene& y : starts[(size_t)u].scenes)
                        if (y.id == x.id && own_of(u, y)) top = u;
                }
                if (top >= 0) piece.emplace(s, Piece{top, x.id});
            }
            for (auto& kv : piece)   // a piece of a piece: of what that one is a piece of
                for (int h = 0; h < 64 && piece.count(kv.second.top); h++) kv.second = piece.at(kv.second.top);
        };
        find_pieces();
        {   // one only a FORK of others starts, with a cutscene of its own, in no listed one's run: its callers' run too (ST608's 7: the
            // cutscene with what routine 6 does; ST113's 16: a piece of S06D4 in the moment with 11/59 set)
            bool more = false;
            for (int s = 1; s < (int)starts.size(); s++) {
                Start& r = starts[(size_t)s];
                if (!began(s) || r.by >= 0 || piece.count(s) || !ways.inner(s) || ways.goes_on(s)) continue;
                bool mine = false;
                for (const VmScene& x : r.scenes) mine = mine || own_of(s, x);
                if (!mine) continue;
                VmOptions q = o;
                q.start_sub = s;
                enter(q, s, std::string());
                VmPart pt;
                if (!room_sub_part(room, im, atoms, q, pt)) continue;
                q.by = pt.by;
                q.mash = pt.mash;
                for (const auto& kv : pt.flags) q.flags[kv.first] = kv.second;
                RoomTimeline tl = room_timeline(room, im, atoms, q);
                if (tl.sub_tick < 0) continue;
                Start v;
                v.by = pt.by;
                v.mash = pt.mash;
                v.story = pt.story;
                keep(v, q, tl);
                bool plays = false;   // its cutscene there, or it is in another's
                for (const VmScene& x : v.scenes) plays = plays || (x.task == v.sub_task && x.from >= v.sub_tick);
                const auto at = v.ran.find(s);
                if (!plays && (at == v.ran.end() || at->second.scene < 0)) continue;
                r = std::move(v);
                c->moment.erase(s);
                more = true;
            }
            if (more) find_pieces();
        }
        auto over = [&](const std::map<int, bool>& f) {   // the flags a run sets over the state's
            std::map<int, bool> m;
            for (const auto& kv : f) {
                const auto it = o.flags.find(kv.first);
                if (it == o.flags.end() || it->second != kv.second) m[kv.first] = kv.second;
            }
            return m;
        };
        auto run_of = [&](int s) -> const Start& {   // the run a routine is seen in: a piece - its cutscene's, when that comes to it
            const auto it = piece.find(s);
            return it != piece.end() && starts[(size_t)it->second.top].ran.count(s) ? starts[(size_t)it->second.top] : starts[(size_t)s];
        };
        for (int s = 1; s < (int)starts.size(); s++) {
            if (!began(s) || (!piece.count(s) && starts[(size_t)s].by < 0)) continue;
            const Start& r = run_of(s);
            const int top = &r == &starts[(size_t)s] ? s : piece.at(s).top;
            if (top == s && r.by < 0) continue;   // (its cutscene's run does not come to it, nor has it another: by itself, as before)
            ScrCensus::Part p;
            p.by = r.by >= 0 ? r.by : top;
            p.at = top;
            p.flags = over(r.flags);
            p.mash = r.mash;
            p.story = r.visit + (r.visit.empty() || r.story.empty() ? "" : ", ") + r.story;
            c->part[s] = p;
        }
        std::vector<VmLook> base;                                  // (S31) the room start's looks
        std::vector<std::pair<int, std::vector<VmLook>>> kept;     // (S31) the routines kept, their looks
        for (int s = 0; s < (int)starts.size(); s++) {
            if (!began(s)) continue;
            const Start& tl = run_of(s);
            const bool pc = piece.count(s) > 0;
            const auto ra = tl.ran.find(s);
            const int sub_tick = pc && ra != tl.ran.end() ? ra->second.tick : tl.sub_tick, sub_task = pc && ra != tl.ran.end() ? ra->second.task : tl.sub_task;
            const std::string& story = tl.story;
            const std::vector<ScrRun::Shot>& shots = tl.shots;
            bool mine = false, fresh = false, twinned = false;
            int again = -1;   // (S31) the item of its first cutscene the list has already
            for (int xi = 0; xi < (int)tl.scenes.size(); xi++) {
                const VmScene& x = tl.scenes[(size_t)xi];
                if (s > 0 && !(x.task == sub_task && x.from >= sub_tick)) {
                    // (S188) one its caller's run comes to in a cutscene no start has: that cutscene is its item
                    if (pc || tl.by < 0 || ra == tl.ran.end() || ra->second.scene != xi) continue;   // the room start's, as it ran here
                }
                if (pc && &tl != &starts[(size_t)s] && own_of(piece.at(s).top, x)) continue;   // (S188) an item of the start it is a piece of
                mine = true;
                // (S101) another routine's run of a cutscene the list has (its id), this run or that one in a story moment, more
                // than a second longer or shorter: an item of its own (ST10D's S09E8: the room start's 0-982 goes on in routine 11,
                // routine 10's own ends at 567). Weighed against each item of the id: a run as one of them (the same routine,
                // neither in a story moment, or within a second) is that one again, so one routine playing an id twice, or two
                // routines the same run, give one item
                bool other = false;
                if (seen.count(x.id)) {
                    int as = -1, items = 0;
                    for (int i = 0; i < (int)c->scenes.size() && as < 0; i++) {
                        const ScrCensus::Scene& f = c->scenes[i];
                        if (f.id != x.id) continue;
                        items++;
                        if (f.sub == s || (story.empty() && f.story.empty()) || std::abs((f.to - f.from) - (x.to - x.from)) <= 30) as = i;
                    }
                    if (as >= 0) {
                        if (again < 0) again = as;
                        continue;
                    }
                    other = items > 0;
                }
                if (!other && !seen.insert(x.id).second) {
                    const auto it = item.find(x.id);
                    if (again < 0 && it != item.end()) again = it->second;
                    continue;
                }
                // (S31) one that looks as a cutscene listed tick by tick (a copy of the same in the script): under that one
                const uint64_t lh = span(tl.looks, x.from, x.to);
                int twin = -1;
                for (int i = 0; i < (int)c->scenes.size() && twin < 0; i++)
                    if (c->scenes[i].look == lh && c->scenes[i].to - c->scenes[i].from == x.to - x.from) twin = i;
                if (twin >= 0 && other) {   // (S101) another run that looks as an item: that one again (its id is listed already)
                    if (again < 0) again = twin;
                    continue;
                }
                if (twin >= 0) {
                    item[x.id] = twin;
                    c->scenes[twin].twins.push_back({x.id, s});
                    c->dup++;
                    twinned = true;
                    if (again < 0) again = twin;
                    continue;
                }
                fresh = true;
                ScrCensus::Scene e;
                e.id = x.id;
                e.why = x.why;
                e.sub = s;
                e.from = x.from;
                e.to = x.to;
                e.look = lh;
                e.story = story;   // (S101)
                e.other = other;
                for (const VmScene::Take& t : x.takes)   // (S188)
                    e.takes.push_back({t.at >= 0 ? strfmt("S%04X", (unsigned)t.at) : strfmt("N%d", t.nid), t.tick - x.from});
                for (const ScrRun::Shot& h : shots)   // as its timeline shows them
                    if (h.to >= x.from && h.from <= x.to) {
                        e.shots++;
                        e.scripted += h.scripted ? 1 : 0;
                    }
                c->shots += e.shots;
                c->scripted += e.scripted;
                if (!other) item[x.id] = (int)c->scenes.size();   // (S101) the id's first item stays its item
                c->scenes.push_back(e);
            }
            if (s == 0) {
                base = trim(tl.looks);
                continue;
            }
            if (pc) {   // (S188) a piece: named in the item's tip
                if (fresh) c->own.insert(s);
                c->pieces++;
                continue;
            }
            if (fresh) {
                c->own.insert(s);
                continue;
            }
            if (mine) {   // (S31) it runs a cutscene the list has: under it
                c->same.insert(s);
                if (!twinned) {
                    c->dup++;
                    if (again >= 0) c->scenes[again].by.push_back(s);
                }
                continue;
            }
            if (cam_subs.count(s)) {   // (S31) a camera's own: its shot runs it
                c->cam++;
                continue;
            }
            // (S31) no cutscene of its own: kept when its view is not the room start's at some tick and not as a routine kept
            const std::vector<VmLook> lk = trim(tl.looks);
            int d = -1;
            for (size_t i = 0, e = std::max(lk.size(), base.size()); i < e && d < 0; i++)
                if (look_at(lk, i) != look_at(base, i)) d = (int)i;
            int like = d < 0 ? 0 : -1;
            for (size_t i = 0; i < kept.size() && like < 0; i++)
                if (kept[i].second == lk) like = kept[i].first;
            if (like >= 0) {
                c->alike[like].push_back(s);
                c->dup++;
                continue;
            }
            const VmLook a = look_at(lk, d), b = look_at(base, d);
            c->rest.push_back(s);
            c->first[s] = d;
            c->what[s] = (a.cam != b.cam ? 1 : 0) | (a.sec != b.sec ? 2 : 0) | (a.bars != b.bars ? 4 : 0);
            kept.push_back({s, lk});
        }
        // 10.12.2026 (S122, the player in ST604: "when the dinosaur appears in the doors, its cutscene plays... this camera is not
        // there"; "add it as another kind of scenes... so that I can fix exactly these cameras that happen when the dinosaurs
        // appear, and the scenes"): each FOLLOWER line with a door scene (flags 0 or 2) - an item of its own: the run of the
        // routine it is in plays that scene (VmOptions::door_scene); a line its routine never comes to - none
        {
            int cur = -1;
            for (const ScriptAtom& a : atoms) {
                if (a.sub >= 0) cur = a.sub;
                if (a.kind != ScriptAtom::OP || a.b.size() < 44 || a.b[0] != 0x5B || (a.b[25] != 0 && a.b[25] != 2) || cur < 0) continue;
                VmOptions q = o;
                q.start_sub = cur;
                if (cur > 0) room_sub_flags(im, atoms, cur, o.flags, q.flags);
                q.door_scene = a.old >= 0 ? strfmt("S%04X", (unsigned)a.old) : strfmt("N%d", a.nid);
                enter(q, cur, q.door_scene);   // (S143) Regina in from the room its dinosaur follows from
                RoomTimeline tl = room_timeline(room, im, atoms, q);
                auto plays = [&](const RoomTimeline& t) {
                    for (const VmScene& x : t.scenes)
                        if (x.id == q.door_scene) return true;
                    return false;
                };
                std::string story;
                if (!plays(tl)) {   // behind story flags: the ones the plain run tested set, one, then two at once (32 runs at most)
                    const std::vector<int> ask = tl.asked;
                    std::vector<std::vector<int>> tries;
                    for (size_t x = 0; x < ask.size(); x++) tries.push_back({ask[x]});
                    for (size_t x = 0; x < ask.size(); x++)
                        for (size_t y = x + 1; y < ask.size(); y++) tries.push_back({ask[x], ask[y]});
                    for (size_t z = 0; z < tries.size() && z < 32; z++) {
                        VmOptions q2 = q;
                        for (int f : tries[z]) q2.flags[f] = true;
                        RoomTimeline t2 = room_timeline(room, im, atoms, q2);
                        if (!plays(t2)) continue;
                        tl = std::move(t2);
                        for (int f : tries[z]) story += (story.empty() ? "" : ", ") + strfmt("%d/%d set", f / 1000, f % 1000);
                        c->door_flags[q.door_scene] = {tries[z], story};
                        break;
                    }
                }
                for (const VmScene& x : tl.scenes) {
                    if (x.id != q.door_scene) continue;
                    ScrCensus::Scene e;
                    e.id = x.id;
                    e.why = x.why;
                    e.sub = cur;
                    e.from = x.from;
                    e.to = x.to;
                    e.look = span(tl.looks, x.from, x.to);
                    e.door = strfmt("Dinosaur comes in: actor %d, camera shot %d", a.b[1], a.b[26]);
                    e.story = story;
                    std::vector<ScrRun::Shot> sh;
                    int ns = 0;
                    scr_shots_of(tl, sh, ns);
                    for (const ScrRun::Shot& h : sh)
                        if (h.to >= x.from && h.from <= x.to) {
                            e.shots++;
                            e.scripted += h.scripted ? 1 : 0;
                        }
                    c->shots += e.shots;
                    c->scripted += e.scripted;
                    c->scenes.push_back(e);
                    break;
                }
            }
        }
        for (const auto& kv : piece) {   // (S188) the items' pieces: the start's item of that cutscene, else the id's first (a copy)
            int at = -1;
            for (int i = 0; i < (int)c->scenes.size() && at < 0; i++)
                if (c->scenes[i].sub == kv.second.top && c->scenes[i].id == kv.second.id && c->scenes[i].door.empty()) at = i;
            if (at < 0) {
                const auto it = item.find(kv.second.id);
                if (it != item.end()) at = it->second;
            }
            if (at < 0) continue;
            c->scenes[at].parts.push_back(kv.first);
            const auto p = c->part.find(kv.first);
            if (p != c->part.end()) p->second.item = at;
        }
        // 09.12.2026 (S115): an item of a routine only a CALL runs - under the item its calls go up to (ScrCensus::under): the
        // callers nearest first, the lower first; one that is no such piece and has an item - its first item
        c->under.assign(c->scenes.size(), -1);
        {
            std::map<int, int> item_of;   // routine -> its first item
            for (int i = 0; i < (int)c->scenes.size(); i++) item_of.emplace(c->scenes[i].sub, i);
            for (int i = 0; i < (int)c->scenes.size(); i++) {
                const int s = c->scenes[i].sub;
                if (!c->callers.count(s)) continue;
                std::vector<int> q = {s};
                std::set<int> seen = {s};
                int root = -1;
                for (size_t h = 0; h < q.size() && root < 0 && h < 64; h++) {
                    const auto up = c->callers.find(q[h]);
                    if (up == c->callers.end()) continue;
                    for (int p : up->second) {
                        if (!seen.insert(p).second) continue;
                        const auto it = item_of.find(p);
                        if (!c->callers.count(p) && it != item_of.end()) {
                            root = it->second;
                            break;
                        }
                        q.push_back(p);
                    }
                }
                c->under[i] = root;
            }
        }
        c->ms = ms_since(t0);
        return c;
    });
    return false;
}

void App::scr_pick(int s, const std::string& id) {
    // 10.12.2026 (S122): a door scene of the list (its item's door) - the run of its routine plays it; any other pick, none
    std::string door;
    if (scr_cen_ && !id.empty())
        for (const ScrCensus::Scene& x : scr_cen_->scenes)
            if (x.sub == s && x.id == id && !x.door.empty()) door = id;
    const bool door_new = door != scr_door_ || (!door.empty() && scr_door_f_ != sel_.f);
    scr_door_ = door;
    scr_door_f_ = door.empty() ? nullptr : sel_.f;
    scr_door_sub_ = door.empty() ? -1 : s;
    scr_on_ = true;
    scr_play_ = false;
    scr_jump_ = true;   // to its cutscene's first tick
    if (s != scr_start_ || door_new) {
        scr_start_ = s;
        scr_tick_ = 0;
        scr_scene_ = -1;
        scr_grp_ = -1;
        scr_want_scene_ = id;   // scr_fresh finds it in the new run
        return;
    }
    scr_want_scene_.clear();
    if (id.empty() || !scr_.tl) return;
    for (int i = 0; i < (int)scr_.tl->scenes.size(); i++)
        if (scr_.tl->scenes[i].id == id && scr_scene_ != i) {
            scr_scene_ = i;
            scr_grp_ = -1;
        }
}

// 10.12.2026 (S122): the door scene's camera - its FOLLOWER line's eye (+36) and target (+28), as the game reads them: the studio's
// view looks through it, or the line takes the view's eye and target (one step of the history; the run plays it anew)
bool App::scr_door_cam(Loaded& L, bool from_view) {
    RoomEdit& E = L.ed;
    if (scr_door_.empty() || !scenario_sync(L)) return false;
    for (ScriptAtom& a : E.scn_atoms) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 44 || a.b[0] != 0x5B) continue;
        if ((a.old >= 0 ? strfmt("S%04X", (unsigned)a.old) : strfmt("N%d", a.nid)) != scr_door_) continue;
        auto get = [&](int at) { return (float)(int16_t)(a.b[at] | (a.b[at + 1] << 8)); };
        if (!from_view) {
            const float e[3] = {get(36), get(38), get(40)}, t[3] = {get(28), get(30), get(32)};
            v3d_.look_from(e, t);
            return true;
        }
        float e[3], t[3];
        v3d_.eye_mm(e);
        v3d_.target_mm(t);
        int ei[3], ti[3];
        for (int q = 0; q < 3; q++) {
            ei[q] = std::clamp((int)lroundf(e[q]), -32768, 32767);
            ti[q] = std::clamp((int)lroundf(t[q]), -32768, 32767);
        }
        if (ei[0] == ti[0] && ei[1] == ti[1] && ei[2] == ti[2]) return false;   // it would be no camera
        for (int q = 0; q < 3; q++) {
            a.b[36 + q * 2] = (uint8_t)(ei[q] & 0xFF);
            a.b[37 + q * 2] = (uint8_t)((ei[q] >> 8) & 0xFF);
            a.b[28 + q * 2] = (uint8_t)(ti[q] & 0xFF);
            a.b[29 + q * 2] = (uint8_t)((ti[q] >> 8) & 0xFF);
        }
        E.hist_next = "Door scene camera " + scr_door_ + " from the view";
        return scenario_commit(L);
    }
    return false;
}

bool App::scr_fresh(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!L.c.is_room || !L.c.room.script_size) {
        if (scr_.f || scr_.tl) scr_ = ScrRun();
        run_f_ = nullptr;
        return false;
    }
    ensure_edit(L);
    std::string err;
    if (!E.scn_im_ok && script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, E.scn_im, err)) E.scn_im_ok = true;
    states_fresh(L);
    run_sync(L);   // 08.11.2026 (S22b2): another room - from its start; what runs and the Script page's event in step
    scr_census(L);   // 23.12.2026 (S188): on the Script page too (an event that is a piece of a cutscene: that whole cutscene)
    VmOptions o;
    o.start_sub = std::max(0, scr_start_);
    o.room_start = true;
    o.ext_wait = std::clamp(scr_ext_, 1, 3600);
    o.wait_events = true;   // 08.11.2026 (S22b2): the Script page's Timeline shows this run - its Wait bars
    o.model = true;         // 03.12.2026 (S102): the game's room model tick by tick (Page through's Always: App::scr_holds)
    if (scr_door_f_ == L.c.file && scr_door_sub_ == o.start_sub) o.door_scene = scr_door_;   // (S122) the door scene picked
    if (!E.cams.empty() && E.cams.size() == L.c.room.cameras.size() * sizeof(CameraRec))   // (S102) his cameras' routines
        for (size_t i = 0; i + sizeof(CameraRec) <= E.cams.size(); i += sizeof(CameraRec)) o.model_roots.push_back(E.cams[i + 2]);
    {   // (S102, the fifth round) the groups his bake lets the game's model hold (md_group_ok): a piece Always or Force, none Never
        std::set<uint32_t> al, nv;
        for (const json& p : jarr(E.disp, "pieces")) {
            uint32_t gp = 0;
            if (!hex_parse(jstr(p, "gp"), gp)) continue;
            const std::string s = jstr(p, "show");
            if (s == "always" || s == "force") al.insert(gp & 0x1FFFFFu);
            else if (s == "never") nv.insert(gp & 0x1FFFFFu);
        }
        for (uint32_t g : al)
            if (!nv.count(g)) o.model_groups.push_back(g);
        o.model_groups_on = true;
    }
    if (E.state_view >= 0 && E.state_view < (int)E.states.list.size())
        for (const auto& fl : E.states.list[E.state_view].flags) o.flags[fl.first] = fl.second;
    o.start_rec = start_rec_of(L.c.room.cameras, game_cams(L.c));   // (S101) as the census: not the camera the view looks through
    // 15.12.2026 (S143): Regina in through her door (Comes in from: the one picked, else the studio's for the routine), the stage's
    // roster (ROSTER_DINO as the game); the census's sig has the same part
    const std::vector<VmDoorIn> doors = scr_doors(L);
    o.roster = scr_roster(stage_of(L.c.file));
    o.figs = scr_figs(L);   // 23.12.2026 (S188): the actors in the game's poses
    const std::string esig = entry_sig(doors, scr_from_pick(L, doors), o.roster != nullptr);
    // 03.12.2026 (S101): a routine the census found a story moment for - run with its flags (its own cutscene, as the list has it)
    std::vector<int> moment;
    std::string moment_why;
    const ScrCensus::Part* part = nullptr;   // (S188) a piece of a cutscene: the run it is a piece of
    if ((o.start_sub > 0 || !o.door_scene.empty()) && scr_cen_) {
        const std::string cs = cen_sig(L.c.file, E.script, o, false, esig);
        const bool now = scr_cen_->sig.size() > cs.size() && scr_cen_->sig.compare(0, cs.size(), cs) == 0 && scr_cen_->sig[cs.size()] == '#';
        // 23.12.2026 (S188): the room's list is being counted anew (a Save read the room again, another door picked): as the list
        // before it had the routine, until that is done - a piece ran by itself meanwhile and the playhead went from its place
        const bool was = !now && scr_cen_job_.valid() && scr_cen_->sig.compare(0, L.c.file->name.size() + 1, L.c.file->name + "|") == 0;
        if (now || was) {
            if (o.door_scene.empty()) part = scr_cen_->part_of(o.start_sub);
            const auto it = scr_cen_->moment.find(o.start_sub);
            const auto dr = scr_cen_->door_flags.find(o.door_scene);   // (S122) a door scene: the flags its census run set, not the routine's
            if (!o.door_scene.empty()) {
                if (dr != scr_cen_->door_flags.end()) {
                    moment = dr->second.first;
                    moment_why = dr->second.second;
                }
            } else if (it != scr_cen_->moment.end() && !part) {
                moment = it->second.first;
                moment_why = it->second.second;
            }
        }
    }
    {   // (S143) after the census's sig: her door gives the start camera
        const int di = scr_entry(L, doors, part ? part->at : o.start_sub, o.door_scene);
        if (di >= 0) vm_enter(o, doors[di], L.c.room.cameras, cams_phase(L));
    }
    // 23.12.2026 (S188): a piece of a cutscene - its cutscene's run, the playhead's start where it comes to the piece; the end of a
    // scene that counts button presses - the one picked (Ending), kept from piece to piece of one cutscene
    auto scene_of = [&](int s) {   // the start of the cutscene it is a piece of
        const ScrCensus::Part* p = scr_part(L, s);
        return p && p->item >= 0 && p->item < (int)scr_cen_->scenes.size() ? scr_cen_->scenes[(size_t)p->item].sub : s;
    };
    if (scr_mash_f_ != L.c.file || (scr_mash_sub_ != o.start_sub && scene_of(scr_mash_sub_) != scene_of(o.start_sub))) scr_mash_ = -1;
    scr_mash_f_ = L.c.file;
    scr_mash_sub_ = o.start_sub;
    if (part) {
        o.by = part->by;
        o.mash = part->mash;
    }
    if (scr_mash_ >= 0) o.mash = scr_mash_ != 0;
    // 13.11.2026 (S54, Go on): the flags the player let the game set - of this room, start and state only
    if (scr_raise_f_ != L.c.file || scr_raise_sub_ != o.start_sub || scr_raise_state_ != E.state_view) {
        scr_raise_.clear();
        scr_raise_f_ = L.c.file;
        scr_raise_sub_ = o.start_sub;
        scr_raise_state_ = E.state_view;
    }
    o.raise_at = scr_raise_;
    std::string sig = strfmt("%zu|%d|%d|%d|", std::hash<std::string>{}(E.script), o.start_sub, o.ext_wait, o.start_rec);
    for (auto& kv : o.flags) sig += strfmt("%d=%d,", kv.first, (int)kv.second);
    for (auto& kv : o.raise_at) sig += strfmt("r%d@%d,", kv.first, kv.second);
    for (int k : moment) sig += strfmt("m%d,", k);   // (S101)
    for (int k : o.model_roots) sig += strfmt("c%d,", k);   // (S102)
    for (uint32_t g : o.model_groups) sig += strfmt("g%X,", g);   // (S102, the fifth round) his Always, Force and Never
    sig += "d" + o.door_scene + ",";   // (S122)
    sig += strfmt("b%d,h%d,f%p,", o.by, (int)o.mash, (const void*)o.figs.get());   // (S188)
    if (part)
        for (const auto& kv : part->flags) sig += strfmt("p%d=%d,", kv.first, (int)kv.second);
    sig += strfmt("e%X@%d,%d,%d,%d%s,", o.from_room, (int)o.regina[0], (int)o.regina[1], (int)o.regina[2], o.regina_yaw, o.roster ? "r" : "");   // (S143)
    if (scr_.f == L.c.file && scr_.sig == sig) return scr_.tl != nullptr;
    std::string scene_id = scr_.tl && scr_scene_ >= 0 && scr_scene_ < (int)scr_.tl->scenes.size() ? scr_.tl->scenes[scr_scene_].id : std::string();
    if (!scr_want_scene_.empty()) {   // the cutscene the list picked
        scene_id = scr_want_scene_;
        scr_want_scene_.clear();
    }
    ScrRun r;
    r.f = L.c.file;
    r.sig = sig;
    if (!E.scn_im_ok) r.err = "The script is not read: " + err;
    else if (!script_from_text(E.scn_im, E.script, r.atoms, err)) r.err = "The script's text: " + err;
    else {
        const auto t0 = std::chrono::steady_clock::now();
        // 11.11.2026 (S38f, the player in ST106: "there are no cutscenes with Gail"): a routine the room start of another visit
        // starts with actors this state's start removes - the flags of that visit too (the sig: of the script, start and state)
        if (part) {   // (S188) as the census ran the cutscene it is a piece of
            for (const auto& kv : part->flags) o.flags[kv.first] = kv.second;
            r.story = part->story;
        } else if (o.start_sub > 0)
            room_sub_flags(E.scn_im, r.atoms, o.start_sub, o.flags, o.flags, &r.story);
        for (int k : moment) o.flags[k] = true;   // (S101) its story moment, over them (as the census ran it)
        if (!moment_why.empty()) r.story += (r.story.empty() ? "" : ", ") + moment_why;
        o.block = std::make_shared<const Bytes>(L.c.blocks[L.c.room_block].data);   // (S143) the place lists of ROSTER_DINO
        o.big = ride_big_groups(L.c);   // 25.12.2026 (S193): the walls that go (Lamps: the lights ride with them)
        r.tl = std::make_shared<const RoomTimeline>(room_timeline(L.c.room, E.scn_im, r.atoms, o));
        r.scene_subs = room_scene_subs(E.scn_im, r.atoms);
        r.cams = ride_cam_sorts(L.c.room, r.atoms);   // (S195)
        scr_shots_of(*r.tl, r.shots, r.n_scripted);
        // the events worth it: the visible ones but what the script does to one thing over and over (a fan turning, a light
        // blinking, the camera shaking); a piece made over another or taken away, a cut of the camera - always
        std::map<std::string, int> per;
        for (const VmEvent& e : r.tl->events)
            if (e.visible && !ev_always(e)) per[ev_stem(e)]++;
        std::set<int> ticks;
        r.major.reserve(r.tl->events.size());
        for (const VmEvent& e : r.tl->events) {
            bool m = e.visible;
            if (m && !ev_always(e) && per[ev_stem(e)] > 12) {
                m = false;
                r.busy.insert(ev_busy_name(e));
            }
            r.major.push_back(m ? 1 : 0);
            if (m && e.tick > 0) ticks.insert(e.tick);
        }
        r.big.assign(ticks.begin(), ticks.end());
        r.ms = ms_since(t0);
    }
    // (S188) the end picked has not this piece (she did not fall: no routine 7): the cutscene it is a piece of, with that end
    if (part && scr_mash_ >= 0 && r.tl && r.tl->sub_tick < 0 && part->item >= 0 && part->item < (int)scr_cen_->scenes.size() &&
        scr_cen_->scenes[(size_t)part->item].sub != o.start_sub) {
        const ScrCensus::Scene& x = scr_cen_->scenes[(size_t)part->item];
        scr_start_ = scr_mash_sub_ = x.sub;
        scr_want_scene_ = x.id;
        scr_scene_ = -1;
        scr_grp_ = -1;
        return scr_fresh(L);
    }
    r.titles = sub_titles(L, true);
    scr_ = std::move(r);
    scr_scene_ = -1;   // the scene picked is kept by its id
    if (scr_.tl) {
        for (int i = 0; i < (int)scr_.tl->scenes.size(); i++)
            if (!scene_id.empty() && scr_.tl->scenes[i].id == scene_id) scr_scene_ = i;
        scr_tick_ = std::clamp(scr_tick_, 0, scr_.tl->end);
    }
    scr_ev_seen_ = -1;
    return scr_.tl != nullptr;
}

const VmState* App::scr_state(int tick) {
    if (!scr_.tl) return nullptr;
    tick = std::clamp(tick, 0, scr_.tl->end);
    if (scr_.tick != tick) {
        scr_.st = scr_.tl->at(tick);
        scr_.tick = tick;
    }
    return &scr_.st;
}

// 25.12.2026 (S195): of two versions of a wall at one place the later one of the console's order is seen (rides.h ride_painted, the
// game's DC_ROOM_PAINTED) - what the run has painted over at a tick. gone - what the room's marks leave out (in order)
const RidePainted* App::scr_painted(Loaded& L, int tick, const std::vector<uint64_t>& gone) {
    const VmState* s = scr_state(tick);
    if (!s) return nullptr;
    size_t h = gone.size() + 1;
    for (uint64_t q : gone) h = h * 1099511628211ull ^ (size_t)q;
    if (scr_.paint_h != h || scr_.paint.size() > 600) scr_.paint.clear();
    scr_.paint_h = h;
    auto it = scr_.paint.find(s->tick);
    if (it == scr_.paint.end()) it = scr_.paint.emplace(s->tick, ride_painted(L.c, *s, &scr_.cams, &gone)).first;
    return &it->second;
}

// 08.11.2026 (S22b2, D8 "one timeline"): Play of Display's Script and of the Script page's Timeline - one playhead, moved on in
// frame() on any page: 30 ticks a second, as the game's runner; Display's to the end of the cutscene it plays in (else of the
// run), the Timeline's to its event's end (scr_play_to_)
void App::scr_advance(float dt) {
    if (!scr_play_ || !scr_.tl) return;
    const VmScene* sc = scr_tl_scene();
    int stop = sc && scr_tick_ >= sc->from && scr_tick_ <= sc->to ? sc->to : scr_.tl->end;
    if (scr_play_to_ >= 0) stop = std::min(scr_play_to_, scr_.tl->end);
    scr_play_t_ += dt * 30.0;
    const int step = (int)scr_play_t_;
    scr_play_t_ -= step;
    if (step > 0) {
        scr_tick_ += step;
        if (scr_tick_ >= stop) {
            scr_tick_ = stop;
            scr_play_ = false;
        }
    }
}

// 08.11.2026 (S22b2, D8): what runs is one choice in two places - Display's list (scr_start_) and the Script page's event
// (E.scn_ev, its list and the drawer's). The event picked anew: what runs - its subroutine (unless what runs is one of its own
// already); a start picked anew: the event it is of. Another room: from its start
void App::run_sync(Loaded& L) {
    RoomEdit& E = L.ed;
    if (run_f_ != L.c.file) {   // another room: from its start
        run_f_ = L.c.file;
        scr_tick_ = 0;
        scr_scene_ = -1;
        scr_play_ = false;
        scr_play_to_ = -1;
        scr_start_ = 0;
        scr_scene_marks_ = false;
        scr_grp_ = scr_drag_g_ = scr_drag_k_ = -1;
        scr_scrub_ = false;
        run_ev_ = -2;
        run_sub_ = 0;
    }
    if (!scenario_sync(L)) return;
    const std::vector<ScnRegion>& R = E.scn.regions;
    auto in = [&](int g, int s) { return g >= 0 && g < (int)R.size() && std::find(R[g].subs.begin(), R[g].subs.end(), s) != R[g].subs.end(); };
    const bool ev_ok = E.scn_ev >= 0 && E.scn_ev < (int)R.size() && !R[E.scn_ev].subs.empty();
    if (ev_ok && E.scn_ev != run_ev_) {   // the event picked anew: what runs - its subroutine
        if (!in(E.scn_ev, scr_start_)) {
            scr_start_ = R[E.scn_ev].subs[0];
            scr_tick_ = 0;
            scr_scene_ = -1;
            scr_grp_ = -1;
            scr_want_scene_.clear();
            scr_play_ = false;
            scr_jump_ = true;   // Display: to its cutscene's first tick (the Timeline puts the tick in its event)
        }
    } else if (scr_start_ != run_sub_ || !ev_ok) {   // what runs picked anew (or no event yet): the event it is of
        int g = in(E.scn_ev, scr_start_) ? E.scn_ev : -1;
        for (int i = 0; i < (int)R.size() && g < 0; i++)
            if (in(i, scr_start_)) g = i;
        if (g >= 0 && g != E.scn_ev) {
            E.scn_ev = g;
            E.scn_sel.clear();
            scenario_refresh(L);
        }
    }
    run_ev_ = E.scn_ev;
    run_sub_ = scr_start_;
}

// 13.11.2026 (S57, the player in ST204: "you keep spawning a copy of the room while a cutscene plays - the whole room, moved
// somewhere; three of one room here. There must be one static room, the cameras go about it and the script switches the
// dynamic objects, that is all"): his pieces of picked polygons (two boards of the shell 104FDC in ST204; in ST103, ST109,
// ST201 too) have CREATEs naming the group the polygons came from, and room_tris_vm drew that whole group at each of them.
// Their own triangles instead; one the build cannot make draws nothing, never its source group
std::map<int64_t, const std::vector<MTri>*> App::scr_own(Loaded& L, std::map<int64_t, uint8_t>* dyn) {
    static const std::vector<MTri> none;
    std::map<int64_t, const std::vector<MTri>*> r;
    if (dyn) dyn->clear();
    fk_prepare(L);   // fp_tris (pieces_fresh too)
    if (!L.ed.pieces.is_array()) return r;
    for (const json& p : L.ed.pieces) {
        const std::string f = p.value("from", std::string());
        if (f.empty() || p.value("deleted", false)) continue;
        const int64_t a = p.value("at", (int64_t)-1);
        if (a < 0) continue;
        const int64_t key = a >= (int64_t)kNewPieceAt ? -1 - (a - (int64_t)kNewPieceAt) : a;
        auto ft = L.fp_tris.find(f);
        if (ft == L.fp_tris.end()) ft = L.fp_tris.find(upper(f));
        r[key] = ft != L.fp_tris.end() ? &ft->second : &none;
        if (dyn) (*dyn)[key] = kind_dynamic(piece_kind(L, p)) ? 1 : 0;
    }
    return r;
}

bool App::scr_view(Loaded& L, std::vector<MTri>& out, std::vector<MTri>* hid, std::vector<uint8_t>* dyn) {
    scr_gone_.clear();
    scr_gone_k_.clear();
    scr_gone_hid_.clear();
    scr_src_.clear();
    if (hid) hid->clear();
    if (dyn) dyn->clear();
    if (!scr_on_ || !scr_fresh(L)) return false;
    const RoomTimeline& tl = *scr_.tl;
    const int tick = std::clamp(scr_tick_, 0, tl.end);
    // 13.11.2026 (S54, the player: "random geometry, other textures in Page through"): the room as Display composes it - the
    // body, the item models at their items, the pieces of other rooms and of picked polygons (room_body_tris, whole) - without
    // the groups the script's CREATEs name; those as the script has them at the tick (room_tris_vm, its sections only)
    std::vector<uint8_t> bdyn;
    const std::vector<MTri> base = room_body_tris(L, true, &bdyn, true);
    std::map<int64_t, uint8_t> own_dyn;
    const std::map<int64_t, const std::vector<MTri>*> own = scr_own(L, &own_dyn);   // (S57)
    const MeshPart* mp = nullptr;
    for (auto& m : L.c.meshes)
        if (m.kind == "room" && m.block >= 0) {
            mp = &m;
            break;
        }
    auto gp_of = [&](int g) { return mp && g >= 0 && g < (int)mp->hdrs.size() ? (mp->block_dest + mp->hdrs[(size_t)g]) & 0x1FFFFFu : 0u; };
    const std::set<uint32_t> named(tl.named.begin(), tl.named.end());
    std::vector<int> src, hsrc;
    const VmState& now = *scr_state(tick);
    const std::vector<MTri> sec = room_tris_vm(L.c, tl, now, &src, hid, &hsrc, false, &own);
    out.clear();
    out.reserve(base.size() + sec.size());
    for (size_t i = 0; i < base.size(); i++) {
        // (S57) a piece of picked polygons or of another room (group 0xFFFF) is the script's as well: drawn where and while
        // its section stands at the tick (room_tris_vm), not at every place of every state
        if (base[i].group == 0xFFFF || named.count(gp_of(base[i].group))) continue;
        out.push_back(base[i]);
        scr_src_.push_back(-1);   // 08.11.2026: the slots of what it shows, then of what it hides (disp_all_ has them in that order)
        if (dyn) dyn->push_back(i < bdyn.size() ? bdyn[i] : 0);
    }
    std::map<uint32_t, uint8_t> gdyn;   // a section's group the game changes: outlined, as in Display
    for (size_t i = 0; i < sec.size(); i++) {
        out.push_back(sec[i]);
        scr_src_.push_back(i < src.size() ? src[i] : -1);
        if (!dyn) continue;
        if (sec[i].group == 0xFFFF) {   // (S57) a piece with triangles of its own: its kind, as Display outlines it
            const int k = i < src.size() ? src[i] : -1;
            const auto od = k >= 0 && k < kVmSections ? own_dyn.find(now.sec[k].at) : own_dyn.end();
            dyn->push_back(od != own_dyn.end() ? od->second : 0);
            continue;
        }
        const uint32_t gp = gp_of(sec[i].group);
        auto it = gdyn.find(gp);
        if (it == gdyn.end()) it = gdyn.emplace(gp, group_dyn_word(L, gp).empty() ? 0 : 1).first;
        dyn->push_back(it->second);
    }
    if (hid) scr_src_.insert(scr_src_.end(), hsrc.begin(), hsrc.end());
    // the last change worth it at the tick or before it, 30 ticks at most: the pieces it hid, replaced or moved (not the
    // ones the script moves over and over), where they stood
    int pc = -1;
    for (int t : scr_.big)
        if (t <= tick) pc = std::max(pc, t);
    if (pc > 0 && tick - pc <= 30) {
        const VmState a = tl.at(pc - 1), b = tl.at(pc);
        std::set<int> slots;   // the pieces the events worth it touched there that were drawn and are no longer as they were
        for (size_t i = 0; i < tl.events.size() && i < scr_.major.size(); i++) {
            const VmEvent& e = tl.events[i];
            if (e.tick != pc || !scr_.major[i] || e.kind != VmEvent::SECTION || e.slot < 0 || e.slot >= kVmSections) continue;
            const VmSection &x = a.sec[e.slot], &y = b.sec[e.slot];
            const bool same = x.alive == y.alive && x.shown == y.shown && x.gp == y.gp && x.sort_mode == y.sort_mode && x.parent == y.parent &&
                              !memcmp(x.place, y.place, sizeof x.place) && !memcmp(x.turn, y.turn, sizeof x.turn);
            // 07.11.2026: the whole room (not Script's set) draws what the script only hid, where it stood - nothing went there
            const bool stays = !scr_set_only_ && y.alive && x.gp == y.gp && x.parent == y.parent && !memcmp(x.place, y.place, sizeof x.place) &&
                               !memcmp(x.turn, y.turn, sizeof x.turn);
            if (!x.alive || !x.shown || same || stays) continue;
            slots.insert(e.slot);
            // 03.12.2026 (S102): only hid it - it stands as it stood there and at the tick: disp_refresh takes its outline away
            // when the room's set draws it (Always holds it, as the game's room model)
            auto stood = [&](const VmSection& q) {
                return q.alive && q.gp == x.gp && q.parent == x.parent && !memcmp(q.place, x.place, sizeof x.place) && !memcmp(q.turn, x.turn, sizeof x.turn);
            };
            if (stood(y) && stood(now.sec[e.slot])) scr_gone_hid_.insert(e.slot);
        }
        if (!slots.empty()) {
            std::vector<int> psrc;
            const std::vector<MTri> before = room_tris_vm(L.c, tl, a, &psrc, nullptr, nullptr, true, &own);   // (S57)
            for (size_t i = 0; i < before.size() && i < psrc.size(); i++)
                if (psrc[i] >= 0 && slots.count(psrc[i])) {
                    scr_gone_.push_back(before[i]);
                    scr_gone_k_.push_back(psrc[i]);
                }
        }
    }
    return true;
}

std::vector<const json*> App::scr_scene_now(const json& D) {
    std::vector<const json*> r;
    if (!scr_on_ || !scr_.tl || !D.is_object() || !D.contains("scenes") || !D["scenes"].is_array()) return r;
    for (const json& e : D["scenes"]) {
        const std::string id = jstr(e, "id");
        for (const VmScene& s : scr_.tl->scenes)
            if (s.id == id && scr_tick_ >= s.from + jint(e, "from", 0) && scr_tick_ <= s.from + jint(e, "to", s.to - s.from)) {
                r.push_back(&e);
                break;
            }
    }
    return r;
}

json* App::scr_scene_entry(json& D, bool make) {
    if (!scr_.tl || scr_scene_ < 0 || scr_scene_ >= (int)scr_.tl->scenes.size() || !D.is_object()) return nullptr;
    const VmScene& s = scr_.tl->scenes[scr_scene_];
    if (!D.contains("scenes") || !D["scenes"].is_array()) {
        if (!make) return nullptr;
        D["scenes"] = json::array();
    }
    for (json& e : D["scenes"])
        if (jstr(e, "id") == s.id) return &e;
    if (!make) return nullptr;
    D["scenes"].push_back(json{{"id", s.id}, {"from", 0}, {"to", std::max(0, s.to - s.from)}, {"pieces", json::array()}, {"marks", json::array()}});
    return &D["scenes"].back();
}

void App::scr_panel(Loaded& L) {
    if (!scr_probe_.empty() && scr_probe_n_ >= 0) scr_probe(L);
    if (!list_probe_.empty() && list_probe_n_ >= 0) list_probe(L);   // 09.11.2026 (S31)
    if (!L.c.is_room || !L.c.room.script_size) return;
    // 13.12.2026 (S125b, the player: "you removed from Edit Mesh the editing of the geometry in cutscenes and in events while they
    // run - I need it; join Script and Edit Mesh, but do not just delete what is needed"): the section back for all (S125 kept it
    // for the checks only); one run and one playhead with the Script page - going between the two pages of a room keeps the tick
    // Play: scr_advance in frame() (08.11.2026, S22b2: one playhead with the Script page's Timeline, on any page)
    if (scr_on_) scr_fresh(L);
    std::string head = "Script###dscript";
    if (scr_on_ && scr_.tl) {   // 07.11.2026: the shot at the tick
        const int s = scr_shot_of(scr_tick_);
        head = "Script: " + (s >= 0 ? scr_shot_label(L, s) + ", " : std::string()) + strfmt("tick %d###dscript", scr_tick_);
    }
    if (!scr_probe_.empty() || !shot_probe_.empty() || !one_probe_.empty() || !list_probe_.empty() || !play_probe_.empty() || list_open_)
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);   // checks: the section on the shot (S92: --panel-probe's list open too)
    if (scr_open_once_) {   // (S125b) from the Script page's Page through: open, its Timeline at the bottom, the shot's panel
        scr_open_once_ = false;
        if (!pop_[kPopCat + kCatScript].on) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    }
    if (!cat_begin(kCatScript, head, 0)) return;   // 07.11.2026: Pop out at its right; out - its body in a window of its own
    scr_body(L);
    cat_end(kCatScript);
}

// 07.11.2026 (player: "in every cutscene there are shots and flights of the camera - split it into them; which camera, which
// shot"; "pick polygons, they become a group - one row of the timeline - when you set a Hide / Show key on it; or a key over a
// whole shot"): the shot of a tick (scr_.shots by their first ticks), -1 none
int App::scr_shot_of(int tick) const {
    const std::vector<ScrRun::Shot>& v = scr_.shots;
    int lo = 0, hi = (int)v.size() - 1, r = -1;
    while (lo <= hi) {
        const int m = (lo + hi) / 2;
        if (v[m].from <= tick) {
            r = m;
            lo = m + 1;
        } else
            hi = m - 1;
    }
    return r >= 0 && tick <= v[r].to ? r : -1;
}

const VmScene* App::scr_tl_scene() const {
    if (!scr_.tl || scr_.tl->scenes.empty()) return nullptr;
    const std::vector<VmScene>& S = scr_.tl->scenes;
    if (scr_scene_ >= 0 && scr_scene_ < (int)S.size()) return &S[scr_scene_];
    for (const VmScene& s : S)
        if (scr_tick_ >= s.from && scr_tick_ <= s.to) return &s;
    if (scr_.tl->opt.by >= 0) {   // (S188) a piece: the cutscene it starts in
        const auto it = scr_.tl->ran.find(scr_start_);
        if (it != scr_.tl->ran.end() && it->second.scene >= 0 && it->second.scene < (int)S.size()) return &S[(size_t)it->second.scene];
    }
    if (scr_start_ > 0) {   // the scene of what runs: its subroutine's, else the first after it began
        for (const VmScene& s : S)
            if (s.sub == scr_start_ || (scr_.tl->sub_task >= 0 && s.task == scr_.tl->sub_task)) return &s;
        for (const VmScene& s : S)
            if (s.from >= scr_.tl->sub_tick) return &s;
    }
    return &S[0];
}

// its cut command's old place ("0FE4"; met again in the scene - "0FE4.2"), a new command's number ("N3"; S81 - it was "#3": the
// file names both by the command's place in the script built, roombake.h ScriptPlaces), else its number among the scene's
// shots of the script's camera ("#3")
std::string App::scr_shot_key(const VmScene& sc, int s) const {
    if (s < 0 || s >= (int)scr_.shots.size()) return std::string();
    const ScrRun::Shot& x = scr_.shots[s];
    auto in_sc = [&](const ScrRun::Shot& y) { return y.to >= sc.from && y.from <= sc.to; };
    if (x.at >= 0 || x.nid >= 0) {
        int again = 0;
        for (int j = 0; j < s; j++)
            if (scr_.shots[j].at == x.at && scr_.shots[j].nid == x.nid && in_sc(scr_.shots[j])) again++;
        return (x.at >= 0 ? hex_up((uint32_t)x.at, 4) : strfmt("N%d", x.nid)) + (again ? strfmt(".%d", again + 1) : std::string());
    }
    int n = 0;
    for (int j = 0; j <= s; j++)
        if (scr_.shots[j].scripted && in_sc(scr_.shots[j])) n++;
    return strfmt("#%d", n);
}

std::string App::scr_shot_label(Loaded& L, int s) {
    if (s < 0 || s >= (int)scr_.shots.size() || !scr_.tl) return std::string();
    const ScrRun::Shot& x = scr_.shots[s];
    if (!x.scripted) {
        const std::vector<CameraRec> cams = cams_now(L.c);
        return x.rec >= 0 && x.rec < (int)cams.size() ? strfmt("Camera %d", cams[x.rec].raw[2]) : std::string("The room's camera");
    }
    const VmScene* sc = scr_tl_scene();   // its scene: the timeline's when it is in it, else the one it is in
    if (sc && (x.to < sc->from || x.from > sc->to)) sc = nullptr;
    for (const VmScene& q : scr_.tl->scenes)
        if (!sc && x.to >= q.from && x.from <= q.to) sc = &q;
    int n = 0, m = 0;
    for (int j = 0; j < (int)scr_.shots.size(); j++) {
        const ScrRun::Shot& y = scr_.shots[j];
        if (!y.scripted || (sc && (y.to < sc->from || y.from > sc->to))) continue;
        m++;
        if (j <= s) n++;
    }
    return strfmt("Shot %d of %d", n, m);
}

// a group's key: by its shot when it has one (that shot's first tick + after; the game finds the shot by its cut), else the
// scene's tick. 03.12.2026 (S101): its shot not in this run - past the scene, as the game (pt_renderer.c g4_key_tick: a key
// whose shot was not met never fires; a "#n" cut - by the scene's tick). One cutscene id, two runs of it (ST10D's S09E8 of the
// room start and of routine 10): each meets the shots it has
int App::scr_key_tick(const VmScene& sc, const json& k) const {
    const std::string cut = jstr(k, "cut");
    if (!cut.empty() && cut[0] != '#') {
        for (int s = 0; s < (int)scr_.shots.size(); s++) {
            const ScrRun::Shot& x = scr_.shots[s];
            if (x.to < sc.from || x.from > sc.to || (x.at < 0 && x.nid < 0)) continue;
            if (scr_shot_key(sc, s) == cut) return std::clamp(x.from + std::max(0, jint(k, "after", 0)), x.from, x.to);
        }
        return sc.to + (1 << 28);
    }
    return sc.from + jint(k, "tick", 0);
}

json App::scr_key_at(const VmScene& sc, int tick, bool hide) const {
    json k = {{"tick", tick - sc.from}, {"hide", hide}};
    const int s = scr_shot_of(tick);
    if (s >= 0 && (scr_.shots[s].at >= 0 || scr_.shots[s].nid >= 0)) {
        k["cut"] = scr_shot_key(sc, s);
        k["after"] = tick - scr_.shots[s].from;
    }
    return k;
}

// hidden (ch 1, S76: one-sided) at the tick: its last key at the tick or before it says so (the scene running; before the first
// key - drawn, as the room has it)
bool App::scr_group_state(const VmScene& sc, const json& g, int tick, int ch) const {
    if (tick < sc.from || tick > sc.to) return false;
    bool hid = false;
    int best = -1000000000;
    for (const json& k : jarr(g, "keys")) {
        const int t = scr_key_tick(sc, k);
        if (t <= tick && t >= best) {
            best = t;
            hid = jbool(k, ch ? "one_sided" : "hide", false);
        }
    }
    return hid;
}

void App::scr_hidden_now(const json& D, std::set<PolyKey>& out, int ch) const {
    if (!scr_.tl || !D.is_object()) return;
    for (const json& e : jarr(D, "scenes")) {
        const std::string id = jstr(e, "id");
        for (const VmScene& sc : scr_.tl->scenes) {
            if (sc.id != id || scr_tick_ < sc.from || scr_tick_ > sc.to) continue;
            for (const json& g : jarr(e, "groups")) {
                if (!scr_group_state(sc, g, scr_tick_, ch)) continue;
                for (const json& p : jarr(g, "polys")) {
                    PolyKey k;
                    if (poly_from(p, k)) out.insert(k);
                }
            }
        }
    }
}

// 20.11.2026 (S79): the cutscene that runs at the tick (Page through on) - the timeline's picked one when the tick is in it, else
// the first the tick is in; "" - none (its texture sides: roombake.h scene_sides)
std::string App::scr_scene_id_now() const {
    if (!scr_on_ || !scr_.tl) return std::string();
    const std::vector<VmScene>& S = scr_.tl->scenes;
    if (scr_scene_ >= 0 && scr_scene_ < (int)S.size() && scr_tick_ >= S[scr_scene_].from && scr_tick_ <= S[scr_scene_].to) return S[scr_scene_].id;
    for (const VmScene& s : S)
        if (scr_tick_ >= s.from && scr_tick_ <= s.to) return s.id;
    return std::string();
}

json* App::scr_groups(json& D, bool make) {
    const VmScene* sc = scr_tl_scene();
    if (!sc || !D.is_object()) return nullptr;
    if (!D.contains("scenes") || !D["scenes"].is_array()) {
        if (!make) return nullptr;
        D["scenes"] = json::array();
    }
    json* e = nullptr;
    for (json& x : D["scenes"])
        if (jstr(x, "id") == sc->id) {
            e = &x;
            break;
        }
    if (!e) {
        if (!make) return nullptr;
        D["scenes"].push_back(json{{"id", sc->id}});
        e = &D["scenes"].back();
    }
    if (!e->contains("groups") || !(*e)["groups"].is_array()) {
        if (!make) return nullptr;
        (*e)["groups"] = json::array();
    }
    return &(*e)["groups"];
}

// from - to: its state there (to + 1 on - as it was); to -1: from on to that state's next change. ch 0 - hidden, 1 (S76) -
// one-sided; the other state stays as it is
void App::scr_group_set(RoomEdit& E, json& D, int gi, int from, int to, bool on, int ch) {
    const VmScene* sc = scr_tl_scene();
    json* G = scr_groups(D, false);
    if (!sc || !G || gi < 0 || gi >= (int)G->size()) return;
    json& g = (*G)[gi];
    const VmScene& s = *sc;
    auto tick_of = [&](const json& k) { return scr_key_tick(s, k); };
    KeyCh K = keys_split(g, tick_of, s.from, s.to);
    std::vector<std::pair<int, bool>>& c = K.c[ch ? 1 : 0];
    from = std::clamp(from, s.from, s.to);
    std::string what = strfmt("from tick %d", from);
    int end = s.to;
    if (to < 0) {
        for (const auto& q : c)
            if (q.first > from) {
                end = q.first - 1;
                break;
            }
    } else {
        end = std::clamp(to, from, s.to);
        what = strfmt("ticks %d-%d", from, end);
    }
    const bool after = ch_at(c, end + 1);
    std::vector<std::pair<int, bool>> keep;
    for (const auto& q : c)
        if (q.first < from || q.first > end + 1) keep.push_back(q);
    keep.push_back({from, on});
    if (end + 1 <= s.to) keep.push_back({end + 1, after});
    ch_norm(keep);
    c = keep;
    keys_edit(g, tick_of, s.from, s.to, K.c, [&](int t) { return scr_key_at(s, t, false); });   // (S101) the keys of its ticks only
    E.hist_next = strfmt("Edit Mesh: %s %s %s", jstr(g, "name").c_str(), ch ? (on ? "one-sided" : "one-sided off") : on ? "hidden" : "shown", what.c_str());
}

int App::scr_group_for_sel(json& D, bool make) {
    if (disp_sel_.empty()) return -1;
    json* G = scr_groups(D, make);
    if (!G) return -1;
    for (int i = 0; i < (int)G->size(); i++) {
        std::set<PolyKey> s;
        for (const json& p : jarr((*G)[i], "polys")) {
            PolyKey k;
            if (poly_from(p, k)) s.insert(k);
        }
        if (s == disp_sel_) return i;
    }
    if (!make) return -1;
    std::set<std::string> names;
    for (const json& g : *G) names.insert(jstr(g, "name"));
    int n = 1;
    while (names.count(strfmt("Group %d", n))) n++;
    json g = {{"name", strfmt("Group %d", n)}, {"polys", json::array()}, {"keys", json::array()}};
    for (const PolyKey& k : disp_sel_) g["polys"].push_back(poly_json(k));
    G->push_back(g);
    return (int)G->size() - 1;
}

// 22.12.2026 (S186): the picked polygons in the cutscene's shot at the playhead - what eight buttons did (Hide, Show, One-sided On, Off - in the
// shot or from the tick): Where: This shot of Edit Mesh's Marks and the Script page's row of the shot
int App::scr_shot_now(const VmScene** psc) const {
    const VmScene* sc = scr_on_ && scr_.tl ? scr_tl_scene() : nullptr;
    if (psc) *psc = sc;
    if (!sc || scr_tick_ < sc->from || scr_tick_ > sc->to) return -1;
    const int s = scr_shot_of(scr_tick_);
    return s >= 0 && s < (int)scr_.shots.size() ? s : -1;
}
void App::scr_shot_has(json& D, bool& hid, bool& one, int& others) {
    hid = one = false;
    others = 0;
    const VmScene* sc = nullptr;
    if (scr_shot_now(&sc) < 0 || disp_sel_.empty()) return;
    const int g = scr_group_for_sel(D, false);
    const json* G = scr_groups(D, false);
    if (g >= 0 && G) {
        hid = scr_group_state(*sc, (*G)[(size_t)g], scr_tick_, 0);
        one = scr_group_state(*sc, (*G)[(size_t)g], scr_tick_, 1);
    }
    if (!hid) {
        std::set<PolyKey> h;
        scr_hidden_now(D, h);
        for (const PolyKey& k : disp_sel_) others += h.count(k) ? 1 : 0;
    }
}
void App::scr_shot_act(RoomEdit& E, int what, int on, bool tick) {
    json& D = E.disp;
    const VmScene* sc = nullptr;
    const int s = scr_shot_now(&sc);
    if (s < 0 || disp_sel_.empty()) return;
    const int from = tick ? scr_tick_ : scr_.shots[(size_t)s].from, to = tick ? -1 : scr_.shots[(size_t)s].to;
    const int g = scr_group_for_sel(D, what != 2);
    if (g < 0) return;
    scr_grp_ = g;
    if (what != 2) {
        const bool has = scr_group_state(*sc, (*scr_groups(D, false))[(size_t)g], scr_tick_, what);
        scr_group_set(E, D, g, from, to, on < 0 ? !has : on > 0, what);
        return;
    }
    scr_group_set(E, D, g, from, to, false, 0);
    scr_group_set(E, D, g, from, to, false, 1);
    E.hist_next = strfmt("Edit Mesh: clear the marks of %d polygons in this shot", (int)disp_sel_.size());
    json* G = scr_groups(D, false);
    if (G && jarr((*G)[(size_t)g], "keys").empty()) {   // nothing of it left: its row of the timeline goes
        G->erase(G->begin() + g);
        scr_grp_ = -1;
    }
}

int tl_lane_of(const VmEvent& e);                                                             // ui_scn_timeline.cpp (S37v)
std::string tl_actor_name(int slot, int kind);                                                // ui_scn_timeline.cpp (S37v)
int tl_bar_end(const RoomTimeline& tl, int k, int t1, const std::vector<ScriptAtom>& atoms);  // ui_scn_timeline.cpp (S37v)
int tl_actor_part(const VmEvent& e);                                                          // ui_scn_timeline.cpp (S38g)
int tl_wait_frames(const std::vector<ScriptAtom>& at, int i);                                 // ui_scn_timeline.cpp (S54)
std::string tl_key_of(const ScriptAtom& a);                                                   // ui_scn_timeline.cpp (S54)
bool tl_shown_ev(int from, int to, const std::set<int>& mine, const VmEvent& e);              // ui_scn_timeline.cpp (S125)

static float g_tl[6] = {-1, -1, 0, 0, 0, 1};   // --shot-probe: the strip's left, the top of the row over the first group's, its width, a row's height, the first tick shown, the ticks shown
static std::string g_tl_rows;                  // --shot-probe: the names of its rows

// 11.11.2026 (S37v, the player: "this timeline of the script in Display - bring it to the look and functions of the Script mode"):
// Display's timeline in the strip at the bottom of the studio (Pop out - a window of its own; ui_view.cpp tl_dock), as the Script
// page's Timeline (ui_scn_timeline.cpp scn_timeline). Its first row: Play, |< (this shot's first tick, else the one before's), < >
// (a tick, held - on and on), >| (the next shot's), the time in the cutscene, Camera view (the game's camera at the tick left of
// the free view), Models (the actors in the view). Then the ruler (seconds from the cutscene's start) and the rows: Shots (the
// script's camera blue, the room's grey; where its camera flies - light blue below, its cut shape on - orange above; the camera's
// commands - keys), the lanes of the run in the cutscene (the actors - Regina first, Wait, Text, Other: a key a command, a bar a
// wait), a row a group of polygons (hidden - red; its keys - Hide red, Show green); under them the bar - the part shown in the
// whole cutscene (drag it along, its ends - the zoom, a double click - all of it). The wheel over the rows zooms at the mouse
// (Ctrl: finer), Shift+wheel or a right or middle drag moves along; a right click with no drag - the row's menu (on a key: it goes)
// 16.11.2026 (S69, the audit's B12: the Script page's Timeline of an event and Display's of a cutscene are one run and one tick,
// and had two sets of buttons - Play |< >| there, Play |< < > >| here): the one transport of both. [t0, t1] - what the timeline
// shows (the event, the cutscene): Play starts at t0 when the tick is out of it and stops at `to` (-1: the cutscene's end).
// shots - Display's: |< and >| go by the shots' first ticks (stops), < and > anywhere in the run; else |< and >| go to the ends
// of [t0, t1] and < > stay inside it
void App::tl_transport(const char* id, int t0, int t1, int run_end, const std::vector<int>& stops, int to, bool shots) {
    int t = scr_tick_;
    bool moved = false;
    const int lo = shots ? 0 : t0, hi = shots ? run_end : t1;
    ImGui::PushID(id);
    if (ImGui::Button(scr_play_ ? "Pause###play" : "Play###play")) {
        if (!scr_play_ && (t < t0 || t >= t1)) {
            t = t0;
            moved = true;
        }
        scr_play_ = !scr_play_;
        scr_play_t_ = 0;
        scr_play_to_ = to;
        scr_jump_ = false;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("30 ticks a second, as the game (to the end of the %s)", shots ? "cutscene" : "event");
    ImGui::SameLine();
    if (ImGui::Button("|<###home")) {
        int at = lo;
        for (int s : stops)
            if (s < t && s > at) at = s;
        t = at;
        moved = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", shots ? "To the first tick of this shot, else of the one before"
                                : stops.empty() ? "To the first tick of the event"
                                                : "To the first tick of this shot, else of the one before (the event's first at most)");
    ImGui::SameLine();
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    if (ImGui::Button("<###prev")) {
        t--;
        moved = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("A tick back (held - on and on)");
    ImGui::SameLine();
    if (ImGui::Button(">###next")) {
        t++;
        moved = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("A tick on (held - on and on)");
    ImGui::PopItemFlag();
    ImGui::SameLine();
    if (ImGui::Button(">|###end")) {
        int at = hi;
        for (int s : stops)
            if (s > t && s < at) at = s;
        t = at;
        moved = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", shots ? "To the first tick of the next shot"
                                : stops.empty() ? "To the last tick of the event" : "To the first tick of the next shot, else the event's last");
    ImGui::PopID();
    if (moved) {
        t = std::clamp(t, lo, std::max(lo, hi));
        scr_jump_ = false;   // Display keeps this tick (not its cutscene's first)
    }
    t = std::clamp(t, 0, std::max(0, run_end));
    if (t != scr_tick_) scr_tick_ = t;
}

void App::scr_timeline(Loaded& L, json& D) {
    RoomEdit& E = L.ed;
    const float y_start = ImGui::GetCursorPosY();
    float grown_h = 0;   // how much taller the rows were drawn than their own height (a tall strip or window)
    auto done = [&]() { stl_h_ = ImGui::GetCursorPosY() - y_start - grown_h; };   // its own height: the strip's (tl_dock_height)
    // 13.11.2026 (S54, the one player): a Wait's end let go last frame - its n into the script (the Script page's model of the same
    // text), then the run again before anything of it is used here
    if (scr_wset_[0] >= 0) {
        const int a = scr_wset_[0], n = scr_wset_[1];
        scr_wset_[0] = -1;
        if (a < (int)scr_.atoms.size() && scenario_sync(L) && E.scn_atoms.size() == scr_.atoms.size() &&
            tl_wait_frames(E.scn_atoms, a) == tl_wait_frames(scr_.atoms, a) && stl_wait_set(L, a, n))
            scr_fresh(L);
    }
    // 13.12.2026 (S125, the player: "this window with the events... is it the same as in Edit Mesh's Script, Page through? If it is
    // the same, lay it all out the same"): the Script page's Timeline is this one - the event picked there (stl_: its ticks from the
    // room start, its keys lit, the others grey; a key or an actor's bar - its line there), the shots and the groups of its cutscene
    const bool page = sel_.k == K_SCRIPT;
    if (page && (!scn_tl_fresh(L) || !scr_.tl)) {
        ImGui::TextDisabled("%s", "Pick an event of the script");
        stl_row_x1_ = ImGui::GetItemRectMax().x;
        done();
        return;
    }
    if (page && !stl_.began) {
        ImGui::TextDisabled("%s", "Not in this run: the room start (with the flags of the state picked) never starts it");
        stl_row_x1_ = ImGui::GetItemRectMax().x;
        done();
        return;
    }
    if (!scr_.tl) {
        ImGui::TextDisabled("%s", scr_.err.empty() ? "The script did not run" : scr_.err.c_str());
        stl_row_x1_ = ImGui::GetItemRectMax().x;
        done();
        return;
    }
    const std::shared_ptr<const RoomTimeline> tl_keep = scr_.tl;   // (S125) this frame's run, whatever a pick asks for
    const RoomTimeline& tl = *tl_keep;
    const VmScene* sc = scr_tl_scene();
    if (page && sc && (sc->to < stl_.from || sc->from > stl_.to)) sc = nullptr;   // (S125) a cutscene out of the event's ticks
    const int t0 = page ? stl_.from : sc ? sc->from : 0, t1 = page ? stl_.to : sc ? sc->to : tl.end, nt = std::max(1, t1 - t0 + 1);
    json* G = sc ? scr_groups(D, false) : nullptr;
    const int ng = G ? (int)G->size() : 0;
    if (scr_grp_ >= ng) scr_grp_ = -1;
    const std::vector<CameraRec> cams = cams_now(L.c);
    ImGuiIO& io = ImGui::GetIO();
    // ---- the first row: the transport (S69: tl_transport, the same as the Script page's Timeline), the time, Models
    {
        std::vector<int> stops;   // |< and >| go by the shots' first ticks
        for (const auto& s : scr_.shots)
            if (!page || (s.from > t0 && s.from <= t1)) stops.push_back(s.from);
        if (page) tl_transport("stl", t0, t1, tl.end, stops, t1, false);   // (S125) the event's ticks; Play to its end
        else tl_transport("ds", t0, t1, tl.end, stops, -1, true);   // -1: to the end of the cutscene
    }
    ImGui::SameLine();
    const bool out = scr_tick_ < t0 || scr_tick_ > t1;   // the playhead out of the cutscene shown: dim, at its edge
    if (out) ImGui::TextDisabled("tick %d, %s %s", scr_tick_, scr_tick_ < t0 ? "before" : "after", page ? "this event" : "the cutscene");
    else ImGui::Text("%.1f / %.1f s", (scr_tick_ - t0) / 30.0, (t1 - t0) / 30.0);
    if (ImGui::IsItemHovered()) {
        if (page) {   // (S125)
            ImGui::BeginTooltip();
            ImGui::Text("Tick %d of the run (30 a second): the room start from tick 0, this event from tick %d", scr_tick_, t0);
            if (sc) ImGui::TextDisabled("Its cutscene %s: ticks %d-%d (the shots, the groups of polygons)", sc->id.c_str(), sc->from, sc->to);
            ImGui::EndTooltip();
        } else if (sc) ImGui::SetTooltip("Tick %d of the run's %d (30 a second): the cutscene %s - ticks %d-%d", scr_tick_, tl.end, sc->id.c_str(), t0, t1);
        else ImGui::SetTooltip("Tick %d of the run's %d (30 a second)", scr_tick_, tl.end);
    }
    const VmState* st = scr_state(scr_tick_);
    if (st && (st->estimated || !st->cam.exact)) {
        ImGui::SameLine();
        ImGui::TextColored(kWarn, "~");
        if (ImGui::IsItemHovered()) {
            std::string tip;
            if (st->estimated) tip += strfmt("After a wait of the game's own code: the studio let it go after %d ticks", scr_ext_);
            if (!st->cam.exact) tip += std::string(tip.empty() ? "" : "\n") + "The camera's path here is the studio's guess";
            ImGui::SetTooltip("%s", tip.c_str());
        }
    }
    // 02.12.2026 (S98, the player: "why do you breed duplicates of systems, buttons..."): no Camera view box - the view through the
    // camera of the game is always left of the studio's on Edit Mesh (Original's camera, here the run's at the tick)
    ImGui::SameLine();
    bool mdl = fig_models();
    if (checkbox("Models###dsmodels", &mdl)) fig_models_put(mdl);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The actors' models at the tick in both views, in the motions the script plays\n(off: markers in the free view - a post, a ring)");
    ImGui::SameLine();
    scene_lamps_box("###dslamps");   // 25.12.2026 (S193)
    stl_row_x1_ = ImGui::GetItemRectMax().x;   // the right end of the first row: the dock's name and Pop out right of it
    // ---- the rows: Shots, the lanes of the run in the cutscene (the actors - Regina first, Wait, Text, Other), a group each
    struct Row {
        int lane, slot, grp;   // lane: -1 Shots, -2 a group (grp), else tl_lane_of (1 an actor - slot, 2 Wait, 3 Text, 4 Other)
        int part;              // (S38g) an actor's open row: 0 Transform, 1 Motion, 2 Other; -1 its own (or not an actor's)
        std::string name;
    };
    std::vector<Row> rows = {{-1, -1, -1, -1, "Shots"}};
    std::vector<int> evs;
    std::set<int> slots;
    bool has[5] = {};
    for (int i = 0; i < (int)tl.events.size(); i++) {
        const VmEvent& e = tl.events[i];
        if (page ? !tl_shown_ev(t0, t1, stl_.mine, e) : (e.tick < t0 || e.tick > t1)) continue;   // (S125) the event's keys, as before
        const int ln = tl_lane_of(e);
        evs.push_back(i);
        has[ln] = true;
        if (ln == 1) slots.insert(e.slot);
    }
    const std::string lsig = strfmt("%p/%s/%d/%d", (const void*)scr_.tl.get(), scr_.sig.c_str(), t0, t1);
    if (lsig != scr_lane_sig_) {   // the actors' kinds (a state at a tick runs from a keyframe: once a run and cutscene)
        scr_lane_sig_ = lsig;
        scr_lane_kind_.clear();
        for (int i : evs) {
            const VmEvent& e = tl.events[i];
            if (tl_lane_of(e) == 1 && !scr_lane_kind_.count(e.slot)) scr_lane_kind_[e.slot] = e.slot == 10 ? -1 : tl.at(e.tick).act[e.slot].kind;
        }
    }
    auto actor_rows = [&](int s, const std::string& name) {   // (S38g) open: its rows Transform, Motion, Other under it
        rows.push_back({1, s, -1, -1, name});
        if (!tl_open_.count(s)) return;
        rows.push_back({1, s, -1, 0, "Transform"});
        rows.push_back({1, s, -1, 1, "Motion"});
        rows.push_back({1, s, -1, 2, "Other"});
    };
    if (slots.count(10)) actor_rows(10, tl_actor_name(10, -1));
    for (int s : slots)
        if (s != 10) actor_rows(s, tl_actor_name(s, scr_lane_kind_.count(s) ? scr_lane_kind_.at(s) : -1));
    if (has[2]) rows.push_back({2, -1, -1, -1, "Wait"});
    if (has[3]) rows.push_back({3, -1, -1, -1, "Text"});
    if (has[4]) rows.push_back({4, -1, -1, -1, "Other"});
    const int g_row = (int)rows.size();   // the first group's row
    for (int g = 0; g < ng; g++) rows.push_back({-2, -1, g, -1, jstr((*G)[g], "name")});
    g_tl_rows.clear();
    for (const Row& r : rows) g_tl_rows += (g_tl_rows.empty() ? "" : ", ") + r.name;
    auto head_of = [&](int s) {   // (S38g) an actor's own row
        for (int r = 1; r < g_row; r++)
            if (rows[r].lane == 1 && rows[r].slot == s && rows[r].part < 0) return r;
        return 0;
    };
    auto row_of = [&](const VmEvent& e) {   // its lane's row (the camera's: Shots; S38g: an open actor's - its part's)
        const int ln = tl_lane_of(e), pt = ln == 1 && tl_open_.count(e.slot) ? tl_actor_part(e) : -1;
        for (int r = 1; r < g_row; r++)
            if (rows[r].lane == ln && (ln != 1 || (rows[r].slot == e.slot && rows[r].part == pt))) return r;
        return 0;
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = std::max(80.0f, ImGui::GetContentRegionAvail().x);
    const float th = ImGui::GetTextLineHeight(), rh0 = std::floor(th + 5), rul = std::floor(th + 2);
    const float nw = std::floor(std::min(110.0f, W * 0.28f));
    const int nr = (int)rows.size();
    const float hb = 7;   // the bar under the rows: the part of the cutscene shown
    // the strip at the bottom or its own window taller - the rows taller with it (up to twice their own); their keys, bars and
    // shots keep their size in the middle of a row
    const float rh = std::floor(std::clamp((ImGui::GetContentRegionAvail().y - rul - 4 - hb - 2) / (float)std::max(1, nr), rh0, rh0 * 2));
    const float mid = (rh - rh0) * 0.5f;   // a thing of a row of its own height: this much lower
    grown_h = (rh - rh0) * (float)nr;
    if (!shot_probe_.empty() && shot_probe_n_ > 0) ImGui::SetScrollHereY(0.2f);   // checks: in sight for the mouse
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float x0 = p0.x + nw, sw = std::max(10.0f, W - nw - 6), top = p0.y + rul, yb = top + rh * nr + 2, H = rul + rh * nr + 2 + hb + 2;
    // the part of the cutscene shown (as the Script page's Timeline, S37g): vb its first tick, vn its span in ticks (scr_vb_ from
    // the cutscene's start, scr_vn_ 0 - all of it; another cutscene opens whole)
    const std::string vsig = strfmt("%p/%d/%d", (const void*)L.c.file, t0, t1);
    if (vsig != scr_v_sig_) {
        scr_v_sig_ = vsig;
        scr_vb_ = scr_vn_ = 0;
        scr_bar_ = scr_pan_ = -1;
    }
    const double vmin = std::min(15.0, (double)nt);   // half a second at the most
    double vb = t0, vn = nt;
    auto v_fix = [&]() {   // the part kept in the cutscene; vb, vn of it
        if (scr_vn_ <= 0 || scr_vn_ >= nt - 1e-6) scr_vn_ = scr_vb_ = 0;
        else {
            scr_vn_ = std::max(scr_vn_, vmin);
            scr_vb_ = std::clamp(scr_vb_, 0.0, nt - scr_vn_);
        }
        vb = t0 + scr_vb_;
        vn = scr_vn_ > 0 ? scr_vn_ : (double)nt;
    };
    v_fix();
    auto x_of = [&](double t) { return x0 + sw * (float)((t - vb) / vn); };
    auto tk_of = [&](float x) { return vb + (double)(x - x0) / sw * vn; };   // the tick (and its fraction) at x
    auto t_of = [&](float x) { return std::clamp((int)std::floor(tk_of(x)), t0, t1); };
    auto bar_at = [&](float& a, float& b) {   // the part on the bar (drawn at least 14 px wide)
        const float ta = x0 + sw * (float)(scr_vb_ / nt), tb = x0 + sw * (float)((scr_vb_ + vn) / nt), c = (ta + tb) * 0.5f;
        a = std::min(ta, c - 7);
        b = std::max(tb, c + 7);
    };
    auto bar_part = [&](float x) {   // 1 its left end, 2 its right end, 0 the rest (the part itself or past it)
        float a, b;
        bar_at(a, b);
        const float da = std::fabs(x - a), db = std::fabs(x - b);
        return std::min(da, db) > 4 ? 0 : da < db ? 1 : 2;
    };
    ImGui::InvisibleButton("###dtl", ImVec2(W, H), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool pressed = ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool hov_slow = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
    const ImVec2 m = io.MousePos;
    const bool in_names = m.x < x0 - 6, on_lanes = hov && !in_names;   // the lanes, the ruler, the bar (not the names)
    if (on_lanes) {   // the wheel there is the strip's, not the scroll of its window
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
    }
    const int mrow = (int)std::floor((m.y - top) / rh);
    const bool in_rows = hov && mrow >= 0 && mrow < nr;
    const bool on_bar = hov && m.y >= yb - 2 && m.y <= yb + hb + 3 && m.x >= x0 - 4 && m.x <= x0 + sw + 4;
    bool rclick = false;   // a right click on the rows with no drag: on its release - the row's menu (on a key: it goes)
    if (on_lanes) {
        const float wz = io.KeyShift ? 0.0f : io.MouseWheel, wa = io.MouseWheelH + (io.KeyShift ? io.MouseWheel : 0.0f);
        if (wz != 0) {   // zoom about the tick under the mouse
            const double at = tk_of(std::clamp(m.x, x0, x0 + sw));
            const double n2 = std::clamp(vn * std::pow(io.KeyCtrl ? 1.05 : 1.25, (double)-wz), vmin, (double)nt);
            scr_vb_ = at - t0 - (at - vb) * n2 / vn;
            scr_vn_ = n2;
            v_fix();
        }
        if (wa != 0 && scr_vn_ > 0) {   // along: a tenth of the part a step (up - earlier)
            scr_vb_ -= wa * vn * 0.1;
            v_fix();
        }
        if (scr_pan_ < 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                scr_pan_ = ImGuiMouseButton_Right;
                scr_pan_d_ = 0;
                scr_rc_row_ = in_rows ? mrow : -1;
                scr_rc_x_ = m.x;
            } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
                scr_pan_ = ImGuiMouseButton_Middle;
                scr_pan_d_ = 0;
            }
        }
    }
    if (scr_pan_ >= 0) {   // a right or middle drag moves it along
        if (!ImGui::IsMouseDown(scr_pan_)) {
            rclick = scr_pan_ == ImGuiMouseButton_Right && scr_pan_d_ < 4 && scr_rc_row_ >= 0 && scr_rc_row_ < nr;
            scr_pan_ = -1;
        } else if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) {
            scr_pan_d_ += std::fabs(io.MouseDelta.x) + std::fabs(io.MouseDelta.y);
            if (scr_vn_ > 0 && io.MouseDelta.x != 0) {
                scr_vb_ -= io.MouseDelta.x / sw * vn;
                v_fix();
            }
        }
    }
    // the playhead put out of the part (Play, the buttons, a key, Display's list) brings the part there: Play - a page on, else the
    // playhead in its middle
    if (scr_vn_ > 0 && scr_tick_ != scr_v_tick_ && scr_tick_ >= t0 && scr_tick_ <= t1 && !scr_scrub_ &&
        (scr_tick_ + 0.5 < vb || scr_tick_ + 0.5 > vb + vn)) {
        scr_vb_ = scr_tick_ - t0 - (scr_play_ ? vn * 0.05 : vn * 0.5);
        v_fix();
    }
    scr_v_tick_ = scr_tick_;
    // the lanes' clip: the part's ends (the cutscene's start or end - as far as the strip goes)
    const float cl0 = scr_vb_ > 0 ? x0 : x0 - 7, cl1 = scr_vn_ > 0 && scr_vb_ + scr_vn_ < nt - 1e-6 ? x0 + sw : p0.x + W;
    const bool in_lanes = m.x >= cl0 - 4 && m.x <= cl1 + 4;
    g_tl[0] = x0;
    g_tl[1] = top + rh * (float)(g_row - 1);
    g_tl[2] = sw;
    g_tl[3] = rh;
    g_tl[4] = (float)vb;
    g_tl[5] = (float)vn;
    tl_dbg_[1][0] = p0.x + 30;   // (S38g) --shot-probe: a name's x, the rows' top, a row's height; the rows and their keys drawn
    tl_dbg_[1][1] = top;
    tl_dbg_[1][2] = rh;
    tl_dbg_rows_[1].clear();
    for (const Row& rw : rows) tl_dbg_rows_[1].push_back({rw.lane, rw.slot, rw.part, 0});
    // the group's key within 5 px of x, -1 none. (S101) Of those drawn: a key that changes a state in this run, the last at its
    // tick (the keys it covers there, and those of another run of the id, are not this run's to take)
    auto key_near = [&](int g, float x) {
        if (!sc || g < 0 || g >= ng) return -1;
        auto tick_of = [&](const json& k) { return scr_key_tick(*sc, k); };
        const KeyCh KC = keys_split((*G)[g], tick_of, sc->from, sc->to);
        int best = -1;
        float bd = 6.0f;
        const json& K = jarr((*G)[g], "keys");
        for (int i = 0; i < (int)K.size(); i++) {
            const int t = tick_of(K[i]);
            if (!ch_has(KC.c[0], t) && !ch_has(KC.c[1], t)) continue;
            const float d = std::fabs(x_of(t + 0.5) - x);
            if (d < 6.0f && d <= bd) {   // of two at one tick the later
                bd = d;
                best = i;
            }
        }
        return best;
    };
    auto shape_on = [&](int s) {   // its cut shape on (a room camera's - in Original)
        const ScrRun::Shot& x = scr_.shots[s];
        ShapeRef r;
        if (x.scripted) {
            if (!sc || x.to < sc->from || x.from > sc->to) return false;   // (S125) a shot of its cutscene
            r.kind = 2;
            r.scene = sc->id;
            r.cut = scr_shot_key(*sc, s);
        } else {
            if (disp_mode_ != 0) return false;
            r.kind = 1;
            r.rec = disp_rec_of(L, x.rec);
            r.recs = cam_recs(L, x.rec);   // 06.12.2026 (S105): the shapes of all the records of its camera
            return !shapes_of(D, r).empty();
        }
        const json* j = shape_get(D, r);
        return j && jbool(*j, "on", true);
    };
    auto pick_group = [&](int g) {
        disp_sel_.clear();
        disp_gsel_ = 0;
        for (const json& p : jarr((*G)[g], "polys")) {
            PolyKey k;
            if (!poly_from(p, k)) continue;
            disp_sel_.insert(k);
            if (!disp_gsel_) disp_gsel_ = k.gp;
        }
    };
    // ---- drawn: the rows' names, the ruler, Shots, the lanes' keys and bars, the groups, the playhead, the bar under them
    dl->PushClipRect(p0, ImVec2(p0.x + W, p0.y + H), true);
    for (int r = 0; r < nr; r++) {
        const float y = top + rh * r;
        const bool gp = rows[r].lane == -2 && rows[r].grp == scr_grp_;   // the group picked
        dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(x0 + sw, y + rh),
                          gp ? IM_COL32(255, 220, 110, 34) : r % 2 ? IM_COL32(255, 255, 255, 7) : IM_COL32(255, 255, 255, 15));
        const bool reg = rows[r].lane == 1 && rows[r].slot == 10, sub = rows[r].lane == 1 && rows[r].part >= 0;
        const ImU32 nc = gp ? IM_COL32(255, 220, 110, 255) : reg ? IM_COL32(150, 225, 120, sub ? 190 : 255) : sub ? IM_COL32(175, 175, 185, 220)
                                                                                                                   : IM_COL32(205, 205, 210, 255);
        dl->PushClipRect(ImVec2(p0.x, y), ImVec2(x0 - 4, y + rh), true);
        float tx = p0.x + 4;
        if (rows[r].lane == 1 && rows[r].part < 0) {   // (S38g) its arrow: right - one row, down - its rows open
            const bool open = tl_open_.count(rows[r].slot) > 0, lit = in_rows && mrow == r && in_names;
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
    if (g_row < nr) dl->AddLine(ImVec2(p0.x, top + rh * g_row), ImVec2(x0 + sw, top + rh * g_row), IM_COL32(255, 255, 255, 40));   // the groups under the lanes
    dl->PushClipRect(ImVec2(cl0, p0.y), ImVec2(cl1, top + rh * nr), true);
    // the ruler: seconds from the cutscene's start (zoomed in - down to tenths of one)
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
    int hov_shot = -1, hov_ev = -1, hov_key = -1, hov_wend = -1;   // under the mouse: a shot, a key of the run, a key of a group, a Wait's end
    {   // Shots
        const float y = top + mid;
        int k = 0;
        for (int s = 0; s < (int)scr_.shots.size(); s++) {
            const ScrRun::Shot& x = scr_.shots[s];
            if (x.to < t0 || x.from > t1) continue;
            if (x.scripted) k++;
            const float a = x_of(std::max(x.from, t0)), b = std::max(a + 1.0f, x_of(std::min(x.to, t1) + 1) - 1.0f);
            if (b < cl0 || a > cl1) continue;   // out of the part shown
            const float la = std::max(a, x0), room = b - la - 6;   // its label from the part's left edge
            ImU32 col = IM_COL32(78, 80, 88, 255);
            std::string lab;
            if (x.scripted) {
                col = (k & 1) ? IM_COL32(52, 96, 170, 255) : IM_COL32(40, 76, 140, 255);
                lab = strfmt("Shot %d", k);
                if (ImGui::CalcTextSize(lab.c_str()).x > room) lab = strfmt("%d", k);
            } else
                lab = x.rec >= 0 && x.rec < (int)cams.size() ? strfmt("Camera %d", cams[x.rec].raw[2]) : std::string("Room");
            dl->AddRectFilled(ImVec2(a, y + 2), ImVec2(b, y + rh0 - 2), col, 2.0f);
            for (const auto& f : x.fly) {
                const float fa = std::max(a, x_of(std::max(f.first, t0))), fb = std::min(b, x_of(std::min(f.second, t1) + 1));
                if (fb > fa) dl->AddRectFilled(ImVec2(fa, y + std::floor(rh0 * 0.62f)), ImVec2(fb, y + rh0 - 2), IM_COL32(120, 180, 255, 200));
            }
            if (shape_on(s)) dl->AddRectFilled(ImVec2(a, y + 2), ImVec2(b, y + 5), IM_COL32(255, 140, 30, 255));
            if (ImGui::CalcTextSize(lab.c_str()).x <= room)
                dl->AddText(ImVec2(la + 4, y + std::floor((rh0 - th) / 2)), IM_COL32(235, 238, 245, 255), lab.c_str());
            if (in_rows && mrow == 0 && !in_names && in_lanes && m.x >= a && m.x < b + 1) hov_shot = s;
        }
    }
    // the run's keys (a command each; the camera's on Shots) and bars (Wait n, a wait the game's code ends, a message open)
    const ImU32 lane_c[5] = {IM_COL32(110, 230, 240, 255), IM_COL32(255, 170, 90, 255), IM_COL32(240, 200, 90, 255), IM_COL32(200, 170, 255, 255),
                             IM_COL32(190, 190, 195, 255)};
    float hov_d = 6.0f;
    // 11.11.2026 (S38g): an open actor's bars - Transform: the script moves it to a point; Motion: what it plays (by name)
    int hov_span_r = -1, hov_span_i = -1;
    const VmSpan* hs = nullptr;
    const TlSpans* SP = tl_open_.empty() ? nullptr : &tl_spans(L, scr_.tl);
    if (SP)
        for (int r = 1; r < g_row; r++) {
            const Row& rw = rows[r];
            if (rw.lane != 1 || (rw.part != 0 && rw.part != 1)) continue;
            const std::vector<VmSpan>& V = rw.part == 0 ? SP->s.move[rw.slot] : SP->s.play[rw.slot];
            const float y = top + rh * r;
            const ImU32 c = rw.slot == 10 ? IM_COL32(150, 225, 120, 255) : lane_c[1];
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
                if (in_rows && mrow == r && !in_names && in_lanes && m.x >= a && m.x < b) {
                    hov_span_r = r;
                    hov_span_i = i;
                    hs = &s;
                }
            }
        }
    int sel_atom = -1;   // (S125) the line picked on the Script page: its keys outlined white
    if (page && !E.scn_sel.empty() && E.scn_atoms.size() == scr_.atoms.size())
        for (int i = 0; i < (int)E.scn_atoms.size() && sel_atom < 0; i++)
            if (tl_key_of(E.scn_atoms[i]) == E.scn_sel) sel_atom = i;
    for (int k : evs) {
        const VmEvent& e = tl.events[k];
        const int r = row_of(e), ln = tl_lane_of(e);
        const float y = top + rh * r, yc = y + rh * 0.5f, x = x_of(e.tick + 0.5);
        const bool own_key = !page || stl_.mine.count(e.atom) > 0;   // (S125) on the Script page another event's key is grey
        const ImU32 c = !own_key ? IM_COL32(120, 120, 125, 220) : ln == 1 && e.slot == 10 ? IM_COL32(150, 225, 120, 255) : lane_c[ln];
        const bool wn = e.kind == VmEvent::WAIT && e.op == 0x02 && tl_wait_frames(scr_.atoms, e.atom) > 0;   // (S54) Wait n: its end drags n
        const int be = wn && scr_wdrag_ == e.atom ? e.tick + scr_wdrag_v_ : tl_bar_end(tl, k, t1, scr_.atoms);
        if (be > e.tick) {
            const float xs = x_of(e.tick), xe = x_of(be);
            const ImU32 bc = (c & 0x00FFFFFF) | ((e.kind == VmEvent::WAIT && e.op == 0x02 ? 140u : 70u) << 24);
            if (xe >= cl0 && xs <= cl1) dl->AddRectFilled(ImVec2(xs, y + 5 + mid), ImVec2(std::max(xs + 2, xe), y + rh0 - 5 + mid), bc, 2);
            if (wn) {   // (S54) its end: a handle (the frame of the press too - the strip is active from it)
                const bool at_end = (!act || pressed) && in_rows && mrow == r && !in_names && in_lanes && std::fabs(m.x - xe) <= 4;
                if (xe >= cl0 - 4 && xe <= cl1 + 4)
                    dl->AddRectFilled(ImVec2(xe - 2, y + 3 + mid), ImVec2(xe + 2, y + rh0 - 3 + mid),
                                      scr_wdrag_ == e.atom || at_end ? IM_COL32(255, 255, 255, 255) : c, 1);
                if (at_end) hov_wend = k;
            }
            if (in_rows && mrow == r && !in_names && in_lanes && m.x >= xs - 5 && m.x <= xe && hov_d > 0.5f && hov_wend != k) {
                hov_ev = k;
                hov_d = 0.5f;   // a bar under the mouse; a key within 0.5 px still wins
            }
        }
        if (x < cl0 - 8 || x > cl1 + 8) continue;
        const float s = 4.5f, s2 = s - 1.5f;
        const ImVec2 q[4] = {ImVec2(x, yc - s), ImVec2(x + s, yc), ImVec2(x, yc + s), ImVec2(x - s, yc)};
        dl->AddConvexPolyFilled(q, 4, IM_COL32(12, 13, 16, 230));
        const ImVec2 q2[4] = {ImVec2(x, yc - s2), ImVec2(x + s2, yc), ImVec2(x, yc + s2), ImVec2(x - s2, yc)};
        if (e.estimated) dl->AddPolyline(q2, 4, c, ImDrawFlags_Closed, 1.5f);   // after a wait the game's code ends: a guess
        else dl->AddConvexPolyFilled(q2, 4, c);
        if (page && sel_atom >= 0 && e.atom == sel_atom) {   // (S125) the line picked: its key outlined
            const float s4 = s + 1.5f;
            const ImVec2 q4[4] = {ImVec2(x, yc - s4), ImVec2(x + s4, yc), ImVec2(x, yc + s4), ImVec2(x - s4, yc)};
            dl->AddPolyline(q4, 4, IM_COL32(255, 255, 255, 255), ImDrawFlags_Closed, 1.5f);
        }
        tl_dbg_rows_[1][r][3]++;
        if (rows[r].part >= 0) {   // (S38g) an open actor's key: a small dim one on its own row too
            const int hr = head_of(e.slot);
            const float hy = top + rh * hr + rh * 0.5f, s3 = 3.0f;
            const ImVec2 q3[4] = {ImVec2(x, hy - s3), ImVec2(x + s3, hy), ImVec2(x, hy + s3), ImVec2(x - s3, hy)};
            dl->AddConvexPolyFilled(q3, 4, (c & 0x00FFFFFF) | (150u << 24));
            tl_dbg_rows_[1][hr][3]++;
        }
        if (in_rows && mrow == r && !in_names && in_lanes && std::fabs(m.x - x) < hov_d) {
            hov_d = std::fabs(m.x - x);
            hov_ev = k;
        }
    }
    int span_ev = -1;   // (S125, as the Script page's Timeline had it) a bar of an open actor, no key there: the command that began it
    if (page && hs && hov_ev < 0 && hov_wend < 0) {
        const Row& rw = rows[hov_span_r];
        for (int k : evs) {
            const VmEvent& e = tl.events[k];
            if (tl_lane_of(e) == 1 && e.slot == rw.slot && e.tick == hs->mtick &&
                (rw.part == 1 && hs->play == 1 ? e.op == 0x24 : e.op == 0x3A || e.op == 0x5A))
                span_ev = k;
        }
    }
    // the groups: hidden - red, (S76) one-sided - an amber line along the row's bottom; their keys: Hide red, Show green, a key
    // of One-sided only - amber (on) or grey (off), a key of both - outlined amber
    for (int g = 0; g < ng; g++) {
        const json& gr = (*G)[g];
        const int r = g_row + g;
        const float y = top + rh * r, cy = y + rh * 0.5f, d = std::floor(rh0 * 0.3f);
        const KeyCh K = keys_split(gr, [&](const json& k) { return scr_key_tick(*sc, k); }, sc->from, sc->to);   // (S125) its cutscene's
        for (int ch = 0; ch < 2; ch++) {
            auto span = [&](int a, int b) {
                if (b <= a) return;
                if (ch == 0) dl->AddRectFilled(ImVec2(x_of(a), y + 3 + mid), ImVec2(x_of(b), y + rh0 - 3 + mid), IM_COL32(200, 60, 60, 150));
                else dl->AddRectFilled(ImVec2(x_of(a), y + rh0 - 6 + mid), ImVec2(x_of(b), y + rh0 - 3 + mid), IM_COL32(255, 180, 60, 230));
            };
            bool on = false;
            int from = sc->from;
            for (const auto& q : K.c[ch]) {
                if (on) span(from, q.first);
                on = q.second;
                from = q.first;
            }
            if (on) span(from, sc->to + 1);
        }
        for (const auto& kv : K.src) {
            const int t = kv.first;
            const bool kh = ch_has(K.c[0], t), ko = ch_has(K.c[1], t);
            if (!kh && !ko) continue;
            const float cx = std::floor(x_of(t + 0.5)) + 0.5f;
            const ImVec2 q0(cx, cy - d), q1(cx + d, cy), q2(cx, cy + d), q3(cx - d, cy);
            const ImU32 fill = kh ? (ch_at(K.c[0], t) ? IM_COL32(255, 90, 80, 255) : IM_COL32(90, 220, 120, 255))
                                  : ch_at(K.c[1], t) ? IM_COL32(255, 180, 60, 255) : IM_COL32(150, 160, 175, 255);
            dl->AddQuadFilled(q0, q1, q2, q3, fill);
            dl->AddQuad(q0, q1, q2, q3, kh && ko ? IM_COL32(255, 180, 60, 255) : IM_COL32(10, 10, 12, 255), kh && ko ? 2.0f : 1.0f);
        }
        if (in_rows && mrow == r && !in_names && in_lanes) hov_key = key_near(g, m.x);
    }
    {   // the playhead (out of the cutscene: at its edge, dim)
        const float px = x_of(std::clamp(scr_tick_, t0, t1) + 0.5);
        const ImU32 pc = IM_COL32(255, 90, 80, out ? 110 : 255);
        dl->AddLine(ImVec2(px, p0.y), ImVec2(px, top + rh * nr), pc, 1.5f);
        const ImVec2 tri[3] = {ImVec2(px - 5, top - 6), ImVec2(px + 5, top - 6), ImVec2(px, top)};
        dl->AddConvexPolyFilled(tri, 3, pc);
    }
    dl->PopClipRect();   // the lanes'
    {   // the bar: the whole cutscene, the part shown on it lit (its ends drag the zoom)
        float a, b;
        bar_at(a, b);
        const bool lit = scr_bar_ >= 0 || on_bar, zoomed = scr_vn_ > 0;
        dl->AddRectFilled(ImVec2(x0, yb), ImVec2(x0 + sw, yb + hb), IM_COL32(255, 255, 255, 14), 3);
        dl->AddRectFilled(ImVec2(a, yb), ImVec2(b, yb + hb), IM_COL32(150, 150, 160, zoomed ? (lit ? 235 : 160) : (lit ? 130 : 50)), 3);
        const ImU32 ec = IM_COL32(225, 225, 235, lit ? 255 : zoomed ? 190 : 90);
        dl->AddRectFilled(ImVec2(a, yb), ImVec2(a + 3, yb + hb), ec, 2);
        dl->AddRectFilled(ImVec2(b - 3, yb), ImVec2(b, yb + hb), ec, 2);
    }
    dl->PopClipRect();
    // ---- the mouse: the bar; a name - its group's polygons picked; a group's key - dragged; a key of the run - the playhead to it;
    // elsewhere the playhead there (dragged - on with it) and its row's group picked
    if (pressed) {
        if (on_bar) {
            scr_bar_ = bar_part(m.x);
            float a, b;
            bar_at(a, b);
            if (scr_bar_ == 0 && (m.x < a || m.x > b) && scr_vn_ > 0) {   // past the part: it comes there (its middle at the mouse)
                scr_vb_ = (m.x - x0) / sw * nt - vn * 0.5;
                v_fix();
            }
            scr_bar_x0_ = m.x;
            scr_bar_v0_[0] = scr_vb_;
            scr_bar_v0_[1] = vn;
        } else if (in_names) {
            if (in_rows && rows[mrow].lane == -2) {
                scr_grp_ = rows[mrow].grp;
                pick_group(scr_grp_);
            } else if (in_rows && rows[mrow].lane == 1 && rows[mrow].part < 0) {   // (S38g) its rows open or shut
                const int s = rows[mrow].slot;
                if (!tl_open_.erase(s)) tl_open_.insert(s);
            }
        } else if (hov_key >= 0) {
            scr_drag_g_ = scr_grp_ = rows[mrow].grp;
            scr_drag_k_ = hov_key;
            scr_drag_keys0_ = jarr((*G)[scr_drag_g_], "keys");   // (S76) the keys as they were: the drag moves its changes from them
            scr_drag_t0_ = scr_drag_t_ = scr_key_tick(*sc, scr_drag_keys0_[(size_t)hov_key]);
        } else if (hov_wend >= 0) {   // (S54) a Wait's end: its n by the drag
            scr_wdrag_ = tl.events[hov_wend].atom;
            scr_wdrag_v0_ = scr_wdrag_v_ = std::max(1, tl_wait_frames(scr_.atoms, scr_wdrag_));
            scr_wdrag_x0_ = tk_of(m.x);
        } else if (hov_ev >= 0) {
            if (page) stl_pick(L, hov_ev);   // (S125) as the Script page's Timeline did: its line there, the playhead to it
            else {
                scr_tick_ = tl.events[hov_ev].tick;
                scr_play_ = false;
            }
        } else if (page && span_ev >= 0) {   // (S125) a bar of an open actor: the line that began it
            stl_pick(L, span_ev);
        } else if (hs) {   // (S38g) a bar of an open actor: the playhead to its start
            scr_tick_ = std::clamp(hs->from, t0, t1);
            scr_play_ = false;
        } else {
            scr_scrub_ = true;
            if (in_rows && rows[mrow].lane == -2) scr_grp_ = rows[mrow].grp;
        }
    }
    // 13.11.2026 (S54, the one player): a double click on a key of the run - its line on the Script page (where it is edited)
    std::string go_line;
    if (hov_ev >= 0 && hov_wend < 0 && hov_key < 0 && !on_bar && !in_names && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        const int a = tl.events[hov_ev].atom;
        if (a >= 0 && a < (int)scr_.atoms.size()) go_line = tl_key_of(scr_.atoms[a]);
    }
    if (on_bar && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // the whole cutscene
        scr_vb_ = scr_vn_ = 0;
        v_fix();
        scr_bar_ = -1;
    }
    auto edge_pan = [&]() {   // the mouse past an end of the part: it moves along that way (the further, the faster)
        const float over = m.x < x0 ? m.x - x0 : m.x > x0 + sw ? m.x - x0 - sw : 0.0f;
        if (over == 0 || scr_vn_ <= 0) return;
        scr_vb_ += over / sw * vn * std::min(io.DeltaTime, 0.1f) * 10;
        v_fix();
    };
    if (act && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (scr_bar_ >= 0) {   // the bar: its middle - along, an end - the zoom (the other end stays)
            const double dd = (m.x - scr_bar_x0_) / sw * nt, a0 = scr_bar_v0_[0], n0 = scr_bar_v0_[1];
            if (scr_bar_ == 0) {
                if (n0 < nt) {
                    scr_vb_ = a0 + dd;
                    scr_vn_ = n0;
                }
            } else if (scr_bar_ == 1) {
                const double a = std::clamp(a0 + dd, 0.0, a0 + n0 - vmin);
                scr_vb_ = a;
                scr_vn_ = a0 + n0 - a;
            } else {
                scr_vb_ = a0;
                scr_vn_ = std::clamp(a0 + n0 + dd, a0 + vmin, (double)nt) - a0;
            }
            v_fix();
            ImGui::SetMouseCursor(scr_bar_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
        } else if (scr_drag_g_ >= 0 && scr_drag_g_ < ng && sc) {
            edge_pan();   // the key by the tick under the mouse: a zoom, a move along keep it under the mouse
            // (S76) what the key changed (Hide or Show, One-sided on or off) to that tick, from the keys as they were when it was
            // taken: the other changes of its states stay where they are
            json& g = (*G)[scr_drag_g_];
            const int t = std::clamp(t_of(m.x), sc->from, sc->to);   // (S125) within its cutscene
            if (t != scr_drag_t_) {
                const VmScene& s = *sc;
                json g0 = g;
                g0["keys"] = scr_drag_keys0_;
                auto tick_of = [&](const json& k) { return scr_key_tick(s, k); };
                KeyCh K = keys_split(g0, tick_of, s.from, s.to);
                for (auto& c : K.c) {
                    for (auto& q : c)
                        if (q.first == scr_drag_t0_) q.first = t;
                    ch_norm(c);
                }
                keys_edit(g0, tick_of, s.from, s.to, K.c, [&](int tk) { return scr_key_at(s, tk, false); });   // (S101)
                g["keys"] = g0["keys"];
                scr_drag_t_ = t;
                E.hist_next = "Edit Mesh: a key of " + jstr(g, "name") + " moved";   // a drag - one step (the same name)
            }
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        } else if (scr_wdrag_ >= 0) {   // (S54) a Wait's end: its frames by the tick under the mouse (Esc or a right click - back)
            if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) scr_wdrag_ = -1;
            else {
                edge_pan();
                scr_wdrag_v_ = std::clamp(scr_wdrag_v0_ + (int)std::lround(tk_of(m.x) - scr_wdrag_x0_), 1, 65535);
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                ImGui::SetTooltip("Wait %d frames (%.1f s)\nLet go - into the script; Esc or a right click - back", scr_wdrag_v_, scr_wdrag_v_ / 30.0);
            }
        } else if (scr_scrub_) {
            edge_pan();   // past an end of the part: the playhead at that end, the part moves along
            const int lo = std::max(t0, (int)std::ceil(vb - 0.5)), hi = std::max(lo, std::min(t1, (int)std::floor(vb + vn - 0.5)));
            scr_tick_ = std::clamp(t_of(m.x), lo, hi);
            scr_play_ = false;
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && (scr_drag_g_ >= 0 || scr_scrub_ || scr_bar_ >= 0 || scr_wdrag_ >= 0)) {
        if (scr_wdrag_ >= 0 && scr_wdrag_v_ != scr_wdrag_v0_) {   // (S54) into the script next frame (this frame still draws this run)
            scr_wset_[0] = scr_wdrag_;
            scr_wset_[1] = scr_wdrag_v_;
        }
        scr_wdrag_ = -1;
        // (S101) a key let go: the keys as the drag left them (once the whole list was redone here - the keys of another run of the
        // id, and those two at one tick, went)
        scr_drag_g_ = scr_drag_k_ = -1;
        scr_scrub_ = false;
        scr_bar_ = -1;
    }
    // the right button: on a name - the row's menu; on the rows a click with no drag (on its release) - a group's key there goes,
    // else the row's menu (a drag moves the part along)
    int rrow = -1;
    float rx = 0;
    bool rname = false;
    if (hov && in_names && in_rows && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        rrow = mrow;
        rname = true;
    } else if (rclick) {
        rrow = scr_rc_row_;
        rx = scr_rc_x_;
    }
    if (rrow >= 0) {
        const int g = rows[rrow].lane == -2 ? rows[rrow].grp : -1;
        const int k = !rname && g >= 0 ? key_near(g, rx) : -1;
        if (k >= 0) {   // the key goes (S76: the changes it made - of one state or both; the others stay)
            const VmScene& s = *sc;
            json& gj = (*G)[g];
            auto tick_of = [&](const json& q) { return scr_key_tick(s, q); };
            const int kt = tick_of(gj["keys"][(size_t)k]);
            KeyCh K = keys_split(gj, tick_of, s.from, s.to);
            for (auto& c : K.c) {
                c.erase(std::remove_if(c.begin(), c.end(), [&](const std::pair<int, bool>& q) { return q.first == kt; }), c.end());
                ch_norm(c);
            }
            keys_edit(gj, tick_of, s.from, s.to, K.c, [&](int t) { return scr_key_at(s, t, false); });   // (S101)
            E.hist_next = "Edit Mesh: a key of " + jstr(gj, "name") + " taken away";
        } else {
            scr_menu_g_ = g;
            scr_menu_t_ = rname ? std::clamp(scr_tick_, t0, t1) : t_of(rx);
            scr_menu_shot_ = scr_shot_of(scr_menu_t_);
            scr_rename_[0] = 0;
            if (scr_menu_g_ >= 0) snprintf(scr_rename_, sizeof scr_rename_, "%s", jstr((*G)[scr_menu_g_], "name").c_str());
            ImGui::OpenPopup("###dtlmenu");
        }
    }
    // ---- what is under the mouse
    if (hov && !act && scr_pan_ < 0 && !ImGui::IsPopupOpen("###dtlmenu")) {
        if (on_bar) {
            const int pt = bar_part(m.x);
            if (pt || scr_vn_ > 0) ImGui::SetMouseCursor(pt ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("The part of the %s shown: drag it along, its ends - the zoom; double click - the whole %s\n"
                              "The wheel over the rows zooms at the mouse (Ctrl: finer); Shift+wheel or a right drag - along",
                              page ? "event" : "cutscene", page ? "event" : "cutscene");
        } else if (in_rows && in_names) {
            const Row& rw = rows[mrow];
            if (rw.lane == -1)
                ImGui::SetTooltip("The shots of the %s: blue - the script's camera, grey - the room's;\n"
                                  "light blue below - where its camera flies, orange above - its cut shape is on;\n"
                                  "keys - the camera's commands. Right click - the menu of the shot at the playhead",
                                  page ? "event's ticks" : "cutscene");
            else if (rw.lane == -2) {
                const json& gr = (*G)[rw.grp];
                ImGui::SetTooltip("%s: %d polygon%s.\nClick - pick them; right click - its menu", rw.name.c_str(), (int)jarr(gr, "polys").size(),
                                  jarr(gr, "polys").size() == 1 ? "" : "s");
            } else {
                if (rw.lane == 1 && rw.part < 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);   // (S38g) a click opens or shuts its rows
                ImGui::SetTooltip("%s", rw.lane == 2 ? "Bars: Wait N; dim - a wait the game's code ends"
                                        : rw.lane == 3 ? "A message, open until its wait ends"
                                        : rw.lane == 4 ? "Sounds, effects, pieces, flags, tasks"
                                        : rw.part == 0 ? "Places, turns, moves by, walks to a point and routes\nBars: the script moves it to a point"
                                        : rw.part == 1 ? "The motions the script plays\nBars: what it plays - a motion of the script, or walking, running, "
                                                         "stepping back while the script moves it"
                                        : rw.part == 2 ? "Created, removed, shown or hidden, its flags, back to its AI or the player, its head, the stage's roster"
                                        : tl_open_.count(rw.slot) ? "The actor's moves, motions, places (in the view at the tick)\nClick - one row again"
                                                                  : "The actor's moves, motions, places (in the view at the tick)\n"
                                                                    "Click - its rows: Transform, Motion, Other");
            }
        } else if (hov_key >= 0) {
            const json& gr = (*G)[rows[mrow].grp];
            const json& K = jarr(gr, "keys")[hov_key];
            const int t = scr_key_tick(*sc, K), s = scr_shot_of(t);
            const KeyCh KC = keys_split(gr, [&](const json& k) { return scr_key_tick(*sc, k); }, sc->from, sc->to);   // (S76) what it changes
            std::string what;
            if (ch_has(KC.c[0], t)) what = ch_at(KC.c[0], t) ? "Hide" : "Show";
            if (ch_has(KC.c[1], t)) what += std::string(what.empty() ? "" : ", ") + (ch_at(KC.c[1], t) ? "One-sided" : "One-sided off");
            if (what.empty()) what = jbool(K, "hide", false) ? "Hide" : "Show";
            ImGui::SetTooltip("%s: %s at tick %d (%s +%d).\nDrag - to another tick; right click - take it away", jstr(gr, "name").c_str(),
                              what.c_str(), t, s >= 0 ? scr_shot_label(L, s).c_str() : "-", s >= 0 ? t - scr_.shots[s].from : 0);
        } else if (hov_wend >= 0) {   // (S54)
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const int n = tl_wait_frames(scr_.atoms, tl.events[hov_wend].atom);
            ImGui::SetTooltip("Wait %d frames (%.1f s)\nDrag - its length (the script changes)", n, n / 30.0);
        } else if (hov_ev >= 0) {
            const VmEvent& e = tl.events[hov_ev];
            std::string tip = strfmt("%.1f s (tick %d): %s", (e.tick - t0) / 30.0, e.tick, e.text.c_str());
            if (e.estimated) tip += "\n~ after a wait the game's code ends: the time is a guess";
            if (page && stl_.mine.count(e.atom)) tip += "\nClick - its line and the playhead to it";   // (S125)
            else if (page)
                tip += e.atom >= 0 && e.atom < (int)scr_.atoms.size() ? "\nClick - the playhead to it; double click - its line (another event's)"
                                                                      : "\nClick - the playhead to it";
            else
                tip += e.atom >= 0 && e.atom < (int)scr_.atoms.size() ? "\nClick - the playhead to it; double click - its line on the Script page"
                                                                      : "\nClick - the playhead to it";
            ImGui::SetTooltip("%s", tip.c_str());
        } else if (hs) {   // (S38g) a bar of an open actor
            const Row& rw = rows[hov_span_r];
            std::string tip = strfmt("%.1f-%.1f s (ticks %d-%d): ", (std::max(hs->from, t0) - t0) / 30.0, (std::min(hs->to, t1) + 1 - t0) / 30.0,
                                     hs->from, hs->to);
            if (rw.part == 1) tip += hov_span_i < (int)SP->tip[rw.slot].size() ? SP->tip[rw.slot][hov_span_i] : std::string();
            else tip += "the script moves it to a point";
            tip += page && span_ev >= 0 ? "\nClick - the line that began it" : "\nClick - the playhead to its start";
            ImGui::SetTooltip("%s", tip.c_str());
        } else if (hov_shot >= 0) {
            const ScrRun::Shot& x = scr_.shots[hov_shot];
            std::string tip = scr_shot_label(L, hov_shot) + strfmt(": ticks %d-%d", x.from, x.to);
            if (!x.scripted) tip += "\nThe room's camera";
            else if (x.at >= 0) tip += strfmt("\nThe script's camera (the command at %04llX)", (unsigned long long)x.at);
            else tip += "\nThe script's camera";
            if (!x.fly.empty()) {
                tip += "\nIts camera flies: ticks";
                for (const auto& f : x.fly) tip += strfmt(" %d-%d", f.first, f.second);
            }
            if (shape_on(hov_shot)) tip += "\nIts cut shape is on";
            if (x.tick_guess) tip += strfmt("\n~ It begins after a wait of the game's own code (let go after %d ticks)", scr_ext_);
            if (x.path_guess) tip += "\n~ Its camera's path is the studio's guess";
            tip += "\nClick - the playhead here; right click - its menu";
            ImGui::SetTooltip("%s", tip.c_str());
        } else if (in_rows && rows[mrow].lane == -2 && sc) {
            const json& gr = (*G)[rows[mrow].grp];
            const int t = t_of(m.x);
            ImGui::SetTooltip("%s at tick %d: %s%s.\nClick - the playhead here; right click - Hide, Show or One-sided in a shot or from a tick",
                              jstr(gr, "name").c_str(), t, scr_group_state(*sc, gr, t) ? "hidden" : "drawn", scr_group_state(*sc, gr, t, 1) ? ", one-sided" : "");
        } else if (mrow < 0 && !in_names && hov_slow) {   // the ruler
            ImGui::SetTooltip("Wheel: zoom at the mouse (Ctrl: finer)\nShift+wheel or a right drag: along");
        }
    }
    // ---- a row's menu
    if (ImGui::BeginPopup("###dtlmenu")) {
        const int g = scr_menu_g_, s = scr_menu_shot_;
        const ScrRun::Shot* x = s >= 0 && s < (int)scr_.shots.size() ? &scr_.shots[s] : nullptr;
        const std::string sl = x ? scr_shot_label(L, s) : std::string();
        // (S125) the Script page's ticks go past its cutscene: a shot of it (its part in it), a tick in it
        const bool xin = x && (!page || (sc && x->to >= sc->from && x->from <= sc->to));
        const int xf = x && page && sc ? std::max(x->from, sc->from) : x ? x->from : 0;
        const int xt = x && page && sc ? std::min(x->to, sc->to) : x ? x->to : 0;
        const int mt = page && sc ? std::clamp(scr_menu_t_, sc->from, sc->to) : scr_menu_t_;
        if (g >= 0 && g < ng && sc) {
            json& gr = (*G)[g];
            ImGui::TextColored(kGold, "%s", jstr(gr, "name").c_str());
            if (xin) {
                if (ImGui::MenuItem(("Hide in " + sl).c_str())) scr_group_set(E, D, g, xf, xt, true);
                if (ImGui::MenuItem(("Show in " + sl).c_str())) scr_group_set(E, D, g, xf, xt, false);
            }
            if (ImGui::MenuItem(strfmt("Hide from tick %d", mt).c_str())) scr_group_set(E, D, g, mt, -1, true);
            if (ImGui::MenuItem(strfmt("Show from tick %d", mt).c_str())) scr_group_set(E, D, g, mt, -1, false);
            ImGui::Separator();   // (S76) only its front drawn, whatever makes it two-sided
            if (xin) {
                if (ImGui::MenuItem(("One-sided in " + sl).c_str())) scr_group_set(E, D, g, xf, xt, true, 1);
                if (ImGui::MenuItem(("One-sided off in " + sl).c_str())) scr_group_set(E, D, g, xf, xt, false, 1);
            }
            if (ImGui::MenuItem(strfmt("One-sided from tick %d", mt).c_str())) scr_group_set(E, D, g, mt, -1, true, 1);
            if (ImGui::MenuItem(strfmt("One-sided off from tick %d", mt).c_str())) scr_group_set(E, D, g, mt, -1, false, 1);
            ImGui::Separator();
            if (ImGui::MenuItem(strfmt("Pick its polygons (%d)", (int)jarr(gr, "polys").size()).c_str())) {
                scr_grp_ = g;
                pick_group(g);
            }
            if (!disp_sel_.empty() && ImGui::MenuItem(strfmt("Set to the picked (%d)", (int)disp_sel_.size()).c_str())) {
                json p = json::array();
                for (const PolyKey& k : disp_sel_) p.push_back(poly_json(k));
                gr["polys"] = p;
                E.hist_next = "Edit Mesh: " + jstr(gr, "name") + " set to the picked";
            }
            ImGui::SetNextItemWidth(170);
            if (ImGui::InputText("###dtlname", scr_rename_, sizeof scr_rename_) && scr_rename_[0]) {
                gr["name"] = std::string(scr_rename_);
                E.hist_next = "Edit Mesh: a group renamed";   // typing - one step
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its name");
            if (ImGui::MenuItem("Delete the group")) {
                E.hist_next = "Edit Mesh: " + jstr(gr, "name") + " deleted";
                G->erase((size_t)g);
                scr_grp_ = -1;
                ImGui::CloseCurrentPopup();
            }
        } else if (x) {   // the shots' row, the run's lanes
            ImGui::TextColored(kGold, "%s", sl.c_str());
            if (ImGui::MenuItem("To its first tick")) {
                scr_tick_ = x->from;
                scr_play_ = false;
            }
            if (sc && xin && !disp_sel_.empty()) {
                if (ImGui::MenuItem(strfmt("Hide the picked (%d) in it", (int)disp_sel_.size()).c_str())) {
                    const int ng2 = scr_group_for_sel(D, true);
                    scr_grp_ = ng2;
                    scr_group_set(E, D, ng2, xf, xt, true);
                }
                if (ImGui::MenuItem(strfmt("The picked (%d) one-sided in it", (int)disp_sel_.size()).c_str())) {   // (S76)
                    const int ng2 = scr_group_for_sel(D, true);
                    scr_grp_ = ng2;
                    scr_group_set(E, D, ng2, xf, xt, true, 1);
                }
            }
        }
        ImGui::EndPopup();
    }
    done();
    if (!go_line.empty()) {   // (S54) the last thing here: the page changes
        const DiscFile* f = L.c.file;
        select(Sel{f, K_SCRIPT, -1, -1});
        if (Loaded* LS = load(f)) scn_show_line(*LS, go_line);
    }
}

// 11.11.2026 (S37v): Display paging through - the actors where the run has them at the tick (their models in what the script plays,
// the timeline's Models; off - markers) and the game's camera there, as the Script page's view (tl_overlay)
void App::scr_overlay(Loaded& L, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1) {
    if (!scr_on_ || !scr_.tl || scr_.f != L.c.file) return;
    if (const VmState* s = scr_state(scr_tick_)) tl_overlay(L, *scr_.tl, *s, &scr_lane_kind_, true, nullptr, img_x, img_y, r0, r1);
}

// the body of Display's Script (07.11.2026: in the panel or in a window of its own). 07.11.2026 (player: "a ton of scripts, a ton
// of events... nobody will dig in it"; "maximally user-friendly, not losing what happens in the game"): what runs, the timeline
// of its shots and groups, the transport, the shot at the tick and its cut shape, the picked polygons hidden or shown in it; the
// rest in Script details
void App::scr_body(Loaded& L) {
    scr_fresh(L);
    // 07.11.2026 (player: "half of them are the same... show the real number of scenes, routines and shots of the camera"): the
    // list - each cutscene of the script once (the census), then the routines with no cutscene of their own, closed
    const ScrCensus* C = scr_census(L) && scr_cen_ && scr_cen_->err.empty() ? scr_cen_.get() : nullptr;
    if (scr_jump_ && scr_.tl) {   // what runs picked anew: its scene's first tick
        scr_jump_ = false;
        int to = -1;   // 09.11.2026 (S31): a routine with no cutscene of its own - the tick its view is first not the room start's
        if (C && scr_start_ > 0) {
            const auto f = C->first.find(scr_start_);
            if (f != C->first.end()) to = f->second;
        }
        if (to >= 0) scr_tick_ = std::clamp(to, 0, scr_.tl->end);
        else if (const VmScene* sc0 = scr_tl_scene()) scr_tick_ = sc0->from;
    }
    const ImGuiStyle& sty = ImGui::GetStyle();
    auto title = [&](int s) {
        const auto it = scr_.titles.find(s);
        return it != scr_.titles.end() ? it->second : s == 0 ? std::string("Room start") : strfmt("Event %d", s);
    };
    bool on = scr_on_;
    if (checkbox("Page through###dson", &on)) {
        scr_on_ = on;
        scr_play_ = false;
        if (on && scr_tick_ == 0) scr_jump_ = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The view shows the room at a tick of its script, as the game runs it.\n"
                          "The timeline: the cutscene's shots and the flights of its camera; a row - a group of polygons\n"
                          "you hide in them (pick polygons, Where: This shot or This cutscene, then Hide).\n"
                          "The game's set of a save and its calculation are off then. In Original the cut in front of the camera\n"
                          "is the room's camera's of the shot at the tick (a moving one after Regina, where the run has her).\n"
                          "One run with the Script page's Timeline: going between the two pages of the room keeps the tick");
    const VmScene* now = scr_.tl ? scr_tl_scene() : nullptr;
    // 09.12.2026 (S115): what runs - its routine's name (sub_titles), then its cutscene's id and the routine
    auto tag = [](const std::string& id, int s) { return s == 0 ? id : id.empty() ? std::to_string(s) : id + " \xC2\xB7 " + std::to_string(s); };
    const std::string cur = title(scr_start_) + "  " + tag(now ? now->id : std::string(), scr_start_);   // (S115) 0 too (S117: in English)
    auto pl = [](int n) { return n == 1 ? "" : "s"; };
    if (scr_on_) {
        ImGui::SameLine();
        ImGui::TextColored(kGold, "%s", cur.c_str());
    }
    {   // (the probes click here: no list to open any more)
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        scr_list_r_[0] = a.x;
        scr_list_r_[1] = a.y;
        scr_list_r_[2] = b.x;
        scr_list_r_[3] = b.y;
    }
    // 13.11.2026 (S54, the player: "one player instead of 3-4... the timeline at the bottom and a cutscene picked from a list: pick
    // it, click it, watch on the timeline how it all goes"): the list open - each cutscene of the script once (the census), the
    // room start, the routines with no cutscene of their own; a click plays it from its first tick, the timeline at the bottom.
    // 09.11.2026 (S31, player: "most of them are one cutscene, the same... no repeats"): what shows the same as an item is left
    // out of the list - named in the item's tip
    auto left_out = [](std::vector<int> subs, const std::vector<std::pair<std::string, int>>* tw) {
        std::sort(subs.begin(), subs.end());
        std::string r;
        for (size_t i = 0; i < subs.size(); i++) r += strfmt("%s%d", i ? ", " : subs.size() == 1 ? "routine " : "routines ", subs[i]);
        if (tw)
            for (const auto& t : *tw) r += (r.empty() ? "" : "; ") + (t.second ? strfmt("%s (routine %d)", t.first.c_str(), t.second) : t.first);
        return r.empty() ? r : "\nThe same, left out of the list: " + r;
    };
    auto alike = [&](int s) {
        std::vector<int> v;
        if (C) {
            const auto it = C->alike.find(s);
            if (it != C->alike.end()) v = it->second;
        }
        return v;
    };
    auto play = [&](int s, const std::string& id) {   // what runs picked, played from its cutscene's first tick
        scr_pick(s, id);
        scr_on_ = true;
        scr_play_ = true;
        scr_play_to_ = -1;
    };
    // 30.11.2026 (S92, the player: "windows with lists must stretch... so the whole list shows, these windows stretched as I
    // like"): as tall as the rows it drew last frame ("Other routines" open: its routines too), at most 9 in the panel, where its
    // bottom edge drags it taller or lower; in a window of its own the rest of the window over what follows it (list_h), taller
    // or lower with the window
    const float row = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 l0 = ImGui::GetCursorScreenPos();
    const float lw = ImGui::GetContentRegionAvail().x;
    const float lst_h = list_h("dslist", rows_h(std::max(scr_list_rows_, 3), row), rows_h(9, row), 8 * ImGui::GetFrameHeightWithSpacing());
    if (ImGui::BeginChild("###dslist", ImVec2(0, lst_h), ImGuiChildFlags_Borders)) {
        int drawn = 0;         // its rows as drawn
        bool start0 = false;   // the room start has a cutscene of its own in the list
        // 09.12.2026 (S115, the main session from the player: "put a scene's pieces under the scene itself? ...if it does not spoil
        // what I did with the geometry and only hides or removes what is not needed, then yes"; "rename the subroutines and the
        // rest that is unclear into normal names? Yes"): an item says its routine's name (sub_titles: "Zone 9: Regina enters"), its
        // id and routine dim at its right; the cutscene of a routine only a CALL runs is under the item its calls go up to
        // (ScrCensus::under; the arrow opens them) - only the list shows it so: the cutscene, its edits and a click on it as before
        const ImU32 dim_u = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        auto tag_right = [&](const std::string& lab, const std::string& tg) {   // after the row's name, at its right, where it fits
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            const float x = b.x - ImGui::CalcTextSize(tg.c_str()).x - sty.ItemInnerSpacing.x;
            if (x > a.x + ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(lab.c_str(), nullptr, true).x + sty.ItemSpacing.x * 2)
                ImGui::GetWindowDrawList()->AddText(ImVec2(x, a.y + (b.y - a.y - ImGui::GetTextLineHeight()) * 0.5f), dim_u, tg.c_str());
        };
        const int ns = C ? (int)C->scenes.size() : 0;
        const ScrCensus::Part* here = C ? C->part_of(scr_start_) : nullptr;   // (S188) a piece runs: its cutscene's item lit
        const int run_sub = here && here->item >= 0 && here->item < ns ? C->scenes[(size_t)here->item].sub : scr_start_;
        auto under_of = [&](int i) {
            const int u = C && i < (int)C->under.size() ? C->under[i] : -1;
            return u >= 0 && u < ns && u != i ? u : -1;
        };
        std::vector<std::vector<int>> kids(ns);
        for (int i = 0; i < ns; i++)
            if (under_of(i) >= 0) kids[under_of(i)].push_back(i);
        auto scene_row = [&](int i) {   // true: open, its pieces under it
            const ScrCensus::Scene& x = C->scenes[i];
            std::vector<int> same = x.by;
            if (x.sub == 0 && !start0)   // the room start's first: the routines whose view is the room start's
                for (int s : alike(0)) same.push_back(s);
            start0 = start0 || x.sub == 0;
            drawn++;
            const std::string lab = x.door.empty() ? title(x.sub) : x.door;   // (S122) a door scene by its words
            const bool sel = scr_on_ && run_sub == x.sub && now && now->id == x.id;
            ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_SpanAvailWidth | (sel ? ImGuiTreeNodeFlags_Selected : 0);
            fl |= kids[i].empty() ? ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen : ImGuiTreeNodeFlags_OpenOnArrow;
            if (!kids[i].empty() && list_open_) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            // (S101) the id and the start: one id can be two items (a story moment's run of it, not as long)
            const bool open = ImGui::TreeNodeEx(strfmt("%s###dsc_%s_%d", lab.c_str(), x.id.c_str(), x.sub).c_str(), fl);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) play(x.sub, x.id);
            if (ImGui::IsItemHovered()) {
                std::string more;   // (S101)
                if (!x.story.empty()) more += "\nIn the story moment with " + x.story + " (the flags the script tests before it; set in this run only)";
                if (x.other)
                    more += "\nThe same id as an item above it, another run of it: the game keeps one entry for both - a group's key at a "
                            "camera cut acts only in the run that has that cut;\nan edit of the keys in one run changes only the keys at "
                            "the ticks it changes there, the other run's stay";
                if (under_of(i) >= 0) {   // (S115)
                    std::string cs;
                    const auto cl = C->callers.find(x.sub);
                    if (cl != C->callers.end())
                        for (int p : cl->second) cs += (cs.empty() ? "" : ", ") + std::to_string(p);
                    const ScrCensus::Scene& r = C->scenes[under_of(i)];
                    more += strfmt("\nA piece of %s (%s): only a CALL of routine %s runs routine %d - under that item in the list",
                                   title(r.sub).c_str(), r.id.c_str(), cs.c_str(), x.sub);
                }
                if (!kids[i].empty())
                    more += strfmt("\nIts piece%s (only its CALLs run them) under it: the arrow opens them", pl((int)kids[i].size()));
                if (!x.parts.empty()) {   // (S188)
                    std::string in, end;
                    for (size_t a = 0; a < x.parts.size();) {   // "6, 8-10, 12-21"
                        size_t b = a;
                        while (b + 1 < x.parts.size() && x.parts[b + 1] == x.parts[b] + 1) b++;
                        in += (in.empty() ? "" : ", ") + (b > a ? strfmt("%d-%d", x.parts[a], x.parts[b]) : std::to_string(x.parts[a]));
                        a = b + 1;
                    }
                    for (int s : x.parts)
                        if (const ScrCensus::Part* p = C->part_of(s))
                            if (!p->mash) end += (end.empty() ? "" : ", ") + std::to_string(s);
                    more += strfmt("\nIts pieces: routine%s %s - they go on or start in the middle of it. The Script page's event of one is this\n"
                                   "whole cutscene at that piece%s", pl((int)x.parts.size()), in.c_str(),
                                   end.empty() ? "" : strfmt("; %s - its other end (Ending: She fails)", end.c_str()).c_str());
                }
                ImGui::SetTooltip("%s - %s\nA cutscene: %.1f s (ticks %d-%d), %d shot%s, %d of the script's camera; it takes the %s%s%s\nA click plays it",
                                  lab.c_str(), tag(x.id, x.sub).c_str(), (x.to - x.from + 1) / 30.0, x.from, x.to, x.shots, pl(x.shots), x.scripted,
                                  x.why.c_str(), left_out(same, &x.twins).c_str(), more.c_str());
            }
            tag_right(lab, tag(x.id, x.sub));
            return open && !kids[i].empty();
        };
        for (int i = 0; i < ns; i++) {
            if (under_of(i) >= 0) continue;   // (S115) under its scene
            if (!scene_row(i)) continue;
            for (int k : kids[i]) scene_row(k);
            ImGui::TreePop();
        }
        if (!start0) {
            drawn++;
            ImGui::TreeNodeEx((title(0) + "###dss0").c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen |
                                                       (scr_on_ && scr_start_ == 0 ? ImGuiTreeNodeFlags_Selected : 0));
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) play(0, std::string());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The room as it starts%s\nA click plays it", left_out(alike(0), nullptr).c_str());
        }
        if (!C) {
            ImGui::TextColored(kDim, "Counting the cutscenes...");
            drawn++;
        } else if (!C->rest.empty()) {   // (S31) the routines kept: each changes what the view shows its own way
            if (list_open_) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            const bool open = ImGui::TreeNodeEx(strfmt("Other routines (%d)###dsrt", (int)C->rest.size()).c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
            drawn += 1 + (open ? (int)C->rest.size() : 0);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The routines that start with no cutscene of their own and change what the view shows (a zone, a door, an event)");
            if (open) {
                for (int s : C->rest) {
                    if (ImGui::Selectable(strfmt("%d  %s###dss%d", s, title(s).c_str(), s).c_str(), scr_on_ && scr_start_ == s)) play(s, std::string());
                    if (ImGui::IsItemHovered()) {
                        const auto f = C->first.find(s);
                        const auto w = C->what.find(s);
                        const int m = w != C->what.end() ? w->second : 0;
                        std::vector<const char*> ch;
                        if (m & 1) ch.push_back("the camera");
                        if (m & 2) ch.push_back("the pieces");
                        if (m & 4) ch.push_back("the bars");
                        std::string t = ch.empty() ? std::string("the view") : ch[0];
                        for (size_t i = 1; i < ch.size(); i++) t += std::string(i + 1 == ch.size() ? " and " : ", ") + ch[i];
                        ImGui::SetTooltip("From tick %d: %s not as at the room start (it jumps there)%s\nA click plays it", f != C->first.end() ? f->second : 0,
                                          t.c_str(), left_out(alike(s), nullptr).c_str());
                    }
                }
                ImGui::TreePop();
            }
        }
        scr_list_rows_ = drawn;   // (a list out of sight drew nothing: it keeps its rows)
    }
    ImGui::EndChild();
    list_grip("dslist", l0.x, l0.y + lst_h, lw, lst_h);
    // 10.12.2026 (S122): a door scene picked - its camera (the FOLLOWER line's eye and target): the view through it, the view's
    // eye and target into it
    if (scr_on_ && !scr_door_.empty() && scr_door_f_ == L.c.file && scr_door_sub_ == scr_start_) {
        ImGui::TextColored(kGold, "%s", "Door scene camera");
        ImGui::SameLine();
        if (ImGui::SmallButton("Look through###dsdoorlk")) scr_door_cam(L, false);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The studio's view goes to the door scene's camera (the dinosaur's FOLLOWER line)");
        ImGui::SameLine();
        if (ImGui::SmallButton("From view###dsdoorfv")) scr_door_cam(L, true);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The door scene's camera takes the eye and target of the studio's view (one step of the history).\n"
                              "It is kept in the FOLLOWER line of the room's script: the game reads it from there");
    }
    if (C) {
        std::set<int> subs(C->rest.begin(), C->rest.end());   // (S31) the routines the list has
        for (const ScrCensus::Scene& x : C->scenes)
            if (x.sub > 0) subs.insert(x.sub);
        const int nc = (int)C->scenes.size(), nr = (int)subs.size();
        ImGui::TextColored(kDim, "%d cutscene%s, %d shot%s in them, %d routine%s", nc, pl(nc), C->shots, pl(C->shots), nr, pl(nr));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The script's own, each once: every start run (the room start, then each routine after it).\n"
                              "Shots - as the cutscenes' timelines show them, %d of them of the script's camera.\n"
                              "Routines - those the list has. Left out: %d showing the same as an item, %d pieces of a cutscene (named in\n"
                              "its tip), %d cameras' own (each runs with its camera's shot)%s.\n"
                              "Each run starts where Regina comes in (Comes in from) and in the room's camera that holds her there\n"
                              "(no door into the room: in its first fixed camera), whatever camera the view looks through.%s",
                              C->scripted, C->dup, C->pieces, C->cam, C->never ? strfmt(", %d never start", C->never).c_str() : "",
                              !C->moment.empty() || C->moment_cap
                                  ? strfmt("\nStory moments: %d routine%s run with the flags that play their own cutscene (%d runs)%s",
                                           (int)C->moment.size(), pl((int)C->moment.size()), C->moment_runs,
                                           C->moment_cap ? "; the search stopped there, a routine after it not tried" : "").c_str()
                                  : "");
    } else if (scr_cen_job_.valid())
        ImGui::TextColored(kDim, "Counting the cutscenes...");
    // 11.11.2026 (S38f): the moment of the story the run plays in, when the room's state leaves its actors out; 03.12.2026 (S101):
    // or when its own cutscene plays in another moment of the story
    if (!scr_.story.empty()) {
        ImGui::TextColored(kDim, "As the game plays it: %s", scr_.story.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The flags this run sets over the room's state, as the game plays it:\n"
                              "- the room start of another visit, its actors in the room (the state's start removes them);\n"
                              "- the moment of the story its own cutscene plays in (the flags the script tests before it).\n"
                              "In this run only: the state and the game are as they were");
    }
    if (!scr_.tl) {
        ImGui::TextColored(kWarn, "%s", scr_.err.empty() ? "The script did not run" : scr_.err.c_str());
        return;
    }
    const RoomTimeline& tl = *scr_.tl;
    if (!scr_on_) return;
    const float row_r = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    // 02.12.2026 (S98, the player: "why do you breed duplicates of systems, buttons... I would like to pick the camera, and on the
    // left the view from the camera, and on the right the studio's view"): no Regina row here (Game cameras, Follow her, Studio
    // view, S54) - the view on the right is the studio's own; the camera is the left view's (the run's at the tick), Original's list
    // and her walk are out of Page through
    // ---- the cutscenes of the run (more than one): which the timeline shows
    if (tl.scenes.size() > 1) {
        const VmScene* now = scr_tl_scene();
        for (int i = 0; i < (int)tl.scenes.size(); i++) {
            const VmScene& x = tl.scenes[i];
            const float bw = ImGui::CalcTextSize(x.id.c_str()).x + sty.FramePadding.x * 2;
            if (i && ImGui::GetItemRectMax().x + sty.ItemSpacing.x + bw <= row_r) ImGui::SameLine();
            const bool here = now == &x;
            if (here) push_on_color();
            if (ImGui::SmallButton(strfmt("%s###dsc%d", x.id.c_str(), i).c_str())) {
                scr_scene_ = i;
                scr_tick_ = x.from;
                scr_play_ = false;
                scr_grp_ = -1;
            }
            if (here) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("A cutscene: ticks %d-%d, %s takes the %s", x.from, x.to, title(x.sub).c_str(), x.why.c_str());
        }
    }
    // 11.11.2026 (S37v, the player: "this timeline of the script in Display - bring it to the look and functions of the Script
    // mode"): the timeline and its transport at the bottom of the studio as the Script page's Timeline (Pop out - a window of its
    // own): asked for here, drawn after the view (ui_view.cpp tl_dock -> scr_timeline)
    stl_dock_want_ = true;
    stl_dock_f_ = L.c.file;
    stl_dock_disp_ = true;
    scr_dock_title_ = cur;
    scr_shot_ui(L, false);
}

// 15.12.2026 (S143): the doors that lead into the room (door_ins_, read with Test in game's: the game's rooms, his mods' first).
// 23.12.2026 (S188): while they are read again (a Save, the packages) - the ones read before: for a second or two after each Save the
// runs went without Regina's door, other places and other flags in the view
std::vector<VmDoorIn> App::scr_doors(Loaded& L) {
    std::vector<VmDoorIn> v;
    if (!L.c.file) return v;   // door_ins_ is empty until they are read once, and for another image
    std::lock_guard<std::mutex> lk(door_in_mu_);
    const auto it = door_ins_.find(L.c.file->stem);
    if (it == door_ins_.end()) return v;
    for (const DoorIn& d : it->second) {
        VmDoorIn e;
        e.stem = d.from;
        e.from = vm_room_code(d.from);
        e.x = d.x;
        e.y = d.y;
        e.z = d.z;
        e.rot = d.rot;
        e.locked = d.locked;
        v.push_back(e);
    }
    return v;
}

int App::scr_from_pick(Loaded& L, const std::vector<VmDoorIn>& doors) {
    if (scr_from_f_ != L.c.file) {   // another room: the studio's door again
        scr_from_f_ = L.c.file;
        scr_from_.clear();
    }
    if (scr_from_.empty()) return -2;
    if (scr_from_ == "-") return -1;
    for (size_t i = 0; i < doors.size(); i++)
        if (door_key(doors[i]) == scr_from_) return (int)i;
    return -2;   // that door is not there now: the studio's
}

int App::scr_entry(Loaded& L, const std::vector<VmDoorIn>& doors, int sub, const std::string& door) {
    const int pick = scr_from_pick(L, doors);
    if (pick != -2) return pick;
    if (doors.empty()) return -1;
    const std::string k = strfmt("%p|%zu|%d|%s", (const void*)L.c.file, std::hash<std::string>{}(L.ed.script), sub, door.c_str()) +
                          entry_sig(doors, -2, false);
    if (k != scr_auto_k_) {   // the script as it is now (its text read again only when it, the routine or the doors changed)
        scr_auto_k_ = k;
        std::vector<ScriptAtom> at;
        std::string err;
        const bool ok = L.ed.scn_im_ok && script_from_text(L.ed.scn_im, L.ed.script, at, err);
        scr_auto_ = vm_entry_pick(ok ? at : L.ed.scn_im.atoms, sub, door, stage_of(L.c.file), doors);
    }
    return scr_auto_;
}

// (S143) the stage's roster as the game reads it: the overlay his build put in mods (other\STn.BIN; a package that is on over it,
// the last wins), else the disc's; its first version (placement.cpp roster_offsets)
std::shared_ptr<const Bytes> App::scr_roster(int stage) {
    if (stage < 1 || stage > 9 || !disc_.is_open()) return nullptr;
    const auto it = scr_roster_.find(stage);
    if (it != scr_roster_.end()) return it->second;
    std::shared_ptr<const Bytes> r;
    const DiscFile* f = nullptr;
    for (const DiscFile& x : disc_.files)
        if (x.stem == strfmt("ST%d", stage) && upper(x.name).find(".BIN") != std::string::npos) {
            f = &x;
            break;
        }
    if (f) {
        const fs::path mods = mods_root();
        std::vector<fs::path> layers = {mods};
        PackSet ps;
        if (ps.scan(mods))
            for (auto& p : ps.packs)
                if (p.on) layers.push_back(mods / u8path(p.dir));
        fs::path won;
        std::error_code ec;
        for (auto& l : layers)
            if (fs::is_regular_file(l / "other" / u8path(f->name), ec)) won = l / "other" / u8path(f->name);
        Bytes ovl;
        if ((won.empty() || !read_file(won, ovl)) && !disc_.read_file(*f, ovl)) ovl.clear();
        const std::vector<uint32_t> offs = ovl.empty() ? std::vector<uint32_t>() : roster_offsets(ovl, stage);
        if (!offs.empty()) r = std::make_shared<const Bytes>(ovl.begin() + offs[0], ovl.begin() + offs[0] + 240);
    }
    scr_roster_[stage] = r;
    return r;
}

// (S143, the player: "in the cutscenes the characters stand not where they should, and the cameras behave not as in the game";
// "apply these fixes to all the rooms, globally"): where Regina comes in - the runs' start: her place and facing at that door,
// the room she came from as the scripts see it (some play their cutscene by it), the camera that holds her there. auto: the room
// the run compares it with, else the first open door; a pick - for this room, the list's runs too
void App::scr_entry_ui(Loaded& L) {
    const std::vector<VmDoorIn> doors = scr_doors(L);
    if (doors.empty()) return;
    const int pick = scr_from_pick(L, doors);
    const std::string ds = scr_door_f_ == L.c.file && scr_door_sub_ == scr_start_ ? scr_door_ : std::string();
    const ScrCensus::Part* pt = ds.empty() ? scr_part(L, scr_start_) : nullptr;   // (S188) a piece: its cutscene's door
    const int di = scr_entry(L, doors, pt ? pt->at : scr_start_, ds);
    auto name = [&](int i) {   // "ST103"; a second door of that room "ST101 (2)"
        int n = 0, k = 0;
        for (int q = 0; q < (int)doors.size(); q++)
            if (doors[q].stem == doors[i].stem) {
                n++;
                if (q <= i) k++;
            }
        return n > 1 ? strfmt("%s (%d)", doors[i].stem.c_str(), k) : doors[i].stem;
    };
    ImGui::TextColored(kDim, "Comes in from");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::max(90.0f, std::min(170.0f, ImGui::GetContentRegionAvail().x)));
    const std::string prev = di < 0 ? std::string("none") : (pick == -2 ? "auto: " : "") + name(di);
    if (ImGui::BeginCombo("###dsfrom", prev.c_str())) {
        if (ImGui::Selectable(strfmt("auto%s###dsfa", pick == -2 && di >= 0 ? (": " + name(di)).c_str() : "").c_str(), pick == -2)) scr_from_.clear();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The room the run checks she came from, else the first open door");
        for (int i = 0; i < (int)doors.size(); i++) {
            if (ImGui::Selectable(strfmt("%s%s###dsf%d", name(i).c_str(), doors[i].locked ? " (locked)" : "", i).c_str(), pick == i))
                scr_from_ = door_key(doors[i]);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Its door puts her at %d %d %d, facing %d", doors[i].x, doors[i].y, doors[i].z, doors[i].rot * 360 / 4096);
        }
        if (ImGui::Selectable("none###dsfn", pick == -1)) scr_from_ = "-";
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("No door: she stands at the room's zero, the scripts see no room (as before)");
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Where Regina comes in for the runs of this room: she stands where that door puts her,\n"
                          "the scripts see the room she came from (some play their cutscene by it),\n"
                          "and the run starts in the room's camera that holds her there");
}

// 23.12.2026 (S188, the player in ST404: "Regina falls and clings to the edge, and then climbs out. Or falls for good"): a run that
// counts the player's button presses (0x47; she hangs over an edge, a dinosaur holds her) has two ends - the one it plays
void App::scr_mash_ui(Loaded& L) {
    if (!scr_.tl || !scr_.tl->mash) return;
    ImGui::TextColored(kDim, "Ending");
    for (int v : {1, 0}) {
        ImGui::SameLine();
        const bool here = scr_.tl->opt.mash == (v == 1);
        if (here) push_on_color();
        const bool hit = ImGui::SmallButton(v ? "She makes it###dsend1" : "She fails###dsend0");
        if (here) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\nThe game counts the player's button presses there: the scene has two ends. In this run only",
                              v ? "The buttons are pressed in time" : "No button is pressed");
        if (hit && !here) {
            scr_mash_ = v;
            scr_mash_f_ = L.c.file;
            scr_mash_sub_ = scr_start_;
            scr_play_ = false;
        }
    }
}

// 13.12.2026 (S125): the shot at the playhead - its name, its cut shape, the run's stops on the game (Go on) and its details; the
// Script page's (page: the event's ticks) - and the polygons picked in the camera's view on the left, hidden or one-sided in the
// shot (S186: Edit Mesh has them in its Marks, Where: This shot)
void App::scr_shot_ui(Loaded& L, bool page) {
    if (!scr_.tl) return;
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const RoomTimeline& tl = *scr_.tl;
    const ImGuiStyle& sty = ImGui::GetStyle();
    const float row_r = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    scr_entry_ui(L);   // (S143) where Regina comes in
    scr_mash_ui(L);    // (S188) which end of a scene that counts button presses
    // ---- 13.11.2026 (S54, Go on): the run stands where every task waits on the game (a code panel, a choice) - the player lets
    // the game's code set a flag they stand on at the tick after the end: the run goes on from there
    if (!tl.go_flags.empty() && tl.end_why.rfind("every task waits on the game", 0) == 0) {
        std::vector<int> fl;   // the flags - those of the task that runs what was picked first
        for (int pass = 0; pass < 2; pass++)
            for (const auto& g : tl.go_flags)
                if ((g.first == tl.sub_task) == (pass == 0) && std::find(fl.begin(), fl.end(), g.second) == fl.end()) fl.push_back(g.second);
        ImGui::TextColored(kWarn, "Stops at tick %d", tl.end);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tl.end_why.c_str());
        for (size_t i = 0; i < fl.size() && i < 6; i++) {
            const std::string lab = strfmt("Go on: flag %d/%d###dsgo%d", fl[i] / 1000, fl[i] % 1000, (int)i);
            const float bw = ImGui::CalcTextSize(lab.c_str(), nullptr, true).x + sty.FramePadding.x * 2;
            if (ImGui::GetItemRectMax().x + sty.ItemSpacing.x + bw <= row_r) ImGui::SameLine();
            if (ImGui::SmallButton(lab.c_str())) {
                scr_raise_[fl[i]] = tl.end + 1;
                scr_play_ = true;
                scr_play_to_ = -1;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The game's code sets flag %d/%d at tick %d, as when the player acts there (a code panel, a choice),\n"
                                  "and the run goes on from there",
                                  fl[i] / 1000, fl[i] % 1000, tl.end + 1);
        }
    }
    if (!scr_raise_.empty()) {
        ImGui::TextColored(kDim, "Set by the game:");
        int drop = -1;
        for (const auto& kv : scr_raise_) {
            ImGui::SameLine();
            if (ImGui::SmallButton(strfmt("%d/%d at %d  x###dsgx%d", kv.first / 1000, kv.first % 1000, kv.second, kv.first).c_str())) drop = kv.first;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Not set by the game any more: the run stops where it waited on it");
        }
        if (drop >= 0) scr_raise_.erase(drop);
    }
    const VmScene* sc = scr_tl_scene();
    if (page && sc && (sc->to < stl_.from || sc->from > stl_.to)) sc = nullptr;
    if (!sc) ImGui::TextColored(kDim, "%s", page ? "No cutscene in this event: the shots of its ticks" : "No cutscene in this run: the shots of the whole run");
    // ---- the shot at the tick, its cut shape
    const int s = scr_shot_of(scr_tick_);
    if (s >= 0) {
        const ScrRun::Shot& x = scr_.shots[s];
        ImGui::TextColored(kGold, "%s", scr_shot_label(L, s).c_str());
        ImGui::SameLine();
        ImGui::TextColored(kDim, "ticks %d-%d%s", x.from, x.to, x.scripted ? "" : ", the room's camera");
        if (!x.fly.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kCyan, "flies");
            if (ImGui::IsItemHovered()) {
                std::string tip = "Its camera moves: ticks";
                for (const auto& f : x.fly) tip += strfmt(" %d-%d", f.first, f.second);
                ImGui::SetTooltip("%s", tip.c_str());
            }
        }
        if (x.tick_guess || x.path_guess) {
            ImGui::SameLine();
            ImGui::TextColored(kWarn, "~");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s%s%s", x.tick_guess ? "It begins after a wait of the game's own code (the studio let it go)" : "",
                                  x.tick_guess && x.path_guess ? "\n" : "", x.path_guess ? "Its camera's path is the studio's guess" : "");
        }
    }
    const ShapeRef sr = shape_ref(L);
    if (sr.kind) shape_ui(E, D, sr);
    else if (s >= 0 && !scr_.shots[s].scripted) ImGui::TextColored(kDim, "The cut shape of a room's camera - in Original");
    // ---- the picked polygons in this shot, or from this tick (a group - a row of the timeline)
    if (page && sc) {
        if (disp_sel_.empty())
            ImGui::TextColored(kDim, "%s", "Pick polygons in the camera's view (left): Hide or One-sided in the shot");
        else if (scr_shot_now() < 0) ImGui::TextColored(kDim, "%d picked: the playhead is out of the cutscene", (int)disp_sel_.size());
        else {
            bool hid = false, one = false;
            int others = 0;
            scr_shot_has(D, hid, one, others);
            const std::string span = disp_where_tick_ ? strfmt("from tick %d to its next change", scr_tick_) : std::string("while this shot runs");
            auto lit = [](const char* label, bool on) {
                if (on) push_on_color();
                const bool r = ImGui::Button(label);
                if (on) ImGui::PopStyleColor();
                return r;
            };
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kDim, "%d picked:", (int)disp_sel_.size());
            ImGui::SameLine();
            if (lit("Hide###dgsh", hid)) scr_shot_act(E, 0, -1, disp_where_tick_);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %s (a row of the timeline)%s", hid ? "Hidden here. Click - drawn" : "Not drawn", span.c_str(), others ? "\nAnother row of the timeline hides some of them here" : "");
            ImGui::SameLine();
            if (lit("One-sided###dgso", one)) scr_shot_act(E, 1, -1, disp_where_tick_);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s %s", one ? "One-sided here. Click - as the room has it" : "Only their front is drawn, whatever makes them two-sided (a mark, their texture, see-through),", span.c_str());
            ImGui::SameLine();
            if (ImGui::Button("Clear###dgsc")) scr_shot_act(E, 2, 0, disp_where_tick_);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("As the room has them %s", span.c_str());
            ImGui::SameLine();
            checkbox("from this tick on###dgst", &disp_where_tick_);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "On: from the playhead's tick to the next change of it; off: the whole shot");
        }
    }
    // ---- the rest, folded
    if (ImGui::TreeNodeEx("Script details###dsdet", ImGuiTreeNodeFlags_SpanAvailWidth)) {
        // 13.11.2026 (S54): no Script's set any more - Page through draws only what the game draws at the tick; what the script
        // hides there is in Other pieces (the header's Not in the set), Always or Force of its piece puts it back.
        // 03.12.2026 (S102): Always holds a piece of the room the game's model holds whatever hides it at the tick (a camera's
        // shot, an event, a cutscene; disp_refresh, scr_holds); a piece the game changes, or one the game's model does not have
        // at the tick (room_vm.cpp: the run follows it tick by tick as the game builds the room at the tick's flags), the script
        // decides, Force draws it.
        // Before: S55 - only what a camera's shot hides, S56 - nor another version of a piece drawn (scr_alt_out)
        ImGui::TextColored(kDim, "wait");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::max(40.0f, std::min(80.0f, ImGui::GetContentRegionAvail().x)));
        int w = scr_ext_;
        if (ImGui::InputInt("###dsext", &w, 0, 0)) scr_ext_ = std::clamp(w, 1, 3600);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Ticks a wait of the game's own code stands: an enemy's signal, a voice or a message ending,\n"
                              "an actor arriving - the studio cannot run them. What follows such a wait is marked ~");
        if (!tl.problems.empty() &&
            ImGui::TreeNodeEx(strfmt("What the run met (%d)###dsprob", (int)tl.problems.size()).c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (const std::string& p : tl.problems) ImGui::TextColored(kWarn, "%s", p.c_str());
            ImGui::TreePop();
        }
        ImGui::TextColored(kDim, "Ran %d ticks in %.0f ms: %s", tl.end, scr_.ms, tl.end_why.c_str());
        if (!scr_gone_.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kCyan, "  taken away %d", (int)scr_gone_.size());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Triangles the last change took away or moved: outlined cyan where they stood");
        }
        ImGui::TreePop();
    }
}

// 13.12.2026 (S125, the player: "in the Script mode these two screens do not come on - on the left the view from the camera, on
// the right the editor's view... for that you added Play in Edit Mesh, and it is not needed"): the Script page's Timeline on - the
// run pages through there as Edit Mesh's did: the room as the game has it at the tick (disp_refresh), the game's camera on the left
// (scr_scene_view), the Script's marks over it on the right; the Timeline off, the text, an event the run never starts - the page's
// own room again
// 13.12.2026 (S125, checks) --scn-probe-marks 1|2: on the Script page, paging - the playhead at the first cutscene of the event,
// Marks for it on (as its box does), Edit Mesh of the room; 2 - back to the Script page, then Trigs. <shot>.marks.txt - the steps
void App::scn_marks_probe(Loaded& L) {
    static int step = 0, at = 0;
    static std::string rep;
    if (step < 0 || !L.c.is_room || shot_path.empty()) return;
    auto done = [&] {
        write_text(u8path(shot_path + ".marks.txt"), rep);
        step = -1;
    };
    auto state = [&](const char* what) {
        const bool ok = scr_.tl && scr_scene_ >= 0 && scr_scene_ < (int)scr_.tl->scenes.size();
        const bool for_scene = scr_scene_marks_ && scr_on_ && ok;   // as Edit Mesh's Marks has it (ui_rooms.cpp)
        rep += strfmt("%s: page %s, paging %d, page through %d, marks for %d, scene %s, tick %d, Marks the scene's %d, play %d, "
                      "views %d, timeline %d\n", what,
                      sel_.k == K_SCRIPT ? "Script" : sel_.k == K_DISPLAY ? "Edit Mesh" : sel_.k == K_TRIGS ? "Trigs" : "other",
                      scn_paged_ ? 1 : 0, scr_on_ ? 1 : 0, scr_scene_marks_ ? 1 : 0, ok ? scr_.tl->scenes[scr_scene_].id.c_str() : "-",
                      scr_tick_, for_scene ? 1 : 0, scr_play_ ? 1 : 0, pane_shown_ ? 1 : 0, stl_dock_last_ ? 1 : 0);
        const json &D = L.ed.disp, &S = L.ed.disp_saved;   // the bake's own: changed by the steps?
        std::string dk;
        if (D.is_object() && S.is_object()) {
            for (auto it = D.begin(); it != D.end(); ++it)
                if (!S.contains(it.key()) || S[it.key()] != it.value()) {
                    dk += " " + it.key();
                    const json& a = S.contains(it.key()) ? S[it.key()] : json();
                    const json& b = it.value();
                    if (a.is_array() && b.is_array() && a.size() == b.size()) {   // which entry, which of its keys
                        for (size_t i = 0; i < a.size(); i++)
                            if (a[i] != b[i] && a[i].is_object() && b[i].is_object()) {
                                dk += strfmt(" [%d]", (int)i);
                                for (auto k = b[i].begin(); k != b[i].end(); ++k)
                                    if (!a[i].contains(k.key())) dk += " +" + k.key() + "=" + k.value().dump().substr(0, 60);
                                    else if (a[i][k.key()] != k.value()) dk += " ~" + k.key();
                                for (auto k = a[i].begin(); k != a[i].end(); ++k)
                                    if (!b[i].contains(k.key())) dk += " -" + k.key();
                            }
                    } else
                        dk += " (" + a.dump().substr(0, 160) + " -> " + b.dump().substr(0, 160) + ")";
                }
            for (auto it = S.begin(); it != S.end(); ++it)
                if (!D.contains(it.key())) dk += " -" + it.key();
        } else if (D != S)
            dk = " (not objects)";
        rep += "  the bake " + std::string(D == S ? "as saved" : "changed:") + dk + "\n";
    };
    if (step == 0) {
        if (frame_no < 40 || sel_.k != K_SCRIPT || !scn_paged_ || !scr_on_ || !scr_.tl) {
            if (frame_no > 600) {
                rep += "the Script page never paged through: BAD\n";
                done();
            }
            return;
        }
        state("start");
        rep += strfmt("event %d: ticks %d - %d\n", L.ed.scn_ev, stl_.from, stl_.to);
        int k = -1;
        for (int i = 0; i < (int)scr_.tl->scenes.size(); i++) {
            const VmScene& x = scr_.tl->scenes[(size_t)i];
            rep += strfmt("cutscene %s: ticks %d - %d\n", x.id.c_str(), x.from, x.to);
            if (k < 0 && x.to >= stl_.from && x.from <= stl_.to) k = i;
        }
        if (k < 0) {
            rep += "no cutscene in the event\n";
            done();
            return;
        }
        const VmScene& mid = scr_.tl->scenes[(size_t)k];   // (S125b) its middle: Edit Mesh must keep that tick
        scr_tick_ = std::clamp((mid.from + mid.to) / 2, stl_.from, std::max(stl_.from, stl_.to));
        scr_play_ = false;
        step = 1;
        at = frame_no;
        return;
    }
    if (step == 1 && frame_no >= at + 8) {
        state("the playhead at it");
        select(Sel{sel_.f, K_DISPLAY, -1, -1});   // (S125b) Edit Mesh goes on at the tick (Marks for off)
        step = 2;
        at = frame_no;
        return;
    }
    if (step == 2 && frame_no >= at + 30) {
        state("Edit Mesh");
        scr_scene_marks_ = true;   // as its box does (Marks for <it>, the shot's panel): the scene under the playhead
        step = 5;
        at = frame_no;
        return;
    }
    if (step == 5 && frame_no >= at + 10) {
        state("Edit Mesh, Marks for on");
        if (scn_probe_marks_ < 2) {
            done();
            return;
        }
        select(Sel{sel_.f, K_SCRIPT, -1, -1});
        step = 3;
        at = frame_no;
        return;
    }
    if (step == 3 && frame_no >= at + 20) {
        state("back on the Script page");
        select(Sel{sel_.f, K_TRIGS, -1, -1});
        step = 4;
        at = frame_no;
        return;
    }
    if (step == 4 && frame_no >= at + 10) {
        state("Trigs");
        done();
    }
}

bool App::scn_page_run(Loaded& L) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const bool on = stl_on_ && !E.scn_text && scenario_sync(L) && E.scn_err.empty() && scn_tl_fresh(L) && scr_.tl && stl_.began;
    if (!on) {
        if (scn_paged_) {
            scn_paged_ = false;
            scr_on_ = false;
            scr_play_ = false;
            room_mesh(L, true);
            scenario_refresh(L);
        }
        return false;
    }
    if (!scn_paged_) {   // in: no camera of Original through the view, no walk of hers - the run has its Regina
        if (stl_cam_) stl_camera(false);
        view_cam_ = -1;
        view_regina_ = false;
        view_walk_ = false;
        disp_key_.clear();
    }
    scn_paged_ = true;
    scr_on_ = true;
    // the cutscene its shots and groups are of: the one at the playhead, else the first in the event's ticks
    int want = -1;
    const std::vector<VmScene>& S = scr_.tl->scenes;
    for (int i = 0; i < (int)S.size() && want < 0; i++)
        if (scr_tick_ >= S[i].from && scr_tick_ <= S[i].to) want = i;
    for (int i = 0; i < (int)S.size() && want < 0; i++)
        if (S[i].to >= stl_.from && S[i].from <= stl_.to) want = i;
    if (want != scr_scene_) {
        scr_scene_ = want;
        scr_grp_ = -1;
    }
    disp_open(L);
    disp_cut_live(L);
    if (disp_view_key(L) != disp_key_ || pick_gen_ != disp_pick_gen_) disp_refresh(L, true);
    return true;
}

float g_scene_img[4] = {-1, -1, 0, 0};   // --scr-probe: where the scene's view's picture is and its size (its mouse); (S98) --camsplit-probe too
static float g_scene_gc[2] = {-1, -1};          // --scr-probe: the middle of Game camera while it is shown

// 09.11.2026 (S30, player: "I need to set this view not 4:3 but 16:9, 32:9 and so on"): the shapes of the game camera's view - the
// game's Screen shape list; a wider one shows more at the sides at the same height of view, as the game's hor+ (the camera's
// vertical field stays, the picture's width gives the rest); Auto - the view's own shape, not narrower than 4:3 (the game's Auto:
// its window's). Kept in the studio's settings (ui.scene_view.shape: the index, none - 4:3)
static const struct { const char* name; float a; } kSceneShapes[] = {
    {"4:3", 4.0f / 3.0f}, {"3:2", 3.0f / 2.0f}, {"16:10", 16.0f / 10.0f}, {"16:9", 16.0f / 9.0f}, {"21:9", 64.0f / 27.0f},
    {"43:18", 43.0f / 18.0f}, {"12:5", 12.0f / 5.0f}, {"32:9", 32.0f / 9.0f}, {"Auto", 0.0f}};
static const int kSceneShapeN = (int)(sizeof(kSceneShapes) / sizeof(kSceneShapes[0]));

int App::scene_shape() const {
    if (!set_.ui.is_object() || !set_.ui.contains("scene_view") || !set_.ui.at("scene_view").is_object()) return 0;
    const json& g = set_.ui.at("scene_view");
    const int k = g.contains("shape") && g.at("shape").is_number() ? g.at("shape").get<int>() : 0;
    return k >= 0 && k < kSceneShapeN ? k : 0;
}

void App::scene_shape_put(int k) {
    if (!set_.ui.is_object()) set_.ui = json::object();
    if (!set_.ui.contains("scene_view") || !set_.ui["scene_view"].is_object()) set_.ui["scene_view"] = json::object();
    if (k > 0 && k < kSceneShapeN) set_.ui["scene_view"]["shape"] = k;
    else set_.ui["scene_view"].erase("shape");
    save_settings();
}

const char* App::scene_shape_name(int k) const { return k >= 0 && k < kSceneShapeN ? kSceneShapes[k].name : "?"; }

float App::scene_shape_aspect(int k, float w, float h) const {   // the picture's width over its height in a view of w x h
    const float a = k >= 0 && k < kSceneShapeN ? kSceneShapes[k].a : 4.0f / 3.0f;
    return a > 0 ? a : std::max(4.0f / 3.0f, w / std::max(1.0f, h));
}

// 02.12.2026 (S97): the run's camera at a state when it is a moving camera of the room (not the script's): as the game runs it,
// after Regina where the run has her (else where its view shows her). false: the script's, a fixed one, none - the run's own
bool App::scr_room_cam(Loaded& L, const VmState& st, float e[3], float t[3]) {
    if (st.cam.scripted || st.cam.rec < 0) return false;
    const std::vector<CameraRec> cams = cams_now(L.c);
    if (st.cam.rec >= (int)cams.size()) return false;
    const int k = cam_kind(cams[st.cam.rec].raw);
    if (k == CAMK_NONE || k == CAMK_FIXED) return false;
    float E[3], T[3];
    if (!room_cam_at(L.c, st.cam.rec, st.act[10].live ? st.act[10].pos : nullptr, E, T)) return false;
    memcpy(e, E, sizeof E);
    memcpy(t, T, sizeof T);
    return true;
}

// 02.12.2026 (S98, the player: "I would like to pick the camera, and on the left the view from the camera, and on the right the
// studio's view, in which I pick the polygons"): out of Page through - the camera Edit Mesh's Original looks through (pane_cam_, as
// its cut has it now: a moving one after Regina, walked or played), its own shot's h, no bars; one view for both, its shape, Pop
// out, the mouse and the picking as in Page through
bool App::scr_scene_view(Loaded& L, float w, float h) {
    if (w < 60 || h < 60) return false;
    const bool run = scr_on_;
    if (run && (!scr_.tl || scr_.f != L.c.file)) return false;
    if (!run && !(cam_pane_ && view_cam_ >= 0 && pane_cam_ok_)) return false;
    const VmState* st = run ? scr_state(scr_tick_) : nullptr;
    if (run && !st) return false;
    if (!v3d_scene_ok_) {
        v3d_scene_ok_ = v3d_scene_.init();
        if (!v3d_scene_ok_) return false;
        scr_mesh_key_.clear();
    }
    // the camera at the tick: the script's own, else its record's eye and target; 02.12.2026 (S97): a moving camera of the room
    // as the game runs it - after Regina where the run has her (the run has its record's eye and target)
    const std::vector<CameraRec> cams = cams_now(L.c);
    const int rec = run ? st->cam.rec : view_cam_;
    float eye[3], tgt[3];
    bool have = !run;
    if (!run)
        for (int k = 0; k < 3; k++) {
            eye[k] = pane_cam_[k];
            tgt[k] = pane_cam_[3 + k];
        }
    if (run) have = scr_room_cam(L, *st, eye, tgt);
    if (!have)
        for (int k = 0; k < 3; k++) {
            eye[k] = st->cam.eye[k];
            tgt[k] = st->cam.target[k];
            have = have || eye[k] != tgt[k];
        }
    if (!have && rec >= 0 && rec < (int)cams.size()) {
        const uint8_t* p = cams[rec].raw;
        for (int k = 0; k < 3; k++) {
            eye[k] = (float)s16(p + 52 + 2 * k);
            tgt[k] = (float)s16(p + 44 + 2 * k);
            have = have || eye[k] != tgt[k];
        }
    }
    const int hh = run && st->cam.h > 0 ? st->cam.h : rec >= 0 ? exp_h(disp_.ex, disp_rec_of(L, rec)) : 320;
    // the mesh: what the free view draws
    static std::vector<float> lines_set;   // 07.11.2026: the cut shape's lines in it (a new mesh - again)
    // 12.11.2026 (S48, the player: "why in the scenes of Display, while they play, are the textures wrong at times... here, say, in
    // place of the mesh fence something unclear"): the view keeps its decoded pages by page and palette from mesh to mesh (set_mesh
    // keep_view), and another room has other pictures on the same page and palette - they were of the room whose scene it showed
    // first. Of another disc, room or kinds of other rooms put into its video memory (fk_prepare) they go, as the free view's go
    // (build_selection, room_view_tris), and the mesh is put again on pages of this room (the camera stays; the figure - again
    // by fig_commit_to)
    const std::string pages_of = strfmt("%s|%s|%p|", set_.image.c_str(), L.c.file->stem.c_str(), (const void*)L.c.file) + L.fk_sig;
    bool pages_new = false;
    if (pages_of != scr_pages_of_ && !scr_pages_keep_) {
        v3d_scene_.forget_pages();
        scr_pages_of_ = pages_of;
        pages_new = true;
    }
    if (pages_new || scr_mesh_key_ != disp_key_) {   // 06.11.2026: the free view's mesh itself (the marks' moves, backs, what it only finds)
        v3d_scene_.set_mesh(disp_mesh_sm_.empty() ? disp_mesh_ : disp_mesh_sm_, room_vram(L), !scr_mesh_key_.empty(), &disp_mesh_fx_);   // (S113) smoothed
        scr_mesh_key_ = disp_key_;
        disp_okey_.clear();   // the outlines again, for this view too
        v3d_scene_.set_lines(disp_scene_lines_);
        lines_set = disp_scene_lines_;
    } else if (lines_set != disp_scene_lines_) {
        v3d_scene_.set_lines(disp_scene_lines_);
        lines_set = disp_scene_lines_;
    }
    v3d_scene_.textured = v3d_.textured;
    v3d_scene_.vcolors = v3d_.vcolors;
    v3d_scene_.wire = v3d_.wire;
    v3d_scene_.lit = v3d_.lit;
    v3d_scene_.cull = v3d_.cull;
    v3d_scene_.look_mode = v3d_.look_mode;   // 10.11.2026 (S37k): the room's look of the studio's view
    // 09.11.2026 (S36): a camera of the game - the console's culling (twosided.h). 20.11.2026 (S77, the player: "in the cutscene
    // these polygons are already as if one-sided, seen from the camera, and in the editor and in the game they are two-sided"): only
    // in Original - the game draws a scene in Modern with the backs of play since 17.11 (DC_SCENE_CULL_AS_PLAY); as the free view.
    // 06.12.2026 (S106, the player: "in all the cutscenes one-sidedness to all the textures... and when the game is in the original
    // mode, switch all the textures to one-sided... in Modern nothing to touch, in play I mean"): the game since 06.12
    // (DC_CUT_ORIG_ONESIDED) - all of Original one-sided, a baked room at a tick of play too (S103's backs of Modern there gone), and
    // a cutscene with the bars in Modern too (the letterbox at the tick, flag 2/2: the game's GS+115 1 or 2); only the Studio's marks
    // keep a back there (the cutscene's sides, In camera N, Two-sided, the room's two-sided textures); Modern without the bars as before
    v3d_scene_.gamecam_cull = view_cam_ >= 0 || (run && st->letterbox) || ts_probe_off_;
    v3d_scene_.front_cw = v3d_.front_cw;
    v3d_scene_.grid = false;
    v3d_scene_.skeleton = false;
    v3d_scene_.fig_ghost = false;   // 11.11.2026 (S38e): the actors as the game shows them - none through the room
    // 07.11.2026 (player: "why the hell can't I turn it with the mouse in the viewport... let me turn the scene in the viewport"):
    // turned by the mouse it leaves the game's camera until O or Game camera (another room - the camera again)
    static std::string free_st;
    static int free_of = -2;   // 02.12.2026 (S98, the review): Page through on or off, the camera picked (walked into) - its camera again
    if (free_of != (run ? -1 : view_cam_)) {
        free_of = run ? -1 : view_cam_;
        scene_free_ = false;
    }
    if (!scene_free_) free_st = disp_.st;
    else if (free_st != disp_.st) scene_free_ = false;
    if (have && !scene_free_) v3d_scene_.game_cam(eye, tgt, (float)hh);
    // 03.12.2026 (S103, the review): through the game's camera its near plane - H/2 of the shot, where the game clips every
    // triangle (the part nearer not drawn); turned by the mouse - the studio's own
    v3d_scene_.near_mm = have && !scene_free_ ? 0.5f * (float)hh : 0.0f;
    // the picture: in the shape picked over it (S30; the console's 4:3 at first), as wide as the view or as tall
    const int shape = scene_shape();
    const float A = scene_shape_aspect(shape, w, h);
    float gw = w, gh = h;   // (the nearest pixel; Auto - the view itself)
    if (w / h > A + 1e-4f) gw = std::min(w, std::floor(h * A + 0.5f));
    else if (w / h < A - 1e-4f) gh = std::min(h, std::floor(w / A + 0.5f));
    ImGui::BeginChild("###dscnv", ImVec2(w, h), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    dl->AddRectFilled(c0, ImVec2(c0.x + w, c0.y + h), IM_COL32(8, 9, 11, 255));
    if (!have) {   // (only in Page through: out of it the camera is there)
        ImGui::SetCursorScreenPos(ImVec2(c0.x + 12, c0.y + 12));
        ImGui::TextColored(kDim, "No camera of the game at tick %d", scr_tick_);
        pop_button(kPopScene, c0.x + w - 6 - pop_btn_w(kPopScene), c0.y + 6);   // 06.11.2026: Pop out / Back
        ImGui::EndChild();
        return true;
    }
    v3d_scene_.game_on = run && scene_light(L, v3d_scene_, 1);   // 25.12.2026 (S195): My light here too
    fig_commit_to(v3d_scene_, figs_scene_set_);   // 11.11.2026 (S38e): the actors' models as in the free view (Models)
    scene_lamps_lines(run ? &L : nullptr, v3d_scene_);   // 25.12.2026 (S193): the lamps at the tick
    v3d_scene_.render((int)gw, (int)gh);
    ImGui::SetCursorScreenPos(ImVec2(c0.x + std::floor((w - gw) / 2), c0.y + std::floor((h - gh) / 2)));
    ImGui::Image(ImTextureRef((ImTextureID)(intptr_t)v3d_scene_.texture()), ImVec2(gw, gh), ImVec2(0, 1), ImVec2(1, 0));
    const ImVec2 i0 = ImGui::GetItemRectMin();
    g_scene_img[0] = i0.x;
    g_scene_img[1] = i0.y;
    g_scene_img[2] = gw;
    g_scene_img[3] = gh;
    if (run) scene_lamps_bulbs(L, v3d_scene_, i0.x, i0.y, gw, gh);   // (S193)
    // 06.11.2026: Pop out / Back at the top right of the picture (drawn last; the view takes no clicks on it); 07.11.2026: under
    // it Game camera while the view is turned away from the game's camera (clear of the label at any width)
    const float pbw = pop_btn_w(kPopScene), pfh = ImGui::GetFrameHeight();
    // 09.11.2026 (S30): they and the label above the picture when its shape leaves room in the view (a wide one in sight whole)
    const float up = std::floor((h - gh) / 2) >= pfh + 8 ? pfh + 8 : 0;
    const ImVec2 pb0(i0.x + gw - 6 - pbw, i0.y + 6 - up);
    const char* gc_lab = "Game camera";
    const float gcw = ImGui::CalcTextSize(gc_lab).x + ImGui::GetStyle().FramePadding.x * 2;
    const ImVec2 gc0(i0.x + gw - 6 - gcw, pb0.y + pfh + 4);
    float cw = 0;   // 09.11.2026 (S30): the picture's shape - a list left of Pop out
    for (const auto& q : kSceneShapes) cw = std::max(cw, ImGui::CalcTextSize(q.name).x);
    cw = std::floor(cw + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight());
    const ImVec2 cb0(pb0.x - 4 - cw, pb0.y);
    const bool hov = ImGui::IsItemHovered() && !ImGui::IsMouseHoveringRect(ImVec2(pb0.x - 3, pb0.y - 2), ImVec2(pb0.x + pbw + 3, pb0.y + pfh + 2)) &&
                     !ImGui::IsMouseHoveringRect(ImVec2(cb0.x - 3, cb0.y - 2), ImVec2(cb0.x + cw + 3, cb0.y + pfh + 2)) &&
                     !(scene_free_ && ImGui::IsMouseHoveringRect(ImVec2(gc0.x - 3, gc0.y - 2), ImVec2(gc0.x + gcw + 3, gc0.y + pfh + 2)));
    if (hov && sel_.k == K_DISPLAY) view_hov_ = true;   // (S187) the keys of the panel over this view too: Del did nothing here
    if (run && st->letterbox && !scene_free_) {   // the game's bars: 30 of 240 lines above and below (07.11.2026: not on the view turned away)
        const float b = std::floor(gh * 30.0f / 240.0f);
        dl->AddRectFilled(i0, ImVec2(i0.x + gw, i0.y + b), IM_COL32(0, 0, 0, 255));
        dl->AddRectFilled(ImVec2(i0.x, i0.y + gh - b), ImVec2(i0.x + gw, i0.y + gh), IM_COL32(0, 0, 0, 255));
    }
    // 07.11.2026: the shot at the tick ("Shot 3 of 6", "Camera 2"), the tick; (S98) out of Page through the camera's name
    std::string lab;
    if (run) {
        const int si = scr_shot_of(scr_tick_);
        lab = (si >= 0 ? scr_shot_label(L, si) + "  " : std::string()) + strfmt("tick %d", scr_tick_);
        if (!st->cam.exact || st->estimated) lab += "  ~";
    } else {
        for (const GameCam& g : game_cams(L.c))
            if (lab.empty() && std::find(g.recs.begin(), g.recs.end(), rec) != g.recs.end()) lab = game_cam_name(g, false);
        if (lab.empty()) lab = strfmt("Camera %d", rec >= 0 && rec < (int)cams.size() ? cams[rec].raw[2] : -1);
    }
    const ImVec2 ts = ImGui::CalcTextSize(lab.c_str());
    const float ly = pb0.y + std::floor((pfh - ts.y - 4) / 2);   // (S30) level with Pop out
    const ImVec2 l0(i0.x + 4, ly), l1(i0.x + 12 + ts.x, ly + ts.y + 4);
    dl->AddRectFilled(l0, l1, IM_COL32(10, 11, 14, 190), 3);
    dl->AddText(ImVec2(i0.x + 8, ly + 2), IM_COL32(235, 235, 235, 255), lab.c_str());
    if ((up > 0 ? ImGui::IsWindowHovered() : hov) && ImGui::IsMouseHoveringRect(l0, l1)) {
        if (run)
            ImGui::SetTooltip("The room through the game's camera at the tick: camera %d%s, h %d.\n~ - after a wait of the game's own code, or a camera path the studio guesses",
                              rec >= 0 && rec < (int)cams.size() ? cams[rec].raw[2] : -1, st->cam.scripted ? " by the script" : "", hh);
        else
            ImGui::SetTooltip("The room through the camera Original looks through (h %d): the cut in front of it is its, and Where: Camera N of the Marks.\n"
                              "Pick it in the panel's list. The view on the right is the studio's own: pick the polygons there or here",
                              hh);
    }
    const bool took = disp_viewport(L, hov, i0.x, i0.y, &v3d_scene_);   // picks as the free view
    // 07.11.2026: it turns as the free view - the left button dragged turns it, the right or the middle pans, the wheel comes
    // nearer (a drag begun on this picture); O - the game's camera again
    ImGuiIO& io = ImGui::GetIO();
    auto began_here = [&](int b) {
        const ImVec2 p = io.MouseClickedPos[b];
        return p.x >= i0.x && p.y >= i0.y && p.x < i0.x + gw && p.y < i0.y + gh;
    };
    if (hov && !took) {
        const bool d = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
        if (d && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && began_here(ImGuiMouseButton_Left)) {
            v3d_scene_.orbit(io.MouseDelta.x, io.MouseDelta.y);
            scene_free_ = true;
        }
        if (d && ((ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f) && began_here(ImGuiMouseButton_Right)) ||
                  (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) && began_here(ImGuiMouseButton_Middle)))) {
            v3d_scene_.pan(io.MouseDelta.x, io.MouseDelta.y);
            scene_free_ = true;
        }
        if (io.MouseWheel != 0) {
            v3d_scene_.zoom(io.MouseWheel);
            scene_free_ = true;
        }
        if (!io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) scene_free_ = false;
    }
    g_scene_gc[0] = g_scene_gc[1] = -1;
    if (scene_free_) {
        ImGui::SetCursorScreenPos(gc0);
        g_scene_gc[0] = gc0.x + gcw / 2;
        g_scene_gc[1] = gc0.y + pfh / 2;
        if (ImGui::Button(gc_lab)) scene_free_ = false;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(run ? "Back to the game's camera at this tick (O)" : "Back to the game's camera (O)");
    }
    ImGui::SetCursorScreenPos(cb0);
    ImGui::SetNextItemWidth(cw);
    const bool open = ImGui::BeginCombo("###dshape", kSceneShapes[shape].name, ImGuiComboFlags_HeightLargest);
    const bool chov = !open && ImGui::IsItemHovered();
    if (open) {
        for (int k = 0; k < kSceneShapeN; k++)
            if (ImGui::Selectable(kSceneShapes[k].name, k == shape)) scene_shape_put(k);
        ImGui::EndCombo();
    }
    if (chov) ImGui::SetTooltip("The picture's shape: a wider one shows more at the sides at the same height, as the game does (Auto: this view's own)");
    grip_at_["dshape"] = {cb0.x + cw * 0.5f, cb0.y + pfh * 0.5f};
    scene_pic_[0] = gw;
    scene_pic_[1] = gh;
    scene_pic_[2] = w;
    scene_pic_[3] = h;
    pop_button(kPopScene, pb0.x, pb0.y);
    ImGui::EndChild();
    pane_shown_ = true;   // (S98) the probes pick through it (game_view3d)
    return true;
}

// --scr-probe <txt> (checks; --item display, --scr-sub N): the run, the paging, a tick of a scene with a mark of it, the bake
void App::scr_probe(Loaded& L) {
    scr_probe_n_++;
    RoomEdit& E = L.ed;
    if (scr_probe_n_ == 2) {
        scr_on_ = true;
        scr_start_ = scr_probe_sub_;
        scr_tick_ = 0;
        scr_.sig.clear();
    }
    if (scr_probe_n_ == 4) {
        FILE* f = fopen(scr_probe_.c_str(), "w");
        if (!f) {
            scr_probe_n_ = -1;
            return;
        }
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = scr_fresh(L);
        fprintf(f, "room ST%s start %d ok %d err '%s' ran %.1f ms (fresh %.1f ms)\n", disp_.st.c_str(), scr_start_, (int)ok, scr_.err.c_str(), scr_.ms,
                ms_since(t0));
        if (ok) {
            const RoomTimeline& tl = *scr_.tl;
            int vis = 0, est = 0, nev = 0;
            for (const VmEvent& e : tl.events) {
                if (e.kind == VmEvent::WAIT && e.op == 0x02 && e.text.rfind("wait ", 0) == 0) continue;   // (S22b2) the Timeline's Wait bars
                nev++;
                vis += e.visible ? 1 : 0;
                est += e.estimated ? 1 : 0;
            }
            fprintf(f, "end %d (%s), events %d (visible %d, estimated %d), changes %d, scenes %d, named %d, problems %d, scene subs %d\n", tl.end,
                    tl.end_why.c_str(), nev, vis, est, (int)tl.changes.size(), (int)tl.scenes.size(), (int)tl.named.size(),
                    (int)tl.problems.size(), (int)scr_.scene_subs.size());
            for (const VmScene& s : tl.scenes)
                fprintf(f, "scene %s task %d sub %d at %llX ticks %d-%d %s\n", s.id.c_str(), s.task, s.sub, (unsigned long long)(s.at < 0 ? 0 : s.at), s.from,
                        s.to, s.why.c_str());
            for (size_t i = 0; i < tl.problems.size() && i < 12; i++) fprintf(f, "met %s\n", tl.problems[i].c_str());
            double sum = 0, mx = 0;
            int n = 0, tris = 0;
            for (int t : tl.changes) {
                if (n >= 400) break;
                const auto t1 = std::chrono::steady_clock::now();
                std::vector<int> src;
                tris = (int)room_tris_vm(L.c, tl, tl.at(t), &src).size();
                const double ms = ms_since(t1);
                sum += ms;
                mx = std::max(mx, ms);
                n++;
            }
            std::string busy;
            for (const std::string& b : scr_.busy) busy += (busy.empty() ? " " : ", ") + b;
            int major = 0;
            for (char m : scr_.major) major += m ? 1 : 0;
            fprintf(f, "changes worth stepping to %d, events worth it %d, over and over:%s\n", (int)scr_.big.size(), major,
                    busy.empty() ? " none" : busy.c_str());
            {   // what the events worth it are: the most of a kind (the text without its numbers)
                std::map<std::string, int> kinds;
                for (size_t i = 0; i < tl.events.size() && i < scr_.major.size(); i++) {
                    if (!scr_.major[i]) continue;
                    std::string w;
                    for (char ch : tl.events[i].text)
                        if (!isdigit((unsigned char)ch)) w += ch;
                    kinds[strfmt("%d ", (int)tl.events[i].kind) + w.substr(0, 48)]++;
                }
                std::vector<std::pair<int, std::string>> top;
                for (auto& kv : kinds) top.push_back({kv.second, kv.first});
                std::sort(top.rbegin(), top.rend());
                for (size_t i = 0; i < top.size() && i < 10; i++) fprintf(f, "  worth %5d x %s\n", top[i].first, top[i].second.c_str());
            }
            fprintf(f, "paging %d changes: the state and the room %.2f ms on average, %.2f at most (the last %d tris)\n", n, n ? sum / n : 0.0, mx, tris);
            if (!tl.scenes.empty()) {
                scr_scene_ = 0;
                scr_tick_ = std::min(tl.scenes[0].to, tl.scenes[0].from + 15);
            } else if (!scr_.big.empty())
                scr_tick_ = scr_.big[scr_.big.size() / 2];
            fprintf(f, "look at tick %d scene %d\n", scr_tick_, scr_scene_);
            if (!tl.go_flags.empty()) {   // 13.11.2026 (S54)
                std::string g;
                for (const auto& x : tl.go_flags) g += strfmt(" %d/%d (task %d)", x.second / 1000, x.second % 1000, x.first);
                fprintf(f, "go on - the game sets:%s\n", g.c_str());
            }
            if (scr_probe_go_ >= 0 && scr_probe_go_ < (int)tl.go_flags.size()) {   // --scr-go K: that flag set past the end
                const int fl = tl.go_flags[(size_t)scr_probe_go_].second;
                scr_raise_[fl] = tl.end + 1;
                fprintf(f, "go on: flag %d/%d set at tick %d\n", fl / 1000, fl % 1000, tl.end + 1);
            }
        }
        fclose(f);
    }
    if (scr_probe_n_ == 6 && scr_fresh(L)) {   // 13.11.2026 (S54): the run after Go on; --scr-tick N - the look at that tick
        if (FILE* f = fopen(scr_probe_.c_str(), "a")) {
            if (!scr_raise_.empty()) fprintf(f, "the run again: end %d (%s)\n", scr_.tl->end, scr_.tl->end_why.c_str());
            if (scr_probe_tick_ >= 0) {
                scr_tick_ = std::clamp(scr_probe_tick_, 0, scr_.tl->end);
                fprintf(f, "look at tick %d (--scr-tick)\n", scr_tick_);
            }
            fclose(f);
        }
    }
    if (scr_probe_n_ == 8 && scr_scene_ >= 0 && scr_.tl) {   // a mark of the scene: the first polygon of a piece it shows
        const VmState* st = scr_state(scr_tick_);
        for (const VmSection& s : st->sec) {
            if (!s.alive || !s.shown || !s.gp) continue;
            const BakeGroup* g = nullptr;
            for (const BakeGroup& b : disp_.groups)
                if (b.gp == s.gp) g = &b;
            if (!g || (!g->nt && !g->nq)) continue;
            json mk = poly_json(PolyKey{g->gp, g->nq ? 'q' : 't', 0});
            mk["mark"] = "hide";
            if (json* e = scr_scene_entry(E.disp, true)) (*e)["marks"].push_back(mk);
            scr_scene_marks_ = true;
            break;
        }
    }
    if (scr_probe_n_ == 14) {
        FILE* f = fopen(scr_probe_.c_str(), "a");
        if (f) {
            const VmState* st = scr_state(scr_tick_);
            int shown = 0;
            if (st)
                for (const VmSection& s : st->sec) shown += s.alive && s.shown ? 1 : 0;
            fprintf(f, "view tick %d: room %d tris, drawn %d, hidden %d, taken away %d; sections shown %d; key fresh %d\n", scr_tick_, (int)disp_all_.size(),
                    (int)disp_vis_.size(), (int)disp_hidden_.size(), (int)scr_gone_.size(), shown, (int)(disp_key_ == disp_view_key(L)));
            if (st)
                fprintf(f, "camera rec %d scripted %d mode %d eye %.0f %.0f %.0f target %.0f %.0f %.0f h %d exact %d cut %d; letterbox %d handsoff %d estimated %d\n",
                        st->cam.rec, (int)st->cam.scripted, st->cam.mode, st->cam.eye[0], st->cam.eye[1], st->cam.eye[2], st->cam.target[0], st->cam.target[1],
                        st->cam.target[2], st->cam.h, (int)st->cam.exact, (int)st->cam.cut, (int)st->letterbox, (int)st->handsoff, (int)st->estimated);
            fprintf(f, "scene view %s, mesh %s, its outlines %d, the free view's %d\n", v3d_scene_ok_ ? "made" : "none",
                    scr_mesh_key_ == disp_key_ ? "fresh" : "stale", v3d_scene_ok_ ? v3d_scene_.outlines() : -1, v3d_.outlines());
            if (const json* e = scr_scene_entry(E.disp, false)) {
                fprintf(f, "scene entry %s\n", e->dump().c_str());
                int hid = 0;
                PolyKey k;
                if (e->contains("marks") && (*e)["marks"].is_array() && !(*e)["marks"].empty() && poly_from((*e)["marks"][0], k))
                    for (int i : disp_hidden_) hid += i >= 0 && i < (int)disp_all_keys_.size() && disp_all_keys_[i] == k ? 1 : 0;
                fprintf(f, "the scene's mark hides it in the view: %d triangles\n", hid);
            }
            std::string err;
            const bool ok = disp_save_room(L, err, u8path(scr_probe_ + ".bake.json"));
            fprintf(f, "bake %s %s\n", ok ? "ok" : "FAILED", err.c_str());
            // 13.11.2026 (S54, the player: "random geometry, other textures in Page through"): the page's room against the room
            // Display draws without it - the groups that differ (triangles, the middle and size of their box, pages); the cameras
            {
                const MeshPart* mp = nullptr;
                for (auto& m : L.c.meshes)
                    if (m.kind == "room" && m.block >= 0) {
                        mp = &m;
                        break;
                    }
                struct Gs {
                    int n = 0, lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
                    std::set<uint32_t> pg;
                };
                std::map<int, Gs> a, b;
                auto add = [](std::map<int, Gs>& m, const MTri& t) {
                    Gs& g = m[t.group];
                    g.n++;
                    for (const MVert& v : t.v) {
                        const int c[3] = {v.x, v.y, v.z};
                        for (int j = 0; j < 3; j++) {
                            g.lo[j] = std::min(g.lo[j], c[j]);
                            g.hi[j] = std::max(g.hi[j], c[j]);
                        }
                    }
                    g.pg.insert((uint32_t)t.tpage << 16 | t.clut);
                };
                const size_t shown = disp_all_.size() - std::min(disp_all_.size(), (size_t)std::max(0, scr_hid_n_));
                for (size_t i = 0; i < shown; i++) add(a, disp_all_[i]);
                std::vector<uint8_t> dyn;
                std::vector<MTri> bt = room_body_tris(L, true, &dyn);
                polys_apply(E.polys, bt, bt.size());
                for (const MTri& t : bt) add(b, t);
                std::set<int> gs;
                for (auto& kv : a) gs.insert(kv.first);
                for (auto& kv : b) gs.insert(kv.first);
                int nd = 0;
                for (int g : gs) {
                    const Gs ga = a.count(g) ? a[g] : Gs(), gb = b.count(g) ? b[g] : Gs();
                    float d = 0;
                    for (int j = 0; j < 3 && ga.n && gb.n; j++) d = std::max(d, fabsf((ga.lo[j] + ga.hi[j]) * 0.5f - (gb.lo[j] + gb.hi[j]) * 0.5f));
                    if (ga.n == gb.n && d < 30 && ga.pg == gb.pg) continue;
                    if (++nd > 48) continue;
                    const uint32_t gp = mp && g < (int)mp->hdrs.size() ? (mp->block_dest + mp->hdrs[g]) & 0x1FFFFFu : 0;
                    auto box = [](const Gs& s) {
                        if (!s.n) return std::string("-");
                        return strfmt("at %d %d %d size %d %d %d pages %d", (s.lo[0] + s.hi[0]) / 2, (s.lo[1] + s.hi[1]) / 2, (s.lo[2] + s.hi[2]) / 2,
                                      s.hi[0] - s.lo[0], s.hi[1] - s.lo[1], s.hi[2] - s.lo[2], (int)s.pg.size());
                    };
                    fprintf(f, "differs g %d gp %06X: page %d %s | display %d %s%s\n", g, gp, ga.n, box(ga).c_str(), gb.n, box(gb).c_str(),
                            ga.n && gb.n && ga.pg != gb.pg ? " | other pages" : "");
                }
                fprintf(f, "groups compared %d, differ %d (page shown %d tris, display %d)\n", (int)gs.size(), nd, (int)shown, (int)bt.size());
                const std::vector<CameraRec> cams = cams_now(L.c);
                for (size_t k = 0; k < cams.size(); k++) {
                    const uint8_t* p = cams[k].raw;
                    fprintf(f, "cam %d: id %d eye %d %d %d target %d %d %d%s\n", (int)k, p[2], s16(p + 52), s16(p + 54), s16(p + 56), s16(p + 44),
                            s16(p + 46), s16(p + 48), (int)k == disp_shot_ ? "  (Display's shot)" : "");
                }
            }
            fclose(f);
        }
        if (scr_probe_still_) {   // (S54) the shot at the game's camera: no mouse checks
            scr_probe_n_ = -1;
            return;
        }
    }
    // 07.11.2026: the scene's view turns with the mouse (ImGui's events in the studio's own window), O gives the game's camera back
    static float eyeG[3];
    const float sx = g_scene_img[0], sy = g_scene_img[1], sw = g_scene_img[2], sh = g_scene_img[3];
    auto apart = [&](const float* a) {
        float e[3];
        v3d_scene_.eye_mm(e);
        return sqrtf((e[0] - a[0]) * (e[0] - a[0]) + (e[1] - a[1]) * (e[1] - a[1]) + (e[2] - a[2]) * (e[2] - a[2]));
    };
    auto note = [&](const std::string& t) {
        if (FILE* f = fopen(scr_probe_.c_str(), "a")) {
            fprintf(f, "%s\n", t.c_str());
            fclose(f);
        }
    };
    ImGuiIO& io = ImGui::GetIO();
    if (scr_probe_n_ == 16) {
        if (!v3d_scene_ok_ || sx < 0) {
            note("scene view mouse: no scene view - not checked");
            scr_probe_n_ = -1;
            return;
        }
        scene_free_ = false;
        v3d_scene_.eye_mm(eyeG);
        io.AddMousePosEvent(sx + sw / 2, sy + sh / 2);
    }
    if (scr_probe_n_ == 19) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (scr_probe_n_ == 22) io.AddMousePosEvent(sx + sw / 2 + 60, sy + sh / 2);
    if (scr_probe_n_ == 25) io.AddMousePosEvent(sx + sw / 2 + 120, sy + sh / 2 + 20);
    if (scr_probe_n_ == 28) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (scr_probe_n_ == 34) {   // frames after: still turned (the game's camera not put back each frame)
        const float m = apart(eyeG);
        note(strfmt("scene view mouse: a drag turns it - the eye %.0f mm from the game's camera, free %d, the box %d (%s)", m, (int)scene_free_,
                    disp_box_, m > 100 && scene_free_ && disp_box_ == 0 ? "ok" : "BAD"));
        io.AddMouseWheelEvent(0.0f, 2.0f);
    }
    if (scr_probe_n_ == 37) {
        note(strfmt("  the wheel: the eye %.0f mm from the game's camera, free %d", apart(eyeG), (int)scene_free_));
        io.AddKeyEvent(ImGuiKey_O, true);
    }
    if (scr_probe_n_ == 39) io.AddKeyEvent(ImGuiKey_O, false);
    if (scr_probe_n_ == 42) {
        const float m = apart(eyeG);
        note(strfmt("  O: the eye %.1f mm from the game's camera, free %d (%s)", m, (int)scene_free_,
                    m < 1 && !scene_free_ ? "the game's camera again, ok" : "BAD"));
    }
    // turned again, then Game camera clicked; turned once more for the shot (the button on it)
    if (scr_probe_n_ == 45) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (scr_probe_n_ == 48) io.AddMousePosEvent(sx + sw / 2 + 40, sy + sh / 2 - 30);
    if (scr_probe_n_ == 51) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (scr_probe_n_ == 54) {
        note(strfmt("  turned again: the eye %.0f mm from the game's camera, free %d, Game camera shown %d", apart(eyeG), (int)scene_free_,
                    (int)(g_scene_gc[0] >= 0)));
        if (g_scene_gc[0] >= 0) io.AddMousePosEvent(g_scene_gc[0], g_scene_gc[1]);
    }
    if (scr_probe_n_ == 57) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (scr_probe_n_ == 59) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (scr_probe_n_ == 62) {
        const float m = apart(eyeG);
        note(strfmt("  Game camera clicked: the eye %.1f mm from the game's camera, free %d (%s)", m, (int)scene_free_,
                    m < 1 && !scene_free_ ? "ok" : "BAD"));
        io.AddMousePosEvent(sx + sw / 2, sy + sh / 2);
    }
    if (scr_probe_n_ == 64) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (scr_probe_n_ == 67) io.AddMousePosEvent(sx + sw / 2 + 70, sy + sh / 2 + 25);
    if (scr_probe_n_ == 70) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (scr_probe_n_ == 73) {
        note(strfmt("  turned for the shot: free %d, Game camera shown %d", (int)scene_free_, (int)(g_scene_gc[0] >= 0)));
        scr_probe_n_ = -1;
    }
}

// 07.11.2026: --shot-probe <dir> (checks, --item display): the shots of the run's cutscene; a cut shape of a shot of the script's
// camera (a box, a cylinder, off); three polygons in front of the camera hidden in a shot as a group, its keys (in a shot, from a
// tick, in the next shot, a key dragged with the mouse on the timeline), the bake and its reading back; then Original: a room
// camera's cut shape and its bake
void App::shot_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    json& D = E.disp;
    const fs::path dir = u8path(shot_probe_);
    auto line = [&](const std::string& s) { shot_log_ += s + "\n"; };
    auto pic = [&](View3D& v, const char* name) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (v.read_rgba(px, w, h) && w > 0) {
            write_png(dir / name, w, h, px.data());
            line(strfmt("picture %s %dx%d", name, w, h));
        } else
            line(strfmt("picture %s FAILED", name));
    };
    auto snap = [&](const char* name) {
        snap_path = path_u8(dir / name);
        line(strfmt("studio picture %s", name));
    };
    auto why_n = [&](const char* w) {
        int c = 0;
        for (auto& kv : disp_res_) c += disp_why_text(kv.first) == w ? 1 : 0;
        return c;
    };
    auto counts = [&]() {
        return strfmt("all %zu, drawn %zu, hidden %zu, cut %zu; polygons cut by the shape %d, hidden by a key %d; lines: free view %zu, scene view %zu",
                      disp_all_.size(), disp_vis_.size(), disp_hidden_.size(), disp_cutv_.size(), why_n(kShapeWhy), why_n(kKeyWhy),
                      disp_lines_.size() / 12, disp_scene_lines_.size() / 12);
    };
    ImGuiIO& io = ImGui::GetIO();
    const int raw = ++shot_probe_n_;
    static int base = 0, same = 0;
    static size_t last_vis = (size_t)-1, base_vis = 0;
    static int S = -1, S2 = -1, grp = -1, orig_rec = -1, key_t0 = -1;
    static std::vector<PolyKey> P;
    static float kx = 0, ky = 0, dx = 0;
    const int n = raw - base;
    auto states = [&]() {
        std::string s;
        for (const PolyKey& q : P) s += "\n    " + poly_name(q) + ": " + disp_why_text(q);
        return s;
    };
    auto all_drawn = [&]() {
        bool ok = !P.empty();
        for (const PolyKey& q : P) ok = ok && disp_why_text(q).rfind("drawn", 0) == 0;
        return ok;
    };
    auto all_keyed = [&]() {
        bool ok = !P.empty();
        for (const PolyKey& q : P) ok = ok && disp_why_text(q) == kKeyWhy;
        return ok;
    };
    auto group = [&]() -> const json* {
        const json* G = scr_groups(D, false);
        return G && grp >= 0 && grp < (int)G->size() ? &(*G)[grp] : nullptr;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        shot_doc0_ = D;
        view_cam_ = -1;   // Modern (disp_mode_ follows it)
        disp_ghost_ = disp_other_ = disp_show_all_ = false;
        disp_box_through_ = true;   // (S53) as the box always is
        disp_sel_.clear();
        disp_gsel_ = 0;
    }
    if (n == 10) {   // the room settled (the game's export, its calculation's answer): the drawn set the same 30 frames
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: room ST%s", raw, disp_.st.c_str()));
        line("  the room: " + counts());
        {   // 07.11.2026: its bake as the dev game takes it (the file of RoomBake read, not written)
            std::string w;
            const std::string st = bake_state(disp_.file.is_object() ? &disp_.file : nullptr, disp_.ex.ok ? &disp_.ex : nullptr, disp_.groups, w);
            for (char& ch : w)
                if (ch == '\n') ch = ' ';
            line("  its bake: " + st + (w.empty() ? std::string() : " (" + w + ")"));
        }
        line(shape_places_check());
        scr_on_ = true;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_scene_ = -1;
        scr_set_only_ = false;
        scr_.sig.clear();
    }
    if (n == 14) {
        S = S2 = -1;
        if (!scr_.tl)
            line("the script did NOT run: " + scr_.err);
        else {
            const RoomTimeline& tl = *scr_.tl;
            line(strfmt("the run: %d ticks (%s), %zu cutscenes, %zu shots, %d of them of the script's camera", tl.end, tl.end_why.c_str(),
                        tl.scenes.size(), scr_.shots.size(), scr_.n_scripted));
            for (const VmScene& q : tl.scenes) line(strfmt("  cutscene %s: ticks %d-%d, subroutine %d, %s", q.id.c_str(), q.from, q.to, q.sub, q.why.c_str()));
            const VmScene* sc = scr_tl_scene();
            std::vector<int> mine;
            for (int s = 0; s < (int)scr_.shots.size(); s++) {
                const ScrRun::Shot& x = scr_.shots[s];
                std::string f;
                for (const auto& q : x.fly) f += strfmt(" %d-%d", q.first, q.second);
                line(strfmt("  %s: ticks %d-%d, %s, record %d, cut at %s%s%s, key %s, flies%s", scr_shot_label(L, s).c_str(), x.from, x.to,
                            x.scripted ? "the script's camera" : "the room's", x.rec, x.at >= 0 ? hex_up((uint32_t)x.at, 4).c_str() : "-",
                            x.tick_guess ? " ~tick" : "", x.path_guess ? " ~path" : "", sc ? scr_shot_key(*sc, s).c_str() : "-", f.empty() ? " -" : f.c_str()));
                if (x.scripted && sc && x.to >= sc->from && x.from <= sc->to) mine.push_back(s);
            }
            const size_t pick = mine.size() >= 3 ? 2 : 0;
            if (!mine.empty()) {
                S = mine[pick];
                S2 = pick + 1 < mine.size() ? mine[pick + 1] : -1;
            }
            if (S >= 0) {
                const ScrRun::Shot& x = scr_.shots[S];
                scr_tick_ = x.from + (x.to - x.from) / 3;
                line(strfmt("the checks in %s (ticks %d-%d), the next %s; tick %d", scr_shot_label(L, S).c_str(), x.from, x.to,
                            S2 >= 0 ? scr_shot_label(L, S2).c_str() : "none", scr_tick_));
            } else
                line("no shot of the script's camera in the cutscene: BAD");
        }
    }
    // ---- the cut shape of the shot: a box, a cylinder, off
    if (n == 20 && S >= 0) {
        base_vis = disp_vis_.size();
        line("at the tick, no shape: " + counts());
        pic(v3d_, "1_free.png");
        pic(v3d_scene_, "1_scene.png");
        snap("1_studio.png");
        const ShapeRef r = shape_ref(L);
        json& x = shape_make(D, r);
        line(strfmt("the shape of %s: kind %d, cutscene %s, its key %s, camera %s: %s", r.label.c_str(), r.kind, r.scene.c_str(), r.cut.c_str(),
                    r.cam_ok ? "ok" : "NONE", x.dump().c_str()));
    }
    if (n == 24 && S >= 0) {
        line("a box: " + counts());
        line(strfmt("  (%s)", why_n(kShapeWhy) > 0 && disp_vis_.size() < base_vis && !disp_scene_lines_.empty() ? "it cuts, its lines in both views, ok" : "BAD"));
        {   // 4.8, V13: a polygon the shape cuts at one place and the view draws at another
            std::set<PolyKey> cut, drawn;
            for (int i : disp_cutv_)
                if (i >= 0 && i < (int)disp_all_keys_.size()) cut.insert(disp_all_keys_[(size_t)i]);
            for (int i : disp_vis_)
                if (i >= 0 && i < (int)disp_all_keys_.size()) drawn.insert(disp_all_keys_[(size_t)i]);
            int split = 0;
            for (const PolyKey& q : cut) split += drawn.count(q) ? 1 : 0;
            line(strfmt("  polygons cut at one place and drawn at another: %d", split));
        }
        pic(v3d_, "2_box_free.png");
        pic(v3d_scene_, "2_box_scene.png");
        snap("2_studio_box.png");
        {
            const ShapeRef r2 = shape_ref(L);
            shape_make(D, r2)["kind"] = "cylinder";
            shape_spread(D, r2);   // 06.12.2026 (S105): a room camera's - all its records
        }
    }
    if (n == 28 && S >= 0) {
        line("a cylinder: " + counts());
        line(strfmt("  (%s)", why_n(kShapeWhy) > 0 ? "it cuts, ok" : "BAD"));
        pic(v3d_, "3_cyl_free.png");
        pic(v3d_scene_, "3_cyl_scene.png");
        {
            const ShapeRef r2 = shape_ref(L);
            shape_make(D, r2)["on"] = false;
            shape_spread(D, r2);   // (S105)
        }
    }
    // ---- three polygons drawn in front of the camera (1.5 m on, in its view's cone): a group hidden in the shot
    if (n == 32 && S >= 0) {
        line("the shape off: " + counts());
        line(strfmt("  (%s)", why_n(kShapeWhy) == 0 && disp_vis_.size() == base_vis && disp_scene_lines_.empty() ? "nothing cut, as before it, ok" : "BAD"));
        const ShapeRef r = shape_ref(L);
        float f[3] = {r.tgt[0] - r.eye[0], r.tgt[1] - r.eye[1], r.tgt[2] - r.eye[2]};
        const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        std::vector<std::pair<float, PolyKey>> front;
        std::set<PolyKey> seen;
        if (fl > 1)
            for (int i : disp_vis_) {
                if (i < 0 || i >= (int)disp_allm_.size() || i >= (int)disp_all_keys_.size()) continue;
                const PolyKey& q = disp_all_keys_[i];
                if (!q.tq || seen.count(q)) continue;
                const MTri& t = disp_allm_[i];
                float d[3];
                for (int k = 0; k < 3; k++) d[k] = -r.eye[k];
                for (int v = 0; v < 3; v++) {
                    d[0] += t.v[v].x / 3.0f;
                    d[1] += t.v[v].y / 3.0f;
                    d[2] += t.v[v].z / 3.0f;
                }
                const float z = (d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) / fl;
                const float o[3] = {d[0] - z * f[0] / fl, d[1] - z * f[1] / fl, d[2] - z * f[2] / fl};
                if (z > 1500 && std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) < 0.35f * z) {
                    front.push_back({z, q});
                    seen.insert(q);
                }
            }
        std::stable_sort(front.begin(), front.end(), [](const std::pair<float, PolyKey>& a, const std::pair<float, PolyKey>& b) { return a.first < b.first; });
        P.clear();
        for (size_t i = 0; i < front.size() && P.size() < 3; i++) P.push_back(front[i].second);
        disp_sel_ = std::set<PolyKey>(P.begin(), P.end());
        disp_gsel_ = P.empty() ? 0 : P[0].gp;
        grp = scr_group_for_sel(D, true);
        const ScrRun::Shot& x = scr_.shots[S];
        if (grp >= 0) scr_group_set(E, D, grp, x.from, x.to, true);
        std::string s;
        for (const PolyKey& q : P) s += " " + poly_name(q);
        line(strfmt("picked%s (of %zu in front); group %d: %s", s.c_str(), front.size(), grp, E.hist_next.c_str()));
        if (const json* g = group()) line("  " + g->dump());
    }
    if (n == 36 && S >= 0) {
        line(strfmt("tick %d in %s (%s):", scr_tick_, scr_shot_label(L, S).c_str(), all_keyed() ? "the three hidden by their group's key, ok" : "BAD") + states());
        line("  " + counts());
        pic(v3d_scene_, "4_hidden_scene.png");
        snap("4_studio_group.png");
        scr_tick_ = S2 >= 0 ? scr_.shots[S2].from + 2 : scr_.shots[S].to + 2;
    }
    if (n == 40 && S >= 0) {
        line(strfmt("tick %d, the next shot (%s):", scr_tick_, all_drawn() ? "drawn, ok" : "BAD") + states());
        scr_tick_ = scr_.shots[S].from - 1;
    }
    if (n == 44 && S >= 0 && grp >= 0) {
        const ScrRun::Shot& x = scr_.shots[S];
        line(strfmt("tick %d, the shot before (%s):", scr_tick_, all_drawn() ? "drawn, ok" : "BAD") + states());
        scr_group_set(E, D, grp, x.from + 10, -1, false);   // shown from its 10th tick on
        line("  " + E.hist_next);
        if (S2 >= 0) {   // hidden in the whole next shot
            scr_group_set(E, D, grp, scr_.shots[S2].from, scr_.shots[S2].to, true);
            line("  " + E.hist_next);
        }
        const VmScene* sc = scr_tl_scene();
        const json* g = group();
        if (g) line("  keys: " + jarr(*g, "keys").dump());
        std::vector<std::pair<int, bool>> want = {{x.from - 1, false}, {x.from, true}, {x.from + 9, true}, {x.from + 10, false}};
        if (S2 >= 0) {
            const ScrRun::Shot& y = scr_.shots[S2];
            want.push_back({y.from, true});
            want.push_back({y.to, true});
            want.push_back({y.to + 1, false});
        }
        bool ok = sc && g;
        std::string s;
        for (const auto& q : want) {
            if (!sc || !g || q.first < sc->from || q.first > sc->to) continue;
            const bool h = scr_group_state(*sc, *g, q.first);
            ok = ok && h == q.second;
            s += strfmt(" %d %s", q.first, h ? "hidden" : "drawn");
        }
        line(strfmt("  its state at ticks:%s (%s)", s.c_str(), ok ? "ok" : "BAD"));
        scr_tick_ = x.from + 5;
    }
    // ---- its Show key dragged 20 ticks on with the mouse (the timeline of the panel)
    if (n == 48 && S >= 0 && grp >= 0) {
        const VmScene* sc = scr_tl_scene();
        const json* g = group();
        const int want = scr_.shots[S].from + 10;
        key_t0 = -1;
        if (sc && g)
            for (const json& k : jarr(*g, "keys"))
                if (!jbool(k, "hide", false) && scr_key_tick(*sc, k) == want) key_t0 = want;
        if (key_t0 >= 0 && g_tl[0] >= 0 && g_tl[5] > 0) {
            kx = g_tl[0] + g_tl[2] * ((float)key_t0 - g_tl[4] + 0.5f) / g_tl[5];
            ky = g_tl[1] + (grp + 1) * g_tl[3] + g_tl[3] / 2;
            dx = g_tl[2] * 20.0f / g_tl[5];
            io.AddMousePosEvent(kx, ky);
            line(strfmt("its Show key at tick %d: at (%.1f %.1f) of the timeline (strip %.0f px for %.0f ticks), 20 ticks - %.1f px", key_t0, kx, ky, g_tl[2],
                        g_tl[5], dx));
        } else
            line(strfmt("its Show key at tick %d %s: BAD", want, key_t0 < 0 ? "not found" : "found, the timeline not drawn"));
    }
    if (n == 51 && key_t0 >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 54 && key_t0 >= 0) io.AddMousePosEvent(kx + dx / 2, ky);
    if (n == 57 && key_t0 >= 0) io.AddMousePosEvent(kx + dx, ky);
    if (n == 60 && key_t0 >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 64 && key_t0 >= 0) {
        const VmScene* sc = scr_tl_scene();
        const json* g = group();
        int moved = -1, after = -1;
        std::string cut;
        if (sc && g)
            for (const json& k : jarr(*g, "keys")) {
                const int t = scr_key_tick(*sc, k);
                if (!jbool(k, "hide", false) && t > key_t0 && t <= key_t0 + 40) {
                    moved = t;
                    after = jint(k, "after", -1);
                    cut = jstr(k, "cut");
                }
            }
        const bool ok = sc && moved - key_t0 >= 15 && moved - key_t0 <= 25 && after == moved - scr_.shots[S].from && cut == scr_shot_key(*sc, S);
        line(strfmt("dragged: the Show key now at tick %d (+%d), by its shot's cut %s + %d (%s); the playhead %d, picked group %d", moved, moved - key_t0,
                    cut.c_str(), after, ok ? "ok" : "BAD", scr_tick_, scr_grp_));
        if (g) line("  keys: " + jarr(*g, "keys").dump());
        snap("5_studio_dragged.png");
    }
    // ---- 11.11.2026 (S37v, the player: "this timeline of the script in Display - bring it to the look and functions of the Script
    // mode"): it is at the bottom of the studio as the Script page's, with the lanes of the run; the wheel over it zooms at the mouse
    // (5b_studio_zoomed.png); the actors at the tick in the view. Its own frames: n held at 65 (the bake at 66, Original at 68)
    static int zs = 0;
    if (n == 65) zs++;
    if (n == 65 && zs == 1 && g_tl[0] >= 0 && g_tl[5] > 0) io.AddMousePosEvent(g_tl[0] + g_tl[2] * 0.5f, g_tl[1] + g_tl[3] * 1.5f);
    if (n == 65 && zs == 3 && g_tl[0] >= 0) io.AddMouseWheelEvent(0, 3);
    if (n == 65 && zs == 6) {
        const VmScene* sc = scr_tl_scene();
        const int nt = sc ? sc->to - sc->from + 1 : 0;
        const bool ok = stl_dock_last_ && scr_vn_ > 0 && scr_vn_ < nt && g_tl[5] < (float)nt;
        line(strfmt("S37v: the timeline at the bottom of the studio: %s; its rows: %s", stl_dock_last_ ? "yes" : "NO", g_tl_rows.c_str()));
        line(strfmt("  the wheel at the mouse: %.0f of the cutscene's %d ticks shown, from tick %.0f (%s)", scr_vn_ > 0 ? scr_vn_ : (double)nt, nt,
                    (sc ? sc->from : 0) + scr_vb_, ok ? "ok" : "BAD"));
        const VmState* st = scr_state(scr_tick_);
        int live = 0;
        if (st)
            for (int k = 0; k < kVmActors; k++) live += st->act[k].live && st->act[k].shown;
        line(strfmt("  tick %d: %d actors shown; the view's figure %d triangles, Models %s", scr_tick_, live, v3d_.figure_on() ? (int)figs_set_.size() : 0,
                    fig_models() ? "on" : "off"));
        snap("5b_studio_zoomed.png");
        // 11.11.2026 (S38e): the view through the game's camera - the same figure, no light shape through the room
        const int fs = v3d_scene_ok_ && v3d_scene_.figure_on() ? (int)figs_scene_set_.size() : 0;
        line(strfmt("  S38e: the camera view's figure %d triangles, the free view's %d (%s); its light shape through the room %s", fs,
                    v3d_.figure_on() ? (int)figs_set_.size() : 0, fs > 0 && fs == (int)figs_set_.size() ? "ok" : "BAD",
                    v3d_scene_.fig_ghost ? "on (BAD)" : "off (ok)"));
        pic(v3d_scene_, "5c_scene_models.png");
        pic(v3d_, "5c_free_models.png");
    }
    if (n == 65 && zs == 8) scr_vb_ = scr_vn_ = 0;   // the whole cutscene again
    // 11.11.2026 (S38g): the first actor's row opened by a click on its name (5d_rows_open.png) - its rows, its keys there by its
    // events' parts, a small one each on its own row; a click again - one row
    static int og_slot = -1, og_rows = 0, og_hr = -1;
    if (n == 65 && zs == 10) {
        og_slot = -1;
        og_rows = (int)tl_dbg_rows_[1].size();
        for (int r = 0; r < og_rows && og_slot < 0; r++)
            if (tl_dbg_rows_[1][r][0] == 1 && tl_dbg_rows_[1][r][2] < 0) {
                og_slot = tl_dbg_rows_[1][r][1];
                og_hr = r;
            }
        if (og_slot >= 0 && !tl_open_.count(og_slot)) io.AddMousePosEvent(tl_dbg_[1][0], tl_dbg_[1][1] + tl_dbg_[1][2] * (og_hr + 0.5f));
        else {
            line(og_slot < 0 ? "S38g: no actor's row in the cutscene (not checked)" : "S38g: its row open already (not checked)");
            og_slot = -1;
        }
    }
    if (n == 65 && zs == 12 && og_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 65 && zs == 13 && og_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 65 && zs == 14 && og_slot >= 0) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);   // the picture without a tooltip
    if (n == 65 && zs == 16 && og_slot >= 0) {
        const VmScene* sc = scr_tl_scene();
        const int a0 = sc ? sc->from : 0, a1 = sc ? sc->to : (scr_.tl ? scr_.tl->end : 0);
        int want[3] = {}, got[3] = {-1, -1, -1}, head = -1;
        if (scr_.tl)
            for (const VmEvent& e : scr_.tl->events)
                if (e.tick >= a0 && e.tick <= a1 && tl_lane_of(e) == 1 && e.slot == og_slot) want[tl_actor_part(e)]++;
        const std::vector<std::array<int, 4>>& DR = tl_dbg_rows_[1];
        for (const std::array<int, 4>& q : DR)
            if (q[0] == 1 && q[1] == og_slot) (q[2] < 0 ? head : got[q[2]]) = q[3];
        const bool open = tl_open_.count(og_slot) > 0, rows_ok = (int)DR.size() == og_rows + 3;
        const bool keys_ok = got[0] == want[0] && got[1] == want[1] && got[2] == want[2] && head == want[0] + want[1] + want[2];
        line(strfmt("S38g: a click on %s's name: %s, rows %d -> %d (%s); keys drawn - transform %d, motion %d, other %d, small ones on its own "
                    "row %d; its events' parts %d, %d, %d (%s)",
                    tl_actor_name(og_slot, scr_lane_kind_.count(og_slot) ? scr_lane_kind_.at(og_slot) : -1).c_str(), open ? "open" : "NOT open", og_rows,
                    (int)DR.size(), open && rows_ok ? "ok" : "BAD", got[0], got[1], got[2], head, want[0], want[1], want[2], keys_ok ? "ok" : "BAD"));
        line("  its rows: " + g_tl_rows);
        if (scr_.tl) {
            const TlSpans& SPN = tl_spans(L, scr_.tl);
            int kk = 0;
            for (size_t i = 0; i < SPN.s.play[og_slot].size() && kk < 6; i++) {
                const VmSpan& s = SPN.s.play[og_slot][i];
                if (s.to < a0 || s.from > a1) continue;
                kk++;
                line(strfmt("    motion ticks %d-%d: %s", s.from, s.to, i < SPN.word[og_slot].size() ? SPN.word[og_slot][i].c_str() : "?"));
            }
            kk = 0;
            for (const VmSpan& s : SPN.s.move[og_slot])
                if (s.to >= a0 && s.from <= a1 && kk++ < 4) line(strfmt("    transform ticks %d-%d", s.from, s.to));
        }
        snap("5d_rows_open.png");
        // its name again: the strip grew with its rows (as tall as its rows - its top went up), the name moved
        for (int r = 0; r < (int)DR.size(); r++)
            if (DR[r][0] == 1 && DR[r][1] == og_slot && DR[r][2] < 0) io.AddMousePosEvent(tl_dbg_[1][0], tl_dbg_[1][1] + tl_dbg_[1][2] * (r + 0.5f));
    }
    if (n == 65 && zs == 18 && og_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 65 && zs == 19 && og_slot >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 65 && zs == 22) {
        if (og_slot >= 0)
            line(strfmt("S38g: a click again: %s, rows %d (%s)", tl_open_.count(og_slot) ? "STILL open" : "one row", (int)tl_dbg_rows_[1].size(),
                        !tl_open_.count(og_slot) && (int)tl_dbg_rows_[1].size() == og_rows ? "ok" : "BAD"));
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    // 19.11.2026 (S76, the player: "to make the texture one-sided on the picked polygons... just during a cutscene"): the group
    // One-sided in the shot - its Hide and Show as before at every tick; the three (Two-sided marks put on them for the check)
    // with no back at a tick they are drawn in the shot, their backs again after it; the bake has the key (n 66)
    static int os_t = -1, os_t2 = -1;
    static std::vector<int> os_hid;
    static json os_marks0;
    auto backs = [&](int& n_drawn, int& n_back) {   // the three in the view: drawn, with a back
        n_drawn = n_back = 0;
        for (const PolyKey& q : P) {
            bool dr = false, bk = false;
            for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size() && i < disp_mesh_fx_.size(); i++)
                if (disp_keys_[i] == q && !disp_mesh_fx_[i].ghost) {
                    dr = true;
                    bk = bk || disp_mesh_fx_[i].two_sided || disp_mesh_fx_[i].tex_two;
                }
            n_drawn += dr ? 1 : 0;
            n_back += bk ? 1 : 0;
        }
    };
    if (n == 65 && zs == 24 && S >= 0 && grp >= 0) {
        const VmScene* sc = scr_tl_scene();
        const json* g = group();
        const ScrRun::Shot& x = scr_.shots[S];
        os_t = os_t2 = -1;
        os_hid.clear();
        if (sc && g) {
            for (int t = sc->from; t <= sc->to; t++) os_hid.push_back(scr_group_state(*sc, *g, t) ? 1 : 0);
            for (int t = x.from; t <= x.to && os_t < 0; t++)
                if (!scr_group_state(*sc, *g, t)) os_t = t;
            for (int t : {x.to + 1, x.to + 2, x.to + 3})
                if (os_t2 < 0 && t >= sc->from && t <= sc->to && !scr_group_state(*sc, *g, t)) os_t2 = t;
            os_marks0 = D.contains("marks") ? D["marks"] : json();
            if (!D.contains("marks") || !D["marks"].is_array()) D["marks"] = json::array();
            for (const PolyKey& q : P) {
                json mk = poly_json(q);
                mk["mark"] = "two_sided";
                D["marks"].push_back(mk);
            }
            scr_group_set(E, D, grp, x.from, x.to, true, 1);
            line("S76: " + E.hist_next + strfmt("; a tick it is drawn in the shot %d, after the shot %d", os_t, os_t2));
            if (const json* g2 = group()) line("  keys: " + jarr(*g2, "keys").dump());
            if (os_t >= 0) scr_tick_ = os_t;
        } else
            line("S76: no group (BAD)");
    }
    if (n == 65 && zs == 28 && S >= 0 && grp >= 0 && !os_hid.empty()) {
        const VmScene* sc = scr_tl_scene();
        const json* g = group();
        const ScrRun::Shot& x = scr_.shots[S];
        bool st_ok = sc && g, hid_same = sc && g && (int)os_hid.size() == sc->to - sc->from + 1;
        std::string s;
        if (sc && g) {
            for (int t : {x.from - 1, x.from, x.to, x.to + 1}) {
                if (t < sc->from || t > sc->to) continue;
                const bool o = scr_group_state(*sc, *g, t, 1);
                st_ok = st_ok && o == (t >= x.from && t <= x.to);
                s += strfmt(" %d %s", t, o ? "one-sided" : "-");
            }
            for (int t = sc->from; hid_same && t <= sc->to; t++) hid_same = (scr_group_state(*sc, *g, t) ? 1 : 0) == os_hid[(size_t)(t - sc->from)];
        }
        line(strfmt("  one-sided at ticks:%s (%s); Hide and Show as before at every tick of the cutscene (%s)", s.c_str(), st_ok ? "ok" : "BAD",
                    hid_same ? "ok" : "BAD"));
        const VmState* sn = scr_state(scr_tick_);   // (S106) one-sided in Original and in a cutscene with the bars
        const bool bars = sn && sn->letterbox;
        line(strfmt("  S77, S106: the scene view culls one-sided: %s, %s, the bars %s (%s)", v3d_scene_.gamecam_cull ? "yes" : "no",
                    disp_mode_ ? "Modern" : "Original", bars ? "on" : "off", v3d_scene_.gamecam_cull == (disp_mode_ == 0 || bars) ? "ok" : "BAD"));
        if (os_t >= 0) {
            int dr = 0, bk = 0;
            backs(dr, bk);
            line(strfmt("  tick %d, one-sided: of the three drawn %d, with a back %d (%s)", scr_tick_, dr, bk, dr == (int)P.size() && bk == 0 ? "ok" : "BAD"));
            pic(v3d_scene_, "5e_one_sided_scene.png");
            snap("5e_studio_one_sided.png");
            if (os_t2 >= 0) scr_tick_ = os_t2;
        } else
            line("  no tick the group is drawn in the shot: the view not checked");
    }
    if (n == 65 && zs == 32 && !os_hid.empty()) {   // (the marks put on at 24 go in any case)
        if (os_t >= 0 && os_t2 >= 0) {
            int dr = 0, bk = 0;
            backs(dr, bk);
            line(strfmt("  tick %d, after the shot: of the three drawn %d, with a back (their Two-sided marks) %d (%s)", scr_tick_, dr, bk,
                        dr == (int)P.size() && bk == (int)P.size() ? "ok" : "BAD"));
        } else if (os_t >= 0)
            line("  no tick the group is drawn after the shot: its backs not checked");
        if (os_marks0.is_null()) D.erase("marks");
        else D["marks"] = os_marks0;
        if (S >= 0) scr_tick_ = scr_.shots[S].from + 5;
    }
    // 20.11.2026 (S79, the player: "in the cutscenes a texture, or all the textures in this room, one-sided or two-sided... a
    // particular cutscene picked"): at the tick the three are drawn one-sided by their group's key (S76; 36) - the backs as they
    // are (40); every cutscene All one-sided - no back at all (S80: a polygon's own Two-sided mark gives way too) (44); the texture
    // with the most drawn triangles of the player's own One-sided marks Two-sided in the cutscene - every back of it but the
    // three's (S80: the marked ones' too), none else (48); that texture One-sided in the cutscene, every cutscene All two-sided -
    // every back but that texture's and the three's (52): only the group's key over the cutscene's sides; the bake has them (n 66)
    static std::string s79_id;
    static json s79_all0;
    static std::set<int> s79_b0, s79_bA, s79_one0;   // (one0: their own One-sided mark)
    static int s79_tp = -1, s79_cl = -1;
    auto s79_each = [&](auto&& fn) {   // the drawn: fn(its src, one of the three, of the texture, with a back)
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size() && i < disp_mesh_fx_.size() && i < disp_mesh_src_.size(); i++) {
            const View3D::TriFx& fx = disp_mesh_fx_[i];
            if (fx.ghost) continue;
            const MTri& t = disp_mesh_[i];
            const bool inP = std::find(P.begin(), P.end(), disp_keys_[i]) != P.end();
            const bool isT = (t.code & 4) != 0 && (int)t.tpage == s79_tp && (int)t.clut == s79_cl;
            fn(disp_mesh_src_[i], inP, isT, !fx.one && (fx.two_sided || fx.tex_two));
        }
    };
    if (n == 65 && zs == 36 && S >= 0 && os_t >= 0) scr_tick_ = os_t;
    if (n == 65 && zs == 40 && S >= 0 && os_t >= 0) {
        s79_id = scr_scene_id_now();
        s79_all0 = D.contains("all_scenes") ? D["all_scenes"] : json();
        s79_b0.clear();
        s79_one0.clear();
        s79_tp = s79_cl = -1;
        std::map<std::pair<int, int>, std::pair<int, int>> of_tex;   // (S80) a texture's drawn triangles not of the three: of a One-sided mark of their own, all
        for (size_t i = 0; i < disp_mesh_.size() && i < disp_keys_.size() && i < disp_mesh_fx_.size() && i < disp_mesh_src_.size(); i++) {
            const View3D::TriFx& fx = disp_mesh_fx_[i];
            if (fx.ghost) continue;
            if (fx.one) s79_one0.insert(disp_mesh_src_[i]);
            if ((disp_mesh_[i].code & 4) && std::find(P.begin(), P.end(), disp_keys_[i]) == P.end()) {
                std::pair<int, int>& c = of_tex[{disp_mesh_[i].tpage, disp_mesh_[i].clut}];
                c.first += fx.one ? 1 : 0;
                c.second++;
            }
        }
        std::pair<int, int> best{0, 0};
        for (const auto& [tc, c] : of_tex)
            if (c > best) {
                best = c;
                s79_tp = tc.first;
                s79_cl = tc.second;
            }
        int drawn = 0;
        s79_each([&](int src, bool, bool, bool bk) {
            drawn++;
            if (bk) s79_b0.insert(src);
        });
        line(strfmt("S79: the cutscene at tick %d: %s; drawn %d, with a back %zu, with a One-sided mark of their own %zu; the texture %s (%d drawn, "
                    "%d of them of such a mark)", scr_tick_, s79_id.empty() ? "NONE (BAD)" : s79_id.c_str(), drawn, s79_b0.size(), s79_one0.size(),
                    s79_tp >= 0 ? strfmt("%04X %04X", s79_tp, s79_cl).c_str() : "NONE (BAD)", best.second, best.first));
        if (!s79_id.empty())
            if (json* a = all_scenes_make(D)) tex_all_side_set(*a, 1);
    }
    if (n == 65 && zs == 44 && S >= 0 && os_t >= 0 && !s79_id.empty()) {
        s79_bA.clear();
        int p_dr = 0, p_bk = 0;
        bool had = true;
        s79_each([&](int src, bool inP, bool, bool bk) {
            if (inP) {
                p_dr++;
                p_bk += bk ? 1 : 0;
            }
            if (bk) {
                s79_bA.insert(src);
                had = had && s79_b0.count(src) > 0;
            }
        });
        line(strfmt("  every cutscene All one-sided: with a back %zu (before %zu; a polygon's own Two-sided gives way: none) (%s); of the three drawn "
                    "%d, with a back %d (%s)", s79_bA.size(), s79_b0.size(), had && s79_bA.empty() && !s79_b0.empty() ? "ok" : "BAD", p_dr, p_bk,
                    p_dr >= (int)P.size() && p_bk == 0 ? "ok" : "BAD"));
        if (s79_tp >= 0)
            if (json* e = scene_entry_make(D, s79_id)) two_sided_tex_set(*e, (uint16_t)s79_tp, (uint16_t)s79_cl, true);
    }
    if (n == 65 && zs == 48 && S >= 0 && os_t >= 0 && !s79_id.empty()) {
        int t_n = 0, t_bk = 0, off = 0;
        s79_each([&](int src, bool inP, bool isT, bool bk) {
            if (isT) {
                t_n++;
                t_bk += bk ? 1 : 0;
            }
            if (bk != (s79_bA.count(src) > 0 || (isT && !inP))) off++;
        });
        line(strfmt("  its texture Two-sided in %s: of its %d drawn with a back %d (all but the three's, the marked One-sided too), the rest as "
                    "All one-sided; off from that %d (%s)", s79_id.c_str(), t_n, t_bk, off, t_bk > 0 && off == 0 ? "ok" : "BAD"));
        if (s79_tp >= 0)
            if (json* e = scene_entry_make(D, s79_id)) one_sided_tex_set(*e, (uint16_t)s79_tp, (uint16_t)s79_cl, true);
        if (json* a = all_scenes_make(D)) tex_all_side_set(*a, 2);
    }
    if (n == 65 && zs == 52 && S >= 0 && os_t >= 0 && !s79_id.empty()) {
        int t_n = 0, t_bk = 0, o_n = 0, o_bk = 0, off = 0;
        s79_each([&](int src, bool inP, bool isT, bool bk) {
            if (isT) {
                t_n++;
                t_bk += bk ? 1 : 0;
            } else {
                o_n++;
                o_bk += bk ? 1 : 0;
            }
            if (bk != (isT ? s79_bA.count(src) > 0 : !inP)) off++;
        });
        const uint16_t tp = (uint16_t)std::max(0, s79_tp), cl = (uint16_t)std::max(0, s79_cl);
        const SceneSides here = scene_sides(D, s79_id), other = scene_sides(D, "S0000"), none = scene_sides(D, "");
        const bool lg = here.side(tp, cl, true) == 1 && here.side((uint16_t)(tp ^ 1), cl, true) == 2 && here.side(tp, cl, false) == 2 &&
                        other.side(tp, cl, true) == 2 && !none.any();
        line(strfmt("  its texture One-sided in %s, every cutscene All two-sided: of its %d drawn with a back %d (none), of the other %d with a "
                    "back %d (all but the three's, the marked One-sided too); off from that %d (%s); another cutscene - that texture two-sided by "
                    "every cutscene's All, no cutscene - none (%s)", s79_id.c_str(), t_n, t_bk, o_n, o_bk, off, t_n > 0 && off == 0 ? "ok" : "BAD",
                    lg ? "ok" : "BAD"));
        pic(v3d_scene_, "5f_scene_tex_sides.png");
        snap("5f_studio_tex_sides.png");
        scr_tick_ = scr_.shots[S].from + 5;
    }
    if (n == 65 && zs < 56) {
        base++;
        return;
    }
    // ---- the bake: the cutscene's groups and shots in the file, read back the same
    if (n == 66 && S >= 0) {
        std::string err, e2;
        const fs::path out = dir / "bake_scene.json";
        const bool ok = disp_save_room(L, err, out);
        json f;
        const bool rd = ok && bake_read(out, f, e2);
        const VmScene* sc = scr_tl_scene();
        auto entry = [&](const json& doc) {
            for (const json& e : jarr(doc, "scenes"))
                if (sc && jstr(e, "id") == sc->id) return e;
            return json();
        };
        const json in_d = entry(D), in_f = rd ? entry(f) : json(), back = rd ? entry(bake_doc_of_file(f)) : json();
        const bool has = !jarr(in_f, "groups").empty() && !jarr(in_f, "shots").empty() && jarr(in_f, "groups") == jarr(in_d, "groups") &&
                         jarr(in_f, "shots") == jarr(in_d, "shots");
        const bool same_back = !back.is_null() && jarr(back, "groups") == jarr(in_d, "groups") && jarr(back, "shots") == jarr(in_d, "shots");
        line(strfmt("bake %s %s, read %s %s: the cutscene's groups %zu and shots %zu in the file (%s), read back the same (%s)", ok ? "ok" : "FAILED",
                    err.c_str(), rd ? "ok" : "FAILED", e2.c_str(), jarr(in_f, "groups").size(), jarr(in_f, "shots").size(), has ? "ok" : "BAD",
                    same_back ? "ok" : "BAD"));
        int n_one = 0;   // (S76)
        for (const json& gq : jarr(in_f, "groups"))
            for (const json& k : jarr(gq, "keys")) n_one += jbool(k, "one_sided", false) ? 1 : 0;
        line(strfmt("  S76: keys with \"one_sided\" in the file %d (%s)", n_one, n_one > 0 ? "ok" : "BAD"));
        if (!in_f.is_null()) line("  in the file: " + in_f.dump());
        if (!s79_id.empty() && s79_tp >= 0) {   // (S79) the cutscene's one_sided_tex and all_scenes in the file, read back the same
            auto key = [](const json& e, const char* k) { return e.is_object() && e.contains(k) ? e[k] : json(); };
            const json da = key(D, "all_scenes"), fa = rd ? key(f, "all_scenes") : json(), ba = rd ? key(bake_doc_of_file(f), "all_scenes") : json();
            const json di = key(in_d, "one_sided_tex");
            const bool in_file = !di.is_null() && key(in_f, "one_sided_tex") == di && !da.is_null() && fa == da;
            const bool read_same = key(back, "one_sided_tex") == di && ba == da;
            line(strfmt("  S79: the cutscene's one_sided_tex %s and all_scenes %s in the file (%s), read back the same (%s)", di.dump().c_str(),
                        fa.dump().c_str(), in_file ? "ok" : "BAD", read_same ? "ok" : "BAD"));
            if (json* e = scene_entry_make(D, s79_id))   // as it was
                for (const char* k : {"one_sided_tex", "two_sided_tex", "tex_all"}) e->erase(k);
            if (s79_all0.is_null()) D.erase("all_scenes");
            else D["all_scenes"] = s79_all0;
            scene_sides_tidy(D);
        }
    }
    // ---- Original: the cut shape of a room camera
    if (n == 68) {
        scr_on_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        scr_grp_ = -1;
        const int cam = disp_shot_ >= 0 ? disp_shot_ : 0;
        if (!cams_now(L.c).empty()) disp_look(L, cam);
        line(strfmt("Original through the camera %d", cam));
    }
    if (n == 72) {
        base_vis = disp_vis_.size();
        line("Original, no shape: " + counts());
        const ShapeRef r = shape_ref(L);
        orig_rec = r.kind == 1 ? r.rec : -1;
        if (r.kind == 1) {
            json& x = shape_make(D, r);
            line(strfmt("the shape of %s (record %d), camera %s: %s", r.label.c_str(), r.rec, r.cam_ok ? "ok" : "NONE", x.dump().c_str()));
            shape_spread(D, r);   // 06.12.2026 (S105): all the records of its camera
        } else
            line(strfmt("no shape in Original (kind %d): BAD", r.kind));
    }
    if (n == 76 && orig_rec >= 0) {
        const int c = why_n(kShapeWhy);
        line("Original, a box: " + counts());
        line(strfmt("  (%s)", c > 0 && disp_vis_.size() < base_vis ? "it cuts, ok" : "nothing cut by it here (see 6_orig_box.png)"));
        pic(game_view3d(), "6_orig_box.png");   // (S98, the review) the view through the camera: the left one on Edit Mesh
        snap("6_studio_orig.png");
        std::string err, e2;
        const fs::path out = dir / "bake_orig.json";
        const bool ok = disp_save_room(L, err, out);
        json f;
        const bool rd = ok && bake_read(out, f, e2);
        const std::string rk = std::to_string(orig_rec);
        const json want = D.contains("shot_cut") && D["shot_cut"].contains(rk) ? D["shot_cut"][rk].value("shape", json()) : json();
        json in_f;
        for (const json& e : jarr(f, "orig_cut"))
            if (jint(e, "shot", -9) == orig_rec && e.contains("shape")) in_f = e["shape"];
        bool same_back = false;
        if (rd) {
            const json b = bake_doc_of_file(f);
            same_back = b.is_object() && b.contains("shot_cut") && b["shot_cut"].is_object() && b["shot_cut"].contains(rk) && b["shot_cut"][rk].is_object() &&
                        b["shot_cut"][rk].contains("shape") && b["shot_cut"][rk]["shape"] == want;
        }
        line(strfmt("bake %s %s, read %s %s: orig_cut of record %d has its shape (%s), read back the same (%s)", ok ? "ok" : "FAILED", err.c_str(),
                    rd ? "ok" : "FAILED", e2.c_str(), orig_rec, !want.is_null() && in_f == want ? "ok" : "BAD", same_back ? "ok" : "BAD"));
    }
    // ---- 07.11.2026: the census of the script - each cutscene once, the routines, their shots; a cutscene picked from the list
    static int pick_sub = -1;
    static std::string pick_id;
    if (n == 80) {
        if (!scr_census(L) && raw < 4000) {
            base++;
            return;
        }
        const ScrCensus* C = scr_cen_.get();
        pick_sub = -1;
        pick_id.clear();
        if (!C || !C->err.empty())
            line("the census: NONE " + (C ? C->err : std::string()));
        else {
            line(strfmt("the census: %zu cutscenes, %d shots in them (%d of the script's camera), %zu routines start, %d never; %.0f ms",
                        C->scenes.size(), C->shots, C->scripted, C->runs.size(), C->never, C->ms));
            for (const ScrCensus::Scene& x : C->scenes)
                line(strfmt("  %s: %s, ticks %d-%d, %d shots (%d of the script's camera), takes the %s", x.id.c_str(),
                            x.sub ? strfmt("routine %d", x.sub).c_str() : "the room start", x.from, x.to, x.shots, x.scripted, x.why.c_str()));
            std::string own, same, rest;
            for (int s : C->runs)
                (C->own.count(s) ? own : C->same.count(s) ? same : rest) += strfmt(" %d", s);
            line("  routines with a cutscene of their own:" + (own.empty() ? std::string(" -") : own));
            line("  routines running the room start's cutscene:" + (same.empty() ? std::string(" -") : same));
            line("  routines with none:" + (rest.empty() ? std::string(" -") : rest));
            std::set<std::string> ids;
            bool uniq = true;
            for (const ScrCensus::Scene& x : C->scenes) uniq = (ids.insert(x.id).second || x.other) && uniq;   // (S101) another run: its own
            line(strfmt("  (%s)", uniq && !C->scenes.empty() ? "each cutscene once, ok" : "BAD"));
            for (const ScrCensus::Scene& x : C->scenes)
                if (x.sub > 0) {
                    pick_sub = x.sub;
                    pick_id = x.id;
                    break;
                }
        }
    }
    if (n == 82 && pick_sub > 0) {
        scr_pick(pick_sub, pick_id);
        line(strfmt("picked from the list: %s (routine %d)", pick_id.c_str(), pick_sub));
    }
    if (n == 86) {
        if (pick_sub > 0) {
            const VmScene* sc = scr_tl_scene();
            const bool ok = scr_.tl && scr_start_ == pick_sub && sc && sc->id == pick_id && scr_tick_ == sc->from;
            line(strfmt("  runs routine %d, the timeline's cutscene %s, tick %d (its first %d): %s", scr_start_, sc ? sc->id.c_str() : "-", scr_tick_,
                        sc ? sc->from : -1, ok ? "ok" : "BAD"));
        }
        io.AddMousePosEvent((scr_list_r_[0] + scr_list_r_[2]) / 2, (scr_list_r_[1] + scr_list_r_[3]) / 2);   // the list opened
    }
    if (n == 87) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 88) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 92) snap("7_studio_list.png");
    if (n == 95) io.AddKeyEvent(ImGuiKey_Escape, true);
    if (n == 96) io.AddKeyEvent(ImGuiKey_Escape, false);
    if (n == 100) {
        D = shot_doc0_;
        scr_on_ = false;
        view_cam_ = -1;
        disp_sel_.clear();
        disp_gsel_ = 0;
        scr_grp_ = -1;
        scr_pick(0, std::string());
        scr_on_ = false;
        if (FILE* t = fopen(path_u8(dir / "shot_probe.txt").c_str(), "w")) {
            fputs(shot_log_.c_str(), t);
            fclose(t);
        }
        shot_probe_n_ = -1000;
    }
}

// 09.11.2026 (S31, player: "most of them are one cutscene, the same... no repeats"): --list-probe - the list of what runs as the
// census makes it: each cutscene once, none looking as another; each routine kept picked - it runs, the tick is the first its view
// is not the room start's (the same before it), not as another kept; up to 3 left out as the room start's picked - their view is
// the room start's at every tick; the list opened with Other routines open; the room start back at the end
void App::list_probe(Loaded& L) {
    const fs::path dir = u8path(list_probe_);
    auto line = [&](const std::string& s) { list_log_ += s + "\n"; };
    auto done = [&] {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* t = fopen(path_u8(dir / "list_probe.txt").c_str(), "w")) {
            fputs(list_log_.c_str(), t);
            fclose(t);
        }
        list_open_ = false;
        list_probe_n_ = -1;
    };
    static std::vector<VmLook> base;
    static std::vector<int> picks;   // the routines kept, then up to 3 left out as the room start's
    static size_t nkept = 0;
    static std::vector<std::vector<VmLook>> kept_looks;
    static std::vector<ScrCensus::Scene> stories;   // (S101) the cutscenes of a story moment (up to 4), each picked after the routines
    static std::vector<ScrCensus::Scene> doors;     // (S122) the door scenes (up to 4), each picked after them
    auto trim = [](std::vector<VmLook> v) {
        while (v.size() > 1 && v[v.size() - 1] == v[v.size() - 2]) v.pop_back();
        return v;
    };
    auto look_at = [](const std::vector<VmLook>& v, size_t i) {
        static const VmLook none;
        return v.empty() ? none : v[std::min(i, v.size() - 1)];
    };
    if (list_probe_n_ == 0) {   // the room shown, its work done; Page through on from the room start, the census of it
        if (frame_no < 90 || job_ != nullptr) return;   // (busy() holds the end shot for it)
        if (!door_in_ready_.load() && frame_no < 3000) return;   // (S143) the doors into the rooms read first: the runs start at hers
        if (!scr_on_) {
            scr_pick(0, std::string());
            scr_tick_ = 0;
            scr_.sig.clear();
        }
        if (!(scr_census(L) && scr_cen_ && scr_cen_->err.empty() && scr_.tl && scr_start_ == 0)) {
            if (frame_no > 4000) {
                line("the census never came: BAD");
                done();
            }
            return;
        }
    }
    if (const char* all = getenv("DCME_LISTS")) {   // 23.12.2026 (S188): "i/n" - the list of every n-th room from the i-th, no view
        int i0 = 0, m = 1, k = 0;
        sscanf(all, "%d/%d", &i0, &m);
        auto nums = [](const std::vector<int>& v) {
            std::string r;
            for (int s : v) r += strfmt("%s%d", r.empty() ? "" : ",", s);
            return r.empty() ? std::string("-") : r;
        };
        for (const DiscFile& f : disc_.files) {
            if (f.cat != "rooms" || f.stream || k++ % std::max(1, m) != i0) continue;
            load(sel_.f);   // (the room on the page stays in the cache)
            Loaded* R = load(&f);
            if (!R || !R->c.is_room || !R->c.room.script_size) continue;
            scr_start_ = 0;
            if (!scr_fresh(*R)) {
                line(f.stem + ": no run");
                continue;
            }
            while (!scr_census(*R) || !scr_cen_) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const ScrCensus& C = *scr_cen_;
            const VmWays w = room_ways(R->c.room, R->ed.scn_im, scr_.atoms);
            line(strfmt("%s: %zu cutscenes, %zu other, %d repeats, %d pieces, %d cameras', %zu start, %d never, %.0f ms, the run %.0f ms", f.stem.c_str(),
                        C.scenes.size(), C.rest.size(), C.dup, C.pieces, C.cam, C.runs.size(), C.never, C.ms, scr_.ms));
            for (const ScrCensus::Scene& x : C.scenes) {
                const ScrCensus::Part* p = C.part_of(x.sub);
                line(strfmt("  %s %d ticks %d-%d shots %d/%d by %s parts %s twins %zu%s%s%s%s", x.id.c_str(), x.sub, x.from, x.to, x.shots, x.scripted,
                            nums(x.by).c_str(), nums(x.parts).c_str(), x.twins.size(), x.story.empty() ? "" : (" story " + x.story).c_str(),
                            p ? strfmt(" run of %d", p->by).c_str() : "", !x.door.empty() ? " door" : "",
                            x.sub > 0 && x.door.empty() && w.inner(x.sub) && !p ? " INNER" : ""));
            }
            line("  other " + nums(C.rest));
            for (const auto& kv : C.part)
                if (kv.second.item < 0) line(strfmt("  routine %d in the run of %d%s: no item", kv.first, kv.second.by, kv.second.mash ? "" : ", no presses"));
        }
        done();
        return;
    }
    const int n = ++list_probe_n_;
    ImGuiIO& io = ImGui::GetIO();
    auto snap = [&](const std::string& name) {
        snap_path = path_u8(dir / name);
        line("shot " + name);
    };
    const ScrCensus& C = *scr_cen_;
    auto subs_s = [](const std::vector<int>& v) {
        std::string r;
        for (int s : v) r += strfmt(" %d", s);
        return r.empty() ? std::string(" -") : r;
    };
    if (n == 1) {
        base = scr_.tl->looks;
        std::set<std::string> ids;
        std::set<int> tw_subs;
        bool uniq = true, start0 = false;
        int twins = 0;
        for (const ScrCensus::Scene& x : C.scenes) {
            uniq = (ids.insert(x.id).second || x.other) && uniq;   // (S101) another run of an id listed: an item of its own
            start0 = start0 || x.sub == 0;
            for (const auto& t : x.twins) {
                uniq = ids.insert(t.first).second && uniq;
                twins++;
                if (t.second) tw_subs.insert(t.second);
            }
        }
        bool apart = true;   // no two cutscenes listed look the same (their looks, their lengths)
        for (size_t i = 0; i < C.scenes.size(); i++)
            for (size_t j = i + 1; j < C.scenes.size(); j++)
                apart = apart && !(C.scenes[i].look == C.scenes[j].look && C.scenes[i].to - C.scenes[i].from == C.scenes[j].to - C.scenes[j].from);
        int old_rest = 0;   // S30's Other routines: those with no cutscene of their own then (a copy of one was its own)
        for (int s : C.runs)
            if (!C.own.count(s) && !tw_subs.count(s)) old_rest++;
        const int now_items = (int)C.scenes.size() + (start0 ? 0 : 1) + (int)C.rest.size();
        const int old_items = (int)C.scenes.size() + twins + (start0 ? 0 : 1) + old_rest;
        line(strfmt("%s: the census - %zu cutscenes (%d copies under them), %zu routines with none kept; left out %d repeats, %d cameras' own; "
                    "%zu routines start, %d never; %.0f ms",
                    L.c.file ? L.c.file->name.c_str() : "?", C.scenes.size(), twins, C.rest.size(), C.dup, C.cam, C.runs.size(), C.never, C.ms));
        line(strfmt("the list: %d items (S30 had %d), Other routines %zu (S30 had %d)", now_items, old_items, C.rest.size(), old_rest));
        stories.clear();
        doors.clear();
        for (const ScrCensus::Scene& x : C.scenes) {
            std::string tw;
            for (const auto& t : x.twins) tw += strfmt(" %s(%d)", t.first.c_str(), t.second);
            line(strfmt("  %s: %s, ticks %d-%d, %d shots (%d of the script's camera), takes the %s; run by routines too:%s; copies:%s%s%s", x.id.c_str(),
                        x.sub ? strfmt("routine %d", x.sub).c_str() : "the room start", x.from, x.to, x.shots, x.scripted, x.why.c_str(),
                        subs_s(x.by).c_str(), tw.empty() ? " -" : tw.c_str(), x.story.empty() ? "" : ("; story moment: " + x.story).c_str(),
                        x.other ? "; another run of an id listed" : ""));
            if (!x.door.empty()) line("    a door scene: " + x.door);   // (S122)
            if (!x.door.empty() && doors.size() < 4) doors.push_back(x);
            if (!x.story.empty() && stories.size() < 4) stories.push_back(x);
        }
        // 09.12.2026 (S115): the names the list says its items by, the pieces under their scenes
        for (size_t i = 0; i < C.scenes.size(); i++) {
            const ScrCensus::Scene& x = C.scenes[i];
            const auto tt = scr_.titles.find(x.sub);
            const int u = i < C.under.size() ? C.under[i] : -1;
            line(strfmt("  name %s (routine %d): %s%s", x.id.c_str(), x.sub, tt != scr_.titles.end() ? tt->second.c_str() : x.sub == 0 ? "Room start" : "?",
                        u >= 0 ? strfmt("; under %s (routine %d)", C.scenes[u].id.c_str(), C.scenes[u].sub).c_str() : ""));
        }
        for (int s : C.rest) {
            const auto tt = scr_.titles.find(s);
            line(strfmt("  name routine %d: %s", s, tt != scr_.titles.end() ? tt->second.c_str() : "?"));
        }
        line(strfmt("story moments: %zu routines, %d runs%s", C.moment.size(), C.moment_runs, C.moment_cap ? ", the search stopped at its cap" : ""));
        for (int s : C.rest) {
            const auto a = C.alike.find(s);
            line(strfmt("  routine %d: from tick %d, differs in %d (1 the camera, 2 the pieces, 4 the bars); the same:%s", s, C.first.at(s), C.what.at(s),
                        a != C.alike.end() ? subs_s(a->second).c_str() : " -"));
        }
        const auto a0 = C.alike.find(0);
        line("  the room start's view at every tick:" + (a0 != C.alike.end() ? subs_s(a0->second) : std::string(" -")));
        line("  running a cutscene listed:" + subs_s(std::vector<int>(C.same.begin(), C.same.end())));
        line(strfmt("each cutscene once: %s; no two cutscenes listed look the same: %s", uniq && !C.scenes.empty() ? "ok" : "BAD", apart ? "ok" : "BAD"));
        picks = C.rest;
        nkept = picks.size();
        if (a0 != C.alike.end())
            for (size_t i = 0; i < a0->second.size() && i < 3; i++) picks.push_back(a0->second[i]);
        kept_looks.clear();
        return;
    }
    if (n >= 3 && (n - 3) / 6 < (int)picks.size()) {   // each picked, 6 frames: the run, the tick, its looks
        const size_t k = (size_t)(n - 3) / 6;
        const int f = (n - 3) % 6, s = picks[k];
        if (f == 0) scr_pick(s, std::string());
        if (f == 4) {
            const bool runs = scr_.tl && scr_start_ == s;
            const std::vector<VmLook> lk = runs ? trim(scr_.tl->looks) : std::vector<VmLook>(), b = trim(base);
            int d = -1;
            for (size_t i = 0, e = std::max(lk.size(), b.size()); runs && i < e && d < 0; i++)
                if (look_at(lk, i) != look_at(b, i)) d = (int)i;
            if (k < nkept) {
                const auto fi = C.first.find(s);
                const int want = fi != C.first.end() ? fi->second : -2;
                bool other = true;
                for (const auto& v : kept_looks) other = other && v != lk;
                kept_looks.push_back(lk);
                const bool ok = runs && d >= 0 && d == want && scr_tick_ == want && other;
                line(strfmt("routine %d (kept): runs %s, its view first not the room start's at tick %d (the census: %d), the tick now %d, "
                            "not as another kept %s: %s",
                            s, runs ? "yes" : "NO", d, want, scr_tick_, other ? "yes" : "NO", ok ? "ok" : "BAD"));
                if (k == 0) snap(strfmt("l1_routine_%d.png", s));
            } else {
                const bool ok = runs && d < 0;
                line(strfmt("routine %d (left out as the room start's): runs %s, its view %s: %s", s, runs ? "yes" : "NO",
                            d < 0 ? "the room start's at every tick" : strfmt("differs at tick %d", d).c_str(), ok ? "ok" : "BAD"));
            }
        }
        return;
    }
    // (S101) each cutscene of a story moment picked as a click on it in the list, 8 frames: its routine runs with the census's
    // flags, its cutscene as the census has it; another run of an id - an edit in it (Hide in its ticks 5-8, as scr_group_set) of
    // the keys of its groups (the bake's, and 5 made here: past its end, at a cut it has not, two at one tick - the later a Show
    // where it is shown, a Show at tick 60 where it is shown) keeps every key not at the edit's ticks as it was and in its order,
    // and the run's state is then what the edit asked (on copies: the bake as it was)
    const int n2 = n - 3 - 6 * (int)picks.size();
    if (n2 >= 0 && n2 / 8 < (int)stories.size()) {
        const ScrCensus::Scene& x = stories[(size_t)n2 / 8];
        const int f = n2 % 8;
        if (f == 0) scr_pick(x.sub, x.id);
        if (f == 6) {
            const VmScene* got = nullptr;
            if (scr_.tl && scr_start_ == x.sub)
                for (const VmScene& v : scr_.tl->scenes)
                    if (v.id == x.id && v.from == x.from && v.to == x.to) got = &v;
            const bool st = scr_.story.size() >= x.story.size() &&
                            scr_.story.compare(scr_.story.size() - x.story.size(), x.story.size(), x.story) == 0;
            line(strfmt("%s of routine %d picked: the run's story \"%s\" (the census: %s), its cutscene ticks %d-%d in the run %s: %s", x.id.c_str(), x.sub,
                        scr_.story.c_str(), x.story.c_str(), x.from, x.to, got ? "yes" : "NO", got && st ? "ok" : "BAD"));
            if (got && x.other) {
                json gs = json::array();
                for (const json& e : jarr(L.ed.disp, "scenes"))
                    if (jstr(e, "id") == x.id) gs = jarr(e, "groups");
                gs.push_back(json{{"name", "probe"},
                                  {"keys", json::array({json{{"tick", x.to - x.from + 100}, {"hide", true}},
                                                        json{{"tick", 3}, {"cut", "FFFF"}, {"after", 0}, {"hide", false}},
                                                        json{{"tick", 30}, {"hide", true}}, json{{"tick", 30}, {"hide", false}},
                                                        json{{"tick", 60}, {"hide", false}}})}});
                auto tick_of = [&](const json& k) { return scr_key_tick(*got, k); };
                const int a = got->from + 5, b = got->from + 8;   // the edit: Hide in ticks a-b, after them as it was
                int keys = 0, away = 0, here = 0, touched = 0, kept = 0, after_n = 0;
                bool order = true, state = true;
                for (const json& g0 : gs) {
                    KeyCh K = keys_split(g0, tick_of, got->from, got->to);
                    std::vector<std::pair<int, bool>> keep;
                    for (const auto& q : K.c[0])
                        if (q.first < a || q.first > b + 1) keep.push_back(q);
                    keep.push_back({a, true});
                    keep.push_back({b + 1, ch_at(K.c[0], b + 1)});
                    ch_norm(keep);
                    K.c[0] = keep;
                    json g = g0;
                    keys_edit(g, tick_of, got->from, got->to, K.c, [&](int t) { return scr_key_at(*got, t, false); });
                    const json &O = jarr(g0, "keys"), &R = jarr(g, "keys");
                    size_t j = 0;   // the keys not at the edit's ticks: in the keys after it, as they were, in their order
                    for (const json& k : O) {
                        keys++;
                        const int t = tick_of(k);
                        if (t < got->from || t > got->to) away++;
                        else here++;
                        if (t >= a && t <= b + 1) {
                            touched++;
                            continue;
                        }
                        while (j < R.size() && R[j] != k) j++;
                        if (j < R.size()) {
                            kept++;
                            j++;
                        } else
                            order = false;
                    }
                    after_n += (int)R.size();
                    for (int t = got->from; t <= got->to && state; t++) {   // the run's state now, tick by tick: what the edit asked
                        bool v[2] = {false, false};
                        int best = -1000000000;
                        for (const json& k : R) {
                            const int kt = tick_of(k);
                            if (kt < got->from || kt > got->to || kt > t || kt < best) continue;
                            best = kt;
                            v[0] = jbool(k, "hide", false);
                            v[1] = jbool(k, "one_sided", false);
                        }
                        state = v[0] == ch_at(K.c[0], t) && v[1] == ch_at(K.c[1], t);
                    }
                }
                line(strfmt("  its groups' keys: %d (5 made here), not met in this run %d, met %d, at the edit's ticks %d; kept as they were and "
                            "in their order %d of %d%s, keys after the edit %d; the run's state after it as asked %s: %s",
                            keys, away, here, touched, kept, keys - touched, order ? "" : " (NOT in their order)", after_n, state ? "yes" : "NO",
                            away >= 2 && here >= 3 && kept == keys - touched && order && state ? "ok" : "BAD"));
            }
        }
        return;
    }
    // (S122) each door scene picked as a click on it in the list, 10 frames: its routine runs the FOLLOWER line's scene (its id and
    // ticks as the census has them), the playhead 3 ticks into it, the view through its camera (Look through) - a shot each
    const int n3 = n2 - 8 * (int)stories.size();
    if (n3 >= 0 && n3 / 10 < (int)doors.size()) {
        const ScrCensus::Scene& x = doors[(size_t)n3 / 10];
        const int f = n3 % 10;
        if (f == 0) scr_pick(x.sub, x.id);
        if (f == 4) {
            scr_tick_ = x.from + 3;
            scr_play_ = false;
        }
        if (f == 6) {
            bool got = false;
            if (scr_.tl && scr_start_ == x.sub)
                for (const VmScene& v : scr_.tl->scenes) got = got || (v.id == x.id && v.from == x.from && v.to == x.to);
            const VmState* st = scr_state(scr_tick_);
            const bool cam = st && st->cam.scripted && !st->act[10].shown;
            const bool look = scr_door_cam(L, false);
            line(strfmt("door scene %s of routine %d picked (%s): in the run %s, ticks %d-%d; at tick %d the scene's camera, Regina hidden %s; "
                        "Look through %s: %s", x.id.c_str(), x.sub, x.door.c_str(), got ? "yes" : "NO", x.from, x.to, scr_tick_, cam ? "yes" : "NO",
                        look ? "yes" : "NO", got && cam && look ? "ok" : "BAD"));
        }
        if (f == 8) snap("door_" + x.id + ".png");
        return;
    }
    const int m = n3 - 10 * (int)doors.size();   // then the room start, the list opened with Other routines open
    if (m == 0) {
        scr_pick(0, std::string());
        list_open_ = true;
    }
    if (m == 3) io.AddMousePosEvent((scr_list_r_[0] + scr_list_r_[2]) / 2, (scr_list_r_[1] + scr_list_r_[3]) / 2);
    if (m == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (m == 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (m == 10) snap("l2_list.png");
    if (m == 13) io.AddKeyEvent(ImGuiKey_Escape, true);
    if (m == 14) io.AddKeyEvent(ImGuiKey_Escape, false);
    if (m == 18) {
        line(strfmt("the end: the room start runs (%s)", scr_start_ == 0 ? "ok" : "BAD"));
        done();
    }
}

// 07.11.2026 (player: "in the game pieces of the location are just not there - in the cutscene"): the scene view at each shot of
// the room start's cutscene - the whole room (Page through), the script's set (the pieces the script shows at the tick, as the
// dev game draws a scene with a bake now) and the script's set with the other shots' versions drawn (calc:vz_skip off, as the
// game's own rule in a scene since 22.09); the doc back as it was at the end
void App::scene_probe(Loaded& L) {
    json& D = L.ed.disp;
    const fs::path dir = u8path(scene_probe_);
    auto line = [&](const std::string& s) { scene_log_ += s + "\n"; };
    const int raw = ++scene_probe_n_;
    static int base = 0, same = 0;
    static size_t last_vis = (size_t)-1;
    static std::vector<int> T;
    const int n = raw - base;
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        scene_doc0_ = D;
        view_cam_ = -1;   // Modern
        disp_ghost_ = disp_other_ = disp_show_all_ = false;
        disp_box_through_ = true;   // (S53) as the box always is
        disp_sel_.clear();
        disp_gsel_ = 0;
    }
    if (n == 10) {
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw < 1200) {
            base++;
            return;
        }
        line(strfmt("settled on frame %d: room ST%s", raw, disp_.st.c_str()));
        scr_on_ = true;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_scene_ = -1;
        scr_set_only_ = false;
        scr_.sig.clear();
    }
    if (n == 14) {
        T.clear();
        if (!scr_.tl)
            line("the script did NOT run: " + scr_.err);
        else {
            const VmScene* sc = scr_tl_scene();
            line(strfmt("cutscene %s, ticks %d-%d", sc ? sc->id.c_str() : "-", sc ? sc->from : 0, sc ? sc->to : 0));
            for (int s = 0; s < (int)scr_.shots.size(); s++) {
                const ScrRun::Shot& x = scr_.shots[s];
                if (sc && (x.to < sc->from || x.from > sc->to)) continue;
                T.push_back(x.from + (x.to - x.from) / 2);
                line(strfmt("  %s: ticks %d-%d, %s, record %d - pictures at tick %d", scr_shot_label(L, s).c_str(), x.from, x.to,
                            x.scripted ? "the script's camera" : "the room's", x.rec, T.back()));
            }
        }
    }
    const int k = n - 20, per = 12;
    if (k >= 0 && k < (int)T.size() * 3 * per) {
        const int j = k / (3 * per), v = k % (3 * per) / per, f = k % per;
        static const char* const name[3] = {"whole", "set", "set_versions"};
        if (f == 0) {
            scr_tick_ = T[j];
            scr_set_only_ = v >= 1;
            if (v == 2) D["rules"]["calc:vz_skip"] = "0";
            else if (D.contains("rules") && D["rules"].is_object()) D["rules"].erase("calc:vz_skip");
        }
        if (f == per - 2) {
            const std::string nm = strfmt("s%d_%s.png", j + 1, name[v]);
            std::vector<uint32_t> px;
            int w = 0, h = 0;
            const bool ok = v3d_scene_.read_rgba(px, w, h) && w > 0;
            if (ok) write_png(dir / nm, w, h, px.data());
            line(strfmt("shot %d tick %d %-12s: drawn %zu, hidden %zu - %s %s", j + 1, T[j], name[v], disp_vis_.size(), disp_hidden_.size(),
                        nm.c_str(), ok ? "" : "FAILED"));
        }
    }
    if (n == 20 + (int)T.size() * 3 * per + 2) {
        D = scene_doc0_;
        scr_on_ = false;
        scr_set_only_ = false;
        view_cam_ = -1;
        if (FILE* t = fopen(path_u8(dir / "scene_probe.txt").c_str(), "w")) {
            fputs(scene_log_.c_str(), t);
            fclose(t);
        }
        scene_probe_n_ = -1000;
    }
}

// 13.11.2026 (S57, the player: "in every cutscene, while it plays, the rooms double and shift in space in the 3D view"; "one
// static room, the cameras move over it, the scripts switch the dynamic objects, that is all"): --play-probe <dir> (checks;
// --select A --item display, a temporary base and mods). Each cutscene of the list (four at most) played as a click on it plays
// it (Page through, Play, the free view the studio's own); at each tick it draws: each group's copies (the body's, each
// section's) and their boxes against the group's own in Display (all its places), the triangles drawn away from where the room
// has them; shots of the free view from two sides and of the scene's view at three ticks of each cutscene (the play paused)
void App::play_probe(Loaded& L) {
    const fs::path dir = u8path(play_probe_);
    auto line = [&](const std::string& s) { play_log_ += s + "\n"; };
    struct Box {
        int n = 0, lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
        void add(const MTri& t) {
            n++;
            for (const MVert& v : t.v) {
                const int c[3] = {v.x, v.y, v.z};
                for (int j = 0; j < 3; j++) {
                    lo[j] = std::min(lo[j], c[j]);
                    hi[j] = std::max(hi[j], c[j]);
                }
            }
        }
        std::string str() const {
            if (!n) return "-";
            return strfmt("%d at %d %d %d size %d %d %d", n, (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2, hi[0] - lo[0],
                          hi[1] - lo[1], hi[2] - lo[2]);
        }
        bool inside(const Box& o, int m) const {
            if (!n || !o.n) return false;
            for (int j = 0; j < 3; j++)
                if (lo[j] < o.lo[j] - m || hi[j] > o.hi[j] + m) return false;
            return true;
        }
    };
    const int raw = ++play_probe_n_;
    static int base = 0, same = 0, sc = -1, phase = 0, last_tick = -1, wait = 0, shot_k = 0, step = 0, bad_ticks = 0, ticks = 0;
    static size_t last_vis = (size_t)-1;
    static std::vector<std::pair<int, std::string>> list;
    static std::vector<int> at, recs;
    static int rec_i = 0;
    static std::map<uint32_t, Box> own;
    static Box room, pcs;   // pcs (S57): the pieces of picked polygons and of other rooms at every place Display has them
    const int n = raw - base;
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        view_cam_ = -1;
        view_regina_ = false;
        disp_ghost_ = disp_other_ = disp_show_all_ = false;
        disp_sel_.clear();
        disp_gsel_ = 0;
        scr_on_ = false;
        scr_play_ = false;
    }
    if (n == 10) {
        const bool cen = scr_census(L) && scr_cen_ && scr_cen_->err.empty();
        same = disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if ((same < 30 || !cen) && raw < 1500) {
            base++;
            return;
        }
        const std::vector<MTri> all = room_body_tris(L, true, nullptr, true);
        for (const MTri& t : all) {
            room.add(t);
            if (t.group == 0xFFFF) pcs.add(t);
            PolyKey k;
            if (poly_of(disp_.groups, t, k) && k.tq) own[k.gp].add(t);
        }
        if (cen)
            for (const ScrCensus::Scene& x : scr_cen_->scenes) list.push_back({x.sub, x.id});
        if (list.empty()) list.push_back({0, std::string()});
        if (const char* e = getenv("DCME_PROBE_RECS"))   // (S57) the cameras the view looks through, each cutscene played with each
                                                         // (S101: the run starts in the room's first fixed camera all the same)
            for (const char* p = e; *p;) {
                char* q = nullptr;
                const long r = strtol(p, &q, 10);
                if (q == p) break;
                if (r >= 0 && r < (long)L.c.room.cameras.size()) recs.push_back((int)r);
                p = *q == ',' ? q + 1 : q;
            }
        if (recs.empty()) recs.push_back(std::max(0, disp_shot_));
        line(strfmt("settled on frame %d: room ST%s, cutscenes in the list %d (census %s), the room's groups %d, its triangles %zu, its box %s", raw,
                    disp_.st.c_str(), (int)list.size(), cen ? "ok" : "none", (int)own.size(), all.size(), room.str().c_str()));
        for (const auto& [gp, b] : own) line(strfmt("  own %06X: %s", gp, b.str().c_str()));
        line(strfmt("  pieces of picked polygons and of other rooms (every place): %s", pcs.str().c_str()));
        phase = 1;
    }
    if (n <= 10 || phase == 0) return;
    if (wait > 0) {
        wait--;
        return;
    }
    if (phase == 1) {   // the next cutscene: as a click on it in the list
        if (sc < 0 || ++rec_i >= (int)recs.size()) {
            sc++;
            rec_i = 0;
        }
        if (sc >= (int)list.size() || sc >= 4) {
            line(strfmt("done: ticks looked at %d, with copies or pieces away %d", ticks, bad_ticks));
            if (FILE* t = fopen(path_u8(dir / "play_probe.txt").c_str(), "w")) {
                fputs(play_log_.c_str(), t);
                fclose(t);
            }
            scr_play_ = false;
            play_probe_n_ = -1000;
            return;
        }
        disp_shot_ = recs[(size_t)rec_i];   // the camera the view last looked through (S101: not the run's start any more)
        scr_pick(list[(size_t)sc].first, list[(size_t)sc].second);
        scr_on_ = true;
        scr_play_ = true;
        scr_play_to_ = -1;
        view_fit(L.c);   // Studio view
        last_tick = -1;
        at.clear();
        shot_k = 0;
        phase = 2;
        line(strfmt("cutscene %s, routine %d, view camera record %d: clicked (Page through %d, playing %d)", list[(size_t)sc].second.c_str(),
                    list[(size_t)sc].first, disp_shot_, (int)scr_on_, (int)scr_play_));
        scr_play_ = false;   // then tick by tick (the view's mesh is of the tick only; at 30 ticks a second play passes a few a frame)
        return;
    }
    if (phase == 2) {
        if (!scr_.tl) {
            if (raw % 200 == 0) line("  no run yet");
            return;
        }
        const bool fresh = disp_key_ == disp_view_key(L);
        if (fresh && scr_tick_ != last_tick) {
            const VmScene* scn = scr_tl_scene();
            if (at.empty() && scn) at = {std::min(scn->to, scn->from + 2), scn->from + (scn->to - scn->from) / 3, scn->from + (scn->to - scn->from) * 2 / 3, scn->to};
            last_tick = scr_tick_;
            ticks++;
            std::map<std::pair<uint32_t, int>, Box> cp;   // (group, slot: -1 the body, -2 none) -> its drawn triangles
            std::map<int, Box> pc;                         // (S57) the pieces with triangles of their own, by slot
            int nfar = 0;   // (far: a macro of windows.h)
            std::set<uint32_t> far_g;
            for (size_t m = 0; m < disp_vis_.size() && m < disp_mesh_.size(); m++) {
                const int i = disp_vis_[m];
                if (i < 0 || i >= (int)disp_all_keys_.size() || i >= (int)disp_all_.size()) continue;
                const PolyKey& k = disp_all_keys_[(size_t)i];
                const uint32_t gp = k.tq ? k.gp : 0;
                cp[{gp, i < (int)scr_src_.size() ? scr_src_[(size_t)i] : -2}].add(disp_mesh_[m]);
                if (disp_all_[(size_t)i].group == 0xFFFF) pc[i < (int)scr_src_.size() ? scr_src_[(size_t)i] : -2].add(disp_mesh_[m]);
                const MTri &a = disp_mesh_[m], &b = disp_all_[(size_t)i];
                int d = 0;
                for (int v = 0; v < 3; v++) d = std::max({d, abs(a.v[v].x - b.v[v].x), abs(a.v[v].y - b.v[v].y), abs(a.v[v].z - b.v[v].z)});
                if (d > 100) {
                    nfar++;
                    far_g.insert(gp);
                }
            }
            std::map<uint32_t, std::vector<std::pair<int, Box>>> by;
            for (const auto& [key, b] : cp) by[key.first].push_back({key.second, b});
            std::string bad;
            for (const auto& [gp, v] : by) {
                if (!gp) continue;
                const auto o = own.find(gp);
                int sum = 0;
                for (const auto& c : v) sum += c.second.n;
                const bool copies = v.size() > 1;
                bool away = false;
                for (const auto& c : v) away = away || o == own.end() || !c.second.inside(o->second, 60);
                const bool more = o != own.end() && sum > o->second.n;
                if (!copies && !away && !more) continue;
                bad += strfmt("\n    %06X%s%s%s - own %s", gp, copies ? " COPIES" : "", away ? " AWAY" : "", more ? " MORE" : "",
                              o != own.end() ? o->second.str().c_str() : "none");
                for (const auto& c : v) bad += strfmt("\n      slot %d: %s", c.first, c.second.str().c_str());
            }
            {   // (S57) each piece once, inside where Display has the pieces, no more triangles than they have there
                int pn = 0;
                std::string ps;
                bool pbad = false;
                for (const auto& [slot, b] : pc) {
                    pn += b.n;
                    const bool in = b.inside(pcs, 60);
                    pbad = pbad || !in || slot < 0;
                    ps += strfmt("\n      piece slot %d: %s%s", slot, b.str().c_str(), in ? "" : " AWAY");
                }
                if (pn > pcs.n) pbad = true;
                if (pbad) bad += strfmt("\n    PIECES drawn %d (Display has %d)%s", pn, pcs.n, ps.c_str());
                else if (pn) bad_ok_ = strfmt("; pieces %d in %zu slots, at their places", pn, pc.size());
                else bad_ok_.clear();
            }
            const VmState* st = scr_state(scr_tick_);
            const int s = scr_shot_of(scr_tick_);
            std::string fg;
            for (uint32_t g : far_g) fg += strfmt(" %06X", g);
            const bool any = !bad.empty() || nfar > 0;
            bad_ticks += any ? 1 : 0;
            line(strfmt("  tick %d (%s) camera rec %d eye %.0f %.0f %.0f: drawn %zu of %zu, groups %zu%s%s%s", scr_tick_,
                        s >= 0 ? scr_shot_label(L, s).c_str() : "-", st ? st->cam.rec : -1, st ? st->cam.eye[0] : 0.0f, st ? st->cam.eye[1] : 0.0f,
                        st ? st->cam.eye[2] : 0.0f, disp_vis_.size(), disp_all_.size(), by.size(),
                        any ? "" : (" - one copy each, at their places" + bad_ok_).c_str(),
                        nfar ? strfmt("; %d triangles drawn away from the room's own corners:%s", nfar, fg.c_str()).c_str() : "", bad.c_str()));
            if (shot_k < (int)at.size() && scr_tick_ >= at[(size_t)shot_k]) {
                scr_play_ = false;
                phase = 3;
                step = 0;
                return;
            }
        }
        if (fresh && scr_tick_ == last_tick && !scr_jump_) {
            const VmScene* scn = scr_tl_scene();
            const int end = scn ? scn->to : scr_.tl->end;
            if (scr_tick_ < end) scr_tick_++;
            else {
                line(strfmt("  the end at tick %d", scr_tick_));
                phase = 1;
            }
        }
        return;
    }
    if (phase == 3) {   // shots at the tick: the free view from two sides, the scene's view
        static const float ang[2][2] = {{0.6f, 0.35f}, {2.5f, 0.12f}};
        if (step == 0 || step == 2) {
            float lo[3], hi[3];
            for (int j = 0; j < 3; j++) {
                const float m = (room.hi[j] - room.lo[j]) * 0.15f;
                lo[j] = room.lo[j] - m;
                hi[j] = room.hi[j] + m;
            }
            v3d_.fit_box(lo, hi);
            v3d_.set_angles(ang[step / 2][0], ang[step / 2][1]);
            step++;
            wait = 3;
            return;
        }
        if (step == 1 || step == 3) {
            std::vector<uint32_t> px;
            int w = 0, h = 0;
            const std::string nm = strfmt("c%d_r%d_t%d_%c.png", sc + 1, disp_shot_, scr_tick_, step == 1 ? 'a' : 'b');
            const bool ok = v3d_.read_rgba(px, w, h) && w > 0;
            if (ok) write_png(dir / nm, w, h, px.data());
            line(strfmt("  shot %s%s", nm.c_str(), ok ? "" : " FAILED"));
            if (step == 3) {
                const std::string ng = strfmt("c%d_r%d_t%d_game.png", sc + 1, disp_shot_, scr_tick_);
                const bool og = v3d_scene_ok_ && v3d_scene_.read_rgba(px, w, h) && w > 0;
                if (og) write_png(dir / ng, w, h, px.data());
                line(strfmt("  shot %s%s", ng.c_str(), og ? "" : " (no scene view)"));
                shot_k++;
                phase = 2;
                return;
            }
            step++;
        }
    }
}

// 12.11.2026 (S48): --scnpages-probe <dir> --scnpages-room B (checks; --select A --item display, a temporary base and mods): the
// player's "why in the scenes of Display, while they play, are the textures wrong at times". A scene of room A, then of B, then A
// and B again; in each room after the first the scene view's picture as drawn against the same mesh on pages decoded anew from
// this room's video memory. The first round the old way (the pages kept from room to room: the fault seen), the second as now
// (they go with the room: the same picture). Also how many pages and palettes of this room's mesh the room before drew too and
// decoded differently (none - nothing to see)
void App::sp_probe(Loaded& L) {
    const fs::path dir = u8path(sp_probe_);
    const fs::path txt = dir / "scnpages_probe.txt";
    const int raw = ++sp_probe_n_;
    static int step = 0, at = 0, same = 0, visit = 0, fails = 0, kdiff = 0, w1 = 0, h1 = 0;
    static size_t last_vis = (size_t)-1;
    static const DiscFile* fa = nullptr;
    static const DiscFile* fb = nullptr;
    static const DiscFile* want = nullptr;
    static Vram vprev;
    static std::set<uint32_t> kprev;
    static std::vector<uint32_t> p1;
    static std::string lab;
    auto line = [&](const std::string& s) {   // each line at once: a run cut by its timeout keeps what it found
        if (FILE* f = fopen(path_u8(txt).c_str(), "a")) {
            fprintf(f, "%s\n", s.c_str());
            fclose(f);
        }
    };
    auto finish = [&]() {
        scr_on_ = false;
        scr_pages_keep_ = false;
        line(strfmt("fails %d", fails));
        sp_probe_n_ = -1000;
    };
    if (raw == 1) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* f = fopen(path_u8(txt).c_str(), "w")) fclose(f);
        fa = L.c.file;
        for (auto& x : disc_.files)
            if (x.cat == "rooms" && x.stem == upper(sp_room_)) fb = &x;
        if (!fa || !fb || fa == fb) {
            line("no second room " + sp_room_);
            fails++;
            finish();
            return;
        }
        line(strfmt("rooms %s and %s; the view textured %d", fa->stem.c_str(), fb->stem.c_str(), (int)v3d_.textured));
        scr_pages_keep_ = true;   // the first round the old way
        want = fa;
        step = 1;
        at = raw;
    }
    if (raw > 6000) {
        line(strfmt("gave up at step %d, visit %d", step, visit));
        fails++;
        finish();
        return;
    }
    if (L.c.file != want) return;   // the room still being opened
    if (step == 1) {   // the room settled (as --scene-probe), then its script run from the start
        view_cam_ = -1;
        disp_ghost_ = disp_other_ = disp_show_all_ = false;
        disp_box_through_ = true;   // (S53) as the box always is
        disp_sel_.clear();
        disp_gsel_ = 0;
        const bool answered = !calc_on_ || !calc_.setup().ok || (bool)calc_ans_;
        same = answered && disp_vis_.size() == last_vis ? same + 1 : 0;
        last_vis = disp_vis_.size();
        if (same < 30 && raw - at < 1200) return;
        scr_on_ = true;
        scr_start_ = 0;
        scr_tick_ = 0;
        scr_scene_ = -1;
        scr_set_only_ = false;
        scr_.sig.clear();
        step = 2;
        at = raw;
        return;
    }
    if (step == 2) {   // the script ran: a tick in the middle of a shot of its scene (of the script's camera first)
        if (!scr_.tl || scr_.f != L.c.file) {
            if (raw - at > 900) {
                line(std::string("the script did NOT run in ") + L.c.file->stem + ": " + scr_.err);
                fails++;
                finish();
            }
            return;
        }
        const VmScene* sc = scr_tl_scene();
        int t = -1;
        for (int pass = 0; pass < 2 && t < 0; pass++)
            for (const ScrRun::Shot& x : scr_.shots) {
                if (sc && (x.to < sc->from || x.from > sc->to)) continue;
                if (pass == 0 && !x.scripted) continue;
                t = x.from + (x.to - x.from) / 2;
                break;
            }
        if (t < 0 && !scr_.shots.empty()) t = scr_.shots[0].from + (scr_.shots[0].to - scr_.shots[0].from) / 2;
        scr_tick_ = std::max(0, t);
        lab = strfmt("%s tick %d", L.c.file->stem.c_str(), scr_tick_);
        step = 3;
        at = raw;
        return;
    }
    if (step == 3) {   // the scene view drew this tick's mesh
        if (!(v3d_scene_ok_ && scr_mesh_key_ == disp_key_ && raw - at >= 14)) {
            if (raw - at > 900) {
                line("the scene view did NOT draw " + lab);
                fails++;
                finish();
            }
            return;
        }
        const Vram& v = room_vram(L);
        std::set<uint32_t> keys;
        for (const MTri& t : disp_mesh_)
            if (t.tpage != 0xFFFF) keys.insert(((uint32_t)t.tpage << 16) | t.clut);
        if (visit > 0) {
            int shared = 0;
            kdiff = 0;
            std::vector<uint32_t> a, b;
            for (uint32_t k : keys)
                if (kprev.count(k)) {
                    shared++;
                    const uint16_t tp = (uint16_t)(k >> 16), cl = (uint16_t)(k & 0xFFFF);
                    vprev.decode_rect(tp, clut_x(cl), clut_y(cl), 0, 0, 256, 256, a, 0xBF);
                    v.decode_rect(tp, clut_x(cl), clut_y(cl), 0, 0, 256, 256, b, 0xBF);
                    if (a != b) kdiff++;
                }
            line(strfmt("%s, %s: its mesh %zu triangles on %zu pages and palettes, %d of them the room before drew too, %d decoded differently there",
                        scr_pages_keep_ ? "the old way" : "now", lab.c_str(), disp_mesh_.size(), keys.size(), shared, kdiff));
            p1.clear();
            if (!v3d_scene_.read_rgba(p1, w1, h1) || w1 <= 0) {
                line("  the scene view's picture FAILED");
                fails++;
                finish();
                return;
            }
            write_png(dir / strfmt("%d_%s_drawn.png", visit, L.c.file->stem.c_str()), w1, h1, p1.data());
            v3d_scene_.forget_pages();   // the same mesh on pages decoded anew from this room's video memory
            scr_mesh_key_.clear();
            step = 4;
            at = raw;
        } else {
            line(strfmt("the old way, %s: its mesh %zu triangles on %zu pages and palettes (the first room: its pages made here)", lab.c_str(),
                        disp_mesh_.size(), keys.size()));
            step = 5;
        }
        vprev = v;
        kprev = keys;
        if (step == 4) return;
    }
    if (step == 4) {
        if (!(scr_mesh_key_ == disp_key_ && raw - at >= 10)) {
            if (raw - at > 600) {
                line("  the scene view did NOT draw again " + lab);
                fails++;
                finish();
            }
            return;
        }
        std::vector<uint32_t> p2;
        int w2 = 0, h2 = 0;
        if (!v3d_scene_.read_rgba(p2, w2, h2) || w2 != w1 || h2 != h1) {
            line("  the picture on pages decoded anew FAILED");
            fails++;
            finish();
            return;
        }
        write_png(dir / strfmt("%d_%s_fresh.png", visit, L.c.file->stem.c_str()), w2, h2, p2.data());
        long n = 0;
        for (size_t i = 0; i < p1.size() && i < p2.size(); i++) n += p1[i] != p2[i] ? 1 : 0;
        const bool old = scr_pages_keep_;
        const bool ok = old ? (kdiff == 0 || n > 0) : n == 0;
        if (!ok) fails++;
        line(strfmt("  the picture as drawn against the same mesh on pages decoded anew: %ld of %d pixels differ (%s)", n, w1 * h1,
                    old ? (n > 0 ? "the fault seen" : kdiff ? "BAD: the fault not seen" : "nothing to see") : (n == 0 ? "ok" : "BAD")));
        step = 5;
    }
    if (step == 5) {   // the next room: A, B the old way; then A, B as now
        visit++;
        if (visit == 2) scr_pages_keep_ = false;
        if (visit >= 4) {
            finish();
            return;
        }
        want = want == fa ? fb : fa;
        same = 0;
        last_vis = (size_t)-1;
        select(Sel{want, K_DISPLAY, -1, -1});
        step = 1;
        at = raw;
    }
}

}  // namespace dc
