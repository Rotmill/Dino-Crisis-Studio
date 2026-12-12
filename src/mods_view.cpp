// 01.11.2026 (STUDIO_REVIEW_1101 item 20): the models of mods as the game builds them - see mods_view.h.
#include "mods_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "../deps/stb/stb_image.h"
#include "meshsig.h"

namespace dc {

// ---------------------------------------------------------------- glTF matrices (4x4, columns), nodes in the rest pose
namespace {
struct G4 { float m[16]; };
G4 g4id() {
    G4 r{};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
}
G4 g4mul(const G4& a, const G4& b) {
    G4 r{};
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
G4 g4trs(const float t[3], const float q[4], const float s[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    G4 r = g4id();
    r.m[0] = (1 - 2 * (y * y + z * z)) * s[0];
    r.m[1] = (2 * (x * y + z * w)) * s[0];
    r.m[2] = (2 * (x * z - y * w)) * s[0];
    r.m[4] = (2 * (x * y - z * w)) * s[1];
    r.m[5] = (1 - 2 * (x * x + z * z)) * s[1];
    r.m[6] = (2 * (y * z + x * w)) * s[1];
    r.m[8] = (2 * (x * z + y * w)) * s[2];
    r.m[9] = (2 * (y * z - x * w)) * s[2];
    r.m[10] = (1 - 2 * (x * x + y * y)) * s[2];
    r.m[12] = t[0]; r.m[13] = t[1]; r.m[14] = t[2];
    return r;
}
void g4pt(const G4& a, const float* p, float* o) {
    for (int r = 0; r < 3; r++) o[r] = a.m[r] * p[0] + a.m[4 + r] * p[1] + a.m[8 + r] * p[2] + a.m[12 + r];
}
void g4dir(const G4& a, const float* p, float* o) {
    for (int r = 0; r < 3; r++) o[r] = a.m[r] * p[0] + a.m[4 + r] * p[1] + a.m[8 + r] * p[2];
}

const json& jempty() {
    static const json e = json::array();
    return e;
}
const json& jarr(const json& j, const char* k) { return j.is_object() && j.count(k) && j[k].is_array() ? j[k] : jempty(); }
int jint(const json& j, const char* k, int d) { return j.is_object() && j.count(k) && j[k].is_number() ? j[k].get<int>() : d; }

void node_worlds(const json& j, std::vector<G4>& W, std::vector<int>& parent) {
    const json& nodes = jarr(j, "nodes");
    const size_t n = nodes.size();
    std::vector<G4> L(n, g4id());
    parent.assign(n, -1);
    for (size_t i = 0; i < n; i++) {
        const json& nd = nodes[i];
        const json& mt = jarr(nd, "matrix");
        if (mt.size() == 16) {
            for (int k = 0; k < 16; k++) L[i].m[k] = mt[(size_t)k].get<float>();
        } else {
            float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
            const json &tj = jarr(nd, "translation"), &qj = jarr(nd, "rotation"), &sj = jarr(nd, "scale");
            for (int k = 0; k < 3; k++) {
                if (tj.size() == 3) t[k] = tj[(size_t)k].get<float>();
                if (sj.size() == 3) s[k] = sj[(size_t)k].get<float>();
            }
            if (qj.size() == 4) for (int k = 0; k < 4; k++) q[k] = qj[(size_t)k].get<float>();
            L[i] = g4trs(t, q, s);
        }
        for (auto& c : jarr(nd, "children")) {
            const int ci = c.is_number() ? c.get<int>() : -1;
            if (ci >= 0 && (size_t)ci < n) parent[(size_t)ci] = (int)i;
        }
    }
    W.assign(n, g4id());
    std::vector<char> done(n, 0);
    for (size_t i = 0; i < n; i++) {
        std::vector<int> chain;
        for (int k = (int)i; k >= 0 && !done[(size_t)k] && chain.size() < 256; k = parent[(size_t)k]) chain.push_back(k);
        for (size_t c = chain.size(); c-- > 0;) {
            const int k = chain[c];
            W[(size_t)k] = parent[(size_t)k] >= 0 ? g4mul(W[(size_t)parent[(size_t)k]], L[(size_t)k]) : L[(size_t)k];
            done[(size_t)k] = 1;
        }
    }
}

std::string nname(const json& j, int i) {
    const json& nodes = jarr(j, "nodes");
    return i >= 0 && (size_t)i < nodes.size() ? nodes[(size_t)i].value("name", std::string()) : std::string();
}

// the game's bone of a node: its own name or the nearest ancestor's named as a bone, else 255 (the root)
int node_bone(const json& j, const std::vector<int>& parent, int ni) {
    for (int k = ni, guard = 0; k >= 0 && guard < 256; k = parent[(size_t)k], guard++) {
        const int b = bone_of_node_name(nname(j, k));
        if (b >= 0) return b;
    }
    return 255;
}

std::string uri_dec(const std::string& s) {
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { u += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
        else u += s[i];
    }
    return u;
}

bool b64dec(const std::string& s, size_t from, Bytes& out) {
    int8_t tab[256];
    memset(tab, -1, sizeof tab);
    const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; i++) tab[(uint8_t)a[i]] = (int8_t)i;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = from; i < s.size(); i++) {
        const int v = tab[(uint8_t)s[i]];
        if (v < 0) continue;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); }
    }
    return !out.empty();
}

