// ui_ride.cpp - 25.12.2026 (S193): THE ROOM'S RIDES ON THE LIGHT SOURCES PAGE. The player of ST60F: "there are lifts in the game that
// work by running these wall polygons round, hiding and showing them in time, while the lift stands still. I placed the lights at the
// lamps drawn on the wall ... the walls crawl, and it does not agree with the lights I set. I want the lamps to ride with this
// scenery ... and respawn there"; "the same sections are used for different moments of the story, and they have segments that lie one
// over another, the door of one floor, the door of another, at one place ... all by the story, as the game's scripts do it. If I want to
// check it all in the studio, I must have a choice where to go, to the first floor, to the second, and the segments put in or taken
// away. The same with the corridors".
//
// The bar at the bottom of the view: the room's rides (rides.h: found by running its script; no list of rooms), Play, the floor it
// starts from, the time, the floor it comes to. A ride shown: the script's run at that tick - each piece of the room where its section
// stands, hidden while the script hides it or another version is painted over it; the lamps with the pieces they hang on.
// Nothing is made again for it: the view keeps the whole room's mesh and moves its triangles (View3D::set_moves), so the light map of
// the room (and the live light) stays the same one, and a piece on its way carries its light as the game does (gpu_vk_raster.cpp
// dc_lmst_ride_now: its own place's light till it is put to the ring's other end, then each polygon that of its brightest place).
//
// What a lamp hangs on - dc_lampride.h (the game's rule too); RoomLight::ride - the player's word on it. A lamp of a ring - on every
// section of it: set on one, it is put on the others; what is changed of one is changed of all.
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <thread>

#include "core.h"
#include "lights.h"
#include "pieces.h"
#include "script.h"
#include "roombake.h"
#include "twosided.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

void pieces_fresh(Loaded& L);   // ui_edit.cpp

namespace {

constexpr double kTicksS = 30.0;                               // the game's ticks a second
constexpr int kBefore = 30, kAfter = 100, kMost = 1800;        // what of a run is shown: before the ride, after it, the longest
constexpr int kWayTicks = 90;                                  // the game: on its way till 90 ticks after the last one off its place
constexpr float kHome = 8.f, kMate = 150.f;                    // at its place; the same lamp of another section
constexpr float kKeep = 1500.f, kOff = 800.f;                  // a lamp moved keeps its wall this near to it, unless what stands is nearer by that
constexpr float kStep = 300.f;                                 // one farther already: moved no more than this away
const ImU32 kRideCol = IM_COL32(255, 190, 70, 255);

int64_t vm_at(int64_t at) { return at >= (int64_t)kNewPieceAt ? -1 - (at - (int64_t)kNewPieceAt) : at; }   // as VmSection::at

// a lamp's own light: what of it its mates on the other sections share
RoomLight lamp_of(const RoomLight& l) {
    RoomLight x = l;
    x.name.clear();
    x.game = LG_NEW;
    memset(x.pos, 0, sizeof x.pos);
    memset(x.raw, 0, sizeof x.raw);
    x.ride = 0;
    x.ride_gp = 0;
    memset(x.ride_at, 0, sizeof x.ride_at);
    return x;
}

float lamp_body(const RoomLight& l) { return l.type == LT_POINT ? (float)std::max(0, l.size) : 0.f; }   // (S197) the radius of its body
int lamp_points(const RoomLight& l, float pts[DC_LAMP_PTS][3]) {
    const float c[3] = {(float)l.pos[0], (float)l.pos[1], (float)l.pos[2]};
    const float y = l.yaw * 3.14159265f / 180.f, p = l.pitch * 3.14159265f / 180.f;
    const float ax[3] = {std::cos(p) * std::sin(y), -std::sin(p), std::cos(p) * std::cos(y)};   // as lx_axis
    return dc_lamp_points(c, ax, l.type == LT_POINT && l.shape == 1 ? l.length * 0.5f : 0.f, pts);
}

std::string room_word(int code) { return strfmt("ST%03X", (unsigned)code); }

const char* ride_dump() {   // checks (ride_probe, scene_lamps_at)
    static const char* const v = std::getenv("DCME_RIDE_DUMP");
    return v;
}
// checks: what light the triangles of a section have now - how many of them, of the map, live, and a number of all of it (whatever their order)
struct SumLight {
    int n = 0, map = 0, live = 0, hid = 0;
    uint64_t h = 0;
    void add(uint64_t key, int poly, int liv, int from, bool hide) {
        n++;
        hid += hide;
        map += !hide && poly > 0 && poly != liv;
        live += !hide && poly > 0 && poly == liv;
        uint64_t x = 1469598103934665603ull;
        for (uint64_t v : {key, (uint64_t)(hide ? -1 : poly), (uint64_t)(hide ? -1 : from)}) x = (x ^ v) * 1099511628211ull;
        h += x ^ (x >> 29);
    }
    std::string text() const { return strfmt("%d triangles, %d by the map, %d live, %d painted over, %016llx", n, map, live, hid, (unsigned long long)h); }
};
std::map<int, SumLight> g_ride_sum, g_scene_sum;
double g_scene_ms[3] = {0, 0, 0};   // the scene's light made: how many times, all of it, the longest (ms)

bool ride_follow_on() {   // (S194) DCME_RIDE_FOLLOW=0 - the light of what stands stays as it was baked
    static const bool on = [] { const char* e = std::getenv("DCME_RIDE_FOLLOW"); return !(e && *e == '0'); }();
    return on;
}

bool patch_there(const View3D::GameLight& G, int id) {   // the polygon of the map has light of its own
    const size_t o = (size_t)(id >> 8) * 1024u * 4u + (size_t)(id & 255) * 16u;
    return id > 0 && o + 16u <= G.T.size() && G.T[o + 3] > 0.5f;
}

float patch_lum(const View3D::GameLight& G, int id) {   // the game's lm_patch_lum: the mean light of a polygon of the map (5 x 5 points)
    const size_t o = (size_t)(id >> 8) * 1024u * 4u + (size_t)(id & 255) * 16u;
    if (id <= 0 || o + 16u > G.T.size() || G.E.size() < (size_t)G.W * (size_t)G.H * 4u) return -1.f;
    const float* t = G.T.data() + o;
    if (!(t[3] > 0.5f)) return -1.f;
    float s = 0.f;
    for (int a = 0; a < 5; a++)
        for (int c = 0; c < 5; c++) {
            const int x = std::clamp((int)(t[7] + t[3] * (0.1f + 0.2f * (float)c)), 0, G.W - 1);
            const int y = std::clamp((int)(t[11] + std::fabs(t[15]) * (0.1f + 0.2f * (float)a)), 0, G.H - 1);
            const uint16_t* e = &G.E[((size_t)y * (size_t)G.W + (size_t)x) * 4u];
            s += 0.299f * relight_half(e[0]) + 0.587f * relight_half(e[1]) + 0.114f * relight_half(e[2]);
        }
    return s / 25.f;
}

}  // namespace

// ---------------------------------------------------------------- the list

bool App::ride_fresh(Loaded& L) {
    RoomEdit& E = L.ed;
    const DiscFile* f = L.c.file;
    if (!L.c.is_room || !f || !L.c.room.script_size || !E.loaded) return false;
    if (ride_job_.valid() && ride_job_.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
        std::shared_ptr<const RideList> r = ride_job_.get();
        if (r && ride_job_f_ == f) {
            ride_list_ = r;
            ride_list_f_ = f;
        }
    }
    states_fresh(L);
    if (!E.scn_im_ok) return false;
    const bool read = door_in_ready_.load();   // before the doors are asked for: they come from a thread
    const std::vector<VmDoorIn> doors = scr_doors(L);
    const std::string scr = f->name + strfmt("|%zx|%zu", std::hash<std::string>{}(E.script), E.script.size());
    std::string sig = scr;
    for (const VmDoorIn& d : doors) sig += strfmt("|%X %d %d %d %d", d.from, d.x, d.y, d.z, d.rot);
    const bool have = ride_list_ && ride_list_f_ == f;
    if (have && ride_list_->sig == sig) return !ride_list_->v.empty();
    const bool wait = doors.empty() && !read;   // the doors into the rooms are being read: each run starts at one
    ride_wait_ = wait;
    if (!wait && !ride_job_.valid()) {
        auto c = std::make_shared<FileContent>();   // what the search needs of the room: its script's facts and its mesh
        c->is_room = true;
        c->room = L.c.room;
        c->room_block = L.c.room_block;
        for (const MeshPart& m : L.c.meshes)
            if (m.kind == "room" && m.block >= 0) {
                c->meshes.push_back(m);
                break;
            }
        VmOptions base;
        base.roster = scr_roster(L.c.room.stage);
        base.block = std::make_shared<const Bytes>(L.c.blocks[L.c.room_block].data);
        base.figs = scr_figs(L);
        ride_job_f_ = f;
        ride_job_ = std::async(std::launch::async, [c, base, doors, sig, scr, im = E.scn_im, text = E.script]() -> std::shared_ptr<const RideList> {
            auto r = std::make_shared<RideList>();
            const auto t0 = std::chrono::steady_clock::now();
            r->sig = sig;
            r->script = scr;
            if (!script_from_text(im, text, r->atoms, r->err)) return r;
            RideRoom q;
            q.c = c.get();
            q.im = &im;
            q.atoms = &r->atoms;
            q.doors = doors;
            q.base = base;
            q.floor = ride_floor;
            r->v = room_rides(q, &r->runs);
            r->big = ride_big_groups(*c);
            r->cams = ride_cam_sorts(c->room, r->atoms);
            auto from = [](const RoomRide& x) { return !x.from_name.empty() ? x.from_name : x.in ? room_word(x.in) : std::string(); };
            auto to = [](const RoomRide& x) { return !x.to_name.empty() ? x.to_name : x.out && x.out != x.in ? room_word(x.out) : std::string(); };
            std::stable_sort(r->v.begin(), r->v.end(), [&](const RoomRide& a, const RoomRide& b) {
                if (a.talk != b.talk) return b.talk;
                const std::string x = from(a), y = from(b);
                return x != y ? x < y : to(a) < to(b);
            });
            std::map<std::string, int> n;
            for (const RoomRide& x : r->v) {
                const std::string a = from(x), b = to(x);
                std::string s = a.empty() ? (b.empty() ? "Ride" : "To " + b) : b.empty() ? "From " + a : a + " to " + b;
                if (x.talk) s = "Story: " + s;
                if (x.part) s += ", a part";
                std::string f;   // one more by that name: the story flag it needs, else its number
                for (const auto& kv : x.opt.flags)
                    if (kv.second) f += strfmt("%s%d/%d", f.empty() ? "" : ", ", kv.first / 1000, kv.first % 1000);
                const int k = ++n[s];
                if (k > 1) s += !f.empty() && ++n[s + " (flag " + f + ")"] == 1 ? " (flag " + f + ")" : strfmt(" (%d)", k);
                r->name.push_back(s);
            }
            // the groups that ride: by every run's own moves
            std::set<int> gis;
            for (const RoomRide& x : r->v) {
                VmOptions o = x.opt;
                o.big = r->big;
                o.max_ticks = x.to + 2;
                o.keyframe_every = 1 << 20;
                const RoomTimeline t = room_timeline(c->room, im, r->atoms, o);
                for (const VmGo& g : t.goes)
                    if (g.gi >= 0) gis.insert(g.gi);
            }
            if (!c->meshes.empty())
                for (int g : gis)
                    if (g < (int)c->meshes[0].hdrs.size()) r->gps.insert((c->meshes[0].block_dest + c->meshes[0].hdrs[(size_t)g]) & 0x1FFFFFu);
            r->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::fprintf(stderr, "rides: %s - %d, %d runs, %.0f ms%c", c->room.script_size ? r->script.substr(0, 9).c_str() : "", (int)r->v.size(), r->runs, r->ms, 10);
            return r;
        });
    }
    return have && ride_list_->script == scr && !ride_list_->v.empty();   // the doors read again: the list as it was
}

// ---------------------------------------------------------------- a ride picked

void App::ride_set(Loaded& L, int pick) {
    RoomEdit& E = L.ed;
    if (pick < 0 || !ride_list_ || ride_list_f_ != L.c.file || pick >= (int)ride_list_->v.size()) {
        ride_leave();
        return;
    }
    if (ride_pick_ >= 0 && ride_f_ != L.c.file) ride_leave();
    const RoomRide& q = ride_list_->v[(size_t)pick];
    VmOptions o = q.opt;
    o.big = ride_list_->big;
    o.keyframe_every = 10;
    const int last = std::min(q.to + kAfter, q.from + kMost);
    o.max_ticks = last + 2;
    ride_tl_ = std::make_shared<const RoomTimeline>(room_timeline(L.c.room, E.scn_im, ride_list_->atoms, o));
    if (ride_pick_ < 0) {
        ride_back_state_ = E.state_view;
        ride_back_dyn_ = view_dyn_;
    }
    ride_pick_ = pick;
    ride_f_ = L.c.file;
    ride_id_ = q.id;
    ride_sig_ = ride_list_->sig;
    ride_from_ = std::max(0, q.from - kBefore);
    ride_to_ = std::max(ride_from_ + 1, last);
    ride_t_ = ride_from_;
    ride_play_ = true;
    ride_st_.clear();
    ride_pt_.clear();
    ride_track_k_.clear();
    ride_shown_.clear();
    if (E.state_view >= 0 || !view_dyn_) {   // the whole room: the run says what of it is there
        E.state_view = -1;
        view_dyn_ = true;
        room_mesh(L, true);
    }
}

void App::ride_leave() {
    if (ride_pick_ < 0) return;
    ride_pick_ = -1;
    ride_play_ = false;
    ride_tl_.reset();
    ride_st_.clear();
    ride_pt_.clear();
    ride_track_.clear();
    ride_track_k_.clear();
    ride_lamp_.clear();
    ride_shown_.clear();
    ride_xf_.clear();
    ride_at_xf_.clear();
    v3d_.set_moves({}, {});
    if (ride_base_gen_ == view_gen_ && ride_base_.size() == pick_tris_.size())
        for (size_t i = 0; i < pick_tris_.size(); i++) memcpy(pick_tris_[i].a, ride_base_[i].data(), 9 * sizeof(float));
    gb_shown_.clear();   // lights_game puts the polygons' light and the lamps' row back
    const auto it = cache_.find(ride_f_);
    ride_f_ = nullptr;
    if (it == cache_.end() || !it->second) return;
    Loaded& R = *it->second;
    const bool same = view_dyn_ == ride_back_dyn_ && R.ed.state_view == ride_back_state_;
    view_dyn_ = ride_back_dyn_;
    R.ed.state_view = ride_back_state_;
    if (!same && sel_.f == R.c.file && sel_.k == K_LIGHTS) room_mesh(R, true);
}

std::shared_ptr<const VmState> App::ride_state(int tick) {
    tick = std::clamp(tick, 0, std::max(0, ride_tl_->end));
    const auto it = ride_st_.find(tick);
    if (it != ride_st_.end()) return it->second;
    if (ride_st_.size() > 6) ride_st_.clear();
    return ride_st_[tick] = std::make_shared<const VmState>(ride_tl_->at(tick));
}

// ---------------------------------------------------------------- the pieces of the room

// the copies of the room's pieces: each place a CREATE puts a group at, once (lead - of each piece, -1 none); zero - a group -> the copy
// its CREATE puts at the room's origin (drawn as the room's body); of_at - a CREATE -> its copy
void App::ride_lay(const json& pieces, const RideList* list, std::vector<RideCopy>& copy, std::vector<int>& lead, std::map<int, int>& zero,
                   std::map<int64_t, int>& of_at) {
    const int np = (int)pieces.size();
    copy.assign(1, RideCopy());
    lead.assign((size_t)np, -1);
    zero.clear();
    of_at.clear();
    for (int s = 0; s < np; s++) {
        const json& p = pieces[(size_t)s];
        if (p.value("deleted", false)) continue;
        const int ld = p.value("lead", s), gi = p.value("gi", -1);
        if (ld < 0 || ld >= np) continue;
        if (lead[(size_t)ld] < 0) {
            RideCopy c;
            c.gi = gi;
            c.lead = ld;
            uint32_t g = 0;
            if (p.contains("group") && p["group"].is_string() && hex_parse(p["group"].get<std::string>(), g)) c.gp = g & 0x1FFFFFu;
            c.at[0] = p.value("x", 0);
            c.at[1] = p.value("y", 0);
            c.at[2] = p.value("z", 0);
            c.turn[0] = p.value("rx", 0);
            c.turn[1] = p.value("ry", 0);
            c.turn[2] = p.value("rz", 0);
            c.turn[3] = p.value("anim", 0);
            c.turned = c.turn[0] || c.turn[1] || c.turn[2] || c.turn[3];
            c.rides = gi >= 0 && !p.contains("from") && list && list->gps.count(c.gp) != 0;
            lead[(size_t)ld] = (int)copy.size();
            copy.push_back(c);
        }
        of_at[vm_at(p.value("at", (int64_t)-1))] = lead[(size_t)ld];
        if (gi >= 0 && !p.contains("from") && !p.value("placed", false) && p.value("anim", 0) == 0) zero.emplace(gi, lead[(size_t)ld]);
    }
}

// two sections of one ring: one group, turned alike, both in the room's first version (or one and the same)
bool App::ride_alike(const RideCopy& a, const RideCopy& b) {
    return a.gi >= 0 && a.gi == b.gi && !a.turn[3] && !memcmp(a.turn, b.turn, sizeof a.turn) && !a.tris.empty() && !b.tris.empty();
}
bool App::ride_twins(const RideCopy& a, const RideCopy& b) { return ride_alike(a, b) && !a.late && !b.late; }

