// 12.11.2026 (S42): what the game will make of a model file before Replace... puts it in (modelcheck.h). The file is read the
// way dc_meshrep.cpp builds it: glTF - build_mesh (node names as they are), FBX and OBJ - ufbx_build (the game's load options,
// a name after its last '|' or ':'); a character's vertices by its skin (a glTF vertex with no weight goes to the origin),
// a still model's by its node.
#include "modelcheck.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "../deps/ufbx/ufbx.h"
#include "gltf_read.h"
#include "i18n.h"
#include "meshsig.h"
#include "motions.h"

namespace dc {

namespace {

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

struct XNode {
    std::string name;            // as in the file
    std::string key;             // as the game compares it: a glTF's name, an FBX's or an OBJ's after its last '|' or ':'
    int parent = -1;
    float t[3] = {0, 0, 0};      // its place in the world at rest (metres, Y up)
};
struct XMesh {                   // a node's mesh as the game builds it
    int node = -1;
    size_t tris = 0;
    bool skin = false;           // the game moves it by bone weights
    size_t loose = 0;            // vertices of a skinned glTF mesh with no weight
    std::map<int, double> wj;    // the weight on each joint node (-1: none)
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};   // the game's mm
    void grow(const float* m) {  // metres, Y up -> the game's mm, Y down, Z forward
        const float g[3] = {m[0] * 1000.f, -m[1] * 1000.f, -m[2] * 1000.f};
        for (int c = 0; c < 3; c++) { lo[c] = std::min(lo[c], g[c]); hi[c] = std::max(hi[c], g[c]); }
    }
};
struct XModel {
    std::vector<XNode> nodes;
    std::vector<XMesh> meshes;
    std::set<int> joints;        // the nodes the skins name
    bool fbx = false;            // read by ufbx (FBX, OBJ)
};

bool read_gltf(const fs::path& file, bool actor, XModel& x, std::string& err) {
    GDoc d;
    if (!d.load(file, err)) return false;
    try {
        const json& j = d.j;
        const size_t n = j.count("nodes") ? j["nodes"].size() : 0;
        std::vector<M4> L(n, m4id()), W(n, m4id());
        x.nodes.assign(n, XNode());
        for (size_t i = 0; i < n; i++) {
            const json& nd = j["nodes"][i];
            x.nodes[i].name = x.nodes[i].key = nd.value("name", std::string());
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
                    if (ci >= 0 && (size_t)ci < n) x.nodes[(size_t)ci].parent = (int)i;
                }
        }
        std::vector<char> done(n, 0);
        for (size_t i = 0; i < n; i++) {
            std::vector<int> chain;
            for (int k = (int)i; k >= 0 && !done[(size_t)k] && chain.size() < 256; k = x.nodes[(size_t)k].parent) chain.push_back(k);
            for (size_t c = chain.size(); c-- > 0;) {
                const int k = chain[c], p = x.nodes[(size_t)k].parent;
                W[(size_t)k] = p >= 0 ? m4mul(W[(size_t)p], L[(size_t)k]) : L[(size_t)k];
                done[(size_t)k] = 1;
            }
        }
        for (size_t i = 0; i < n; i++)
            for (int c = 0; c < 3; c++) x.nodes[i].t[c] = W[i].m[12 + c];
        for (size_t i = 0; i < n; i++) {
            const json& nd = j["nodes"][i];
            if (!nd.count("mesh")) continue;
            XMesh me;
            me.node = (int)i;
            const int mi = nd["mesh"].get<int>();
            const json* mesh = j.count("meshes") && mi >= 0 && mi < (int)j["meshes"].size() ? &j["meshes"][(size_t)mi] : nullptr;
            const json* skin = nullptr;
            if (actor && nd.count("skin") && j.count("skins")) {
                const int si = nd["skin"].get<int>();
                if (si >= 0 && si < (int)j["skins"].size()) skin = &j["skins"][(size_t)si];
            }
            std::vector<int> jnode;
            std::vector<M4> jm;
            if (skin && skin->count("joints")) {
                std::vector<float> ibm;
                int nc = 0;
                const bool have_ibm = skin->count("inverseBindMatrices") && d.floats((*skin)["inverseBindMatrices"].get<int>(), ibm, nc) && nc == 16;
                const json& joints = (*skin)["joints"];
                for (size_t k = 0; k < joints.size(); k++) {
                    const int jn = joints[k].get<int>();
                    const bool ok = jn >= 0 && (size_t)jn < n;
                    jnode.push_back(ok ? jn : -1);
                    if (ok) x.joints.insert(jn);
                    M4 ib = m4id();
                    if (have_ibm && (k + 1) * 16 <= ibm.size()) memcpy(ib.m, &ibm[k * 16], sizeof ib.m);
                    jm.push_back(ok ? m4mul(W[(size_t)jn], ib) : m4id());
                }
            }
            if (mesh && mesh->count("primitives"))
                for (auto& pr : (*mesh)["primitives"]) {
                    if (pr.value("mode", 4) != 4 || !pr.count("attributes")) continue;
                    const json& at = pr["attributes"];
                    std::vector<float> P, J, Wt, I;
                    int ncP = 0, ncJ = 0, ncW = 0, ncI = 0;
                    if (!at.count("POSITION") || !d.floats(at["POSITION"].get<int>(), P, ncP) || ncP != 3) continue;
                    const bool skinned = !jm.empty() && at.count("JOINTS_0") && at.count("WEIGHTS_0") &&
                                         d.floats(at["JOINTS_0"].get<int>(), J, ncJ) && ncJ == 4 &&
                                         d.floats(at["WEIGHTS_0"].get<int>(), Wt, ncW) && ncW == 4;
                    if (skinned) me.skin = true;
                    const size_t nv = P.size() / 3;
                    for (size_t v = 0; v < nv; v++) {
                        const float* p = &P[v * 3];
                        float o[3] = {0, 0, 0};
                        if (skinned) {
                            float ws = 0;
                            for (int k = 0; k < 4 && J.size() >= v * 4 + 4 && Wt.size() >= v * 4 + 4; k++) {
                                const float w = Wt[v * 4 + (size_t)k];
                                const int ji = (int)J[v * 4 + (size_t)k];
                                if (w <= 0 || ji < 0 || ji >= (int)jm.size()) continue;
                                float tp[3];
                                m4pt(jm[(size_t)ji], p, tp);
                                for (int c = 0; c < 3; c++) o[c] += w * tp[c];
                                ws += w;
                                me.wj[jnode[(size_t)ji]] += w;
                            }
                            if (ws > 0) for (int c = 0; c < 3; c++) o[c] /= ws;
                            else { me.loose++; me.wj[-1] += 1.0; }   // the game: at the origin, with the root bone
                        } else {
                            m4pt(W[i], p, o);
                        }
                        me.grow(o);
                    }
                    if (pr.count("indices") && d.floats(pr["indices"].get<int>(), I, ncI) && ncI == 1) me.tris += I.size() / 3;
                    else me.tris += nv / 3;
                }
            x.meshes.push_back(me);
        }
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

std::string ufbx_key(const ufbx_string& s) {
    std::string t(s.data ? s.data : "", s.data ? s.length : 0);
    const size_t p = t.find_last_of("|:");
    if (p != std::string::npos) t = t.substr(p + 1);
    return t;
}

bool read_ufbx(const fs::path& file, bool actor, XModel& x, std::string& err) {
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
    if (!sc) { err = std::string(ue.description.data, ue.description.length); return false; }
    x.fbx = true;
    const size_t n = sc->nodes.count;
    x.nodes.assign(n, XNode());
    for (size_t i = 0; i < n; i++) {
        const ufbx_node* nd = sc->nodes.data[i];
        XNode& xn = x.nodes[i];
        xn.name.assign(nd->name.data ? nd->name.data : "", nd->name.data ? nd->name.length : 0);
        xn.key = ufbx_key(nd->name);
        xn.parent = nd->parent && nd->parent->typed_id < n ? (int)nd->parent->typed_id : -1;
        const ufbx_vec3 t = nd->node_to_world.cols[3];
        xn.t[0] = (float)t.x; xn.t[1] = (float)t.y; xn.t[2] = (float)t.z;
    }
    std::vector<uint32_t> tri;
    for (size_t i = 0; i < n; i++) {
        const ufbx_node* nd = sc->nodes.data[i];
        const ufbx_mesh* me = nd->mesh;
        if (!me) continue;
        XMesh xm;
        xm.node = (int)i;
        const ufbx_skin_deformer* skin = actor && me->skin_deformers.count ? me->skin_deformers.data[0] : nullptr;
        auto joint = [&](uint32_t ci) {
            const ufbx_skin_cluster* cl = ci < skin->clusters.count ? skin->clusters.data[ci] : nullptr;
            return cl && cl->bone_node && cl->bone_node->typed_id < n ? (int)cl->bone_node->typed_id : -1;
        };
        if (skin)
            for (uint32_t k = 0; k < (uint32_t)skin->clusters.count; k++)
                if (joint(k) >= 0) x.joints.insert(joint(k));
        tri.resize(me->max_face_triangles * 3 + 3);
        for (size_t fi = 0; fi < me->faces.count; fi++) {
            const uint32_t nt = ufbx_triangulate_face(tri.data(), tri.size(), me, me->faces.data[fi]);
            xm.tris += nt;
            for (uint32_t t = 0; t < nt * 3; t++) {
                const uint32_t ix = tri[t];
                const ufbx_vec3 p = ufbx_get_vertex_vec3(&me->vertex_position, ix);
                const uint32_t vi = ix < me->vertex_indices.count ? me->vertex_indices.data[ix] : 0;
                float op[3] = {0, 0, 0};
                bool skinned = false;
                if (skin && vi < skin->vertices.count && skin->vertices.data[vi].num_weights) {
                    const ufbx_skin_vertex sv = skin->vertices.data[vi];
                    double ws = 0;
                    for (uint32_t k = 0; k < sv.num_weights; k++) {
                        const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + k];
                        if (sw.weight <= 0 || sw.cluster_index >= skin->clusters.count) continue;
                        const ufbx_vec3 tp = ufbx_transform_position(&skin->clusters.data[sw.cluster_index]->geometry_to_world, p);
                        op[0] += (float)(sw.weight * tp.x); op[1] += (float)(sw.weight * tp.y); op[2] += (float)(sw.weight * tp.z);
                        ws += sw.weight;
                    }
                    if (ws > 0) {
                        skinned = true;
                        for (int c = 0; c < 3; c++) op[c] /= (float)ws;
                    }
                }
                if (!skinned) {
                    const ufbx_vec3 tp = ufbx_transform_position(&nd->geometry_to_world, p);
                    op[0] = (float)tp.x; op[1] = (float)tp.y; op[2] = (float)tp.z;
                }
                xm.grow(op);
            }
        }
        // the weights, each vertex once; a vertex with none moves with its mesh node's bone (the game: rigid)
        if (skin)
            for (size_t v = 0; v < me->num_vertices; v++) {
                double ws = 0;
                if (v < skin->vertices.count) {
                    const ufbx_skin_vertex sv = skin->vertices.data[v];
                    for (uint32_t k = 0; k < sv.num_weights; k++) {
                        const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + k];
                        if (sw.weight <= 0 || sw.cluster_index >= skin->clusters.count) continue;
                        xm.wj[joint(sw.cluster_index)] += sw.weight;
                        ws += sw.weight;
                    }
                }
                if (ws > 0) xm.skin = true;
                else xm.wj[(int)i] += 1.0;
            }
        x.meshes.push_back(xm);
    }
    ufbx_free_scene(sc);
    return true;
}

