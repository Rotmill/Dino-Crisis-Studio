#include "room_states.h"

#include "pieces.h"   // 13.11.2026 (S50): kNewPieceAt - a new command's key, as the pieces' "at"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace dc {

namespace {

constexpr int kMaxTries = 256;   // flag combinations replayed at most
constexpr int kMaxSet = 3;       // flags set at once (a moment of the story is one or two)

// one replay of the script as the game's room build walks it (rb_run): calls run in place, a jump goes to its target, BRANCH
// reads the word the last TESTFLAG set (set 2, clear 64; jump n taken if n == 0 or bit n of it), CREATE / DESTROY / SHOW of
// category 3 change the slots of the section table; a command already passed in this walk ends it (loops)
struct Replay {
    const std::vector<ScriptAtom>& A;
    std::vector<int> dir;                // subroutine -> atom
    std::map<int64_t, int> by_old;       // old place -> atom (a removed target: the next one that is left)
    std::map<int, int> by_nid;           // a new command's label -> atom
    const std::map<int, bool>* fixed = nullptr;
    std::map<int, bool> wrote;           // Set flag in this walk (the start's reach its shot's routine)
    std::vector<int> free;               // flags asked that `fixed` has no value for, in the order asked
    std::set<int64_t>* met = nullptr;
    int phase = 0, picked = -1, steps = 0;
    // 11.11.2026 (S38f, room_sub_flags): off - a FORK is only noted (a task of its own: not walked), `want` run or gone to as
    // well; the actors the walk leaves in the room (ACTOR unless its death flag is set, DESTROY of category 2)
    bool fork_calls = true;
    int want = -1;
    std::set<int> forked;
    bool actor_on[10] = {};
    struct Slot { bool used = false, vis = false; uint32_t gp = 0; int64_t at = 0; };
    Slot slot[64];
    std::set<int> seen;
    std::vector<int>* trace = nullptr;   // (S50) the slot commands walked, in order (their atoms)
    const std::set<int> kept;            // (S200) the slots of the player's own pieces: the game makes their DESTROY empty

    explicit Replay(const std::vector<ScriptAtom>& a) : A(a), kept(script_kept_slots(a)) {}
    // (S50) a CREATE's key: its old place; a new command (#N) - kNewPieceAt + N, as the pieces' "at" (it was -1 - N: no piece had it)
    static int64_t key_of(const ScriptAtom& a) {
        return a.old >= 0 ? a.old : a.nid >= 0 ? (int64_t)kNewPieceAt + a.nid : -1;
    }