// at how many places each group is, each copy's box, the versions of a ring's section: a riding piece of the same box at the same place
// (ST40C's walls with the floor's door); (S195) the pieces made anew: another group of the same box at all of its places (dc_lamp_anew)
void App::ride_count(std::vector<RideCopy>& copy, const std::vector<std::array<float, 9>>& tri, std::map<int, std::set<int>>& vers) {
    std::map<int, int> places;
    for (const RideCopy& c : copy)
        if (c.gi >= 0 && !c.late && !c.turned && !c.tris.empty()) places[c.gi]++;
    for (RideCopy& c : copy) {
        if (c.gi >= 0 && places.count(c.gi)) c.copies = places[c.gi];
        c.ring = c.all = 0;
        for (const RideCopy& d : copy) {
            c.ring += ride_twins(c, d);
            c.all += ride_alike(c, d);
        }
        c.ring = std::max(c.ring, 1);
        c.all = std::max(c.all, 1);
        c.as.clear();
    }
    for (RideCopy& c : copy)
        for (size_t k = 0; k < c.tris.size(); k++) {
            const float* b = tri[(size_t)c.tris[k]].data();   // a, e1, e2
            for (int e = 0; e < 3; e++)
                for (int u = 0; u < 3; u++) {
                    const float v = b[u] + (e ? b[e * 3 + u] : 0.f) - (float)c.at[u];
                    c.lo[u] = k || e ? std::min(c.lo[u], v) : v;
                    c.hi[u] = k || e ? std::max(c.hi[u], v) : v;
                }
        }
    vers.clear();
    for (const RideCopy& a : copy)
        for (const RideCopy& b : copy) {
            if (!a.rides || !b.rides || a.all < 2 || a.gi == b.gi || a.tris.empty() || b.tris.empty()) continue;
            bool same = true;
            for (int u = 0; u < 3; u++)
                same = same && std::abs(a.at[u] - b.at[u]) <= DC_LAMP_HOME && std::fabs(a.lo[u] - b.lo[u]) <= DC_LAMP_BOX && std::fabs(a.hi[u] - b.hi[u]) <= DC_LAMP_BOX;
            if (same) vers[a.gi].insert(b.gi);
        }
    std::map<int, std::vector<int>> of;   // a group -> its places, the later versions' too
    for (size_t c = 1; c < copy.size(); c++)
        if (copy[c].gi >= 0 && !copy[c].tris.empty()) of[copy[c].gi].push_back((int)c);
    for (auto a = of.begin(); a != of.end(); ++a)
        for (auto b = std::next(a); b != of.end(); ++b) {
            const std::vector<int>&A = a->second, &B = b->second;
            const int n = (int)A.size();
            if (B.size() != A.size() || n > DC_LAMP_SECS) continue;
            int pa[DC_LAMP_SECS][3], pb[DC_LAMP_SECS][3], to[DC_LAMP_SECS];
            float xa[6], xb[6];
            for (int i = 0; i < n; i++) {
                memcpy(pa[i], copy[(size_t)A[(size_t)i]].at, sizeof pa[i]);
                memcpy(pb[i], copy[(size_t)B[(size_t)i]].at, sizeof pb[i]);
            }
            for (int u = 0; u < 3; u++) {
                xa[u] = copy[(size_t)A[0]].lo[u];
                xa[3 + u] = copy[(size_t)A[0]].hi[u];
                xb[u] = copy[(size_t)B[0]].lo[u];
                xb[3 + u] = copy[(size_t)B[0]].hi[u];
            }
            bool same = dc_lamp_anew(pa, xa, pb, xb, n, to) != 0;
            for (int i = 0; same && i < n; i++) same = !memcmp(copy[(size_t)A[(size_t)i]].turn, copy[(size_t)B[(size_t)to[i]]].turn, sizeof copy[0].turn);
            for (int i = 0; same && i < n; i++) {
                copy[(size_t)A[(size_t)i]].as.push_back(B[(size_t)to[i]]);
                copy[(size_t)B[(size_t)to[i]]].as.push_back(A[(size_t)i]);
            }
        }
}

// ---------------------------------------------------------------- the pieces of the view

void App::ride_copies(Loaded& L) {
    RoomEdit& E = L.ed;
    if (v3d_.mesh_gen() != view_gen_ || pick_f_ != L.c.file || pick_tris_.size() < view_tris_.size()) return;
    const std::string k = strfmt("%u|%p|", view_gen_, (const void*)L.c.file) + (ride_list_ && ride_list_f_ == L.c.file ? ride_list_->sig : std::string());
    if (k == ride_copy_k_) return;
    ride_copy_k_ = k;
    const size_t n = view_tris_.size();
    if (ride_base_gen_ != view_gen_ || ride_base_.size() != pick_tris_.size()) {
        ride_base_gen_ = view_gen_;
        ride_base_.resize(pick_tris_.size());
        for (size_t i = 0; i < pick_tris_.size(); i++) memcpy(ride_base_[i].data(), pick_tris_[i].a, 9 * sizeof(float));
    }
    ride_tri_.assign(n, -1);
    const int np = (int)E.pieces.size();
    std::vector<int> lead;
    std::map<int, int> zero;
    ride_lay(E.pieces, ride_list_f_ == L.c.file ? ride_list_.get() : nullptr, ride_copy_, lead, zero, ride_of_at_);
    for (size_t i = 0; i < n; i++) {
        const PickTri& q = pick_tris_[i];
        int c = -1;
        if (q.kind == 1) c = q.owner >= 0 && q.owner < np ? lead[(size_t)q.owner] : -1;
        else if (q.kind == 0) {
            const auto it = zero.find((int)view_tris_[i].group);
            c = it != zero.end() ? it->second : 0;
        }
        ride_tri_[i] = c;
        if (c < 0) continue;
        RideCopy& C = ride_copy_[(size_t)c];
        C.tris.push_back((int)i);
        if (c) C.by.emplace(ride_tri_key(view_tris_[i]), (int)i);
        if (q.late) C.late = true;
    }
    ride_count(ride_copy_, ride_base_, ride_vers_);
    ride_poly_k_.clear();
    ride_track_k_.clear();
    ride_lit_k_.clear();
    ride_own_k_.clear();
    ride_shown_.clear();
}

// each big piece of the run after each tick, as the game follows it (gpu_vk_raster.cpp dc_lmst_ride_now): the place it is of, on its way
// or not, put to the ring's other end since
void App::ride_track(Loaded& L) {
    if (!ride_tl_) return;
    const std::string k = strfmt("%p|", (const void*)ride_tl_.get()) + ride_copy_k_;
    if (k == ride_track_k_) return;
    ride_track_k_ = k;
    ride_track_of(L.c, ride_list_->cams, *ride_tl_, std::min(ride_tl_->end, ride_to_ + 1), ride_copy_, ride_vers_, ride_of_at_, ride_track_);
}

void App::ride_track_of(const FileContent& f, const std::vector<char>& cams, const RoomTimeline& T, int nt, const std::vector<RideCopy>& copy,
                        const std::map<int, std::set<int>>& vers, const std::map<int64_t, int>& of_at, std::map<int, std::vector<RideAt>>& out) {
    out.clear();
    std::map<int, std::vector<int>> of;   // a group -> its places
    for (size_t c = 1; c < copy.size(); c++)
        if (copy[c].gi >= 0) of[copy[c].gi].push_back((int)c);
    std::map<int, int> moved;   // a group -> the last tick one of it was off its places
    std::map<int, RideAt> now;
    std::map<int, std::array<DcLampSec, kVmSections>> ring;   // a riding group -> its sections and their versions, for its lamps
    std::map<int, std::array<float, 3>> mid;
    for (const RideCopy& c : copy)
        if (c.rides && !c.tris.empty() && !mid.count(c.gi)) {
            mid[c.gi] = {(c.lo[0] + c.hi[0]) * 0.5f, (c.lo[1] + c.hi[1]) * 0.5f, (c.lo[2] + c.hi[2]) * 0.5f};
            memset(ring[c.gi].data(), 0, sizeof(DcLampSec) * kVmSections);
        }
    // 25.12.2026 (S197, the player, of ST60F's lift to 2F: "at the very start, as it begins to go up, the lamps of the first two sections
    // stick to the floor, to the lift, and do not stay on the walls"): is the version in slot k seen after tick t - the script shows it (what
    // a camera's own routine hides is there still) and no other one is painted over all of it. The spare wall with that lift's gates stands at
    // the floor all the way up behind the walls that go by, no one sees it - and it took their lamps. Asked only of a version away from the
    // ring's sections, anew when a command touched a section since and the sections stand or are ordered otherwise (the painting takes a
    // tenth of a millisecond and more, a lift's run has thousands of ticks)
    std::array<char, kVmSections> seen;
    std::array<int, kVmSections> seen_t;
    std::array<std::vector<int>, kVmSections> seen_k;
    const std::shared_ptr<RideMesh> mesh = ride_mesh();
    seen_t.fill(-1);
    std::vector<int> touch(T.changes);
    for (const VmEvent& e : T.events)
        if (e.kind == VmEvent::SECTION) touch.push_back(e.tick);
    std::sort(touch.begin(), touch.end());
    static const bool asked = [] { const char* e = std::getenv("DCME_LAMP_SEEN"); return !(e && *e == '0'); }();   // the checks: 0 - as before
    auto is_seen = [&](int k, int t) {
        if (!asked) return true;
        int& was = seen_t[(size_t)k];
        const auto e = std::upper_bound(touch.begin(), touch.end(), was);
        if (was < 0 || (e != touch.end() && *e <= t)) {
            const VmState s = T.at(t);
            std::vector<int> how = {s.sec[k].cam_set || vm_section_drawn(s, k)};
            for (int q = 0; q < kVmSections; q++) {
                const VmSection& x = s.sec[q];
                if (x.alive && x.shown && x.sort_mode == 2 && x.parent_cat == 0 && x.gi >= 0)
                    how.insert(how.end(), {q, x.gi, x.type, x.sort_slot, x.place[0], x.place[1], x.place[2], x.turn[0], x.turn[1], x.turn[2]});
            }
            if (was < 0 || how != seen_k[(size_t)k]) seen[(size_t)k] = how[0] && !ride_painted(f, s, &cams, nullptr, k, mesh.get()).whole[k];
            seen_k[(size_t)k] = std::move(how);
        }
        was = t;
        return seen[(size_t)k] != 0;
    };
    float her[3] = {0, 0, 0};
    size_t b = 0, g = 0;
    for (int t = 0; t <= nt; t++) {
        std::map<int, int> jump;
        if (t % 10 == 0) {
            const VmState s = T.at(t);
            memcpy(her, s.act[10].pos, sizeof her);
        }
        for (; b < T.bigs.size() && T.bigs[b].tick <= t; b++) {
            const VmBig& v = T.bigs[b];
            RideAt q;
            q.gi = v.gi;
            q.on = v.gi >= 0;
            memcpy(q.p, v.p, sizeof q.p);
            const auto m = of_at.find(vm_at(v.at));
            if (m != of_at.end() && copy[(size_t)m->second].gi == v.gi) q.made = m->second;
            now[v.slot] = q;
        }
        for (; g < T.goes.size() && T.goes[g].tick <= t; g++) {
            const VmGo& v = T.goes[g];
            RideAt& q = now[v.slot];
            for (int j = 0; j < 3; j++) q.p[j] += v.d[j];
            jump[v.slot] = std::abs(v.d[0]) + std::abs(v.d[1]) + std::abs(v.d[2]);
        }
        std::map<int, int> home;
        for (auto& [slot, q] : now) {
            if (!q.on) continue;
            int h = -1;
            const auto pl = of.find(q.gi);
            if (pl != of.end())
                for (int c : pl->second) {
                    const int* a = copy[(size_t)c].at;
                    if (std::fabs((float)(a[0] - q.p[0])) < kHome && std::fabs((float)(a[1] - q.p[1])) < kHome && std::fabs((float)(a[2] - q.p[2])) < kHome) h = c;
                }
            home[slot] = h;
            if (h < 0) moved[q.gi] = t;
        }
        for (auto& [slot, q] : now) {
            if (q.on) {
                const auto m = moved.find(q.gi);
                q.way = m != moved.end() && t - m->second <= kWayTicks;
                const int h = home[slot];
                if (!q.way && h >= 0) {
                    q.copy = h;
                    q.jumped = 0;
                } else {
                    if (q.copy < 0) q.copy = h >= 0 ? h : q.made;   // off its places from the start (ST610's boat floats lower): where it was made
                    if (q.copy < 0) {                               // met on its way: a place no other one of it has
                        const auto pl = of.find(q.gi);
                        if (pl != of.end())
                            for (int c : pl->second) {
                                bool used = false;
                                for (const auto& [s2, q2] : now) used = used || (s2 != slot && q2.on && q2.copy == c);
                                if (!used) {
                                    q.copy = c;
                                    break;
                                }
                            }
                        q.jumped = 1;
                    }
                    const auto j = jump.find(slot);
                    if (j != jump.end() && j->second > (int)DC_LAMP_JUMP) q.jumped = 1;
                }
            }
        }
        for (auto& [gi, S] : ring) {   // its lamps
            const auto vs = vers.find(gi);
            for (int k = 0; k < kVmSections; k++) {
                const auto it = now.find(k);
                DcLampSec& d = S[(size_t)k];
                d.on = 0;
                if (it == now.end() || !it->second.on) continue;
                d.on = it->second.gi == gi ? 1 : vs != vers.end() && vs->second.count(it->second.gi) ? 2 : 0;
                for (int u = 0; u < 3; u++) d.at[u] = (float)it->second.p[u];
            }
            for (int k = 0; k < kVmSections; k++) {
                DcLampSec& d = S[(size_t)k];
                if (d.on != 2) continue;
                bool by = false;   // beside a section of the ring it takes nothing: not asked
                for (const DcLampSec& q : S) by = by || (q.on == 1 && dc_lamp_way(q.at, d.at) <= DC_LAMP_JUMP * 0.5f);
                if (!by && !is_seen(k, t)) d.on = 0;
            }
            dc_lamp_ring(S.data(), kVmSections, mid[gi].data(), her, vm_cam_cut(T, t) ? 1 : 0);
            for (auto& [slot, q] : now)
                if (q.on && q.gi == gi) {
                    q.fade = (uint8_t)S[(size_t)slot].fade;
                    for (int u = 0; u < 3; u++) q.lamp[u] = (int)std::lround(S[(size_t)slot].p[u]);
                }
        }
        for (const auto& [slot, q] : now) {
            std::vector<RideAt>& v = out[slot];
            v.resize((size_t)t + 1);
            v[(size_t)t] = q;
        }
    }
    for (auto& [slot, v] : out)
        if ((int)v.size() < nt + 1) v.resize((size_t)nt + 1);
}

// the brightest place of each riding group and of each of its polygons in the map the view shows (the game's dc_lmst_ride_make)
void App::ride_light(Loaded& L) {
    const bool map = !gb_mapsig_.empty() && gb_mapmesh_ == gb_mesh_ && !gb_light_.T.empty() && gb_poly_.size() == view_tris_.size();
    const std::string k = ride_copy_k_ + "|" + (map ? gb_mapsig_ + (gb_mapquick_ ? "|q" : "|f") : std::string());
    if (k == ride_lit_k_) return;
    ride_lit_k_ = k;
    ride_lit_.clear();
    ride_ids_ = gb_poly_;
    if (!map) return;
    ride_lend(ride_copy_, ride_base_, gb_light_, ride_ids_);
    ride_light_of(ride_copy_, ride_ids_, gb_light_, ride_lit_);
}

