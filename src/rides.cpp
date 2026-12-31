// rides.cpp - 25.12.2026 (S193): rides.h - the rides of a room found by running its script; which of the versions at one place is seen
#include "rides.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <set>

#include "iface_map.h"
#include "pieces.h"

namespace dc {

namespace {

constexpr int kRideTicks = 2400;      // a run looks this far (80 s of the game)
constexpr int kRideMin = 10;          // ticks a big piece moves for it to be a ride
constexpr int kRideWay = 500;         // mm it goes in them at least
constexpr int kJump = 1000;           // more in one tick - put back to the ring's other end, not a move

int u8b(const Bytes& b, size_t i) { return i < b.size() ? b[i] : 0; }
int u16b(const Bytes& b, size_t i) { return i + 1 < b.size() ? b[i] | b[i + 1] << 8 : 0; }
uint32_t u32b(const Bytes& b, size_t i) { return i + 3 < b.size() ? (uint32_t)b[i] | (uint32_t)b[i + 1] << 8 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24 : 0; }

const MeshPart* room_part_of(const FileContent& c) {
    for (const MeshPart& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}

std::vector<int> subs_of(const std::vector<ScriptAtom>& atoms) {   // the routine each command is in
    std::vector<int> s(atoms.size(), -1);
    int cur = -1;
    for (size_t i = 0; i < atoms.size(); i++) {
        if (atoms[i].sub >= 0) cur = atoms[i].sub;
        s[i] = cur;
    }
    return s;
}

// the commands that move a big piece, by what they name: a lift's mechanism (0x58, lift_kind), a MOVE_BY of a section some CREATE
// makes of a big group (the SELECT before it in the same routine)
std::vector<int> movers_of(const RideRoom& r, const std::vector<char>& big, const std::vector<int>& sub) {
    const std::vector<ScriptAtom>& A = *r.atoms;
    std::map<uint32_t, int> gi_of;
    for (size_t k = 0; k < r.c->room.groups.size(); k++) gi_of.emplace((0x80100000u + r.c->room.groups[k].hdr) & 0x1FFFFFu, (int)k);
    std::set<int> slots;
    for (const ScriptAtom& a : A) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 12 || a.b[0] != 0x23) continue;
        const auto g = gi_of.find(u32b(a.b, 8) & 0x1FFFFFu);
        if (g != gi_of.end() && g->second < (int)big.size() && big[(size_t)g->second]) slots.insert(u8b(a.b, 1));
    }
    std::vector<int> out;
    const int st = r.c->room.stage;
    for (size_t i = 0; i < A.size(); i++) {
        const ScriptAtom& a = A[i];
        if (a.kind != ScriptAtom::OP || a.b.empty()) continue;
        if (a.b[0] == 0x58 && u8b(a.b, 2) == 0x16 && (st == 4 || st == 6 || st == 9)) out.push_back((int)i);
        if (a.b[0] != 0x31) continue;
        for (size_t j = i; j-- > 0 && sub[j] == sub[i];) {
            const ScriptAtom& q = A[j];
            if (q.kind != ScriptAtom::OP || q.b.empty() || q.b[0] != 0x22) continue;
            if (u8b(q.b, 1) == 3 && slots.count(u8b(q.b, 2))) out.push_back((int)i);
            break;
        }
    }
    return out;
}

struct Node {
    VmOptions o;
    std::map<int, bool> add;            // the story flags the search set
    int depth = 0;
    uint64_t was = 0;                   // the run it came from (run_sig): the same again - what was changed changes nothing
};

uint64_t run_sig(const RoomTimeline& t) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](int64_t v) { h = (h ^ (uint64_t)v) * 1099511628211ull; };
    for (const auto& kv : t.ran) {
        mix(kv.first);
        mix(kv.second.tick);
        mix(kv.second.how);
    }
    mix(t.end);
    mix((int64_t)t.goes.size());
    for (int f : t.asked) mix(f);
    mix((int64_t)t.questions.size());
    return h;
}

std::string flag_words(const std::map<int, bool>& f) {
    std::string s;
    for (const auto& kv : f) s += strfmt("%s%d/%d %s", s.empty() ? "" : ", ", kv.first / 1000, kv.first % 1000, kv.second ? "set" : "clear");
    return s;
}