    void reset() {
        for (Slot& s : slot) s = Slot();
        wrote.clear();
        seen.clear();
        forked.clear();
        for (bool& a : actor_on) a = false;
        phase = 0;
        picked = -1;
        steps = 0;
    }
    int target(const ScriptAtom& a) const {
        for (const ScriptSym& s : a.syms) {
            if (s.at != 2 || s.type != 0) continue;
            if (s.tnew >= 0) {
                auto it = by_nid.find(s.tnew);
                return it == by_nid.end() ? -1 : it->second;
            }
            auto it = by_old.lower_bound((int64_t)s.target);
            return it == by_old.end() ? -1 : it->second;
        }
        return -1;
    }
    bool flag(int key) {
        auto w = wrote.find(key);
        if (w != wrote.end()) return w->second;
        auto f = fixed->find(key);
        if (f != fixed->end()) return f->second;
        if (key / 1000 == 3) return false;   // room signals: clear when the room is entered (its start sets the ones it needs)
        if (std::find(free.begin(), free.end(), key) == free.end()) free.push_back(key);
        return false;
    }
    void sub(int k, int depth) {
        if (depth > 8 || k < 0 || k >= (int)dir.size() || dir[k] < 0) return;
        int i = dir[k], cond = 0;
        while (i >= 0 && i < (int)A.size() && steps++ < 20000) {
            if (!seen.insert(i).second) return;
            const ScriptAtom& a = A[i];
            if (a.kind != ScriptAtom::OP || a.b.size() < 4) return;
            const Bytes& b = a.b;
            const int op = b[0];
            const int s16 = (int)(int16_t)(b[2] | (b[3] << 8));
            if (op == 0x04 || op == 0x10) return;
            if (!fork_calls && (op == 0x01 || ((op == 0x0F || op == 0x05) && s16 == want))) {   // (S38f) started, not walked
                forked.insert(s16);
                if (op == 0x05) return;
                i++;
                continue;
            }
            if (op == 0x0F || op == 0x01) { sub(s16, depth + 1); i++; continue; }
            if (op == 0x05) { sub(s16, depth + 1); return; }
            if (op == 0x0C) { i = target(a); continue; }
            if (op == 0x0E) {
                const int n = (int8_t)b[1];
                i = n == 0 || (n > 0 && n < 31 && ((cond >> n) & 1)) ? target(a) : i + 1;
                continue;
            }
            if (op == 0x28 && b[2] >= 12) return;   // the game's handler does not move on (the task stands)
            if (op == 0x26) cond = flag(b[1] * 1000 + b[2]) ? 2 : 64;
            else if (op == 0x25) wrote[b[1] * 1000 + b[2]] = b[3] != 0;
            else if (op == 0x22) picked = b[1];
            else if (op == 0x2A && b.size() >= 8 && picked == 5 && b[2] == 10)   // the camera's phase
                phase = (int)(int32_t)(b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t)b[7] << 24));
            else if (op == 0x23 && b.size() >= 24) {
                const int64_t at = key_of(a);
                if (met) met->insert(at);
                if (b[1] < 64)
                    slot[b[1]] = {true, true, ((uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24)) & 0x1FFFFFu, at};
                if (trace && b[1] < 64) trace->push_back(i);
            } else if (op == 0x2F && b[1] == 3 && b[2] < 64) {
                if (!kept.count(b[2])) {
                    slot[b[2]] = Slot();
                    if (trace) trace->push_back(i);
                }
            } else if (op == 0x48 && b[1] == 3 && b[2] < 64) {
                slot[b[2]].vis = b[3] == 1;   // 06.11: the game shows only on 1 (g5 0x48)
                if (trace) trace->push_back(i);
            }
            else if (!fork_calls && op == 0x20 && b.size() >= 5 && b[1] < 10) {   // (S38f) ACTOR: none while its death flag is set
                const int k = 4000 + b[4];
                const auto w = wrote.find(k);
                const auto f = fixed->find(k);
                actor_on[b[1]] = !(b[4] && (w != wrote.end() ? w->second : f != fixed->end() && f->second));
            } else if (!fork_calls && op == 0x2F && b[1] == 2 && b[2] < 10) actor_on[b[2]] = false;
            i++;
        }
    }
    // (S38f) every path of routine k and of what it runs and starts: the routines, the actors it picks (SELECT 2 n), makes (ACTOR)
    void reach(int k, int depth, std::set<int>& subs, std::set<int>& sel, std::set<int>& made) const {
        if (depth > 6 || k < 0 || k >= (int)dir.size() || dir[k] < 0 || !subs.insert(k).second) return;
        std::vector<int> todo = {dir[k]};
        std::set<int> vis;
        while (!todo.empty()) {
            int i = todo.back();
            todo.pop_back();
            while (i >= 0 && i < (int)A.size() && vis.insert(i).second) {
                const ScriptAtom& a = A[i];
                if (a.kind != ScriptAtom::OP || a.b.size() < 4) break;
                const Bytes& b = a.b;
                const int op = b[0];
                const int s16 = (int)(int16_t)(b[2] | (b[3] << 8));
                if (op == 0x04 || op == 0x10) break;
                if (op == 0x05) {
                    reach(s16, depth + 1, subs, sel, made);
                    break;
                }
                if (op == 0x0F || op == 0x01) reach(s16, depth + 1, subs, sel, made);
                if (op == 0x0C) {
                    i = target(a);
                    continue;
                }
                if (op == 0x0E) todo.push_back(target(a));
                if (op == 0x22 && b[1] == 2 && b[2] < 10) sel.insert(b[2]);
                if (op == 0x20 && b[1] < 10) made.insert(b[1]);
                i++;
            }
        }
    }
    void collect(std::set<int64_t>& shown, std::set<uint32_t>& groups) const {
        for (const Slot& s : slot)
            if (s.used && s.vis && s.gp >= 0x100000u && s.gp < 0x200000u) { shown.insert(s.at); groups.insert(s.gp); }
    }
    void collect_pieces(std::vector<RoomPiece>& out) const {   // (S50) shown or hidden, one entry a command
        for (int k = 0; k < 64; k++) {
            const Slot& s = slot[k];
            if (!s.used || s.gp < 0x100000u || s.gp >= 0x200000u) continue;
            bool had = false;
            for (RoomPiece& p : out)
                if (p.at == s.at) {
                    p.vis = p.vis || s.vis;
                    had = true;
                }
            if (!had) out.push_back({k, s.at, s.gp, s.vis});
        }
    }
};