// a material as the game takes it (dc_meshrep.cpp mesh_material): the base colour picture (a file next to the model, data:
// or the GLB's buffer) and the colour factor; no picture - the colour as a 2x2 picture
int material(const GDoc& d, const fs::path& file, int mi, MvMesh& m, std::unordered_map<int, int>& done) {
    auto it = done.find(mi);
    if (it != done.end()) return it->second;
    const json& j = d.j;
    MvMat rm;
    const json& mats = jarr(j, "materials");
    const json* mat = mi >= 0 && (size_t)mi < mats.size() ? &mats[(size_t)mi] : nullptr;
    const json* pbr = mat && mat->count("pbrMetallicRoughness") ? &(*mat)["pbrMetallicRoughness"] : nullptr;
    if (pbr) {
        const json& f = jarr(*pbr, "baseColorFactor");
        if (f.size() == 4) for (int k = 0; k < 4; k++) rm.col[k] = f[(size_t)k].get<float>();
        const int ti = pbr->count("baseColorTexture") ? jint((*pbr)["baseColorTexture"], "index", -1) : -1;
        const json& texs = jarr(j, "textures");
        const json* tex = ti >= 0 && (size_t)ti < texs.size() ? &texs[(size_t)ti] : nullptr;
        const int si = tex ? jint(*tex, "source", -1) : -1;
        const json& imgs = jarr(j, "images");
        if (si >= 0 && (size_t)si < imgs.size()) {
            const json& img = imgs[(size_t)si];
            Bytes b;
            const std::string uri = img.value("uri", std::string());
            if (uri.rfind("data:", 0) == 0) {
                const size_t c = uri.find(',');
                if (c != std::string::npos) b64dec(uri, c + 1, b);
            } else if (!uri.empty()) {
                read_file(file.parent_path() / u8path(uri_dec(uri)), b);
            } else {
                const json& bvs = jarr(j, "bufferViews");
                const int bvi = jint(img, "bufferView", -1);
                if (bvi >= 0 && (size_t)bvi < bvs.size()) {
                    const json& bv = bvs[(size_t)bvi];
                    const int bi = jint(bv, "buffer", 0);
                    const size_t o = (size_t)jint(bv, "byteOffset", 0), l = (size_t)jint(bv, "byteLength", 0);
                    if (bi >= 0 && bi < (int)d.buffers.size() && o + l <= d.buffers[(size_t)bi].size())
                        b.assign(d.buffers[(size_t)bi].begin() + o, d.buffers[(size_t)bi].begin() + o + l);
                }
            }
            int w = 0, h = 0, n = 0;
            unsigned char* px = b.empty() ? nullptr : stbi_load_from_memory(b.data(), (int)b.size(), &w, &h, &n, 4);
            if (px && w > 0 && h > 0) {
                MvPic p;
                p.w = w;
                p.h = h;
                p.rgba.assign(px, px + (size_t)w * h * 4);
                const json& smps = jarr(j, "samplers");
                const int smi = tex ? jint(*tex, "sampler", -1) : -1;
                p.repeat = !(smi >= 0 && (size_t)smi < smps.size() && jint(smps[(size_t)smi], "wrapS", 10497) == 33071);
                rm.pic = (int)m.pics.size();
                m.pics.push_back(std::move(p));
            }
            if (px) stbi_image_free(px);
        }
    }
    if (rm.pic < 0) {   // no picture: the colour (the vertices do not multiply it again)
        MvPic p;
        p.w = p.h = 2;
        for (int i = 0; i < 4; i++)
            for (int k = 0; k < 4; k++) p.rgba.push_back((uint8_t)std::min(255.f, std::max(0.f, rm.col[k] * 255.f + 0.5f)));
        rm.pic = (int)m.pics.size();
        m.pics.push_back(std::move(p));
        rm.col[0] = rm.col[1] = rm.col[2] = rm.col[3] = 1.f;
    }
    const int id = (int)m.mats.size();
    m.mats.push_back(rm);
    done[mi] = id;
    return id;
}
}  // namespace