std::string atom_id(const ScriptAtom& a) { return a.old >= 0 ? strfmt("S%04X", (unsigned)a.old) : strfmt("N%d", a.nid); }

// what of a run is a ride: false - none
bool ride_of(const RoomTimeline& t, const std::vector<ScriptAtom>& A, RoomRide& out) {
    std::map<int, std::array<int, 2>> ticks;   // the ticks a big piece goes (not a jump): the fastest of them
    std::map<int, int> way;                    // section -> how far it goes
    std::set<int> slots, by;
    int first = -1, last = -1, fast = 0;
    for (const VmGo& g : t.goes) {
        const int m = std::max(std::abs(g.d[0]), std::max(std::abs(g.d[1]), std::abs(g.d[2])));
        if (m > kJump) continue;
        ticks[g.tick];
        way[g.slot] += m;
        if (m > fast) {
            fast = m;
            for (int j = 0; j < 3; j++) out.way[j] = g.d[j];
        }
        if (g.by >= 0) by.insert(g.by);
        slots.insert(g.slot);
        if (first < 0) first = g.tick;
        last = g.tick;
    }
    int far = 0;
    for (const auto& kv : way) far = std::max(far, kv.second);
    if ((int)ticks.size() < kRideMin || far < kRideWay) return false;
    out.from = first;
    out.to = last;
    out.slots.assign(slots.begin(), slots.end());
    out.movers.assign(by.begin(), by.end());
    for (const VmEvent& e : t.events)
        if (e.op == 0x21 && e.kind == VmEvent::TEXT && e.tick >= first - 1 && e.tick <= last) {
            bool ask = false;
            for (const VmAsk& a : t.questions) ask = ask || (e.atom >= 0 && a.at == (A[(size_t)e.atom].old >= 0 ? A[(size_t)e.atom].old : -1 - (int64_t)A[(size_t)e.atom].nid));
            out.talk = out.talk || !ask;
        }
    return true;
}

// the room a door zone (0x28 type 0) lets her out to: the first one the run puts from the ride on, else the last one before it
int out_of(const RoomTimeline& t, const std::vector<ScriptAtom>& A, int from) {
    int before = 0;
    for (const VmEvent& e : t.events) {
        if (e.op != 0x28 || e.atom < 0 || e.atom >= (int)A.size()) continue;
        const Bytes& b = A[(size_t)e.atom].b;
        if (b.size() < 48 || b[2] != 0) continue;
        const int to = u16b(b, 28);
        if (e.tick >= from) return to;
        before = to;
    }
    return before;
}

bool plain_word(const std::string& w) { return w == "Yes" || w == "No" || w == "Cancel" || w.compare(0, 7, "Answer ") == 0; }

}  // namespace

std::string ride_floor(int room) {
    static const char* const kFloor[7] = {"1F", "2F", "B1", "Outdoors", "Outdoors B1", "B2", "B3"};
    const UiMapData& D = ui_map_data();
    const int f = D.ok ? ui_map_floor_of(D, room) : -1;
    return f >= 0 && f < 7 ? kFloor[f] : "";
}

std::vector<char> ride_big_groups(const FileContent& c) {
    std::vector<char> big;
    const MeshPart* mp = room_part_of(c);
    if (!mp) return big;
    struct B { int n = 0, lo[3] = {99999, 99999, 99999}, hi[3] = {-99999, -99999, -99999}; };
    std::vector<B> b(mp->hdrs.size());
    for (const MTri& t : mp->tris) {
        if (t.group >= b.size()) continue;
        B& q = b[t.group];
        q.n += t.part != 2;
        for (const MVert& v : t.v) {
            const int p[3] = {v.x, v.y, v.z};
            for (int j = 0; j < 3; j++) {
                q.lo[j] = std::min(q.lo[j], p[j]);
                q.hi[j] = std::max(q.hi[j], p[j]);
            }
        }
    }
    big.assign(b.size(), 0);
    for (size_t i = 0; i < b.size(); i++)
        big[i] = b[i].n >= kRidePolys && b[i].hi[0] - b[i].lo[0] >= kRideBox[0] && b[i].hi[1] - b[i].lo[1] >= kRideBox[1] && b[i].hi[2] - b[i].lo[2] >= kRideBox[2];
    return big;
}