// ---------------------------------------------------------------- what the game makes of it
int node_bone(const XModel& x, int i) {   // dc_meshrep.cpp node_bone: the first bone name up from the node (255: none)
    for (int g = 0; i >= 0 && (size_t)i < x.nodes.size() && g < 256; i = x.nodes[(size_t)i].parent, g++) {
        const int b = bone_of_node_name(x.nodes[(size_t)i].key);
        if (b >= 0) return b;
    }
    return 255;
}

void say(ModelCheck& out, bool warn, const std::string& s) {
    out.lines.push_back({s, warn});
    if (warn) out.warns++;
}

std::string names_list(const std::vector<std::string>& v, size_t most = 4) {
    std::string s;
    for (size_t i = 0; i < v.size() && i < most; i++) s += (i ? ", " : "") + (v[i].empty() ? std::string(T("(no name)", "(без имени)")) : v[i]);
    if (v.size() > most) s += strfmt(T(" and %d more", " и ещё %d"), (int)(v.size() - most));
    return s;
}

struct Box {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    void add(const XMesh& m) {
        if (m.lo[0] > m.hi[0]) return;
        for (int c = 0; c < 3; c++) { lo[c] = std::min(lo[c], m.lo[c]); hi[c] = std::max(hi[c], m.hi[c]); }
    }
    bool ok() const { return lo[0] <= hi[0]; }
};