int16_t rec_s16(const CameraRec& c, int o) { return (int16_t)(c.raw[o] | (c.raw[o + 1] << 8)); }

float quad_area(const float* q) {
    float a = 0.f;
    for (int j = 0; j < 4; j++) a += q[j * 2] * q[((j + 1) % 4) * 2 + 1] - q[((j + 1) % 4) * 2] * q[j * 2 + 1];
    return fabsf(a) * 0.5f;
}

bool in_quad(const float* q, float x, float z) {
    int s = 0;
    for (int j = 0; j < 4; j++) {
        const float ax = q[j * 2], az = q[j * 2 + 1], bx = q[((j + 1) % 4) * 2], bz = q[((j + 1) % 4) * 2 + 1];
        const float cr = (bx - ax) * (z - az) - (bz - az) * (x - ax);
        if (cr > 1e-3f) { if (s < 0) return false; s = 1; }
        else if (cr < -1e-3f) { if (s > 0) return false; s = -1; }
    }
    return true;
}

// the records whose routine the game replays in phase ph (rp_classify): the phase's own; another phase's whose zone lies
// mostly outside the phase's zones (a part of the room the script switches to on the way); not another version of the same places
std::vector<int> live_shots(const RoomInfo& r, int ph) {
    const int n = std::min<int>((int)r.cameras.size(), 64);
    std::vector<std::array<float, 8>> q(n);
    std::vector<char> act(n);
    for (int c = 0; c < n; c++) {
        for (int j = 0; j < 8; j++) q[c][j] = (float)rec_s16(r.cameras[c], 4 + j * 2);
        act[c] = ph >= 0 && ph < 4 && (((r.cameras[c].raw[1] & 0x0F) >> ph) & 1);
    }
    std::vector<int> out;
    for (int c = 0; c < n; c++) {
        if (!r.cameras[c].raw[2]) continue;
        if (act[c]) { out.push_back(c); continue; }
        int in = 0, tot = 0;
        if (quad_area(q[c].data()) >= 1.f)
            for (int a = 0; a < 5; a++)
                for (int b = 0; b < 5; b++) {
                    const float u = (a + 0.5f) / 5.f, v = (b + 0.5f) / 5.f;
                    const float x0 = q[c][0] + u * (q[c][2] - q[c][0]), z0 = q[c][1] + u * (q[c][3] - q[c][1]);
                    const float x1 = q[c][6] + u * (q[c][4] - q[c][6]), z1 = q[c][7] + u * (q[c][5] - q[c][7]);
                    const float x = x0 + v * (x1 - x0), z = z0 + v * (z1 - z0);
                    tot++;
                    for (int o = 0; o < n; o++)
                        if (act[o] && o != c && r.cameras[o].raw[2] && quad_area(q[o].data()) >= 1.f && in_quad(q[o].data(), x, z)) { in++; break; }
                }
        if (!(tot > 0 && in * 2 >= tot)) out.push_back(c);
    }
    return out;
}

}  // namespace

RoomStates room_states(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms) {
    RoomStates out;
    Replay R(atoms);
    R.dir = script_dir_atoms(orig, atoms);
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].kind == ScriptAtom::DIR) continue;
        if (atoms[i].old >= 0) R.by_old.emplace(atoms[i].old, (int)i);
        if (atoms[i].nid >= 0) R.by_nid.emplace(atoms[i].nid, (int)i);
    }
    if (R.dir.empty()) return out;
    R.met = &out.met;
    std::map<int, bool> fixed;
    R.fixed = &fixed;
    // the flags set, all others clear: none first, then each flag a replay asked, then pairs of them... (the fewest flags first)
    std::vector<std::vector<int>> queue = {{}};
    std::set<std::vector<int>> queued = {{}};
    for (size_t qi = 0; qi < queue.size(); qi++) {
        if (out.tried >= kMaxTries) { out.capped = true; break; }
        out.tried++;
        const std::vector<int> set = queue[qi];
        fixed.clear();
        for (int f : set) fixed[f] = true;
        R.free.clear();
        RoomState s;
        R.reset();
        R.sub(0, 0);
        s.phase = R.phase;
        s.shots = live_shots(r, s.phase);
        if (s.shots.empty()) {
            R.collect(s.shown, s.groups);
            R.collect_pieces(s.pieces);
        }
        for (int c : s.shots) {
            R.reset();
            R.sub(0, 0);
            R.seen.clear();
            R.picked = -1;
            R.sub(r.cameras[c].raw[2], 0);
            R.collect(s.shown, s.groups);
            R.collect_pieces(s.pieces);
        }
        if ((int)set.size() < kMaxSet)
            for (int f : R.free) {
                std::vector<int> more = set;
                more.push_back(f);
                std::sort(more.begin(), more.end());
                if (queued.insert(more).second) queue.push_back(std::move(more));
            }
        bool same = false;
        for (const RoomState& o : out.list) same = same || o.shown == s.shown;
        if (same) continue;                  // the same look with fewer flags is in already
        for (int f : set) s.flags.push_back({f, true});
        out.any.insert(s.shown.begin(), s.shown.end());   // (S53)
        out.list.push_back(std::move(s));
    }
    return out;
}