std::vector<RoomRide> room_rides(const RideRoom& r, int* runs, int cap) {
    std::vector<RoomRide> out;
    if (runs) *runs = 0;
    if (!r.c || !r.im || !r.atoms || !r.c->is_room) return out;
    const std::vector<ScriptAtom>& A = *r.atoms;
    const std::vector<char> big = ride_big_groups(*r.c);
    const std::vector<int> sub = subs_of(A);
    std::set<int> left;   // the commands that move a big piece no run has shown yet
    for (int i : movers_of(r, big, sub)) left.insert(i);
    if (left.empty()) return out;
    const VmWays ways = room_ways(r.c->room, *r.im, A);
    int n = 0;
    bool part = false;                    // the runs of a routine only other routines go on to
    std::set<int> seen_by;
    std::set<std::string> tried;
    std::map<int, std::string> floors;   // a room -> the word the game's questions call it by
    // a run: its rides, its answers and its flags to try next
    auto go = [&](const Node& x, RoomTimeline& t) {
        VmOptions o = x.o;
        o.big = big;
        o.max_ticks = kRideTicks;
        o.keyframe_every = 1 << 20;
        n++;
        t = room_timeline(r.c->room, *r.im, A, o);
        RoomRide q;
        if (!ride_of(t, A, q)) return;
        bool fresh = false;
        std::set<int> own;             // the ticks its own commands (no ride before it had them) move what is seen
        std::map<int, int> own_way;
        for (const VmGo& g : t.goes) {
            const int m = std::max(std::abs(g.d[0]), std::max(std::abs(g.d[1]), std::abs(g.d[2])));
            if (m > kJump || g.by < 0 || g.by >= (int)A.size() || seen_by.count(g.by) || !std::binary_search(q.movers.begin(), q.movers.end(), g.by)) continue;
            if (!fresh) {              // its own name: by the first of them
                fresh = true;
                q.id = atom_id(A[(size_t)g.by]);
            }
            if ((int)own.size() >= kRideMin && own_way[g.slot] >= kRideWay) break;
            if (!g.seen) continue;
            own.insert(g.tick);
            own_way[g.slot] += m;
        }
        int own_far = 0;
        for (const auto& kv : own_way) own_far = std::max(own_far, kv.second);
        fresh = fresh && (int)own.size() >= kRideMin && own_far >= kRideWay;
        for (int i : q.movers) {
            seen_by.insert(i);
            left.erase(i);
        }
        q.in = x.o.from_room;
        q.out = out_of(t, A, q.from);
        for (const VmAsk& a : t.questions)
            if (a.answer >= 0 && a.answer < (int)a.words.size() && !plain_word(a.words[(size_t)a.answer]) && a.tick <= q.from && q.out)
                floors.emplace(q.out, a.words[(size_t)a.answer]);
        if (!fresh) return;
        for (int e = 0; e < 2; e++) {
            const VmState s = t.at(std::clamp(e ? q.to + 1 : q.from - 1, 0, t.end));
            for (int k : q.slots)
                if (vm_section_drawn(s, k)) (e ? q.at_end : q.at_start).insert(s.sec[k].gp);
        }
        q.part = part;
        q.opt = x.o;
        q.story = flag_words(x.add);
        out.push_back(q);
    };
    auto key = [](const VmOptions& o) {
        std::string s = strfmt("%d|%d|%d|%.0f %.0f|", o.from_room, o.start_sub, o.by, o.regina[0], o.regina[2]);
        for (const auto& kv : o.flags) s += strfmt("%d%c", kv.first, kv.second ? '+' : '-');
        for (const auto& kv : o.pick) s += strfmt("|%lld=%d", (long long)kv.first, kv.second);
        return s;
    };
    std::deque<Node> picks, flags;
    // the walk: every answer of every question first; the story flags the runs test only while a mover is still to be shown
    auto walk = [&](std::vector<Node> first, int limit) {
        picks.clear();
        flags.clear();
        for (Node& x : first)
            if (tried.insert(key(x.o)).second) picks.push_back(std::move(x));
        const int stop = std::min(cap, n + limit);
        while (n < stop && (!picks.empty() || (!flags.empty() && !left.empty()))) {
            Node x;
            if (!picks.empty()) {
                x = std::move(picks.front());
                picks.pop_front();
            } else {
                x = std::move(flags.front());
                flags.pop_front();
            }
            RoomTimeline t;
            go(x, t);
            const uint64_t sg = run_sig(t);
            if (x.depth && sg == x.was) continue;
            std::set<int64_t> met;
            for (const VmAsk& a : t.questions) {
                if (!met.insert(a.at).second || x.o.pick.count(a.at)) continue;
                for (int k = 0; k < (int)a.words.size(); k++) {
                    if (k == a.answer || a.words[(size_t)k] == "Cancel" || a.words[(size_t)k] == "No") continue;
                    Node y = x;
                    y.o.pick[a.at] = k;
                    y.depth++;
                    y.was = sg;
                    if (tried.insert(key(y.o)).second) picks.push_back(std::move(y));
                }
            }
            if (x.add.size() >= 3) continue;
            for (int f : t.asked) {
                Node y = x;
                y.o.flags[f] = true;
                y.add[f] = true;
                y.depth++;
                y.was = sg;
                if (tried.insert(key(y.o)).second) flags.push_back(std::move(y));
            }
        }
    };
    auto in_by = [&](const VmDoorIn* d, int s, int by) {
        Node x;
        x.o = r.base;
        if (d) vm_enter(x.o, *d, r.c->room.cameras, 0);
        x.o.start_sub = s;
        x.o.by = by;
        return x;
    };
    // the routines a run zone starts (Regina walks in), and what goes on from them: not found by the room start alone
    std::set<int> zoned;
    for (const ScriptAtom& a : A)
        if (a.kind == ScriptAtom::OP && a.b.size() >= 32 && a.b[0] == 0x28 && a.b[2] == 3) zoned.insert(u16b(a.b, 30));
    auto top_zone = [&](int s) {   // up its RESTARTs, FORKs and CALLs: the routine of a zone it comes from, -1 - none
        std::vector<int> up{s};
        std::set<int> met{s};
        for (size_t h = 0; h < up.size(); h++) {
            if (zoned.count(up[h])) return up[h];
            for (const auto* m : {&ways.restart, &ways.fork, &ways.call}) {
                const auto it = m->find(up[h]);
                if (it == m->end()) continue;
                for (int q : it->second)
                    if (met.insert(q).second) up.push_back(q);
            }
        }
        return -1;
    };
    // 1. in through every door
    std::vector<Node> first;
    for (const VmDoorIn& d : r.doors) {
        bool same = false;
        for (const Node& q : first) same = same || q.o.from_room == d.from;
        if (!same) first.push_back(in_by(&d, 0, -1));
    }
    if (first.empty()) first.push_back(in_by(nullptr, 0, -1));
    const std::set<int> all = left;
    {   // the movers a zone's routine leads to wait for step 2: no story flag is looked for on their account
        std::set<int> z;
        for (int i : all)
            if (top_zone(sub[(size_t)i]) > 0) z.insert(i);
        for (int i : z) left.erase(i);
        walk(first, 160);
        for (int i : z)
            if (!seen_by.count(i)) left.insert(i);
    }
    // 2. the routines of the run zones, the rest by themselves
    for (int pass = 0; pass < 2; pass++) {
        const std::set<int> now = left;
        std::set<int> done;
        for (int i : now) {
            if (!left.count(i)) continue;
            int s = sub[(size_t)i];
            const int z = top_zone(s);
            if (pass == 0) {
                if (z <= 0) continue;
                s = z;
            } else if (s <= 0) continue;
            if (!done.insert(s).second) continue;
            const int di = vm_entry_pick(A, s, std::string(), r.c->room.stage, r.doors);
            const VmDoorIn* d = di >= 0 && di < (int)r.doors.size() ? &r.doors[(size_t)di] : nullptr;
            Node x = in_by(d, s, -1);
            if (ways.goes_on(s)) {
                VmPart pt;
                if (room_sub_part(r.c->room, *r.im, A, x.o, pt, 24)) {
                    x.o.by = pt.by;
                    x.o.mash = pt.mash;
                    for (const auto& kv : pt.flags) {
                        x.o.flags[kv.first] = kv.second;
                        x.add[kv.first] = kv.second;
                    }
                }
            }
            part = pass == 1;
            walk({x}, 40);
            part = false;
        }
    }
    for (RoomRide& q : out) {
        const auto a = floors.find(q.in), b = floors.find(q.out);
        if (a != floors.end()) q.from_name = a->second;
        if (b != floors.end()) q.to_name = b->second;
    }
    if (runs) *runs = n;
    // a lift: the walls go up - she goes down. Its script asks nothing (ST40C, ST409) - the floors of the game's map
    static const char* const kHigh[] = {"B3", "B2", "Outdoors B1", "B1", "Outdoors", "1F", "2F"};
    auto high = [](const std::string& w) {
        for (int k = 0; k < 7; k++)
            if (w == kHigh[k]) return k < 2 ? k : k < 4 ? 2 : k < 6 ? 3 : 4;   // outdoors - the ground floor
        return -1;
    };
    auto turn = [](RoomRide& q) {
        std::swap(q.in, q.out);
        std::swap(q.from_name, q.to_name);
        q.back = true;
    };
    std::set<int> exits;   // the rooms its doors lead to
    for (const ScriptAtom& a : A)
        if (a.kind == ScriptAtom::OP && a.b.size() >= 48 && a.b[0] == 0x28 && a.b[2] == 0) exits.insert(u16b(a.b, 28));
    auto other = [&](int in) {   // the one door besides the one she came in by
        int o = 0, n1 = 0;
        for (int e : exits)
            if (e != in) {
                o = e;
                n1++;
            }
        return n1 == 1 ? o : 0;
    };
    for (RoomRide& q : out) {
        if (std::abs(q.way[1]) <= std::abs(q.way[0]) + std::abs(q.way[2])) {
            q.from_name.clear();
            q.to_name.clear();
            continue;
        }
        if (q.from_name.empty() && q.to_name.empty() && r.floor) {
            const int o = q.out && q.out != q.in ? q.out : other(q.in);
            const std::string x = r.floor(q.in), y = o ? r.floor(o) : std::string();
            if (!x.empty() && !y.empty() && high(x) != high(y)) {
                q.out = o;
                q.from_name = x;
                q.to_name = y;
            }
        }
        const int a = high(q.from_name), b = high(q.to_name);
        if (a >= 0 && b >= 0 && a != b && (b > a) != (q.way[1] > 0)) turn(q);
    }
    // the way back of a tram: what is seen at the start of one is what is seen at the end of the other (the two stations of ST611)
    for (size_t i = 0; i < out.size(); i++)
        for (size_t j = 0; j < i; j++) {
            RoomRide &p = out[j], &q = out[i];
            if (q.at_start.empty() || q.at_end.empty() || q.at_start == q.at_end || q.at_start != p.at_end || q.at_end != p.at_start || q.in != p.in || q.out != p.out || p.back) continue;
            if (p.out == p.in || !p.out) {
                const int o = other(p.in);
                if (!o) continue;
                p.out = q.out = o;
            }
            turn(q);
            break;
        }
    return out;
}