// 25.12.2026 (S195, ST60F's scene: the platform painted yellow is a later version of the room, not baked anywhere): a piece made anew
// whose group has no patch in the map has the light of the former one - each polygon the patch of the polygon at the same corners
void App::ride_lend(const std::vector<RideCopy>& copy, const std::vector<std::array<float, 9>>& tri, const View3D::GameLight& G, std::vector<int>& id) {
    auto has = [&](int p) { return patch_there(G, p); };
    auto corner = [&](int t, int e) {
        const float* v = tri[(size_t)t].data();   // a, e1, e2
        std::array<int, 3> c;
        for (int u = 0; u < 3; u++) c[(size_t)u] = (int)std::lround(v[u] + (e ? v[e * 3 + u] : 0.f));
        return c;
    };
    auto front = [&](int t) {
        const float* v = tri[(size_t)t].data();
        std::array<float, 3> n = {v[4] * v[8] - v[5] * v[7], v[5] * v[6] - v[3] * v[8], v[3] * v[7] - v[4] * v[6]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (float& x : n) x /= std::max(l, 1e-6f);
        return n;
    };
    const std::vector<int> was = id;
    std::set<int> baked;   // the groups with light of their own
    for (const RideCopy& C : copy)
        if (C.gi >= 0 && std::any_of(C.tris.begin(), C.tris.end(), [&](int t) { return has(was[(size_t)t]); })) baked.insert(C.gi);
    for (const RideCopy& C : copy) {
        if (C.as.empty() || baked.count(C.gi)) continue;
        std::map<std::array<int, 3>, std::vector<int>> at;   // a corner -> the former piece's triangles there
        for (int d : C.as)
            for (int t : copy[(size_t)d].tris)
                if (has(was[(size_t)t]))
                    for (int e = 0; e < 3; e++) at[corner(t, e)].push_back(t);
        if (at.empty()) continue;
        for (int t : C.tris) {
            if (has(was[(size_t)t])) continue;
            const auto a = at.find(corner(t, 0)), b = at.find(corner(t, 1)), c = at.find(corner(t, 2));
            if (a == at.end() || b == at.end() || c == at.end()) continue;
            auto of = [&](const std::vector<int>& v, int p) { return std::any_of(v.begin(), v.end(), [&](int q) { return was[(size_t)q] == p; }); };
            const std::array<float, 3> n = front(t);
            for (int q : a->second) {   // one polygon of the map at all three corners, turned the same way
                const int p = was[(size_t)q];
                const std::array<float, 3> m = front(q);
                if (n[0] * m[0] + n[1] * m[1] + n[2] * m[2] < 0.9f || !of(b->second, p) || !of(c->second, p)) continue;
                id[(size_t)t] = p;
                break;
            }
        }
    }
}

void App::ride_light_of(const std::vector<RideCopy>& copy, const std::vector<int>& id, const View3D::GameLight& G, std::map<int, RideLit>& out) {
    out.clear();
    std::map<int, std::vector<int>> of;
    for (size_t c = 1; c < copy.size(); c++) {
        const RideCopy& C = copy[c];
        if (C.rides && !C.turned && !C.tris.empty()) of[C.gi].push_back((int)c);
    }
    for (const auto& [gi, cs] : of) {
        std::map<uint64_t, std::vector<std::pair<int, float>>> lum;   // a polygon -> its light at each place
        RideLit r;
        double top = -1.0;
        for (int c : cs) {
            double sum = 0;
            int cnt = 0, all = 0;
            for (const auto& [key, t] : copy[(size_t)c].by) {
                if ((key & 3) == 2) continue;   // a quad once
                all++;
                const float v = patch_lum(G, id[(size_t)t]);
                if (v < 0.f) continue;
                sum += v;
                cnt++;
                lum[key].push_back({c, v});
            }
            if (cnt * 2 < all || !cnt) continue;
            if (sum / cnt > top) {
                top = sum / cnt;
                r.best = c;
            }
        }
        if (r.best < 0) continue;
        for (const auto& [key, v] : lum) {
            int t = -1;
            float tl = 0.f;
            for (const auto& [c, y] : v)
                if (c == r.best) {
                    t = c;
                    tl = y;
                }
            for (const auto& [c, y] : v)
                if (t < 0 || y > tl * (t == r.best ? 1.15f : 1.f)) {
                    t = c;
                    tl = y;
                }
            r.top[key] = t;
            if ((key & 3) == 1) r.top[(key & ~(uint64_t)3) | 2] = t;
        }
        out[gi] = r;
    }
}

// how the piece of copy c0 in a slot goes at a tick, as the game follows it: the light it has is its place's, on its way - its own till it
// is put to the other end, then each polygon its brightest place's
App::RideGo App::ride_go(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<RideLamp>& at, const std::vector<RideCopy>& copy,
                         const std::map<int, std::vector<RideAt>>& track, const std::map<int, RideLit>& lit, int c0, int slot, int tick) {
    RideGo g;
    const auto tr = track.find(slot);
    const RideCopy& C = copy[(size_t)c0];
    if (tr == track.end() || C.turned || tick < 0 || (size_t)tick >= tr->second.size()) return g;
    const RideAt& A = tr->second[(size_t)tick];
    if (!A.on || A.gi != C.gi) return g;
    const auto l = lit.find(C.gi);
    g.carries = C.rides ? ride_carries(V, own, at, copy, C) : 1;
    g.lit = l != lit.end() && g.carries > 0 ? &l->second : nullptr;
    g.home = A.copy;
    g.way = A.way != 0;
    g.own = g.lit && A.copy == g.lit->best && !A.jumped;
    return g;
}

int App::ride_take_light(const std::vector<RideCopy>& copy, const std::vector<int>& id, const View3D::GameLight& G, int c0, uint64_t key, int own, const RideGo& S, int live,
                         int& from) {
    from = -1;
    int j = S.home;
    if (S.lit && ((S.way && !S.own) || !patch_there(G, own))) {   // (S195) a section of a later version has no light at its place: that of its group
        const auto q = S.lit->top.find(key);
        j = q != S.lit->top.end() ? q->second : S.home;
    }
    // not a big piece, or one without its lamps: the lamps live - off its place, a big one all the way (it passes its places)
    if (S.home < 0 || (S.way && !S.lit) || S.carries < 0) return S.away || S.home >= 0 ? live : own;
    if (j == c0 || j < 0) return own;
    const RideCopy& J = copy[(size_t)j];
    const auto q = J.by.find(key);
    if (q == J.by.end() || id[(size_t)q->second] <= 0) return own;
    from = j;
    return id[(size_t)q->second];
}

// the lamps' row for what is lit live, the lamps where they are now, as much of them lit
bool App::ride_row(const std::vector<RoomLight>& V, const std::vector<RideLamp>& at, std::vector<float>& row) {
    bool off = false;   // a lamp is not at its home place, or not all lit
    if (row.size() != 1024u * 4u) return off;
    std::vector<char> used(V.size(), 0);
    const int nb = std::clamp((int)std::lround(row[3]), 0, 64);
    for (int q = 0; q < nb; q++) {
        float* t = &row[(size_t)(8 + q * 8) * 4];
        for (size_t i = 0; i < V.size() && i < at.size(); i++) {
            if (used[i] || !V[i].on || !light_is_lamp(V[i].type) || std::fabs(t[0] - V[i].pos[0]) > 0.6f || std::fabs(t[1] - V[i].pos[1]) > 0.6f ||
                std::fabs(t[2] - V[i].pos[2]) > 0.6f)
                continue;
            used[i] = 1;
            for (int u = 0; u < 3; u++) {
                t[u] += at[i].d[u];
                t[28 + u] = -at[i].d[u];   // (S194) its way home, how much of it is out
                off = off || std::fabs(at[i].d[u]) > 0.5f;
            }
            t[31] = 1.f - at[i].lit;
            off = off || t[31] > 0.001f;
            break;
        }
    }
    return off;
}

// ---------------------------------------------------------------- what a lamp hangs on

// the polygons of the light map (the bake's own: their corners; a patch in it, or left out of the bake by him) with the piece each is of
// (S197) the emissive areas as they are now, in short: what the polygons that glow are of
static std::string glow_sig(const RoomLook& k) {
    size_t h = 14695981039346656037ull;
    auto put = [&](const void* p, size_t n) {
        for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)p)[i]) * 1099511628211ull;
    };
    for (const TexGlow& g : k.glow) {
        const int a[4] = {g.tpage, g.clut, g.only ? 1 : 0, (int)g.polys.size()};
        put(a, sizeof a);
        put(g.rect, sizeof g.rect);
        for (const GlowPoly& p : g.polys) {
            const uint32_t b[3] = {p.gp, (uint32_t)p.tq, (uint32_t)p.i};
            put(b, sizeof b);
        }
    }
    return strfmt("|%d %zx", (int)k.glow.size(), h);
}
// (S197) a light painted on the wall: an emissive area of the room glows on this triangle's polygon (dc_lampride.h)
static bool glows(const RoomLook& k, const std::vector<BakeGroup>& G, const MTri& t) {
    if (k.glow.empty()) return false;
    PolyKey p;
    const bool have = poly_of(G, t, p) && p.tq != 0 && !piece_copy_key(p.gp);
    return glow_class(k.glow, t, have, GlowPoly{p.gp, p.tq, p.i}) == 2;
}

static bool glow_rule() {   // the checks: DCME_LAMP_GLOW=0 - as before S197
    static const bool on = [] { const char* e = std::getenv("DCME_LAMP_GLOW"); return !(e && *e == '0'); }();
    return on;
}

void App::ride_polys(Loaded& L) {
    ride_copies(L);
    const bool map = gb_mapmesh_ == gb_mesh_ && !gb_mapsig_.empty() && !gb_light_.T.empty();
    const std::string k = ride_copy_k_ + strfmt("|%zx|%d", (size_t)gb_mesh_, map ? 1 : 0) + glow_sig(L.ed.look);
    if (k == ride_poly_k_) return;
    ride_poly_k_.clear();
    ride_own_k_.clear();
    ride_poly_.clear();
    if (gb_poly_.size() != view_tris_.size() || ride_tri_.size() != view_tris_.size()) return;   // not ready: asked again
    ride_poly_k_ = k;
    const std::vector<BakeGroup> G = bake_groups(L.c);
    const size_t tot = gb_model_.meta.size();
    std::vector<char> seen(tot + 1, 0);
    for (size_t i = 0; i < view_tris_.size(); i++) {
        const int id = gb_poly_[i], c = ride_tri_[i];
        if (id <= 0 || (size_t)id > tot || c < 0 || seen[(size_t)id] || ride_copy_[(size_t)c].late) continue;
        if (map) {
            const size_t o = (size_t)(id >> 8) * 1024u * 4u + (size_t)(id & 255) * 16u;
            const bool live = (size_t)id <= gb_live_.size() && gb_live_[(size_t)id - 1];   // (S194) he left it out of the bake: it stands there still
            if (o + 16u > gb_light_.T.size() || !(live || gb_light_.T[o + 3] > 0.5f)) continue;
        } else if (gb_flag_.size() > i && (gb_flag_[i] & RL_SKY)) continue;
        seen[(size_t)id] = 1;
        const float* v = &gb_model_.v12[(size_t)(id - 1) * 12u];
        DcLampPoly q;
        q.nv = (gb_model_.meta[(size_t)id - 1] & 4u) ? 4 : 3;
        static const int kStrip[4] = {0, 1, 3, 2};   // the game's quad around
        for (int e = 0; e < 4; e++) memcpy(q.v[e], v + 3 * (q.nv == 4 ? kStrip[e] : std::min(e, 2)), 3 * sizeof(float));
        q.piece = c;
        q.rides = ride_copy_[(size_t)c].rides ? 1 : 0;
        q.copies = ride_copy_[(size_t)c].rides ? ride_copy_[(size_t)c].copies : 1;
        q.glow = glow_rule() && glows(L.ed.look, G, view_tris_[i]) ? 1 : 0;
        ride_poly_.push_back(q);
    }
}

int App::ride_piece(Loaded&, const RoomLight& l, bool rule) { return ride_piece_of(l, rule, ride_copy_, ride_poly_); }

int App::ride_piece_of(const RoomLight& l, bool rule, const std::vector<RideCopy>& copy, const std::vector<DcLampPoly>& poly) {
    if (!light_is_lamp(l.type)) return -1;
    if (!rule && l.ride == 1) return -1;
    if (!rule && l.ride == 2)
        for (size_t c = 1; c < copy.size(); c++) {
            const RideCopy& C = copy[c];
            if (C.gp == l.ride_gp && std::abs(C.at[0] - l.ride_at[0]) <= 2 && std::abs(C.at[1] - l.ride_at[1]) <= 2 && std::abs(C.at[2] - l.ride_at[2]) <= 2) return (int)c;
        }
    float pts[DC_LAMP_PTS][3];
    const int n = lamp_points(l, pts);
    return dc_lamp_piece(pts, n, lamp_body(l), poly.data(), (int)poly.size(), nullptr);
}

bool App::ride_over_of(const RoomLight& l, int own, const std::vector<DcLampPoly>& poly) {
    static const bool on = [] { const char* e = std::getenv("DCME_LAMP_OVER"); return !(e && *e == '0'); }();   // DCME_LAMP_OVER=0 - as before S207
    if (!on || own < 1 || l.ride != 2 || !light_is_lamp(l.type)) return false;
    float pts[DC_LAMP_PTS][3];
    const int n = lamp_points(l, pts);
    for (const DcLampPoly& q : poly)
        if (q.piece == own)
            for (int i = 0; i < n; i++)
                if (dc_lamp_poly_d(pts[i], &q, DC_LAMP_REACH) <= DC_LAMP_REACH) return false;
    return true;
}

void App::ride_bind(Loaded& L) {
    const std::vector<RoomLight>& V = L.ed.lights;
    if (lights_back_on_ && ride_own_.size() == V.size()) return;   // a drag: as it was at its start
    ride_polys(L);
    std::string k = ride_poly_k_ + "|";
    for (const RoomLight& l : V)
        k += strfmt("%d %d %d %d %d %d %.1f %.1f %d %X %d %d %d;", l.type, l.pos[0], l.pos[1], l.pos[2], l.shape, l.length, l.yaw, l.pitch, l.ride, l.ride_gp,
                    l.ride_at[0], l.ride_at[1], l.ride_at[2]);
    if (k == ride_own_k_) return;
    ride_own_k_ = k;
    ride_shown_.clear();
    ride_own_.resize(V.size());
    ride_over_.resize(V.size());
    for (size_t i = 0; i < V.size(); i++) {
        ride_own_[i] = ride_piece(L, V[i]);
        ride_over_[i] = ride_over_of(V[i], ride_own_[i], ride_poly_);
    }
}

std::vector<int> App::ride_hang(Loaded& L, bool shown) {
    if (!ride_here(L)) return {};
    if (!shown) ride_bind(L);
    return ride_own_.size() == L.ed.lights.size() ? ride_own_ : std::vector<int>();
}

std::string App::ride_copy_name(const RideCopy& c) const {
    std::string s = strfmt("%06X", c.gp);
    if (c.copies > 1 || c.at[0] || c.at[1] || c.at[2]) {   // the place, as the panel's fields: metres, up positive
        s += " at";
        static const char kAx[3] = {'x', 'y', 'z'};
        bool any = false;
        for (int q = 0; q < 3; q++)
            if (c.at[q]) {
                s += strfmt(" %c %s", kAx[q], pos_num(c.at[q], kAx[q]).c_str());
                any = true;
            }
        if (!any) s += " 0";
    }
    return s;
}

// the same lamp at the same place of the ring's other sections (one a section, the nearest)
std::vector<int> App::ride_mates(const std::vector<RoomLight>& V, const std::vector<int>& own, int i) const {
    std::vector<int> out;
    if (i < 0 || i >= (int)V.size() || own.size() != V.size()) return out;
    const int c = own[(size_t)i];
    if (c < 1 || c >= (int)ride_copy_.size() || !ride_copy_[(size_t)c].rides || ride_copy_[(size_t)c].ring < 2) return out;
    const RoomLight me = lamp_of(V[(size_t)i]);
    std::map<int, std::pair<int, int>> best;   // a section -> the lamp there and how far off it is
    for (int j = 0; j < (int)V.size(); j++) {
        const int d = own[(size_t)j];
        if (j == i || d < 1 || d >= (int)ride_copy_.size() || d == c || !ride_twins(ride_copy_[(size_t)d], ride_copy_[(size_t)c])) continue;
        int away = 0;
        for (int q = 0; q < 3; q++)
            away = std::max(away, std::abs((V[(size_t)j].pos[q] - ride_copy_[(size_t)d].at[q]) - (V[(size_t)i].pos[q] - ride_copy_[(size_t)c].at[q])));
        if (away > (int)kMate || !(lamp_of(V[(size_t)j]) == me)) continue;
        const auto it = best.find(d);
        if (it == best.end() || away < it->second.second) best[d] = {j, away};
    }
    for (const auto& kv : best) out.push_back(kv.second.first);
    std::sort(out.begin(), out.end());
    return out;
}

// what changed of the lamps `moved` since `was` (own - what they hung on then) goes to the same lamps of the ring's other sections
void App::ride_follow(Loaded& L, const std::vector<RoomLight>& was, const std::vector<int>& own, const std::vector<int>& moved) {
    std::vector<RoomLight>& V = L.ed.lights;
    if (was.size() != V.size() || own.size() != V.size()) return;
    std::vector<char> hit(V.size(), 0);
    for (int i : moved)
        if (i >= 0 && i < (int)V.size()) hit[(size_t)i] = 1;
    for (int i : moved) {
        if (i < 0 || i >= (int)V.size()) continue;
        const RoomLight &a = was[(size_t)i], &b = V[(size_t)i];
        if (lamp_of(a) == lamp_of(b) && !memcmp(a.pos, b.pos, sizeof a.pos)) continue;   // its name, what it hangs on: its own
        for (int m : ride_mates(was, own, i)) {
            if (hit[(size_t)m]) continue;
            hit[(size_t)m] = 1;
            const RoomLight& o = was[(size_t)m];
            RoomLight r = b;
            r.name = o.name;
            r.game = o.game;
            memcpy(r.raw, o.raw, sizeof r.raw);
            r.ride = o.ride;
            r.ride_gp = o.ride_gp;
            memcpy(r.ride_at, o.ride_at, sizeof r.ride_at);
            for (int q = 0; q < 3; q++) r.pos[q] = std::clamp(o.pos[q] + b.pos[q] - a.pos[q], -32768, 32767);
            V[(size_t)m] = r;
        }
    }
}

int App::ride_every(Loaded& L, const std::vector<int>& G, bool on, std::string* why) {
    std::vector<RoomLight>& V = L.ed.lights;
    ride_own_k_.clear();
    ride_bind(L);
    int done = 0;
    if (!on) {
        std::vector<char> del(V.size(), 0);
        for (int i : G)
            for (int m : ride_mates(V, ride_own_, i))
                if (std::find(G.begin(), G.end(), m) == G.end()) del[(size_t)m] = 1;
        return ride_take(L, del);
    }
    int lamps = 0;
    for (const RoomLight& l : V) lamps += light_is_lamp(l.type);
    for (int i : G) {
        if (i < 0 || i >= (int)ride_own_.size()) continue;
        const int c = ride_own_[(size_t)i];
        if (c < 1 || !ride_copy_[(size_t)c].rides) continue;
        std::set<int> have = {c};
        for (int m : ride_mates(V, ride_own_, i)) have.insert(ride_own_[(size_t)m]);
        const RoomLight src = V[(size_t)i];
        for (size_t d = 1; d < ride_copy_.size(); d++) {
            const RideCopy &D = ride_copy_[d], &C = ride_copy_[(size_t)c];
            if (!ride_twins(D, C) || have.count((int)d)) continue;
            if (lamps >= LIGHTS_MAX) {
                if (why) *why = strfmt("the game's table holds %d lamps: not on every section", (int)LIGHTS_MAX);
                return done;
            }
            RoomLight n = src;
            n.game = LG_NEW;
            n.raw[3] = 0;
            for (int q = 0; q < 3; q++) n.pos[q] = std::clamp(src.pos[q] + D.at[q] - C.at[q], -32768, 32767);
            if (n.ride == 2)
                for (int q = 0; q < 3; q++) n.ride_at[q] = D.at[q];
            V.push_back(n);
            ride_pin(L, (int)V.size() - 1, (int)d);   // near something that stands too (the platform): on its section all the same
            lamps++;
            done++;
        }
        ride_own_k_.clear();
        ride_bind(L);
    }
    return done;
}

int App::ride_take(Loaded& L, const std::vector<char>& del) {
    std::vector<RoomLight>& V = L.ed.lights;
    std::vector<int> to(V.size(), -1);
    std::vector<RoomLight> v;
    int done = 0;
    for (size_t i = 0; i < V.size(); i++)
        if (i >= del.size() || !del[i]) {
            to[i] = (int)v.size();
            v.push_back(V[i]);
        } else done++;
    V = v;
    auto at = [&](int i) { return i >= 0 && i < (int)to.size() ? to[(size_t)i] : -1; };
    lights_sel_ = at(lights_sel_);
    for (int& i : lights_grp_) i = at(i);
    lights_fix_pick((int)V.size());
    ride_own_k_.clear();
    return done;
}