bool mv_build(const GDoc& d, const fs::path& file, bool actor, const std::string& node, MvMesh& m, std::string& err) {
    m = MvMesh();
    try {
        const json& j = d.j;
        std::vector<G4> W;
        std::vector<int> parent;
        node_worlds(j, W, parent);
        const json& nodes = jarr(j, "nodes");
        const size_t nn = nodes.size();
        std::vector<int> pick;
        for (size_t i = 0; i < nn; i++) {
            if (!nodes[i].is_object() || !nodes[i].count("mesh")) continue;
            if (!node.empty()) {
                bool under = false;
                for (int k = (int)i, guard = 0; k >= 0 && guard < 256 && !under; k = parent[(size_t)k], guard++) under = nname(j, k) == node;
                if (!under) continue;
            }
            pick.push_back((int)i);
        }
        if (pick.empty() && !node.empty()) { err = "no node " + node; return false; }   // an empty scene: the game's model hidden
        const json& meshes = jarr(j, "meshes");
        const json& skins = jarr(j, "skins");
        std::unordered_map<int, int> matmap;
        for (int ni : pick) {
            const json& nd = nodes[(size_t)ni];
            const int mi = jint(nd, "mesh", -1);
            if (mi < 0 || (size_t)mi >= meshes.size()) continue;
            const int ski = actor ? jint(nd, "skin", -1) : -1;
            const json* skin = ski >= 0 && (size_t)ski < skins.size() ? &skins[(size_t)ski] : nullptr;
            // joints of the skin -> bones of the game (one not named - the nearest ancestor named, else the root)
            std::vector<int> jbone;
            std::vector<G4> jm;
            if (skin) {
                std::vector<float> ibm;
                int nc = 0;
                const bool have_ibm = d.floats(jint(*skin, "inverseBindMatrices", -1), ibm, nc) && nc == 16;
                const json& joints = jarr(*skin, "joints");
                for (size_t k = 0; k < joints.size(); k++) {
                    const int jn = joints[k].is_number() ? joints[k].get<int>() : -1;
                    const bool in = jn >= 0 && (size_t)jn < nn;
                    jbone.push_back(in ? node_bone(j, parent, jn) : 255);
                    // a joint named as a bone of the game: its rest place - the model's own proportions
                    const int jb = in ? bone_of_node_name(nname(j, jn)) : -1;
                    if (jb >= 0 && jb < 64 && !m.jhave[jb]) {
                        const float* t = &W[(size_t)jn].m[12];
                        m.jpos[jb][0] = t[0] * 1000.f; m.jpos[jb][1] = -t[1] * 1000.f; m.jpos[jb][2] = -t[2] * 1000.f;
                        m.jhave[jb] = 1;
                    }
                    G4 ib = g4id();
                    if (have_ibm && (k + 1) * 16 <= ibm.size()) memcpy(ib.m, &ibm[k * 16], sizeof ib.m);
                    jm.push_back(in ? g4mul(W[(size_t)jn], ib) : g4id());
                }
            }
            const int rigid_bone = actor ? node_bone(j, parent, ni) : 255;
            for (auto& pr : jarr(meshes[(size_t)mi], "primitives")) {
                if (jint(pr, "mode", 4) != 4 || !pr.count("attributes")) continue;
                const json& at = pr["attributes"];
                std::vector<float> P, N, T, C, J, Wt, I;
                int ncP = 0, ncN = 0, ncT = 0, ncC = 0, ncJ = 0, ncW = 0, ncI = 0;
                if (!d.floats(jint(at, "POSITION", -1), P, ncP) || ncP != 3) continue;
                if (!d.floats(jint(at, "NORMAL", -1), N, ncN)) ncN = 0;
                if (!d.floats(jint(at, "TEXCOORD_0", -1), T, ncT)) ncT = 0;
                if (!d.floats(jint(at, "COLOR_0", -1), C, ncC)) ncC = 0;
                const bool skinned = skin && d.floats(jint(at, "JOINTS_0", -1), J, ncJ) && ncJ == 4 &&
                                     d.floats(jint(at, "WEIGHTS_0", -1), Wt, ncW) && ncW == 4;
                const size_t nv = P.size() / 3;
                const uint32_t base = (uint32_t)m.nverts();
                for (size_t v = 0; v < nv; v++) {
                    // 01.11.2026 (item 20 review): no NORMAL - up, as the game's build_mesh (a zero normal made the lit view black)
                float p[3] = {P[v * 3], P[v * 3 + 1], P[v * 3 + 2]}, n[3] = {0, 1, 0}, op[3] = {0, 0, 0}, on[3] = {0, 0, 0};
                    if (ncN == 3 && N.size() >= v * 3 + 3) { n[0] = N[v * 3]; n[1] = N[v * 3 + 1]; n[2] = N[v * 3 + 2]; }
                    uint8_t bb[4] = {255, 255, 255, 255};
                    float bw[4] = {0, 0, 0, 0};
                    if (skinned) {
                        float ws = 0.f;
                        for (int k = 0; k < 4; k++) {
                            const float w = Wt[v * 4 + (size_t)k];
                            const int ji = (int)J[v * 4 + (size_t)k];
                            if (w <= 0.f || ji < 0 || ji >= (int)jm.size()) continue;
                            float tp[3], tn[3];
                            g4pt(jm[(size_t)ji], p, tp);
                            g4dir(jm[(size_t)ji], n, tn);
                            for (int c = 0; c < 3; c++) { op[c] += w * tp[c]; on[c] += w * tn[c]; }
                            ws += w;
                            const int b = jbone[(size_t)ji];
                            int slot = -1;
                            for (int q = 0; q < 4; q++) if (bb[q] == (uint8_t)b && bw[q] > 0.f) slot = q;
                            if (slot < 0) for (int q = 0; q < 4; q++) if (bw[q] <= 0.f) { slot = q; break; }
                            if (slot >= 0) { bb[slot] = (uint8_t)b; bw[slot] += w; }
                        }
                        if (ws > 0.f) for (int c = 0; c < 3; c++) { op[c] /= ws; on[c] /= ws; }
                        const float bs = bw[0] + bw[1] + bw[2] + bw[3];
                        if (bs > 0.f) for (int q = 0; q < 4; q++) bw[q] /= bs;
                        else { bb[0] = 255; bw[0] = 1.f; }
                    } else {
                        g4pt(W[(size_t)ni], p, op);
                        g4dir(W[(size_t)ni], n, on);
                        bb[0] = (uint8_t)rigid_bone;
                        bw[0] = 1.f;
                    }
                    const float ln = sqrtf(on[0] * on[0] + on[1] * on[1] + on[2] * on[2]);
                    if (ln > 1e-8f) for (int c = 0; c < 3; c++) on[c] /= ln;
                    // glTF (m, Y up) -> the game (mm, Y down, Z away)
                    m.pos.push_back(op[0] * 1000.f); m.pos.push_back(-op[1] * 1000.f); m.pos.push_back(-op[2] * 1000.f);
                    m.nrm.push_back(on[0]); m.nrm.push_back(-on[1]); m.nrm.push_back(-on[2]);
                    m.uv.push_back(ncT == 2 && T.size() >= v * 2 + 2 ? T[v * 2] : 0.f);
                    m.uv.push_back(ncT == 2 && T.size() >= v * 2 + 2 ? T[v * 2 + 1] : 0.f);
                    if (ncC >= 3 && C.size() >= v * (size_t)ncC + 3) {
                        if (m.col.empty()) m.col.assign((size_t)base * 4, 1.f);
                        for (int c = 0; c < 3; c++) m.col.push_back(C[v * (size_t)ncC + (size_t)c]);
                        m.col.push_back(ncC == 4 ? C[v * 4 + 3] : 1.f);
                    } else if (!m.col.empty()) {
                        for (int c = 0; c < 4; c++) m.col.push_back(1.f);
                    }
                    for (int q = 0; q < 4; q++) { m.jb.push_back(bb[q]); m.jw.push_back(bw[q]); }
                }
                const int mat = material(d, file, jint(pr, "material", -1), m, matmap);
                const size_t i0 = m.idx.size();
                // the glTF's front is counter-clockwise, the game's (after x, -y, -z) clockwise: 0, 2, 1 (as the export writes)
                if (d.floats(jint(pr, "indices", -1), I, ncI) && ncI == 1) {
                    for (size_t k = 0; k + 2 < I.size(); k += 3) {
                        m.idx.push_back(base + (uint32_t)I[k]);
                        m.idx.push_back(base + (uint32_t)I[k + 2]);
                        m.idx.push_back(base + (uint32_t)I[k + 1]);
                    }
                } else {
                    for (uint32_t k = 0; k + 2 < (uint32_t)nv; k += 3) {
                        m.idx.push_back(base + k);
                        m.idx.push_back(base + k + 2);
                        m.idx.push_back(base + k + 1);
                    }
                }
                for (size_t k = i0; k < m.idx.size(); k += 3) m.tmat.push_back(mat);
            }
        }
        if (!m.col.empty() && m.col.size() < (size_t)m.nverts() * 4) m.col.resize((size_t)m.nverts() * 4, 1.f);
        for (uint32_t& i : m.idx)
            if (i >= (uint32_t)m.nverts()) i = 0;
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

// ---------------------------------------------------------------- the model of a folder (dc_meshrep.cpp model_in)
static uint64_t files_fnv(const fs::path& dir, const std::string& id, std::initializer_list<const char*> exts) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const char* ext : exts) {
        Bytes b;
        if (!read_file(dir / u8path(id + ext), b)) continue;
        for (uint8_t c : b) { h ^= c; h *= 0x100000001B3ull; }
    }
    return h;
}