// ---------------------------------------------------------------- the versions at one place

std::vector<char> ride_cam_sorts(const RoomInfo& r, const std::vector<ScriptAtom>& atoms) {
    std::vector<char> out(kVmSections, 0);
    std::set<int> subs;
    for (const CameraRec& c : r.cameras)
        if (c.raw[0] != 0) subs.insert(c.raw[2]);
    const std::vector<int> sub = subs_of(atoms);
    for (bool more = true; more;) {   // and what they call or go on as
        more = false;
        for (size_t i = 0; i < atoms.size(); i++) {
            const Bytes& b = atoms[i].b;
            if (atoms[i].kind != ScriptAtom::OP || b.size() < 4 || (b[0] != 0x0F && b[0] != 0x05) || !subs.count(sub[i])) continue;
            more = subs.insert(u16b(b, 2)).second || more;
        }
    }
    subs.erase(0);
    for (size_t i = 0; i < atoms.size(); i++)
        if (atoms[i].kind == ScriptAtom::OP && atoms[i].b.size() >= 8 && atoms[i].b[0] == 0x3C && subs.count(sub[i]) && atoms[i].b[1] < kVmSections)
            out[atoms[i].b[1]] = 1;
    return out;
}

namespace {
struct PaintPoly { float v[4][3], n[3], d, lo[3], hi[3], area; int nv; uint64_t t0, t1; bool blind; };   // from its group's zero
struct PaintGroup { std::vector<PaintPoly> p; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; };

PaintGroup paint_group(const MeshPart& mp, int gi, const std::vector<uint64_t>* gone) {
    PaintGroup e;
    const MTri* half = nullptr;
    auto put = [&](const float (*v)[3], int nv, uint64_t t0, uint64_t t1, bool semi) {
        if (gone && std::binary_search(gone->begin(), gone->end(), t0)) return;
        PaintPoly p;
        p.nv = nv;
        p.t0 = t0;
        p.t1 = t1;
        for (int a = 0; a < nv; a++)
            for (int j = 0; j < 3; j++) p.v[a][j] = v[a][j];
        float a[3], b[3];
        for (int j = 0; j < 3; j++) { a[j] = p.v[1][j] - p.v[0][j]; b[j] = p.v[2][j] - p.v[0][j]; }
        const float nx = a[1] * b[2] - a[2] * b[1], ny = a[2] * b[0] - a[0] * b[2], nz = a[0] * b[1] - a[1] * b[0];
        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nl < 1e-3f) return;
        p.area = 0.5f * nl;
        if (nv == 4) {
            float g[3];
            for (int j = 0; j < 3; j++) g[j] = p.v[3][j] - p.v[0][j];
            const float mx = b[1] * g[2] - b[2] * g[1], my = b[2] * g[0] - b[0] * g[2], mz = b[0] * g[1] - b[1] * g[0];
            p.area += 0.5f * std::sqrt(mx * mx + my * my + mz * mz);
        }
        p.n[0] = nx / nl;
        p.n[1] = ny / nl;
        p.n[2] = nz / nl;
        p.d = p.n[0] * p.v[0][0] + p.n[1] * p.v[0][1] + p.n[2] * p.v[0][2];
        for (int j = 0; j < 3; j++) {
            p.lo[j] = p.hi[j] = p.v[0][j];
            for (int e2 = 1; e2 < nv; e2++) { p.lo[j] = std::min(p.lo[j], p.v[e2][j]); p.hi[j] = std::max(p.hi[j], p.v[e2][j]); }
            e.lo[j] = std::min(e.lo[j], p.lo[j]);
            e.hi[j] = std::max(e.hi[j], p.hi[j]);
        }
        p.blind = semi;   // a see-through one paints nobody over (the game looks at its texels too: holes)
        e.p.push_back(p);
    };
    for (const MTri& t : mp.tris) {
        if (t.group != gi) continue;
        const uint64_t me = ride_tri_key(t);
        float v[4][3];
        if (t.part == 0) {
            for (int a = 0; a < 3; a++) { v[a][0] = t.v[a].x; v[a][1] = t.v[a].y; v[a][2] = t.v[a].z; }
            put(v, 3, me, me, (t.code & 2) != 0);
        } else if (t.part == 1) {
            half = &t;
        } else if (half && half->rec == t.rec) {   // a quad: 0 1 2 and 1 3 2 - around it 0 1 3 2
            const MVert* w[4] = {&half->v[0], &half->v[1], &t.v[1], &half->v[2]};
            for (int a = 0; a < 4; a++) { v[a][0] = w[a]->x; v[a][1] = w[a]->y; v[a][2] = w[a]->z; }
            put(v, 4, ride_tri_key(*half), me, (t.code & 2) != 0);
            half = nullptr;
        }
    }
    return e;
}
}  // namespace