const char* axis_name(int c) {
    if (c == 0) return T("X (sideways)", "X (вбок)");
    if (c == 1) return T("Y (up)", "Y (вверх)");
    return T("Z (forward)", "Z (вперёд)");
}

int longest(const float e[3]) {   // the axis of the longest side when it is clearly the longest (-1: none)
    int a = 0;
    for (int c = 1; c < 3; c++) if (e[c] > e[a]) a = c;
    float second = 0;
    for (int c = 0; c < 3; c++) if (c != a) second = std::max(second, e[c]);
    return e[a] > 1.f && e[a] >= 1.4f * second ? a : -1;
}

std::string num(float v) {   // 1000, not 1e+03
    return v >= 100.f ? strfmt("%.0f", v) : strfmt("%.3g", v);
}

std::string times_text(float r) {   // "100 times bigger", "в 100 раз больше", "в 2.5 раза меньше"
    const bool big = r >= 1.f;
    const float k = big ? r : (r > 0 ? 1.f / r : 0.f);
    const std::string n = k >= 10.f ? strfmt("%.0f", k) : strfmt("%.2g", k);
    if (g_lang != LANG_RU) return n + (big ? " times bigger" : " times smaller");
    const long i = atol(n.c_str());
    const bool raza = n.find_first_of(".e") != std::string::npos || (i % 10 >= 2 && i % 10 <= 4 && !(i % 100 >= 12 && i % 100 <= 14));
    return "в " + n + (raza ? " раза " : " раз ") + (big ? "больше" : "меньше");
}