// the untouched export of the Studio: its fingerprint in <id>.json
static bool untouched_export(const fs::path& dir, const std::string& id, const char* field, std::initializer_list<const char*> exts) {
    Bytes j;
    if (!read_file(dir / u8path(id + ".json"), j)) return false;
    const std::string s(j.begin(), j.end());
    const size_t k = s.find(std::string("\"") + field + "\"");
    if (k == std::string::npos) return false;
    const size_t q = s.find('"', s.find(':', k) + 1);
    if (q == std::string::npos) return false;
    const uint64_t want = strtoull(s.c_str() + q + 1, nullptr, 16);
    return want && files_fnv(dir, id, exts) == want;
}

fs::path mv_model_in(const fs::path& dir, const std::string& id) {
    const std::vector<fs::path> v = mv_models_in(dir, id);
    return v.empty() ? fs::path() : v[0];
}

// 08.11.2026 (S23): every model file of the folder the game would take, in its order (the first one is taken; when it goes, the next)
std::vector<fs::path> mv_models_in(const fs::path& dir, const std::string& id) {
    std::error_code ec;
    std::vector<std::string> cand;
    if (!untouched_export(dir, id, "export_fnv", {".gltf", ".bin"})) cand.push_back(id + ".gltf");
    cand.push_back(id + ".glb");
    if (!untouched_export(dir, id, "export_fnv_fbx", {".fbx"})) cand.push_back(id + ".fbx");
    if (!untouched_export(dir, id, "export_fnv_obj", {".obj", ".mtl"})) cand.push_back(id + ".obj");
    std::vector<std::string> other;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string x = upper(path_u8(e.path().extension()));
        if (x != ".GLTF" && x != ".GLB" && x != ".FBX" && x != ".OBJ") continue;
        if (upper(path_u8(e.path().stem())) == upper(id)) continue;   // <id>.* - above
        other.push_back(path_u8(e.path().filename()));
    }
    std::sort(other.begin(), other.end());
    cand.insert(cand.end(), other.begin(), other.end());
    std::vector<fs::path> out;
    for (auto& c : cand)
        if (fs::is_regular_file(dir / u8path(c), ec)) out.push_back(dir / u8path(c));
    return out;
}