int App::ride_near(const RoomLight& l, const std::vector<DcLampPoly>& P, int gi, float& far_) const {
    std::vector<DcLampPoly> R;
    for (const DcLampPoly& q : P)
        if (gi >= 0 ? q.rides && ride_copy_[(size_t)q.piece].gi == gi : !q.rides) R.push_back(q);
    float pts[DC_LAMP_PTS][3];
    const int n = lamp_points(l, pts);
    std::vector<float> d((size_t)n, 1e9f);   // the middle one of its points: a strip's ends are at the walls beside
    for (int i = 0; i < n; i++)
        for (const DcLampPoly& q : R) d[(size_t)i] = std::min(d[(size_t)i], dc_lamp_poly_d(pts[i], &q, std::min(d[(size_t)i], DC_LAMP_FAR)));
    std::sort(d.begin(), d.end());
    far_ = d[(size_t)(n / 2)];
    return dc_lamp_piece(pts, n, lamp_body(l), R.data(), (int)R.size(), nullptr);
}

// by the rule where the rule says so (a version of the wall at the same place is the ring's), else the lamp itself says it
void App::ride_pin(Loaded& L, int i, int c) {
    RoomLight& l = L.ed.lights[(size_t)i];
    if (l.ride == 1 || !ride_is(c) || !light_is_lamp(l.type)) return;
    const bool said = l.ride == 2;
    l.ride = 0;
    const int r = ride_piece(L, l, true);
    const RideCopy& C = ride_copy_[(size_t)c];
    const bool same = r == c || (ride_is(r) && ride_copy_[(size_t)r].copies >= C.copies && !memcmp(ride_copy_[(size_t)r].at, C.at, sizeof C.at));
    if (same && !said) return;
    l.ride = 2;
    l.ride_gp = C.gp;
    memcpy(l.ride_at, C.at, sizeof l.ride_at);
}

// the lamps G let go: where the view shows them now (shown - their places there, a ride), else where they stand. Each hangs on the piece it
// is seen at, and stands where that piece puts it at its own place. One that hung on a riding piece (own) keeps to it while it is near it
// (kKeep) and what stands is not much nearer (kOff): a wall's lamp set a little off the wall by the platform is the wall's still
void App::ride_drop(Loaded& L, const std::vector<int>& G, const std::vector<RoomLight>* shown, const std::vector<RoomLight>* was, const std::vector<int>* own) {
    std::vector<RoomLight>& V = L.ed.lights;
    const bool on = shown && ride_on(L) && ride_at_xf_.size() == ride_copy_.size();
    if (G.empty() || (shown && shown->size() != V.size()) || (was && was->size() != V.size()) || (own && own->size() != V.size())) return;
    std::vector<DcLampPoly> P;   // the polygons where they are now
    std::map<int, int> slot_of;  // a drawn copy -> its big section
    std::vector<int> now(ride_copy_.size());   // (S195) a copy -> itself, else its piece made anew that is there instead of it
    for (size_t c = 0; c < now.size(); c++) now[c] = (int)c;
    int a = 0;
    if (on) {
        a = std::clamp((int)std::floor(ride_t_), 0, std::max(0, ride_tl_->end));
        const std::shared_ptr<const VmState> s = ride_state(a);
        for (int k = 0; k < kVmSections; k++) {
            const auto it = ride_of_at_.find(s->sec[k].at);
            if (it != ride_of_at_.end() && vm_section_drawn(*s, k) && ride_track_.count(k)) slot_of.emplace(it->second, k);
        }
        for (size_t c = 1; c < now.size(); c++)
            if (ride_at_xf_[c] == -2)
                for (int d : ride_copy_[c].as)
                    if (ride_at_xf_[(size_t)d] != -2) {
                        now[c] = d;
                        const auto sl = slot_of.find(d);
                        if (sl != slot_of.end()) slot_of.emplace((int)c, sl->second);
                        break;
                    }
        for (const DcLampPoly& q : ride_poly_) {
            const int x = ride_at_xf_[(size_t)now[(size_t)q.piece]];
            if (x == -2) continue;
            DcLampPoly r = q;
            if (x >= 0) {
                const float* m = &ride_xf_[(size_t)x * 12];
                for (int e = 0; e < r.nv; e++)
                    for (int j = 0; j < 3; j++) r.v[e][j] = m[j * 3] * q.v[e][0] + m[j * 3 + 1] * q.v[e][1] + m[j * 3 + 2] * q.v[e][2] + m[9 + j];
            }
            P.push_back(r);
        }
    } else P = ride_poly_;
    for (int i : G) {
        if (i < 0 || i >= (int)V.size() || !light_is_lamp(V[(size_t)i].type)) continue;
        RoomLight& l = V[(size_t)i];
        const int w = own ? (*own)[(size_t)i] : -1;
        const bool said = l.ride == 2 && ride_is(w);   // the lamp itself says what it hangs on
        float keep = kKeep, off = kOff;
        if (ride_is(w) && was) {   // where it stood: past the rule's reach by its own word - it goes by that
            const RoomLight& o = (*was)[(size_t)i];
            float d1 = 0.f, d2 = 0.f;
            const int c1 = ride_near(o, ride_poly_, ride_copy_[(size_t)w].gi, d1), c2 = ride_near(o, ride_poly_, -1, d2);
            if (said && (c1 < 0 || d1 > kKeep)) continue;
            if (c1 >= 0) keep = std::max(keep, d1 + kStep);
            if (c1 >= 0 && c2 >= 0) off = std::max(off, d1 - d2 + kStep);
        }
        if (on) memcpy(l.pos, (*shown)[(size_t)i].pos, sizeof l.pos);
        if (l.ride == 1) continue;
        float pts[DC_LAMP_PTS][3];
        const int n = lamp_points(l, pts);
        int c0 = dc_lamp_piece(pts, n, lamp_body(l), P.data(), (int)P.size(), nullptr);
        if (ride_is(w) && (said || !ride_is(c0))) {
            float d1 = 0.f, d2 = 0.f;
            const int c1 = ride_near(l, P, ride_copy_[(size_t)w].gi, d1), c2 = ride_near(l, P, -1, d2);
            if (c1 >= 0 && d1 <= keep && (c2 < 0 || d1 <= d2 + off)) c0 = c1;
        }
        int c = c0;
        const auto sl = slot_of.find(c0);
        if (ride_is(c0) && sl != slot_of.end()) {   // a riding piece: the place it is of
            const RideAt& A = ride_track_[sl->second][(size_t)a];
            if (A.on && A.copy >= 0) {
                c = A.copy;
                for (int q = 0; q < 3; q++) l.pos[q] = std::clamp(l.pos[q] - (A.p[q] - ride_copy_[(size_t)c].at[q]), -32768, 32767);
                if (ride_copy_[(size_t)c].gi != ride_copy_[(size_t)c0].gi)   // (S195) the wall the map has, not the one made anew of it
                    for (int d : ride_copy_[(size_t)c].as)
                        if (ride_copy_[(size_t)d].gi == ride_copy_[(size_t)c0].gi) c = d;
            }
        }
        l.ride = said && ride_is(c) && ride_copy_[(size_t)c].gi == ride_copy_[(size_t)w].gi ? 2 : 0;
        if (ride_is(c)) ride_pin(L, i, c);   // at its place another piece may be as near: the one it was put on
        else if (ride_is(ride_piece(L, l, true))) l.ride = 1;
    }
    ride_own_k_.clear();
}

// the lamps G changed for good: a drag let go, a turn by the keys, a field of the panel left (was, own - the lamps before it and what each hung
// on; shown - as for ride_drop). Moved - on the piece it is let go at; changed in place - on what it hung on (a long lamp turned is far from its
// wall by most of its length). The same lamps of the ring's other sections - each on its section, as this one is on its own; it is off the
// ring now - they are deleted, as they came when it was put on it
void App::ride_done(Loaded& L, const std::vector<int>& G, const std::vector<RoomLight>& was, const std::vector<int>& own, const std::vector<RoomLight>* shown) {
    std::vector<RoomLight>& V = L.ed.lights;
    if (!ride_here(L) || was.size() != V.size() || own.size() != V.size()) return;
    ride_polys(L);
    std::vector<int> all, moved;
    for (int i : G) {
        if (i < 0 || i >= (int)V.size() || V[(size_t)i] == was[(size_t)i]) continue;
        const RoomLight &a = was[(size_t)i], &b = V[(size_t)i];
        if (a.ride != b.ride || (b.ride == 2 && (a.ride_gp != b.ride_gp || memcmp(a.ride_at, b.ride_at, sizeof a.ride_at)))) continue;   // Hangs on: his word
        all.push_back(i);
        if (memcmp(a.pos, b.pos, sizeof a.pos)) moved.push_back(i);
        else ride_pin(L, i, own[(size_t)i]);
    }
    if (all.empty()) return;
    ride_drop(L, moved, shown, &was, &own);
    std::vector<char> del(V.size(), 0);
    int gone = 0;
    for (int i : all) {
        const int w = own[(size_t)i];
        if (!ride_is(w) || ride_copy_[(size_t)w].ring < 2) continue;
        const std::vector<int> M = ride_mates(was, own, i);
        if (M.empty()) continue;
        const int c = std::find(moved.begin(), moved.end(), i) != moved.end() || !light_is_lamp(V[(size_t)i].type) ? ride_piece(L, V[(size_t)i]) : w;
        const bool still = ride_is(c) && ride_twins(ride_copy_[(size_t)c], ride_copy_[(size_t)w]);
        for (int m : M) {
            if (std::find(all.begin(), all.end(), m) != all.end()) continue;   // changed itself
            if (!still) {
                gone += !del[(size_t)m];
                del[(size_t)m] = 1;
                continue;
            }
            const int m0 = own[(size_t)m], m1 = m0 == c ? w : m0;   // put on another section: the lamp of that one takes the section it left
            const RoomLight& o = was[(size_t)m];
            RoomLight r = V[(size_t)i];
            r.name = o.name;
            r.game = o.game;
            memcpy(r.raw, o.raw, sizeof r.raw);
            r.ride = o.ride;
            r.ride_gp = o.ride_gp;
            memcpy(r.ride_at, o.ride_at, sizeof r.ride_at);
            for (int q = 0; q < 3; q++)
                r.pos[q] = std::clamp(o.pos[q] + (V[(size_t)i].pos[q] - ride_copy_[(size_t)c].at[q]) - (was[(size_t)i].pos[q] - ride_copy_[(size_t)w].at[q]) +
                                          ride_copy_[(size_t)m1].at[q] - ride_copy_[(size_t)m0].at[q],
                                      -32768, 32767);
            V[(size_t)m] = r;
            ride_pin(L, m, m1);
        }
    }
    ride_settle(L, all, own);
    if (gone) {
        ride_take(L, del);
        L.ed.msg = strfmt("Taken off the wall: the same lamp on the ring's other sections deleted (%d)", gone);
    }
    ride_own_k_.clear();
}

// the lamps G were set, let go, added: one that has come to hang on a ring (own - what each hung on before, -1 a new one) is put on
// every section of it
void App::ride_settle(Loaded& L, const std::vector<int>& G, const std::vector<int>& own) {
    if (!ride_here(L)) return;
    ride_own_k_.clear();
    ride_bind(L);
    std::vector<int> put;
    int secs = 0;
    for (int i : G) {
        if (i < 0 || i >= (int)ride_own_.size()) continue;
        const int c = ride_own_[(size_t)i], w = i < (int)own.size() ? own[(size_t)i] : -1;
        if (c < 1 || !ride_copy_[(size_t)c].rides || ride_copy_[(size_t)c].ring < 2) continue;
        if (w > 0 && w < (int)ride_copy_.size() && ride_copy_[(size_t)w].gi == ride_copy_[(size_t)c].gi) continue;   // it hung there already
        if (!ride_mates(L.ed.lights, ride_own_, i).empty()) continue;
        put.push_back(i);
        secs = std::max(secs, ride_copy_[(size_t)c].ring);
    }
    if (put.empty()) return;
    std::string why;
    const int n = ride_every(L, put, true, &why);
    if (n > 0) L.ed.msg = strfmt("On every section of the ring: %d, the lamp on each of them%s", secs, why.empty() ? "" : (" - " + why).c_str());
    else if (!why.empty()) say_no(L.ed, "Not put on the ring's other sections: " + why);
}

// the lights added since the last frame (Add, a template, a fit, Duplicate): their places are final now
void App::ride_new(Loaded& L) {
    if (ride_new_.empty()) return;
    const std::vector<RideNew> N = ride_new_;
    ride_new_.clear();
    if (ride_new_f_ != L.c.file) return;
    ride_own_k_.clear();
    ride_bind(L);
    std::vector<int> G, C, all, from(L.ed.lights.size(), -1);   // C - the copies: they keep to what the lamp copied hangs on
    for (const RideNew& q : N) {
        if (q.i < 0 || q.i >= (int)L.ed.lights.size()) continue;
        all.push_back(q.i);
        if (q.shown) G.push_back(q.i);
        else if (q.src >= 0 && q.src < (int)ride_own_.size()) {
            C.push_back(q.i);
            from[(size_t)q.i] = ride_own_[(size_t)q.src];
        }
    }
    const std::vector<RoomLight> now = L.ed.lights;
    if (ride_on(L)) ride_drop(L, G, &now, nullptr, nullptr);
    ride_drop(L, C, nullptr, &now, &from);
    ride_settle(L, all, std::vector<int>(L.ed.lights.size(), -1));
}

void App::ride_panel(Loaded& L, const std::vector<RoomLight>& was, const std::vector<int>& own) {
    const std::vector<RoomLight>& V = L.ed.lights;
    if (ride_pan_f_ != L.c.file || ride_pan_was_.size() != V.size()) ride_pan_g_.clear();
    if (!ride_here(L) || was.size() != V.size() || own.size() != V.size()) return;
    std::vector<int> G;
    for (size_t i = 0; i < V.size(); i++)
        if (V[i] != was[i]) G.push_back((int)i);
    if (!G.empty()) {
        if (ride_pan_g_.empty()) {
            ride_pan_f_ = L.c.file;
            ride_pan_was_ = was;
            ride_pan_own_ = own;
        }
        ride_pan_g_.insert(G.begin(), G.end());
        ride_follow(L, was, ride_pan_own_, G);   // as they hung before the first of these changes
    }
    if (ride_pan_g_.empty()) return;
    ride_pan_at_ = frame_no;
    if (ImGui::IsAnyItemActive()) return;   // the field still held
    ride_done(L, std::vector<int>(ride_pan_g_.begin(), ride_pan_g_.end()), ride_pan_was_, ride_pan_own_, nullptr);
    ride_pan_g_.clear();
}

// ---------------------------------------------------------------- the frame

void App::ride_lamps(Loaded& L) {
    const std::vector<RoomLight>& V = L.ed.lights;
    ride_lamp_.assign(V.size(), RideLamp());
    if (!ride_on(L) || ride_own_.size() != V.size()) return;
    const int end = std::max(0, ride_tl_->end), a = std::clamp((int)std::floor(ride_t_), 0, end), b = std::min(a + 1, end);
    const auto pt = ride_pt_.find(a);
    ride_lamps_of(V, ride_own_, ride_over_, ride_copy_, ride_track_, *ride_state(a), pt != ride_pt_.end() ? pt->second.get() : nullptr, a, b,
                  b > a ? (float)(ride_t_ - std::floor(ride_t_)) : 0.f, ride_lamp_);
}

void App::ride_lamps_of(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<char>& over, const std::vector<RideCopy>& copy,
                        const std::map<int, std::vector<RideAt>>& track, const VmState& s, const RidePainted* paint, int a, int b, float f, std::vector<RideLamp>& out) {
    out.assign(V.size(), RideLamp());
    if (own.size() != V.size()) return;
    const float floor_y = s.act[10].pos[1];
    auto there = [&](int gi) {   // the group is in the room
        for (int k = 0; k < kVmSections; k++)
            if (s.sec[k].alive && s.sec[k].gi == gi) return true;
        return false;
    };
    for (size_t i = 0; i < V.size(); i++) {
        const int c = own[i];
        if (c < 1 || c >= (int)copy.size()) continue;   // it stays
        // 25.12.2026 (S195, the player of ST60F's scene: "the light goes out half way and stays off, though they go on ... The textures
        // change a little ... How do I turn the light back on? I set the light in ST60F. It is one room"): the script takes the walls and
        // the platform away half way down and puts the same ones painted yellow - a lamp of a piece that is not in the room hangs on that
        // piece made anew (it was out)
        int h = c;
        bool in = copy[(size_t)c].gi < 0 || there(copy[(size_t)c].gi);
        for (int d : copy[(size_t)c].as)
            if (!in && there(copy[(size_t)d].gi)) {
                h = d;
                in = true;
            }
        const RideCopy& C = copy[(size_t)h];
        RideLamp& r = out[i];
        r.on = h;
        if (!C.rides) {   // on a piece that stands: out once that one is gone
            r.in = in ? 2 : 0;
            r.lit = in ? 1.f : 0.f;
            continue;
        }
        r.lit = 0.f;   // its piece is not in the room: out
        r.in = 0;
        for (const auto& [k, v] : track) {
            if ((size_t)b >= v.size()) continue;
            const RideAt& A = v[(size_t)a];
            if (!A.on || A.copy != h || A.gi != C.gi) continue;
            const RideAt &B = v[(size_t)b], &Z = v[(size_t)std::max(0, a - 1)];
            int d[3];
            for (int q = 0; q < 3; q++) d[q] = B.on && B.gi == A.gi ? B.lamp[q] - A.lamp[q] : 0;
            if (std::abs(d[0]) + std::abs(d[1]) + std::abs(d[2]) > (int)DC_LAMP_JUMP) {   // put to the other end in the next tick: on as it went
                for (int q = 0; q < 3; q++) d[q] = Z.on && Z.gi == A.gi ? A.lamp[q] - Z.lamp[q] : 0;
                if (std::abs(d[0]) + std::abs(d[1]) + std::abs(d[2]) > (int)DC_LAMP_JUMP) d[0] = d[1] = d[2] = 0;
            }
            for (int q = 0; q < 3; q++) r.d[q] = (float)(A.lamp[q] - C.at[q]) + f * (float)d[q];
            r.lit = (float)A.fade / (float)DC_LAMP_FADE;
            r.in = 2;
            r.lit *= dc_lamp_floor(floor_y, (float)V[i].pos[1], (float)V[i].pos[1] + r.d[1]);
            // a gate: out while it is not drawn - hidden by the script, in a scene by a camera of the room too; another version is painted over all
            // of it. (S207) A light over its piece burns on there
            if (copy[(size_t)c].ring < 2 && !(i < over.size() && over[i])) {
                const VmSection& q = s.sec[k];
                if ((!vm_section_drawn(s, k) && !(q.cam_set && !s.cam.scripted)) || (paint && paint->whole[k])) {
                    r.lit = 0.f;
                    r.in = 1;
                }
            }
            break;
        }
    }
}

