// The men's walk and run of the play_as heroes (02.11.2026): see hero_walks.h. On the USA v1.1 disc (cp_walks): Regina walks
// CORE:27 and runs CORE:28 (the handgun's, her first weapon), the weapon sets' motions 1 and 2 are the same walk and run with
// the other weapons (REGINA_NOTES: P10 0-4 mirror CORE 26-30); Gail's and Rick's own cycles are in their rooms' sets, the
// others' are scene motions their rooms' scripts play on them - or another man's.
#include "hero_walks.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include "gltf.h"
#include "placement.h"

namespace dc {

namespace {

const int kBones = 15;
const int kFoot[2] = {11, 14};     // foot_r, foot_l (REGINA_NOTES; the heroes have her parents: cheatpacks.cpp)
const float kDown = 0.025f;        // a foot is down within 25 mm of its lowest (glTF metres)
const float kLift = 0.06f;         // a step lifts the foot at least 60 mm
const float kAhead = 0.2f;         // m/s: slower - stepping on the spot or backwards, not a walk
// a man's cycle on her motion makes his stride in her time while the game moves her at her speed: a stride this far from hers
// at most, else the planted foot slides (Tom's stroll ST30A:3 - 0.6 of her walk's)
const float kStrideMin = 0.75f, kStrideMax = 1.33f;

// ---------------------------------------------------------------- rotations as glTF has them (x, y, z, w)
struct Q { float x = 0, y = 0, z = 0, w = 1; };

Q q_make(float x, float y, float z, float w) {
    Q r;
    r.x = x; r.y = y; r.z = z; r.w = w;
    return r;
}
Q q_mul(const Q& a, const Q& b) {
    return q_make(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                  a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}
Q q_conj(const Q& a) { return q_make(-a.x, -a.y, -a.z, a.w); }
Q q_neg(const Q& a) { return q_make(-a.x, -a.y, -a.z, -a.w); }
float q_dot(const Q& a, const Q& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
Q q_norm(const Q& a) {
    const float n = sqrtf(q_dot(a, a));
    return n > 0 ? q_make(a.x / n, a.y / n, a.z / n, a.w / n) : Q();
}
// the angle between two rotations, radians
float q_angle(const Q& a, const Q& b) { return 2.0f * acosf(std::min(1.0f, fabsf(q_dot(a, b)))); }
Q q_slerp(const Q& a, const Q& b0, float t) {
    Q b = b0;
    float d = q_dot(a, b);
    if (d < 0) { b = q_neg(b); d = -d; }
    if (d > 0.9995f) return q_norm(q_make(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t));
    const float th = acosf(d), s = sinf(th), wa = sinf((1 - t) * th) / s, wb = sinf(t * th) / s;
    return q_norm(q_make(a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb));
}
// v turned by q
void q_rot(const Q& q, const float v[3], float o[3]) {
    const float tx = 2 * (q.y * v[2] - q.z * v[1]), ty = 2 * (q.z * v[0] - q.x * v[2]), tz = 2 * (q.x * v[1] - q.y * v[0]);
    o[0] = v[0] + q.w * tx + q.y * tz - q.z * ty;
    o[1] = v[1] + q.w * ty + q.z * tx - q.x * tz;
    o[2] = v[2] + q.w * tz + q.x * ty - q.y * tx;
}
// export.cpp to_quat(cv_rot(m)): the game's rotation (rows; Y down, Z forward) as S·M·S, S = diag(1,-1,-1), then a quaternion -
// the numbers of the studio's glTF of a model
Q q_of(const M3& g) {
    static const float s[3] = {1, -1, -1};
    float m[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) m[i * 3 + j] = g.m[i * 3 + j] * s[i] * s[j];
    const float t = m[0] + m[4] + m[8];
    if (t > 0) {
        const float k = sqrtf(t + 1.0f) * 2;
        return q_norm(q_make((m[7] - m[5]) / k, (m[2] - m[6]) / k, (m[3] - m[1]) / k, 0.25f * k));
    }
    if (m[0] > m[4] && m[0] > m[8]) {
        const float k = sqrtf(1.0f + m[0] - m[4] - m[8]) * 2;
        return q_norm(q_make(0.25f * k, (m[1] + m[3]) / k, (m[2] + m[6]) / k, (m[7] - m[5]) / k));
    }
    if (m[4] > m[8]) {
        const float k = sqrtf(1.0f + m[4] - m[0] - m[8]) * 2;
        return q_norm(q_make((m[1] + m[3]) / k, 0.25f * k, (m[5] + m[7]) / k, (m[2] - m[6]) / k));
    }
    const float k = sqrtf(1.0f + m[8] - m[0] - m[4]) * 2;
    return q_norm(q_make((m[2] + m[6]) / k, (m[5] + m[7]) / k, 0.25f * k, (m[3] - m[1]) / k));
}

// ---------------------------------------------------------------- motions: a pose per key
struct Pose { float ty = 0; Q yaw; Q loc[kBones]; };   // the root's height (game mm, Y down), its turn ry, the bones' own turns
struct Track { std::vector<Pose> keys; std::vector<float> at; float ticks = 0; };   // at - a key's start, ticks of 1/30 s

Pose pose_mix(const Pose& a, const Pose& b, float u) {
    Pose p;
    p.ty = a.ty + (b.ty - a.ty) * u;
    p.yaw = q_slerp(a.yaw, b.yaw, u);
    for (int i = 0; i < kBones; i++) p.loc[i] = q_slerp(a.loc[i], b.loc[i], u);
    return p;
}

// the pose s ticks into a motion: a key to the next (the last to the first when looped)
Pose track_at(const Track& t, float s, bool loop) {
    const int n = (int)t.keys.size();
    if (loop && t.ticks > 0) {
        s = fmodf(s, t.ticks);
        if (s < 0) s += t.ticks;
    } else s = std::clamp(s, 0.0f, t.at.back());
    int i = (int)(std::upper_bound(t.at.begin(), t.at.end(), s) - t.at.begin()) - 1;
    i = std::clamp(i, 0, n - 1);
    const float end = i + 1 < n ? t.at[i + 1] : t.ticks;
    const int j = i + 1 < n ? i + 1 : (loop ? 0 : i);
    const float u = end > t.at[i] ? std::clamp((s - t.at[i]) / (end - t.at[i]), 0.0f, 1.0f) : 0.0f;
    return pose_mix(t.keys[i], t.keys[j], u);
}

// the files' contents, each read once (a weapon set's frames may point into its file's content: kept whole, never copied)
class Contents {
public:
    explicit Contents(Disc& d) : d_(d) {}
    const FileContent* get(const DiscFile* f) {
        if (!f) return nullptr;
        auto it = c_.find(f);
        if (it == c_.end()) {
            std::unique_ptr<FileContent> c(new FileContent);
            if (!analyze(d_, *f, *c)) c.reset();
            it = c_.emplace(f, std::move(c)).first;
        }
        return it->second.get();
    }
private:
    Disc& d_;
    std::map<const DiscFile*, std::unique_ptr<FileContent>> c_;
};

// a motion of the catalog as poses (15 bones only)
bool read_track(Contents& fc, const Library& lib, int m, Track& t) {
    if (m < 0 || m >= (int)lib.motions.size()) return false;
    const LibMotion& lm = lib.motions[m];
    const FileContent* c = lm.nbones == kBones ? fc.get(lm.at.f) : nullptr;
    if (!c || lm.at.set < 0 || lm.at.set >= (int)c->motion_sets.size()) return false;
    const MotionSet& ms = c->motion_sets[lm.at.set];
    if (lm.at.motion < 0 || lm.at.motion >= (int)ms.motions.size()) return false;
    if (!ms.ext && (ms.block < 0 || ms.block >= (int)c->blocks.size())) return false;
    const Bytes& blk = ms.ext ? *ms.ext : c->blocks[ms.block].data;
    const Motion& mo = ms.motions[lm.at.motion];
    t = Track();
    float acc = 0;
    for (const MotionKey& k : mo.keys) {
        const FramePose f = read_frame(blk, mo.data + (uint32_t)k.frame * mo.fsize, kBones);
        Pose p;
        p.ty = f.ty;
        p.yaw = q_of(euler_xyz(0, f.ry, 0));
        for (int b = 0; b < kBones; b++) p.loc[b] = q_of(euler_xyz(f.ang[b * 3], f.ang[b * 3 + 1], f.ang[b * 3 + 2]));
        t.keys.push_back(p);
        t.at.push_back(acc);
        acc += k.hold;
    }
    t.ticks = acc;
    return !t.keys.empty() && t.ticks > 0;
}

// "ST109_2_32" -> "ST109_2", 32: the Library's name of a motion as <set>:<n>
void motion_place(const std::string& name, std::string& set, int& n) {
    const size_t u = name.rfind('_');
    set = u == std::string::npos ? name : name.substr(0, u);
    n = u == std::string::npos ? 0 : atoi(name.c_str() + u + 1);
}

// ---------------------------------------------------------------- Regina's skeleton: the feet
struct Skel {
    int parent[kBones];
    float off[kBones][3];      // glTF metres, Y up
    std::vector<int> legs;     // the pelvis (the first bone both feet hang on) first, then the bones under it
    std::vector<int> body;     // the pelvis' parents from the root down
};

bool skel_of(const Model& m, Skel& k, std::string& why) {
    if ((int)m.bones.size() != kBones) { why = strfmt("her model has %d bones", (int)m.bones.size()); return false; }
    for (int b = 0; b < kBones; b++) {
        k.parent[b] = m.bones[b].parent;
        if (k.parent[b] >= b) { why = strfmt("her bone %d hangs on bone %d", b, k.parent[b]); return false; }
        k.off[b][0] = m.bones[b].ox * 0.001f;
        k.off[b][1] = -m.bones[b].oy * 0.001f;
        k.off[b][2] = -m.bones[b].oz * 0.001f;
    }
    std::vector<int> up;
    for (int a = kFoot[0]; a >= 0; a = k.parent[a]) up.push_back(a);
    int pelvis = -1;
    for (int a = kFoot[1]; a >= 0 && pelvis < 0; a = k.parent[a])
        if (std::find(up.begin(), up.end(), a) != up.end()) pelvis = a;
    if (pelvis < 0 || k.parent[pelvis] < 0) { why = "her feet hang on no common bone under the root"; return false; }
    k.legs.assign(1, pelvis);
    for (int b = 0; b < kBones; b++)
        for (int a = k.parent[b]; a >= 0; a = k.parent[a])
            if (a == pelvis) { k.legs.push_back(b); break; }
    k.body.clear();
    for (int a = k.parent[pelvis]; a >= 0; a = k.parent[a]) k.body.insert(k.body.begin(), a);
    return true;
}

// the ankles: height over the root's floor and place along the body's z (glTF metres) - as pose_bones, the root without its travel
void feet_of(const Skel& k, const Pose& p, float h[2], float z[2]) {
    Q w[kBones];
    float t[kBones][3];
    for (int b = 0; b < kBones; b++) {
        const int pa = k.parent[b];
        if (pa < 0) {
            w[b] = q_mul(p.yaw, p.loc[b]);
            t[b][0] = 0;
            t[b][1] = -p.ty * 0.001f;
            t[b][2] = 0;
            continue;
        }
        float d[3];
        q_rot(w[pa], k.off[b], d);
        w[b] = q_mul(w[pa], p.loc[b]);
        for (int i = 0; i < 3; i++) t[b][i] = t[pa][i] + d[i];
    }
    for (int f = 0; f < 2; f++) {
        h[f] = t[kFoot[f]][1];
        z[f] = t[kFoot[f]][2];
    }
}

// the body over the pelvis: the root's turn and the turns of the pelvis' parents
Q body_of(const Skel& k, const Pose& p) {
    Q w = p.yaw;
    for (int a : k.body) w = q_mul(w, p.loc[a]);
    return w;
}
// the legs' turns: the pelvis as the body has it (the legs stand as in the man's motion whatever Regina's spine does), the bones
// under it their own
void legs_of(const Skel& k, const Pose& p, std::vector<Q>& o) {
    o.resize(k.legs.size());
    o[0] = q_mul(body_of(k, p), p.loc[k.legs[0]]);
    for (size_t i = 1; i < k.legs.size(); i++) o[i] = p.loc[k.legs[i]];
}
// legs put into a pose: the pelvis under that pose's body
void set_legs(const Skel& k, Pose& p, const std::vector<Q>& l) {
    p.loc[k.legs[0]] = q_norm(q_mul(q_conj(body_of(k, p)), l[0]));
    for (size_t i = 1; i < k.legs.size(); i++) p.loc[k.legs[i]] = l[i];
}
float legs_step(const Skel& k, const Pose& a, const Pose& b) {
    std::vector<Q> x, y;
    legs_of(k, a, x);
    legs_of(k, b, y);
    float s = 0;
    for (size_t i = 0; i < x.size(); i++) s += q_angle(x[i], y[i]);
    return s;
}

// a foot's touch-downs in its heights (one per sample): below its lowest + kDown after it was up (above its lowest + a third of
// its lift, at least 2 kDown), between the two samples by the height; looped - around the end too
std::vector<float> touchdowns(const std::vector<float>& h, bool loop) {
    std::vector<float> out;
    const int n = (int)h.size();
    if (n < 4) return out;
    const float lo = *std::min_element(h.begin(), h.end()), hi = *std::max_element(h.begin(), h.end());
    const float down = lo + kDown, up = lo + std::max(2 * kDown, (hi - lo) / 3);
    const int start = loop ? (int)(std::max_element(h.begin(), h.end()) - h.begin()) : 0;
    bool is_up = h[start] > up;
    for (int i = 1; i <= (loop ? n : n - 1); i++) {
        const int k = (start + i) % n, pk = (start + i - 1) % n;
        if (is_up && h[k] <= down) {
            float t = (start + i - 1) + (h[pk] - down) / std::max(1e-6f, h[pk] - h[k]);
            if (loop) t = fmodf(t, (float)n);
            out.push_back(t);
            is_up = false;
        } else if (!is_up && h[k] > up) is_up = true;
    }
    std::sort(out.begin(), out.end());
    return out;
}

// ---------------------------------------------------------------- a two-step cycle
struct Cyc {
    int motion = -1;           // Library::motions
    Track tr;
    bool whole = false;        // the motion itself, looped; else ticks a..b of it
    float a = 0, b = 0;
    std::vector<Q> fix;        // a window: the legs' closing turns, spread along the cycle (b's pose comes back to a's)
    float td[2] = {0, 0};      // the right and the left foot's touch-down, ticks from a
    float flight = 0;          // part of the cycle with both feet up
    float speed = 0;           // m/s forward: the planted foot's drift under the body
    float closure = 0;         // the legs' last-to-first step over their mean step, the motion as it is
    bool run = false;
    float period() const { return b - a; }
    float stride() const { return speed * period() / 30.0f; }   // metres a cycle (two steps)
};

// the cycle's pose at u (0..1 of it): the motion at a + u (b - a), its legs closed by the spread turns
Pose cyc_pose(const Skel& k, const Cyc& c, float u) {
    Pose p = track_at(c.tr, c.a + u * (c.b - c.a), c.whole);
    if (c.fix.empty()) return p;
    std::vector<Q> l;
    legs_of(k, p, l);
    for (size_t i = 0; i < l.size(); i++) l[i] = q_norm(q_mul(q_slerp(Q(), c.fix[i], u), l[i]));
    set_legs(k, p, l);
    return p;
}

// the feet over the cycle (Regina's bones, a sample per tick): one touch-down of each foot, apart, both feet lift; drift - the
// planted foot's drift, m/s, + towards -z
bool measure(const Skel& k, Cyc& c, float& drift) {
    const float P = c.period();
    const int n = std::max(8, (int)lroundf(P));
    std::vector<float> h[2], z[2];
    for (int i = 0; i < n; i++) {
        float hh[2], zz[2];
        feet_of(k, cyc_pose(k, c, (float)i / n), hh, zz);
        for (int f = 0; f < 2; f++) {
            h[f].push_back(hh[f]);
            z[f].push_back(zz[f]);
        }
    }
    float down[2];
    for (int f = 0; f < 2; f++) {
        const float lo = *std::min_element(h[f].begin(), h[f].end()), hi = *std::max_element(h[f].begin(), h[f].end());
        if (hi - lo < kLift) return false;
        down[f] = lo + kDown;
        const std::vector<float> td = touchdowns(h[f], true);
        if (td.size() != 1) return false;
        c.td[f] = td[0] * P / n;
    }
    const float g = fmodf(c.td[1] - c.td[0] + P, P);
    if (g < 0.25f * P || g > 0.75f * P) return false;
    int up = 0, ns = 0;
    float dz = 0;
    for (int i = 0; i < n; i++) {
        if (h[0][i] > down[0] && h[1][i] > down[1]) up++;
        for (int f = 0; f < 2; f++)
            if (h[f][i] <= down[f] && h[f][(i + 1) % n] <= down[f]) {
                dz += z[f][(i + 1) % n] - z[f][i];
                ns++;
            }
    }
    c.flight = (float)up / n;
    drift = ns ? -dz / ns * n / P * 30.0f : 0.0f;
    return true;
}

// the motion as a loop: closed (its last-to-first step at most twice its mean step), one step of each foot
bool whole_cycle(const Skel& k, const Track& t, Cyc& c, float& drift) {
    const int n = (int)lroundf(t.ticks);
    if (n < 8) return false;
    float sum = 0;
    for (int s = 0; s + 1 < n; s++) sum += legs_step(k, track_at(t, (float)s, true), track_at(t, (float)(s + 1), true));
    c = Cyc();
    c.tr = t;
    c.whole = true;
    c.b = t.ticks;
    c.closure = sum > 0 ? legs_step(k, track_at(t, (float)(n - 1), true), track_at(t, 0, true)) / (sum / (n - 1)) : 99.0f;
    return c.closure <= 2.0f && measure(k, c, drift);
}

// a two-step cycle inside a motion that does not loop: a touch-down, the other foot's, the first foot's again - the window that
// closes best (at most twice its mean step), its last pose brought back to its first along it
bool window_cycle(const Skel& k, const Track& t, Cyc& best, float& drift) {
    const int n = (int)floorf(t.at.back()) + 1;
    if (n < 16) return false;
    std::vector<float> h[2];
    for (int s = 0; s < n; s++) {
        float hh[2], zz[2];
        feet_of(k, track_at(t, (float)s, false), hh, zz);
        h[0].push_back(hh[0]);
        h[1].push_back(hh[1]);
    }
    std::vector<std::pair<float, int>> ev;
    for (int f = 0; f < 2; f++)
        for (float x : touchdowns(h[f], false)) ev.push_back({x, f});
    std::sort(ev.begin(), ev.end());
    bool found = false;
    for (size_t i = 0; i + 2 < ev.size(); i++) {
        if (ev[i].second == ev[i + 1].second || ev[i + 2].second != ev[i].second) continue;
        const float a = ev[i].first, b = ev[i + 2].first;
        if (b - a < 10 || b - a > 90) continue;
        float sum = 0;
        int ns = 0;
        for (float s = a; s + 1 <= b; s += 1, ns++) sum += legs_step(k, track_at(t, s, false), track_at(t, s + 1, false));
        if (!ns || sum <= 0) continue;
        const Pose pa = track_at(t, a, false), pb = track_at(t, b, false);
        const float closure = legs_step(k, pb, pa) / (sum / ns);
        if (closure > 2.0f || (found && closure >= best.closure)) continue;
        Cyc c;
        c.tr = t;
        c.a = a;
        c.b = b;
        c.closure = closure;
        std::vector<Q> la, lb;
        legs_of(k, pa, la);
        legs_of(k, pb, lb);
        for (size_t j = 0; j < la.size(); j++) {
            Q e = q_norm(q_mul(la[j], q_conj(lb[j])));
            c.fix.push_back(e.w < 0 ? q_neg(e) : e);
        }
        float d = 0;
        if (!measure(k, c, d)) continue;
        best = c;
        drift = d;
        found = true;
    }
    return found;
}

// the phase t ticks into a cycle: 0 at the right foot's touch-down, 0.5 at the left's, 1 at the right's again
float phase_at(const float td[2], float P, float t) {
    const float g = fmodf(td[1] - td[0] + 2 * P, P);
    float d = fmodf(t - td[0], P);
    if (d < 0) d += P;
    return d < g ? 0.5f * d / g : 0.5f + 0.5f * (d - g) / (P - g);
}
// where a cycle is at a phase: ticks from its start
float time_at(const float td[2], float P, float ph) {
    const float g = fmodf(td[1] - td[0] + 2 * P, P);
    const float d = ph < 0.5f ? ph * 2 * g : g + (ph - 0.5f) * 2 * (P - g);
    float s = fmodf(td[0] + d, P);
    if (s < 0) s += P;
    return s;
}

// Regina's walk and run: what a cycle is compared with (stride time, part of it with both feet up)
struct Gait {
    float pw = 30, fw = 0.1f, pr = 20, fr = 0.5f, sw = 1.4f, sr = 2.4f;   // sw, sr - her strides, m
    float hw = 0, hr = 0;      // 02.11.2026: her root's mean height in her walk and run (CORE:27, :28), m
};
// 02.11.2026 (cr_anim): a walk or run of hers with the root this much lower than in her CORE one is crouched (bent knees): a
// man's legs of an upright walk under it go under the floor (H20_11 - H22:1 and the like: 34 mm lower, his feet 6 cm under)
const float kCrouch = 0.020f;

// the root's mean height over a motion, glTF metres
float root_height(const Track& t) {
    float s = 0;
    for (const Pose& p : t.keys) s += -p.ty * 0.001f;
    return t.keys.empty() ? 0.0f : s / t.keys.size();
}
// a run: nearer Regina's run than her walk, by stride time and flight together
bool is_run(const Gait& g, const Cyc& c) {
    const float sf = fabsf(g.fr - g.fw) > 1e-3f ? (c.flight - g.fw) / (g.fr - g.fw) : 0.0f;
    const float sp = fabsf(g.pw - g.pr) > 1e-3f ? (g.pw - c.period()) / (g.pw - g.pr) : 0.0f;
    return sf + sp >= 1.0f;
}

// who plays which motion in the rooms' scripts (the rooms a man's model is in): op 20 puts a model in a slot (+1 slot, +16 model),
// op 22 picks an object (+1 category, 2 - an actor; +2 its slot, 10 - Regina), op 24 plays a motion on it (+4) - the catalog's
// motion -> the persons whose models play it
std::map<int, std::set<int>> script_players(Disc& disc, const Library& lib, const std::vector<HeroMan>& men) {
    std::map<int, std::set<int>> out;
    std::set<int> man_chr;
    for (const HeroMan& m : men) man_chr.insert(m.chr);
    std::map<uint64_t, int> chr_of_key;
    std::map<std::string, const DiscFile*> rooms;   // by name: the same order every build
    for (const LibActor& a : lib.actors) {
        if (a.chr < 0) continue;
        chr_of_key[a.key] = a.chr;
        if (!man_chr.count(a.chr)) continue;
        if (a.at.f) rooms[a.at.f->name] = a.at.f;
        for (const LibPlace& p : a.also)
            if (p.f) rooms[p.f->name] = p.f;
    }
    for (auto& rf : rooms) {
        const DiscFile* f = rf.second;
        FileContent c;
        if (f->cat != "rooms" || !analyze(disc, *f, c) || !c.is_room || c.room_block < 0 || !c.room.script_size) continue;
        std::map<uint32_t, std::pair<int, int>> hdr2m;   // a motion's header in RAM -> set, motion
        for (size_t si = 0; si < c.motion_sets.size(); si++) {
            const MotionSet& ms = c.motion_sets[si];
            if (ms.block < 0 || ms.ext) continue;
            for (size_t mi = 0; mi < ms.motions.size(); mi++) hdr2m[c.blocks[ms.block].dest + ms.motions[mi].hdr] = {(int)si, (int)mi};
        }
        std::map<uint32_t, int> mdl2c;                   // a model's header in RAM -> its person
        for (const ActorPart& a : c.actors) {
            if (a.block < 0) continue;
            const RamBlock& b = c.blocks[a.block];
            const auto it = chr_of_key.find(actor_key_blk(b.data, b.dest, a.model.hdr));
            if (it != chr_of_key.end()) mdl2c[b.dest + a.model.hdr] = it->second;
        }
        const Bytes& blk = c.blocks[c.room_block].data;
        uint32_t slot[10] = {};
        int cat = -1, num = -1;
        for (const ScriptOpAt& o : script_walk(blk, c.room.script_off, c.room.script_size, c.room.script_dir)) {
            const uint8_t* p = &blk[c.room.script_off + o.pc];
            if (o.op == 0x20 && o.size >= 24) {
                if (p[1] < 10) slot[p[1]] = le32(p + 16);
            } else if (o.op == 0x22 && o.size >= 3) {
                cat = p[1];
                num = p[2];
            } else if (o.op == 0x24 && o.size >= 8 && cat == 2 && num >= 0 && num < 10 && slot[num]) {
                const auto mi = hdr2m.find(le32(p + 4));
                const auto ci = mdl2c.find(slot[num]);
                if (mi == hdr2m.end() || ci == mdl2c.end() || !man_chr.count(ci->second)) continue;
                const int m = lib.motion_at(f, mi->second.first, mi->second.second);
                if (m >= 0) out[m].insert(ci->second);
            }
        }
    }
    return out;
}

// Regina's motion a man's legs go on
struct Target {
    std::string name;          // the Library's animation name (<set>_<NN> of its first place)
    std::vector<std::string> places;   // 02.11.2026 (cr_engineer, cr_contract): every <file>:<n> it is in (CORE, P/H<w><c>)
    bool run = false;
    Cyc c;                     // her own cycle (the motion looped)
};

// 02.11.2026: a file Regina's walk and run are played from - CORE (hers) or a weapon file P/H<w><c> (one of them at a time in
// RAM, the same motions at the same addresses: the game knows which one by the file it loaded)
bool regina_file(const std::string& stem) {
    return stem == "CORE" || (stem.size() == 3 && (stem[0] == 'P' || stem[0] == 'H') && isdigit((unsigned char)stem[1]) &&
                              isdigit((unsigned char)stem[2]));
}

struct Pick {                  // a man's cycle of one gait
    bool ok = false, played = false;   // played - not his own motion: one his rooms' scripts play on him
    int from = -1;             // whose (HeroWalksData::men)
    Cyc c;
};

std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : sep) + x;
    return s;
}

}  // namespace

struct HeroWalksData {
    const Library* lib = nullptr;
    Skel sk;
    Gait gait;
    std::vector<Target> targets;
    std::vector<HeroMan> men;
    std::vector<Pick> picks[2];    // walk, run - per man
};

HeroWalks::HeroWalks() {}
HeroWalks::~HeroWalks() {}

bool HeroWalks::prepare(Disc& disc, const Library& lib, const std::vector<HeroMan>& men) {
    d_.reset(new HeroWalksData);
    HeroWalksData& w = *d_;
    w.lib = &lib;
    w.men = men;
    notes.clear();
    report.clear();
    Contents fc(disc);
    std::string why;
    const LibActor* rg = lib.actor("regina");
    const FileContent* rc = rg ? fc.get(rg->at.f) : nullptr;
    if (!rc || rg->at.part < 0 || rg->at.part >= (int)rc->actors.size()) why = "Regina's model of CORE not found";
    else skel_of(rc->actors[rg->at.part].model, w.sk, why);
    // her walk and run: CORE's first (the gait every cycle is measured against), then motions 1 and 2 of every weapon file.
    // 02.11.2026 (cr_engineer, cr_contract): by the files, not by the catalog's names - the catalog keeps a motion once, named by
    // its first place (H11:1 = H12:1 = ... = P13:1 is H10_01, H31:1 = ... = P33:1 is H30_01), so a name like H11_01 is not
    // there; each motion is looked at once and gets a line for every file it is in
    std::map<std::string, std::pair<const DiscFile*, int>> files;   // stem -> the file and its 15-bone set, the same order each build
    for (const LibSet& s : lib.sets) {
        if (s.nbones != kBones) continue;
        std::vector<LibPlace> pl(1, s.at);
        pl.insert(pl.end(), s.also.begin(), s.also.end());
        for (const LibPlace& p : pl)
            if (p.f && regina_file(p.f->stem) && !files.count(p.f->stem)) files[p.f->stem] = {p.f, p.part};
    }
    struct Want { int m; bool run; };
    std::vector<Want> want = {{lib.motion("CORE_27"), false}, {lib.motion("CORE_28"), true}};
    if (want[0].m < 0 || want[1].m < 0) why = std::string(want[0].m < 0 ? "CORE_27" : "CORE_28") + " is not in the catalog";
    std::vector<std::string> missing;   // motion 1 or 2 of a weapon file the catalog does not have
    int nweap = 0;
    for (const auto& kv : files) {
        if (kv.first == "CORE") continue;
        nweap++;
        for (int n = 1; n <= 2; n++) {
            const int m = lib.motion_at(kv.second.first, kv.second.second, n);
            if (m < 0) missing.push_back(kv.first + strfmt(":%d", n));
            else if (std::none_of(want.begin(), want.end(), [&](const Want& x) { return x.m == m; })) want.push_back({m, n == 2});
        }
    }
    // the places of a motion in those files: <file>:<n>, CORE first
    auto places_of = [&](int m) {
        std::vector<std::string> out;
        const LibMotion& lm = lib.motions[m];
        std::vector<LibMotionPlace> pl(1, lm.at);
        pl.insert(pl.end(), lm.also.begin(), lm.also.end());
        for (const auto& kv : files)
            for (const LibMotionPlace& p : pl)
                if (p.f == kv.second.first && p.set == kv.second.second) out.push_back(kv.first + strfmt(":%d", p.motion));
        return out;
    };
    float fwd = 1;
    std::vector<std::string> not_used, crouched;
    for (size_t i = 0; i < want.size() && why.empty(); i++) {
        const int m = want[i].m;
        Target t;
        t.name = lib.motions[m].name;
        t.places = places_of(m);
        t.run = want[i].run;
        if (t.places.empty()) {   // not on the disc: the motion was found in one of the files
            if (i < 2) { why = t.name + " is in no set of CORE"; break; }
            continue;
        }
        Track tr;
        float drift = 0;
        const bool ok = read_track(fc, lib, m, tr) && whole_cycle(w.sk, tr, t.c, drift);
        if (i < 2) {   // CORE:27, CORE:28
            if (!ok) { why = t.places[0] + " is not a closed two-step cycle"; break; }
            if (i == 0) {
                fwd = drift >= 0 ? 1.0f : -1.0f;
                w.gait.pw = t.c.period();
                w.gait.fw = t.c.flight;
                w.gait.hw = root_height(tr);
            } else {
                w.gait.pr = t.c.period();
                w.gait.fr = t.c.flight;
                w.gait.hr = root_height(tr);
            }
        }
        if (ok) {
            t.c.motion = m;
            t.c.speed = drift * fwd;
            t.c.run = i < 2 ? t.run : is_run(w.gait, t.c);
            if (i < 2) (i ? w.gait.sr : w.gait.sw) = t.c.stride();
        }
        if (!ok || t.c.run != t.run || t.c.speed < kAhead) {
            not_used.push_back(t.name + " = " + join(t.places, ", "));
            continue;
        }
        const float low = (t.run ? w.gait.hr : w.gait.hw) - root_height(tr);
        if (i >= 2 && low > kCrouch) {
            crouched.push_back(t.name + " = " + join(t.places, ", ") + strfmt(" (%.0f mm)", low * 1000));
            continue;
        }
        w.targets.push_back(t);
    }
    if (!missing.empty()) report.push_back("play_as walks: not in the catalog, no anim lines: " + join(missing, ", "));
    if (!why.empty()) {
        w.targets.clear();
        notes.push_back("no anim lines: " + why);
        report.push_back("play_as walks: " + why + " - no anim lines");
        return false;
    }
    // the men's cycles: their own motions (the catalog gives each motion of a room's set to one person), then the ones their rooms'
    // scripts play on them; a whole loop before a window of a longer motion, then the stride nearest Regina's
    const std::map<int, std::set<int>> plays = script_players(disc, lib, men);
    for (int g = 0; g < 2; g++) w.picks[g].assign(men.size(), Pick());
    for (size_t i = 0; i < men.size(); i++) {
        std::vector<std::pair<int, bool>> cand;
        if (men[i].chr >= 0 && men[i].chr < (int)lib.chars.size())
            for (int m : lib.chars[men[i].chr].motions) cand.push_back({m, false});
        for (const auto& kv : plays)
            if (kv.second.count(men[i].chr) &&
                std::find_if(cand.begin(), cand.end(), [&](const std::pair<int, bool>& x) { return x.first == kv.first; }) == cand.end())
                cand.push_back({kv.first, true});
        int ncyc = 0;
        std::vector<std::string> far;   // forward cycles of a stride too far from hers
        for (const auto& cm : cand) {
            Track tr;
            Cyc c;
            float drift = 0;
            if (!read_track(fc, lib, cm.first, tr) || (!whole_cycle(w.sk, tr, c, drift) && !window_cycle(w.sk, tr, c, drift))) continue;
            c.motion = cm.first;
            c.speed = drift * fwd;
            if (c.speed < kAhead) continue;
            ncyc++;
            c.run = is_run(w.gait, c);
            const float ratio = c.stride() / (c.run ? w.gait.sr : w.gait.sw);
            if (ratio < kStrideMin || ratio > kStrideMax) {
                std::string set;
                int n = 0;
                motion_place(lib.motions[c.motion].name, set, n);
                far.push_back(strfmt("%s:%d %s %.2f of hers", set.c_str(), n, c.run ? "run" : "walk", ratio));
                continue;
            }
            Pick& pk = w.picks[c.run ? 1 : 0][i];
            const auto rank = [&](const Cyc& x, bool played) {
                return std::make_tuple(played ? 1 : 0, x.whole ? 0 : 1, fabsf(logf(x.stride() / (c.run ? w.gait.sr : w.gait.sw))));
            };
            if (pk.ok && !(rank(c, cm.second) < rank(pk.c, pk.played))) continue;
            pk.ok = true;
            pk.played = cm.second;
            pk.from = (int)i;
            pk.c = c;
        }
        report.push_back(strfmt("play_as walks: %s - %d own motions, %d played on him by the scripts, %d forward cycles%s", men[i].name.c_str(),
                                (int)std::count_if(cand.begin(), cand.end(), [](const std::pair<int, bool>& x) { return !x.second; }),
                                (int)std::count_if(cand.begin(), cand.end(), [](const std::pair<int, bool>& x) { return x.second; }), ncyc,
                                far.empty() ? "" : ("; stride far from Regina's: " + join(far, ", ")).c_str()));
    }
    // a man without his own: the first man (by number) who has one
    for (int g = 0; g < 2; g++)
        for (size_t i = 0; i < men.size(); i++) {
            if (w.picks[g][i].ok) continue;
            for (size_t j = 0; j < men.size(); j++)
                if (j != i && w.picks[g][j].ok && w.picks[g][j].from == (int)j) {
                    w.picks[g][i] = w.picks[g][j];
                    break;
                }
        }
    // what the pack's index.txt says of it
    std::vector<std::string> legs;
    for (size_t i = 1; i < w.sk.legs.size(); i++) legs.push_back(strfmt("bone_%02d", w.sk.legs[i]));
    std::vector<std::string> body;
    for (int b : w.sk.body) body.push_back(strfmt("bone_%02d", b));
    std::vector<std::string> gaits[2], counts[2];   // index.txt: every place; the report: how many files
    for (const Target& t : w.targets) {
        if (gaits[t.run].empty()) {   // CORE's: the gait itself
            const std::string s = join(t.places, ", ") +
                                  strfmt(" (%d frames, right foot down at %.1f, left at %.1f, both feet up %d%%, stride %.2f m, %.2f m/s)",
                                         (int)t.c.tr.keys.size(), t.c.td[0], t.c.td[1], (int)lroundf(t.c.flight * 100), t.c.stride(), t.c.speed);
            gaits[t.run].push_back(s);
            counts[t.run].push_back(s);
            continue;
        }
        gaits[t.run].push_back(t.name + " = " + join(t.places, ", "));
        counts[t.run].push_back(t.name + strfmt(" (%d files)", (int)t.places.size()));
    }
    notes.push_back("anim <v> <set>:<n> <name> legs <src>: a man's walk or run on Regina's motion n (from 0) of the file <set> - CORE (hers) "
                    "or the weapon file the game loaded (P/H<w><c>); a motion that is in several files (H10:1 = H11:1 = ... = P13:1) has a "
                    "line for each file, all with one animation; name - the animation in the hero's glTF (the motion's name in the studio's "
                    "export, by its first file); src - <set>:<n>/<first>-<last>/<man>: the man's motion, the frames of its two-step cycle, whose it is");
    notes.push_back(strfmt("legs - rotation channels of bone_%02d (pelvis, the first bone both feet hang on) and ", w.sk.legs[0]) + join(legs, ", ") +
                    " only; every bone without a channel - " + join(body, ", ") + " (the root: spine at the hips), the body, arms and head - "
                    "keeps Regina's turn of that frame, not the node's rest pose; the pelvis turned so that the legs stand as in the man's "
                    "motion under her spine");
    notes.push_back("an anim: a key per key of her motion at its time (1/30 s); his cycle put on her keys by the feet's touch-downs (his as in "
                    "his own motion), so frame 0 is the same step of the same foot as hers; the cycle closed; a man's cycle: his own motion, "
                    "else one his rooms' scripts play on him, its stride " + strfmt("%.2f-%.2f", kStrideMin, kStrideMax) + " of hers (the "
                    "game moves him at her speed), else the first man's by number who has one; the women - Regina's walk and run (no anim lines)");
    notes.push_back("Regina's walk: " + join(gaits[0], "; "));
    notes.push_back("Regina's run: " + join(gaits[1], "; "));
    notes.push_back(strfmt("weapon files looked at: %d (motions 1 and 2)", nweap) +
                    (not_used.empty() ? std::string() : "; not a forward walk or run by her feet: " + join(not_used, "; ")) +
                    (crouched.empty() ? std::string() : strfmt("; crouched (her root more than %.0f mm under her CORE one's: a man's legs "
                                                               "would go under the floor), hers kept: ", kCrouch * 1000) + join(crouched, "; ")) +
                    "; her other leg cycles (backwards, hurt, turns) stay hers in this queue");
    report.push_back("play_as walks: Regina's walk " + join(counts[0], ", ") + "; run " + join(counts[1], ", ") +
                     strfmt("; %d weapon files, of their motions not a walk or run %d, crouched %d", nweap, (int)not_used.size(),
                            (int)crouched.size()));
    return !w.targets.empty();
}

bool HeroWalks::write(const HeroMan& man, const fs::path& gltf, std::vector<std::string>& lines, std::vector<std::string>& out_notes,
                      std::string& err) const {
    if (!d_ || d_->targets.empty()) return true;
    const HeroWalksData& w = *d_;
    const Library& lib = *w.lib;
    int self = -1;
    for (size_t i = 0; i < w.men.size(); i++)
        if (w.men[i].chr == man.chr) self = (int)i;
    if (self < 0) return true;
    const Pick* pk[2] = {&w.picks[0][self], &w.picks[1][self]};
    // the comments: what each gait is made of
    auto src_of = [&](const Pick& p) {
        std::string set;
        int n = 0;
        motion_place(lib.motions[p.c.motion].name, set, n);
        const int f0 = p.c.whole ? 0 : (int)floorf(p.c.a), f1 = p.c.whole ? (int)p.c.tr.keys.size() - 1 : (int)ceilf(p.c.b);
        return strfmt("%s:%d/%d-%d/%s", set.c_str(), n, f0, f1, w.men[p.from].name.c_str());
    };
    for (int g = 0; g < 2; g++) {
        const char* gn = g ? "run" : "walk";
        std::vector<std::string> on;
        for (const Target& t : w.targets)
            if (t.run == (g == 1)) on.push_back(t.name);
        if (on.empty()) continue;
        const Pick& p = *pk[g];
        if (!p.ok) {
            out_notes.push_back(strfmt("%s %s: no man's %s on the disc - Regina's", man.name.c_str(), gn, gn));
            continue;
        }
        std::string set;
        int n = 0;
        motion_place(lib.motions[p.c.motion].name, set, n);
        const int f0 = p.c.whole ? 0 : (int)floorf(p.c.a), f1 = p.c.whole ? (int)p.c.tr.keys.size() - 1 : (int)ceilf(p.c.b);
        const std::string whose = p.from == self ? "his" : w.men[p.from].name + "'s";
        out_notes.push_back(strfmt("%s %s: %s motion %d (%s), frames %d-%d%s, %s; %.0f frames a cycle, both feet up %d%%, stride %.2f m "
                                   "(hers %.2f) -> %s",
                                   man.name.c_str(), gn, set.c_str(), n,
                                   (p.played ? "a motion " + whose + " rooms' scripts play on him" : whose + " own, of a room's set").c_str(), f0, f1,
                                   p.c.whole ? "" : " of it", p.from == self ? "own" : ("from " + w.men[p.from].name).c_str(), p.c.period(),
                                   (int)lroundf(p.c.flight * 100), p.c.stride(), g ? w.gait.sr : w.gait.sw, join(on, ", ").c_str()));
    }
    if (!pk[0]->ok && !pk[1]->ok) return true;
    // the glTF as Exporter::write_model wrote it: node 0 the mesh, 1 the root, 2 + b bone b
    Gltf g;
    fs::path binp = gltf;
    binp.replace_extension(".bin");
    Bytes text;
    if (!read_file(gltf, text) || !read_file(binp, g.bin)) { err = "cannot read " + path_u8(gltf); return false; }
    try {
        g.j = json::parse(text.begin(), text.end());
    } catch (...) {
        err = "cannot read " + path_u8(gltf) + " as glTF";
        return false;
    }
    if (!g.j.contains("nodes") || !g.j["nodes"].is_array()) { err = path_u8(gltf) + " has no nodes"; return false; }
    for (int b : w.sk.legs) {
        const std::string want = strfmt("bone_%02d", b);
        if ((int)g.j["nodes"].size() <= 2 + b || g.j["nodes"][2 + b].value("name", std::string()) != want) {
            err = strfmt("its node %d is not %s", 2 + b, want.c_str());
            return false;
        }
    }
    json anims = g.j.contains("animations") ? g.j["animations"] : json::array();
    std::vector<Q> l;
    for (const Target& t : w.targets) {
        const Pick& p = *pk[t.run ? 1 : 0];
        if (!p.ok) continue;
        const int nk = (int)t.c.tr.keys.size();
        const float pt = t.c.period(), pc = p.c.period();
        std::vector<float> times(nk);
        std::vector<std::vector<float>> rot(w.sk.legs.size());
        std::vector<Q> prev(w.sk.legs.size());
        // 02.11.2026: her keys with his legs (her body, his legs), his cycle warped by the feet's touch-downs: his (measured on
        // his motion) onto hers. 02.11.2026 (cr_anim): no more rounds moving his touch-downs onto hers by the ankle on her body -
        // they put his cycle 2 frames out of step with her root's rise and fall (the planted foot 30-40 mm under the floor, then
        // over it, both feet up in a walk, the run's foot sliding); by his own touch-downs he stands as in his own walk
        for (int k = 0; k < nk; k++) {
            const float s = time_at(p.c.td, pc, phase_at(t.c.td, pt, t.c.tr.at[k]));
            legs_of(w.sk, cyc_pose(w.sk, p.c, s / pc), l);
            Pose key = t.c.tr.keys[k];
            set_legs(w.sk, key, l);
            times[k] = t.c.tr.at[k] / 30.0f;
            for (size_t j = 0; j < w.sk.legs.size(); j++) {
                Q q = key.loc[w.sk.legs[j]];
                if (k > 0 && q_dot(q, prev[j]) < 0) q = q_neg(q);
                prev[j] = q;
                rot[j].push_back(q.x);
                rot[j].push_back(q.y);
                rot[j].push_back(q.z);
                rot[j].push_back(q.w);
            }
        }
        const int input = g.acc_f(times.data(), times.size(), 1, true);
        json samplers = json::array(), channels = json::array();
        for (size_t j = 0; j < w.sk.legs.size(); j++) {
            samplers.push_back({{"input", input}, {"output", g.acc_f(rot[j].data(), nk, 4)}, {"interpolation", "LINEAR"}});
            channels.push_back({{"sampler", (int)j}, {"target", {{"node", 2 + w.sk.legs[j]}, {"path", "rotation"}}}});
        }
        anims.push_back({{"name", t.name}, {"samplers", samplers}, {"channels", channels}});
        for (const std::string& at : t.places)   // one animation, a line for every file the motion is in
            lines.push_back(strfmt("anim %d %s %s legs %s", man.v, at.c_str(), t.name.c_str(), src_of(p).c_str()));
    }
    g.j["animations"] = anims;
    if (!g.save(gltf)) { err = "cannot write " + path_u8(gltf); return false; }
    return true;
}

}  // namespace dc