// the size against the game's (limit - how many times bigger or smaller warns), its longest side, its place (still models)
void size_check(const ModelRef& ref, const Box& b, float limit, bool place, ModelCheck& out) {
    if (!ref.box || !b.ok()) return;
    float eg[3], em[3];
    for (int c = 0; c < 3; c++) { eg[c] = ref.hi[c] - ref.lo[c]; em[c] = b.hi[c] - b.lo[c]; }
    const float bg = std::max(eg[0], std::max(eg[1], eg[2])), bm = std::max(em[0], std::max(em[1], em[2]));
    if (bg < 1.f) return;
    const float r = bm / bg;
    if (r > limit || r < 1.f / limit) {
        say(out, true, strfmt(T("Size %s m, %s than the game's (%s m): check the units - the game reads metres, as Export writes",
                                 "Размер %s м, %s, чем у игры (%s м): проверь единицы - игра читает метры, как пишет выгрузка"),
                               num(bm / 1000.f).c_str(), times_text(r).c_str(), num(bg / 1000.f).c_str()));
    } else {
        say(out, false, strfmt(T("Size %.2f m (the game's %.2f m)", "Размер %.2f м (у игры %.2f м)"), bm / 1000.f, bg / 1000.f));
    }
    const int ag = longest(eg), am = longest(em);
    if (ag >= 0 && am >= 0 && ag != am)
        say(out, true, strfmt(T("Its longest side is along %s, the game's along %s: check the up axis on export (Y up)",
                                 "Самая длинная сторона - по %s, у игры - по %s: проверь ось «вверх» при выгрузке (Y вверх)"),
                               axis_name(am), axis_name(ag)));
    if (!place) return;
    float d2 = 0;
    for (int c = 0; c < 3; c++) {
        const float dc = (b.lo[c] + b.hi[c] - ref.lo[c] - ref.hi[c]) * 0.5f;
        d2 += dc * dc;
    }
    const float d = std::sqrt(d2);
    if (d > 1000.f && d > 0.5f * bg)
        say(out, true, strfmt(T("It is %s m off the game's place: the game draws it where its triangles are (Export keeps the place)",
                                 "Она в %s м от места у игры: игра рисует её там, где её треугольники (выгрузка сохраняет место)"),
                               num(d / 1000.f).c_str()));
}