// a riding piece carries the light it was baked with while lamps that ride are with it (dc_lampride.h)
int App::ride_carries(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<RideLamp>& at, const std::vector<RideCopy>& copy, const RideCopy& C) {
    if (own.size() != V.size() || at.size() != V.size()) return 1;
    bool gone = false, here = false;   // of the lamps that stood by it when it was baked
    for (size_t i = 0; i < V.size(); i++) {
        const int c = own[i];
        if (!V[i].on || !light_is_lamp(V[i].type) || c < 1 || c >= (int)copy.size() || !copy[(size_t)c].rides) continue;
        if (copy[(size_t)c].gi == C.gi) return 1;
        if (at[i].on > 0 && at[i].in && copy[(size_t)at[i].on].gi == C.gi) return 1;   // (S195) it hangs on this one now: its wall made anew
        bool in = true;
        for (int q = 0; q < 3; q++) in = in && (float)(V[i].pos[q] - C.at[q]) >= C.lo[q] - 150.f && (float)(V[i].pos[q] - C.at[q]) <= C.hi[q] + 150.f;
        if (!in) continue;
        if (at[i].in == 2) return 1;
        (at[i].in ? here : gone) = true;
    }
    return gone && !here ? -1 : 0;
}

std::string App::ride_out(const Loaded& L) const {
    std::string s;
    if (ride_on(L) && ride_lamp_.size() == L.ed.lights.size())
        for (const RideLamp& q : ride_lamp_) s += q.lit < 0.5f ? '1' : '0';
    return s;
}

void App::ride_frame(Loaded& L) {
    if (ride_pick_ < 0) return;
    RoomEdit& E = L.ed;
    if (ride_f_ != L.c.file || sel_.k != K_LIGHTS) {
        ride_leave();
        return;
    }
    if (E.state_view >= 0 || !view_dyn_) {   // a state picked over the view, Dynamic off: that is what is asked now
        ride_back_state_ = E.state_view;
        ride_back_dyn_ = view_dyn_;
        ride_leave();
        return;
    }
    if (ride_list_ && ride_list_f_ == L.c.file && ride_list_->sig != ride_sig_) {   // the script changed: the same ride of it as it is now
        int at = -1;
        for (size_t i = 0; i < ride_list_->v.size(); i++)
            if (ride_list_->v[i].id == ride_id_) at = (int)i;
        const double t = ride_t_;
        const bool play = ride_play_;
        ride_set(L, at);
        if (ride_pick_ < 0) return;
        ride_t_ = std::clamp(t, (double)ride_from_, (double)ride_to_);
        ride_play_ = play;
    }
    if (v3d_.mesh_gen() != view_gen_ || pick_f_ != L.c.file || view_tris_.empty()) return;
    if (lights_back_on_) ride_play_ = false;
    if (ride_play_) {
        ride_t_ += std::min(ImGui::GetIO().DeltaTime, 0.1f) * kTicksS;
        if (ride_t_ >= ride_to_) {
            ride_t_ = ride_to_;
            ride_play_ = false;
        }
    }
    ride_copies(L);
    ride_track(L);
    ride_light(L);
    ride_bind(L);
    if (ride_tri_.size() != view_tris_.size()) return;
    const std::string key = strfmt("%.4f|%s|%s|%s", ride_t_, gb_shown_.c_str(), ride_own_k_.c_str(), ride_lit_k_.empty() ? "" : "l");
    if (key == ride_shown_) return;
    ride_shown_ = key;
    const int end = std::max(0, ride_tl_->end), a = std::clamp((int)std::floor(ride_t_), 0, end), b = std::min(a + 1, end);
    const float f = b > a ? (float)(ride_t_ - std::floor(ride_t_)) : 0.f;
    const std::shared_ptr<const VmState> s = ride_state(a), s1 = ride_state(b), s0 = ride_state(std::max(0, a - 1));
    std::shared_ptr<const RidePainted> paint;
    {
        const auto it = ride_pt_.find(a);
        if (it != ride_pt_.end()) paint = it->second;
        else {
            if (ride_pt_.size() > 400) ride_pt_.clear();
            paint = ride_pt_[a] = std::make_shared<const RidePainted>(ride_painted(L.c, *s, &ride_list_->cams));
        }
    }
    ride_lamps(L);   // the lamps where they are now
    const size_t n = view_tris_.size();
    std::vector<int> of(n, -1), lof(n, -1);
    std::vector<float> ld;
    std::vector<std::pair<int, int>> more;
    const bool map = !gb_mapsig_.empty() && gb_mapmesh_ == gb_mesh_ && gb_poly_.size() == n && ride_ids_.size() == n && gb_light_.TH > 0;
    std::vector<int> poly;
    if (map) poly = ride_ids_;
    const int tot = (int)gb_model_.meta.size(), live = tot + 1 < 256 * gb_light_.TH ? tot + 1 : 0;   // a number of the table with no patch: the lamps live
    const float tau = gb_model_.tau > 1.f ? gb_model_.tau : 48.f;
    ride_xf_.clear();
    ride_at_xf_.assign(ride_copy_.size(), -2);
    ride_at_xf_[0] = -1;
    g_ride_sum.clear();
    for (size_t i = 0; i < n; i++)
        if (ride_tri_[i] > 0) of[i] = -2;   // what no section draws now is not there
    std::map<std::pair<int, int>, int> shift;
    for (int k = 0; k < kVmSections; k++) {
        if (!vm_section_drawn(*s, k)) continue;
        const auto it = ride_of_at_.find(s->sec[k].at);
        if (it == ride_of_at_.end()) continue;
        const int c0 = it->second;
        const RideCopy& C = ride_copy_[(size_t)c0];
        if (C.tris.empty()) continue;
        float M[9], T[3], M0[9], T0[3];
        vm_section_pose(L.c, *s, k, M, T);
        vm_section_pose(L.c, *s, k, M0, T0, true);
        auto next = [&](const VmState& q, float M1[9], float T1[3]) {   // the same section in a tick beside
            if (!vm_section_drawn(q, k) || q.sec[k].at != s->sec[k].at || q.sec[k].made != s->sec[k].made) return false;
            vm_section_pose(L.c, q, k, M1, T1);
            return std::fabs(T1[0] - T[0]) + std::fabs(T1[1] - T[1]) + std::fabs(T1[2] - T[2]) <= DC_LAMP_JUMP;
        };
        if (f > 0.f) {
            float M1[9], T1[3];
            if (next(*s1, M1, T1)) {
                for (int q = 0; q < 9; q++) M[q] += f * (M1[q] - M[q]);
                for (int q = 0; q < 3; q++) T[q] += f * (T1[q] - T[q]);
            } else if (vm_section_drawn(*s1, k) && next(*s0, M1, T1))   // put to the other end in the next tick: on as it went
                for (int q = 0; q < 3; q++) T[q] += f * (T[q] - T1[q]);
        }
        float X[12];   // from where the view has it (at rest) to where it is
        bool same = true, turned = false;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                X[i * 3 + j] = M[i * 3] * M0[j * 3] + M[i * 3 + 1] * M0[j * 3 + 1] + M[i * 3 + 2] * M0[j * 3 + 2];
                turned = turned || std::fabs(X[i * 3 + j] - (i == j ? 1.f : 0.f)) > 0.002f;
            }
        }
        if (!turned)
            for (int q = 0; q < 9; q++) X[q] = q % 4 == 0 ? 1.f : 0.f;
        for (int i = 0; i < 3; i++) {
            X[9 + i] = T[i] - (X[i * 3] * T0[0] + X[i * 3 + 1] * T0[1] + X[i * 3 + 2] * T0[2]);
            same = same && std::fabs(X[9 + i]) < 0.01f;
        }
        same = same && !turned;
        int mi = -1;
        if (!same) {
            mi = (int)(ride_xf_.size() / 12);
            ride_xf_.insert(ride_xf_.end(), X, X + 12);
        }
        const std::vector<uint64_t>& off = paint->off[k];
        const bool again = ride_at_xf_[(size_t)c0] != -2;   // two sections made at one place: the view has their piece once
        if (!again) ride_at_xf_[(size_t)c0] = mi;
        RideGo go;   // the light it has
        if (map && !turned) go = ride_go(E.lights, ride_own_, ride_lamp_, ride_copy_, ride_track_, ride_lit_, c0, k, a);
        go.away = turned || std::fabs(X[9]) > tau || std::fabs(X[10]) > tau || std::fabs(X[11]) > tau;
        for (int t : C.tris) {
            const uint64_t key2 = ride_tri_key(view_tris_[(size_t)t]);
            const bool hide = !off.empty() && std::binary_search(off.begin(), off.end(), key2);
            if (again) {
                if (!hide) more.push_back({t, mi});
            } else of[(size_t)t] = hide ? -2 : mi;
            if (ride_dump() && hide) g_ride_sum[k].add(key2, 0, live, -1, true);
            if (!map || again || hide || poly[(size_t)t] <= 0) continue;
            int j = -1;
            poly[(size_t)t] = ride_take_light(ride_copy_, ride_ids_, gb_light_, c0, key2, poly[(size_t)t], go, live, j);
            if (ride_dump()) g_ride_sum[k].add(key2, poly[(size_t)t], live, j, false);
            if (j < 0) continue;
            const RideCopy& J = ride_copy_[(size_t)j];
            const auto sh = shift.emplace(std::make_pair(c0, j), (int)(ld.size() / 3));
            if (sh.second)
                for (int u = 0; u < 3; u++) ld.push_back((float)(J.at[u] - C.at[u]));
            lof[(size_t)t] = sh.first->second;
        }
    }
    v3d_.set_moves(of, ride_xf_, lof, ld, more);
    // their row for what is lit live
    std::vector<float> row;
    bool off = false;   // a lamp is not at its home place, or not all lit
    if (map && gb_light_.live.size() == 1024u * 4u) {
        row = gb_light_.live;
        off = ride_row(E.lights, ride_lamp_, row);
    }
    // 25.12.2026 (S194, the player: "maybe you simply make the lift a dynamic object? That is, bake no light on the lifts themselves, count
    // them as dynamic objects"): what stands while the walls ride - the platform of a lift with its boxes, its cabin - is lit by the
    // lamps that go past it as she is. Taken out of the bake altogether the cabins of ST40C and ST409 came out three times brighter than
    // he had set them (their own sides no longer kept the light off them), so the map stays: its light there times what the lamps give
    // now over what they give at home (view3d.cpp rlFollow). At home it is the map's light; against trial bakes with the strips part of
    // the way up it is off by 0.02 .. 0.1 where the light left alone was off by 0.04 .. 0.7. DCME_RIDE_FOLLOW=0 - it stays
    std::vector<uint8_t> stands;
    if (ride_follow_on() && off) {
        stands.assign(n, 0);
        for (size_t i = 0; i < n; i++) {
            const int c = ride_tri_[i];
            stands[i] = c >= 0 && !ride_copy_[(size_t)c].rides && of[i] == -1 && poly[i] == ride_ids_[i];
        }
    }
    ride_row_ = row;
    ride_stands_ = stands;
    v3d_.set_move_light(poly, row, stands);
    // a click finds them where they are
    if (ride_base_gen_ == view_gen_ && ride_base_.size() == pick_tris_.size())
        for (size_t i = 0; i < n; i++) {
            const float* p = ride_base_[i].data();
            float* q = pick_tris_[i].a;   // a, e1, e2
            if (of[i] == -1) memcpy(q, p, 9 * sizeof(float));
            else if (of[i] == -2) {
                memset(q, 0, 9 * sizeof(float));
                q[0] = q[1] = q[2] = 1e9f;
            } else {
                const float* m = &ride_xf_[(size_t)of[i] * 12];
                for (int v = 0; v < 3; v++)
                    for (int u = 0; u < 3; u++) q[v * 3 + u] = m[u * 3] * p[v * 3] + m[u * 3 + 1] * p[v * 3 + 1] + m[u * 3 + 2] * p[v * 3 + 2] + (v == 0 ? m[9 + u] : 0.f);
            }
        }
}

void App::RideShift::put() {
    if (on || !a.ride_on(L)) return;
    std::vector<RoomLight>& V = L.ed.lights;
    if (a.ride_lamp_.size() != V.size()) {
        a.ride_bind(L);
        a.ride_lamps(L);
    }
    if (a.ride_lamp_.size() != V.size()) return;
    d.assign(V.size(), {0, 0, 0});
    for (size_t i = 0; i < V.size(); i++)
        for (int q = 0; q < 3; q++) {
            d[i][(size_t)q] = (int)std::lround(a.ride_lamp_[i].d[q]);
            V[i].pos[q] += d[i][(size_t)q];
        }
    on = true;
}

void App::RideShift::off() {
    if (!on) return;
    on = false;
    std::vector<RoomLight>& V = L.ed.lights;
    for (size_t i = 0; i < V.size() && i < d.size(); i++)
        for (int q = 0; q < 3; q++) V[i].pos[q] -= d[i][(size_t)q];
}

// ---------------------------------------------------------------- the bar over the view

// its parts: the list, Play, the floor it goes from, the time, the floor it comes to
namespace {
struct BarLay {
    float list = 0, play = 0, a = 0, b = 0;
    std::string from, to;
};
BarLay bar_lay(const std::vector<std::string>& names, const RoomRide* r) {   // r - the ride shown, null - none
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), pad = 2 * st.FramePadding.x;
    BarLay q;
    q.list = ImGui::CalcTextSize("Ride: none").x;
    for (const std::string& s : names) q.list = std::max(q.list, ImGui::CalcTextSize(s.c_str()).x);
    q.list = std::min(q.list + fh + pad, 330.f);
    q.play = ImGui::CalcTextSize("Pause").x + pad;
    if (!r) return q;
    q.from = !r->from_name.empty() ? r->from_name : "Start";
    q.to = !r->to_name.empty() ? r->to_name : "End";
    q.a = ImGui::CalcTextSize(q.from.c_str()).x + pad;
    q.b = ImGui::CalcTextSize(q.to.c_str()).x + pad;
    return q;
}
constexpr float kSlide = 170.f;   // the time's slider at least
}  // namespace

ImVec2 App::ride_bar_size(Loaded& L, float room) {
    if (sel_.k != K_LIGHTS || !ride_fresh(L)) return ImVec2(0, 0);
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), gap = st.ItemSpacing.x;
    const BarLay q = bar_lay(ride_list_->name, ride_on(L) && ride_pick_ < (int)ride_list_->v.size() ? &ride_list_->v[(size_t)ride_pick_] : nullptr);
    if (!ride_on(L)) return ImVec2(std::min(q.list, room), fh);
    const float one = q.list + q.play + q.a + q.b + 4 * gap;
    if (one + kSlide <= room) return ImVec2(std::min(one + 330.f, room), fh);
    return ImVec2(std::min(std::max(q.list + gap + q.play, q.a + q.b + 2 * gap + 300.f), room), 2 * fh + st.ItemSpacing.y);
}

