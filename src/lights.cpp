// lights.cpp - the room's lamps (lights.h)
#include "lights.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace dc {

bool RoomLight::operator==(const RoomLight& o) const {
    return type == o.type && game == o.game && on == o.on && !memcmp(pos, o.pos, sizeof pos) && !memcmp(col, o.col, sizeof col) &&
           radius == o.radius && strength == o.strength && !memcmp(dir, o.dir, sizeof dir) && yaw == o.yaw && pitch == o.pitch &&
           shape == o.shape && size == o.size && length == o.length && !memcmp(raw, o.raw, sizeof raw) && roll == o.roll &&
           beam == o.beam && angle[0] == o.angle[0] && angle[1] == o.angle[1] && soft == o.soft && area[0] == o.area[0] &&
           area[1] == o.area[1] && rot[0] == o.rot[0] && rot[1] == o.rot[1] && rot[2] == o.rot[2] && aim[0] == o.aim[0] &&
           aim[1] == o.aim[1];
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
        }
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

// ---------------------------------------------------------------- the room's look (12.11.2026, S38h)
static double look_round(float v, double k) { return std::round((double)v * k) / k; }

void look_to_json(json& j, const RoomLook& k) {
    if (!j.is_object()) return;
    if (k.is_default()) {
        j.erase("look");
        return;
    }
    json o = json::object();
    o["shadow"] = look_round(k.shadow, 100.0);
    o["painted"] = look_round(k.painted, 100.0);
    o["smooth"] = look_round(k.smooth, 1.0);
    if (k.bounce >= 0.f) o["bounce"] = look_round(k.bounce, 100.0);
    j["look"] = o;
}

RoomLook look_from_json(const json& j) {
    RoomLook k;
    if (!j.is_object()) return k;
    const auto it = j.find("look");
    if (it == j.end() || !it->is_object()) return k;
    const json& o = *it;
    auto num = [&o](const char* key, float def) {
        const auto f = o.find(key);
        if (f == o.end() || !f->is_number()) return def;
        const float v = f->get<float>();
        return v == v ? v : def;
    };
    k.shadow = std::clamp(num("shadow", 1.f), 0.f, 10.f);
    k.painted = std::clamp(num("painted", 0.f), 0.f, 1.f);
    k.smooth = std::clamp(num("smooth", 0.f), 0.f, 90.f);
    const float b = num("bounce", -1.f);
    k.bounce = b >= 0.f ? std::min(b, 0.95f) : -1.f;
    return k;
}

}  // namespace dc
