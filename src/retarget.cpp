// 12.11.2026 (S43): a model with a skeleton of its own put on the game's bones (retarget.h). Read as the game reads it
// (dc_meshrep.cpp: a glTF's skin at its nodes' pose, an FBX's clusters with the game's ufbx options, v = 1 - v); the whole
// model turned by Horn's quaternion of its taken joints against the game's bones, then each limb of the game, parents first,
// turned about its joint to point as the game's (rounds until nothing turns); weights to the game's bones, the 4 heaviest;
// written as the studio's Export lays out a character (node 0 the mesh with its skin, node 1 "root", the bones by the game's
// names). An FBX gives a vertex a corner: the equal ones are made one.
#include "retarget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>

#include "../deps/ufbx/ufbx.h"
#include "gltf.h"
#include "gltf_read.h"
#include "meshsig.h"

namespace dc {

namespace {

// ---------------------------------------------------------------- maths
struct M4 { float m[16]; };   // by columns, as glTF
M4 m4id() { M4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.f; return r; }
M4 m4mul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0.f;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
M4 m4trs(const float t[3], const float q[4], const float s[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    M4 r = m4id();
    r.m[0] = (1 - 2 * (y * y + z * z)) * s[0]; r.m[1] = (2 * (x * y + z * w)) * s[0]; r.m[2] = (2 * (x * z - y * w)) * s[0];
    r.m[4] = (2 * (x * y - z * w)) * s[1]; r.m[5] = (1 - 2 * (x * x + z * z)) * s[1]; r.m[6] = (2 * (y * z + x * w)) * s[1];
    r.m[8] = (2 * (x * z + y * w)) * s[2]; r.m[9] = (2 * (y * z - x * w)) * s[2]; r.m[10] = (1 - 2 * (x * x + y * y)) * s[2];
    r.m[12] = t[0]; r.m[13] = t[1]; r.m[14] = t[2];
    return r;
}
void m4pt(const M4& a, const float* p, float* o) {
    for (int r = 0; r < 3; r++) o[r] = a.m[r] * p[0] + a.m[4 + r] * p[1] + a.m[8 + r] * p[2] + a.m[12 + r];
}
void m4dir(const M4& a, const float* n, float* o) {
    for (int r = 0; r < 3; r++) o[r] = a.m[r] * n[0] + a.m[4 + r] * n[1] + a.m[8 + r] * n[2];
}

struct V3 { float x = 0, y = 0, z = 0; };
V3 v3(const float* p) { return V3{p[0], p[1], p[2]}; }
V3 operator+(V3 a, V3 b) { return V3{a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return V3{a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(float s, V3 a) { return V3{s * a.x, s * a.y, s * a.z}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return V3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(V3 a) { return sqrtf(dot(a, a)); }
V3 unit(V3 a) { const float l = len(a); return l > 1e-12f ? (1.f / l) * a : V3{}; }

struct Af {   // x -> r x + t (r by rows)
    float r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    V3 t;
};
V3 af_dir(const Af& a, V3 v) {
    return V3{a.r[0] * v.x + a.r[1] * v.y + a.r[2] * v.z, a.r[3] * v.x + a.r[4] * v.y + a.r[5] * v.z,
              a.r[6] * v.x + a.r[7] * v.y + a.r[8] * v.z};
}
V3 af_pt(const Af& a, V3 v) { return af_dir(a, v) + a.t; }
Af af_mul(const Af& a, const Af& b) {   // b, then a
    Af o;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) o.r[i * 3 + k] = a.r[i * 3] * b.r[k] + a.r[i * 3 + 1] * b.r[3 + k] + a.r[i * 3 + 2] * b.r[6 + k];
    o.t = af_pt(a, b.t);
    return o;
}
Af af_about(const float R[9], V3 from, V3 to) {   // x -> R (x - from) + to
    Af o;
    memcpy(o.r, R, sizeof o.r);
    o.t = to - af_dir(o, from);
    return o;
}
void quat_rows(double w, double x, double y, double z, float R[9]) {
    const double n = sqrt(w * w + x * x + y * y + z * z);
    if (n < 1e-12) {
        const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(R, I, sizeof I);
        return;
    }
    w /= n; x /= n; y /= n; z /= n;
    R[0] = (float)(1 - 2 * (y * y + z * z)); R[1] = (float)(2 * (x * y - z * w)); R[2] = (float)(2 * (x * z + y * w));
    R[3] = (float)(2 * (x * y + z * w)); R[4] = (float)(1 - 2 * (x * x + z * z)); R[5] = (float)(2 * (y * z - x * w));
    R[6] = (float)(2 * (x * z - y * w)); R[7] = (float)(2 * (y * z + x * w)); R[8] = (float)(1 - 2 * (x * x + y * y));
}
// the shortest turn from the direction a to b (both unit)
void arc(V3 a, V3 b, float R[9]) {
    const float c = dot(a, b);
    if (c < -0.99999f) {   // half a turn about a line across a
        V3 u = cross(a, V3{0, 0, 1});
        if (len(u) < 1e-3f) u = cross(a, V3{1, 0, 0});
        u = unit(u);
        const float k[3] = {u.x, u.y, u.z};
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) R[i * 3 + j] = 2.f * k[i] * k[j] - (i == j ? 1.f : 0.f);
        return;
    }
    const V3 v = cross(a, b);
    const float K[9] = {0, -v.z, v.y, v.z, 0, -v.x, -v.y, v.x, 0};
    const float f = 1.f / (1.f + c);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            float kk = 0.f;
            for (int q = 0; q < 3; q++) kk += K[i * 3 + q] * K[q * 3 + j];
            R[i * 3 + j] = (i == j ? 1.f : 0.f) + K[i * 3 + j] + f * kk;
        }
}
// the eigen values and vectors (columns of v) of a symmetric 4x4 (Jacobi)
void jacobi4(double a[4][4], double d[4], double v[4][4]) {
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++) v[i][k] = i == k ? 1.0 : 0.0;
    for (int sweep = 0; sweep < 60; sweep++) {
        double off = 0;
        for (int p = 0; p < 3; p++)
            for (int q = p + 1; q < 4; q++) off += a[p][q] * a[p][q];
        if (off < 1e-24) break;
        for (int p = 0; p < 3; p++)
            for (int q = p + 1; q < 4; q++) {
                if (fabs(a[p][q]) < 1e-30) continue;
                const double th = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                const double t = (th >= 0 ? 1.0 : -1.0) / (fabs(th) + sqrt(th * th + 1.0));
                const double c = 1.0 / sqrt(t * t + 1.0), s = t * c;
                for (int k = 0; k < 4; k++) {
                    const double kp = a[k][p], kq = a[k][q];
                    a[k][p] = c * kp - s * kq;
                    a[k][q] = s * kp + c * kq;
                }
                for (int k = 0; k < 4; k++) {
                    const double pk = a[p][k], qk = a[q][k];
                    a[p][k] = c * pk - s * qk;
                    a[q][k] = s * pk + c * qk;
                }
                for (int k = 0; k < 4; k++) {
                    const double kp = v[k][p], kq = v[k][q];
                    v[k][p] = c * kp - s * kq;
                    v[k][q] = s * kp + c * kq;
                }
            }
    }
    for (int i = 0; i < 4; i++) d[i] = a[i][i];
}
// the turn that best takes the points f to g, weighted (Horn's quaternion), and their weighted middles
bool horn(const std::vector<V3>& f, const std::vector<V3>& g, const std::vector<float>& w, float R[9], V3& cf, V3& cg) {
    if (f.size() < 3) return false;
    double sw = 0, mf[3] = {0, 0, 0}, mg[3] = {0, 0, 0};
    for (size_t i = 0; i < f.size(); i++) {
        sw += w[i];
        mf[0] += w[i] * f[i].x; mf[1] += w[i] * f[i].y; mf[2] += w[i] * f[i].z;
        mg[0] += w[i] * g[i].x; mg[1] += w[i] * g[i].y; mg[2] += w[i] * g[i].z;
    }
    if (sw <= 0) return false;
    for (int c = 0; c < 3; c++) { mf[c] /= sw; mg[c] /= sw; }
    cf = V3{(float)mf[0], (float)mf[1], (float)mf[2]};
    cg = V3{(float)mg[0], (float)mg[1], (float)mg[2]};
    double S[3][3] = {};
    for (size_t i = 0; i < f.size(); i++) {
        const double a[3] = {f[i].x - mf[0], f[i].y - mf[1], f[i].z - mf[2]}, b[3] = {g[i].x - mg[0], g[i].y - mg[1], g[i].z - mg[2]};
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) S[r][c] += w[i] * a[r] * b[c];
    }
    double N[4][4] = {
        {S[0][0] + S[1][1] + S[2][2], S[1][2] - S[2][1], S[2][0] - S[0][2], S[0][1] - S[1][0]},
        {S[1][2] - S[2][1], S[0][0] - S[1][1] - S[2][2], S[0][1] + S[1][0], S[2][0] + S[0][2]},
        {S[2][0] - S[0][2], S[0][1] + S[1][0], -S[0][0] + S[1][1] - S[2][2], S[1][2] + S[2][1]},
        {S[0][1] - S[1][0], S[2][0] + S[0][2], S[1][2] + S[2][1], -S[0][0] - S[1][1] + S[2][2]}};
    double d[4], V[4][4];
    jacobi4(N, d, V);
    int k = 0;
    for (int i = 1; i < 4; i++)
        if (d[i] > d[k]) k = i;
    quat_rows(V[0][k], V[1][k], V[2][k], V[3][k], R);
    return true;
}

void inf_add(std::array<RtInf, 8>& a, int j, float w) {   // the same joint once; full - the lightest goes
    if (w <= 0.f) return;
    for (auto& e : a)
        if (e.w > 0.f && e.j == j) { e.w += w; return; }
    for (auto& e : a)
        if (e.w <= 0.f) { e.j = j; e.w = w; return; }
    RtInf* lo = &a[0];
    for (auto& e : a)
        if (e.w < lo->w) lo = &e;
    if (lo->w < w) { lo->j = j; lo->w = w; }
}

std::string uri_dec(const std::string& s) {   // %20 and the like
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            u += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else {
            u += s[i];
        }
    }
    return u;
}
void b64dec(const std::string& s, size_t from, Bytes& out) {
    out.clear();
    int val = 0, bits = -8;
    for (size_t i = from; i < s.size(); i++) {
        const char c = s[i];
        int d;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+' || c == '-') d = 62;
        else if (c == '/' || c == '_') d = 63;
        else if (c == '=') break;
        else continue;
        val = ((val << 6) | d) & 0xFFFFF;
        bits += 6;
        if (bits >= 0) {
            out.push_back((uint8_t)((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
}

// ---------------------------------------------------------------- glTF, GLB
bool read_gltf(const fs::path& file, RtModel& m, std::string& err) {
    GDoc d;
    if (!d.load(file, err)) return false;
    try {
        const json& j = d.j;
        const size_t n = j.count("nodes") && j["nodes"].is_array() ? j["nodes"].size() : 0;
        std::vector<M4> L(n, m4id()), W(n, m4id());
        std::vector<int> parent(n, -1);
        for (size_t i = 0; i < n; i++) {
            const json& nd = j["nodes"][i];
            if (nd.count("matrix") && nd["matrix"].size() == 16) {
                for (int k = 0; k < 16; k++) L[i].m[k] = nd["matrix"][(size_t)k].get<float>();
            } else {
                float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
                if (nd.count("translation") && nd["translation"].size() == 3) for (int k = 0; k < 3; k++) t[k] = nd["translation"][(size_t)k].get<float>();
                if (nd.count("rotation") && nd["rotation"].size() == 4) for (int k = 0; k < 4; k++) q[k] = nd["rotation"][(size_t)k].get<float>();
                if (nd.count("scale") && nd["scale"].size() == 3) for (int k = 0; k < 3; k++) s[k] = nd["scale"][(size_t)k].get<float>();
                L[i] = m4trs(t, q, s);
            }
            if (nd.count("children"))
                for (auto& c : nd["children"]) {
                    const int ci = c.get<int>();
                    if (ci >= 0 && (size_t)ci < n) parent[(size_t)ci] = (int)i;
                }
        }
        std::vector<char> done(n, 0);
        for (size_t i = 0; i < n; i++) {
            std::vector<int> chain;
            for (int k = (int)i; k >= 0 && !done[(size_t)k] && chain.size() < 256; k = parent[(size_t)k]) chain.push_back(k);
            for (size_t c = chain.size(); c-- > 0;) {
                const int k = chain[c], p = parent[(size_t)k];
                W[(size_t)k] = p >= 0 ? m4mul(W[(size_t)p], L[(size_t)k]) : L[(size_t)k];
                done[(size_t)k] = 1;
            }
        }
        // the joints: the nodes a skin names (no skin: every node)
        std::vector<int> jix(n, -1);
        bool skins = false;
        if (j.count("skins") && j["skins"].is_array())
            for (auto& s : j["skins"])
                if (s.count("joints"))
                    for (auto& jn : s["joints"]) {
                        const int k = jn.get<int>();
                        if (k >= 0 && (size_t)k < n) { jix[(size_t)k] = 0; skins = true; }
                    }
        for (size_t i = 0; i < n; i++) {
            if (skins && jix[i] < 0) continue;
            RtJoint jt;
            jt.key = j["nodes"][i].value("name", std::string());
            jt.name = jt.key.empty() ? strfmt("(node %d)", (int)i) : jt.key;
            for (int c = 0; c < 3; c++) jt.p[c] = W[i].m[12 + c];
            jix[i] = (int)m.joints.size();
            m.joints.push_back(jt);
        }
        auto joint_up = [&](int k) {   // the joint at or above a node (-1: none)
            for (int g = 0; k >= 0 && (size_t)k < n && g < 256; k = parent[(size_t)k], g++)
                if (jix[(size_t)k] >= 0) return jix[(size_t)k];
            return -1;
        };
        for (size_t i = 0; i < n; i++)
            if (jix[i] >= 0) m.joints[(size_t)jix[i]].parent = joint_up(parent[i]);
        // the materials: the base colour and its picture (the game's), else the diffuse of the old specular-glossiness
        std::map<int, int> matmap;
        auto material = [&](int gi) {
            auto it = matmap.find(gi);
            if (it != matmap.end()) return it->second;
            RtMat mt;
            const json* ma = j.count("materials") && gi >= 0 && gi < (int)j["materials"].size() ? &j["materials"][(size_t)gi] : nullptr;
            if (ma) {
                mt.name = ma->value("name", std::string());
                const std::string am = ma->value("alphaMode", std::string("OPAQUE"));
                mt.alpha = am == "MASK" ? 1 : am == "BLEND" ? 2 : 0;
                mt.cutoff = ma->value("alphaCutoff", 0.5f);
                mt.two_sided = ma->value("doubleSided", false);
                int tex = -1;
                if (ma->count("pbrMetallicRoughness")) {
                    const json& pbr = (*ma)["pbrMetallicRoughness"];
                    if (pbr.count("baseColorFactor") && pbr["baseColorFactor"].size() == 4)
                        for (int k = 0; k < 4; k++) mt.col[k] = pbr["baseColorFactor"][(size_t)k].get<float>();
                    if (pbr.count("baseColorTexture")) tex = pbr["baseColorTexture"].value("index", -1);
                }
                if (tex < 0 && ma->count("extensions") && (*ma)["extensions"].count("KHR_materials_pbrSpecularGlossiness")) {
                    const json& sg = (*ma)["extensions"]["KHR_materials_pbrSpecularGlossiness"];
                    if (sg.count("diffuseFactor") && sg["diffuseFactor"].size() == 4)
                        for (int k = 0; k < 4; k++) mt.col[k] = sg["diffuseFactor"][(size_t)k].get<float>();
                    if (sg.count("diffuseTexture")) tex = sg["diffuseTexture"].value("index", -1);
                }
                const json* tx = tex >= 0 && j.count("textures") && tex < (int)j["textures"].size() ? &j["textures"][(size_t)tex] : nullptr;
                const int src = tx ? tx->value("source", -1) : -1;
                if (src >= 0 && j.count("images") && src < (int)j["images"].size()) {
                    const json& im = j["images"][(size_t)src];
                    const std::string uri = im.value("uri", std::string());
                    if (uri.rfind("data:", 0) == 0) {
                        const size_t c = uri.find(',');
                        if (c != std::string::npos) b64dec(uri, c + 1, mt.img);
                    } else if (!uri.empty()) {
                        mt.img_path = file.parent_path() / u8path(uri_dec(uri));
                    } else if (im.count("bufferView") && j.count("bufferViews")) {
                        const int bv = im["bufferView"].get<int>();
                        if (bv >= 0 && bv < (int)j["bufferViews"].size()) {
                            const json& v = j["bufferViews"][(size_t)bv];
                            const int bi = v.value("buffer", 0);
                            const size_t o = v.value("byteOffset", (size_t)0), l = v.value("byteLength", (size_t)0);
                            if (bi >= 0 && bi < (int)d.buffers.size() && o + l <= d.buffers[(size_t)bi].size())
                                mt.img.assign(d.buffers[(size_t)bi].begin() + (long long)o, d.buffers[(size_t)bi].begin() + (long long)(o + l));
                        }
                    }
                }
            }
            const int k = (int)m.mats.size();
            m.mats.push_back(std::move(mt));
            matmap[gi] = k;
            return k;
        };
        for (size_t i = 0; i < n; i++) {
            const json& nd = j["nodes"][i];
            if (!nd.count("mesh")) continue;
            const int mi = nd["mesh"].get<int>();
            if (!j.count("meshes") || mi < 0 || mi >= (int)j["meshes"].size()) continue;
            const json& mesh = j["meshes"][(size_t)mi];
            const int si = nd.value("skin", -1);
            const json* skin = si >= 0 && j.count("skins") && si < (int)j["skins"].size() ? &j["skins"][(size_t)si] : nullptr;
            std::vector<int> jj;
            std::vector<M4> jm;
            if (skin && skin->count("joints")) {
                std::vector<float> ibm;
                int nc = 0;
                const bool have_ibm = skin->count("inverseBindMatrices") && d.floats((*skin)["inverseBindMatrices"].get<int>(), ibm, nc) && nc == 16;
                const json& joints = (*skin)["joints"];
                for (size_t k = 0; k < joints.size(); k++) {
                    const int jn = joints[k].get<int>();
                    const bool ok = jn >= 0 && (size_t)jn < n;
                    jj.push_back(ok ? jix[(size_t)jn] : -1);
                    M4 ib = m4id();
                    if (have_ibm && (k + 1) * 16 <= ibm.size()) memcpy(ib.m, &ibm[k * 16], sizeof ib.m);
                    jm.push_back(ok ? m4mul(W[(size_t)jn], ib) : m4id());
                }
            }
            const int rigid = joint_up((int)i);
            if (!mesh.count("primitives")) continue;
            for (auto& pr : mesh["primitives"]) {
                if (pr.value("mode", 4) != 4 || !pr.count("attributes")) continue;
                const json& at = pr["attributes"];
                std::vector<float> P, N, T, C, J0, W0, J1, W1, I;
                int ncP = 0, ncN = 0, ncT = 0, ncC = 0, ncJ0 = 0, ncW0 = 0, ncJ1 = 0, ncW1 = 0, ncI = 0;
                if (!at.count("POSITION") || !d.floats(at["POSITION"].get<int>(), P, ncP) || ncP != 3) continue;
                if (at.count("NORMAL")) d.floats(at["NORMAL"].get<int>(), N, ncN);
                if (at.count("TEXCOORD_0")) d.floats(at["TEXCOORD_0"].get<int>(), T, ncT);
                if (at.count("COLOR_0")) d.floats(at["COLOR_0"].get<int>(), C, ncC);
                const bool sk = !jm.empty() && at.count("JOINTS_0") && at.count("WEIGHTS_0") && d.floats(at["JOINTS_0"].get<int>(), J0, ncJ0) &&
                                ncJ0 == 4 && d.floats(at["WEIGHTS_0"].get<int>(), W0, ncW0) && ncW0 == 4;
                const bool sk1 = sk && at.count("JOINTS_1") && at.count("WEIGHTS_1") && d.floats(at["JOINTS_1"].get<int>(), J1, ncJ1) &&
                                 ncJ1 == 4 && d.floats(at["WEIGHTS_1"].get<int>(), W1, ncW1) && ncW1 == 4;
                RtPrim p;
                p.mat = material(pr.value("material", -1));
                const size_t nv = P.size() / 3;
                for (size_t v = 0; v < nv; v++) {
                    const float* pp = &P[v * 3];
                    float nn[3] = {0, 1, 0}, op[3] = {0, 0, 0}, on[3] = {0, 0, 0};
                    if (ncN == 3 && N.size() >= v * 3 + 3) { nn[0] = N[v * 3]; nn[1] = N[v * 3 + 1]; nn[2] = N[v * 3 + 2]; }
                    std::array<RtInf, 8> inf{};
                    float ws = 0.f;
                    auto take = [&](const std::vector<float>& JJ, const std::vector<float>& WW) {
                        if (JJ.size() < v * 4 + 4 || WW.size() < v * 4 + 4) return;
                        for (int k = 0; k < 4; k++) {
                            const float w = WW[v * 4 + (size_t)k];
                            const int ji = (int)JJ[v * 4 + (size_t)k];
                            if (w <= 0.f || ji < 0 || ji >= (int)jm.size()) continue;
                            float tp[3], tn[3];
                            m4pt(jm[(size_t)ji], pp, tp);
                            m4dir(jm[(size_t)ji], nn, tn);
                            for (int c = 0; c < 3; c++) { op[c] += w * tp[c]; on[c] += w * tn[c]; }
                            ws += w;
                            inf_add(inf, jj[(size_t)ji], w);
                        }
                    };
                    if (sk) take(J0, W0);
                    if (sk1) take(J1, W1);
                    if (ws > 0.f) {
                        for (int c = 0; c < 3; c++) { op[c] /= ws; on[c] /= ws; }
                        m.skinned = true;
                    } else {   // no weight: with its node (the game would put it at the origin)
                        m4pt(W[i], pp, op);
                        m4dir(W[i], nn, on);
                        inf = std::array<RtInf, 8>{};
                        inf[0].j = rigid;
                        inf[0].w = 1.f;
                    }
                    const float ln = sqrtf(on[0] * on[0] + on[1] * on[1] + on[2] * on[2]);
                    if (ln > 1e-8f) for (int c = 0; c < 3; c++) on[c] /= ln;
                    for (int c = 0; c < 3; c++) { p.pos.push_back(op[c]); p.nrm.push_back(on[c]); }
                    p.uv.push_back(ncT == 2 && T.size() >= v * 2 + 2 ? T[v * 2] : 0.f);
                    p.uv.push_back(ncT == 2 && T.size() >= v * 2 + 2 ? T[v * 2 + 1] : 0.f);
                    if (ncC >= 3 && C.size() >= v * (size_t)ncC + 3) {
                        for (int c = 0; c < 3; c++) p.col.push_back(C[v * (size_t)ncC + (size_t)c]);
                        p.col.push_back(ncC == 4 ? C[v * 4 + 3] : 1.f);
                    }
                    p.inf.push_back(inf);
                }
                if (!p.col.empty() && p.col.size() != nv * 4) p.col.clear();
                if (pr.count("indices") && d.floats(pr["indices"].get<int>(), I, ncI) && ncI == 1) {
                    for (size_t k = 0; k + 2 < I.size(); k += 3) {
                        const uint32_t a = (uint32_t)I[k], b = (uint32_t)I[k + 1], c = (uint32_t)I[k + 2];
                        if (a < nv && b < nv && c < nv) { p.idx.push_back(a); p.idx.push_back(b); p.idx.push_back(c); }
                    }
                } else {
                    for (uint32_t k = 0; k + 2 < (uint32_t)nv; k += 3) { p.idx.push_back(k); p.idx.push_back(k + 1); p.idx.push_back(k + 2); }
                }
                if (!p.idx.empty()) m.prims.push_back(std::move(p));
            }
        }
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

// ---------------------------------------------------------------- FBX, OBJ (ufbx, the game's options)
std::string ustr(const ufbx_string& s) { return std::string(s.data ? s.data : "", s.data ? s.length : 0); }
std::string ukey(const ufbx_string& s) {   // as the game compares it: after its last '|' or ':'
    std::string t = ustr(s);
    const size_t p = t.find_last_of("|:");
    return p == std::string::npos ? t : t.substr(p + 1);
}
// the picture of a material as the game finds it: the bytes in the file, else the path from the model, else the name next to it
bool fbx_tex(const ufbx_texture* tx, const fs::path& dir, RtMat& r) {
    if (!tx) return false;
    if (tx->content.size) {
        const uint8_t* b = (const uint8_t*)tx->content.data;
        r.img.assign(b, b + tx->content.size);
        return true;
    }
    std::error_code ec;
    const ufbx_string* names[3] = {&tx->relative_filename, &tx->filename, &tx->absolute_filename};
    for (const ufbx_string* s : names) {
        if (!s->length) continue;
        std::string w = ustr(*s);
        for (auto& c : w) if (c == '/') c = '\\';
        const size_t sl = w.find_last_of('\\');
        const fs::path cands[2] = {(w.size() > 1 && w[1] == ':') ? u8path(w) : dir / u8path(w), dir / u8path(sl == std::string::npos ? w : w.substr(sl + 1))};
        for (const fs::path& c : cands)
            if (fs::is_regular_file(c, ec)) { r.img_path = c; return true; }
    }
    return false;
}

// the vertices of equal data (place, normal, uv, colour, joints) made one, the indices to it (ufbx gives one a corner)
void weld(RtPrim& p) {
    const size_t nv = p.pos.size() / 3;
    if (p.nrm.size() != nv * 3 || p.uv.size() != nv * 2 || p.inf.size() != nv) return;
    const bool col = p.col.size() == nv * 4;
    std::unordered_map<std::string, uint32_t> seen;
    seen.reserve(nv);
    std::vector<uint32_t> to(nv);
    RtPrim q;
    q.mat = p.mat;
    std::string key;
    for (size_t v = 0; v < nv; v++) {
        key.assign((const char*)&p.pos[v * 3], 12);
        key.append((const char*)&p.nrm[v * 3], 12);
        key.append((const char*)&p.uv[v * 2], 8);
        if (col) key.append((const char*)&p.col[v * 4], 16);
        key.append((const char*)p.inf[v].data(), sizeof(p.inf[v]));
        const auto it = seen.emplace(key, (uint32_t)(q.pos.size() / 3));
        to[v] = it.first->second;
        if (!it.second) continue;
        q.pos.insert(q.pos.end(), p.pos.begin() + (std::ptrdiff_t)(v * 3), p.pos.begin() + (std::ptrdiff_t)(v * 3 + 3));
        q.nrm.insert(q.nrm.end(), p.nrm.begin() + (std::ptrdiff_t)(v * 3), p.nrm.begin() + (std::ptrdiff_t)(v * 3 + 3));
        q.uv.insert(q.uv.end(), p.uv.begin() + (std::ptrdiff_t)(v * 2), p.uv.begin() + (std::ptrdiff_t)(v * 2 + 2));
        if (col) q.col.insert(q.col.end(), p.col.begin() + (std::ptrdiff_t)(v * 4), p.col.begin() + (std::ptrdiff_t)(v * 4 + 4));
        q.inf.push_back(p.inf[v]);
    }
    q.idx = std::move(p.idx);
    for (auto& i : q.idx) i = i < nv ? to[i] : 0;
    p = std::move(q);
}

bool read_fbx(const fs::path& file, RtModel& m, std::string& err) {
    ufbx_load_opts o = {};
    o.target_axes = ufbx_axes_right_handed_y_up;
    o.target_unit_meters = 1.0f;
    o.generate_missing_normals = true;
    o.load_external_files = true;
    o.ignore_missing_external_files = true;
    o.obj_search_mtl_by_filename = true;
    ufbx_error ue;
    const std::string u8 = path_u8(file);
    ufbx_scene* sc = ufbx_load_file(u8.c_str(), &o, &ue);
    if (!sc) { err = ustr(ue.description); return false; }
    const size_t n = sc->nodes.count;
    std::vector<int> jix(n, -1);
    bool skins = false;
    for (size_t s = 0; s < sc->skin_deformers.count; s++) {
        const ufbx_skin_deformer* sk = sc->skin_deformers.data[s];
        for (size_t c = 0; c < sk->clusters.count; c++) {
            const ufbx_node* b = sk->clusters.data[c]->bone_node;
            if (b && b->typed_id < n) { jix[b->typed_id] = 0; skins = true; }
        }
    }
    for (size_t i = 0; i < n; i++) {   // the skeleton's other bones too (ends, twists: for the hierarchy); no skin - every node
        const ufbx_node* nd = sc->nodes.data[i];
        if (!nd->is_root && (nd->bone || !skins)) jix[i] = 0;
    }
    for (size_t i = 0; i < n; i++) {
        if (jix[i] < 0) continue;
        const ufbx_node* nd = sc->nodes.data[i];
        RtJoint jt;
        jt.key = ukey(nd->name);
        jt.name = nd->name.length ? ustr(nd->name) : strfmt("(node %d)", (int)i);
        const ufbx_vec3 t = nd->node_to_world.cols[3];
        jt.p[0] = (float)t.x; jt.p[1] = (float)t.y; jt.p[2] = (float)t.z;
        jix[i] = (int)m.joints.size();
        m.joints.push_back(jt);
    }
    auto joint_up = [&](const ufbx_node* nd) {   // the joint at or above a node (-1: none)
        for (int g = 0; nd && g < 256; nd = nd->parent, g++)
            if (nd->typed_id < n && jix[nd->typed_id] >= 0) return jix[nd->typed_id];
        return -1;
    };
    for (size_t i = 0; i < n; i++)
        if (jix[i] >= 0) m.joints[(size_t)jix[i]].parent = joint_up(sc->nodes.data[i]->parent);
    std::unordered_map<const ufbx_material*, int> mats;
    auto material = [&](const ufbx_material* mt) {   // as the game's ufbx_mat: a picture, else the colour (no picture: x the factor)
        auto it = mats.find(mt);
        if (it != mats.end()) return it->second;
        RtMat r;
        if (mt) {
            r.name = ustr(mt->name);
            const ufbx_material_map& bc = mt->pbr.base_color.has_value || mt->pbr.base_color.texture ? mt->pbr.base_color : mt->fbx.diffuse_color;
            if (fbx_tex(bc.texture ? bc.texture : mt->fbx.diffuse_color.texture, file.parent_path(), r)) {
                r.alpha = 1;
            } else {
                const ufbx_vec4 c = bc.value_vec4;
                float f = 1.f;
                if (mt->pbr.base_factor.has_value) f = (float)mt->pbr.base_factor.value_real;
                r.col[0] = (float)c.x * f; r.col[1] = (float)c.y * f; r.col[2] = (float)c.z * f;
                r.col[3] = bc.value_components >= 4 ? (float)c.w : 1.f;
            }
        }
        r.two_sided = true;
        const int k = (int)m.mats.size();
        m.mats.push_back(std::move(r));
        mats[mt] = k;
        return k;
    };
    std::vector<uint32_t> tri, remap;
    for (size_t i = 0; i < n; i++) {
        const ufbx_node* nd = sc->nodes.data[i];
        const ufbx_mesh* me = nd->mesh;
        if (!me) continue;
        const ufbx_skin_deformer* skin = me->skin_deformers.count ? me->skin_deformers.data[0] : nullptr;
        std::vector<int> cj;   // each cluster's joint
        if (skin)
            for (size_t c = 0; c < skin->clusters.count; c++) {
                const ufbx_node* b = skin->clusters.data[c]->bone_node;
                cj.push_back(b && b->typed_id < n ? jix[b->typed_id] : -1);
            }
        const int rigid = joint_up(nd);
        std::map<int, size_t> prim_of;   // a material's primitive of this mesh
        remap.assign(me->num_indices, UINT32_MAX);
        tri.resize(me->max_face_triangles * 3 + 3);
        for (size_t fi = 0; fi < me->faces.count; fi++) {
            const uint32_t mi = me->face_material.count > fi ? me->face_material.data[fi] : 0;
            const ufbx_material* mt = mi < nd->materials.count ? nd->materials.data[mi] : (mi < me->materials.count ? me->materials.data[mi] : nullptr);
            const int mat = material(mt);
            auto it = prim_of.find(mat);
            if (it == prim_of.end()) {
                RtPrim np;
                np.mat = mat;
                m.prims.push_back(std::move(np));
                it = prim_of.emplace(mat, m.prims.size() - 1).first;
            }
            RtPrim& p = m.prims[it->second];
            const uint32_t nt = ufbx_triangulate_face(tri.data(), tri.size(), me, me->faces.data[fi]);
            for (uint32_t t = 0; t < nt * 3; t++) {
                if (t % 3 == 0 && (tri[t] >= remap.size() || tri[t + 1] >= remap.size() || tri[t + 2] >= remap.size())) { t += 2; continue; }
                const uint32_t ix = tri[t];
                if (remap[ix] == UINT32_MAX) {
                    remap[ix] = (uint32_t)(p.pos.size() / 3);
                    const ufbx_vec3 pp = ufbx_get_vertex_vec3(&me->vertex_position, ix);
                    ufbx_vec3 nn;
                    nn.x = 0; nn.y = 1; nn.z = 0;
                    if (me->vertex_normal.exists) nn = ufbx_get_vertex_vec3(&me->vertex_normal, ix);
                    const uint32_t vi = ix < me->vertex_indices.count ? me->vertex_indices.data[ix] : 0;
                    double op[3] = {0, 0, 0}, on[3] = {0, 0, 0}, ws = 0;
                    std::array<RtInf, 8> inf{};
                    if (skin && vi < skin->vertices.count) {
                        const ufbx_skin_vertex sv = skin->vertices.data[vi];
                        for (uint32_t k = 0; k < sv.num_weights; k++) {
                            const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + k];
                            if (sw.weight <= 0 || sw.cluster_index >= skin->clusters.count) continue;
                            const ufbx_skin_cluster* cl = skin->clusters.data[sw.cluster_index];
                            const ufbx_vec3 tp = ufbx_transform_position(&cl->geometry_to_world, pp);
                            const ufbx_vec3 tn = ufbx_transform_direction(&cl->geometry_to_world, nn);
                            op[0] += sw.weight * tp.x; op[1] += sw.weight * tp.y; op[2] += sw.weight * tp.z;
                            on[0] += sw.weight * tn.x; on[1] += sw.weight * tn.y; on[2] += sw.weight * tn.z;
                            ws += sw.weight;
                            inf_add(inf, cj[sw.cluster_index], (float)sw.weight);
                        }
                    }
                    if (ws > 0) {
                        for (int c = 0; c < 3; c++) { op[c] /= ws; on[c] /= ws; }
                        m.skinned = true;
                    } else {
                        const ufbx_vec3 tp = ufbx_transform_position(&nd->geometry_to_world, pp);
                        const ufbx_vec3 tn = ufbx_transform_direction(&nd->geometry_to_world, nn);
                        op[0] = tp.x; op[1] = tp.y; op[2] = tp.z;
                        on[0] = tn.x; on[1] = tn.y; on[2] = tn.z;
                        inf = std::array<RtInf, 8>{};
                        inf[0].j = rigid;
                        inf[0].w = 1.f;
                    }
                    const double ln = sqrt(on[0] * on[0] + on[1] * on[1] + on[2] * on[2]);
                    if (ln > 1e-8) for (int c = 0; c < 3; c++) on[c] /= ln;
                    for (int c = 0; c < 3; c++) { p.pos.push_back((float)op[c]); p.nrm.push_back((float)on[c]); }
                    float u = 0.f, v = 0.f;
                    if (me->vertex_uv.exists) {
                        const ufbx_vec2 uv = ufbx_get_vertex_vec2(&me->vertex_uv, ix);
                        u = (float)uv.x;
                        v = 1.f - (float)uv.y;
                    }
                    p.uv.push_back(u);
                    p.uv.push_back(v);
                    if (me->vertex_color.exists) {
                        const ufbx_vec4 cc = ufbx_get_vertex_vec4(&me->vertex_color, ix);
                        p.col.push_back((float)cc.x); p.col.push_back((float)cc.y); p.col.push_back((float)cc.z); p.col.push_back((float)cc.w);
                    }
                    p.inf.push_back(inf);
                }
                p.idx.push_back(remap[ix]);
            }
        }
    }
    ufbx_free_scene(sc);
    for (auto& p : m.prims)
        if (!p.col.empty() && p.col.size() != p.pos.size() / 3 * 4) p.col.clear();
    m.prims.erase(std::remove_if(m.prims.begin(), m.prims.end(), [](const RtPrim& p) { return p.idx.empty(); }), m.prims.end());
    for (auto& p : m.prims) weld(p);
    return true;
}

// ---------------------------------------------------------------- the usual rig names
std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
// "mixamorig:RightUpLeg" -> right up leg; "Bip01 L UpperArm" -> bip 01 l upper arm; "DEF-upper_arm.L" -> def upper arm l
std::vector<std::string> name_tokens(const std::string& key) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty()) out.push_back(lower(cur));
        cur.clear();
    };
    for (size_t i = 0; i < key.size(); i++) {
        const unsigned char c = (unsigned char)key[i];
        if (c >= 128 || !isalnum(c)) { flush(); continue; }
        if (!cur.empty()) {
            const unsigned char p = (unsigned char)cur.back();
            const unsigned char nx = i + 1 < key.size() ? (unsigned char)key[i + 1] : 0;
            const bool next_low = nx && nx < 128 && islower(nx);
            if ((islower(p) && isupper(c)) || (!!isdigit(p) != !!isdigit(c)) || (isupper(p) && isupper(c) && next_low)) flush();
        }
        cur += (char)c;
    }
    flush();
    return out;
}
// the bone of Regina's skeleton a joint's name means ("" - none): sides by left/l/right/r, the rig's own words dropped
std::string guess_bone(const std::string& key) {
    static const char* drop[] = {"mixamorig", "bip", "biped", "valve", "def", "org", "mch", "j", "c", "cc", "base", "rig",
                                 "armature", "character", "jnt", "joint", "bn", "b", "skel", "skeleton", "bone", "sk"};
    int side = 0;   // 'l', 'r'; -1: both
    std::string core;
    for (const std::string& t : name_tokens(key)) {
        if (t == "left" || t == "l" || t == "lft" || t == "lt") { side = (side == 'r' || side < 0) ? -1 : 'l'; continue; }
        if (t == "right" || t == "r" || t == "rgt" || t == "rt") { side = (side == 'l' || side < 0) ? -1 : 'r'; continue; }
        if (isdigit((unsigned char)t[0])) continue;
        bool skip = false;
        for (const char* d : drop) skip = skip || t == d;
        if (!skip) core += t;
    }
    if (core.empty() || side < 0) return std::string();
    auto is = [&](std::initializer_list<const char*> l) {
        for (const char* s : l)
            if (core == s) return true;
        return false;
    };
    auto starts = [&](std::initializer_list<const char*> l) {
        for (const char* s : l)
            if (core.compare(0, strlen(s), s) == 0) return true;
        return false;
    };
    if (!side) {
        if (is({"hips", "pelvis", "hip"})) return "pelvis";
        if (core == "head" || starts({"neck"})) return "head";
        if (starts({"spine", "chest", "upperchest", "abdomen", "torso", "waist"})) return "spine";
        return std::string();
    }
    const std::string s = side == 'l' ? "l" : "r";
    if (is({"arm", "upperarm", "uparm", "armupper", "shldrbend", "shldr", "humerus"})) return "arm_" + s + "_upper";
    if (is({"forearm", "lowerarm", "lowarm", "armlower", "forearmbend", "elbow", "radius", "ulna"})) return "arm_" + s + "_lower";
    if (is({"hand", "wrist"})) return "hand_" + s;
    if (is({"upleg", "upperleg", "legupper", "thigh", "thighbend", "femur", "hip"})) return "leg_" + s + "_upper";
    if (is({"leg", "lowerleg", "lowleg", "leglower", "calf", "shin", "knee", "tibia"})) return "leg_" + s + "_lower";
    if (is({"foot", "ankle"})) return "foot_" + s;
    return std::string();
}

}  // namespace

bool rt_read(const fs::path& file, RtModel& m, std::string& err) {
    m = RtModel();
    const std::string ext = lower(path_u8(file.extension()));
    const bool ok = ext == ".fbx" || ext == ".obj" ? read_fbx(file, m, err) : read_gltf(file, m, err);
    if (!ok) return false;
    for (auto& jt : m.joints) {
        int d = 0;
        for (int k = jt.parent; k >= 0 && k < (int)m.joints.size() && d < 256; k = m.joints[(size_t)k].parent) d++;
        jt.depth = d;
    }
    for (auto& p : m.prims) {
        m.verts += p.pos.size() / 3;
        m.tris += p.idx.size() / 3;
    }
    if (!m.tris) { err = "no triangles in the file"; return false; }
    return true;
}

std::vector<int> rt_auto(const RtModel& m, const ModelRef& ref) {
    const int nb = (int)ref.bone_names.size();
    std::vector<int> map((size_t)std::max(0, nb), -1);
    std::vector<char> taken(m.joints.size(), 0);
    for (size_t j = 0; j < m.joints.size(); j++) {   // the game's own names (dc_meshrep.cpp: bone_of_node_name)
        const int b = bone_of_node_name(m.joints[j].key);
        if (b >= 0 && b < nb && map[(size_t)b] < 0) {
            map[(size_t)b] = (int)j;
            taken[j] = 1;
        }
    }
    if (!ref.regina) return map;
    std::vector<int> best((size_t)nb, -1);   // the usual rig names: of a kind, the topmost joint
    for (size_t j = 0; j < m.joints.size(); j++) {
        if (taken[j]) continue;
        const std::string g = guess_bone(m.joints[j].key);
        if (g.empty()) continue;
        const auto it = std::find(ref.bone_names.begin(), ref.bone_names.end(), g);
        if (it == ref.bone_names.end()) continue;
        const size_t b = (size_t)(it - ref.bone_names.begin());
        if (map[b] >= 0) continue;
        if (best[b] < 0 || m.joints[j].depth < m.joints[(size_t)best[b]].depth) best[b] = (int)j;
    }
    for (size_t b = 0; b < (size_t)nb; b++)
        if (map[b] < 0) map[b] = best[b];
    return map;
}

bool rt_write(const RtModel& m, const ModelRef& ref, const std::vector<int>& map_in, bool fit, const fs::path& out, RtResult& res,
              std::string& err) {
    res = RtResult();
    const int nb = (int)ref.bone_names.size(), nj = (int)m.joints.size();
    if (ref.kind != 0 || nb <= 0 || nb > 250 || (int)ref.parent.size() != nb || (int)ref.rest.size() != nb) {
        err = "the game's model has no bones";
        return false;
    }
    if (!m.tris) { err = "no triangles in the file"; return false; }
    std::vector<int> map((size_t)nb, -1);
    for (int b = 0; b < nb && b < (int)map_in.size(); b++) map[(size_t)b] = map_in[(size_t)b] >= 0 && map_in[(size_t)b] < nj ? map_in[(size_t)b] : -1;
    const int root = ref.root >= 0 && ref.root < nb ? ref.root : 0;
    std::vector<V3> G((size_t)nb);   // the game's rest, glTF metres
    for (int b = 0; b < nb; b++) G[(size_t)b] = V3{ref.rest[(size_t)b][0] / 1000.f, -ref.rest[(size_t)b][1] / 1000.f, -ref.rest[(size_t)b][2] / 1000.f};
    auto par = [&](int b) { const int p = ref.parent[(size_t)b]; return p >= 0 && p < nb ? p : -1; };
    std::vector<int> depth((size_t)nb, 0), order((size_t)nb);
    for (int b = 0; b < nb; b++) {
        int d = 0;
        for (int k = par(b); k >= 0 && d < 64; k = par(k)) d++;
        depth[(size_t)b] = d;
        order[(size_t)b] = b;
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return depth[(size_t)a] < depth[(size_t)b]; });
    auto under = [&](int d, int b) {   // d is b or below it in the game's skeleton
        for (int k = d, g = 0; k >= 0 && g < 64; k = par(k), g++)
            if (k == b) return true;
        return false;
    };
    // each joint goes with the bone that takes it, else with the bone of the nearest taken joint above it, else with the root
    std::vector<int> owner((size_t)nj, -1), jb((size_t)nj, root);
    for (int b = 0; b < nb; b++)
        if (map[(size_t)b] >= 0) { owner[(size_t)map[(size_t)b]] = b; res.bones++; }
    for (int j = 0; j < nj; j++)
        for (int k = j, g = 0; k >= 0 && k < nj && g < 256; k = m.joints[(size_t)k].parent, g++)
            if (owner[(size_t)k] >= 0) { jb[(size_t)j] = owner[(size_t)k]; break; }
    auto bone_of = [&](int j) { return j >= 0 && j < nj ? jb[(size_t)j] : root; };
    // the file's pose -> the game's: one transform a bone of the game
    std::vector<Af> A((size_t)nb);
    auto jp = [&](int b) { return af_pt(A[(size_t)b], v3(m.joints[(size_t)map[(size_t)b]].p)); };
    // rounds until nothing turns (the chord of each turn under 1e-5): the limbs, once turned, hold the whole model's turn back,
    // so a T-posed rig needs more than three (the probe of 12.11: 3 rounds left it 1.3 mm off at the head)
    for (res.rounds = 1; res.rounds <= 64; res.rounds++) {
        float most = 0.f;
        std::vector<V3> f, g;
        std::vector<float> w;
        for (int b = 0; b < nb; b++)
            if (map[(size_t)b] >= 0) {
                f.push_back(jp(b));
                g.push_back(G[(size_t)b]);
                const float k = 1.f + (float)depth[(size_t)b];
                w.push_back(1.f / (k * k));
            }
        float R[9];
        V3 cf, cg;
        if (horn(f, g, w, R, cf, cg)) {   // the whole model turned
            const Af H = af_about(R, cf, cg);
            for (auto& a : A) a = af_mul(H, a);
            float d2 = 0.f;
            for (int k = 0; k < 9; k++) d2 += (R[k] - (k % 4 == 0 ? 1.f : 0.f)) * (R[k] - (k % 4 == 0 ? 1.f : 0.f));
            most = std::max(most, sqrtf(d2 * 0.5f));
        }
        for (int b : order) {   // each limb turned about its joint to point as the game's, parents first
            if (par(b) < 0 || map[(size_t)b] < 0) continue;
            V3 from, to;
            int nc = 0;
            for (int c = 0; c < nb; c++)
                if (par(c) == b && map[(size_t)c] >= 0) {
                    from = from + (jp(c) - jp(b));
                    to = to + (G[(size_t)c] - G[(size_t)b]);
                    nc++;
                }
            if (!nc || len(from) < 1e-6f || len(to) < 1e-6f) continue;
            float Q[9];
            arc(unit(from), unit(to), Q);
            most = std::max(most, len(unit(from) - unit(to)));
            const V3 piv = jp(b);
            const Af T = af_about(Q, piv, piv);
            for (int d = 0; d < nb; d++)
                if (under(d, b)) A[(size_t)d] = af_mul(T, A[(size_t)d]);
        }
        if (most < 1e-5f) break;
    }
    {   // how far the whole model turned: the root's (no limb turns it)
        const float* r = A[(size_t)root].r;
        const float c = std::max(-1.f, std::min(1.f, (r[0] + r[4] + r[8] - 1.f) * 0.5f));
        res.turn = acosf(c) * 57.29578f;
    }
    // the vertices: by their joints' bones; the 4 heaviest bones
    struct Out { std::vector<float> pos, nrm, w; std::vector<uint8_t> j; };
    std::vector<Out> o(m.prims.size());
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t pi = 0; pi < m.prims.size(); pi++) {
        const RtPrim& p = m.prims[pi];
        const size_t nv = p.pos.size() / 3;
        Out& q = o[pi];
        q.pos.reserve(nv * 3);
        q.nrm.reserve(nv * 3);
        for (size_t v = 0; v < nv; v++) {
            const V3 pp = v3(&p.pos[v * 3]);
            const V3 nn = p.nrm.size() >= v * 3 + 3 ? v3(&p.nrm[v * 3]) : V3{0, 1, 0};
            V3 op, on;
            float ws = 0.f;
            int bb[8];
            float bw[8];
            int nbw = 0;
            if (v < p.inf.size())
                for (const RtInf& f : p.inf[v]) {
                    if (f.w <= 0.f) continue;
                    const int b = bone_of(f.j);
                    op = op + f.w * af_pt(A[(size_t)b], pp);
                    on = on + f.w * af_dir(A[(size_t)b], nn);
                    ws += f.w;
                    int s = -1;
                    for (int k = 0; k < nbw; k++)
                        if (bb[k] == b) s = k;
                    if (s < 0) { s = nbw++; bb[s] = b; bw[s] = 0.f; }
                    bw[s] += f.w;
                }
            if (ws <= 0.f) {
                op = af_pt(A[(size_t)root], pp);
                on = af_dir(A[(size_t)root], nn);
                bb[0] = root;
                bw[0] = 1.f;
                nbw = 1;
            } else {
                op = (1.f / ws) * op;
            }
            on = unit(on);
            for (int k = 0; k < 4 && k < nbw; k++) {
                int mx = k;
                for (int i = k + 1; i < nbw; i++)
                    if (bw[i] > bw[mx]) mx = i;
                std::swap(bb[k], bb[mx]);
                std::swap(bw[k], bw[mx]);
            }
            float s4 = 0.f;
            for (int k = 0; k < 4 && k < nbw; k++) s4 += bw[k];
            for (int k = 0; k < 4; k++) {
                q.j.push_back(k < nbw ? (uint8_t)(bb[k] + 1) : 0);   // joint 0 is the node "root"
                q.w.push_back(k < nbw && s4 > 0.f ? bw[k] / s4 : 0.f);
            }
            const float c3[3] = {op.x, op.y, op.z};
            for (int c = 0; c < 3; c++) {
                q.pos.push_back(c3[c]);
                lo[c] = std::min(lo[c], c3[c]);
                hi[c] = std::max(hi[c], c3[c]);
            }
            q.nrm.push_back(on.x); q.nrm.push_back(on.y); q.nrm.push_back(on.z);
        }
    }
    // the game's height; stood on its ground, the root bone over the game's
    const float gh = ref.box ? (ref.hi[1] - ref.lo[1]) / 1000.f : 0.f;
    const float mh = hi[1] - lo[1];
    float s = 1.f;
    if (fit && gh > 1e-4f && mh > 1e-6f) s = gh / mh;
    const float ground = ref.box ? -ref.hi[1] / 1000.f : lo[1];
    V3 t;
    t.y = ground - s * lo[1];
    if (map[(size_t)root] >= 0) {
        const V3 r = jp(root);
        t.x = G[(size_t)root].x - s * r.x;
        t.z = G[(size_t)root].z - s * r.z;
    } else if (ref.box) {
        t.x = (ref.lo[0] + ref.hi[0]) / 2000.f - s * (lo[0] + hi[0]) * 0.5f;
        t.z = -(ref.lo[2] + ref.hi[2]) / 2000.f - s * (lo[2] + hi[2]) * 0.5f;
    }
    for (auto& q : o)
        for (size_t k = 0; k + 2 < q.pos.size(); k += 3) {
            q.pos[k] = s * q.pos[k] + t.x;
            q.pos[k + 1] = s * q.pos[k + 1] + t.y;
            q.pos[k + 2] = s * q.pos[k + 2] + t.z;
        }
    res.scale = s;
    // the joints the game takes: a taken one where it is now, the others the game's way from their parent
    const float kh = gh > 1e-4f ? s * mh / gh : 1.f;   // the model's height against the game's
    std::vector<V3> J((size_t)nb);
    for (int b : order) {
        const int p = par(b);
        if (map[(size_t)b] >= 0) J[(size_t)b] = s * jp(b) + t;
        else if (p >= 0) J[(size_t)b] = J[(size_t)p] + kh * (G[(size_t)b] - G[(size_t)p]);
        else J[(size_t)b] = V3{G[(size_t)b].x, ground + kh * (G[(size_t)b].y - ground), G[(size_t)b].z};
    }
    // the glTF: the pictures next to it, each once
    std::error_code ec;
    const fs::path dir = out.parent_path();
    fs::create_directories(dir, ec);
    const std::string stem = path_u8(out.stem());
    Gltf g;
    std::vector<int> mat_of(m.mats.size(), -1);
    std::map<std::string, std::string> copied;   // a picture's file -> its name here
    std::set<std::string> names;                 // the names here (upper)
    for (size_t i = 0; i < m.mats.size(); i++) {
        const RtMat& mt = m.mats[i];
        std::string nm;
        if (!mt.img.empty()) {
            const Bytes& b = mt.img;
            const char* ext = b.size() > 3 && b[0] == 0xFF && b[1] == 0xD8 ? ".jpg" : b.size() > 2 && b[0] == 'B' && b[1] == 'M' ? ".bmp" : ".png";
            nm = strfmt("%s_%d%s", stem.c_str(), (int)i, ext);
            if (write_file(dir / u8path(nm), b.data(), b.size())) res.pictures++;
            else nm.clear();
        } else if (!mt.img_path.empty()) {
            const std::string key = upper(path_u8(mt.img_path));
            const auto it = copied.find(key);
            if (it != copied.end()) {
                nm = it->second;
            } else if (fs::is_regular_file(mt.img_path, ec)) {
                nm = path_u8(mt.img_path.filename());
                if (names.count(upper(nm))) nm = strfmt("%s_%d%s", stem.c_str(), (int)i, path_u8(mt.img_path.extension()).c_str());
                if (fs::copy_file(mt.img_path, dir / u8path(nm), fs::copy_options::overwrite_existing, ec)) {
                    res.pictures++;
                    copied[key] = nm;
                } else {
                    nm.clear();
                }
            } else {
                res.missing++;
            }
        }
        int tex = -1;
        if (!nm.empty()) {
            names.insert(upper(nm));
            std::string uri;
            for (char c : nm) uri += c == ' ' ? std::string("%20") : c == '%' ? std::string("%25") : std::string(1, c);
            tex = g.texture(g.image(uri));
        }
        json mj = {{"name", mt.name.empty() ? strfmt("material_%d", (int)i) : mt.name}, {"doubleSided", mt.two_sided}};
        json pbr = {{"metallicFactor", 0.0}, {"roughnessFactor", 0.9}};
        if (mt.col[0] != 1.f || mt.col[1] != 1.f || mt.col[2] != 1.f || mt.col[3] != 1.f)
            pbr["baseColorFactor"] = json::array({mt.col[0], mt.col[1], mt.col[2], mt.col[3]});
        if (tex >= 0) pbr["baseColorTexture"] = {{"index", tex}};
        mj["pbrMetallicRoughness"] = pbr;
        if (mt.alpha == 1) { mj["alphaMode"] = "MASK"; mj["alphaCutoff"] = mt.cutoff; }
        else if (mt.alpha == 2) mj["alphaMode"] = "BLEND";
        if (!g.j.count("materials")) g.j["materials"] = json::array();
        g.j["materials"].push_back(mj);
        mat_of[i] = (int)g.j["materials"].size() - 1;
    }
    if (g.j.count("samplers"))   // a picture of someone's model repeats (the game: wrapS not clamp)
        g.j["samplers"][0] = {{"magFilter", 9729}, {"minFilter", 9987}, {"wrapS", 10497}, {"wrapT", 10497}};
    json prims = json::array();
    for (size_t pi = 0; pi < m.prims.size(); pi++) {
        const RtPrim& p = m.prims[pi];
        const Out& q = o[pi];
        const size_t nv = q.pos.size() / 3;
        if (!nv || p.idx.empty()) continue;
        json at;
        at["POSITION"] = g.acc_f(q.pos.data(), nv, 3, true, 34962);
        at["NORMAL"] = g.acc_f(q.nrm.data(), nv, 3, false, 34962);
        if (p.uv.size() == nv * 2) at["TEXCOORD_0"] = g.acc_f(p.uv.data(), nv, 2, false, 34962);
        if (p.col.size() == nv * 4) at["COLOR_0"] = g.acc_f(p.col.data(), nv, 4, false, 34962);
        at["JOINTS_0"] = g.acc_u8(q.j.data(), nv, 4, 34962);
        at["WEIGHTS_0"] = g.acc_f(q.w.data(), nv, 4, false, 34962);
        json pr = {{"attributes", at}, {"indices", g.acc_u32(p.idx.data(), p.idx.size(), 34963)}, {"mode", 4}};
        if (p.mat >= 0 && p.mat < (int)mat_of.size()) pr["material"] = mat_of[(size_t)p.mat];
        prims.push_back(pr);
    }
    g.j["meshes"].push_back({{"name", stem}, {"primitives", prims}});
    // node 0 the mesh with its skin, node 1 "root", node 2 + b the bone b (its place from its parent's)
    g.node({{"name", "mesh"}, {"mesh", 0}, {"skin", 0}});
    json top = json::array();
    for (int b = 0; b < nb; b++)
        if (par(b) < 0) top.push_back(b + 2);
    g.node({{"name", "root"}, {"children", top}});
    for (int b = 0; b < nb; b++) {
        const int p = par(b);
        const V3 l = p >= 0 ? J[(size_t)b] - J[(size_t)p] : J[(size_t)b];
        json n = {{"name", ref.bone_names[(size_t)b]}, {"translation", json::array({l.x, l.y, l.z})}};
        json ch = json::array();
        for (int c = 0; c < nb; c++)
            if (par(c) == b) ch.push_back(c + 2);
        if (!ch.empty()) n["children"] = ch;
        g.node(n);
    }
    std::vector<float> ibm((size_t)(nb + 1) * 16, 0.f);
    json joints = json::array();
    for (int k = 0; k <= nb; k++) {
        float* mm = &ibm[(size_t)k * 16];
        mm[0] = mm[5] = mm[10] = mm[15] = 1.f;
        if (k) { mm[12] = -J[(size_t)k - 1].x; mm[13] = -J[(size_t)k - 1].y; mm[14] = -J[(size_t)k - 1].z; }
        joints.push_back(k + 1);
    }
    const int ia = g.acc_f(ibm.data(), (size_t)nb + 1, 16);
    g.j["skins"] = json::array({json{{"name", stem + "_skin"}, {"skeleton", 1}, {"joints", joints}, {"inverseBindMatrices", ia}}});
    g.j["scenes"][0]["nodes"] = json::array({0, 1});
    try {
        if (!g.save(out)) { err = "cannot write " + path_u8(out); return false; }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

}  // namespace dc