// the rest pose: the direction from each bone to its child against the game's (the game turns each bone from its own rest)
void pose_check(const XModel& x, const ModelRef& ref, ModelCheck& out) {
    const int nb = (int)ref.bone_names.size();
    if ((int)ref.rest.size() != nb || (int)ref.parent.size() != nb) return;
    std::vector<int> jn((size_t)nb, -1);   // the joint the game takes each bone's place from
    for (int j : x.joints) {
        const int b = bone_of_node_name(x.nodes[(size_t)j].key);
        if (b >= 0 && b < nb && jn[(size_t)b] < 0) jn[(size_t)b] = j;
    }
    auto at = [&](int b, float* o) {
        const float* t = x.nodes[(size_t)jn[(size_t)b]].t;
        o[0] = t[0] * 1000.f; o[1] = -t[1] * 1000.f; o[2] = -t[2] * 1000.f;
    };
    if (ref.regina && nb == 15 && jn[1] >= 0 && jn[4] >= 0) {   // right and left: arm_r_upper, arm_l_upper
        float r[3], l[3];
        at(1, r);
        at(4, l);
        const float mx = r[0] - l[0], gx = ref.rest[1][0] - ref.rest[4][0];
        if (std::fabs(mx) > 10.f && std::fabs(gx) > 10.f && (mx > 0) != (gx > 0))
            say(out, true, T("Right and left are the other way round than the game's: the model faces backward, or arm_r and arm_l are swapped",
                             "Право и лево - наоборот, чем у игры: модель смотрит назад, или перепутаны arm_r и arm_l"));
    }
    std::map<int, float> off;   // a bone -> its worst turn from the game's rest (degrees)
    int compared = 0, bad = 0;
    for (int b = 0; b < nb; b++) {
        const int p = ref.parent[(size_t)b];
        if (p < 0 || p >= nb || jn[(size_t)b] < 0 || jn[(size_t)p] < 0) continue;
        float a[3], c[3], dm[3], dg[3];
        at(b, a);
        at(p, c);
        for (int k = 0; k < 3; k++) { dm[k] = a[k] - c[k]; dg[k] = ref.rest[(size_t)b][k] - ref.rest[(size_t)p][k]; }
        const float lm = std::sqrt(dm[0] * dm[0] + dm[1] * dm[1] + dm[2] * dm[2]), lg = std::sqrt(dg[0] * dg[0] + dg[1] * dg[1] + dg[2] * dg[2]);
        if (lm < 5.f || lg < 20.f) continue;
        compared++;
        const float cs = std::max(-1.f, std::min(1.f, (dm[0] * dg[0] + dm[1] * dg[1] + dm[2] * dg[2]) / (lm * lg)));
        const float deg = std::acos(cs) * 57.29578f;
        if (deg > 30.f) {
            bad++;
            off[p] = std::max(off[p], deg);
        }
    }
    if (!compared) return;
    if (compared >= 4 && bad * 10 >= compared * 6) {
        say(out, true, strfmt(T("The whole skeleton is turned against the game's rest pose (%d of %d bones by more than 30 degrees): check the up axis on export (Y up) and which way it faces",
                                 "Весь скелет повёрнут относительно позы покоя игры (%d из %d костей больше чем на 30 градусов): проверь ось «вверх» при выгрузке (Y вверх) и куда модель смотрит"),
                               bad, compared));
    } else if (!off.empty()) {
        std::vector<std::string> v;
        for (auto& kv : off) v.push_back(strfmt("%s %.0f", ref.bone_names[(size_t)kv.first].c_str(), kv.second));
        say(out, true, strfmt(T("The rest pose is not the game's (degrees): %s - pose it as Export does: the game turns each bone from its own rest pose",
                                 "Поза покоя не как у игры (градусы): %s - поставь её как в выгрузке: игра поворачивает каждую кость от своей позы покоя"),
                               names_list(v, 6).c_str()));
    } else {
        say(out, false, strfmt(T("Rest pose: as the game's (%d bones within 30 degrees)", "Поза покоя: как у игры (%d костей в пределах 30 градусов)"), compared));
    }
}