// 01.11.2026 (item 20 review): its subfolders too, two levels deep (a glTF may take its .bin and pictures from "textures/x.png"),
// up to 2000 files
uint64_t mv_dir_stamp(const fs::path& dir) {
    std::error_code ec;
    std::vector<std::string> rows;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end && rows.size() < 2000; it.increment(ec)) {
        const fs::directory_entry& e = *it;
        if (it.depth() >= 2 && e.is_directory(ec)) it.disable_recursion_pending();
        if (!e.is_regular_file(ec)) continue;
        const uint64_t sz = e.file_size(ec);
        const long long t = (long long)e.last_write_time(ec).time_since_epoch().count();
        rows.push_back(path_u8(e.path().lexically_relative(dir)) + strfmt("|%llu|%lld", (unsigned long long)sz, t));
    }
    std::sort(rows.begin(), rows.end());
    uint64_t h = 0xCBF29CE484222325ull;
    for (auto& r : rows)
        for (char c : r) { h ^= (uint8_t)c; h *= 0x100000001B3ull; }
    return h;
}

// ---------------------------------------------------------------- the reading thread
void ModLoader::push(Disc* d, const MvEntryP& e) {
    std::lock_guard<std::mutex> lk(mu_);
    disc_ = d;
    if (!th_.joinable()) {
        quit_ = false;
        th_ = std::thread([this] { run(); });
    }
    q_.push_back(e);
    waiting_++;
    cv_.notify_one();
}

