// lights.cpp - the room's lamps (lights.h)
#include "lights.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace dc {

bool RoomLight::operator==(const RoomLight& o) const {
    return type == o.type && game == o.game && on == o.on && !memcmp(pos, o.pos, sizeof pos) && !memcmp(col, o.col, sizeof col) &&
           radius == o.radius && strength == o.strength && !memcmp(dir, o.dir, sizeof dir) && yaw == o.yaw && pitch == o.pitch &&
           shape == o.shape && size == o.size && length == o.length && !memcmp(raw, o.raw, sizeof raw) && roll == o.roll &&
           beam == o.beam && angle[0] == o.angle[0] && angle[1] == o.angle[1] && soft == o.soft && area[0] == o.area[0] &&
           area[1] == o.area[1] && rot[0] == o.rot[0] && rot[1] == o.rot[1] && rot[2] == o.rot[2] && aim[0] == o.aim[0] &&
           aim[1] == o.aim[1] && from_place == o.from_place && zone == o.zone &&
           (zone != 1 || !memcmp(zbox, o.zbox, sizeof zbox)) && (zone != 2 || !memcmp(zsph, o.zsph, sizeof zsph)) && name == o.name &&
           ride == o.ride && (ride != 2 || (ride_gp == o.ride_gp && !memcmp(ride_at, o.ride_at, sizeof ride_at)));   // (S193)
}

bool lights_same(const std::vector<RoomLight>& a, const std::vector<RoomLight>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        RoomLight x = a[i];
        x.name = b[i].name;
        x.ride = b[i].ride;   // (S193)
        x.ride_gp = b[i].ride_gp;
        memcpy(x.ride_at, b[i].ride_at, sizeof x.ride_at);
        if (x != b[i]) return false;
    }
    return true;
}

bool light_studio_only(const RoomLight& L) {
    return L.type == LT_SPOT || (L.type == LT_POINT && (L.shape != 0 || L.size != 0 || L.length != 0 || L.yaw != 0 || L.pitch != 0));
}

void light_spot_axes(const RoomLight& L, float d[3], float u[3], float v[3]) {
    const float k = 3.14159265f / 180.0f, y = L.yaw * k, p = L.pitch * k, r = L.roll * k;
    d[0] = std::cos(p) * std::sin(y);
    d[1] = -std::sin(p);
    d[2] = std::cos(p) * std::cos(y);
    const float r0[3] = {std::cos(y), 0.0f, -std::sin(y)};   // level, across the way it shines
    const float v0[3] = {d[1] * r0[2] - d[2] * r0[1], d[2] * r0[0] - d[0] * r0[2], d[0] * r0[1] - d[1] * r0[0]};
    const float cr = std::cos(r), sr = std::sin(r);
    for (int i = 0; i < 3; i++) {
        u[i] = r0[i] * cr + v0[i] * sr;
        v[i] = -r0[i] * sr + v0[i] * cr;
    }
}