void check_actor(const XModel& x, const ModelRef& ref, ModelCheck& out) {
    const int nb = (int)ref.bone_names.size();
    size_t tris = 0;
    Box box;
    for (auto& m : x.meshes) {
        tris += m.tris;
        box.add(m);
    }
    if (!tris) {
        say(out, true, T("No triangles in the file: the game will show nothing in place of its model",
                         "В файле нет треугольников: игра ничего не покажет на месте своей модели"));
        return;
    }
    say(out, false, strfmt(T("%d mesh(es), %d triangles (the game's model: %d)", "Мешей: %d, треугольников: %d (у модели игры: %d)"),
                           (int)x.meshes.size(), (int)tris, ref.tris));
    if (nb <= 0) return;
    const std::string root = ref.root >= 0 && ref.root < nb ? ref.bone_names[(size_t)ref.root] : ref.bone_names[0];
    std::vector<char> have((size_t)nb, 0);
    std::vector<std::string> beyond, missing;
    for (auto& n : x.nodes) {
        const int b = bone_of_node_name(n.key);
        if (b >= 0 && b < nb) have[(size_t)b] = 1;
        else if (b >= nb && std::find(beyond.begin(), beyond.end(), n.name) == beyond.end()) beyond.push_back(n.name);
    }
    for (int b = 0; b < nb; b++)
        if (!have[(size_t)b]) missing.push_back(ref.bone_names[(size_t)b]);
    const int found = nb - (int)missing.size();
    int skinned = 0;
    for (auto& m : x.meshes) skinned += m.skin ? 1 : 0;
    if (skinned || found) {   // no skin and no bone names: the line of no skin says it all
        if (missing.empty())
            say(out, false, strfmt(T("Bones by name: %d of %d", "Кости по имени: %d из %d"), found, nb));
        else
            say(out, true, strfmt(T("Bones by name: %d of %d - no %s (the game moves each vertex by the bone of that name)",
                                     "Кости по имени: %d из %d - нет %s (игра двигает вершину костью с таким именем)"),
                                   found, nb, names_list(missing).c_str()));
    }
    if (!beyond.empty())
        say(out, true, strfmt(T("%s: the game's model has no such bone (it has %s ... %s) - their weight goes to %s",
                                 "%s: у модели игры нет такой кости (у неё %s ... %s) - их вес уходит в %s"),
                               names_list(beyond).c_str(), ref.bone_names[0].c_str(), ref.bone_names.back().c_str(), root.c_str()));
    if (!skinned) {   // each mesh moves with the bone above it (dc_meshrep.cpp node_bone), with none - with the root
        std::set<int> with;
        std::vector<std::string> on_root;
        for (auto& m : x.meshes) {
            const int b = node_bone(x, m.node);
            with.insert(b < nb ? b : ref.root);
            if (b >= nb) on_root.push_back(x.nodes[(size_t)m.node].name);
        }
        if (with.size() <= 1) {
            const int b = with.empty() ? ref.root : *with.begin();
            say(out, true, strfmt(T("No skin (bone weights): the game moves the whole model as one piece with %s",
                                     "Нет скина (весов костей): игра двигает всю модель одним куском с костью %s"),
                                   b >= 0 && b < nb ? ref.bone_names[(size_t)b].c_str() : root.c_str()));
        } else {
            say(out, false, strfmt(T("No skin: each of %d mesh(es) moves as one piece with the bone above it (%d bones)",
                                      "Нет скина: каждый из мешей (%d) двигается одним куском с костью выше него (костей: %d)"),
                                    (int)x.meshes.size(), (int)with.size()));
            if (!on_root.empty())
                say(out, true, strfmt(T("%d mesh(es) with no bone above them move with %s, not with the arms and legs: %s",
                                         "Мешей без кости выше них: %d - они двигаются с костью %s, а не с руками и ногами: %s"),
                                       (int)on_root.size(), root.c_str(), names_list(on_root).c_str()));
        }
    } else {
        std::vector<std::string> on_root, on_bone;
        for (auto& m : x.meshes) {
            if (m.skin) continue;
            (node_bone(x, m.node) < nb ? on_bone : on_root).push_back(x.nodes[(size_t)m.node].name);
        }
        if (!on_root.empty())
            say(out, true, strfmt(T("%d mesh(es) with no weights and no bone above them move with %s, not with the arms and legs: %s",
                                     "Мешей без весов и без кости выше них: %d - они двигаются с костью %s, а не с руками и ногами: %s"),
                                   (int)on_root.size(), root.c_str(), names_list(on_root).c_str()));
        if (!on_bone.empty())
            say(out, false, strfmt(T("%d mesh(es) with no weights move with the bone above them: %s",
                                      "Мешей без весов: %d - они двигаются с костью выше них: %s"),
                                    (int)on_bone.size(), names_list(on_bone).c_str()));
        double all = 0, lost = 0;
        for (auto& m : x.meshes) {
            if (!m.skin) continue;
            for (auto& kv : m.wj) {
                all += kv.second;
                if ((kv.first >= 0 ? node_bone(x, kv.first) : 255) >= nb) lost += kv.second;
            }
        }
        std::vector<std::string> up, none;
        for (int jn : x.joints) {
            if (bone_of_node_name(x.nodes[(size_t)jn].key) >= 0) continue;
            (node_bone(x, jn) < nb ? up : none).push_back(x.nodes[(size_t)jn].name);
        }
        if (all > 0 && lost / all > 0.005) {
            const std::string which = none.empty() ? std::string() : " (" + names_list(none) + ")";
            say(out, true, strfmt(T("%.0f%% of the weight is on joints the game does not know, with no bone name above them%s: those vertices move with %s",
                                     "%.0f%% веса - на суставах, которых игра не знает, и выше них нет имени кости%s: эти вершины двигаются с костью %s"),
                                   100.0 * lost / all, which.c_str(), root.c_str()));
        }
        if (!up.empty())
            say(out, false, strfmt(T("%d joint(s) with names the game does not know (%s): their weight goes to the named bone above them",
                                      "Суставов с именами, которых игра не знает: %d (%s) - их вес уходит в кость с именем выше них"),
                                    (int)up.size(), names_list(up).c_str()));
        size_t loose = 0;
        for (auto& m : x.meshes) loose += m.skin ? m.loose : 0;
        if (loose)
            say(out, true, strfmt(T("%d vertex(es) of skinned meshes have no weight: the game puts them at the model's origin",
                                     "Вершин без веса в мешах со скином: %d - игра ставит их в начало координат модели"),
                                   (int)loose));
        pose_check(x, ref, out);
    }
    size_check(ref, box, 1.5f, false, out);
    out.retarget = out.warns > 0 && (skinned > 0 || x.meshes.size() >= 2);   // 12.11.2026 (S43): joints to put on the game's bones
}