struct RideMesh { std::map<int, PaintGroup> g; };
std::shared_ptr<RideMesh> ride_mesh() { return std::make_shared<RideMesh>(); }

RidePainted ride_painted(const FileContent& c, const VmState& s, const std::vector<char>* cams, const std::vector<uint64_t>* gone, int only, RideMesh* mesh) {
    RidePainted out;
    const MeshPart* mp = room_part_of(c);
    if (!mp) return out;
    constexpr float D = 260.f;        // DC_ROOM_PAINTED_D
    constexpr double kShare = 0.85;   // DC_ROOM_PAINTED_SHARE
    RideMesh mine;
    if (!mesh || gone) mesh = &mine;   // (what the marks leave out may be another in the next call)
    struct Sec { int k = 0, order = 0; const PaintGroup* g = nullptr; float at[3] = {0, 0, 0}; };
    std::vector<Sec> S;
    for (int k = 0; k < kVmSections; k++) {
        const VmSection& q = s.sec[k];
        if (!q.alive || !q.shown || q.sort_mode != 2 || q.gi < 0 || q.parent_cat != 0 || q.type != 0) continue;
        if (q.turn[0] | q.turn[1] | q.turn[2]) continue;
        if (cams && (size_t)k < cams->size() && (*cams)[(size_t)k]) continue;
        auto it = mesh->g.find(q.gi);
        if (it == mesh->g.end()) it = mesh->g.emplace(q.gi, paint_group(*mp, q.gi, gone)).first;
        if (it->second.p.empty()) continue;
        Sec e;
        e.k = k;
        e.order = q.sort_slot;
        e.g = &it->second;
        for (int j = 0; j < 3; j++) e.at[j] = (float)q.place[j];
        S.push_back(e);
    }
    // the console's order: the larger first; the same - the larger slot first
    std::stable_sort(S.begin(), S.end(), [](const Sec& a, const Sec& b) { return a.order != b.order ? a.order > b.order : a.k > b.k; });
    auto under = [&](const Sec& L, const float* w, const float* nP) {   // rv_point; w - in the room
        const float q[3] = {w[0] - L.at[0], w[1] - L.at[1], w[2] - L.at[2]};
        for (int a = 0; a < 3; a++)
            if (q[a] < L.g->lo[a] - D || q[a] > L.g->hi[a] + D) return 0;
        int got = 0;
        for (const PaintPoly& p : L.g->p) {
            if (p.blind) continue;
            bool near_ = true;
            for (int a = 0; a < 3 && near_; a++) near_ = q[a] >= p.lo[a] - D && q[a] <= p.hi[a] + D;
            if (!near_) continue;
            const float dd = p.n[0] * q[0] + p.n[1] * q[1] + p.n[2] * q[2] - p.d;
            if (std::fabs(dd) > D) continue;
            const float cp[3] = {q[0] - p.n[0] * dd, q[1] - p.n[1] * dd, q[2] - p.n[2] * dd};
            const float ax = std::fabs(p.n[0]), ay = std::fabs(p.n[1]), az = std::fabs(p.n[2]);
            const int m = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2, u = (m + 1) % 3, w = (m + 2) % 3;
            bool in = false;
            for (int i = 0, k = p.nv - 1; i < p.nv; k = i++) {
                const float ui = p.v[i][u], wi = p.v[i][w], uj = p.v[k][u], wj = p.v[k][w];
                if ((wi > cp[w]) != (wj > cp[w]) && cp[u] < (uj - ui) * (cp[w] - wi) / (wj - wi) + ui) in = !in;
            }
            if (!in) continue;
            const float dot = p.n[0] * nP[0] + p.n[1] * nP[1] + p.n[2] * nP[2];
            if (dot >= 0.9f) return 2;
            if (dot > -0.5f) got = 1;
        }
        return got;
    };
    for (size_t i = 0; i + 1 < S.size(); i++) {
        const Sec& E = S[i];
        if (only >= 0 && E.k != only) continue;
        double all = 0, par = 0;
        const std::vector<PaintPoly>& P = E.g->p;
        std::vector<uint8_t> cls(P.size(), 0);
        for (size_t a = 0; a < P.size() && (only < 0 || !a || cls[a - 1]); a++) {   // (one asked about: the first of it that is seen - not whole)
            const PaintPoly& p = P[a];
            all += p.area;
            float m[3] = {0, 0, 0};
            for (int v = 0; v < p.nv; v++)
                for (int j = 0; j < 3; j++) m[j] += p.v[v][j] / (float)p.nv;
            int worst = 2;
            for (int v = 0; v <= p.nv && worst; v++) {
                float pt[3];
                for (int j = 0; j < 3; j++) pt[j] = (v == 0 ? m[j] : p.v[v - 1][j] + 0.1f * (m[j] - p.v[v - 1][j])) + E.at[j];
                int best = 0;
                for (size_t t = i + 1; t < S.size() && best < 2; t++) best = std::max(best, under(S[t], pt, p.n));
                worst = std::min(worst, best);
            }
            cls[a] = (uint8_t)worst;
            if (worst == 2) par += p.area;
        }
        if (all <= 0 || par / all < kShare) continue;
        std::vector<uint64_t>& off = out.off[E.k];
        bool whole = true;
        for (size_t a = 0; a < P.size(); a++) {
            if (!cls[a]) {
                whole = false;
                continue;
            }
            off.push_back(P[a].t0);
            if (P[a].t1 != P[a].t0) off.push_back(P[a].t1);
        }
        std::sort(off.begin(), off.end());
        out.whole[E.k] = whole;
    }
    return out;
}