void ModLoader::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
        q_.clear();
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    waiting_ = 0;
}

void ModLoader::run() {
    // the last documents and files of the game read: a room's glTF serves each of its groups, one file of the game many models
    std::map<std::string, std::shared_ptr<GDoc>> docs;
    std::map<const DiscFile*, std::shared_ptr<FileContent>> files;
    for (;;) {
        MvEntryP e;
        Disc* disc = nullptr;
        {
            std::unique_lock<std::mutex> lk(mu_);
            // 01.11.2026 (item 20 review): nothing asked for 2 s - the documents and files kept for the next ones go (tens of MB)
            while (!quit_ && q_.empty()) {
                if (cv_.wait_for(lk, std::chrono::seconds(2), [&] { return quit_ || !q_.empty(); })) break;
                if (docs.empty() && files.empty()) continue;
                lk.unlock();
                docs.clear();
                files.clear();
                lk.lock();
            }
            if (quit_) return;
            e = q_.front();
            q_.pop_front();
            disc = disc_;
        }
        if (e.use_count() == 1) { waiting_--; continue; }   // nobody wants it any more (the view went elsewhere, toggle off)
        const auto t0 = std::chrono::steady_clock::now();
        int state = -1;
        const std::string x = upper(path_u8(e->file.extension()));
        if (x == ".FBX" || x == ".OBJ") state = 3;
        else {
            const std::string dk = path_u8(e->file) + strfmt("|%016llx", (unsigned long long)e->stamp);
            std::shared_ptr<GDoc> doc;
            auto di = docs.find(dk);
            if (di != docs.end()) doc = di->second;
            else {
                doc = std::make_shared<GDoc>();
                std::string err;
                if (!doc->load(e->file, err)) { e->err = err; doc.reset(); }
                if (docs.size() >= 4) docs.clear();
                if (doc) docs[dk] = doc;
            }
            bool decided = !doc;
            if (doc && e->cf && disc) {   // by its name: the build's test (convert.cpp convert_catalog)
                std::shared_ptr<FileContent> c;
                auto fi = files.find(e->cf);
                if (fi != files.end()) c = fi->second;
                else {
                    c = std::make_shared<FileContent>();
                    if (!analyze(*disc, *e->cf, *c)) c.reset();
                    if (files.size() >= 3) files.clear();
                    files[e->cf] = c;
                }
                SigMesh so, sm;
                std::string err;
                bool ok = c != nullptr;
                if (!ok) err = "cannot read " + e->cf->name;
                else if (e->actor) {
                    ok = e->cpart >= 0 && e->cpart < (int)c->actors.size();
                    if (ok) {
                        sig_actor(c->actors[(size_t)e->cpart], c->vram, so);
                        ok = sig_gltf(*doc, "", true, sm, err);
                    }
                } else {
                    const MeshPart* mp = e->cpart >= 0 && e->cpart < (int)c->meshes.size() ? &c->meshes[(size_t)e->cpart] : nullptr;
                    if (e->cpart < 0)
                        for (auto& m : c->meshes) if (m.kind == "room" && m.block >= 0) { mp = &m; break; }
                    ok = mp != nullptr;
                    if (ok) {
                        sig_static(*mp, c->vram, mp->hdrs.size() > 1 ? e->cgroup : -1, so);
                        ok = sig_gltf(*doc, e->node, false, sm, err);
                    }
                }
                if (!ok && err.rfind("no node ", 0) == 0) { state = 4; decided = true; }   // 01.11.2026 (item 20 review): not in this file -
                                                                                            // the game's own, not an error
                else if (!ok) { e->err = err; decided = true; }            // the game takes its own then
                else if (sig_same(so, sm)) { state = 2; decided = true; }  // an untouched copy: nothing to draw
            }
            if (!decided) {
                std::string err;
                if (mv_build(*doc, e->file, e->actor, e->node, e->mesh, err)) state = 1;
                else e->err = err;
            }
        }
        e->ms = (float)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        e->state = state;
        waiting_--;
    }
}

}  // namespace dc