int digits_group(const std::string& s, size_t k) {   // the number after k (-1: not 1-4 digits to the end)
    if (k >= s.size() || s.size() - k > 4) return -1;
    for (size_t i = k; i < s.size(); i++)
        if (!isdigit((unsigned char)s[i])) return -1;
    return atoi(s.c_str() + k);
}
int exact_group(const std::string& key) {   // group_NN as the game names a part (-1: not)
    if (key.compare(0, 6, "group_") != 0) return -1;
    const int g = digits_group(key, 6);
    return g >= 0 && strfmt("group_%02d", g) == key ? g : -1;
}
int near_group(const std::string& key) {    // a name meant as group_NN: Group_03, group_5, group_05.001, group 05 (-1: not)
    std::string s;
    for (char c : key) s += (char)tolower((unsigned char)c);
    const size_t dot = s.find('.');
    if (dot != std::string::npos) s.resize(dot);
    if (s.compare(0, 5, "group") != 0) return -1;
    size_t k = 5;
    while (k < s.size() && (s[k] == '_' || s[k] == ' ' || s[k] == '-')) k++;
    return digits_group(s, k);
}

void check_parts(const XModel& x, const ModelRef& ref, ModelCheck& out) {
    const int ng = std::max(1, ref.groups);
    std::vector<size_t> tris((size_t)ng, 0);
    std::vector<int> nodes((size_t)ng, 0), meshes((size_t)ng, 0);
    std::vector<std::string> beyond, nearby, outside;
    for (auto& n : x.nodes) {
        const int g = exact_group(n.key);
        if (g >= ng) {
            if (std::find(beyond.begin(), beyond.end(), n.name) == beyond.end()) beyond.push_back(n.name);
        } else if (g >= 0) {
            nodes[(size_t)g]++;
        } else {
            const int k = near_group(n.key);
            if (k >= 0) nearby.push_back(n.name + " -> " + strfmt("group_%02d", k));
        }
    }
    Box box;
    size_t all = 0;
    for (auto& m : x.meshes) {
        std::set<int> in;   // the parts it is in: a node group_NN up from it (dc_meshrep.cpp build_mesh)
        for (int i = m.node, guard = 0; i >= 0 && (size_t)i < x.nodes.size() && guard < 256; i = x.nodes[(size_t)i].parent, guard++) {
            const int g = exact_group(x.nodes[(size_t)i].key);
            if (g >= 0 && g < ng) in.insert(g);
        }
        if (in.empty()) {
            outside.push_back(x.nodes[(size_t)m.node].name);
            continue;
        }
        for (int g : in) {
            tris[(size_t)g] += m.tris;
            meshes[(size_t)g]++;
        }
        all += m.tris;
        box.add(m);
    }
    std::vector<std::string> missing, empty;
    int have = 0;
    for (int g = 0; g < ng; g++) {
        const std::string nm = strfmt("group_%02d", g);
        const bool game_has = g >= (int)ref.group_tris.size() || ref.group_tris[(size_t)g] > 0;
        if (!nodes[(size_t)g] || !meshes[(size_t)g]) {
            if (game_has) missing.push_back(nm);
            continue;
        }
        if (!tris[(size_t)g]) {
            empty.push_back(nm);
            continue;
        }
        have++;
    }
    say(out, false, strfmt(T("Parts: %d of %d in the file (group_00 ... group_%02d), %d triangles (the game's: %d)",
                             "Частей в файле: %d из %d (group_00 ... group_%02d), треугольников: %d (у игры: %d)"),
                           have, ng, ng - 1, (int)all, ref.tris));
    if (!missing.empty())
        say(out, true, strfmt(T("No %s with a mesh under it: the game keeps its own part there",
                                 "Нет %s с мешем под ним: там игра оставляет свою часть"),
                               names_list(missing, 6).c_str()));
    if (!empty.empty())
        say(out, true, strfmt(T("%s: no triangles - the game shows nothing there", "%s: нет треугольников - там игра ничего не покажет"),
                               names_list(empty, 6).c_str()));
    if (!outside.empty())
        say(out, true, strfmt(T("%d mesh node(s) outside group_00 ... group_%02d: the game does not show them (%s)",
                                 "Узлов с мешем: %d вне group_00 ... group_%02d - игра их не покажет (%s)"),
                               (int)outside.size(), ng - 1, names_list(outside).c_str()));
    if (!nearby.empty())
        say(out, true, strfmt(T("Names close to group_NN the game does not take (it takes the exact name): %s",
                                 "Имена, похожие на group_NN, которые игра не возьмёт (нужно точное имя): %s"),
                               names_list(nearby).c_str()));
    if (!beyond.empty())
        say(out, true, strfmt(T("%s: the model has %d parts (group_00 ... group_%02d) - not used",
                                 "%s: у модели %d частей (group_00 ... group_%02d) - не используется"),
                               names_list(beyond).c_str(), ng, ng - 1));
    size_check(ref, box, 3.f, true, out);
}