// 11.11.2026 (S38f): see room_states.h - as room_states, the fewest flags first (each flag a replay asked: one more to set)
bool room_sub_flags(const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, int sub, const std::map<int, bool>& base,
                    std::map<int, bool>& out, std::string* why) {
    const std::map<int, bool> b0 = base;   // out may be base
    out = b0;
    if (why) why->clear();
    Replay R(atoms);
    R.dir = script_dir_atoms(orig, atoms);
    if (sub <= 0 || sub >= (int)R.dir.size() || R.dir[sub] < 0 || R.dir[0] < 0) return false;
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].kind == ScriptAtom::DIR) continue;
        if (atoms[i].old >= 0) R.by_old.emplace(atoms[i].old, (int)i);
        if (atoms[i].nid >= 0) R.by_nid.emplace(atoms[i].nid, (int)i);
    }
    R.fork_calls = false;
    R.want = sub;
    std::set<int> subs, sel, made;
    R.reach(sub, 0, subs, sel, made);
    std::vector<int> need;
    for (int n : sel)
        if (!made.count(n)) need.push_back(n);
    if (need.empty()) return false;
    std::map<int, bool> fixed;
    R.fixed = &fixed;
    auto started = [&]() {   // the room start starts it, or a routine it starts may (any path)
        if (R.forked.count(sub)) return true;
        for (int f : R.forked) {
            std::set<int> s2, a2, m2;
            R.reach(f, 0, s2, a2, m2);
            if (s2.count(sub)) return true;
        }
        return false;
    };
    std::vector<std::vector<int>> queue = {{}};
    std::set<std::vector<int>> queued = {{}};
    for (size_t qi = 0; qi < queue.size() && qi < (size_t)kMaxTries; qi++) {
        const std::vector<int> set = queue[qi];
        fixed = b0;
        for (int f : set) fixed[f] = true;
        R.free.clear();
        R.reset();
        R.sub(0, 0);
        bool there = true;
        for (int n : need) there = there && R.actor_on[n];
        if (set.empty() && there) return false;   // the state's flags leave them in the room: as it is
        if (there && started()) {
            for (int f : set) {
                out[f] = true;
                if (why) *why += strfmt("%s%d/%d set", why->empty() ? "" : ", ", f / 1000, f % 1000);
            }
            return true;
        }
        if ((int)set.size() < kMaxSet)
            for (int f : R.free) {
                std::vector<int> more = set;
                more.push_back(f);
                std::sort(more.begin(), more.end());
                if (queued.insert(more).second) queue.push_back(std::move(more));
            }
    }
    return false;
}