// ---------------------------------------------------------------- (S37i) a spot's rotation, a directional light's aim (lights.h)
namespace {

constexpr double kRad = 3.14159265358979323846 / 180.0;

double dot3(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// the frame of a spot's turn, as light_spot_axes (and the game) make it, in doubles: d the way it shines, u across its width, v
// across its height (game axes, Y down)
void turn_frame(double yaw, double pitch, double roll, double d[3], double u[3], double v[3]) {
    const double y = yaw * kRad, p = pitch * kRad, r = roll * kRad;
    d[0] = std::cos(p) * std::sin(y);
    d[1] = -std::sin(p);
    d[2] = std::cos(p) * std::cos(y);
    const double r0[3] = {std::cos(y), 0.0, -std::sin(y)};
    const double v0[3] = {d[1] * r0[2] - d[2] * r0[1], d[2] * r0[0] - d[0] * r0[2], d[0] * r0[1] - d[1] * r0[0]};
    const double cr = std::cos(r), sr = std::sin(r);
    for (int i = 0; i < 3; i++) {
        u[i] = r0[i] * cr + v0[i] * sr;
        v[i] = -r0[i] * sr + v0[i] * cr;
    }
}

// the frame of a rotation: Ry * Rz * Rx in the view's axes (Y up), its columns - where the view's X (its width), Y (its height
// up: the height is down) and Z (the way it shines) go; given in the game's axes (Y down)
void rot_frame(const float rot[3], double d[3], double u[3], double v[3]) {
    const double a = rot[0] * kRad, b = rot[1] * kRad, c = rot[2] * kRad;
    const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cc = std::cos(c), sc = std::sin(c);
    const double m[3][3] = {{cb * cc, -cb * sc * ca + sb * sa, cb * sc * sa + sb * ca},
                            {sc, cc * ca, -cc * sa},
                            {-sb * cc, sb * sc * ca + cb * sa, -sb * sc * sa + cb * ca}};
    for (int i = 0; i < 3; i++) {
        const double fy = i == 1 ? -1.0 : 1.0;   // the view's Y up, the game's down
        u[i] = fy * m[i][0];
        v[i] = -fy * m[i][1];
        d[i] = fy * m[i][2];
    }
}

// a frame's turn for the game (yaw, pitch, roll): straight up or down its yaw is 0, its roll takes it all
void frame_turn(const double d[3], const double u[3], float& yaw, float& pitch, float& roll) {
    const double h = std::sqrt(d[0] * d[0] + d[2] * d[2]);
    const double p = std::atan2(-d[1], h), y = h > 1e-9 ? std::atan2(d[0], d[2]) : 0.0;
    const double r0[3] = {std::cos(y), 0.0, -std::sin(y)};
    const double v0[3] = {std::sin(p) * std::sin(y), std::cos(p), std::sin(p) * std::cos(y)};
    const double r = std::atan2(dot3(u, v0), dot3(u, r0));
    yaw = (float)(y / kRad);
    pitch = (float)(p / kRad);
    roll = (float)(r / kRad);
}

// a frame's rotation (X and Y -180..180, Z -90..90); with Z at +-90 X and Y turn about one axis: all of it on Y
void frame_rot(const double d[3], const double u[3], const double v[3], float rot[3]) {
    double m[3][3];   // its columns in the view's axes: u, -v, d
    for (int i = 0; i < 3; i++) {
        const double fy = i == 1 ? -1.0 : 1.0;
        m[i][0] = fy * u[i];
        m[i][1] = -fy * v[i];
        m[i][2] = fy * d[i];
    }
    const double cz = std::sqrt(m[0][0] * m[0][0] + m[2][0] * m[2][0]);
    const double c = std::atan2(m[1][0], cz);
    double a = 0.0, b;
    if (cz > 1e-9) {
        a = std::atan2(-m[1][2], m[1][1]);
        b = std::atan2(-m[2][0], m[0][0]);
    } else
        b = std::atan2(m[0][2], m[2][2]);
    rot[0] = (float)(a / kRad);
    rot[1] = (float)(b / kRad);
    rot[2] = (float)(c / kRad);
}

// the way a directional light's aim shines (unit, game axes, Y down)
void aim_way(double turn, double down, double s[3]) {
    const double a = turn * kRad, b = down * kRad;
    s[0] = std::cos(b) * std::sin(a);
    s[1] = std::sin(b);
    s[2] = std::cos(b) * std::cos(a);
}

double dir_len(const RoomLight& L) {
    return std::sqrt((double)L.dir[0] * L.dir[0] + (double)L.dir[1] * L.dir[1] + (double)L.dir[2] * L.dir[2]);
}

}  // namespace

void light_spot_rot(const RoomLight& L, float rot[3]) {
    double d[3], u[3], v[3], d1[3], u1[3], v1[3];
    turn_frame(L.yaw, L.pitch, L.roll, d, u, v);
    rot_frame(L.rot, d1, u1, v1);
    if (dot3(d, d1) > 1.0 - 1e-9 && dot3(u, u1) > 1.0 - 1e-9) {   // its own: the same turn (under 0.003 degrees apart)
        const float r[3] = {L.rot[0], L.rot[1], L.rot[2]};
        memcpy(rot, r, sizeof r);
        return;
    }
    frame_rot(d, u, v, rot);
}

void light_set_rot(RoomLight& L, const float rot[3]) {
    const float r[3] = {rot[0], rot[1], rot[2]};
    double d[3], u[3], v[3];
    rot_frame(r, d, u, v);
    memcpy(L.rot, r, sizeof r);
    frame_turn(d, u, L.yaw, L.pitch, L.roll);
}

void light_set_frame(RoomLight& L, const float d[3], const float u[3]) {
    double D[3] = {d[0], d[1], d[2]}, U[3] = {u[0], u[1], u[2]};
    const double dl = std::sqrt(dot3(D, D));
    if (dl < 1e-9) return;
    for (double& x : D) x /= dl;
    const double du = dot3(D, U);
    for (int k = 0; k < 3; k++) U[k] -= D[k] * du;
    const double ul = std::sqrt(dot3(U, U));
    if (ul < 1e-9) return;
    for (double& x : U) x /= ul;
    const double V[3] = {D[1] * U[2] - D[2] * U[1], D[2] * U[0] - D[0] * U[2], D[0] * U[1] - D[1] * U[0]};   // d x u, as turn_frame has it
    float rot[3];
    frame_rot(D, U, V, rot);
    for (float& r : rot) r = std::round(r * 10.0f) / 10.0f + 0.0f;   // a tenth of a degree, never "-0"
    light_set_rot(L, rot);
}

void light_dir_aim(const RoomLight& L, float aim[2]) {
    const double len = dir_len(L);
    if (len < 1.0) {   // no way: as the studio shows it, shining down
        aim[0] = 0.0f;
        aim[1] = 90.0f;
        return;
    }
    double s[3];
    aim_way(L.aim[0], L.aim[1], s);
    bool same = true;   // its own: it gives the same dir, as light_set_dir_aim makes it (to 1 of the game's numbers)
    for (int k = 0; k < 3; k++) same = same && std::labs(std::lround(-s[k] * len) - (long)L.dir[k]) <= 1;
    if (same) {
        const float a[2] = {L.aim[0], L.aim[1]};
        memcpy(aim, a, sizeof a);
        return;
    }
    const double x = -L.dir[0] / len, y = -L.dir[1] / len, z = -L.dir[2] / len;
    aim[0] = (float)(std::atan2(x, z) / kRad);
    aim[1] = (float)(std::asin(std::min(1.0, std::max(-1.0, y))) / kRad);
}

void light_set_dir_aim(RoomLight& L, float turn, float down) {
    double len = dir_len(L), s[3];
    if (len < 1.0) len = 4096.0;
    aim_way(turn, down, s);
    for (int k = 0; k < 3; k++) {
        const long q = std::lround(-s[k] * len);
        L.dir[k] = (int)(q < -32768 ? -32768 : q > 32767 ? 32767 : q);
    }
    L.aim[0] = turn;
    L.aim[1] = down;
}

// 1 at in or nearer, 0 at out or further, smooth between (in == out: a hard edge)
static float edge_of(float a, float in, float out) {
    if (a <= in) return 1.0f;
    if (a >= out) return 0.0f;
    const float t = (out - a) / (out - in);
    return t * t * (3.0f - 2.0f * t);
}

float light_spot_at(const RoomLight& L, const float p[3]) {
    float d[3], u[3], v[3];
    light_spot_axes(L, d, u, v);
    const float q[3] = {p[0] - (float)L.pos[0], p[1] - (float)L.pos[1], p[2] - (float)L.pos[2]};
    const float z = q[0] * d[0] + q[1] * d[1] + q[2] * d[2];
    if (z <= 0.0f) return 0.0f;
    const float x = q[0] * u[0] + q[1] * u[1] + q[2] * u[2], y = q[0] * v[0] + q[1] * v[1] + q[2] * v[2];
    const float k = 3.14159265f / 180.0f;
    auto lim = [&](int i, float& in, float& out) {   // across its width (0) or height (1) at the depth z
        const float a = std::min(89.0f, std::max(1.0f, L.angle[L.beam ? i : 0]));
        const float s = std::min(a, std::max(0.0f, L.soft));
        const float h = (float)std::max(0, L.area[L.beam ? i : 0]) * 0.5f;
        out = h + z * std::tan(a * k);
        in = h + z * std::tan((a - s) * k);
    };
    float i0, o0, i1, o1;
    lim(0, i0, o0);
    if (!L.beam) return edge_of(std::sqrt(x * x + y * y), i0, o0);
    lim(1, i1, o1);
    return edge_of(std::fabs(x), i0, o0) * edge_of(std::fabs(y), i1, o1);
}

bool lights_parse(const Bytes& sec, RoomLights& out, const int centre[3]) {
    out = RoomLights();
    if (sec.size() < 36) return false;
    const int n1 = le16(&sec[0]), n2 = le16(&sec[2]);
    if (n1 > 255 || n2 > 255 || 36u + 20u * (uint32_t)(n1 + n2) > sec.size()) return false;
    out.ok = true;
    out.n1 = n1;
    out.n2 = n2;
    out.sec.assign(sec.begin(), sec.begin() + 36 + 20 * (n1 + n2));
    static const int c0[3] = {0, -2200, 0};
    const int* c = centre ? centre : c0;
    for (int i = 0; i < n1 + n2; i++) {
        const uint8_t* r = &sec[36 + 20 * i];
        RoomLight L;
        L.type = LT_POINT;
        L.game = i;
        L.on = r[3] != 0;
        for (int k = 0; k < 3; k++) { L.col[k] = r[k]; L.pos[k] = s16(r + 4 + 2 * k); }
        L.radius = s16(r + 10);
        L.strength = le16(r + 14);
        memcpy(L.raw, r, 20);
        out.list.push_back(L);
    }
    RoomLight A;   // the ambient light: always one in the table
    A.type = LT_AMBIENT;
    A.game = LG_AMBIENT;
    for (int k = 0; k < 3; k++) { A.col[k] = sec[8 + k]; A.pos[k] = c[k]; }
    out.list.push_back(A);
    // a directional light the table switches on (09.11.2026, S36, the player: "not every room needs them": one switched off
    // lights nothing in the game nor gives its moon - 13 rooms of the disc keep a vector in an off directional 1, 48 in an off
    // directional 2; lights_build keeps those bytes while no light takes the place)
    for (int d = 0; d < 2; d++) {
        RoomLight D;
        D.type = LT_DIR;
        D.game = d ? LG_DIR2 : LG_DIR1;
        D.on = (sec[6] >> d) & 1;
        for (int k = 0; k < 3; k++) {
            D.dir[k] = s16(&sec[12 + 6 * d + 2 * k]);
            D.col[k] = sec[24 + 6 * d + k];
        }
        if (!D.on) continue;
        float a[2];   // (S37i) its turn and down, from its vector
        light_dir_aim(D, a);
        D.aim[0] = a[0];
        D.aim[1] = a[1];
        D.pos[0] = c[0] + (d ? -1200 : 1200);
        D.pos[1] = c[1] - 600;
        D.pos[2] = c[2];
        out.list.push_back(D);
    }
    return true;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

Bytes lights_build(const RoomLights& g, const std::vector<RoomLight>& list, std::vector<std::string>* notes, std::vector<int>* from) {
    if (from) from->clear();
    if (!g.ok) return Bytes();
    Bytes s = g.sec;
    const int n = g.n1 + g.n2;
    std::vector<const RoomLight*> by(n, nullptr), fresh, dirs;
    int amb[3] = {0, 0, 0};
    for (auto& L : list) {
        if (light_is_lamp(L.type) && L.game >= 0 && L.game < n && !by[L.game]) by[L.game] = &L;
        else if (light_is_lamp(L.type)) fresh.push_back(&L);
        else if (L.type == LT_AMBIENT) {
            if (L.on) for (int k = 0; k < 3; k++) amb[k] += clampi(L.col[k], 0, 255);
        } else dirs.push_back(&L);
    }
    auto put_point = [](uint8_t* r, const RoomLight& L, bool set2) {
        for (int k = 0; k < 3; k++) r[k] = (uint8_t)clampi(L.col[k], 0, 255);
        r[3] = !L.on ? 0 : L.raw[3] ? L.raw[3] : set2 ? 0x41 : 1;
        for (int k = 0; k < 3; k++) put16(r + 4 + 2 * k, (uint16_t)(int16_t)clampi(L.pos[k], -32768, 32767));
        put16(r + 10, (uint16_t)(int16_t)clampi(L.radius, 1, LIGHT_REACH_MAX));
        put16(r + 14, (uint16_t)clampi(L.strength, 0, 65535));
    };
    // the game's lamps keep their numbers: written by the point light of that number, switched off when none is
    for (int i = 0; i < n; i++) {
        uint8_t* r = &s[36 + 20 * i];
        if (by[i]) put_point(r, *by[i], i >= g.n1);
        else r[3] = 0;
    }
    if (from) {
        from->assign((size_t)n, -1);
        for (int i = 0; i < n; i++)
            if (by[i]) (*from)[(size_t)i] = (int)(by[i] - list.data());
    }
    int n2 = g.n2, over = 0;
    for (const RoomLight* L : fresh) {   // the new ones at the end, in set 2
        if (g.n1 + n2 >= LIGHTS_MAX) { over++; continue; }
        uint8_t rec[20];
        memcpy(rec, L->raw, 20);
        put_point(rec, *L, true);
        s.insert(s.end(), rec, rec + 20);
        if (from) from->push_back((int)(L - list.data()));
        n2++;
    }
    put16(&s[2], (uint16_t)n2);
    if (over && notes) notes->push_back(strfmt("the table holds %d lamps: %d new lamp%s stay in lights.json only", LIGHTS_MAX, over, over == 1 ? "" : "s"));
    for (int k = 0; k < 3; k++) s[8 + k] = (uint8_t)std::min(amb[k], 255);   // the ambient lights on, summed
    // the directional lights: the table's two places - the ones from there first, then the others in turn
    const RoomLight* slot[2] = {nullptr, nullptr};
    for (const RoomLight* L : dirs) {
        if (L->game == LG_DIR1 && !slot[0]) slot[0] = L;
        else if (L->game == LG_DIR2 && !slot[1]) slot[1] = L;
    }
    int extra = 0;
    for (const RoomLight* L : dirs) {
        if (L == slot[0] || L == slot[1]) continue;
        if (!slot[0]) slot[0] = L;
        else if (!slot[1]) slot[1] = L;
        else extra++;
    }
    if (extra && notes) notes->push_back(strfmt("the table holds 2 directional lights: %d more stay%s in lights.json only", extra, extra == 1 ? "s" : ""));
    for (int d = 0; d < 2; d++) {
        const uint8_t bit = (uint8_t)(1 << d);
        if (!slot[d]) { s[6] &= (uint8_t)~bit; continue; }
        const RoomLight& L = *slot[d];
        if (L.on) s[6] |= bit;
        else s[6] &= (uint8_t)~bit;
        for (int k = 0; k < 3; k++) {
            put16(&s[12 + 6 * d + 2 * k], (uint16_t)(int16_t)clampi(L.dir[k], -32768, 32767));
            s[24 + 6 * d + k] = (uint8_t)clampi(L.col[k], 0, 255);
        }
    }
    return s;
}

static std::string hex_of(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; i++) s += strfmt("%02x", p[i]);
    return s;
}

json lights_json(const std::string& stem, const std::vector<RoomLight>& list) {
    json arr = json::array();
    for (auto& L : list) {
        json x;
        x["type"] = L.type == LT_AMBIENT ? "ambient" : L.type == LT_DIR ? "directional" : L.type == LT_SPOT ? "spot" : "point";
        if (L.game >= 0) x["game"] = L.game;
        else if (L.game == LG_AMBIENT) x["game"] = "ambient";
        else if (L.game == LG_DIR1) x["game"] = "dir1";
        else if (L.game == LG_DIR2) x["game"] = "dir2";
        x["on"] = L.on;
        x["pos"] = {L.pos[0], L.pos[1], L.pos[2]};
        x["color"] = {L.col[0], L.col[1], L.col[2]};
        if (light_is_lamp(L.type)) {
            x["radius"] = L.radius;
            x["strength"] = L.strength;
            if (L.type == LT_POINT) {
                x["shape"] = L.shape ? "capsule" : "sphere";
                x["size"] = L.size;
                x["length"] = L.length;
                x["turn"] = {L.yaw, L.pitch};
            } else {   // (S36) a spot's beam
                x["turn"] = {L.yaw, L.pitch, L.roll};
                x["rot"] = {L.rot[0], L.rot[1], L.rot[2]};   // (S37i) the studio's own (the game reads the turn)
                x["beam"] = L.beam ? "rect" : "round";
                x["angle"] = {L.angle[0], L.angle[1]};
                x["soft"] = L.soft;
                x["area"] = {L.area[0], L.area[1]};
            }
            x["raw"] = hex_of(L.raw, 20);
        } else if (L.type == LT_DIR) {
            x["dir"] = {L.dir[0], L.dir[1], L.dir[2]};
            x["aim"] = {L.aim[0], L.aim[1]};   // (S37i) the studio's own (the game reads dir)
            if (L.from_place) x["from_place"] = true;   // (S170) the studio's own; only when on (the other files stay as they are)
            if (L.zone == 1 || L.zone == 2) {   // (S173) the studio's own; only when set (the other files stay as they are)
                json z = json::object();
                if (L.zone == 1) z["box"] = json::array({L.zbox[0], L.zbox[1], L.zbox[2], L.zbox[3], L.zbox[4], L.zbox[5]});
                else z["sphere"] = json::array({L.zsph[0], L.zsph[1], L.zsph[2], L.zsph[3]});
                x["zone"] = z;
            }
        }
        if (!L.name.empty()) x["name"] = L.name;   // (S184) the studio's own
        if (L.ride == 1 && light_is_lamp(L.type)) x["ride"] = "no";   // 25.12.2026 (S193): dc_lampride.h
        if (L.ride == 2 && light_is_lamp(L.type)) x["ride"] = {{"gp", strfmt("%06X", L.ride_gp & 0x1FFFFFu)}, {"at", {L.ride_at[0], L.ride_at[1], L.ride_at[2]}}};
        arr.push_back(x);
    }
    return {{"format", "dc-lights-1"}, {"room", stem},
            {"about", "The room's lamps. pos in mm, Y down. color: the game's bytes (point and directional 128 = full, ambient 255 = "
                      "full). game: the lamp's number in the game's table (scripts move or recolour lamps by it), ambient, dir1, "
                      "dir2; none - new. radius: the reach, 1..20000. dir: the vector to the light, its length the strength. The "
                      "source - shape (sphere, capsule), size (its radius; 0 - the mod's default), length (a capsule's, its middle at "
                      "pos), turn (yaw, pitch; degrees): the game reads them for its shadows and highlights. A spot - a lamp of the "
                      "table as a point one; its beam: turn (yaw, pitch, roll; degrees: where it shines, pitch -90 down), beam "
                      "(round, rect), angle (half-angles across its width and height, 1..89; round - the first), soft (the soft "
                      "edge, degrees), area (the face it shines from, mm: width and height, round - its diameter; 0 0 - a point). "
                      "rot (a spot) and aim (a directional light: its turn and how far down it shines) are the studio's own, in "
                      "degrees: rot turns it about X, then Z, then Y (the room's axes, up positive; 0 0 0 - along +Z, X 90 - down); "
                      "the game reads turn and dir, and the studio takes them when rot or aim gives another way. "
                      "raw - the bytes not named here."},
            {"lights", arr}};
}

bool lights_from_json(const json& j, std::vector<RoomLight>& list, std::string& err) {
    list.clear();
    try {
        for (auto& x : j.at("lights")) {
            RoomLight L;
            const std::string t = x.value("type", std::string("point"));
            L.type = t == "ambient" ? LT_AMBIENT : t == "directional" ? LT_DIR : t == "spot" ? LT_SPOT : LT_POINT;
            if (x.count("game")) {
                const json& g = x["game"];
                if (g.is_number_integer()) L.game = std::max(-1, g.get<int>());
                else if (g.is_string()) {
                    const std::string s = g.get<std::string>();
                    L.game = s == "ambient" ? LG_AMBIENT : s == "dir1" ? LG_DIR1 : s == "dir2" ? LG_DIR2 : LG_NEW;
                }
            }
            L.on = x.value("on", true);
            if (x.count("name") && x["name"].is_string()) L.name = x["name"].get<std::string>();   // (S184)
            if (x.count("ride")) {   // 25.12.2026 (S193)
                const json& r = x["ride"];
                if (r.is_string() && r.get<std::string>() == "no") L.ride = 1;
                else if (r.is_object() && r.contains("gp") && r["gp"].is_string() && r.contains("at") && r["at"].is_array() && r["at"].size() == 3) {
                    try {
                        L.ride_gp = (uint32_t)std::stoul(r["gp"].get<std::string>(), nullptr, 16) & 0x1FFFFFu;
                        for (int q = 0; q < 3; q++) L.ride_at[q] = r["at"][(size_t)q].is_number() ? (int)std::lround(r["at"][(size_t)q].get<double>()) : 0;
                        L.ride = L.ride_gp ? 2 : 0;
                    } catch (...) { L.ride = 0; }
                }
            }
            if (x.count("pos")) for (int k = 0; k < 3; k++) L.pos[k] = x["pos"].at(k).get<int>();
            if (x.count("color")) for (int k = 0; k < 3; k++) L.col[k] = clampi(x["color"].at(k).get<int>(), 0, 255);
            L.radius = x.value("radius", L.radius);
            L.strength = x.value("strength", L.strength);
            L.shape = x.value("shape", std::string("sphere")) == "capsule" ? 1 : 0;
            L.size = x.value("size", 0);
            L.length = x.value("length", 0);
            if (x.count("turn")) {
                L.yaw = x["turn"].at(0).get<float>();
                L.pitch = x["turn"].at(1).get<float>();
                if (x["turn"].size() > 2) L.roll = x["turn"].at(2).get<float>();
            }
            L.beam = x.value("beam", std::string("round")) == "rect" ? 1 : 0;   // (S36) a spot
            if (x.count("angle")) {
                const json& a = x["angle"];
                L.angle[0] = std::min(89.0f, std::max(1.0f, a.at(0).get<float>()));
                L.angle[1] = a.size() > 1 ? std::min(89.0f, std::max(1.0f, a.at(1).get<float>())) : L.angle[0];
            }
            L.soft = std::min(89.0f, std::max(0.0f, x.value("soft", L.soft)));
            if (x.count("area"))
                for (int k = 0; k < 2 && k < (int)x["area"].size(); k++) L.area[k] = clampi(x["area"].at(k).get<int>(), 0, LIGHT_SPAN_MAX);
            if (x.count("dir")) for (int k = 0; k < 3; k++) L.dir[k] = x["dir"].at(k).get<int>();
            // (S37i) the studio's own rotation and aim; a file without them (older, the game's auto-types) - from turn and dir
            if (x.count("rot")) for (int k = 0; k < 3; k++) L.rot[k] = x["rot"].at(k).get<float>();
            else if (L.type == LT_SPOT) {
                float r[3];
                light_spot_rot(L, r);
                memcpy(L.rot, r, sizeof r);
            }
            if (x.count("aim")) for (int k = 0; k < 2; k++) L.aim[k] = x["aim"].at(k).get<float>();
            else if (L.type == LT_DIR) {
                float a[2];
                light_dir_aim(L, a);
                memcpy(L.aim, a, sizeof a);
            }
            L.from_place = L.type == LT_DIR && x.value("from_place", false);   // (S170)
            L.zone = 0;   // (S173) a directional's area: a box (its corners in order) or a sphere (radius 1 at least)
            if (L.type == LT_DIR && x.count("zone") && x["zone"].is_object()) {
                const json& z = x["zone"];
                if (z.count("box") && z["box"].is_array() && z["box"].size() == 6) {
                    int b[6];
                    for (int k = 0; k < 6; k++) b[k] = clampi(z["box"].at(k).get<int>(), -32768, 32767);
                    for (int k = 0; k < 3; k++) {
                        L.zbox[k] = std::min(b[k], b[k + 3]);
                        L.zbox[k + 3] = std::max(b[k], b[k + 3]);
                    }
                    L.zone = 1;
                } else if (z.count("sphere") && z["sphere"].is_array() && z["sphere"].size() == 4) {
                    for (int k = 0; k < 3; k++) L.zsph[k] = clampi(z["sphere"].at(k).get<int>(), -32768, 32767);
                    L.zsph[3] = clampi(z["sphere"].at(3).get<int>(), 1, 65535);
                    L.zone = 2;
                }
            }
            const std::string raw = x.value("raw", std::string());
            if (raw.size() == 40)
                for (int k = 0; k < 20; k++) L.raw[k] = (uint8_t)strtoul(raw.substr(k * 2, 2).c_str(), nullptr, 16);
            list.push_back(L);
        }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- the textures' emissive areas (14.12.2026, S129)
bool glow_tex(const TexGlow& g, uint16_t tpage, uint16_t clut) {
    if ((g.tpage & 0x19F) != (tpage & 0x19F)) return false;   // the page's place (x, y) and its depth
    return ((tpage >> 7) & 3) == 2 || g.clut == clut;         // a 15-bit page has no palette
}

float glow_cover(const TexGlow& g, int u, int v) { return glow_cover_at(g, (float)u + 0.5f, (float)v + 0.5f); }   // its middle

float glow_cover_at(const TexGlow& g, float px, float py) {
    // the rounded box's signed distance at the point (inside - below 0)
    const float cx = (g.rect[0] + g.rect[2]) * 0.5f, cy = (g.rect[1] + g.rect[3]) * 0.5f;
    const float hx = std::max(0.f, (g.rect[2] - g.rect[0]) * 0.5f), hy = std::max(0.f, (g.rect[3] - g.rect[1]) * 0.5f);
    const float r = std::clamp(g.round, 0.f, 1.f) * std::min(hx, hy);
    const float dx = std::fabs(px - cx) - (hx - r), dy = std::fabs(py - cy) - (hy - r);
    const float ox = std::max(dx, 0.f), oy = std::max(dy, 0.f);
    const float sd = std::sqrt(ox * ox + oy * oy) + std::min(std::max(dx, dy), 0.f) - r;
    if (g.soft > 0.f) {   // the edge fades inward over soft texels
        const float t = std::clamp(-sd / g.soft, 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    }
    return sd <= 0.f ? 1.f : 0.f;
}

// 14.12.2026 (S137, the player: "only certain lamps should glow ... pick right in the room the lamps that glow")
bool glow_on(const TexGlow& g, const GlowPoly& p) { return !g.only || std::binary_search(g.polys.begin(), g.polys.end(), p); }

int glow_class(const std::vector<TexGlow>& G, const MTri& t, bool have, const GlowPoly& p) {
    if (!(t.code & 4) || t.tpage == 0xFFFF) return 0;
    int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
    for (int c = 0; c < 3; c++) {
        u0 = std::min(u0, (int)t.v[c].u);
        u1 = std::max(u1, (int)t.v[c].u);
        v0 = std::min(v0, (int)t.v[c].v);
        v1 = std::max(v1, (int)t.v[c].v);
    }
    int r = 0, b = 0;
    for (const TexGlow& g : G) {
        if (b >= 8) break;
        if (!glow_tex(g, t.tpage, t.clut)) continue;
        b++;
        if (!(g.rect[0] < (float)(u1 + 1) && g.rect[2] > (float)u0 && g.rect[1] < (float)(v1 + 1) && g.rect[3] > (float)v0)) continue;
        if (!g.only || (have && glow_on(g, p))) return 2;
        r = 1;
    }
    return r;
}

static void glow_tidy(std::vector<GlowPoly>& v) {   // sorted, each once, kGlowPolys at most
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    if ((int)v.size() > kGlowPolys) v.resize((size_t)kGlowPolys);
}

int glow_pick(std::vector<TexGlow>& G, int op, const std::vector<GlowPolyTex>& picked, const std::vector<GlowPolyTex>& all) {
    int n = 0;
    for (TexGlow& g : G) {
        std::vector<GlowPoly> mine;   // the picked ones of its texture
        for (const GlowPolyTex& q : picked)
            if (glow_tex(g, q.tpage, q.clut)) mine.push_back(q.p);
        if (mine.empty()) continue;
        glow_tidy(mine);
        const TexGlow was = g;
        if (op == GLOW_ONLY) {
            g.only = true;
            g.polys = mine;
        } else if (op == GLOW_TOO) {
            if (g.only) {
                g.polys.insert(g.polys.end(), mine.begin(), mine.end());
                glow_tidy(g.polys);
            }
        } else if (op == GLOW_NOT) {
            if (!g.only) {   // every polygon of its texture so far: each one of the room's
                g.only = true;
                g.polys.clear();
                for (const GlowPolyTex& q : all)
                    if (glow_tex(g, q.tpage, q.clut)) g.polys.push_back(q.p);
                glow_tidy(g.polys);
            }
            g.polys.erase(std::remove_if(g.polys.begin(), g.polys.end(),
                                         [&mine](const GlowPoly& p) { return std::binary_search(mine.begin(), mine.end(), p); }),
                          g.polys.end());
        } else if (op == GLOW_ALL) {
            g.only = false;
            g.polys.clear();
        }
        n += g != was;
    }
    return n;
}

// (S137) "polys": {"gp": its group (hex, as the marks), "t": "t" | "q", "i": its record}
static std::string glow_hex(uint32_t v) {
    char b[16];
    snprintf(b, sizeof b, "%06X", v);
    return b;
}

static bool glow_poly_from(const json& e, GlowPoly& p) {
    if (!e.is_object()) return false;
    const auto g = e.find("gp"), t = e.find("t"), i = e.find("i");
    if (g == e.end() || !g->is_string() || t == e.end() || !t->is_string() || i == e.end() || !i->is_number_integer()) return false;
    const std::string s = g->get<std::string>(), q = t->get<std::string>();
    if (s.empty() || s.size() > 8 || (q != "t" && q != "q")) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    const long long n = i->get<long long>();
    if (n < 0 || n > 0xFFFF) return false;
    p.gp = (uint32_t)strtoul(s.c_str(), nullptr, 16);
    p.tq = q[0];
    p.i = (int)n;
    return true;
}

// a number of an area: to 0.01, a whole one written whole
static json glow_num(float v) {
    const double d = std::round((double)v * 100.0) / 100.0;
    if (d == std::floor(d) && std::fabs(d) < 1e6) return json((long long)d);
    return json(d);
}

static void glows_to_json(json& j, const std::vector<TexGlow>& gs) {
    if (gs.empty()) {
        j.erase("emissive");
        return;
    }
    json a = json::array();
    for (const TexGlow& g : gs) {
        json o = json::object();
        o["tpage"] = g.tpage;
        o["clut"] = g.clut;
        o["rect"] = json::array({glow_num(g.rect[0]), glow_num(g.rect[1]), glow_num(g.rect[2]), glow_num(g.rect[3])});
        o["round"] = glow_num(g.round);
        o["soft"] = glow_num(g.soft);
        o["power"] = glow_num(g.power);
        if (g.only) {   // (S137) the polygons it glows on (no "polys": every one with its texture)
            json ps = json::array();
            for (const GlowPoly& p : g.polys) {
                json e = json::object();
                e["gp"] = glow_hex(p.gp);
                e["t"] = std::string(1, p.tq);
                e["i"] = p.i;
                ps.push_back(e);
            }
            o["polys"] = ps;
        }
        a.push_back(o);
    }
    j["emissive"] = a;
}

// out of a lights.json: each area as written, its numbers kept in their bounds; past 8 of one texture, 64 of the room - left out
static std::vector<TexGlow> glows_from_json(const json& j) {
    std::vector<TexGlow> out;
    const auto it = j.find("emissive");
    if (it == j.end() || !it->is_array()) return out;
    std::map<uint32_t, int> per;   // the areas of each texture so far
    for (const json& o : *it) {
        if (!o.is_object() || (int)out.size() >= kGlowsRoom) continue;
        const auto tp = o.find("tpage"), cl = o.find("clut"), rc = o.find("rect");
        if (tp == o.end() || !tp->is_number_integer() || rc == o.end() || !rc->is_array() || rc->size() != 4) continue;
        TexGlow g;
        g.tpage = (uint16_t)(tp->get<long long>() & 0xFFFF);
        g.clut = cl != o.end() && cl->is_number_integer() ? (uint16_t)(cl->get<long long>() & 0xFFFF) : (uint16_t)0;
        bool good = true;
        for (int k = 0; k < 4 && good; k++) {
            const json& x = (*rc)[(size_t)k];
            good = x.is_number();
            const float v = good ? x.get<float>() : 0.f;
            good = good && v == v;
            g.rect[k] = good ? std::clamp(v, 0.f, 256.f) : 0.f;
        }
        if (!good) continue;
        if (g.rect[2] < g.rect[0]) std::swap(g.rect[0], g.rect[2]);
        if (g.rect[3] < g.rect[1]) std::swap(g.rect[1], g.rect[3]);
        auto num = [&o](const char* key, float lo, float hi, float& v) {
            const auto f = o.find(key);
            if (f == o.end() || !f->is_number()) return;
            const float x = f->get<float>();
            if (x == x) v = std::clamp(x, lo, hi);
        };
        num("round", 0.f, 1.f, g.round);
        num("soft", 0.f, 64.f, g.soft);
        num("power", 0.f, 4.f, g.power);
        const auto ps = o.find("polys");   // (S137) the polygons it glows on (none: every one with its texture); a wrong one left out
        if (ps != o.end() && ps->is_array()) {
            g.only = true;
            for (const json& e : *ps) {
                GlowPoly p;
                if ((int)g.polys.size() < kGlowPolys * 2 && glow_poly_from(e, p)) g.polys.push_back(p);
            }
            glow_tidy(g.polys);
        }
        const uint32_t key = ((uint32_t)(g.tpage & 0x19F) << 16) | (((g.tpage >> 7) & 3) == 2 ? 0u : (uint32_t)g.clut);
        if (per[key]++ >= kGlowsTex) continue;
        out.push_back(g);
    }
    return out;
}

// ---------------------------------------------------------------- the room's look (12.11.2026, S38h)
static double look_round(float v, double k) { return std::round((double)v * k) / k; }

// (13.12.2026, S123) only the numbers set here: a number missing follows the base of all the rooms ("v": 2 says so; the game
// reads shadow, painted, smooth and bounce as before, -1 a bounce of its own)
void look_to_json(json& j, const RoomLook& k) {
    if (!j.is_object()) return;
    glows_to_json(j, k.glow);   // (S129) its emissive areas: "emissive" beside "look" (none - no key)
    // 21.12.2026 (S178): his dynamic polygons - "dynamic": [{"gp", "t", "i"}] as "polys" of an area; none - no key (a file without
    // them keeps its bytes: the maps of it stay the game's)
    if (k.dyn.empty()) j.erase("dynamic");
    else {
        json ds = json::array();
        for (const GlowPoly& p : k.dyn) {
            json e = json::object();
            e["gp"] = glow_hex(p.gp);
            e["t"] = std::string(1, p.tq);
            e["i"] = p.i;
            ds.push_back(e);
        }
        j["dynamic"] = ds;
    }
    if (!(k.own & LK_ALL)) {
        j.erase("look");
        return;
    }
    json o = json::object();
    if (k.own & LK_SHADOW) o["shadow"] = look_round(k.shadow, 100.0);
    if (k.own & LK_PAINTED) o["painted"] = look_round(k.painted, 100.0);
    if (k.own & LK_SMOOTH) o["smooth"] = look_round(k.smooth, 1.0);
    if (k.own & LK_BOUNCE) o["bounce"] = k.bounce >= 0.f ? look_round(k.bounce, 100.0) : -1.0;
    if (k.own & LK_AMBIENT) o["ambient"] = look_round(k.ambient, 100.0);
    if (k.own & LK_BOUNCES) o["bounces"] = k.bounces >= 0.f ? (double)std::lround(k.bounces) : -1.0;   // (S153)
    if (k.own & LK_FALLOFF) o["falloff"] = look_round(k.falloff, 100.0);   // (S161)
    o["v"] = 2;
    j["look"] = o;
}

RoomLook look_from_json(const json& j) {
    RoomLook k;
    if (!j.is_object()) return k;
    k.glow = glows_from_json(j);   // (S129) a file of before has none
    const auto dy = j.find("dynamic");   // 21.12.2026 (S178): his dynamic polygons (a wrong one left out)
    if (dy != j.end() && dy->is_array()) {
        for (const json& e : *dy) {
            GlowPoly p;
            if ((int)k.dyn.size() < kDynPolys * 2 && glow_poly_from(e, p)) k.dyn.push_back(p);
        }
        std::sort(k.dyn.begin(), k.dyn.end());
        k.dyn.erase(std::unique(k.dyn.begin(), k.dyn.end()), k.dyn.end());
        if ((int)k.dyn.size() > kDynPolys) k.dyn.resize((size_t)kDynPolys);
    }
    const auto it = j.find("look");
    if (it == j.end() || !it->is_object()) return k;
    const json& o = *it;
    const auto vi = o.find("v");
    const bool v2 = vi != o.end() && vi->is_number() && vi->get<double>() >= 2.0;   // (S123) else: a file of before
    auto num = [&o](const char* key, float& out) {
        const auto f = o.find(key);
        if (f == o.end() || !f->is_number()) return false;
        const float v = f->get<float>();
        if (v != v) return false;
        out = v;
        return true;
    };
    float v = 0.f;
    if (num("shadow", v)) {
        k.shadow = std::clamp(v, 0.f, 10.f);
        if (v2 || k.shadow != 1.f) k.own |= LK_SHADOW;
    }
    if (num("painted", v)) {
        k.painted = std::clamp(v, 0.f, 1.f);
        if (v2 || k.painted != 0.f) k.own |= LK_PAINTED;
    }
    if (num("smooth", v)) {
        k.smooth = std::clamp(v, 0.f, 90.f);
        if (v2 || k.smooth != 0.f) k.own |= LK_SMOOTH;
    }
    if (num("bounce", v)) {
        k.bounce = v >= 0.f ? std::min(v, 0.95f) : -1.f;
        if (v2 || k.bounce >= 0.f) k.own |= LK_BOUNCE;
    }
    if (num("ambient", v)) {
        k.ambient = std::clamp(v, 0.f, 4.f);
        if (v2 || k.ambient != 1.f) k.own |= LK_AMBIENT;
    }
    if (num("bounces", v)) {   // (S153) how many times the light bounces (-1: the game's own)
        k.bounces = v >= 0.f ? std::min(std::round(v), 8.f) : -1.f;
        k.own |= LK_BOUNCES;
    }
    if (num("falloff", v)) {   // (S161) the lamps' falloff: 0 the game's straight line, 1 physical
        k.falloff = std::clamp(v, 0.f, 1.f);
        k.own |= LK_FALLOFF;
    }
    const RoomLook g;   // a number not set: the game's own (look_rebase gives it the base's)
    for (unsigned b = LK_SHADOW; b <= LK_FALLOFF; b <<= 1)
        if (!(k.own & b)) k.set(b, g.get(b));
    return k;
}

RoomLook look_rebase(RoomLook k, const RoomLook& base) {
    const RoomLook g;
    for (unsigned b = LK_SHADOW; b <= LK_FALLOFF; b <<= 1)
        if (!(k.own & b)) k.set(b, (base.own & b) ? base.get(b) : g.get(b));
    return k;
}

// ---------------------------------------------------------------- the lights changed outside the studio (27.12.2026, S204)
json lights_doc(const std::vector<RoomLight>& list, const RoomLook& k) {
    json j = json::object();
    j["lights"] = lights_json(std::string(), list)["lights"];
    look_to_json(j, k);
    return j;
}

void lights_number(std::vector<RoomLight>& list, int& next) {
    std::set<int> had;
    for (RoomLight& l : list)
        if (l.uid <= 0 || !had.insert(l.uid).second) had.insert(l.uid = ++next);
}

// which record of a (lamps, emissive areas of a file) each one of b is: its place in a, -1 - a new one. The cheapest way through both
// lists in their order: one kept costs how far its place went (an area - another rectangle) and the share of its other keys that differ,
// one added or deleted - a bit over a half of two with nothing in common. Another lamp of the game's table, another texture - another one
static std::vector<int> records_of(const json& a, const json& b) {
    std::vector<int> r(b.size(), -1);
    size_t lo = 0, an = a.size(), bn = b.size();
    while (lo < an && lo < bn && a[lo] == b[lo]) {   // the same ends first: an edit is of a few
        r[lo] = (int)lo;
        lo++;
    }
    while (an > lo && bn > lo && a[an - 1] == b[bn - 1]) r[--bn] = (int)--an;
    const size_t n = an - lo, m = bn - lo;
    if (!n || !m) return r;
    auto cost = [](const json& x, const json& y) {
        float all = 0.f, other = 0.f, place = 0.f;
        for (const auto& kv : x.items()) {
            const std::string& k = kv.key();
            const json& v = kv.value();
            const auto it = y.find(k);
            if (it != y.end() && *it == v) {
                all += 1.f;
                continue;
            }
            if (it != y.end() && ((k == "game" && v.is_number() && it->is_number()) || k == "tpage" || k == "clut")) return 1.f;
            if (k == "rect") place = 1.f;
            else if (k == "pos" && it != y.end() && v.size() == 3 && it->size() == 3) {
                float d = 0.f;
                for (size_t c = 0; c < 3; c++) d = std::hypot(d, v[c].get<float>() - (*it)[c].get<float>());
                place = d / (d + 1000.f);
            } else all += 1.f, other += 1.f;
        }
        for (const auto& kv : y.items())
            if (!x.contains(kv.key())) all += 1.f, other += 1.f;
        return 0.5f * place + (all > 0.f ? 0.5f * other / all : 0.f);
    };
    const float gap = 0.3f;
    std::vector<float> D((n + 1) * (m + 1), 0.f), C(n * m);
    auto at = [&](size_t i, size_t j) -> float& { return D[i * (m + 1) + j]; };
    for (size_t i = 1; i <= n; i++) at(i, 0) = gap * (float)i;
    for (size_t j = 1; j <= m; j++) at(0, j) = gap * (float)j;
    for (size_t i = 1; i <= n; i++)
        for (size_t j = 1; j <= m; j++) {
            const float c = C[(i - 1) * m + j - 1] = cost(a[lo + i - 1], b[lo + j - 1]);
            at(i, j) = std::min(at(i - 1, j - 1) + c, std::min(at(i - 1, j), at(i, j - 1)) + gap);
        }
    for (size_t i = n, j = m; i && j;) {   // back along it
        const float d = at(i, j) + 1e-4f;
        if (at(i - 1, j - 1) + C[(i - 1) * m + j - 1] <= d) {
            i--, j--;
            r[lo + j] = (int)(lo + i);
        } else if (at(i - 1, j) + gap <= d) i--;
        else j--;
    }
    return r;
}

void lights_number_as(const std::vector<RoomLight>& b, std::vector<RoomLight>& f, int& next) {
    const std::vector<int> r = records_of(lights_doc(b, RoomLook())["lights"], lights_doc(f, RoomLook())["lights"]);
    for (size_t i = 0; i < f.size(); i++) f[i].uid = r[i] >= 0 ? b[(size_t)r[i]].uid : 0;
    lights_number(f, next);
}

static json three_way(const std::string& key, const json& b, const json& m, const json& f, int& clash);

// a list of records in three states; mb, fb - which record of b each one of m and of f is
static json records_way(const json& b, const json& m, const json& f, const std::vector<int>& mb, const std::vector<int>& fb, int& clash) {
    std::vector<int> bf(b.size(), -1);
    for (size_t j = 0; j < fb.size(); j++)
        if (fb[j] >= 0) bf[(size_t)fb[j]] = (int)j;
    json r = json::array();
    for (size_t j = 0; j < m.size(); j++) {
        const int i = mb[j];
        if (i < 0) r.push_back(m[j]);   // added here
        else if (bf[(size_t)i] >= 0) r.push_back(three_way(std::string(), b[(size_t)i], m[j], f[(size_t)bf[(size_t)i]], clash));
        else if (m[j] != b[(size_t)i]) {   // deleted there, changed here: it stays
            r.push_back(m[j]);
            clash++;
        }
    }
    for (size_t j = 0; j < f.size(); j++)   // added there
        if (fb[j] < 0 && std::find(r.begin(), r.end(), f[j]) == r.end()) r.push_back(f[j]);
    return r;
}

// one thing of the file in three states: b - as the studio had it from there last, m - as it is in the studio, f - as the file has it now.
// Not changed in the studio - the file's; changed there alone - the studio's; on both sides: a record key by key, the emissive areas area
// by area, a list of polygons as a set; a number - the studio's, counted in clash
static json three_way(const std::string& key, const json& b, const json& m, const json& f, int& clash) {
    if (m == b || m == f) return f;
    if (f == b) return m;
    if ((key == "dynamic" || key == "emissive" || key == "look") && (b.is_null() || m.is_null() || f.is_null())) {   // no key - none of them
        const json none = key == "look" ? json::object() : json::array();
        return three_way(key, b.is_null() ? none : b, m.is_null() ? none : m, f.is_null() ? none : f, clash);
    }
    const bool lists = b.is_array() && m.is_array() && f.is_array();
    if (lists && key == "emissive") return records_way(b, m, f, records_of(b, m), records_of(b, f), clash);
    if (lists && (key == "polys" || key == "dynamic")) {
        const std::set<json> B(b.begin(), b.end()), M(m.begin(), m.end()), F(f.begin(), f.end());
        json r = json::array();
        for (const json& e : F)
            if (M.count(e) || !B.count(e)) r.push_back(e);   // not taken out here
        for (const json& e : M)
            if (!F.count(e) && !B.count(e)) r.push_back(e);   // put in here
        return r;
    }
    if (b.is_object() && m.is_object() && f.is_object()) {
        std::set<std::string> keys;
        for (const json* o : {&b, &m, &f})
            for (const auto& kv : o->items()) keys.insert(kv.key());
        const json none;
        auto of = [&none](const json& o, const std::string& k) -> const json& {
            const auto it = o.find(k);
            return it == o.end() ? none : *it;
        };
        json r = json::object();
        for (const std::string& k : keys) {
            const json v = three_way(k, of(b, k), of(m, k), of(f, k), clash);
            if (!v.is_null()) r[k] = v;
        }
        return r;
    }
    clash++;
    return m;
}

bool lights_follow(const std::vector<RoomLight>& b, const RoomLook& bk, const std::vector<RoomLight>& f, const RoomLook& fk, std::vector<RoomLight>& m,
                   RoomLook& mk) {
    json B = lights_doc(b, bk), M = lights_doc(m, mk), F = lights_doc(f, fk);
    if (M == B) {   // nothing changed in the studio
        m = f;
        mk = fk;
        return true;
    }
    std::map<int, int> num;   // a lamp's number -> its place in b
    for (size_t i = 0; i < b.size(); i++) num[b[i].uid] = (int)i;
    auto which = [&num](const std::vector<RoomLight>& v) {
        std::vector<int> r;
        for (const RoomLight& l : v) {
            const auto it = num.find(l.uid);
            r.push_back(l.uid > 0 && it != num.end() ? it->second : -1);
        }
        return r;
    };
    auto lamps = [](const std::vector<RoomLight>& v, const json& doc) {   // each with its number
        json a = doc["lights"];
        for (size_t i = 0; i < v.size(); i++) a[i]["uid"] = v[i].uid;
        return a;
    };
    int clash = 0;
    const json L = records_way(lamps(b, B), lamps(m, M), lamps(f, F), which(m), which(f), clash);
    for (json* o : {&B, &M, &F}) o->erase("lights");
    json r = three_way(std::string(), B, M, F, clash);
    r["lights"] = L;
    std::vector<RoomLight> v;
    std::string err;
    if (!lights_from_json(r, v, err)) return false;   // never: each part of it is of a list that read
    for (size_t i = 0; i < v.size(); i++) v[i].uid = L[i].value("uid", 0);
    m = v;
    mk = look_from_json(r);
    return clash == 0;
}

}  // namespace dc