void check_single(const XModel& x, const ModelRef& ref, ModelCheck& out) {
    size_t tris = 0;
    Box box;
    for (auto& m : x.meshes) {
        tris += m.tris;
        box.add(m);
    }
    if (!tris) {
        say(out, true, T("No triangles in the file: the game will show nothing in place of its model",
                         "В файле нет треугольников: игра ничего не покажет на месте своей модели"));
        return;
    }
    say(out, false, strfmt(T("%d triangles (the game's model: %d)", "Треугольников: %d (у модели игры: %d)"), (int)tris, ref.tris));
    size_check(ref, box, 3.f, true, out);
}

void ref_grow(ModelRef& r, const float* p) {
    if (!r.box) {
        for (int c = 0; c < 3; c++) r.lo[c] = r.hi[c] = p[c];
        r.box = true;
        return;
    }
    for (int c = 0; c < 3; c++) { r.lo[c] = std::min(r.lo[c], p[c]); r.hi[c] = std::max(r.hi[c], p[c]); }
}

}  // namespace

void model_ref_actor(const ActorPart& a, ModelRef& r) {
    r = ModelRef();
    r.kind = 0;
    const Model& md = a.model;
    const int nb = (int)md.bones.size();
    std::vector<BoneXf> rest;
    rest_bones(md, rest);
    for (int b = 0; b < nb; b++) {
        r.bone_names.push_back(bone_node_name(a, b));
        r.parent.push_back(md.bones[(size_t)b].parent);
        r.rest.push_back({rest[(size_t)b].t[0], rest[(size_t)b].t[1], rest[(size_t)b].t[2]});
    }
    for (int b = 0; b < nb; b++)
        if (r.parent[(size_t)b] < 0) { r.root = b; break; }
    r.regina = a.kind == "regina" && nb == 15;
    for (auto& p : md.prims) {   // the rest pose, as sig_actor
        r.tris++;
        for (int k = 0; k < 3; k++) {
            int vi = p.vi[k];
            if (vi >= (int)md.verts.size()) vi = 0;
            if (md.verts.empty()) break;
            const int b = vi < (int)md.vbone.size() ? md.vbone[(size_t)vi] : 0;
            float q[3];
            for (int c = 0; c < 3; c++) q[c] = md.verts[(size_t)vi][(size_t)c] + (b >= 0 && b < nb ? rest[(size_t)b].t[c] : 0.f);
            ref_grow(r, q);
        }
    }
}

void model_ref_mesh(const MeshPart& m, int groups, ModelRef& r) {
    r = ModelRef();
    r.groups = std::max(1, groups);
    r.kind = r.groups > 1 ? 2 : 1;
    r.group_tris.assign((size_t)r.groups, 0);
    for (auto& t : m.tris) {
        r.tris++;
        if (t.group < r.groups) r.group_tris[t.group]++;
        for (int k = 0; k < 3; k++) {
            const float q[3] = {(float)t.v[k].x, (float)t.v[k].y, (float)t.v[k].z};
            ref_grow(r, q);
        }
    }
}

bool model_check(const fs::path& file, const ModelRef& ref, ModelCheck& out) {
    out = ModelCheck();
    std::string ext = path_u8(file.extension());
    for (auto& c : ext) c = (char)tolower((unsigned char)c);
    XModel x;
    std::string err;
    const bool actor = ref.kind == 0;
    const bool ok = ext == ".fbx" || ext == ".obj" ? read_ufbx(file, actor, x, err) : read_gltf(file, actor, x, err);
    if (!ok) {
        say(out, true, std::string(T("The file cannot be read: ", "Файл не читается: ")) + err);
        out.summary = T("the check: the file cannot be read", "проверка: файл не читается");
        return false;
    }
    out.read = true;
    if (ref.kind == 0) check_actor(x, ref, out);
    else if (ref.kind == 2) check_parts(x, ref, out);
    else check_single(x, ref, out);
    out.summary = out.warns ? strfmt(T("the check: %d warning(s)", "проверка: предупреждений - %d"), out.warns)
                            : std::string(T("the check: nothing to warn about", "проверка: без замечаний"));
    return true;
}

}  // namespace dc