// 13.11.2026 (S50): see room_states.h
std::vector<RoomScene> room_scenes(const RoomInfo& r, const ScriptImage& orig, const std::vector<ScriptAtom>& atoms, const RoomState& st) {
    std::vector<RoomScene> out;
    Replay R(atoms);
    R.dir = script_dir_atoms(orig, atoms);
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].kind == ScriptAtom::DIR) continue;
        if (atoms[i].old >= 0) R.by_old.emplace(atoms[i].old, (int)i);
        if (atoms[i].nid >= 0) R.by_nid.emplace(atoms[i].nid, (int)i);
    }
    if (R.dir.empty()) return out;
    // no scene of its own: the room start, the cameras' own routines, a routine another one calls or goes on in (a part of it)
    std::set<int> part = {0};
    for (const CameraRec& c : r.cameras) part.insert(c.raw[2]);
    for (const ScriptAtom& a : atoms)
        if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && (a.b[0] == 0x0F || a.b[0] == 0x05)) part.insert((int)(int16_t)(a.b[2] | (a.b[3] << 8)));
    std::map<int, bool> fixed;
    for (const auto& f : st.flags) fixed[f.first] = f.second;
    R.fixed = &fixed;
    using Tab = std::map<int, std::vector<RoomPiece>>;
    Tab start;   // the slots as the state leaves them
    for (const RoomPiece& p : st.pieces) start[p.slot].push_back(p);
    auto pic = [](const Tab& tab) {
        std::set<int64_t> s;
        for (const auto& kv : tab)
            for (const RoomPiece& p : kv.second)
                if (p.vis) s.insert(p.at);
        return s;
    };
    // routine k walked (with the flags R wrote before), its slot commands onto `tab` -> the steps of `sc`
    auto walk = [&](int k, Tab& tab, RoomScene& sc) {
        std::vector<int> tr;
        R.seen.clear();
        R.steps = 0;
        R.trace = &tr;
        R.sub(k, 0);
        R.trace = nullptr;
        RoomStep cur;
        int last = -9;
        auto flush = [&]() {
            if (!cur.slots.empty()) {
                cur.shown = pic(tab);
                if (cur.shown != sc.steps.back().shown) {
                    for (int s : cur.slots) sc.slots.insert(s);
                    cur.sub = k;
                    sc.steps.push_back(std::move(cur));
                }
            }
            cur = RoomStep();
        };
        for (int i : tr) {
            if (i != last + 1) flush();   // another moment: something else ran between them
            last = i;
            const ScriptAtom& a = atoms[(size_t)i];
            const Bytes& b = a.b;
            const int64_t at = Replay::key_of(a);
            if (cur.slots.empty()) cur.at = at;
            int sl = -1;
            if (b[0] == 0x23) {
                sl = b[1];
                const uint32_t gp = ((uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24)) & 0x1FFFFFu;
                tab[sl].clear();
                if (gp >= 0x100000u && gp < 0x200000u) {
                    tab[sl].push_back({sl, at, gp, true});
                    cur.made.insert(at);
                }
                cur.creates++;
            } else if (b[0] == 0x2F) {
                sl = b[2];
                tab[sl].clear();
                cur.destroys++;
            } else {
                sl = b[2];
                const bool v = b[3] == 1;
                for (RoomPiece& p : tab[sl]) {
                    if (v && !p.vis) cur.made.insert(p.at);
                    p.vis = v;
                }
                (v ? cur.shows : cur.hides)++;
            }
            if (std::find(cur.slots.begin(), cur.slots.end(), sl) == cur.slots.end()) cur.slots.push_back(sl);
        }
        flush();
    };
    std::vector<int> subs;
    for (int k = 1; k < (int)R.dir.size(); k++)
        if (!part.count(k) && R.dir[k] >= 0) subs.push_back(k);
    std::vector<std::vector<std::set<int64_t>>> had;   // the scenes kept: their pictures (two routines that do the same - one scene)
    for (int k : subs) {
        R.reset();
        R.free.clear();
        Tab tab = start;
        RoomScene sc;
        sc.sub = k;
        sc.steps.emplace_back();
        sc.steps[0].shown = pic(tab);
        walk(k, tab, sc);
        if (sc.steps.size() < 2) continue;
        std::vector<std::set<int64_t>> pics;
        for (const RoomStep& s : sc.steps) pics.push_back(s.shown);
        if (std::find(had.begin(), had.end(), pics) != had.end()) continue;
        had.push_back(std::move(pics));
        out.push_back(std::move(sc));
    }
    // (S50) all of them one after another, in the script's order: the picture and the flags one leaves go on to the next (the
    // tyrannosaur's room ST201: the chase, routines 11-18 one by one, then 19 - the fans)
    if (out.size() >= 2) {
        R.reset();
        R.free.clear();
        Tab tab = start;
        RoomScene all;
        all.sub = -1;
        all.steps.emplace_back();
        all.steps[0].shown = pic(tab);
        for (int k : subs) walk(k, tab, all);
        if (all.steps.size() > 2) out.insert(out.begin(), std::move(all));
    }
    return out;
}

std::string room_state_flags(const RoomState& s) {
    std::string out;
    for (auto& f : s.flags) {
        if (!out.empty()) out += ", ";
        out += strfmt("%d/%d %s", f.first / 1000, f.first % 1000, f.second ? "set" : "clear");
    }
    return out;
}

}  // namespace dc