void App::ride_bar(Loaded& L, ImVec2 p, ImVec2 sz) {
    if (!ride_fresh(L)) return;
    const std::shared_ptr<const RideList> R = ride_list_;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), gap = st.ItemSpacing.x, x = p.x, y = p.y, w = sz.x;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + w + 3, y + sz.y + 2), IM_COL32(20, 22, 26, 190), 4.0f);
    const bool on = ride_on(L) && ride_pick_ < (int)R->v.size(), two = sz.y > fh + 1;
    const BarLay lay = bar_lay(R->name, on ? &R->v[(size_t)ride_pick_] : nullptr);
    const float lw = std::min(lay.list, on ? w - gap - lay.play : w), pw = lay.play;
    int pick = -2;
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(lw);
    if (ImGui::BeginCombo("###ridelist", on ? R->name[(size_t)ride_pick_].c_str() : "Ride: none", ImGuiComboFlags_HeightLargest)) {
        if (ImGui::Selectable("None: the room as it stands", !on)) pick = -1;
        ImGui::Separator();
        for (int i = 0; i < (int)R->v.size(); i++) {
            const RoomRide& q = R->v[(size_t)i];
            if (ImGui::Selectable((R->name[(size_t)i] + strfmt("###ride%d", i)).c_str(), on && i == ride_pick_)) pick = i;
            if (!ImGui::IsItemHovered()) continue;
            std::string t = strfmt("%.1f s%s", std::min(q.to - q.from, kMost) / kTicksS, q.to - q.from > kMost ? " of it (it goes on)" : "");
            const float v = std::sqrt((float)q.way[0] * q.way[0] + (float)q.way[1] * q.way[1] + (float)q.way[2] * q.way[2]) * (float)kTicksS / 1000.f;
            t += strfmt(", up to %.1f m/s", v);
            if (q.in) t += "\nRegina comes in from " + room_word(q.in) + (q.out && q.out != q.in ? ", the script lets her out to " + room_word(q.out) : std::string());
            for (const auto& kv : q.opt.flags)
                if (kv.second) {
                    const std::string nm = flag_name(kv.first);
                    t += strfmt("\nStory flag %d/%d set%s", kv.first / 1000, kv.first % 1000, nm.empty() ? "" : (": " + nm).c_str());
                }
            t += "\nThe script's command " + (q.id.empty() ? std::string("?") : (q.id[0] == 'S' ? "@" + q.id.substr(1) : "#" + q.id.substr(1)));
            ImGui::SetTooltip("%s", t.c_str());
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Where the lift goes, as the game's script runs it: the walls and the lamps on them\n"
                                "go past while the floor stands and its light follows them; the gate of each floor and\n"
                                "the walls of that moment of the story come and go. The lamps can be moved and added\n"
                                "while it is shown");
    if (on) {
        const RoomRide& q = R->v[(size_t)ride_pick_];
        const std::string &a = lay.from, &b = lay.to;
        ImGui::SameLine(0, gap);
        if (ImGui::Button(ride_play_ ? "Pause###rideplay" : "Play###rideplay", ImVec2(pw, 0))) {
            if (!ride_play_ && ride_t_ >= ride_to_) ride_t_ = ride_from_;
            ride_play_ = !ride_play_;
        }
        if (two) ImGui::SetCursorScreenPos(ImVec2(x, y + fh + st.ItemSpacing.y));
        else ImGui::SameLine(0, gap);
        const float aw = lay.a, bw = lay.b;
        if (ImGui::Button((a + "###ridea").c_str(), ImVec2(aw, 0))) {
            ride_t_ = ride_from_;
            ride_play_ = false;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", q.from_name.empty() ? "To its start" : ("The room at " + a + ", before it goes").c_str());
        ImGui::SameLine(0, gap);
        ImGui::SetNextItemWidth(std::max(60.f, x + w - ImGui::GetCursorScreenPos().x - gap - bw));
        float sec = (float)((ride_t_ - ride_from_) / kTicksS);
        const float len = (float)((ride_to_ - ride_from_) / kTicksS);
        if (ImGui::SliderFloat("###ridet", &sec, 0.f, len, strfmt("%%.1f of %.1f s", len).c_str(), ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
            ride_t_ = std::clamp(ride_from_ + sec * kTicksS, (double)ride_from_, (double)ride_to_);
            ride_play_ = false;
        }
        ImGui::SameLine(0, gap);
        if (ImGui::Button((b + "###rideb").c_str(), ImVec2(bw, 0))) {
            ride_t_ = ride_to_;
            ride_play_ = false;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", q.to_name.empty() ? "To its end" : ("The room at " + b + ", once it stands").c_str());
    }
    if (pick != -2 && (pick >= 0 || on)) ride_set(L, pick);
}

// the piece under the mouse in the lamp's Hangs on: its edges where it is now
void App::ride_mark(ImDrawList* dl, float x0, float y0) {
    ride_x0_ = x0;
    ride_y0_ = y0;
    if (ride_hot_ < 0 || ride_hot_ >= (int)ride_copy_.size() || v3d_.mesh_gen() != view_gen_) return;
    int n = 0;
    for (int t : ride_copy_[(size_t)ride_hot_].tris) {
        if ((size_t)t >= pick_tris_.size() || ++n > 1500) break;
        const PickTri& q = pick_tris_[(size_t)t];
        if (q.a[0] > 1e8f) continue;
        ImVec2 p[3];
        bool ok = true;
        for (int k = 0; k < 3 && ok; k++) {
            float v[3], sx, sy;
            for (int u = 0; u < 3; u++) v[u] = q.a[u] + (k == 1 ? q.e1[u] : k == 2 ? q.e2[u] : 0.f);
            ok = v3d_.project(v[0], v[1], v[2], sx, sy);
            p[k] = ImVec2(x0 + sx, y0 + sy);
        }
        if (ok) dl->AddPolyline(p, 3, kRideCol, ImDrawFlags_Closed, 1.5f);
    }
    ride_hot_ = -1;
}

// ---------------------------------------------------------------- the lamp's panel

void App::ride_lamp_ui(Loaded& L, const std::vector<int>& G) {
    std::vector<RoomLight>& V = L.ed.lights;
    if (G.empty() || !ride_here(L)) return;
    for (int i : G)
        if (i < 0 || i >= (int)V.size() || !light_is_lamp(V[(size_t)i].type)) return;
    if (!lights_back_on_) ride_bind(L);
    if (ride_own_.size() != V.size() || ride_copy_.empty()) return;
    const bool can = lights_named(L);   // as a name: kept with lights of his own
    auto rides = [&](int c) { return c > 0 && c < (int)ride_copy_.size() && ride_copy_[(size_t)c].rides; };
    auto word = [&](int i) -> std::string {
        const RoomLight& l = V[(size_t)i];
        const int c = ride_own_[(size_t)i];
        const std::string nm = rides(c) ? ride_copy_name(ride_copy_[(size_t)c]) : std::string("stays");
        return l.ride == 1 ? std::string("Stays") : l.ride == 2 ? (rides(c) ? nm : strfmt("%06X, not here", l.ride_gp)) : "Auto: " + nm;
    };
    std::string cur = word(G[0]);
    for (int i : G)
        if (word(i) != cur) {
            cur = "mixed";
            break;
        }
    ImGui::BeginDisabled(!can);
    int pick = -2;
    if (ImGui::BeginCombo("Hangs on", cur.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable("Auto", V[(size_t)G[0]].ride == 0)) pick = 0;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The riding piece it stands nearest to (within 1 m, in the open within 3 m); none - it stays");
        if (ImGui::Selectable("Stays", V[(size_t)G[0]].ride == 1)) pick = -1;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("It stands where it is while the walls go past");
        ImGui::Separator();
        for (int c = 1; c < (int)ride_copy_.size(); c++) {
            const RideCopy& C = ride_copy_[(size_t)c];
            if (!C.rides || C.late || C.tris.empty()) continue;
            if (ImGui::Selectable((ride_copy_name(C) + strfmt("###ridec%d", c)).c_str(), V[(size_t)G[0]].ride == 2 && ride_own_[(size_t)G[0]] == c)) pick = c;
            if (ImGui::IsItemHovered()) {
                ride_hot_ = c;
                ImGui::SetTooltip("%s", C.ring > 1 ? strfmt("One of the %d sections of a ring that runs past", C.ring).c_str() : "One piece: a gate, a wall of its own");
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (rides(ride_own_[(size_t)G[0]])) ride_hot_ = ride_own_[(size_t)G[0]];
        ImGui::SetTooltip("%s", can ? "The piece of the room it goes with when the lift or the tunnel runs (the list at the bottom of the view shows it).\n"
                                      "In the game too; the light map does not go by it.\n"
                                      "Picked here and over 1 m away from it: it burns on while the script hides that piece"
                                    : "The game's own lights as they are: change or add a light of the room first");
    }
    if (pick != -2) {
        for (int i : G) {
            RoomLight& l = V[(size_t)i];
            l.ride = pick == 0 ? 0 : pick < 0 ? 1 : 2;
            l.ride_gp = pick > 0 ? ride_copy_[(size_t)pick].gp : 0;
            for (int q = 0; q < 3; q++) l.ride_at[q] = pick > 0 ? ride_copy_[(size_t)pick].at[q] : 0;
        }
        L.ed.hist_next = "What a light hangs on";
        ride_own_k_.clear();
        ride_bind(L);
    }
    // on every section of the ring
    int ring = 0, full = 0, secs = 0;
    for (int i : G) {
        const int c = ride_own_[(size_t)i];
        if (!rides(c) || ride_copy_[(size_t)c].ring < 2) continue;
        ring++;
        secs = std::max(secs, ride_copy_[(size_t)c].ring);
        full += (int)ride_mates(V, ride_own_, i).size() + 1 >= ride_copy_[(size_t)c].ring;
    }
    if (!ring) return;
    bool all = full == ring;
    if (checkbox(strfmt("On every section (%d)###rideall", secs).c_str(), &all)) {
        std::string why;
        const int n = ride_every(L, G, all, &why);
        if (all) {
            L.ed.hist_next = "Lights on every section";
            if (!why.empty()) say_no(L.ed, strfmt("%d added; ", n) + why);
        } else {
            L.ed.hist_next = "Lights on one section";
            L.ed.msg = strfmt("%d light%s on the other sections deleted", n, n == 1 ? "" : "s");
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "The wall it hangs on is one of the equal sections of a ring that runs past.\n"
                                "On: the same lamp on each of them; what is changed of one is changed of all, deleted - all of them.\n"
                                "Off: this one alone, those on the other sections are deleted");
}

// ---------------------------------------------------------------- the lamps over a scene (the timelines)

bool App::scene_lamps() const {
    const json& u = set_.ui;
    return u.is_object() && u.contains("timeline") && u["timeline"].is_object() && u["timeline"].value("lamps", 0) != 0;
}

void App::scene_lamps_put(bool on) {
    json& u = set_.ui;
    if (!u.is_object()) u = json::object();
    if (!u.contains("timeline") || !u["timeline"].is_object()) u["timeline"] = json::object();
    if (on) u["timeline"]["lamps"] = 1;
    else u["timeline"].erase("lamps");
    if (u["timeline"].empty()) u.erase("timeline");
    save_settings();
}

void App::scene_lamps_box(const char* id) {
    bool on = scene_lamps();
    if (checkbox((std::string("Lamps") + id).c_str(), &on)) scene_lamps_put(on);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "The room's light sources at the tick in both views: their shapes and marks.\n"
                                "On the walls of a lift or of a tunnel they ride along; an empty mark - it is out");
}

// the copies and the polygons of the room as the script puts them, all states: for a page whose view holds something else
void App::ride_room(Loaded& L, RideSet& R) {
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    const RideList* Q = ride_list_ && ride_list_f_ == L.c.file ? ride_list_.get() : nullptr;   // (S195) null - nothing rides here, or it is still looked for
    const std::string k = strfmt("%p|%d|", (const void*)L.c.file, (int)E.pieces.size()) + (Q ? Q->sig : strfmt("%zx", std::hash<std::string>{}(E.script)));
    auto lit = [&]() {   // (S197) which of its polygons glow - by the emissive areas as they are now
        const std::string g = glow_sig(E.look);
        if (g == R.glow_k) return;
        R.glow_k = g;
        R.own_k.clear();
        const std::vector<BakeGroup> G = bake_groups(L.c);
        for (size_t i = 0; i < R.poly.size(); i++) R.poly[i].glow = glow_rule() && glows(E.look, G, R.T[(size_t)R.poly_tri[i]]) ? 1 : 0;
    };
    if (k == R.key) {
        lit();
        return;
    }
    R = RideSet();
    R.key = k;
    std::vector<int> lead, src;
    std::map<int, int> zero;
    ride_lay(E.pieces, Q, R.copy, lead, zero, R.of_at);
    const int np = (int)E.pieces.size();
    std::set<int> late;   // as pick_fill: what the room's first state does not show
    if (states_fresh(L) > 1) {
        const std::set<int64_t>& first = E.states.list[0].shown;
        std::vector<char> seen((size_t)np, 0);
        for (int s = 0; s < np; s++) {
            const json& p = E.pieces[(size_t)s];
            const int ld = p.value("lead", s);
            if (ld >= 0 && ld < np && first.count(p.value("at", (int64_t)-1))) seen[(size_t)ld] = 1;
        }
        for (int s = 0; s < np; s++)
            if (!seen[(size_t)s] && lead[(size_t)s] > 0) late.insert(lead[(size_t)s]);
    }
    const std::map<int, uint32_t> body = late_body_groups(L);
    R.T = room_tris_placed(L.c, E.pieces, &src, nullptr, nullptr, true);
    const std::vector<MTri>& T = R.T;
    std::vector<std::array<float, 9>>& tri = R.tri;
    tri.resize(T.size());
    for (size_t i = 0; i < T.size() && i < src.size(); i++) {
        const MTri& t = T[i];
        for (int u = 0; u < 3; u++) {
            const float p[3][3] = {{(float)t.v[0].x, (float)t.v[0].y, (float)t.v[0].z}, {(float)t.v[1].x, (float)t.v[1].y, (float)t.v[1].z}, {(float)t.v[2].x, (float)t.v[2].y, (float)t.v[2].z}};
            tri[i][(size_t)u] = p[0][u];
            tri[i][(size_t)u + 3] = p[1][u] - p[0][u];
            tri[i][(size_t)u + 6] = p[2][u] - p[0][u];
        }
        int c = 0;
        if (src[i] >= 0) c = src[i] < np ? lead[(size_t)E.pieces[(size_t)src[i]].value("lead", src[i])] : -1;
        else {
            const auto z = zero.find((int)t.group);
            if (z != zero.end()) c = z->second;
            if (body.count((int)t.group)) late.insert(c);
        }
        if (c >= 0) {
            R.copy[(size_t)c].tris.push_back((int)i);
            R.copy[(size_t)c].by.emplace(ride_tri_key(t), (int)i);
        }
    }
    late.erase(0);
    for (int c : late) R.copy[(size_t)c].late = true;
    ride_count(R.copy, tri, R.vers);
    for (size_t c = 0; c < R.copy.size(); c++) {
        const RideCopy& C = R.copy[c];
        if (C.late) continue;
        for (int i : C.tris) {
            DcLampPoly q;
            memset(&q, 0, sizeof q);
            const float* b = tri[(size_t)i].data();
            for (int e = 0; e < 3; e++)
                for (int u = 0; u < 3; u++) q.v[e][u] = b[u] + (e ? b[e * 3 + u] : 0.f);
            memcpy(q.v[3], q.v[2], sizeof q.v[3]);
            q.nv = 3;
            q.piece = (int)c;
            q.rides = C.rides ? 1 : 0;
            q.copies = C.rides ? C.copies : 1;
            R.poly.push_back(q);
            R.poly_tri.push_back(i);
        }
    }
    lit();
}

const std::vector<App::RideLamp>* App::scene_lamps_now(Loaded& L) { return scene_lamps() ? scene_lamps_at(L) : nullptr; }

const std::vector<App::RideLamp>* App::scene_lamps_at(Loaded& L) {
    if (!L.c.is_room) return nullptr;
    const bool script = stl_actors_on(L);
    if (!script && !(sel_.k == K_DISPLAY && scr_on_ && scr_.f == L.c.file)) return nullptr;
    const std::shared_ptr<const RoomTimeline>& tl = script ? stl_.tl : scr_.tl;
    const VmState* st = script ? stl_state() : scr_state(scr_tick_);
    if (!tl || !st) return nullptr;
    ensure_edit(L);
    RideSet& R = ride_scn_;
    const std::vector<RoomLight>& V = L.ed.lights;
    if (!ride_fresh(L)) {   // nothing rides here (or it is still looked for): each at its place
        if (R.lamp.size() != V.size() || !R.now_k.empty()) R.lamp.assign(V.size(), RideLamp());
        R.now_k.clear();
        R.paint = RidePainted();
        return &R.lamp;
    }
    ride_room(L, R);
    std::string k = R.key + "|";
    for (const RoomLight& l : V)
        k += strfmt("%d %d %d %d %d %d %.1f %.1f %d %X %d %d %d;", l.type, l.pos[0], l.pos[1], l.pos[2], l.shape, l.length, l.yaw, l.pitch, l.ride, l.ride_gp,
                    l.ride_at[0], l.ride_at[1], l.ride_at[2]);
    if (k != R.own_k) {
        R.own_k = k;
        R.now_k.clear();
        R.own.resize(V.size());
        R.over.resize(V.size());
        for (size_t i = 0; i < V.size(); i++) {
            R.own[i] = ride_piece_of(V[i], false, R.copy, R.poly);
            R.over[i] = ride_over_of(V[i], R.own[i], R.poly);
        }
    }
    k = strfmt("%p|", (const void*)tl.get()) + R.key;
    if (k != R.track_k) {
        R.track_k = k;
        R.now_k.clear();
        ride_track_of(L.c, ride_list_->cams, *tl, tl->end, R.copy, R.vers, R.of_at, R.track);
    }
    const int a = std::clamp(st->tick, 0, std::max(0, tl->end));
    k = strfmt("%d", a);
    if (k != R.now_k) {
        R.now_k = k;
        R.paint = ride_painted(L.c, *st, &ride_list_->cams);
        ride_lamps_of(V, R.own, R.over, R.copy, R.track, *st, &R.paint, a, a, 0.f, R.lamp);
    }
    const char* const dump = ride_dump();   // checks: the lamps of the scene as they are now, and the light of its pieces
    if (dump && frame_no % 10 == 0) {
        std::string o = strfmt("%s: the scene at tick %d\nlamps\n", L.c.file->stem.c_str(), a);
        for (size_t i = 0; i < V.size(); i++) {
            const int c = R.own[i];
            o += strfmt("  %d %s at %d %d %d: %s%s; now %+.0f %+.0f %+.0f, lit %.2f\n", (int)i, lights_title(L, (int)i).c_str(), V[i].pos[0], V[i].pos[1], V[i].pos[2],
                        c < 0 ? "hangs on nothing" : c == 0 ? "the room" : ride_copy_name(R.copy[(size_t)c]).c_str(), c > 0 && R.copy[(size_t)c].rides ? ", rides" : "", R.lamp[i].d[0],
                        R.lamp[i].d[1], R.lamp[i].d[2], R.lamp[i].lit);
        }
        for (const auto& kv : g_scene_sum) o += strfmt("light of k%d: ", kv.first) + kv.second.text() + "\n";
        if (g_scene_ms[0] > 0) o += strfmt("the light made %.0f times, %.2f ms each, %.2f ms at most\n", g_scene_ms[0], g_scene_ms[1] / g_scene_ms[0], g_scene_ms[2]);
        write_text(u8path(dump), o);
    }
    return &R.lamp;
}

// 25.12.2026 (S195): the scene's mesh (disp_mesh_, made at every tick) lit by the room's light map: each triangle its polygon of the map, taken
// where it was baked, as a ride of the Light sources page (ride_frame) - the riding walls carry their light, what stands goes after the
// lamps, what moved and what the map has no place for is lit by the lamps live (of two versions of a wall at one place that mesh has the
// one seen: ui_rooms.cpp, scr_painted)
bool App::scene_light(Loaded& L, View3D& v, int w) {
    const int vm = light_view();
    if (!lights_lit_ || (vm != 0 && vm != 6 && vm != 7) || !scr_on_ || !scr_.tl || scr_.f != L.c.file || !L.c.is_room) return false;
    const size_t n = disp_mesh_.size();
    if (!n || disp_mesh_src_.size() != n || (w == 0 && v.mesh_gen() != disp_view_gen_)) return false;
    ensure_edit(L);
    if (!scene_map(L)) return false;
    const VmState* sp = scr_state(scr_tick_);
    const std::vector<RideLamp>* lp = scene_lamps_at(L);
    if (!sp || !lp) return false;
    const VmState& s = *sp;
    RideSet& R = ride_scn_;
    ride_room(L, R);   // (a room with no rides: none was made yet)
    if (R.lamp.size() != L.ed.lights.size()) lp = scene_lamps_at(L);
    if (R.map_k != scm_.key) {   // each triangle's polygon of this map: by its record and its corners
        R.map_k = scm_.key;
        std::map<uint32_t, std::vector<int>> by;
        for (size_t p = 0; p < scm_.rec.size() && (p + 1) * 12 <= scm_.v12.size(); p++)
            if (scm_.rec[p]) by[scm_.rec[p]].push_back((int)p + 1);
        const std::vector<BakeGroup> sky = sky_groups(L.c);
        R.id.assign(R.T.size(), 0);
        relight_marks(R.T, room_vram(L), two_sided_room_code(L.c.file->stem), R.flag);
        for (size_t i = 0; i < R.T.size(); i++) {
            const MTri& t = R.T[i];
            if (t.group == 0xFFFF) continue;
            PolyKey pk;
            if (!sky.empty() && poly_of(sky, t, pk)) {
                R.flag[i] |= RL_SKY;
                continue;
            }
            const auto it = by.find(0x100000u + t.rec);
            if (it == by.end()) continue;
            float best = 60.f;   // the marks' moves are in the baked corners
            for (int p : it->second) {
                const float* c = &scm_.v12[(size_t)(p - 1) * 12u];
                float far_ = 0.f;
                for (int e = 0; e < 3; e++) {
                    float d = 1e9f;
                    for (int q = 0; q < 4; q++)
                        d = std::min(d, std::fabs(c[q * 3] - (float)t.v[e].x) + std::fabs(c[q * 3 + 1] - (float)t.v[e].y) + std::fabs(c[q * 3 + 2] - (float)t.v[e].z));
                    far_ = std::max(far_, d);
                }
                if (far_ < best) {
                    best = far_;
                    R.id[i] = p;
                }
            }
        }
        ride_lend(R.copy, R.tri, scm_.g, R.id);
        ride_light_of(R.copy, R.id, scm_.g, R.lit);
        scl_.key.clear();
    }
    const std::string key = strfmt("%u|%d|", disp_view_gen_, s.tick) + scm_.key + "|" + R.key + "|" + R.own_k + R.now_k;
    const auto t0 = std::chrono::steady_clock::now();
    if (scl_.key != key) {
        scl_.key = key;
        g_scene_sum.clear();
        const std::vector<RoomLight>& V = L.ed.lights;
        const int tot = (int)scm_.rec.size(), live = tot + 1 < 256 * scm_.g.TH ? tot + 1 : 0;
        const float tau = scm_.tau > 1.f ? scm_.tau : 48.f;
        scl_.row = scm_.g.live;
        const bool off = ride_row(V, *lp, scl_.row) && ride_follow_on();
        scl_.poly.assign(n, 0);
        scl_.lof.assign(n, -1);
        scl_.flag.assign(n, 0);
        scl_.stands.assign(off ? n : 0, 0);
        scl_.ld.clear();
        struct Sec {
            int c0 = -1;
            bool made = false;
            float X[3] = {0, 0, 0};   // from where its CREATE put it
            RideGo go;
        };
        std::vector<Sec> S((size_t)kVmSections);
        auto sec = [&](int k) -> const Sec& {
            Sec& q = S[(size_t)k];
            if (q.made) return q;
            q.made = true;
            const auto it = R.of_at.find(s.sec[k].at);
            bool lost = it == R.of_at.end();   // made where no command of the room's list puts it
            if (!lost) q.c0 = it->second;
            for (size_t c = 1; lost && q.c0 < 0 && c < R.copy.size(); c++)
                if (R.copy[c].gi == s.sec[k].gi && !R.copy[c].tris.empty()) q.c0 = (int)c;
            if (q.c0 < 0) return q;
            float M[9], T[3], M0[9], T0[3];
            vm_section_pose(L.c, s, k, M, T);
            vm_section_pose(L.c, s, k, M0, T0, true);
            bool turned = false;
            for (int i = 0; i < 9; i++) turned = turned || std::fabs(M[i] - M0[i]) > 0.002f;
            if (!turned && !lost) q.go = ride_go(V, R.own, *lp, R.copy, R.track, R.lit, q.c0, k, s.tick);
            for (int i = 0; i < 3; i++) q.X[i] = turned || lost ? 0.f : T[i] - T0[i];
            q.go.away = turned || lost || std::fabs(q.X[0]) > tau || std::fabs(q.X[1]) > tau || std::fabs(q.X[2]) > tau;
            return q;
        };
        std::map<std::pair<int, int>, int> shift;   // a slot, the copy its light is of
        for (size_t m = 0; m < n; m++) {
            const int i = disp_mesh_src_[m];
            if (i < 0 || i >= (int)disp_all_.size() || disp_all_[(size_t)i].group == 0xFFFF) continue;   // a piece with triangles of its own: as painted
            if (m < disp_mesh_cat_.size() && disp_mesh_cat_[m]) continue;   // not drawn by the game: found here only
            const int k = i < (int)scr_src_.size() ? scr_src_[(size_t)i] : -1;
            const Sec* q = k >= 0 && k < kVmSections ? &sec(k) : nullptr;
            const int c0 = q ? q->c0 : 0;
            if (c0 < 0) continue;
            const RideCopy& C = R.copy[(size_t)c0];
            const uint64_t tk = ride_tri_key(disp_all_[(size_t)i]);
            const auto f = C.by.find(tk);
            if (f == C.by.end()) continue;
            const int own = R.id[(size_t)f->second];
            scl_.flag[m] = R.flag[(size_t)f->second];
            if (own <= 0) continue;
            int from = -1;
            scl_.poly[m] = q ? ride_take_light(R.copy, R.id, scm_.g, c0, tk, own, q->go, live, from) : own;
            if (ride_dump() && q) g_scene_sum[k].add(tk, scl_.poly[m], live, from, false);
            const bool still = !q || (q->X[0] == 0.f && q->X[1] == 0.f && q->X[2] == 0.f && !q->go.away);
            if (off) scl_.stands[m] = !C.rides && still && scl_.poly[m] == own;
            if (!q || (from < 0 && still)) continue;
            const auto sh = shift.emplace(std::make_pair(k, from), (int)(scl_.ld.size() / 3));
            if (sh.second)
                for (int u = 0; u < 3; u++) scl_.ld.push_back((from < 0 ? 0.f : (float)(R.copy[(size_t)from].at[u] - C.at[u])) - q->X[u]);
            scl_.lof[m] = sh.first->second;
        }
    }
    const std::string at = strfmt("%u|", v.mesh_gen()) + key, up = "scene|" + scm_.key;
    std::string& has = w ? scl_up_[1] : gb_shown_;   // the studio's view is the pages' too (lights_game)
    if (has != up) {
        scm_.g.poly = scl_.poly;
        scm_.g.flag = scl_.flag;
        v.set_game_light(scm_.g);
        has = up;
        scl_at_[w].clear();
    } else if (scl_at_[w] != at) v.set_game_marks(scl_.poly, scl_.flag);
    if (scl_at_[w] != at) {
        scl_at_[w] = at;
        v.set_moves(std::vector<int>(n, -1), {}, scl_.lof, scl_.ld);   // nothing moved: where each was baked
        v.set_move_light(scl_.poly, scl_.row, scl_.stands);
    }
    lights_emissive(L, v, scm_.look, disp_mesh_, true, disp_view_gen_);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms > 0.05) {
        g_scene_ms[0]++;
        g_scene_ms[1] += ms;
        g_scene_ms[2] = std::max(g_scene_ms[2], ms);
    }
    v.game_on = true;
    v.game_unlit = false;
    v.game_paint = vm == 6;
    v.game_lmonly = vm == 7;
    gb_status_ = strfmt("the room's light map, %d polygons lit, the lamps where they are at the tick", v.game_relit()) + (scm_.quick ? " (the live light: not baked yet)" : "");
    return true;
}

void App::scene_lamps_lines(Loaded* L, View3D& v) {
    std::vector<float> l;
    if (L)
        if (const std::vector<RideLamp>* at = scene_lamps_now(*L)) lights_at_lines(*L, *at, l);
    v.set_lines2(l);
}

void App::scene_lamps_bulbs(Loaded& L, const View3D& v, float x0, float y0, float w, float h) {
    if (const std::vector<RideLamp>* at = scene_lamps_now(L)) lights_bulbs(L, x0, y0, w, h, false, &v, at);
}

// ---------------------------------------------------------------- checks

namespace {
// the shader's rlFollow by the lamps' row (relight_live_row's, ride_frame's shifts in it): what the light baked at P is times now
float follow_lamp(const float* t, const float P[3], const float N[3], const float sh[3]) {   // t - the lamp's 8 texels
    const bool cap = t[27] > 0.5f;
    float toL[3], a[3], b[3], ca = 0.f, cb = 0.f;
    for (int q = 0; q < 3; q++) toL[q] = t[q] + sh[q] - P[q];
    if (cap) {
        float ab2 = 0.f, aab = 0.f;
        for (int q = 0; q < 3; q++) {
            a[q] = toL[q] - t[24 + q] * t[27];
            b[q] = toL[q] + t[24 + q] * t[27];
            ab2 += (b[q] - a[q]) * (b[q] - a[q]);
            aab += a[q] * (b[q] - a[q]);
            ca += a[q] * a[q];
            cb += b[q] * b[q];
        }
        const float k = std::clamp(-aab / std::max(ab2, 1e-6f), 0.f, 1.f);
        for (int q = 0; q < 3; q++) toL[q] = a[q] + (b[q] - a[q]) * k;
    }
    const float d2 = toL[0] * toL[0] + toL[1] * toL[1] + toL[2] * toL[2];
    if (d2 >= t[3] * t[3]) return 0.f;
    const float dd = std::sqrt(d2);
    float L[3], s2 = 0.f, att = 1.f - dd / t[3];
    for (int q = 0; q < 3; q++) L[q] = dd > 1e-3f ? toL[q] / dd : N[q];
    if (cap) {
        float m[3], lm = 0.f;
        for (int q = 0; q < 3; q++) {
            m[q] = 0.5f * (a[q] / std::sqrt(ca) + b[q] / std::sqrt(cb));
            lm += m[q] * m[q];
        }
        lm = std::sqrt(lm);
        if (lm > 1e-4f)
            for (int q = 0; q < 3; q++) L[q] = m[q] / lm;
        s2 = std::clamp(1.f - lm * lm, 0.f, 1.f);
    }
    if ((int)(t[7] + 0.5f) == 2) {   // a spot: its beam, the nearest point of its face
        const float r[3] = {-toL[0], -toL[1], -toL[2]};
        auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
        const float z = dot(r, t + 8), x = dot(r, t + 12), y = dot(r, t + 16);
        if (z <= 0.f) return 0.f;
        const bool rect = t[22] > 0.5f;
        float io[2], oo[2];
        for (int i = 0; i < 2; i++) {
            const float an = rect && i == 1 ? t[15] : t[11], ar = rect && i == 1 ? t[21] : t[20], g = 0.017453293f;
            const float A = std::clamp(an, 1.f, 89.f), sf = std::clamp(t[19], 0.f, A), h = std::max(ar, 0.f) * 0.5f;
            oo[i] = h + z * std::tan(A * g);
            io[i] = h + z * std::tan((A - sf) * g);
        }
        auto edge = [](float v, float i, float o) {
            if (o <= i + 1e-3f) return v <= o ? 1.f : 0.f;
            const float k = std::clamp((o - v) / (o - i), 0.f, 1.f);
            return k * k * (3.f - 2.f * k);
        };
        att *= rect ? edge(std::fabs(x), io[0], oo[0]) * edge(std::fabs(y), io[1], oo[1]) : edge(std::sqrt(x * x + y * y), io[0], oo[0]);
        if (t[20] > 0.f) {
            float qx = x, qy = y;
            const float hx = t[20] * 0.5f, hy = (rect ? t[21] : t[20]) * 0.5f;
            if (rect) {
                qx = std::clamp(qx, -hx, hx);
                qy = std::clamp(qy, -hy, hy);
            } else if (std::sqrt(qx * qx + qy * qy) > hx) {
                const float k = hx / std::sqrt(qx * qx + qy * qy);
                qx *= k;
                qy *= k;
            }
            float to[3], lq = 0.f;
            for (int q = 0; q < 3; q++) {
                to[q] = toL[q] + t[12 + q] * qx + t[16 + q] * qy;
                lq += to[q] * to[q];
            }
            lq = std::sqrt(lq);
            if (lq > 1e-3f)
                for (int q = 0; q < 3; q++) L[q] = to[q] / lq;
        }
    }
    float ndl = N[0] * L[0] + N[1] * L[1] + N[2] * L[2];
    if (cap) {
        const float sa = std::sqrt(s2);
        ndl = ndl >= sa ? ndl : ndl <= -sa ? ndl + sa : (sa + ndl) * (sa + ndl) / (4.f * std::max(sa, 1e-4f));
    }
    return att > 0.f && ndl > 0.f ? att * ndl : 0.f;
}
void follow_at(const std::vector<float>& row, const float P[3], const float N[3], float out[3]) {   // no directional light (the rooms with rides have none on)
    const float zero[3] = {0, 0, 0};
    float S[3], W[3] = {0, 0, 0}, H[3] = {0, 0, 0};
    for (int q = 0; q < 3; q++) S[q] = row[(size_t)q] + 0.01f;
    const int nb = std::clamp((int)std::lround(row[3]), 0, 64);
    for (int b = 0; b < nb; b++) {
        const float* t = &row[(size_t)(8 + b * 8) * 4];
        const float n = follow_lamp(t, P, N, zero);
        const bool still = t[28] == 0.f && t[29] == 0.f && t[30] == 0.f && t[31] == 0.f;
        const float h = still ? 0.f : follow_lamp(t, P, N, t + 28);
        for (int q = 0; q < 3; q++) {
            if (still) S[q] += t[4 + q] * n;
            else {
                W[q] += t[4 + q] * n * (1.f - t[31]);
                H[q] += t[4 + q] * h;
            }
        }
    }
    for (int q = 0; q < 3; q++) out[q] = std::min((S[q] + W[q]) / (S[q] + H[q]), 2.f);
}
}  // namespace

// DCME_RIDE_DUMP=<file>: the rides, the pieces, what each lamp hangs on, and at the ticks of the ride shown (DCME_PROBE_RIDE) where the
// pieces and the lamps are; DCME_PROBE_RIDE="N@tick" (from 1): that ride shown at that tick, "N@play" - playing
void App::ride_probe(Loaded& L) {
    static const char* const want = std::getenv("DCME_PROBE_RIDE");
    static const char* const dump = std::getenv("DCME_RIDE_DUMP");
    static int done = 0;
    if ((!want && !dump) || !ride_fresh(L)) return;
    if (gb_poly_.size() != view_tris_.size() || v3d_.mesh_gen() != view_gen_) return;
    if (done == 0) {
        done = 1;
        if (want) {
            const int n = atoi(want);
            const char* at = strchr(want, '@');
            ride_set(L, n - 1);
            if (at && strcmp(at + 1, "play") != 0) {
                ride_play_ = false;
                ride_t_ = std::clamp(atof(at + 1), 0.0, (double)ride_to_);
            }
        }
        return;
    }
    if (!dump || (ride_on(L) && ride_shown_.empty()) || frame_no % 10) return;   // the state as it is now, over and over
    ride_bind(L);
    std::string o = strfmt("%s: %d rides, %d runs, %.0f ms\n", L.c.file->stem.c_str(), (int)ride_list_->v.size(), ride_list_->runs, ride_list_->ms);
    for (size_t i = 0; i < ride_list_->v.size(); i++) {
        const RoomRide& q = ride_list_->v[i];
        o += strfmt("  %d. %s [%s] %d..%d", (int)i + 1, ride_list_->name[i].c_str(), q.id.c_str(), q.from, q.to);
        for (const auto& kv : q.opt.flags) o += strfmt("; %d/%d %s (%s)", kv.first / 1000, kv.first % 1000, kv.second ? "set" : "clear", flag_name(kv.first).c_str());
        o += "\n";
    }
    o += strfmt("pieces: %d, polygons of the map %d\n", (int)ride_copy_.size() - 1, (int)ride_poly_.size());
    for (size_t c = 1; c < ride_copy_.size(); c++) {
        const RideCopy& C = ride_copy_[c];
        int np = 0;
        for (const DcLampPoly& q : ride_poly_) np += q.piece == (int)c;
        o += strfmt("  c%d %s gi %d, %d place(s), a ring of %d, %d triangles, %d in the map%s%s%s\n", (int)c, ride_copy_name(C).c_str(), C.gi, C.copies, C.ring, (int)C.tris.size(), np,
                    C.rides ? ", rides" : "", C.late ? ", late" : "", C.turned ? ", turned" : "");
        o.pop_back();
        o += strfmt("; box %.0f..%.0f, %.0f..%.0f, %.0f..%.0f\n", C.lo[0], C.hi[0], C.lo[1], C.hi[1], C.lo[2], C.hi[2]);
    }
    for (const auto& kv : ride_vers_)
        for (int g : kv.second) o += strfmt("group %d is a version of the ring's section %d\n", g, kv.first);
    for (size_t c = 1; c < ride_copy_.size(); c++)
        for (int d : ride_copy_[c].as)
            if (d > (int)c) o += strfmt("made anew at one place: c%d %06X, c%d %06X\n", (int)c, ride_copy_[c].gp, d, ride_copy_[(size_t)d].gp);
    o += "lamps\n";
    const std::vector<RoomLight>& V = L.ed.lights;
    for (size_t i = 0; i < V.size(); i++) {
        const int c = i < ride_own_.size() ? ride_own_[i] : -1;
        std::string mt;
        for (int m : ride_mates(V, ride_own_, (int)i)) mt += strfmt(" %d", m);
        o += strfmt("  %d %s at %d %d %d: %s%s%s", (int)i, lights_title(L, (int)i).c_str(), V[i].pos[0], V[i].pos[1], V[i].pos[2],
                    c < 0 ? "hangs on nothing" : c == 0 ? "the room" : ride_copy_name(ride_copy_[(size_t)c]).c_str(), c > 0 && ride_copy_[(size_t)c].rides ? ", rides" : "",
                    mt.empty() ? "" : (", the same on the other sections:" + mt).c_str());
        if (light_is_lamp(V[i].type)) {   // how far its nearest pieces are (its middle point)
            float pts[DC_LAMP_PTS][3];
            const int n = lamp_points(V[i], pts);
            std::map<int, float> awy;
            for (const DcLampPoly& q : ride_poly_) {
                const float d = dc_lamp_poly_d(pts[n / 2], &q, DC_LAMP_REACH);
                if (d < 1e8f && (!awy.count(q.piece) || d < awy[q.piece])) awy[q.piece] = d;
            }
            for (const auto& kv : awy) o += strfmt("; c%d%s %.0f", kv.first, kv.first && ride_copy_[(size_t)kv.first].rides ? "r" : "", kv.second);
        }
        {
            const bool mv = ride_on(L) && i < ride_lamp_.size();
            float sx = 0, sy = 0;
            if (v3d_.project((float)V[i].pos[0] + (mv ? ride_lamp_[i].d[0] : 0.f), (float)V[i].pos[1] + (mv ? ride_lamp_[i].d[1] : 0.f), (float)V[i].pos[2] + (mv ? ride_lamp_[i].d[2] : 0.f), sx, sy))
                o += strfmt("; at pixel %.0f %.0f", ride_x0_ + sx, ride_y0_ + sy);
        }
        if (ride_on(L) && i < ride_lamp_.size()) o += strfmt("; now %+.0f %+.0f %+.0f, lit %.2f", ride_lamp_[i].d[0], ride_lamp_[i].d[1], ride_lamp_[i].d[2], ride_lamp_[i].lit);
        o += "\n";
    }
    for (const auto& [gi, r] : ride_lit_) {
        int oth = 0;
        for (const auto& kv : r.top) oth += kv.second != r.best;
        o += strfmt("light of group %d: brightest c%d, %d of %d triangles brighter at another place\n", gi, r.best, oth, (int)r.top.size());
    }
    for (const auto& kv : g_ride_sum) o += strfmt("light of k%d: ", kv.first) + kv.second.text() + "\n";
    if (ride_on(L)) {
        const int a = std::clamp((int)std::floor(ride_t_), 0, std::max(0, ride_tl_->end));
        const std::shared_ptr<const VmState> s = ride_state(a);
        const RidePainted& p = *ride_pt_[a];
        o += strfmt("tick %d of %s; she is at %.0f %.0f %.0f%s; the camera %s at %.0f %.0f %.0f\n", a, ride_list_->name[(size_t)ride_pick_].c_str(), s->act[10].pos[0], s->act[10].pos[1],
                    s->act[10].pos[2], s->act[10].shown ? "" : " (hidden)", s->cam.scripted ? "of the script" : "of the room", s->cam.eye[0], s->cam.eye[1], s->cam.eye[2]);
        for (int k = 0; k < kVmSections; k++) {
            if (!s->sec[k].alive) continue;
            const auto it = ride_of_at_.find(s->sec[k].at);
            const auto tr = ride_track_.find(k);
            o += strfmt("  k%d %06X at %d %d %d%s -> c%d", k, s->sec[k].gp, s->sec[k].place[0], s->sec[k].place[1], s->sec[k].place[2],
                        vm_section_drawn(*s, k) ? "" : " (hidden)", it == ride_of_at_.end() ? -1 : it->second);
            if (p.whole[k]) o += ", painted over";
            else if (!p.off[k].empty()) o += strfmt(", %d triangles painted over", (int)p.off[k].size());
            if (tr != ride_track_.end() && (size_t)a < tr->second.size()) {
                const RideAt& A = tr->second[(size_t)a];
                o += strfmt("; of c%d%s%s, its lamps %+d %+d %+d from it, lit %d of 20", A.copy, A.way ? ", on its way" : "", A.jumped ? ", put to the other end" : "",
                            A.lamp[0] - A.p[0], A.lamp[1] - A.p[1], A.lamp[2] - A.p[2], A.fade);
            }
            o += "\n";
        }
        if (ride_stands_.size() == view_tris_.size() && ride_row_.size() == 1024u * 4u) {   // (S194) how much of its light what stands has now
            int ns = 0;
            std::set<int> said;
            for (uint8_t v : ride_stands_) ns += v;
            o += strfmt("%d triangles stand: the light they have now\n", ns);
            for (size_t i = 0; i < ride_stands_.size(); i++) {
                const int id = i < ride_ids_.size() ? ride_ids_[i] : 0;
                if (!ride_stands_[i] || id <= 0 || !said.insert(id).second) continue;
                const float* t3 = &gb_light_.T[(size_t)(id >> 8) * 4096u + (size_t)(id & 255) * 16u + 12u];
                if (!(t3[-9] > 0.5f)) continue;   // no patch: lit by the lamps, live
                const float* v = &gb_model_.v12[(size_t)(id - 1) * 12u];
                const float nl = std::sqrt(t3[0] * t3[0] + t3[1] * t3[1] + t3[2] * t3[2]);
                float P[3], N[3], R[3], sx = -1, sy = -1;
                for (int q = 0; q < 3; q++) {
                    P[q] = (v[q] + v[3 + q] + v[6 + q]) / 3.f;
                    N[q] = t3[q] / std::max(nl, 1e-9f);
                }
                follow_at(ride_row_, P, N, R);
                if (!v3d_.project(P[0], P[1], P[2], sx, sy)) sx = sy = -1;
                o += strfmt("  follows %d of %06X at %.0f %.0f %.0f, normal %.2f %.2f %.2f: %.3f %.3f %.3f; at pixel %.0f %.0f\n", id,
                            ride_tri_[i] > 0 ? ride_copy_[(size_t)ride_tri_[i]].gp : 0u, P[0], P[1], P[2], N[0], N[1], N[2], R[0], R[1], R[2],
                            ride_x0_ + sx, ride_y0_ + sy);
            }
        }
    }
    write_text(u8path(dump), o);
}

// ---------------------------------------------------------------- the walk (a check, no window)

// 25.12.2026 (S197): --lamp-walk <report.txt> --image <cue> --mods <folder> --work <package> --bake-over <RoomBake> --rooms ST611,ST614
// [--lights <lights.json>] [--each]: every start of the rooms' scenes and every ride, tick by tick, the lamps as the timelines have them
// (scene_lamps_at). A lamp stands at a light painted on a wall when polygons an emissive area glows on are within 1000 mm of its body. The
// walk looks for: such a lamp lit where nothing that glows is as near to it (a light in the air), and a wall that is seen with the place
// of its lamp dark. sum - all the places and shares in one number: two builds, two lights files side by side
int App::lamp_walk(int argc, char** argv) {
    std::string out, img, rooms, lights;
    bool each = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const bool v = i + 1 < argc;
        if (a == "--lamp-walk" && v) out = argv[++i];
        else if (a == "--image" && v) img = argv[++i];
        else if (a == "--mods" && v) set_.mods = argv[++i];
        else if (a == "--work" && v) set_.work = argv[++i];
        else if (a == "--bake-over" && v) bake_over_ = u8path(argv[++i]);
        else if (a == "--rooms" && v) rooms = argv[++i];
        else if (a == "--lights" && v) lights = argv[++i];
        else if (a == "--each") each = true;
    }
    if (out.empty() || bake_over_.empty() || !disc_.open(u8path(img), disc_err_)) return 2;
    mods_named_ = true;
    load_exe(disc_);
    door_in_start();
    if (door_in_job_ && door_in_job_->joinable()) door_in_job_->join();
    std::string rep;
    int bad_all = 0;
    rooms += ",";
    auto nap = [] { std::this_thread::sleep_for(std::chrono::milliseconds(15)); };
    for (size_t p0 = 0, p1; (p1 = rooms.find(',', p0)) != std::string::npos; p0 = p1 + 1) {
        const std::string stem = upper(rooms.substr(p0, p1 - p0));
        const DiscFile* f = nullptr;
        for (const DiscFile& q : disc_.files)
            if (q.cat == "rooms" && !q.stream && upper(q.stem) == stem) f = &q;
        Loaded* Lp = load(f);
        if (stem.empty()) continue;
        if (!Lp || !Lp->c.is_room) {
            rep += stem + ": not a room\n";
            continue;
        }
        Loaded& L = *Lp;
        ensure_edit(L);
        if (!lights.empty()) {
            json j;
            std::string err;
            Bytes b;
            if (!read_file(u8path(lights), b)) return 3;
            j = json::parse(b.begin(), b.end());
            if (!lights_from_json(j, L.ed.lights, err)) return 3;
            L.ed.look = look_from_json(j);
        }
        sel_.f = f;
        sel_.k = K_DISPLAY;
        scr_on_ = true;
        scr_start_ = 0;
        scr_fresh(L);
        while (!scr_census(L)) nap();
        ride_fresh(L);
        while (ride_job_.valid()) {
            nap();
            ride_fresh(L);
        }
        if (!ride_list_ || ride_list_f_ != f || ride_list_->v.empty()) {
            rep += stem + ": nothing rides there\n";
            continue;
        }
        const std::vector<RoomLight>& V = L.ed.lights;
        RideSet& R = ride_scn_;
        const std::vector<BakeGroup> G = bake_groups(L.c);
        std::vector<std::vector<int>> gl;   // a copy -> its triangles that glow
        std::vector<float> home;            // how far a lamp's body stands from what glows at home, -1 - no such light near
        std::string rk;
        // how far the lamp's body, moved by d, is from what glows on the copy c, moved by m: the mean of its points
        auto away = [&](const RoomLight& l, const float* d, int c, const float* m) {
            float pts[DC_LAMP_PTS][3], s = 0;
            const int n = lamp_points(l, pts);
            for (int e = 0; e < n; e++) {
                float q[3], d2 = 1e18f;
                for (int u = 0; u < 3; u++) q[u] = pts[e][u] + d[u] - m[u];
                for (int t : gl[(size_t)c]) {
                    const float* b = R.tri[(size_t)t].data();
                    const float x[3] = {b[0] + b[3], b[1] + b[4], b[2] + b[5]}, y[3] = {b[0] + b[6], b[1] + b[7], b[2] + b[8]};
                    d2 = std::min(d2, dc_lamp_tri_d2(q, b, x, y));
                }
                s += std::sqrt(d2) / (float)n;
            }
            return s;
        };
        auto fresh = [&]() {   // made again when the pieces are laid anew
            if (rk == R.key + R.glow_k) return;
            rk = R.key + R.glow_k;
            gl.assign(R.copy.size(), {});
            for (size_t c = 0; c < R.copy.size(); c++)
                for (int i : R.copy[c].tris)
                    if (glows(L.ed.look, G, R.T[(size_t)i])) gl[c].push_back(i);
            home.assign(V.size(), -1.f);
            const float zero[3] = {0, 0, 0};
            for (size_t i = 0; i < V.size(); i++) {
                if (!V[i].on || !light_is_lamp(V[i].type)) continue;
                float best = 1000.f;
                for (size_t c = 0; c < gl.size(); c++)
                    if (!gl[c].empty()) best = std::min(best, away(V[i], zero, (int)c, zero));
                if (best < 1000.f) home[i] = best;
            }
        };
        bool head = false;
        auto walk = [&](const std::string& what) {
            if (!scr_.tl) return;
            const int end = scr_.tl->end;
            struct Bad { int from = -1, to = -1, n = 0; };
            std::map<std::string, Bad> bad;
            uint64_t sum = 1469598103934665603ull;
            auto note = [&](const std::string& s, int t) {
                Bad& b = bad[s];
                if (b.from < 0) b.from = t;
                b.to = t;
                b.n++;
            };
            std::map<std::array<int, 5>, float> kept;   // (a lamp, a copy, how the one stands to the other) - the distance
            const auto t0 = std::chrono::steady_clock::now();
            double first = 0, lamps = 0;
            for (int t = 0; t <= end; t++) {
                scr_tick_ = t;
                scr_state(t);
                const auto t1 = std::chrono::steady_clock::now();
                const std::vector<RideLamp>* lp = scene_lamps_at(L);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
                (t ? lamps : first) += ms;
                if (!lp || lp->size() != V.size()) continue;
                ride_room(L, R);
                fresh();
                if (!head) {
                    head = true;
                    int n = 0;
                    for (const auto& v : gl) n += (int)v.size();
                    rep += strfmt("%s: %d lights, %d triangles that glow; rides %s\n", stem.c_str(), (int)V.size(), n, ride_list_ && ride_list_f_ == f ? strfmt("%d", (int)ride_list_->v.size()).c_str() : "-");
                    for (size_t i = 0; i < V.size(); i++) {
                        const int c = R.own.size() == V.size() ? R.own[i] : -1;
                        if (light_is_lamp(V[i].type))
                            rep += strfmt("  lamp %d at %d %d %d: hangs on %s%s, %s\n", (int)i, V[i].pos[0], V[i].pos[1], V[i].pos[2], c < 0 ? "nothing" : c ? ride_copy_name(R.copy[(size_t)c]).c_str() : "the room",
                                          V[i].ride == 2 ? " (pinned)" : "", home[i] < 0 ? "no painted light near" : strfmt("a painted light at %.0f mm", home[i]).c_str());
                    }
                }
                const VmState& s = *scr_state(t);
                struct Seen { int k, made, copy; float m[3], d[3]; bool fading; };   // m - how far it is from where its CREATE put it, d - from the place its lamps are of
                std::vector<Seen> S;
                const float floor_y = s.act[10].pos[1];
                for (int k = 0; k < kVmSections; k++) {
                    const VmSection& q = s.sec[k];
                    if (!q.alive || (!vm_section_drawn(s, k) && !(q.cam_set && !s.cam.scripted)) || R.paint.whole[k]) continue;
                    const auto of = R.of_at.find(q.at);
                    if (of == R.of_at.end() || of->second < 1) continue;
                    Seen x;
                    x.k = k;
                    x.made = x.copy = of->second;
                    x.fading = false;
                    const auto tr = R.track.find(k);
                    if (tr != R.track.end() && (size_t)t < tr->second.size() && tr->second[(size_t)t].on) {
                        if (tr->second[(size_t)t].copy >= 0) x.copy = tr->second[(size_t)t].copy;
                        x.fading = tr->second[(size_t)t].fade < DC_LAMP_FADE;
                    }
                    for (int u = 0; u < 3; u++) {
                        x.m[u] = (float)(q.place[u] - R.copy[(size_t)x.made].at[u]);
                        x.d[u] = (float)(q.place[u] - R.copy[(size_t)x.copy].at[u]);
                    }
                    S.push_back(x);
                }
                for (size_t i = 0; i < V.size(); i++) {
                    const RideLamp& r = (*lp)[i];
                    for (int u = 0; u < 3; u++) sum = (sum ^ (uint64_t)(int64_t)std::lround(r.d[u])) * 1099511628211ull;
                    sum = (sum ^ (uint64_t)std::lround(r.lit * 100.f)) * 1099511628211ull;
                    if (home[i] < 0 || r.lit <= 0.4f) continue;
                    bool ok = false;
                    for (int pass = 0; pass < 2 && !ok; pass++)   // the walls it goes with first: they stand to it as they did
                        for (const Seen& x : S) {
                            if (gl[(size_t)x.made].empty() || ok) continue;
                            const bool with = std::fabs(r.d[0] - x.d[0]) + std::fabs(r.d[1] - x.d[1]) + std::fabs(r.d[2] - x.d[2]) < 60.f || std::fabs(r.d[0] - x.m[0]) + std::fabs(r.d[1] - x.m[1]) + std::fabs(r.d[2] - x.m[2]) < 60.f;
                            if (with != (pass == 0)) continue;
                            const std::array<int, 5> key = {(int)i, x.made, (int)std::lround(r.d[0] - x.m[0]), (int)std::lround(r.d[1] - x.m[1]), (int)std::lround(r.d[2] - x.m[2])};
                            const auto it = kept.find(key);
                            const float far_ = it != kept.end() ? it->second : kept[key] = away(V[i], r.d, x.made, x.m);
                            ok = far_ <= home[i] + 150.f;
                        }
                    if (!ok) note(strfmt("lamp %d is lit in the air", (int)i), t);
                }
                for (const Seen& x : S) {
                    if (x.fading) continue;
                    for (size_t i = 0; i < V.size(); i++) {
                        if (home[i] < 0 || i >= R.own.size() || R.own[i] != x.copy || R.copy[(size_t)x.copy].gi != R.copy[(size_t)x.made].gi) continue;
                        if (dc_lamp_floor(floor_y, (float)V[i].pos[1], (float)V[i].pos[1] + x.d[1]) < 0.5f) continue;
                        bool ok = false;
                        for (size_t j = 0; j < V.size() && !ok; j++) {
                            float d = 0;
                            for (int u = 0; u < 3; u++) d += std::fabs((float)V[j].pos[u] + (*lp)[j].d[u] - (float)V[i].pos[u] - x.d[u]);
                            ok = (*lp)[j].lit > 0.4f && d < 150.f;
                        }
                        if (!ok) note(strfmt("k%d is seen, its lamp %d is dark or elsewhere", x.k, (int)i), t);
                    }
                }
            }
            bad_all += (int)bad.size();
            if (!bad.empty() || each)
                rep += strfmt("%s %s: 0..%d, sum %016llx, the lamps: first %.0f ms, then %.2f ms a tick%s; it took %.0f ms\n", stem.c_str(), what.c_str(), end, (unsigned long long)sum, first, end > 0 ? lamps / end : 0.0,
                              bad.empty() ? ", fine" : "", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            for (const auto& kv : bad) rep += strfmt("    %s: ticks %d..%d, %d of them\n", kv.first.c_str(), kv.second.from, kv.second.to, kv.second.n);
        };
        std::set<int> subs = {0};
        if (scr_cen_) {
            for (const ScrCensus::Scene& x : scr_cen_->scenes)
                if (x.door.empty()) subs.insert(x.sub);
            for (int s : scr_cen_->runs) subs.insert(s);
        }
        int n = 0;
        for (int s : subs) {
            scr_start_ = s;
            scr_want_scene_.clear();
            if (!scr_fresh(L)) continue;
            walk(strfmt("start %d", s));
            n++;
        }
        if (ride_list_ && ride_list_f_ == f)
            for (size_t q = 0; q < ride_list_->v.size(); q++) {   // as ride_set runs it
                VmOptions o = ride_list_->v[q].opt;
                o.big = ride_list_->big;
                o.keyframe_every = 10;
                o.max_ticks = std::min(ride_list_->v[q].to + kAfter, ride_list_->v[q].from + kMost) + 2;
                ScrRun r;
                r.f = f;
                r.sig = strfmt("ride %d", (int)q);
                r.tl = std::make_shared<const RoomTimeline>(room_timeline(L.c.room, L.ed.scn_im, ride_list_->atoms, o));
                scr_ = std::move(r);
                walk("ride " + ride_list_->name[q]);
                n++;
            }
        rep += strfmt("%s: %d runs walked\n", stem.c_str(), n);
        scr_ = ScrRun();
    }
    rep += strfmt("RESULT %d wrong\n", bad_all);
    write_text(u8path(out), rep);
    cache_.clear();
    return bad_all ? 1 : 0;
}

}  // namespace dc