// 26.12.2026 (S202): rides.h
float ride_hall_taken(const FileContent& c, const VmState& start, const VmState& now) {
    const MeshPart* mp = room_part_of(c);
    if (!mp) return 0.f;
    const std::vector<char> big = ride_big_groups(c);
    auto there = [&](const VmState& s, int k) {
        const VmSection& q = s.sec[k];
        return q.type == 0 && q.parent_cat == 0 && q.gi >= 0 && q.gi < (int)big.size() && big[(size_t)q.gi] && vm_section_drawn(s, k);
    };
    struct Box { float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; };
    auto box = [&](const VmState& s, int k) {
        Box b;
        float M[9], T[3];
        vm_section_pose(c, s, k, M, T);
        for (const MTri& t : mp->tris) {
            if ((int)t.group != s.sec[k].gi) continue;
            for (const MVert& v : t.v) {
                const float p[3] = {(float)v.x, (float)v.y, (float)v.z};
                for (int j = 0; j < 3; j++) {
                    const float w = M[j * 3] * p[0] + M[j * 3 + 1] * p[1] + M[j * 3 + 2] * p[2] + T[j];
                    b.lo[j] = std::min(b.lo[j], w);
                    b.hi[j] = std::max(b.hi[j], w);
                }
            }
        }
        return b;
    };
    std::vector<Box> was, is;
    for (int k = 0; k < kVmSections; k++) {
        const bool a = there(start, k), b = there(now, k), same = a && b && start.sec[k].gp == now.sec[k].gp;
        if (same) return 0.f;
        if (a) was.push_back(box(start, k));
        if (b) is.push_back(box(now, k));
    }
    if (was.empty() || is.empty()) return 0.f;
    constexpr int N = 16;
    double all = 0, got = 0;
    for (const Box& w : was) {
        const double cell = (double)(w.hi[0] - w.lo[0]) * (w.hi[2] - w.lo[2]) / (N * N);
        const float y = (w.lo[1] + w.hi[1]) * 0.5f;
        for (int i = 0; i < N * N; i++) {
            const float x = w.lo[0] + (w.hi[0] - w.lo[0]) * ((float)(i % N) + 0.5f) / N, z = w.lo[2] + (w.hi[2] - w.lo[2]) * ((float)(i / N) + 0.5f) / N;
            all += cell;
            for (const Box& b : is)
                if (x >= b.lo[0] && x <= b.hi[0] && z >= b.lo[2] && z <= b.hi[2] && y >= b.lo[1] && y <= b.hi[1]) {
                    got += cell;
                    break;
                }
        }
    }
    return all > 0 ? (float)(got / all) : 0.f;
}

}  // namespace dc
