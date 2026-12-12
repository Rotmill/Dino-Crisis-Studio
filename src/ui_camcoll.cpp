// ui_camcoll.cpp - the camera collision of a room (08.11.2026, S22g; player: "in the editing of the rooms and the geometry - tools
// to edit the collision, my added collision, in these rooms; or its automatic making and its editing"). The faces the camera
// behind Regina stops at (camcoll.h): read from the work package's collision\ (its file there), else from the game's own - the
// pack of DinoCrisisME.exe beside the mods folder, its exported_rooms\collision, or the dev's the RoomBake is of. Save writes
// collision\<the name the game reads> of the work package; the same as the game's - the file goes. The view: the edges of its
// faces (a part with groups of the room cyan -> pink; off in the state the view shows - dim); a click picks a piece (the faces
// that touch), Alt - one face, a double click - its part, Shift adds or takes away (S89: was Ctrl); the knobs move it (Shift:
// height) and resize it (its sides, its top, its foot); Delete, Ctrl+D, Ctrl+A, Esc, F; the right button - a box or a wall there.
// The panel: the file and where it is from, the picked (position, size, its part's name and groups), Add box, Add wall, Make
// automatically. 21.11.2026 (S89, the player: "to move the edges of the cubes, and the bottom too ... out of a square drag a
// triangle"; "pick an edge, press Chamfer, set its size - several edges at once too"; "pick a polygon of an object, the whole
// object, and Make collision for this object, a simplified one" with Ctrl / Ctrl+Shift and the left button): the Edge way of
// picking (its knob drags the picked edges, onto a corner near it; Chamfer with its size live), Ctrl+click - the room's
// polygons, Ctrl+double click - its object, Make collision for it. 22.11.2026 (S90, the player: "when I move a face it comes off the
// mesh ... it must hold together"; "first of all along its normal"; "an edge - along the axes, depending on where I pull it";
// "Ctrl and two clicks - the object, at once ... added to the polygons picked"): a face of a piece drags along its normal, the faces
// round it following (Alt: across, as before); an edge along X, Y or Z, the one the drag on the screen goes the most along (Alt:
// across); a Ctrl+double click adds its object to the room's polygons picked before it (as slow as Windows takes a double click).
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <unordered_set>

#include "camauto.h"
#include "camcoll.h"
#include "core.h"
#include "packs.h"
#include "pieces.h"
#include "roomcalc.h"
#include "ui.h"
#include "ui_names.h"

#ifdef _WIN32
// 22.11.2026 (S90): user32's (not all of windows.h for one: its macros)
extern "C" __declspec(dllimport) unsigned int __stdcall GetDoubleClickTime(void);
#endif

namespace dc {

// 21.11.2026 (S89): ui_rooms.cpp's test of two triangles within tol mm (9 numbers each), for the object of the room's polygons
bool ov_tris_near(const double* A, const double* B, double tol);

namespace {

constexpr float kMinSide = 10;          // the least a side or the top leaves of the picked (mm)
constexpr float kBoxHalf = 500;         // a new box: 1 x 1 m, 2.5 m high
constexpr float kBoxH = 2500;
constexpr float kWallW = 2000;          // a new wall: 2 x 2.5 m, facing the view
constexpr float kWallH = 2500;
constexpr float kAutoMinH = 2500;       // Make automatically from the walls: as high as the room, 2.5 to 8 m
constexpr float kAutoMaxH = 8000;
constexpr double kAutoArea = 40000;     // from the room: its faces under 0.04 m2 are left out
constexpr double kAutoUpright = 0.35;   //   and the ones lying more than that (|n.y| of the normal): floors, ceilings
const char* const kAutoWalls = "auto walls";
const char* const kAutoRoom = "auto room";
const char* const kAutoShape = "auto shape";   // 21.11.2026 (S82): "auto shape shell", "auto shape box 3", "auto shape octagon 1"

uint64_t ccx_mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}

// what the mesh is (its numbers and names): the view's lines are made again when it changes
uint64_t ccx_mesh(const CamMesh& m) {
    uint64_t h = 1469598103934665603ull;
    auto words = [&](const void* p, size_t n) {
        const uint32_t* w = (const uint32_t*)p;
        for (size_t i = 0; i < n; i++) h = (h ^ w[i]) * 1099511628211ull;
    };
    words(m.v.data(), m.v.size());
    h = ccx_mix(h, m.v.size());
    words(m.fv.data(), m.fv.size());
    words(m.fs.data(), m.fs.size());
    words(m.fp.data(), m.fp.size());
    h = ccx_mix(h, m.fv.size() * 31 + m.fs.size());
    for (const std::string& s : m.parts) {
        for (char c : s) h = (h ^ (unsigned char)c) * 1099511628211ull;
        h = ccx_mix(h, s.size());
    }
    return h;
}

std::string ccx_lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

bool ccx_slurp(const fs::path& p, std::string& out) {
    out.clear();
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return false;
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool ccx_same_dir(const fs::path& a, const fs::path& b) {
    return ccx_lower(path_u8(a.lexically_normal())) == ccx_lower(path_u8(b.lexically_normal()));
}

const MeshPart* ccx_room_mesh(const FileContent& c) {
    for (const MeshPart& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}

uint32_t ccx_group_addr(const MeshPart& mp, int g) {
    if (g < 0 || g >= (int)mp.hdrs.size()) return 0;
    return (mp.block_dest + mp.hdrs[(size_t)g]) & 0x1FFFFFu;
}

// the faces of f's piece: the ones of its part that share a corner with it, and theirs (sorted); (S89b) its open faces by place
// too - camcoll's cc_piece (a box imported with vertices of its own on each face was torn by an edge's drag, each face alone)
std::vector<int> ccx_piece(const CamMesh& m, int f0) {
    return cc_piece(m, f0);
}

// what a click on face f picks: 0 its piece, 1 the face, 2 its part (sorted)
std::vector<int> ccx_faces_for(const CamMesh& m, int f, int mode) {
    if (f < 0 || f >= m.nfaces()) return {};
    if (mode == 1) return {f};
    if (mode == 2) return cc_part_faces(m, m.fp[f]);
    return ccx_piece(m, f);
}

bool ccx_all_in(const std::vector<int>& a, const std::vector<int>& sorted_b) {
    for (int x : a)
        if (!std::binary_search(sorted_b.begin(), sorted_b.end(), x)) return false;
    return true;
}

// the picked faces' corners they share with faces not picked get vertices of their own (a move takes no face along)
void ccx_detach(CamMesh& m, const std::vector<int>& pick) {
    std::vector<char> in(m.nfaces(), 0);
    for (int f : pick)
        if (f >= 0 && f < m.nfaces()) in[f] = 1;
    std::vector<char> other(m.nverts(), 0);
    for (int f = 0; f < m.nfaces(); f++)
        if (!in[f])
            for (int k = 0; k < m.ncorn(f); k++) {
                const int v = m.corn(f)[k];
                if (v >= 0 && v < (int)other.size()) other[v] = 1;
            }
    std::map<int, int> nv;
    for (int f : pick) {
        if (f < 0 || f >= m.nfaces()) continue;
        for (int k = 0; k < m.ncorn(f); k++) {
            int& c = m.fv[(size_t)m.fs[f] + k];
            if (c < 0 || c >= (int)other.size() || !other[c]) continue;
            auto it = nv.find(c);
            if (it == nv.end()) {
                const float* p = m.vert(c);
                const float x = p[0], y = p[1], z = p[2];
                it = nv.emplace(c, cc_add_vert(m, x, y, z)).first;
            }
            c = it->second;
        }
    }
}

// the vertices' coordinate ax from [lo0, hi0] onto [lo1, hi1] (m: as at the drag's start)
void ccx_scale(CamMesh& m, const std::vector<int>& verts, int ax, float lo0, float hi0, float lo1, float hi1) {
    const float span = hi0 - lo0;
    if (std::fabs(span) < 1e-3f) return;
    for (int v : verts) {
        if (v < 0 || v >= m.nverts()) continue;
        float& p = m.v[(size_t)v * 3 + ax];
        p = lo1 + (p - lo0) / span * (hi1 - lo1);
    }
}

void ccx_face_lines(const CamMesh& m, int f, const float* c, std::unordered_set<uint64_t>& seen, std::vector<float>& out) {
    const int n = m.ncorn(f);
    const int* k = m.corn(f);
    for (int i = 0; i < n; i++) {
        const int a = k[i], b = k[(i + 1) % n];
        if (a < 0 || b < 0 || a >= m.nverts() || b >= m.nverts() || a == b) continue;
        const uint64_t key = a < b ? ((uint64_t)a << 32) | (uint32_t)b : ((uint64_t)b << 32) | (uint32_t)a;
        if (!seen.insert(key).second) continue;
        const float* p = m.vert(a);
        const float* q = m.vert(b);
        out.insert(out.end(), {p[0], p[1], p[2], c[0], c[1], c[2], q[0], q[1], q[2], c[0], c[1], c[2]});
    }
}

// the distinct sets of groups of the parts in the file's order (as the game numbers them: the first 31 count)
std::vector<std::vector<uint32_t>> ccx_tag_sets(const CamMesh& m) {
    std::vector<std::vector<uint32_t>> sets;
    std::vector<int> order;
    for (int p = 0; p < (int)m.parts.size(); p++)
        if (m.parts[p].empty()) order.insert(order.begin(), p);   // cc_write: the faces before any g first
        else order.push_back(p);
    for (int p : order) {
        std::vector<uint32_t> t = cc_tags(m.parts[p]);
        if (t.empty()) continue;
        std::sort(t.begin(), t.end());
        if (std::find(sets.begin(), sets.end(), t) == sets.end()) sets.push_back(t);
    }
    return sets;
}

// --ccam-probe: a gesture of ImGui's own mouse (ccam_feed) - the press at x, y, a drag by dx, dy, the release
struct CcGesture {
    bool on = false;
    int f = 0;
    float x = 0, y = 0, dx = 0, dy = 0;
    ImGuiID vp = 0;
    int mods = 0, clicks = 1;   // (S89) held through it: 1 Ctrl, 2 Shift, (S90) 4 Alt; 2 - a double click (no drag), (S90) 3 - a slow one
    double t1 = 0;              // (S90) the slow one's: its first press, the second gap s after it (at frame f2)
    float gap = 0;
    bool second = false;
    int f2 = 0;
};
CcGesture g_gest;
float g_img[2] = {0, 0}, g_vwh[2] = {0, 0};   // the view's image this frame (the screen)
ImGuiID g_vp = 0;
bool g_hon[48] = {};                          // the knobs this frame (id 10 the middle, 20..23 the sides, 30 the top, 31 the foot,
float g_hxy[48][2] = {};                      // 40 the picked edges'), image px

// the hovered face's set as the click would take it (made again when the mesh, the face or the mode changes)
struct CcHover {
    uint64_t key = 0;
    int face = -1, mode = -1;
    std::vector<int> faces;
};
CcHover g_hov;

// the panel's name field
char g_nbuf[64] = {0};
int g_npart = -1;
const DiscFile* g_nfile = nullptr;
std::string g_nfrom;
bool g_nactive = false;

// ---------------------------------------------------------------- 21.11.2026 (S89): edges, chamfers, the room's polygons
// a picked edge (the Edge way, ccam_mode_ 3): its ends and its part's name (an edit that leaves a part empty renumbers the rest)
struct CcEdge {
    std::string part;
    float a[3] = {0, 0, 0}, b[3] = {0, 0, 0};
};
std::vector<CcEdge> g_edges;
const DiscFile* g_edges_f = nullptr;
// a drag of the picked edges: the pieces it bends, the edges at its press, the move from the press (base: before Shift changed)
struct CcEdgeDrag {
    std::vector<std::vector<int>> pieces;
    std::vector<CcEdge> edges;
    float base[3] = {0, 0, 0}, d[3] = {0, 0, 0};
    bool snapped = false;
};
CcEdgeDrag g_edrag;
// the chamfer being sized: the mesh before it, its edges, its size; on while the mesh is one it made (Undo, Redo of its sizes)
struct CcChamfer {
    bool on = false;
    const DiscFile* f = nullptr;
    CamMesh base;
    uint64_t base_key = 0;
    std::vector<CcEdge> edges;
    int size = 150;
    struct Made {
        uint64_t key;
        int size, done;
    };
    std::vector<Made> made;   // the meshes it made: the size of each, the edges it cut
    int done = 0;
    std::string why;
};
CcChamfer g_cham;
// (S89b) the chamfer session over: no Undo, Redo brings it back
void ccx_cham_over() {
    g_cham.on = false;
    g_cham.made.clear();
}
// the room's polygons picked with Ctrl (their triangles as the view showed them): Make collision for it
struct CcRoomTri {
    float v[9];
    uint16_t group;
    uint8_t kind;   // MeshHit's: 0 the room, 1 a piece, 2 an item's model
};
std::vector<CcRoomTri> g_rpick;
const DiscFile* g_rpick_f = nullptr;
bool g_rgrow = false;   // the panel's Object: the view grows the pick to its object (it has the room's triangles)
bool g_rmake = false;   // the panel's Make collision for it: the view makes it (it has the room's groups)
float g_rmake_yaw = 0.0f;   // (S89b) the room's turn the last Make collision for it used (the probe says it)

int ccx_part_named(const CamMesh& m, const std::string& name) {
    for (int p = 0; p < (int)m.parts.size(); p++)
        if (m.parts[(size_t)p] == name) return p;
    return -1;
}

bool ccx_near3(const float* a, const float* b, float tol) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz <= tol * tol;
}

// (S89) a made shape's corner: one of its own within 0.5 mm, or a new one (on 0.01 mm). Its faces keep one corner where one of them
// dropped a side that short and the next did not (camauto's poly_from_planes: each face's own)
int ccx_corner(CamMesh& m, std::vector<int>& own, const std::array<float, 3>& q) {
    const float p[3] = {(float)std::llround(q[0] * 100.0) / 100.0f, (float)std::llround(q[1] * 100.0) / 100.0f,
                        (float)std::llround(q[2] * 100.0) / 100.0f};
    for (int v : own)
        if (ccx_near3(m.vert(v), p, 0.5f)) return v;
    own.push_back(cc_add_vert(m, p[0], p[1], p[2]));
    return own.back();
}

bool ccx_same_edge(const CcEdge& e, const CcEdge& o) {
    return e.part == o.part && ((ccx_near3(e.a, o.a, 0.5f) && ccx_near3(e.b, o.b, 0.5f)) || (ccx_near3(e.a, o.b, 0.5f) && ccx_near3(e.b, o.a, 0.5f)));
}

std::vector<int> ccx_edge_faces(const CamMesh& m, const CcEdge& e) {
    const int p = ccx_part_named(m, e.part);
    return p < 0 ? std::vector<int>() : cc_edge_faces(m, p, e.a, e.b);
}

// the pieces the edges are of, each once (each sorted)
std::vector<std::vector<int>> ccx_edge_pieces(const CamMesh& m, const std::vector<CcEdge>& es) {
    std::vector<std::vector<int>> out;
    std::vector<char> seen(m.nfaces(), 0);
    for (const CcEdge& e : es)
        for (int f : ccx_edge_faces(m, e)) {
            if (seen[(size_t)f]) continue;
            std::vector<int> p = ccx_piece(m, f);
            for (int g : p) seen[(size_t)g] = 1;
            out.push_back(std::move(p));
        }
    return out;
}

// ---------------------------------------------------------------- 22.11.2026 (S90, the player: "it comes off the mesh when I drag it
// ... it has to hold together"; "first of all along its normal"; "the edge first of all along the axes, by where I pull it")
// the pieces of the picked faces (each once, each sorted). Not whole pieces: the picked keep to theirs - the corners the pieces share
// with faces outside them get their own (as ccx_detach does), each piece's corners at one place made one: a move of the picked bends
// the faces round them, none torn off (true). Whole pieces: they come off the faces of other parts sharing their corners, as before
bool ccx_attach(CamMesh& m, const std::vector<int>& pick, std::vector<std::vector<int>>& pieces) {
    pieces.clear();
    std::vector<char> seen((size_t)m.nfaces(), 0), in((size_t)m.nfaces(), 0);
    size_t n = 0, np = 0;   // the faces of their pieces, the picked (each once)
    for (int f : pick) {
        if (f < 0 || f >= m.nfaces()) continue;
        if (!in[(size_t)f]) np++;
        in[(size_t)f] = 1;
        if (seen[(size_t)f]) continue;
        std::vector<int> p = ccx_piece(m, f);
        for (int g : p) seen[(size_t)g] = 1;
        n += p.size();
        pieces.push_back(std::move(p));
    }
    if (n <= np) {
        pieces.clear();
        ccx_detach(m, pick);
        return false;
    }
    std::vector<int> all;
    for (const auto& p : pieces) all.insert(all.end(), p.begin(), p.end());
    ccx_detach(m, all);
    for (const auto& p : pieces) cc_weld(m, p);
    return true;
}

// the picked are faces of pieces, not whole pieces (their drag keeps them to the rest: ccx_attach)
bool ccx_part_of_pieces(const CamMesh& m, const std::vector<int>& pick) {
    std::vector<char> in((size_t)m.nfaces(), 0), seen((size_t)m.nfaces(), 0);
    for (int f : pick)
        if (f >= 0 && f < m.nfaces()) in[(size_t)f] = 1;
    for (int f : pick) {
        if (f < 0 || f >= m.nfaces() || seen[(size_t)f]) continue;
        for (int g : ccx_piece(m, f)) {
            if (!in[(size_t)g]) return true;
            seen[(size_t)g] = 1;
        }
    }
    return false;
}

// after a move of the picked in their pieces (ccx_attach): the faces round them the move bent made sound - cut where bent, out where
// gone flat (cc_tidy) - the picked as they are; pick: their numbers now
void ccx_attach_end(CamMesh& m, const std::vector<std::vector<int>>& pieces, std::vector<int>& pick) {
    const int nf0 = m.nfaces();
    std::vector<char> pk((size_t)nf0, 0), mv((size_t)m.nverts(), 0), tid((size_t)nf0, 0);
    for (int f : pick)
        if (f >= 0 && f < nf0) pk[(size_t)f] = 1;
    for (int v : cc_face_verts(m, pick))
        if (v >= 0 && v < m.nverts()) mv[(size_t)v] = 1;
    std::vector<int> bent;
    for (const auto& p : pieces)
        for (int f : p) {
            if (f < 0 || f >= nf0 || pk[(size_t)f] || tid[(size_t)f]) continue;
            bool moved = false, bad = false;
            for (int k = 0; k < m.ncorn(f); k++) {
                const int v = m.corn(f)[k];
                if (v < 0 || v >= m.nverts()) bad = true;
                else if (mv[(size_t)v]) moved = true;
            }
            if (moved && !bad) {
                tid[(size_t)f] = 1;
                bent.push_back(f);
            }
        }
    if (bent.empty()) return;
    std::sort(bent.begin(), bent.end());
    const std::vector<int> out = cc_tidy(m, bent);
    // cc_tidy keeps the faces it was not given in their order, one each: the k-th of them is the k-th number not in out
    std::vector<int> to((size_t)nf0, -1);
    size_t oi = 0;
    int at = 0;
    for (int f = 0; f < nf0; f++) {
        if (tid[(size_t)f]) continue;
        while (oi < out.size() && out[oi] == at) {
            oi++;
            at++;
        }
        to[(size_t)f] = at++;
    }
    for (int& f : pick) f = f >= 0 && f < nf0 ? to[(size_t)f] : -1;
    pick.erase(std::remove(pick.begin(), pick.end(), -1), pick.end());
    std::sort(pick.begin(), pick.end());
}

// the picked faces' normal (out, of length 1): the sum of their areas along each; false where they face all ways (most of a box's
// faces) or have no area
bool ccx_normal(const CamMesh& m, const std::vector<int>& faces, float n[3]) {
    double s[3] = {0, 0, 0}, area = 0;
    for (int f : faces) {
        if (f < 0 || f >= m.nfaces()) continue;
        const int nc = m.ncorn(f);
        const int* cs = m.corn(f);
        if (nc < 3 || cs[0] < 0 || cs[0] >= m.nverts()) continue;
        const float* o = m.vert(cs[0]);
        double a[3] = {0, 0, 0};   // Newell's: twice the area, along the normal (out: the corners turn round it as camcoll keeps them)
        for (int i = 0; i < nc; i++) {
            const int u = cs[i], w = cs[(i + 1) % nc];
            if (u < 0 || w < 0 || u >= m.nverts() || w >= m.nverts()) continue;
            const double p[3] = {(double)m.vert(u)[0] - o[0], (double)m.vert(u)[1] - o[1], (double)m.vert(u)[2] - o[2]};
            const double q[3] = {(double)m.vert(w)[0] - o[0], (double)m.vert(w)[1] - o[1], (double)m.vert(w)[2] - o[2]};
            a[0] += (p[1] - q[1]) * (p[2] + q[2]);
            a[1] += (p[2] - q[2]) * (p[0] + q[0]);
            a[2] += (p[0] - q[0]) * (p[1] + q[1]);
        }
        area += std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        for (int k = 0; k < 3; k++) s[k] += a[k];
    }
    const double l = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (area < 2.0 || l < 0.3 * area) return false;
    for (int k = 0; k < 3; k++) n[k] = (float)(s[k] / l);
    return true;
}

// the move along the line through p (dir of length 1) the mouse made from (ax, ay) to (sx, sy) (image px), mm. A line the first's ray
// sees 25 degrees or more off end on: from where that ray comes nearest the line to where the second's does (p stays under the mouse);
// false where the second's goes within 10 degrees of along it or its nearest point is past the eye (it stays where it was). Nearer end
// on (that way it would leap): the mouse's move along the line's way on the screen, a pixel as long as one is at p over sin 25 degrees
// (as the first way at 25); seen end on (under a pixel for 5 % of the eye's distance): by the mouse's height (up - towards the view)
bool ccx_line_move(const View3D& v, const float p[3], const float dir[3], float ax, float ay, float sx, float sy, float& t) {
    auto along = [&](float x, float y, double& s) {
        float o[3], d[3];
        if (!v.ray(x, y, o, d)) return false;
        const double b = (double)dir[0] * d[0] + (double)dir[1] * d[1] + (double)dir[2] * d[2];
        const double den = 1.0 - b * b;
        if (den < 0.03) return false;   // sin 10 degrees, squared
        const double w[3] = {(double)p[0] - o[0], (double)p[1] - o[1], (double)p[2] - o[2]};
        const double dw = dir[0] * w[0] + dir[1] * w[1] + dir[2] * w[2], e = d[0] * w[0] + d[1] * w[1] + d[2] * w[2];
        if ((e - b * dw) / den < 0) return false;   // the ray's nearest point behind the eye
        s = (b * e - dw) / den;
        return true;
    };
    float o0[3], d0[3], o1[3], d1[3];
    if (!v.ray(ax, ay, o0, d0) || !v.ray(ax, ay + 1, o1, d1)) return false;
    const double b0 = (double)dir[0] * d0[0] + (double)dir[1] * d0[1] + (double)dir[2] * d0[2];
    if (1.0 - b0 * b0 >= 0.1786) {   // sin 25 degrees, squared
        double s0 = 0, s1 = 0;
        if (!along(ax, ay, s0) || !along(sx, sy, s1)) return false;
        t = (float)(s1 - s0);
        return true;
    }
    const float k0 = (p[0] - o0[0]) * d0[0] + (p[1] - o0[1]) * d0[1] + (p[2] - o0[2]) * d0[2];
    const float k1 = (p[0] - o1[0]) * d1[0] + (p[1] - o1[1]) * d1[1] + (p[2] - o1[2]) * d1[2];
    float px = 0;   // a pixel's length at p
    for (int k = 0; k < 3; k++) {
        const float g = (o1[k] + d1[k] * k1) - (o0[k] + d0[k] * k0);
        px += g * g;
    }
    const float gain = std::sqrt(px) / 0.4226f;   // mm a pixel of the mouse: sin 25 degrees
    float eye[3];
    v.eye_mm(eye);
    const float h = std::max(10.0f, 0.05f * std::sqrt((p[0] - eye[0]) * (p[0] - eye[0]) + (p[1] - eye[1]) * (p[1] - eye[1]) + (p[2] - eye[2]) * (p[2] - eye[2])));
    float c0x, c0y, c1x, c1y, ux = 0, uy = 0;   // the line's way on the screen at p (its end before the eye)
    if (v.project(p[0], p[1], p[2], c0x, c0y)) {
        if (v.project(p[0] + dir[0] * h, p[1] + dir[1] * h, p[2] + dir[2] * h, c1x, c1y)) {
            ux = c1x - c0x;
            uy = c1y - c0y;
        } else if (v.project(p[0] - dir[0] * h, p[1] - dir[1] * h, p[2] - dir[2] * h, c1x, c1y)) {
            ux = c0x - c1x;
            uy = c0y - c1y;
        }
    }
    const float ul = std::hypot(ux, uy);
    if (ul >= 1.0f) {
        t = ((sx - ax) * ux + (sy - ay) * uy) / ul * gain;
        return true;
    }
    const float to = dir[0] * (eye[0] - p[0]) + dir[1] * (eye[1] - p[1]) + dir[2] * (eye[2] - p[2]);
    t = (ay - sy) * gain * (to >= 0 ? 1.0f : -1.0f);
    return true;
}

// the world's axis (0 X, 1 Y, 2 Z) the mouse's move (mx, my px) goes along most on the screen at p, not one the view sees end on
// (under a fifth of the longest there); cur (the one it had) stays unless another goes along it by 0.1 more; -1: none yet (under 6 px)
int ccx_screen_axis(const View3D& v, const float p[3], float mx, float my, int cur) {
    const float ml = std::hypot(mx, my);
    if (ml < 6.0f) return cur;
    float eye[3];
    v.eye_mm(eye);
    const float h = std::max(10.0f, 0.05f * std::sqrt((p[0] - eye[0]) * (p[0] - eye[0]) + (p[1] - eye[1]) * (p[1] - eye[1]) + (p[2] - eye[2]) * (p[2] - eye[2])));
    float u[3][2] = {{0, 0}, {0, 0}, {0, 0}}, len[3] = {0, 0, 0}, lmax = 0;
    for (int k = 0; k < 3; k++) {
        float a[3] = {p[0], p[1], p[2]}, b[3] = {p[0], p[1], p[2]};
        a[k] -= h;
        b[k] += h;
        float sax, say, sbx, sby;
        if (!v.project(a[0], a[1], a[2], sax, say) || !v.project(b[0], b[1], b[2], sbx, sby)) continue;
        u[k][0] = sbx - sax;
        u[k][1] = sby - say;
        len[k] = std::hypot(u[k][0], u[k][1]);
        lmax = std::max(lmax, len[k]);
    }
    float cs[3] = {-1, -1, -1};
    int best = -1;
    for (int k = 0; k < 3; k++) {
        if (len[k] < 0.2f * lmax || len[k] < 1e-3f) continue;
        cs[k] = std::fabs(mx * u[k][0] + my * u[k][1]) / (ml * len[k]);
        if (best < 0 || cs[k] > cs[best]) best = k;
    }
    if (cur >= 0 && cur < 3 && cs[cur] >= 0 && best >= 0 && cs[cur] + 0.1f >= cs[best]) return cur;
    return best >= 0 ? best : cur;
}

// a drag of the middle (picked faces) or of the diamond (picked edges): the way it goes - 0 along a line (the faces' normal, the axis
// the edge's drag goes along), 1 across on the plane of its height (Alt; faces with no normal, a piece), 2 up and down (Shift: the
// manipulator's); from its anchor (the press, a change of the way): the knob's place, the mouse, the mouse's place on that plane
struct CcLineDrag {
    int way = -1;
    bool normal = false;   // the picked faces go along their normal n (a face, not a whole piece)
    float n[3] = {0, 0, 0};
    int axis = -1;         // the edge's: 0 X, 1 Y, 2 Z (-1: none yet)
    float p0[3] = {0, 0, 0};
    float m0[2] = {0, 0};
    float g0[2] = {0, 0};
    bool on_plane = false;   // g0 found (the mouse's ray met the plane)
    bool attached = false;   // the faces' drag: they keep to their pieces (ccx_attach)
    std::vector<std::vector<int>> pieces;
    std::vector<float> at0;   // the dragged corners' places at the press
};
CcLineDrag g_ld;

// (S90) a Ctrl+click on the room's polygons: the press of the last, where; the pick before it (a double click adds its object to
// that); a double click as slow as Windows takes one (ImGui's own is 0.3 s)
double g_rclick_t = -10.0;
float g_rclick_at[2] = {0, 0};
std::vector<CcRoomTri> g_rpick_was, g_rpick_then;   // then: as the click left it (Esc, None, Object since: no double click)
float ccx_dbl_time() {
#ifdef _WIN32
    const float w = (float)GetDoubleClickTime() / 1000.0f;
#else
    const float w = 0.5f;
#endif
    return std::max(ImGui::GetIO().MouseDoubleClickTime, std::min(w, 1.0f));
}

// the chamfers of the edges (camauto.h ca_chamfer), each piece's own: its faces replaced in its part. done - the edges cut; why -
// the first piece's that had none
bool ccx_chamfer(CamMesh& m, const std::vector<CcEdge>& es, float size, int& done, std::string& why) {
    done = 0;
    why.clear();
    std::vector<int> gone;
    bool any = false;
    for (const std::vector<int>& piece : ccx_edge_pieces(m, es)) {
        std::vector<std::vector<std::array<float, 3>>> faces, out;
        for (int f : piece) {
            std::vector<std::array<float, 3>> q;
            for (int k = 0; k < m.ncorn(f); k++) {
                const float* p = m.vert(m.corn(f)[k]);
                q.push_back({p[0], p[1], p[2]});
            }
            faces.push_back(q);
        }
        std::vector<CaEdgeAt> at;
        std::vector<char> in(m.nfaces(), 0);
        for (int f : piece) in[(size_t)f] = 1;
        for (const CcEdge& e : es) {
            bool mine = false;
            for (int f : ccx_edge_faces(m, e)) mine = mine || in[(size_t)f];
            if (mine) at.push_back({{e.a[0], e.a[1], e.a[2]}, {e.b[0], e.b[1], e.b[2]}});
        }
        int d = 0;
        std::string w;
        if (!ca_chamfer(faces, at, size, out, &d, &w)) {
            if (why.empty()) why = w;
            continue;
        }
        const int part = m.fp[(size_t)piece[0]];
        std::vector<int> own;   // its corners shared (within 0.5 mm)
        for (const auto& f : out) {
            std::vector<int> cs;
            for (const auto& q : f) {
                const int v = ccx_corner(m, own, q);
                if (cs.empty() || cs.back() != v) cs.push_back(v);
            }
            if (cs.size() > 1 && cs.front() == cs.back()) cs.pop_back();
            if (cs.size() >= 3) cc_add_face(m, part, cs);
        }
        gone.insert(gone.end(), piece.begin(), piece.end());
        done += d;
        any = true;
    }
    if (!gone.empty()) cc_del_faces(m, gone);   // the new faces first: no part is left empty in between
    return any;
}

// the panel's Chamfer: the picked edges cut at the last size, the session (its size live) on; msg - what it did, or why not
bool ccx_cham_start(CamMesh& M, const DiscFile* f, std::string& msg) {
    CamMesh m = M;
    int done = 0;
    std::string why;
    const int ne = (int)g_edges.size(), asked = g_cham.size;
    int size = asked;
    bool ok = ccx_chamfer(m, g_edges, (float)size, done, why);
    while (!ok && size > 5) {   // (S89) none cut at the last session's size: half of it, till one fits (5 mm the least)
        size = std::max(5, size / 2);
        m = M;
        ok = ccx_chamfer(m, g_edges, (float)size, done, why);
    }
    if (!ok) {
        msg = "No chamfer: " + why;
        return false;
    }
    g_cham.on = true;
    g_cham.f = f;
    g_cham.base = M;
    g_cham.base_key = ccx_mesh(M);
    g_cham.edges = g_edges;
    g_cham.size = size;
    g_cham.done = done;
    g_cham.why.clear();
    M = std::move(m);
    g_cham.made.assign(1, CcChamfer::Made{ccx_mesh(M), size, done});
    g_edges.clear();
    msg = strfmt("Chamfered %d edge%s", done, done == 1 ? "" : "s") + (done < ne ? strfmt(" of %d", ne) : std::string()) +
          (size != asked ? strfmt(", %d mm (%d mm is too big)", size, asked) : std::string()) + (why.empty() ? std::string() : " (" + why + ")");
    return true;
}

// the session's size: its chamfer made again from the mesh before it (too big - the last one stays, why says so)
bool ccx_cham_size(CamMesh& M, int size) {
    CamMesh m = g_cham.base;
    int done = 0;
    std::string why;
    // (S89) all or none: a size one piece is too big for keeps the last one (not that piece's chamfer gone)
    if (!ccx_chamfer(m, g_cham.edges, (float)size, done, why) || done < g_cham.done) {
        g_cham.why = why.empty() ? std::string("the chamfer is too big for the shape") : why;
        return false;
    }
    M = std::move(m);
    g_cham.size = size;
    g_cham.done = done;
    g_cham.why.clear();
    const uint64_t k = ccx_mesh(M);
    for (auto& p : g_cham.made)
        if (p.key == k) {
            p.size = size;
            p.done = done;
            return true;
        }
    g_cham.made.push_back(CcChamfer::Made{k, size, done});
    return true;
}

// 21.11.2026 (S89): the whole object of the seeds among the room's triangles - disp_object_of's rule (ui_rooms.cpp, S38b) on
// triangles: the seeds' parts (triangles sharing a corner) and the parts near them (their boxes within 3 mm, their triangles within
// 50 mm), none over 1.2 m, the whole within 2.5 m; a part over 1.2 m picked - itself alone. shell (if given, ccx_shell): the room's
// floor, walls and ceiling - no part joins through them, none of them is added, a seed of them is left out (all of them: none, why
// 1; ST104's desk shares corners with its floor and walls - its object was the whole room); the seeds' parts over 4 m still (the
// room's own, joined by its trims) - none, why 2. With the shell a big one (a part over 1.2 m picked) grows too: any part near it
// (their boxes and polygons within 50 mm), the whole within 4 m or half again the seeds' box - ST104's table: its top (3 m) was
// itself alone, its frame round the top (3.7 m) and the stand under the frame (80 mm under the top) left out. (S89b) Of its own
// model groups alone, a big part whose box touches one of it (3 mm) by that alone: the chairs under the table out
std::vector<int> ccx_object_of(const std::vector<CcRoomTri>& T, const std::vector<int>& seeds, const std::vector<char>* shell = nullptr,
                               int* why = nullptr, std::string* dbg = nullptr) {
    const size_t n = T.size();
    if (why) *why = 0;
    auto is_shell = [&](size_t i) { return shell && i < shell->size() && (*shell)[i] != 0; };
    std::vector<int> up(n);
    for (size_t i = 0; i < n; i++) up[i] = (int)i;
    auto root = [&](int a) {
        while (up[(size_t)a] != a) {
            up[(size_t)a] = up[(size_t)up[(size_t)a]];
            a = up[(size_t)a];
        }
        return a;
    };
    auto mm = [](float v) { return (int)std::lround(v); };
    std::unordered_map<uint64_t, int> corner;
    for (size_t i = 0; i < n; i++)
        for (int c = 0; c < 3 && !is_shell(i); c++) {
            const float* v = T[i].v + c * 3;
            const uint64_t k = ((uint64_t)(uint16_t)mm(v[0]) << 32) | ((uint64_t)(uint16_t)mm(v[1]) << 16) | (uint64_t)(uint16_t)mm(v[2]);
            const auto got = corner.emplace(k, (int)i);
            if (!got.second) up[(size_t)root((int)i)] = root(got.first->second);
        }
    struct Part {
        std::vector<int> tris;
        int lo[3] = {1 << 30, 1 << 30, 1 << 30}, hi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
        double diag = 0;
        bool shell = false;   // a triangle of the room's shell (alone)
    };
    auto diag_of = [](const int* lo, const int* hi) {
        double s = 0;
        for (int a = 0; a < 3; a++) s += (double)(hi[a] - lo[a]) * (hi[a] - lo[a]);
        return std::sqrt(s);
    };
    std::vector<Part> P;
    std::vector<int> part_of(n, -1);
    std::unordered_map<int, int> pr;
    for (size_t i = 0; i < n; i++) {
        const int r = root((int)i);
        auto it = pr.find(r);
        if (it == pr.end()) {
            it = pr.emplace(r, (int)P.size()).first;
            P.emplace_back();
        }
        Part& q = P[(size_t)it->second];
        part_of[i] = it->second;
        q.tris.push_back((int)i);
        q.shell = q.shell || is_shell(i);
        for (int c = 0; c < 3; c++)
            for (int a = 0; a < 3; a++) {
                q.lo[a] = std::min(q.lo[a], mm(T[i].v[c * 3 + a]));
                q.hi[a] = std::max(q.hi[a], mm(T[i].v[c * 3 + a]));
            }
    }
    for (Part& q : P) q.diag = diag_of(q.lo, q.hi);
    const double part_max = 1200.0, obj_max = 2500.0, box_tol = 3.0, gap = 50.0, room_max = 4000.0;
    std::vector<char> in(P.size(), 0);
    std::vector<int> todo;
    double big = 0;
    int olo[3] = {1 << 30, 1 << 30, 1 << 30}, ohi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
    bool shell_seed = false;
    for (int s : seeds) {
        if (s < 0 || s >= (int)n) continue;
        const int pi = part_of[(size_t)s];
        if (P[(size_t)pi].shell) {
            shell_seed = true;
            continue;
        }
        if (in[(size_t)pi]) continue;
        in[(size_t)pi] = 1;
        todo.push_back(pi);
        big = std::max(big, P[(size_t)pi].diag);
        for (int a = 0; a < 3; a++) {
            olo[a] = std::min(olo[a], P[(size_t)pi].lo[a]);
            ohi[a] = std::max(ohi[a], P[(size_t)pi].hi[a]);
        }
    }
    if (todo.empty() || big > room_max) {
        if (why) *why = todo.empty() ? (shell_seed ? 1 : 0) : 2;
        return {};
    }
    auto boxes_near = [](const int* alo, const int* ahi, const int* blo, const int* bhi, double t) {
        for (int a = 0; a < 3; a++)
            if (alo[a] > bhi[a] + t || blo[a] > ahi[a] + t) return false;
        return true;
    };
    auto tri_of = [&](int ti, double* D, int* lo, int* hi) {
        for (int a = 0; a < 3; a++) {
            lo[a] = 1 << 30;
            hi[a] = -(1 << 30);
        }
        for (int c = 0; c < 9; c++) {
            D[c] = (double)mm(T[(size_t)ti].v[c]);
            lo[c % 3] = std::min(lo[c % 3], (int)D[c]);
            hi[c % 3] = std::max(hi[c % 3], (int)D[c]);
        }
    };
    auto near_tris = [&](const Part& a, const Part& b) {
        for (int ta : a.tris) {
            double A[9];
            int alo[3], ahi[3];
            tri_of(ta, A, alo, ahi);
            if (!boxes_near(alo, ahi, b.lo, b.hi, gap)) continue;
            for (int tb : b.tris) {
                double B[9];
                int blo[3], bhi[3];
                tri_of(tb, B, blo, bhi);
                if (boxes_near(alo, ahi, blo, bhi, gap) && ov_tris_near(A, B, gap)) return true;
            }
        }
        return false;
    };
    const bool grow_big = shell != nullptr && big > part_max;
    const double add_max = grow_big ? 1e30 : part_max;
    const double whole_max = grow_big ? std::max(room_max, 1.5 * diag_of(olo, ohi)) : obj_max;
    const double btol = grow_big ? gap : box_tol;
    // (S89b) a big one grows by the parts of its own model groups alone (any triangle of the part in one of its seeds' triangles'
    // kind and group, the room's mesh groups): ST104's table - its top, frame and stand - has group 1 (its stand and frame some of 2
    // too); the chairs tucked under it stand on bases of group 0, 1 mm off its stand - through them the seats and backs joined it. A
    // big part of its groups (over 1.2 m) whose box touches or goes into one of it (within 3 mm, as the small rule's) joins by that
    // alone: the table's frame round its top, the stand under the frame (their polygons over 50 mm off the top's; S89 took them
    // through the items on the table and the chairs); any other - by its polygons within 50 mm, as before (a chair's seat 25 mm off
    // the stand's box stays out)
    auto gkey = [&](size_t t) { return ((int)T[t].kind << 16) | (int)T[t].group; };
    std::set<int> sg;
    if (grow_big)
        for (int pi : todo)
            for (int t : P[(size_t)pi].tris) sg.insert(gkey((size_t)t));
    auto of_seeds = [&](const Part& b) {
        for (int t : b.tris)
            if (sg.count(gkey((size_t)t))) return true;
        return false;
    };
    std::vector<char> other(P.size(), 0);   // near it, of another group: left out (the probe's list)
    for (size_t h = 0; (grow_big || big <= part_max) && h < todo.size(); h++) {
        const Part& a = P[(size_t)todo[h]];
        for (size_t j = 0; j < P.size(); j++) {
            const Part& b = P[j];
            if (in[j] || b.shell || b.diag > add_max || !boxes_near(a.lo, a.hi, b.lo, b.hi, btol)) continue;
            if (grow_big && !of_seeds(b)) {
                if (dbg && !other[j] && near_tris(a, b)) other[j] = 1;
                continue;
            }
            int nlo[3], nhi[3];
            for (int x = 0; x < 3; x++) {
                nlo[x] = std::min(olo[x], b.lo[x]);
                nhi[x] = std::max(ohi[x], b.hi[x]);
            }
            const bool touch = grow_big && b.diag > part_max && boxes_near(a.lo, a.hi, b.lo, b.hi, box_tol);
            if (diag_of(nlo, nhi) > whole_max || (!touch && !near_tris(a, b))) continue;
            in[j] = 1;
            todo.push_back((int)j);
            std::copy(nlo, nlo + 3, olo);
            std::copy(nhi, nhi + 3, ohi);
        }
    }
    if (dbg) {   // (S89, the probe) the parts round it left out and why; the shell under it
        auto gap_of = [](const int* alo, const int* ahi, const int* blo, const int* bhi) {
            int g = -(1 << 30);
            for (int a = 0; a < 3; a++) g = std::max(g, std::max(alo[a] - bhi[a], blo[a] - ahi[a]));
            return g;
        };
        int nin = 0;
        for (size_t j = 0; j < P.size(); j++) nin += in[j] ? 1 : 0;
        *dbg += strfmt("  %d parts in it, the seeds' biggest %.0f mm; ", nin, big) +
                (add_max > 1e29 ? std::string("any part of its model groups near joins (a big one by its box touching one of it, within 3 mm; any by its polygons)")
                                : strfmt("parts up to %.0f mm join", add_max)) +
                strfmt(" (boxes within %.0f mm), the whole up to %.0f mm\n", btol, whole_max);
        std::map<int, std::array<int, 4>> byg;   // (S89b) by model group: parts in it, their triangles; near ones left out, theirs
        for (size_t j = 0; j < P.size(); j++) {
            if (!in[j] && !other[j]) continue;
            const CcRoomTri& t0 = T[(size_t)P[j].tris[0]];
            auto& g = byg[((int)t0.kind << 16) | (int)t0.group];
            g[in[j] ? 0 : 2]++;
            g[in[j] ? 1 : 3] += (int)P[j].tris.size();
        }
        for (const auto& g : byg)
            *dbg += strfmt("  kind %d group %d: %d parts in it (%d tris); %d near it left out, another group (%d tris)\n", g.first >> 16,
                           g.first & 0xFFFF, g.second[0], g.second[1], g.second[2], g.second[3]);
        int listed = 0;
        for (size_t j = 0; j < P.size() && listed < 30; j++) {
            const Part& b = P[j];
            if (in[j] || b.shell || gap_of(olo, ohi, b.lo, b.hi) > 300) continue;
            int bg = 1 << 30;
            bool nt = false;
            for (size_t h = 0; h < P.size(); h++) {
                if (!in[h]) continue;
                bg = std::min(bg, gap_of(P[h].lo, P[h].hi, b.lo, b.hi));
                if (!nt && boxes_near(P[h].lo, P[h].hi, b.lo, b.hi, gap)) nt = near_tris(P[h], b);
            }
            int nlo[3], nhi[3];
            for (int x = 0; x < 3; x++) {
                nlo[x] = std::min(olo[x], b.lo[x]);
                nhi[x] = std::max(ohi[x], b.hi[x]);
            }
            const CcRoomTri& t0 = T[(size_t)b.tris[0]];
            *dbg += strfmt("  out: %d tris (kind %d group %d), %d x %d x %d mm, x %d..%d y %d..%d z %d..%d, diag %.0f; box gap %d, to a part in it %d; "
                           "polygons within 50 mm: %s; the whole with it %.0f%s\n",
                           (int)b.tris.size(), (int)t0.kind, (int)t0.group, b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2], b.lo[0], b.hi[0],
                           b.lo[1], b.hi[1], b.lo[2], b.hi[2], b.diag, gap_of(olo, ohi, b.lo, b.hi), bg, nt ? "yes" : "no", diag_of(nlo, nhi),
                           other[j] ? "; another model group" : "");
            listed++;
        }
        int sh[5] = {0, 0, 0, 0, 0};
        for (size_t i = 0; i < n; i++) {
            if (!is_shell(i)) continue;
            double D[9];
            int lo[3], hi[3];
            tri_of((int)i, D, lo, hi);
            if (lo[0] >= olo[0] - 50 && hi[0] <= ohi[0] + 50 && lo[2] >= olo[2] - 50 && hi[2] <= ohi[2] + 50 && lo[1] >= ohi[1] - 10)
                sh[(unsigned char)(*shell)[i] < 5 ? (unsigned char)(*shell)[i] : 0]++;
        }
        *dbg += strfmt("  the shell under it: %d floor, %d ceiling, %d wall, %d big flat triangles\n", sh[1], sh[2], sh[3], sh[4]);
    }
    std::vector<int> out;
    for (size_t j = 0; j < P.size(); j++)
        if (in[j]) out.insert(out.end(), P[j].tris.begin(), P[j].tris.end());
    std::sort(out.begin(), out.end());
    return out;
}

bool ccx_same_tri(const CcRoomTri& a, const CcRoomTri& b) {
    for (int k = 0; k < 9; k++)
        if (std::fabs(a.v[k] - b.v[k]) > 0.01f) return false;
    return true;
}

// (S90) the same polygons in the same order
bool ccx_same_pick(const std::vector<CcRoomTri>& a, const std::vector<CcRoomTri>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (!ccx_same_tri(a[i], b[i])) return false;
    return true;
}

// the room's polygons picked: s added (or, all of them in it, taken away)
void ccx_rpick_toggle(const std::vector<CcRoomTri>& s, bool add_only) {
    bool all = !add_only;
    for (const CcRoomTri& t : s) {
        bool have = false;
        for (const CcRoomTri& p : g_rpick) have = have || ccx_same_tri(p, t);
        all = all && have;
    }
    if (all) {
        g_rpick.erase(std::remove_if(g_rpick.begin(), g_rpick.end(),
                                     [&](const CcRoomTri& p) {
                                         for (const CcRoomTri& t : s)
                                             if (ccx_same_tri(p, t)) return true;
                                         return false;
                                     }),
                      g_rpick.end());
        return;
    }
    for (const CcRoomTri& t : s) {
        bool have = false;
        for (const CcRoomTri& p : g_rpick) have = have || ccx_same_tri(p, t);
        if (!have) g_rpick.push_back(t);
    }
}

// (S86, S89) the room's floor collision: as the Floor tab has it, else the room's own
const Collision* ccx_coll(const RoomEdit& E, const FileContent& c, Collision& own) {
    if (E.coll.size() >= 272 && parse_collision(E.coll, 0, 0, (uint32_t)E.coll.size(), own)) return &own;
    return c.room.coll.ok ? &c.room.coll : nullptr;
}

// its floors as the prototype's dat_floors.py reads them (type 1 - a square round x z); fy (if given): each one's corners' heights,
// the highest and the lowest (Y down: the least and the most)
void ccx_floors(const Collision& cc, std::vector<CaFloor>& fl, std::vector<std::array<float, 2>>* fy = nullptr) {
    for (const std::vector<FloorRec>& row : cc.floors)
        for (const FloorRec& f : row) {
            CaFloor r;
            r.type = f.type;
            const int x = f.x, z = f.z, sx = f.sx, sz = f.type == 1 ? f.sx : f.sz;
            r.x0 = (float)(f.type == 1 ? x - sx : x);
            r.z0 = (float)(f.type == 1 ? z - sx : z);
            r.x1 = (float)(x + sx);
            r.z1 = (float)(z + sz);
            if (r.x1 <= r.x0 || r.z1 <= r.z0) continue;
            r.y = (float)((int)f.h[0] + f.h[1] + f.h[2] + f.h[3]) / 4.0f;
            fl.push_back(r);
            if (fy)
                fy->push_back({(float)std::min({(int)f.h[0], (int)f.h[1], (int)f.h[2], (int)f.h[3]}),
                               (float)std::max({(int)f.h[0], (int)f.h[1], (int)f.h[2], (int)f.h[3]})});
        }
}

// (S89) the view's triangles (the room, pieces, items' models: kind 2 at most) as the room's polygons picked keep them
template <class P>
std::vector<CcRoomTri> ccx_view_tris(const std::vector<P>& pt) {
    std::vector<CcRoomTri> T;
    for (const P& q : pt) {
        if (q.kind > 2) continue;
        CcRoomTri r;
        for (int k = 0; k < 3; k++) {
            r.v[k] = q.a[k];
            r.v[3 + k] = q.a[k] + q.e1[k];
            r.v[6 + k] = q.a[k] + q.e2[k];
        }
        r.group = (uint16_t)q.group;
        r.kind = (uint8_t)q.kind;
        T.push_back(r);
    }
    return T;
}

// 21.11.2026 (S89): the room's shell among the view's triangles - its floor, walls and ceiling (ST104's desk shares corners with
// them: an object of any polygon was the whole room). A flat region: triangles in one plane (3 degrees, 15 mm) sharing a corner.
// Level (14 degrees): a floor at the room's lowest or at the height of a DAT floor it lies over (60 mm); a ceiling at the room's
// top, or 2 m over the floor under it and 1 m wide both ways, or 2.4 m over it. Upright (15 degrees): a wall 1 m tall reaching a
// ceiling or the room's top, or 2 m tall and 4 m long. Any other region of 8 m^2 or more - big flat. A triangle each: 0 a thing's,
// 1 floor, 2 ceiling, 3 wall, 4 big flat (a triangle under 50 mm^2 - a thing's)
std::vector<char> ccx_shell(const std::vector<CcRoomTri>& T, const std::vector<CaFloor>& fl, const std::vector<std::array<float, 2>>& fy) {
    const size_t n = T.size();
    std::vector<char> out(n, 0);
    if (n == 0) return out;
    std::vector<std::array<double, 3>> nrm(n, std::array<double, 3>{{0.0, 0.0, 0.0}});
    std::vector<double> area(n, 0.0);
    std::vector<char> flat(n, 0);
    float ytop = 1e30f, ybot = -1e30f;   // the room's top, its lowest (Y down)
    for (size_t i = 0; i < n; i++) {
        const float* v = T[i].v;
        const double e1[3] = {(double)v[3] - v[0], (double)v[4] - v[1], (double)v[5] - v[2]};
        const double e2[3] = {(double)v[6] - v[0], (double)v[7] - v[1], (double)v[8] - v[2]};
        const double c[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const double l = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        area[i] = 0.5 * l;
        if (l >= 100.0) {
            nrm[i] = {{c[0] / l, c[1] / l, c[2] / l}};
            flat[i] = 1;
        }
        for (int k = 0; k < 3; k++) {
            ytop = std::min(ytop, v[k * 3 + 1]);
            ybot = std::max(ybot, v[k * 3 + 1]);
        }
    }
    std::vector<int> up(n);
    for (size_t i = 0; i < n; i++) up[i] = (int)i;
    auto root = [&](int a) {
        while (up[(size_t)a] != a) {
            up[(size_t)a] = up[(size_t)up[(size_t)a]];
            a = up[(size_t)a];
        }
        return a;
    };
    auto mm = [](float v) { return (int)std::lround(v); };
    std::unordered_map<uint64_t, std::vector<int>> at;   // a corner (its mm) - the flat triangles at it
    for (size_t i = 0; i < n; i++)
        for (int c = 0; c < 3 && flat[i]; c++) {
            const float* v = T[i].v + c * 3;
            at[((uint64_t)(uint16_t)mm(v[0]) << 32) | ((uint64_t)(uint16_t)mm(v[1]) << 16) | (uint64_t)(uint16_t)mm(v[2])].push_back((int)i);
        }
    auto off = [&](int i, const float* p) {   // p's distance from i's plane
        const float* a = T[(size_t)i].v;
        const std::array<double, 3>& q = nrm[(size_t)i];
        return std::fabs(q[0] * ((double)p[0] - a[0]) + q[1] * ((double)p[1] - a[1]) + q[2] * ((double)p[2] - a[2]));
    };
    auto one_plane = [&](int i, int j) {
        const std::array<double, 3>& a = nrm[(size_t)i];
        const std::array<double, 3>& b = nrm[(size_t)j];
        if (std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) < 0.99863) return false;   // cos 3 degrees
        for (int c = 0; c < 3; c++)
            if (off(i, T[(size_t)j].v + c * 3) > 15.0 || off(j, T[(size_t)i].v + c * 3) > 15.0) return false;
        return true;
    };
    for (const auto& kv : at) {
        const std::vector<int>& s = kv.second;
        for (size_t a = 0; a < s.size(); a++)
            for (size_t b = a + 1; b < s.size(); b++)
                if (root(s[a]) != root(s[b]) && one_plane(s[a], s[b])) up[(size_t)root(s[a])] = root(s[b]);
    }
    struct Reg {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        double area = 0, best = -1;
        std::array<double, 3> nv{{0.0, 0.0, 0.0}};   // its largest triangle's
        char code = 0;
    };
    std::vector<Reg> R;
    std::vector<int> reg(n, -1);
    std::unordered_map<int, int> ri;
    for (size_t i = 0; i < n; i++) {
        if (!flat[i]) continue;
        const auto it = ri.emplace(root((int)i), (int)R.size());
        if (it.second) R.emplace_back();
        Reg& g = R[(size_t)it.first->second];
        reg[i] = it.first->second;
        for (int c = 0; c < 9; c++) {
            g.lo[c % 3] = std::min(g.lo[c % 3], T[i].v[c]);
            g.hi[c % 3] = std::max(g.hi[c % 3], T[i].v[c]);
        }
        g.area += area[i];
        if (area[i] > g.best) {
            g.best = area[i];
            g.nv = nrm[i];
        }
    }
    auto over = [](const Reg& g, const CaFloor& f, float t) {   // its box over the floor's rect (t mm round it)
        return g.lo[0] <= f.x1 + t && g.hi[0] >= f.x0 - t && g.lo[2] <= f.z1 + t && g.hi[2] >= f.z0 - t;
    };
    std::vector<int> ceils;
    for (int k = 0; k < (int)R.size(); k++) {   // level: floors, ceilings
        Reg& g = R[(size_t)k];
        if (std::fabs(g.nv[1]) <= 0.97) continue;
        bool floor = g.lo[1] >= ybot - 60.0f;
        for (size_t f = 0; f < fl.size() && !floor; f++) {
            if (!over(g, fl[f], 100.0f)) continue;
            const float a = f < fy.size() ? fy[f][0] : fl[f].y, b = f < fy.size() ? fy[f][1] : fl[f].y;
            floor = g.lo[1] >= a - 60.0f && g.hi[1] <= b + 60.0f;
        }
        if (floor) {
            g.code = 1;
            continue;
        }
        float under = 1e30f;   // the floor under it: the nearest lower one over its rect, else the room's lowest
        for (size_t f = 0; f < fl.size(); f++)
            if (over(g, fl[f], 100.0f) && fl[f].y > g.hi[1] + 60.0f) under = std::min(under, fl[f].y);
        if (under > 1e29f) under = ybot;
        const float h = under - g.hi[1];
        const bool wide = g.hi[0] - g.lo[0] >= 1000.0f && g.hi[2] - g.lo[2] >= 1000.0f;
        if (g.lo[1] <= ytop + 60.0f || (h >= 2000.0f && wide) || h >= 2400.0f) {
            g.code = 2;
            ceils.push_back(k);
        }
    }
    for (Reg& g : R) {   // upright: walls
        if (g.code || std::fabs(g.nv[1]) >= 0.26) continue;
        const float ey = g.hi[1] - g.lo[1];
        const double len = std::hypot((double)g.hi[0] - g.lo[0], (double)g.hi[2] - g.lo[2]);
        bool reach = g.lo[1] <= ytop + 100.0f;   // its top at the room's top, or at a ceiling over it
        for (size_t q = 0; q < ceils.size() && !reach; q++) {
            const Reg& c = R[(size_t)ceils[q]];
            reach = std::fabs(c.hi[1] - g.lo[1]) <= 100.0f && g.lo[0] <= c.hi[0] + 150.0f && c.lo[0] <= g.hi[0] + 150.0f &&
                    g.lo[2] <= c.hi[2] + 150.0f && c.lo[2] <= g.hi[2] + 150.0f;
        }
        if ((ey >= 1000.0f && reach) || (ey >= 2000.0f && len >= 4000.0)) g.code = 3;
    }
    for (Reg& g : R)
        if (!g.code && g.area >= 8.0e6) g.code = 4;
    for (size_t i = 0; i < n; i++)
        if (reg[i] >= 0) out[i] = R[(size_t)reg[i]].code;
    return out;
}

}  // namespace

// ---------------------------------------------------------------- where the game's file is, which name, which layer
App::CcBase App::ccam_base() {
    CcBase b;
    std::error_code ec;
    // the game beside the mods folder (or the base folder): its pack, else its exported_rooms on the disk
    fs::path g;
    if (!set_.mods.empty()) g = mods_root().parent_path();
    else if (!set_.base.empty()) g = u8path(set_.base);
    if (!g.empty()) {
        const fs::path exe = g / "DinoCrisisME.exe";
        if (fs::is_regular_file(exe, ec)) {
            const auto sz = fs::file_size(exe, ec);
            const auto tm = fs::last_write_time(exe, ec).time_since_epoch().count();
            const std::string key = path_u8(exe) + "|" + std::to_string((unsigned long long)sz) + "|" + std::to_string((long long)tm);
            if (key != ccam_pack_key_) {
                ccam_pack_key_ = key;
                ccam_pack_err_.clear();
                if (!cc_pack_files(exe.wstring(), {"exported_rooms/collision/", "exported_rooms/library/manifest.txt"}, ccam_pack_, &ccam_pack_err_))
                    ccam_pack_.clear();
            }
            if (ccam_pack_err_.empty()) {
                b.label = "the game's pack";
                auto it = ccam_pack_.find("exported_rooms/library/manifest.txt");
                if (it != ccam_pack_.end()) b.manifest = it->second;
                b.pack = &ccam_pack_;
                return b;
            }
        }
        if (fs::is_directory(g / "exported_rooms" / "collision", ec)) {
            b.label = "the game's exported_rooms";
            b.dir = g / "exported_rooms" / "collision";
            ccx_slurp(g / "exported_rooms" / "library" / "manifest.txt", b.manifest);
            return b;
        }
    }
    // the dev the RoomBake is of (its launch folder's exported_rooms, as its dc_env.txt names them)
    const fs::path bd = bake_dir();
    if (bd.empty()) return b;
    const std::string key = path_u8(bd);
    if (key != ccam_dev_key_) {
        ccam_dev_key_ = key;
        ccam_dev_.clear();
        ccam_dev_lib_.clear();
        const CalcSetup cs = calc_setup(bd);
        const fs::path wd = !cs.workdir.empty() ? cs.workdir : bd.parent_path() / "Dev_Clean" / "DinoCrisis_HLE";
        auto key_path = [&](const char* k, const fs::path& def) {
            auto it = cs.dev.find(k);
            fs::path p = it != cs.dev.end() && !it->second.empty() ? u8path(it->second) : def;
            if (p.is_relative()) p = wd / p;
            return p;
        };
        const fs::path lib = key_path("DC_ROOM_LIBRARY", wd / "exported_rooms" / "library");
        const fs::path coll = key_path("DC_ROOM_COLLISION", lib.parent_path() / "collision");
        if (fs::is_directory(coll, ec)) {
            ccam_dev_ = coll;
            ccam_dev_lib_ = lib;
        }
    }
    if (ccam_dev_.empty()) return b;
    b.label = "the dev's files";
    b.dir = ccam_dev_;
    ccx_slurp(ccam_dev_lib_ / "manifest.txt", b.manifest);
    return b;
}

void App::ccam_find(CcFind& f, const std::string& room) {
    f = CcFind();
    f.base = ccam_base();
    f.names = cc_names(f.base.manifest, room);
    f.in_lib = !f.names.empty();
    if (f.names.empty() && f.base.manifest.empty()) f.names = {room + "_C.obj", room + ".obj"};   // no library found: its own names
    const fs::path mr = mods_root();
    const std::vector<std::pair<std::string, bool>> order = pack_order(mr);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        if (!it->second) continue;
        const int pi = packs_.find(it->first);
        f.layers.push_back({mr / u8path(it->first) / "collision", "mods: " + (pi >= 0 ? packs_.packs[(size_t)pi].name : it->first)});
    }
    f.layers.push_back({mr / "collision", "mods"});
    f.work_dir = work_root() / "collision";
    for (int i = 0; i < (int)f.layers.size(); i++)
        if (ccx_same_dir(f.layers[i].first, f.work_dir)) f.work = i;
    std::error_code ec;
    auto in_dir = [&](const fs::path& d, const std::string& n) { return !d.empty() && fs::is_regular_file(d / u8path(n), ec); };
    for (int i = 0; i < (int)f.names.size() && f.name_i < 0; i++) {
        const std::string& n = f.names[i];
        bool any = f.base.pack ? f.base.pack->count("exported_rooms/collision/" + ccx_lower(n)) > 0 : in_dir(f.base.dir, n);
        any = any || in_dir(f.work_dir, n);
        for (const auto& l : f.layers) any = any || in_dir(l.first, n);
        if (any) f.name_i = i;
    }
    f.name = f.name_i >= 0 ? f.names[(size_t)f.name_i] : !f.names.empty() ? f.names.back() : room + ".obj";
}

void App::ccam_load(Loaded& L) {
    RoomEdit& E = L.ed;
    E.ccam = E.ccam_orig = CamMesh();
    E.ccam_name.clear();
    E.ccam_from.clear();
    E.ccam_note.clear();
    E.ccam_mod = false;
    if (!L.c.is_room || !L.c.file) return;
    CcFind f;
    ccam_find(f, L.c.file->stem);
    E.ccam_name = f.name;
    // the game's: the strongest layer that has it besides the one worked in, else its own
    std::string text, from, note_o, note_w;
    bool have = false;
    for (int i = 0; i < (int)f.layers.size() && !have; i++)
        if (i != f.work && ccx_slurp(f.layers[(size_t)i].first / u8path(f.name), text)) {
            have = true;
            from = f.layers[(size_t)i].second;
        }
    if (!have && f.base.pack) {
        auto it = f.base.pack->find("exported_rooms/collision/" + ccx_lower(f.name));
        if (it != f.base.pack->end()) {
            text = it->second;
            have = true;
            from = f.base.label;
        }
    } else if (!have && !f.base.dir.empty() && ccx_slurp(f.base.dir / u8path(f.name), text)) {
        have = true;
        from = f.base.label;
    }
    if (have) cc_read(text, E.ccam_orig, &note_o);
    std::string wt;
    E.ccam_mod = ccx_slurp(f.work_dir / u8path(f.name), wt);
    if (E.ccam_mod) {
        cc_read(wt, E.ccam, &note_w);
        E.ccam_from = work_label();
    } else {
        E.ccam = E.ccam_orig;
        E.ccam_from = have ? from : std::string();
    }
    std::vector<std::string> notes;
    if (!f.in_lib && !f.base.manifest.empty()) notes.push_back("This room is not in the game's room library: the game reads no camera collision for it");
    if (f.base.label.empty()) notes.push_back("The game's own camera collision was not found (no game beside the mods folder, no RoomBake of a dev)");
    const std::string& nt = E.ccam_mod ? note_w : note_o;
    if (!nt.empty()) notes.push_back(nt);
    std::error_code ec;
    for (int i = 0; i < f.work; i++)
        if (fs::is_regular_file(f.layers[(size_t)i].first / u8path(f.name), ec)) {
            notes.push_back(f.layers[(size_t)i].second + " (later in the load order) has its own " + f.name + ": the game takes that one");
            break;
        }
    if (f.work < 0 && !ccx_same_dir(work_root(), mods_root())) notes.push_back("The package you work in is off in the load order: the game does not read it");
    for (int j = std::max(0, f.name_i + 1); j < (int)f.names.size(); j++)
        if (f.name_i >= 0 && fs::is_regular_file(f.work_dir / u8path(f.names[(size_t)j]), ec)) {
            notes.push_back("collision\\" + f.names[(size_t)j] + " of yours is not read: the game takes " + f.name + " first");
            break;
        }
    for (const std::string& s : notes) E.ccam_note += (E.ccam_note.empty() ? "" : "\n") + s;
}

bool App::ccam_save(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!L.c.file) return false;
    CcFind f;
    ccam_find(f, L.c.file->stem);
    std::error_code ec;
    const fs::path p = f.work_dir / u8path(f.name);
    if (!E.ccam_name.empty() && E.ccam_name != f.name) fs::remove(f.work_dir / u8path(E.ccam_name), ec);   // the name the game reads moved
    E.ccam_name = f.name;
    if (E.ccam == E.ccam_orig) {   // as the game's: no file of the mod (read again: where the shown one is from, the notes)
        if (fs::exists(p, ec) && !fs::remove(p, ec)) return false;
        ccam_load(L);
        return true;
    }
    fs::create_directories(f.work_dir, ec);
    if (!write_text(p, cc_write(E.ccam, L.c.file->stem))) return false;
    E.ccam_mod = true;
    E.ccam_from = work_label();
    return true;
}

void App::ccam_remove(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!L.c.file) return;
    CcFind f;
    ccam_find(f, L.c.file->stem);
    std::error_code ec;
    fs::remove(f.work_dir / u8path(f.name), ec);
    if (!E.ccam_name.empty() && E.ccam_name != f.name) fs::remove(f.work_dir / u8path(E.ccam_name), ec);
    ccam_load(L);   // the game's again: where it is from, the notes
    ccam_pick_.clear();
    ccam_drag_ = 0;
    if (manip_.busy()) manip_.reset();
}

// ---------------------------------------------------------------- the parts on, the view's lines, the hit
bool App::ccam_part_on(const Loaded& L, int part) const {
    const RoomEdit& E = L.ed;
    const CamMesh& m = E.ccam;
    if (part < 0 || part >= (int)m.parts.size()) return true;
    std::vector<uint32_t> tg = cc_tags(m.parts[(size_t)part]);
    if (tg.empty()) return true;
    if (!E.states_ok || E.state_view < 0 || E.state_view >= (int)E.states.list.size()) return true;   // all the states at once
    // as the game: the first 31 sets of groups count (the rest - parts without groups, always on); a set is on while one of its
    // groups is shown; none of them shown - all of them on (the game keeps the set it had: entering the room, all)
    const std::vector<std::vector<uint32_t>> sets = ccx_tag_sets(m);
    std::sort(tg.begin(), tg.end());
    const auto me = std::find(sets.begin(), sets.end(), tg);
    if (me == sets.end() || me - sets.begin() >= kCamTagParts) return true;
    const std::set<uint32_t>& G = E.states.list[(size_t)E.state_view].groups;
    auto on = [&](const std::vector<uint32_t>& t) {
        for (uint32_t a : t)
            if (G.count(a)) return true;
        return false;
    };
    if (on(tg)) return true;
    for (int i = 0; i < (int)sets.size() && i < kCamTagParts; i++)
        if (on(sets[(size_t)i])) return false;
    return true;
}

std::vector<int> App::ccam_mark_faces(Loaded& L, int part) {
    ensure_edit(L);
    return cc_part_faces(L.ed.ccam, part);
}

int App::ccam_hit(Loaded& L, float mx, float my, std::vector<int>* all) {
    if (all) all->clear();
    ensure_edit(L);
    const CamMesh& m = L.ed.ccam;
    if (m.empty()) return -1;
    float o[3], d[3];
    if (!v3d_.ray(mx, my, o, d)) return -1;
    const std::vector<std::pair<double, int>> met = cc_ray(m, o, d);
    if (met.empty()) return -1;
    if (all) {   // a face of each part, the nearest first (room_cycle)
        std::vector<char> seen(m.parts.size(), 0);
        for (const auto& h : met) {
            const int p = m.fp[(size_t)h.second];
            if (p >= 0 && p < (int)seen.size() && !seen[(size_t)p]) {
                seen[(size_t)p] = 1;
                all->push_back(h.second);
            }
        }
    }
    return met[0].second;
}

static uint64_t ccx_lines_key(const RoomEdit& E, uint64_t mesh, const std::vector<int>* pick, const DiscFile* f) {
    uint64_t h = ccx_mix(mesh, (uint64_t)(uintptr_t)f);
    h = ccx_mix(h, (uint64_t)(int64_t)E.state_view);
    h = ccx_mix(h, E.states_ok ? E.states.list.size() : 0);
    if (E.states_ok && E.state_view >= 0 && E.state_view < (int)E.states.list.size())
        for (uint32_t g : E.states.list[(size_t)E.state_view].groups) h = ccx_mix(h, g);
    if (pick) {
        for (int x : *pick) h = ccx_mix(h, (uint64_t)(uint32_t)x);
        h = ccx_mix(h, pick->size() + 7);
    }
    return h;
}

void App::ccam_lines(Loaded& L, std::vector<float>& lines) {
    lines.clear();
    ensure_edit(L);
    states_fresh(L);
    const RoomEdit& E = L.ed;
    const CamMesh& m = E.ccam;
    static const float free_c[3] = {0.3f, 0.85f, 1.0f}, tag_c[3] = {1.0f, 0.45f, 0.85f}, white[3] = {1, 1, 1};
    std::vector<std::array<float, 3>> pc(m.parts.size());
    for (int p = 0; p < (int)m.parts.size(); p++) {
        const float* c = cc_tags(m.parts[(size_t)p]).empty() ? free_c : tag_c;
        const float k = ccam_part_on(L, p) ? 1.0f : 0.4f;
        pc[(size_t)p] = {c[0] * k, c[1] * k, c[2] * k};
    }
    const bool mine = ccam_pick_f_ == L.c.file;
    std::vector<char> picked(m.nfaces(), 0);
    if (mine)
        for (int f : ccam_pick_)
            if (f >= 0 && f < m.nfaces()) picked[(size_t)f] = 1;
    std::unordered_set<uint64_t> seen;
    for (int f = 0; f < m.nfaces(); f++)
        if (!picked[(size_t)f] && m.fp[(size_t)f] >= 0 && m.fp[(size_t)f] < (int)pc.size()) ccx_face_lines(m, f, pc[(size_t)m.fp[(size_t)f]].data(), seen, lines);
    seen.clear();
    for (int f = 0; f < m.nfaces(); f++)
        if (picked[(size_t)f]) ccx_face_lines(m, f, white, seen, lines);
    ccam_lines_key_ = ccx_lines_key(E, ccx_mesh(m), mine ? &ccam_pick_ : nullptr, L.c.file);
}

// the other pages' views (the eye of Camera collision on): its edges dim, part hov in hcol
void App::ccam_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& out) {
    ensure_edit(L);
    const CamMesh& m = L.ed.ccam;
    std::vector<std::array<float, 3>> pc(m.parts.size());
    for (int p = 0; p < (int)m.parts.size(); p++) {
        const float k = ccam_part_on(L, p) ? 1.0f : 0.5f;
        pc[(size_t)p] = {col[0] * k, col[1] * k, col[2] * k};
    }
    std::unordered_set<uint64_t> seen;
    for (int f = 0; f < m.nfaces(); f++) {
        const int p = m.fp[(size_t)f];
        if (p != hov && p >= 0 && p < (int)pc.size()) ccx_face_lines(m, f, pc[(size_t)p].data(), seen, out);
    }
    seen.clear();
    if (hov >= 0)
        for (int f = 0; f < m.nfaces(); f++)
            if (m.fp[(size_t)f] == hov) ccx_face_lines(m, f, hcol, seen, out);
}

// ---------------------------------------------------------------- the view
bool App::ccam_viewport(const FileContent& c, bool hov, float x0, float y0, float vw, float vh) {
    Loaded* Lp = load(sel_.f);
    if (!Lp) return false;
    Loaded& L = *Lp;
    ensure_edit(L);
    RoomEdit& E = L.ed;
    CamMesh& M = E.ccam;
    ImGuiIO& io = ImGui::GetIO();
    states_fresh(L);
    g_img[0] = x0;
    g_img[1] = y0;
    g_vwh[0] = vw;
    g_vwh[1] = vh;
    g_vp = ImGui::GetWindowViewport()->ID;
    ccam_probes(L);
    // the pick of another room, or faces gone (Undo, Revert): those out
    if (ccam_pick_f_ != c.file) {
        ccam_pick_.clear();
        ccam_pick_f_ = c.file;
        ccam_drag_ = 0;
        if (manip_.busy()) manip_.reset();
    }
    {
        const size_t n0 = ccam_pick_.size();
        ccam_pick_.erase(std::remove_if(ccam_pick_.begin(), ccam_pick_.end(), [&](int f) { return f < 0 || f >= M.nfaces(); }), ccam_pick_.end());
        if (ccam_pick_.size() != n0 && manip_.busy()) manip_.reset();
    }
    // (S89) the Edge way picks no faces: faces picked by the panel, a menu or a key take it back to faces. No click again through
    // the parts there (room_cycle); the picked edges that are no more (Undo, an edit) out. The chamfer being sized ends when the
    // mesh is not what it made (Undo, another edit), in another room or way of picking
    bool edge_mode = ccam_mode_ == 3;
    if (edge_mode && !ccam_pick_.empty()) {
        ccam_mode_ = 0;
        edge_mode = false;
    }
    if (g_edges_f != c.file) {
        g_edges.clear();
        g_edges_f = c.file;
    }
    if (g_rpick_f != c.file) {
        g_rpick.clear();
        g_rpick_f = c.file;
        g_rgrow = false;
        g_rpick_was.clear();
        g_rpick_then.clear();
        g_rclick_t = -10.0;
    }
    // (S89b) not over, asleep: Undo past its start and Redo back (or any way back to a mesh it made, the Edge way on) wakes it with
    // that mesh's size; over - another room, Done, Esc, a click on an edge, another Chamfer (ccx_cham_over, ccx_cham_start)
    if (!g_cham.made.empty() && g_cham.f != c.file) ccx_cham_over();
    if (!g_cham.made.empty()) {
        const uint64_t now = ccx_mesh(M);
        int at = -1;
        for (size_t i = 0; i < g_cham.made.size(); i++)
            if (g_cham.made[i].key == now) at = (int)i;
        if (!edge_mode || at < 0) {
            if (g_cham.on && edge_mode && now == g_cham.base_key && g_edges.empty()) g_edges = g_cham.edges;   // the chamfer undone: its edges picked again
            g_cham.on = false;
        } else {
            if (!g_cham.on) {   // woken: the edges its Undo picked again (cut again now) out
                bool same = g_edges.size() == g_cham.edges.size();
                for (size_t i = 0; same && i < g_edges.size(); i++) same = ccx_same_edge(g_edges[i], g_cham.edges[i]);
                if (same) g_edges.clear();
                g_cham.why.clear();
            }
            g_cham.on = true;
            g_cham.size = g_cham.made[(size_t)at].size;
            g_cham.done = g_cham.made[(size_t)at].done;
        }
    }
    if (edge_mode) {
        cyc_.down = cyc_.again = false;
        if (!manip_.busy())
            g_edges.erase(std::remove_if(g_edges.begin(), g_edges.end(), [&](const CcEdge& e) { return ccx_edge_faces(M, e).empty(); }), g_edges.end());
    } else if (!g_edges.empty())
        g_edges.clear();
    // a box or a wall another page's menu (or the Room tab's "+") asked for - added at its point, picked; Pick all of the Room tab
    if (room_add_due(L, K_CCOLL)) {
        RoomAdd a = room_add_;
        room_add_ = RoomAdd();
        room_add_mid(L, a);
        for (int k = 0; k < 3; k++) add_at_[k] = a.at[k];
        add_floor_ = a.floor;
        if (a.what < 0) act_ask(a.act);
        else ccam_add(L, a.id, a.at);
    }
    const uint64_t mk = ccx_mesh(M);
    if (ccx_lines_key(E, mk, &ccam_pick_, c.file) != ccam_lines_key_) {
        std::vector<float> lines;
        ccam_lines(L, lines);
        v3d_.set_lines(lines);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + vw, y0 + vh), true);
    const float mx = io.MousePos.x - x0, my = io.MousePos.y - y0;
    auto pr = [&](const float g[3], ImVec2& o) {
        float sx, sy;
        if (!v3d_.project(g[0], g[1], g[2], sx, sy)) return false;
        o = ImVec2(x0 + sx, y0 + sy);
        return true;
    };
    const ImU32 dark = IM_COL32(10, 11, 14, 220), hot = IM_COL32(255, 220, 60, 255), white = IM_COL32(255, 255, 255, 255);
    // the picked's box now: the knobs - the middle (a dot), its sides (squares), its top (a triangle)
    std::vector<int> verts = manip_.busy() && ccam_drag_have_ ? ccam_drag_verts_ : cc_face_verts(M, ccam_pick_);
    float bmn[3] = {0, 0, 0}, bmx[3] = {0, 0, 0};
    const bool boxed = !ccam_pick_.empty() && cc_bounds(M, verts, bmn, bmx);
    struct Knob { int id; ImVec2 s; };
    std::vector<Knob> ks;
    const ManipEnv env = manip_env(hov, x0, y0);
    ManipSpec spec;
    spec.pivot = false;
    for (bool& b : g_hon) b = false;
    auto knob = [&](int id, float x, float y, float z, uint8_t moves) {
        const float g[3] = {x, y, z};
        Knob k{id, ImVec2(0, 0)};
        if (!pr(g, k.s)) return;
        ks.push_back(k);
        g_hon[id] = true;
        g_hxy[id][0] = k.s.x - x0;
        g_hxy[id][1] = k.s.y - y0;
        ManipHandle mh;
        mh.id = id;
        for (int j = 0; j < 3; j++) mh.at[j] = g[j];
        mh.shape = 1;
        mh.r_px = 9;
        mh.snap = false;   // the steps are this page's
        mh.moves = moves;
        mh.prio = 40;
        mh.shift_up = id == 10 || id == 40;
        spec.handles.push_back(mh);
    };
    if (edge_mode && !g_edges.empty()) {   // (S89) the picked edges' knob (a diamond): the middle of their ends, each place once
        std::vector<std::array<float, 3>> at;
        auto put = [&](const float* p) {
            for (const auto& a : at)
                if (ccx_near3(a.data(), p, 0.5f)) return;
            at.push_back({p[0], p[1], p[2]});
        };
        if (manip_.busy() && ccam_drag_have_) {
            for (int v : ccam_drag_verts_)
                if (v >= 0 && v < M.nverts()) put(M.vert(v));
        } else
            for (const CcEdge& e : g_edges) {
                put(e.a);
                put(e.b);
            }
        float s[3] = {0, 0, 0};
        for (const auto& a : at)
            for (int j = 0; j < 3; j++) s[j] += a[j];
        const float k = (float)at.size();
        if (k > 0) knob(40, s[0] / k, s[1] / k, s[2] / k, 3);
    }
    if (boxed) {
        const float cx = (bmn[0] + bmx[0]) * 0.5f, cy = (bmn[1] + bmx[1]) * 0.5f, cz = (bmn[2] + bmx[2]) * 0.5f;
        knob(10, cx, cy, cz, 3);
        if (bmx[0] - bmn[0] >= 1) {
            knob(20, bmn[0], cy, cz, 3);
            knob(21, bmx[0], cy, cz, 3);
        }
        if (bmx[2] - bmn[2] >= 1) {
            knob(22, cx, cy, bmn[2], 3);
            knob(23, cx, cy, bmx[2], 3);
        }
        if (bmx[1] - bmn[1] >= 1) {
            knob(30, cx, bmn[1], cz, 2);
            knob(31, cx, bmx[1], cz, 2);   // (S89) its foot
        }
    }
    const ManipOut mo = manip_.frame(env, spec, true);
    const int mact = manip_.busy() ? manip_.handle() : manip_.hot();
    int hh = -1;
    for (int i = 0; i < (int)ks.size(); i++)
        if (mact == MH_EXTRA + ks[(size_t)i].id) hh = i;
    const int probe_hot = manip_.hot() >= MH_EXTRA ? manip_.hot() - MH_EXTRA : 0;
    const int did = manip_.busy() && mact >= MH_EXTRA ? mact - MH_EXTRA : 0;
    ccam_drag_ = did == 10 ? 1 : did >= 20 && did <= 23 ? 2 : did == 30 ? 3 : did == 31 ? 4 : did == 40 ? 5 : 0;
    ccam_drag_n_ = did >= 20 && did <= 23 ? did - 20 : 0;
    const bool held = manip_.holds() || mo.handle != MH_NONE;
    if (manip_.eats_rmb()) fly_used_ = true;
    std::string tip;
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.handle >= MH_EXTRA) {
        const int id = mo.handle - MH_EXTRA;
        auto start = [&]() {
            ccam_drag_from_ = M;
            if (id != 40) ccam_drag_verts_ = cc_face_verts(M, ccam_pick_);
            cc_bounds(M, ccam_drag_verts_, ccam_drag_mn_, ccam_drag_mx_);
        };
        if (mo.phase == MP_BEGIN) {
            ccam_drag_back_ = M;
            if (id == 40) {   // (S89) the picked edges: in each of their pieces the corners at one place made one; their ends move
                g_edrag = CcEdgeDrag();
                g_edrag.edges = g_edges;
                g_edrag.pieces = ccx_edge_pieces(M, g_edges);
                std::vector<int> all;
                for (const auto& p : g_edrag.pieces) all.insert(all.end(), p.begin(), p.end());
                ccx_detach(M, all);
                for (const auto& p : g_edrag.pieces) cc_weld(M, p);
                ccam_drag_verts_.clear();
                for (const auto& p : g_edrag.pieces) {
                    std::vector<char> in(M.nfaces(), 0);
                    for (int f : p) in[(size_t)f] = 1;
                    std::vector<const CcEdge*> mine;
                    for (const CcEdge& e : g_edges) {
                        bool of = false;
                        for (int f : ccx_edge_faces(M, e)) of = of || in[(size_t)f];
                        if (of) mine.push_back(&e);
                    }
                    for (int v : cc_face_verts(M, p)) {
                        bool end = false;
                        for (const CcEdge* e : mine) end = end || ccx_near3(M.vert(v), e->a, 0.5f) || ccx_near3(M.vert(v), e->b, 0.5f);
                        if (end) ccam_drag_verts_.push_back(v);
                    }
                }
                std::sort(ccam_drag_verts_.begin(), ccam_drag_verts_.end());   // a corner of two parts' pieces: moved once
                ccam_drag_verts_.erase(std::unique(ccam_drag_verts_.begin(), ccam_drag_verts_.end()), ccam_drag_verts_.end());
            }
            g_ld = CcLineDrag();
            if (id != 40) {   // (S90) faces of a piece keep to the rest of it (were torn off: the faces round them stayed); whole pieces
                              // come off as before. A face (not a whole piece; any in the Face way) goes along its normal
                g_ld.attached = ccx_attach(M, ccam_pick_, g_ld.pieces);
                g_ld.normal = id == 10 && (g_ld.attached || ccam_mode_ == 1) && ccx_normal(M, ccam_pick_, g_ld.n);
            }
            start();
            ccam_drag_have_ = true;
            for (int v : ccam_drag_verts_)
                for (int k = 0; k < 3; k++) g_ld.at0.push_back(v >= 0 && v < M.nverts() ? M.vert(v)[k] : 0.0f);
        }
        // (S90) the middle and the diamond: the way they go - Shift up and down, Alt across, else along the line (the faces' normal,
        // the axis the edge's drag goes along; a piece - across); a change of it (or of Shift) on from where it is now
        const bool lined = id == 10 || id == 40;
        if (lined && ccam_drag_have_) {
            const int way = io.KeyShift ? 2 : io.KeyAlt || (id == 10 && !g_ld.normal) ? 1 : 0;
            if (way != g_ld.way || mo.anchor) {
                const bool first = g_ld.way < 0;   // the first from the press (the drag begins 3 px on), a change from here
                if (!first) {
                    if (id == 40) std::copy(g_edrag.d, g_edrag.d + 3, g_edrag.base);
                    start();
                }
                g_ld.way = way;
                g_ld.axis = -1;
                for (int k = 0; k < 3; k++) g_ld.p0[k] = (ccam_drag_mn_[k] + ccam_drag_mx_[k]) * 0.5f;
                g_ld.m0[0] = first ? io.MouseClickedPos[ImGuiMouseButton_Left].x - x0 : mx;
                g_ld.m0[1] = first ? io.MouseClickedPos[ImGuiMouseButton_Left].y - y0 : my;
                g_ld.on_plane = v3d_.ground(g_ld.m0[0], g_ld.m0[1], g_ld.p0[1], g_ld.g0[0], g_ld.g0[1]);
            }
        }
        const float step = io.KeyCtrl ? 1.0f : (float)std::max(1, snap_move_);
        auto q = [&](float v) { return std::round(v / step) * step; };
        float ld[3] = {0, 0, 0};   // the middle's and the diamond's move from the anchor
        bool got = false;
        if (lined && ccam_drag_have_) {
            float t = 0;
            if (g_ld.way == 2) {
                if (mo.moved && mo.axis == 1) {
                    ld[1] = q(mo.d[1]);
                    got = true;
                }
            } else if (g_ld.way == 1) {
                float gx, gz;
                if (!g_ld.on_plane) g_ld.on_plane = v3d_.ground(mx, my, g_ld.p0[1], g_ld.g0[0], g_ld.g0[1]);
                else if (v3d_.ground(mx, my, g_ld.p0[1], gx, gz)) {
                    ld[0] = q(gx - g_ld.g0[0]);
                    ld[2] = q(gz - g_ld.g0[1]);
                    got = true;
                }
            } else if (id == 10) {
                if (ccx_line_move(v3d_, g_ld.p0, g_ld.n, g_ld.m0[0], g_ld.m0[1], mx, my, t)) {
                    const float s = q(t);
                    for (int k = 0; k < 3; k++) ld[k] = g_ld.n[k] * s;
                    got = true;
                }
            } else {
                g_ld.axis = ccx_screen_axis(v3d_, g_ld.p0, mx - g_ld.m0[0], my - g_ld.m0[1], g_ld.axis);
                const float e[3] = {g_ld.axis == 0 ? 1.0f : 0.0f, g_ld.axis == 1 ? 1.0f : 0.0f, g_ld.axis == 2 ? 1.0f : 0.0f};
                if (g_ld.axis < 0) got = true;   // under 6 px: where it was
                else if (ccx_line_move(v3d_, g_ld.p0, e, g_ld.m0[0], g_ld.m0[1], mx, my, t)) {
                    ld[g_ld.axis] = q(t);
                    got = true;
                }
            }
        }
        if (lined ? got : mo.moved && ccam_drag_have_) {
            CamMesh m = ccam_drag_from_;
            const float* mn0 = ccam_drag_mn_;
            const float* mx0 = ccam_drag_mx_;
            const char* nostep = io.KeyCtrl ? "  (no step)" : "";
            if (id == 10) {
                cc_move(m, ccam_drag_verts_, ld);
                if (g_ld.way == 0) {
                    const float s = ld[0] * g_ld.n[0] + ld[1] * g_ld.n[1] + ld[2] * g_ld.n[2];
                    tip = strfmt("Along its normal %+.2f m%s", s / 1000, nostep);
                } else
                    tip = drag_move_text(ld[0], -ld[1], ld[2], g_ld.way == 2 ? 1 : -1);
            } else if (id >= 20 && id <= 23) {
                const int ax = id < 22 ? 0 : 2;
                const bool hi = id == 21 || id == 23;
                float lo1 = mn0[ax], hi1 = mx0[ax];
                if (hi) hi1 = std::max(mn0[ax] + kMinSide, q(mx0[ax] + mo.d[ax]));
                else lo1 = std::min(mx0[ax] - kMinSide, q(mn0[ax] + mo.d[ax]));
                ccx_scale(m, ccam_drag_verts_, ax, mn0[ax], mx0[ax], lo1, hi1);
                tip = strfmt("Size %s x %s x %s m", pos_num((int)std::lround(ax == 0 ? hi1 - lo1 : mx0[0] - mn0[0]), 's').c_str(),
                             pos_num((int)std::lround(mx0[1] - mn0[1]), 's').c_str(),
                             pos_num((int)std::lround(ax == 2 ? hi1 - lo1 : mx0[2] - mn0[2]), 's').c_str());
            } else if (id == 30) {
                const float top = std::min(mx0[1] - kMinSide, q(mn0[1] + mo.d[1]));   // Y down: the top is the least
                ccx_scale(m, ccam_drag_verts_, 1, mn0[1], mx0[1], top, mx0[1]);
                tip = strfmt("Height %s m", pos_num((int)std::lround(mx0[1] - top), 's').c_str());
            } else if (id == 31) {   // (S89) its foot: the most y, the top stays
                const float foot = std::max(mn0[1] + kMinSide, q(mx0[1] + mo.d[1]));
                ccx_scale(m, ccam_drag_verts_, 1, mn0[1], mx0[1], mn0[1], foot);
                tip = strfmt("Height %s m", pos_num((int)std::lround(foot - mn0[1]), 's').c_str());
            } else if (id == 40) {   // (S89) the picked edges: onto a corner within 10 px (Ctrl: no) - (S90) on the line they go along
                                     // (the axis: the corners on it; across: at their height; up and down: over them)
                float* d = ld;
                g_edrag.snapped = false;
                const bool fr[3] = {g_ld.way == 1 || (g_ld.way == 0 && g_ld.axis == 0), g_ld.way == 2 || (g_ld.way == 0 && g_ld.axis == 1),
                                    g_ld.way == 1 || (g_ld.way == 0 && g_ld.axis == 2)};
                if (!io.KeyCtrl && (fr[0] || fr[1] || fr[2])) {
                    std::vector<char> mv((size_t)m.nverts(), 0), used((size_t)m.nverts(), 0);
                    for (int v : ccam_drag_verts_)
                        if (v >= 0 && v < m.nverts()) mv[(size_t)v] = 1;
                    for (int cv : m.fv)
                        if (cv >= 0 && cv < m.nverts()) used[(size_t)cv] = 1;
                    float best = 10.0f, snap[3] = {d[0], d[1], d[2]};
                    for (int v : ccam_drag_verts_) {
                        if (v < 0 || v >= m.nverts()) continue;
                        const float* p = m.vert(v);
                        const float g[3] = {p[0] + d[0], p[1] + d[1], p[2] + d[2]};
                        ImVec2 s;
                        if (!pr(g, s)) continue;
                        for (int w = 0; w < m.nverts(); w++) {
                            if (mv[(size_t)w] || !used[(size_t)w]) continue;
                            const float* t = m.vert(w);
                            bool on = true;
                            for (int k = 0; k < 3 && on; k++) on = fr[k] || std::fabs(t[k] - p[k]) <= 0.5f;
                            if (!on) continue;
                            ImVec2 u;
                            if (!pr(t, u)) continue;
                            const float dd = std::hypot(u.x - s.x, u.y - s.y);
                            if (dd >= best) continue;
                            best = dd;
                            for (int k = 0; k < 3; k++) snap[k] = fr[k] ? t[k] - p[k] : 0.0f;
                            g_edrag.snapped = true;
                        }
                    }
                    std::copy(snap, snap + 3, d);
                }
                cc_move(m, ccam_drag_verts_, d);
                for (int k = 0; k < 3; k++) g_edrag.d[k] = g_edrag.base[k] + d[k];
                int one = -1, nz = 0;   // the move on one axis alone: that one's
                for (int k = 0; k < 3; k++)
                    if (std::fabs(g_edrag.d[k]) >= 0.5f) {
                        one = k;
                        nz++;
                    }
                tip = drag_move_text(g_edrag.d[0], -g_edrag.d[1], g_edrag.d[2], nz == 1 ? one : g_ld.way == 2 ? 1 : -1) +
                      (g_edrag.snapped ? "\nOn a corner" : "");
            }
            M = std::move(m);
        }
    }
    if (mo.phase == MP_CANCEL && ccam_drag_have_) M = ccam_drag_back_;
    if (mo.phase == MP_END && mo.handle >= MH_EXTRA && ccam_drag_have_) {
        const int id = mo.handle - MH_EXTRA;
        if (id == 40 && std::fabs(g_edrag.d[0]) < 0.5f && std::fabs(g_edrag.d[1]) < 0.5f && std::fabs(g_edrag.d[2]) < 0.5f) {
            M = ccam_drag_back_;   // (S89) back where it began: nothing done, no step
        } else if (id == 40) {   // (S89) the bent pieces made sound: a face gone flat out (a cube's edge onto the next one - a wedge)
            if (g_edrag.snapped) {   // on a corner: the other moved corners within 2 mm of one of theirs onto it (a turned box's whole mm)
                std::vector<char> mv((size_t)M.nverts(), 0);
                for (int v : ccam_drag_verts_)
                    if (v >= 0 && v < M.nverts()) mv[(size_t)v] = 1;
                for (const auto& p : g_edrag.pieces) {
                    const std::vector<int> pv = cc_face_verts(M, p);
                    for (int v : pv) {
                        if (v < 0 || v >= M.nverts() || !mv[(size_t)v]) continue;
                        int bw = -1;
                        float bd = 4.0f;
                        for (int w : pv) {
                            if (w < 0 || w >= M.nverts() || mv[(size_t)w]) continue;
                            const float* a = M.vert(v);
                            const float* b = M.vert(w);
                            const float d2 = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
                            if (d2 < bd) {
                                bd = d2;
                                bw = w;
                            }
                        }
                        if (bw < 0) continue;
                        const float d[3] = {M.vert(bw)[0] - M.vert(v)[0], M.vert(bw)[1] - M.vert(v)[1], M.vert(bw)[2] - M.vert(v)[2]};
                        cc_move(M, std::vector<int>(1, v), d);
                    }
                }
            }
            std::vector<int> all;
            for (const auto& p : g_edrag.pieces) {
                cc_weld(M, p);
                all.insert(all.end(), p.begin(), p.end());
            }
            cc_tidy(M, all);
            g_edges.clear();
            for (CcEdge e : g_edrag.edges) {   // the picked where they went (one gone to a point - out)
                for (int k = 0; k < 3; k++) {
                    e.a[k] += g_edrag.d[k];
                    e.b[k] += g_edrag.d[k];
                }
                if (!ccx_near3(e.a, e.b, 0.5f) && !ccx_edge_faces(M, e).empty()) g_edges.push_back(e);
            }
            const int ne = (int)g_edrag.edges.size();
            E.hist_next = ne == 1 ? std::string("Move edge") : strfmt("Move %d edges", ne);
        } else {   // (S90) back where it began: nothing done, no step; else the faces round the picked the move bent made sound
            bool still = g_ld.at0.size() == ccam_drag_verts_.size() * 3;
            for (size_t i = 0; i < ccam_drag_verts_.size() && still; i++) {
                const int v = ccam_drag_verts_[i];
                for (int k = 0; k < 3 && still; k++) still = v >= 0 && v < M.nverts() && std::fabs(M.vert(v)[k] - g_ld.at0[i * 3 + (size_t)k]) < 0.01f;
            }
            if (still) M = ccam_drag_back_;
            else {
                if (g_ld.attached) ccx_attach_end(M, g_ld.pieces, ccam_pick_);
                const int nf = (int)ccam_pick_.size();
                E.hist_next = id != 10                              ? std::string("Resize camera collision")
                              : g_ld.attached || ccam_mode_ == 1 ? (nf == 1 ? std::string("Move face") : strfmt("Move %d faces", nf))
                                                                  : std::string("Move camera collision");
            }
        }
    }
    if (mo.phase == MP_END || mo.phase == MP_CANCEL || mo.phase == MP_CLICK) {
        ccam_drag_have_ = false;
        ccam_drag_from_ = ccam_drag_back_ = CamMesh();
    }
    // the face under the mouse and what a click takes of it (outlined yellow); the picked filled, outlined white. (S89) None in the
    // Edge way, none with Ctrl (the room's polygons)
    int under = -1;
    if (hov && hh < 0 && !held && !edge_mode && !io.KeyCtrl) under = ccam_hit(L, mx, my);
    const int mode = io.KeyAlt ? 1 : ccam_mode_;
    if (under >= 0 && (g_hov.key != mk || g_hov.face != under || g_hov.mode != mode)) {
        g_hov.key = mk;
        g_hov.face = under;
        g_hov.mode = mode;
        g_hov.faces = ccx_faces_for(M, under, mode);
    }
    // (S89) the edge under the mouse (the Edge way): the nearest on the screen within 8 px; of two within 1 px of it, the nearer
    CcEdge eh;
    bool ehov = false;
    if (edge_mode && hov && hh < 0 && !held && !io.KeyCtrl) {
        float eye[3];
        v3d_.eye_mm(eye);
        float best = 0, bdep = 0;
        for (int f = 0; f < M.nfaces(); f++) {
            const int n = M.ncorn(f);
            const int* cs = M.corn(f);
            for (int i = 0; i < n; i++) {
                const int u = cs[i], w = cs[(i + 1) % n];
                if (u == w || u < 0 || w < 0 || u >= M.nverts() || w >= M.nverts()) continue;
                const float* A = M.vert(u);
                const float* B = M.vert(w);
                ImVec2 sa, sb;
                if (!pr(A, sa) || !pr(B, sb)) continue;
                const float ex = sb.x - sa.x, ey = sb.y - sa.y, l2 = ex * ex + ey * ey;
                const float t = l2 > 1e-6f ? std::clamp(((io.MousePos.x - sa.x) * ex + (io.MousePos.y - sa.y) * ey) / l2, 0.0f, 1.0f) : 0.0f;
                const float dd = std::hypot(sa.x + ex * t - io.MousePos.x, sa.y + ey * t - io.MousePos.y);
                if (dd > 8.0f) continue;
                float dep = 0;
                for (int k = 0; k < 3; k++) {
                    const float q = A[k] + (B[k] - A[k]) * t - eye[k];
                    dep += q * q;
                }
                if (ehov && !(dd < best - 1.0f || (dd <= best + 1.0f && dep < bdep))) continue;
                ehov = true;
                best = dd;
                bdep = dep;
                eh.part = M.parts[(size_t)M.fp[(size_t)f]];
                for (int k = 0; k < 3; k++) {
                    eh.a[k] = A[k];
                    eh.b[k] = B[k];
                }
            }
        }
    }
    // (S89) the room's polygon under the mouse with Ctrl (outlined green): Ctrl+click picks it, Ctrl+Shift+click one more (or
    // out), Ctrl+double click its whole object (the Display page's rule: disp_object_of)
    MeshHit rh;
    const bool rhov = io.KeyCtrl && hov && hh < 0 && !held && mesh_pick(L, mx, my, rh, false) && rh.kind <= 2 && rh.fntri > 0;
    auto hit_tris = [&](const MeshHit& h) {
        std::vector<CcRoomTri> s;
        for (int t = 0; t < h.fntri && t < 2; t++) {
            CcRoomTri r;
            std::copy(h.ftri + t * 9, h.ftri + t * 9 + 9, r.v);
            r.group = h.group;
            r.kind = (uint8_t)h.kind;
            s.push_back(r);
        }
        return s;
    };
    int obj_why = 0;   // why object_of found none: 1 the room's shell, 2 joined over 4 m
    auto object_of = [&](const std::vector<CcRoomTri>& seeds) {   // the view's triangles (the room, pieces, items' models)
        std::vector<CcRoomTri> out;
        obj_why = 0;
        if (pick_f_ != c.file) return out;
        const std::vector<CcRoomTri> T = ccx_view_tris(pick_tris_);
        std::vector<CaFloor> fl;
        std::vector<std::array<float, 2>> fy;
        Collision own;
        if (const Collision* cc = ccx_coll(E, c, own)) ccx_floors(*cc, fl, &fy);
        const std::vector<char> sh = ccx_shell(T, fl, fy);   // (S89) its floor, walls, ceiling: not a thing's
        std::vector<int> si;
        for (const CcRoomTri& s : seeds)
            for (int i = 0; i < (int)T.size(); i++)
                if (ccx_same_tri(T[(size_t)i], s)) {
                    si.push_back(i);
                    break;
                }
        for (int i : ccx_object_of(T, si, &sh, &obj_why)) {
            // (S90) each polygon once, as the pick keeps them: a triangle lying on one already in it (the room's model draws some
            // twice) is not one more - Object and Ctrl+double click count an object the same
            bool have = false;
            for (const CcRoomTri& o : out) have = have || ccx_same_tri(o, T[(size_t)i]);
            if (!have) out.push_back(T[(size_t)i]);
        }
        return out;
    };
    auto object_none = [&]() {   // (S89) why the pick stays as it is
        if (obj_why == 1) say_no(E, "The room's floor, wall or ceiling, not a thing: Ctrl+Shift+click adds polygons one by one");
        else if (obj_why == 2) say_no(E, "Its polygons join much of the room (over 4 m): Ctrl+Shift+click adds them one by one");
    };
    auto outline = [&](const std::vector<int>& fs, ImU32 col, float th, bool fill) {
        std::vector<ImVec2> pts;
        int drawn = 0;
        for (int f : fs) {
            if (f < 0 || f >= M.nfaces() || ++drawn > 4000) break;
            const int n = std::min(64, M.ncorn(f));
            pts.clear();
            bool ok = n >= 2;
            for (int i = 0; i < n && ok; i++) {
                ImVec2 s;
                ok = pr(M.vert(M.corn(f)[i]), s);
                pts.push_back(s);
            }
            if (!ok) continue;
            if (fill)
                for (int i = 1; i + 1 < n; i++) dl->AddTriangleFilled(pts[0], pts[(size_t)i], pts[(size_t)i + 1], (col & 0x00FFFFFF) | 0x28000000);
            dl->AddPolyline(pts.data(), n, dark, ImDrawFlags_Closed, th + 2);
            dl->AddPolyline(pts.data(), n, col, ImDrawFlags_Closed, th);
        }
    };
    const bool under_picked = under >= 0 && std::binary_search(ccam_pick_.begin(), ccam_pick_.end(), under);
    if (under >= 0 && !(under_picked && ccx_all_in(g_hov.faces, ccam_pick_))) outline(g_hov.faces, hot, 1.5f, false);
    if (!ccam_pick_.empty()) outline(ccam_pick_, white, 2.0f, ccam_pick_.size() <= 3000);
    // (S89) the room's polygons picked (filled green), the one under the mouse; the picked edges (white, where a drag takes
    // them) and the one under the mouse
    const ImU32 green = IM_COL32(90, 230, 120, 255);
    auto tri = [&](const float* v, ImU32 col, float th, bool fill) {
        ImVec2 p[3];
        for (int k = 0; k < 3; k++)
            if (!pr(v + k * 3, p[k])) return;
        if (fill) dl->AddTriangleFilled(p[0], p[1], p[2], (col & 0x00FFFFFF) | 0x38000000);
        dl->AddPolyline(p, 3, col, ImDrawFlags_Closed, th);
    };
    if (g_rpick_f == c.file)
        for (size_t i = 0; i < g_rpick.size() && i < 6000; i++) tri(g_rpick[i].v, green, 1.0f, true);
    if (rhov)
        for (int t = 0; t < rh.fntri && t < 2; t++) tri(rh.ftri + t * 9, green, 2.0f, false);
    auto seg = [&](const float* a, const float* b, ImU32 col, float th) {
        ImVec2 sa, sb;
        if (!pr(a, sa) || !pr(b, sb)) return;
        dl->AddLine(sa, sb, dark, th + 2);
        dl->AddLine(sa, sb, col, th);
    };
    if (edge_mode) {
        const bool moving = manip_.busy() && ccam_drag_have_ && ccam_drag_ == 5;
        for (const CcEdge& e : g_edges) {
            float a[3], b[3];
            for (int k = 0; k < 3; k++) {
                a[k] = e.a[k] + (moving ? g_edrag.d[k] : 0.0f);
                b[k] = e.b[k] + (moving ? g_edrag.d[k] : 0.0f);
            }
            seg(a, b, white, 3.0f);
        }
        if (ehov) seg(eh.a, eh.b, hot, 2.5f);
    }
    // (S90) the line a drag goes along, through the dragged now: the faces' normal (light blue), the edge's axis (X red, Y green, Z blue)
    if (manip_.busy() && ccam_drag_have_ && g_ld.way == 0 && ((ccam_drag_ == 1 && g_ld.normal) || (ccam_drag_ == 5 && g_ld.axis >= 0))) {
        float dir[3] = {0, 0, 0}, a[3], b[3], c[3];
        if (ccam_drag_ == 1) std::copy(g_ld.n, g_ld.n + 3, dir);
        else dir[g_ld.axis] = 1.0f;
        if (cc_bounds(M, ccam_drag_verts_, a, b)) {
            float eye[3];
            v3d_.eye_mm(eye);
            for (int k = 0; k < 3; k++) c[k] = (a[k] + b[k]) * 0.5f;
            float len = std::max(1000.0f, std::sqrt((c[0] - eye[0]) * (c[0] - eye[0]) + (c[1] - eye[1]) * (c[1] - eye[1]) + (c[2] - eye[2]) * (c[2] - eye[2])));
            static const ImU32 kAxis[3] = {IM_COL32(235, 70, 70, 255), IM_COL32(95, 215, 95, 255), IM_COL32(80, 140, 255, 255)};
            const ImU32 col = ccam_drag_ == 1 ? IM_COL32(120, 210, 255, 255) : kAxis[g_ld.axis];
            for (int tries = 0; tries < 4; tries++, len *= 0.3f) {   // both ends before the eye
                float p[3], r[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = c[k] - dir[k] * len;
                    r[k] = c[k] + dir[k] * len;
                }
                ImVec2 sp, sr;
                if (!pr(p, sp) || !pr(r, sr)) continue;
                seg(p, r, col, 1.5f);
                break;
            }
        }
    }
    for (int i = 0; i < (int)ks.size(); i++) {
        const Knob& k = ks[(size_t)i];
        const ImU32 col = i == hh ? hot : white;
        if (k.id == 10) {
            dl->AddCircleFilled(k.s, 8.0f, dark);
            dl->AddCircleFilled(k.s, 6.0f, col);
            dl->AddLine(ImVec2(k.s.x - 3, k.s.y), ImVec2(k.s.x + 3, k.s.y), dark, 1.5f);
            dl->AddLine(ImVec2(k.s.x, k.s.y - 3), ImVec2(k.s.x, k.s.y + 3), dark, 1.5f);
        } else if (k.id == 30) {
            dl->AddTriangleFilled(ImVec2(k.s.x, k.s.y - 8), ImVec2(k.s.x - 6.5f, k.s.y + 4), ImVec2(k.s.x + 6.5f, k.s.y + 4), dark);
            dl->AddTriangleFilled(ImVec2(k.s.x, k.s.y - 6), ImVec2(k.s.x - 4.5f, k.s.y + 3), ImVec2(k.s.x + 4.5f, k.s.y + 3), col);
        } else if (k.id == 31) {   // (S89) its foot: a triangle down
            dl->AddTriangleFilled(ImVec2(k.s.x, k.s.y + 8), ImVec2(k.s.x - 6.5f, k.s.y - 4), ImVec2(k.s.x + 6.5f, k.s.y - 4), dark);
            dl->AddTriangleFilled(ImVec2(k.s.x, k.s.y + 6), ImVec2(k.s.x - 4.5f, k.s.y - 3), ImVec2(k.s.x + 4.5f, k.s.y - 3), col);
        } else if (k.id == 40) {   // (S89) the picked edges': a diamond
            dl->AddQuadFilled(ImVec2(k.s.x, k.s.y - 8), ImVec2(k.s.x + 8, k.s.y), ImVec2(k.s.x, k.s.y + 8), ImVec2(k.s.x - 8, k.s.y), dark);
            dl->AddQuadFilled(ImVec2(k.s.x, k.s.y - 6), ImVec2(k.s.x + 6, k.s.y), ImVec2(k.s.x, k.s.y + 6), ImVec2(k.s.x - 6, k.s.y), col);
        } else {
            dl->AddRectFilled(ImVec2(k.s.x - 6, k.s.y - 6), ImVec2(k.s.x + 6, k.s.y + 6), dark);
            dl->AddRectFilled(ImVec2(k.s.x - 4.5f, k.s.y - 4.5f), ImVec2(k.s.x + 4.5f, k.s.y + 4.5f), col);
        }
    }
    bool took = held;
    // a double click on a face is its part's (not the view's fit to the room); (S89) on an edge, on the room's polygon with Ctrl
    if ((under >= 0 || ehov || rhov) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) took = true;
    const bool click = hov && !held && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 9;
    // (S89) the Edge way: a click picks the edge (Shift: one more, or out); on nothing - none
    if (click && edge_mode && !io.KeyCtrl) {
        if (ehov) {
            const auto it = std::find_if(g_edges.begin(), g_edges.end(), [&](const CcEdge& e) { return ccx_same_edge(e, eh); });
            if (!io.KeyShift) g_edges.assign(1, eh);
            else if (it != g_edges.end()) g_edges.erase(it);
            else g_edges.push_back(eh);
            ccx_cham_over();   // (S89) a click on nothing keeps the chamfer being sized
        } else if (!io.KeyShift) g_edges.clear();
        g_edges_f = c.file;
    }
    // (S89) Ctrl+click: the room's polygon picked (Shift: one more, or out); on nothing - none. (S90, the player: "Ctrl and two clicks
    // - the object, at once ... added to the polygons picked, not reset") a double click adds its whole object to the pick as it was
    // before its first click: a Ctrl+click on a polygon at the place of the Ctrl+click before (as ImGui takes one), as soon after it as
    // Windows takes a double click, the pick as that one left it; a click more at once - the same again
    if (click && io.KeyCtrl) {
        const double tp = io.MouseClickedTime[ImGuiMouseButton_Left];
        const ImVec2 pp = io.MouseClickedPos[ImGuiMouseButton_Left];
        const bool dbl = rhov && g_rpick_f == c.file && tp - g_rclick_t <= ccx_dbl_time() &&
                         std::hypot(pp.x - g_rclick_at[0], pp.y - g_rclick_at[1]) <= io.MouseDoubleClickMaxDist && ccx_same_pick(g_rpick, g_rpick_then);
        if (dbl) {
            std::vector<CcRoomTri> s = hit_tris(rh);
            std::vector<CcRoomTri> o = object_of(s);
            const bool obj = !o.empty();
            if (obj) s.swap(o);
            else object_none();
            g_rpick = g_rpick_was;
            const size_t n0 = g_rpick.size();
            ccx_rpick_toggle(s, true);
            if (obj) E.msg = strfmt("Its object: %d triangles added, %d picked", (int)(g_rpick.size() - n0), (int)g_rpick.size());
        } else {
            g_rpick_was = g_rpick_f == c.file ? g_rpick : std::vector<CcRoomTri>();
            if (rhov) {
                const std::vector<CcRoomTri> s = hit_tris(rh);
                if (!io.KeyShift) g_rpick = s;
                else ccx_rpick_toggle(s, false);
            } else if (!io.KeyShift) g_rpick.clear();
        }
        g_rclick_t = rhov ? tp : -10.0;
        g_rclick_at[0] = pp.x;
        g_rclick_at[1] = pp.y;
        g_rpick_then = g_rpick;
        g_rpick_f = c.file;
    }
    if (g_rgrow) {   // (S89) the panel's Object
        g_rgrow = false;
        std::vector<CcRoomTri> o = g_rpick_f == c.file ? object_of(g_rpick) : std::vector<CcRoomTri>();
        if (!o.empty()) {
            E.msg = strfmt("Its object: %d triangles", (int)o.size());
            g_rpick.swap(o);
        } else object_none();
    }
    if (g_rmake) {   // (S89) the panel's Make collision for it: one simple shape round the room's polygons picked (ca_fit_object)
        g_rmake = false;
        if (g_rpick_f == c.file && !g_rpick.empty()) {
            std::vector<float> tv;
            for (const CcRoomTri& t : g_rpick) tv.insert(tv.end(), t.v, t.v + 9);
            std::vector<std::vector<std::array<float, 3>>> faces;
            CaObject rep;
            std::string err;
            float ryaw = 0.0f;   // (S89b) the room's turn (from its own triangles, as Make automatically): the box square to the room
            if (pick_f_ == c.file) {
                std::vector<float> rt;
                for (const CcRoomTri& t : ccx_view_tris(pick_tris_))
                    if (t.kind == 0) rt.insert(rt.end(), t.v, t.v + 9);
                ryaw = (float)ca_room_yaw(rt);
            }
            g_rmake_yaw = ryaw;
            if (!ca_fit_object(tv, faces, &rep, &err, ryaw)) say_no(E, "No collision made: " + err);
            else {
                // its groups, as Make automatically gives them: made only of pieces the script shows at times - on while the game
                // shows one of them; of the room's own (or an item's) - always on
                std::set<int> create_g;
                for (const auto& p : E.pieces)
                    if (p.value("from", std::string()).empty()) create_g.insert(p.value("gi", -1));
                const MeshPart* mp = ccx_room_mesh(L.c);
                const int ns = E.states_ok ? (int)E.states.list.size() : 0;
                std::vector<uint32_t> tags;
                bool own = false, always = false;
                for (const CcRoomTri& t : g_rpick) {
                    uint32_t a = 0;
                    if (t.kind <= 1 && mp && create_g.count((int)t.group)) {
                        const uint32_t addr = ccx_group_addr(*mp, (int)t.group);
                        int shown = 0;
                        for (const RoomState& s : E.states.list) shown += s.groups.count(addr) ? 1 : 0;
                        if (addr && (ns == 0 || shown < ns)) a = addr;
                    }
                    if (!a) own = true;
                    else if (std::find(tags.begin(), tags.end(), a) == tags.end()) tags.push_back(a);
                }
                std::sort(tags.begin(), tags.end());
                if (own || tags.size() > 8) tags.clear();
                const std::vector<std::vector<uint32_t>> sets = ccx_tag_sets(M);
                if (!tags.empty() && std::find(sets.begin(), sets.end(), tags) == sets.end() && (int)sets.size() >= kCamTagParts) {
                    tags.clear();
                    always = true;
                }
                int ntri = 0;
                for (const auto& f : faces) ntri += std::max(0, (int)f.size() - 2);
                if (cc_tris(M) + ntri > kCamTris) say_no(E, strfmt("No collision made: the game takes %d triangles at most", kCamTris));
                else {
                    const int part = cc_add_part(M, cc_named("object", tags));
                    std::vector<int> own;   // its corners shared (within 0.5 mm)
                    std::vector<int> nf;
                    for (const auto& f : faces) {
                        std::vector<int> cs;
                        for (const auto& q : f) {
                            const int v = ccx_corner(M, own, q);
                            if (cs.empty() || cs.back() != v) cs.push_back(v);
                        }
                        if (cs.size() > 1 && cs.front() == cs.back()) cs.pop_back();
                        if (cs.size() >= 3) nf.push_back(cc_add_face(M, part, cs));
                    }
                    ccam_pick_ = nf;   // the new shape picked: its knobs
                    ccam_pick_f_ = c.file;
                    if (ccam_mode_ == 3) ccam_mode_ = 0;
                    g_edges.clear();
                    g_rpick.clear();
                    E.hist_next = "Collision for an object";
                    const double deg = rep.yaw * 180.0 / 3.14159265358979323846;
                    E.msg = (std::fabs(deg) < 0.05 ? std::string("A box") : strfmt("A box turned %.1f deg", deg)) +
                            (rep.cuts ? strfmt(", %d cut%s", rep.cuts, rep.cuts == 1 ? "" : "s") : std::string()) +
                            strfmt(" round the object: part %s, %d faces", cc_title(M, part).c_str(), (int)nf.size()) +
                            (!tags.empty() ? std::string("; on while the game shows its piece")
                                           : always ? std::string("; always on (the game takes 31 parts with groups)") : std::string());
                }
            }
        }
    }
    // a click (no drag): what it takes of the face - Shift adds it or, all picked, takes it away; on nothing - none (S89: Shift,
    // was Ctrl - Ctrl is for the room's polygons now; the Edge way picks edges)
    if (click && !edge_mode && !io.KeyCtrl && !cyc_.again) {
        if (under >= 0) {
            const std::vector<int> s = ccx_faces_for(M, under, io.MouseClickedLastCount[ImGuiMouseButton_Left] >= 2 ? 2 : mode);
            if (!io.KeyShift) ccam_pick_ = s;
            else if (ccx_all_in(s, ccam_pick_)) {
                std::vector<int> r;
                std::set_difference(ccam_pick_.begin(), ccam_pick_.end(), s.begin(), s.end(), std::back_inserter(r));
                ccam_pick_.swap(r);
            } else {
                std::vector<int> u;
                std::set_union(ccam_pick_.begin(), ccam_pick_.end(), s.begin(), s.end(), std::back_inserter(u));
                ccam_pick_.swap(u);
            }
        } else if (!io.KeyShift) ccam_pick_.clear();
        ccam_pick_f_ = c.file;
    }
    // the right button let go over a face not picked (not after a flight or a pan): its set picked first, the menu names it
    if (under >= 0 && !under_picked && !fly_used_ && !manip_.eats_rmb() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        ccam_pick_ = g_hov.faces;
        ccam_pick_f_ = c.file;
    }
    // the keys and the Edit menu's (act_req_)
    const bool keys = (hov || panel_hov_) && !io.WantTextInput;
    const bool chords = !io.WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && !manip_.holds() && editor_keys();
    char act = act_req_;
    if (act == 'X' || act == 'N' || act == 'D' || act == 'A' || act == 'F' || act == 'C' || act == 'U' || act == 'V' || act == 'P') act_req_ = 0;
    else act = 0;
    if (!held) {
        bool copy = act == 'C' || act == 'U' || act == 'V' || act == 'P';
        if (chords && (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X) ||
                       ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)))
            copy = true;
        if (copy) say_no(E, "Not yet for the camera collision: Duplicate (Ctrl+D)");
        if ((chords && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) || act == 'A') {
            ccam_pick_.resize((size_t)M.nfaces());
            for (int i = 0; i < M.nfaces(); i++) ccam_pick_[(size_t)i] = i;
            ccam_pick_f_ = c.file;
        }
        // (S89) Esc (Pick none): the picked edges and the room's polygons too; F looks at them when no face is picked
        if ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act == 'N') {
            g_edges.clear();
            g_rpick.clear();
            ccx_cham_over();
        }
        if (ccam_pick_.empty() && (!g_edges.empty() || (g_rpick_f == c.file && !g_rpick.empty())) &&
            ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) || act == 'F')) {
            float a[3] = {1e30f, 1e30f, 1e30f}, b[3] = {-1e30f, -1e30f, -1e30f};
            auto grow = [&](const float* p) {
                for (int k = 0; k < 3; k++) {
                    a[k] = std::min(a[k], p[k]);
                    b[k] = std::max(b[k], p[k]);
                }
            };
            for (const CcEdge& e : g_edges) {
                grow(e.a);
                grow(e.b);
            }
            if (g_rpick_f == c.file)
                for (const CcRoomTri& t : g_rpick)
                    for (int k = 0; k < 3; k++) grow(t.v + k * 3);
            const float size = std::max(1500.0f, 1.6f * std::max({b[0] - a[0], b[1] - a[1], b[2] - a[2]}));
            v3d_.focus((a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f, (a[2] + b[2]) * 0.5f, size);
            focus_done_ = true;
        }
        if (!ccam_pick_.empty()) {
            if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) || act == 'X') ccam_delete(L);
            else if ((chords && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) || act == 'D') ccam_dup(L);
            else if ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act == 'N') ccam_pick_.clear();
            else if ((keys && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) || act == 'F') {
                float a[3], b[3];
                if (cc_bounds(M, cc_face_verts(M, ccam_pick_), a, b)) {
                    const float size = std::max(1500.0f, 1.6f * std::max({b[0] - a[0], b[1] - a[1], b[2] - a[2]}));
                    v3d_.focus((a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f, (a[2] + b[2]) * 0.5f, size);
                    focus_done_ = true;
                }
            }
        }
    }
    if (hov && tip.empty() && !held) {
        if (hh >= 0) {
            const int id = ks[(size_t)hh].id;
            float nn[3];
            const bool along = id == 10 && (ccam_mode_ == 1 || ccx_part_of_pieces(M, ccam_pick_)) && ccx_normal(M, ccam_pick_, nn);
            tip = id == 10   ? (along ? "Drag: along its normal, the faces round it following. Alt: across. Shift: height" : "Drag: move. Shift: height")
                  : id == 30 ? "Drag: its top"
                  : id == 31 ? "Drag: its foot"
                  : id == 40 ? strfmt("Drag: the picked edge%s along X, Y or Z - the way you drag it; onto a corner on it (Ctrl: anywhere). Alt: "
                                      "across. Shift: up and down",
                                      g_edges.size() == 1 ? "" : "s")
                             : "Drag: size";
        } else if (ehov) {
            const float len = std::sqrt((eh.b[0] - eh.a[0]) * (eh.b[0] - eh.a[0]) + (eh.b[1] - eh.a[1]) * (eh.b[1] - eh.a[1]) +
                                        (eh.b[2] - eh.a[2]) * (eh.b[2] - eh.a[2]));
            tip = strfmt("%s: an edge, %s m", cc_title(M, ccx_part_named(M, eh.part)).c_str(), pos_num((int)std::lround(len), 's').c_str());
        } else if (rhov) {
            tip = std::string(rh.kind == 0 ? "A polygon of the room" : rh.kind == 1 ? "A polygon of a piece" : "A polygon of an item") +
                  "\nCtrl+click: pick it. Ctrl+Shift+click: one more. Ctrl+double click: its whole object, added to the picked";
        } else if (under >= 0) {
            const int p = M.fp[(size_t)under];
            tip = strfmt("%s: %d face%s", cc_title(M, p).c_str(), (int)g_hov.faces.size(), g_hov.faces.size() == 1 ? "" : "s");
            const std::vector<uint32_t> tg = cc_tags(M.parts[(size_t)p]);
            for (size_t t = 0; t < tg.size(); t++) tip += strfmt(t ? ", %06X" : " (groups %06X", tg[t]);
            if (!tg.empty()) tip += ")";
            if (!ccam_part_on(L, p)) tip += "\nOff in this state of the room";
        }
    }
    if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
    if (manip_) {   // --manip-probe: the knobs, read only
        std::vector<std::array<float, 3>> pts;
        for (const Knob& k : ks) pts.push_back({(float)k.id, k.s.x - x0, k.s.y - y0});
        manip_seen_own(hov, x0, y0, vw, vh, probe_hot, ccam_drag_ ? ccam_drag_ * 10 + ccam_drag_n_ : 0, pts, {}, nullptr);
    }
    dl->PopClipRect();
    return took;
}

// ---------------------------------------------------------------- add, delete, copies, automatic
bool App::ccam_add(Loaded& L, int what, const float at[3]) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    CamMesh& M = E.ccam;
    const CamMesh before = M;
    // into the part all the picked are of, else a new one
    int part = -1;
    if (ccam_pick_f_ == L.c.file && !ccam_pick_.empty()) {
        part = M.fp[(size_t)ccam_pick_[0]];
        for (int f : ccam_pick_)
            if (f < 0 || f >= M.nfaces() || M.fp[(size_t)f] != part) {
                part = -1;
                break;
            }
    }
    if (part < 0) part = cc_add_part(M, what == 0 ? "box" : "wall");
    const float step = (float)std::max(1, snap_move_);
    const float x = std::round(at[0] / step) * step, z = std::round(at[2] / step) * step, y = std::round(at[1]);
    std::vector<int> faces;
    if (what == 0) {
        const float mn[3] = {x - kBoxHalf, y - kBoxH, z - kBoxHalf}, mx[3] = {x + kBoxHalf, y, z + kBoxHalf};
        faces = cc_add_box(M, part, mn, mx);
    } else {
        float e[3], t[3];
        v3d_.eye_mm(e);
        v3d_.target_mm(t);
        const float dx = t[0] - e[0], dz = t[2] - e[2];
        const float yaw = std::fabs(dx) + std::fabs(dz) > 1e-3f ? std::atan2(dx, -dz) : 0.0f;   // across the view (its face to it)
        const float p[3] = {x, y, z};
        faces.push_back(cc_add_wall(M, part, p, kWallW, kWallH, yaw));
    }
    if (cc_tris(M) > kCamTris) {
        M = before;
        say_no(E, strfmt("The game takes %d triangles at most: this room has %d", kCamTris, cc_tris(M)));
        return false;
    }
    std::sort(faces.begin(), faces.end());
    ccam_pick_ = faces;
    ccam_pick_f_ = L.c.file;
    E.hist_next = what == 0 ? "Add box" : "Add wall";
    return true;
}

void App::ccam_delete(Loaded& L) {
    RoomEdit& E = L.ed;
    if (ccam_pick_f_ != L.c.file || ccam_pick_.empty()) return;
    const int n = (int)ccam_pick_.size();
    cc_del_faces(E.ccam, ccam_pick_);
    ccam_pick_.clear();
    ccam_drag_ = 0;
    if (manip_.busy()) manip_.reset();
    E.hist_next = strfmt("Delete %d face%s", n, n == 1 ? "" : "s");
}

void App::ccam_dup(Loaded& L) {
    RoomEdit& E = L.ed;
    CamMesh& M = E.ccam;
    if (ccam_pick_f_ != L.c.file || ccam_pick_.empty()) return;
    const CamMesh before = M;
    std::map<int, std::vector<int>> by;   // each part's copies into it (its groups stay)
    for (int f : ccam_pick_)
        if (f >= 0 && f < M.nfaces()) by[M.fp[(size_t)f]].push_back(f);
    const float d[3] = {500, 0, 500};
    std::vector<int> out;
    for (auto& kv : by) {
        const std::vector<int> cp = cc_dup_faces(M, kv.second, d, kv.first);
        out.insert(out.end(), cp.begin(), cp.end());
    }
    if (cc_tris(M) > kCamTris) {
        M = before;
        say_no(E, strfmt("The game takes %d triangles at most: the copies would make %d", kCamTris, cc_tris(before) + (cc_tris(M) - cc_tris(before))));
        return;
    }
    std::sort(out.begin(), out.end());
    ccam_pick_ = out;
    if (manip_.busy()) manip_.reset();
    E.hist_next = "Duplicate camera collision";
}

// 21.11.2026 (S82): Make automatically from the room's shapes: the room's faces as they are in every state of it (each piece of the
// script at its place), the see-through ones and the items' models left out; a piece the script shows only at times - one shape of
// its own round it, on only while the game shows its group. Each shape a part of its own ("auto shape ..."): a click on Part picks
// it whole to move or resize.
// 21.11.2026 (S86): made by camauto.h ca_auto in place of S82's ca_make (the player on S82's: "a mess"; he wants "the same as I did by
// hand, simplified, but more correct and fitted to the room's geometry"): with the room's floor collision (its walkable levels -
// the stories, its walls - where Regina never is) each story's outline (walls, its floor, its ceiling; none under the sky) and one
// convex shape a thing, turned with it, cut by its slanted faces and chamfers. The pieces the script shows at times go in with the
// room's own faces (S82's one box round a piece - a box over a whole room for ST201's big ones; a story's floor may be a piece): a
// shape made of such pieces alone gets their groups
static std::string g_ca_log;   // the generator's last report, a line a step (the probe prints it)

bool App::ccam_shapes(Loaded& L, CamMesh& M, std::string& msg, int& cut) {
    RoomEdit& E = L.ed;
    const int sv = E.state_view;
    E.state_view = -1;   // every piece of the script at its place
    const std::vector<MTri> tris = room_body_tris(L);
    E.state_view = sv;
    std::set<int> item_g, create_g;
    for (const auto& m : room_item_models(L.c, E.script, E.items)) item_g.insert(m.value("gi", -1));
    for (const auto& p : E.pieces)
        if (p.value("from", std::string()).empty()) create_g.insert(p.value("gi", -1));
    const MeshPart* mp = ccx_room_mesh(L.c);
    const int ns = E.states_ok ? (int)E.states.list.size() : 0;
    std::map<int, uint32_t> tag_of;   // as "From the room's upright faces": a piece shown in some of the room's states only
    auto tag_for = [&](int g) -> uint32_t {
        auto it = tag_of.find(g);
        if (it != tag_of.end()) return it->second;
        uint32_t a = 0;
        if (mp && create_g.count(g)) {
            const uint32_t addr = ccx_group_addr(*mp, g);
            int shown = 0;
            for (const RoomState& s : E.states.list) shown += s.groups.count(addr) ? 1 : 0;
            if (addr && (ns == 0 || shown < ns)) a = addr;
        }
        tag_of[g] = a;
        return a;
    };
    // (S86) every piece among the room's faces (a story's floor may be one: ST201's lower), each triangle with its group if the
    // script shows it at times: a shape made of such pieces alone is on only while the game shows one of them
    std::vector<float> body;
    std::vector<uint32_t> tri_tag;
    for (const MTri& t : tris) {
        if ((t.code & 2) || item_g.count(t.group)) continue;   // see-through, an item's model
        tri_tag.push_back(tag_for(t.group));
        for (int k = 0; k < 3; k++) {
            body.push_back((float)t.v[k].x);
            body.push_back((float)t.v[k].y);
            body.push_back((float)t.v[k].z);
        }
    }
    // the room's floor collision (as the Floor tab has it, else the room's own): its floors as the prototype's dat_floors.py reads
    // them (type 1 - a square round x z), its walls
    Collision own;
    const Collision* cc = ccx_coll(E, L.c, own);
    std::vector<CaFloor> fl;
    std::vector<CaWall> wl;
    if (cc) {
        ccx_floors(*cc, fl);
        for (const std::vector<WallRec>& row : cc->walls)
            for (const WallRec& w : row) {
                CaWall r;
                r.type = w.type;
                r.x0 = (float)w.x;
                r.z0 = (float)w.z;
                r.x1 = (float)((int)w.x + w.sx);
                r.z1 = (float)((int)w.z + w.sz);
                wl.push_back(r);
            }
    }
    std::vector<CaPart> parts;
    CaAutoReport rep;
    std::string err;
    const bool made = ca_auto(body, fl, wl, parts, &rep, &err, &tri_tag);
    g_ca_log = rep.log;
    if (!made) {
        say_no(E, "No shapes made: " + err);
        return false;
    }
    // the game takes 31 sets of groups in a file (the other parts' first); a shape past them - always on
    std::vector<std::vector<uint32_t>> sets = ccx_tag_sets(M);
    int nshape = 0, nfaces = 0, ntag = 0, always = 0;
    for (const CaPart& p : parts) {
        int tris = 0;
        for (const auto& f : p.faces) tris += std::max(0, (int)f.size() - 2);
        if (cc_tris(M) + tris > kCamTris) {
            cut++;
            continue;
        }
        bool tagged = false;
        if (!p.groups.empty()) {
            if (std::find(sets.begin(), sets.end(), p.groups) != sets.end()) tagged = true;
            else if ((int)sets.size() < kCamTagParts) {
                sets.push_back(p.groups);
                tagged = true;
            } else
                always++;
        }
        ntag += tagged ? 1 : 0;
        const int part = cc_add_part(M, tagged ? cc_named(p.name, p.groups) : p.name);
        std::map<std::array<float, 3>, int> at;   // each corner once in its part (whole millimetres)
        for (const auto& f : p.faces) {
            std::vector<int> cs;
            for (const auto& q : f) {
                const std::array<float, 3> r = {std::round(q[0]), std::round(q[1]), std::round(q[2])};
                auto it = at.find(r);
                const int v = it != at.end() ? it->second : (at[r] = cc_add_vert(M, r[0], r[1], r[2]));
                if (cs.empty() || cs.back() != v) cs.push_back(v);
            }
            if (cs.size() > 1 && cs.front() == cs.back()) cs.pop_back();
            if (cs.size() < 3) continue;
            cc_add_face(M, part, cs);
            nfaces++;
        }
        if (p.name.find("outline") == std::string::npos) nshape++;
    }
    msg = strfmt("Made from the room's shapes: %d stor%s (each its outline's walls, floor and ceiling", rep.stories, rep.stories == 1 ? "y" : "ies");
    if (rep.sky) msg += rep.sky == rep.stories ? std::string(", under the sky no ceiling") : strfmt(", %d under the sky with no ceiling", rep.sky);
    msg += strfmt("), %d shape%s, %d faces; the room turned %.1f deg", nshape, nshape == 1 ? "" : "s", nfaces, rep.yaw * 180.0 / 3.14159265358979323846);
    if (fl.empty()) msg += "; the room has no floor collision: one story at its biggest floor";
    if (ntag) msg += strfmt("; %d of pieces the script shows at times alone: on while the game shows them", ntag);
    if (always) msg += strfmt(" (%d more than the game takes: always on)", always);
    return true;
}

void App::ccam_auto(Loaded& L, int from) {
    ensure_edit(L);
    states_fresh(L);
    RoomEdit& E = L.ed;
    CamMesh M = E.ccam;
    // this kind's earlier result goes (a part renamed stays)
    const char* mine = from == 0 ? kAutoWalls : from == 1 ? kAutoRoom : kAutoShape;
    std::vector<int> old;
    for (int f = 0; f < M.nfaces(); f++) {
        const int p = M.fp[(size_t)f];
        if (p >= 0 && p < (int)M.parts.size() && cc_base(M.parts[(size_t)p]).rfind(mine, 0) == 0) old.push_back(f);
    }
    if (!old.empty()) cc_del_faces(M, old);
    const int f0 = M.nfaces();
    std::string msg;
    int cut = 0;   // left out: the game's 20000 triangles
    if (from == 2) {
        if (!ccam_shapes(L, M, msg, cut)) return;
    } else if (from == 0) {
        std::vector<std::array<float, 6>> boxes;
        ccam_wall_boxes(L, boxes);
        if (boxes.empty()) {
            say_no(E, "The floor collision of this room has no walls that are on");
            return;
        }
        // each box as high as the room's own faces over its wall (their highest corner within 5 cm of its foot), 2.5 to 8 m
        const std::vector<MTri> tris = room_body_tris(L);
        const int part = cc_add_part(M, kAutoWalls);
        int n = 0;
        float hmin = kAutoMaxH, hmax = 0;
        for (const auto& b : boxes) {
            if (cc_tris(M) + 12 > kCamTris) {
                cut++;
                continue;
            }
            float top = b[1];
            for (const MTri& t : tris)
                for (int k = 0; k < 3; k++) {
                    const MVert& v = t.v[k];
                    if (v.x >= b[0] - 50 && v.x <= b[3] + 50 && v.z >= b[2] - 50 && v.z <= b[5] + 50) top = std::min(top, (float)v.y);
                }
            const float h = std::clamp(b[1] - top, kAutoMinH, kAutoMaxH);
            hmin = std::min(hmin, h);
            hmax = std::max(hmax, h);
            const float mn[3] = {b[0], b[1] - h, b[2]}, mx[3] = {b[3], b[1], b[5]};
            cc_add_box(M, part, mn, mx);
            n++;
        }
        msg = strfmt("Made %d boxes from the floor collision's walls, %s to %s m high", n, pos_num((int)std::lround(std::min(hmin, hmax)), 's').c_str(),
                     pos_num((int)std::lround(hmax), 's').c_str());
    } else {
        const int sv = E.state_view;
        E.state_view = -1;   // every piece of the script at its place
        const std::vector<MTri> tris = room_body_tris(L);
        E.state_view = sv;
        std::set<int> item_g, create_g;
        for (const auto& m : room_item_models(L.c, E.script, E.items)) item_g.insert(m.value("gi", -1));
        for (const auto& p : E.pieces)
            if (p.value("from", std::string()).empty()) create_g.insert(p.value("gi", -1));
        const MeshPart* mp = ccx_room_mesh(L.c);
        const int ns = E.states_ok ? (int)E.states.list.size() : 0;
        // a face of a piece the script shows in some of the room's states (or in none of them found): on only while the game shows
        // its group (the game reads the group off its table of the room's sections); the room's own and the ones every state shows -
        // always on
        std::map<int, uint32_t> tag_of;
        auto tag_for = [&](int g) -> uint32_t {
            auto it = tag_of.find(g);
            if (it != tag_of.end()) return it->second;
            uint32_t a = 0;
            if (mp && create_g.count(g)) {
                const uint32_t addr = ccx_group_addr(*mp, g);
                int shown = 0;
                for (const RoomState& s : E.states.list) shown += s.groups.count(addr) ? 1 : 0;
                if (addr && (ns == 0 || shown < ns)) a = addr;
            }
            tag_of[g] = a;
            return a;
        };
        std::map<uint32_t, std::vector<const MTri*>> by;
        for (const MTri& t : tris) {
            if ((t.code & 2) || item_g.count(t.group)) continue;   // see-through, an item's model
            const double ax = t.v[1].x - t.v[0].x, ay = t.v[1].y - t.v[0].y, az = t.v[1].z - t.v[0].z;
            const double bx = t.v[2].x - t.v[0].x, by_ = t.v[2].y - t.v[0].y, bz = t.v[2].z - t.v[0].z;
            const double nx = ay * bz - az * by_, ny = az * bx - ax * bz, nz = ax * by_ - ay * bx;
            const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len * 0.5 < kAutoArea || std::fabs(ny) / len > kAutoUpright) continue;
            by[tag_for(t.group)].push_back(&t);
        }
        if (by.empty()) {
            say_no(E, "The room has no upright faces large enough");
            return;
        }
        // the parts: one a group (the game takes 31 sets of groups in a file, the other parts' count; more groups - up to 8 a part)
        std::vector<uint32_t> tags;
        for (const auto& kv : by)
            if (kv.first) tags.push_back(kv.first);
        const int avail = std::max(0, kCamTagParts - (int)ccx_tag_sets(M).size());
        const int nt = (int)tags.size();
        const int per = nt <= avail ? 1 : avail > 0 ? std::min(8, (nt + avail - 1) / avail) : 0;
        std::map<uint32_t, int> part_of;
        int untagged = -1, dropped = 0, nparts = 0;
        for (int i = 0; i < nt; i++) {
            const int set = per > 0 ? i / per : avail;
            if (set >= avail) {
                dropped++;
                continue;
            }
            if (i % per == 0) {
                std::vector<uint32_t> grp(tags.begin() + i, tags.begin() + std::min(nt, i + per));
                const int p = cc_add_part(M, cc_named(kAutoRoom, grp));
                for (uint32_t a : grp) part_of[a] = p;
                nparts++;
            }
        }
        int nf = 0;
        for (const auto& kv : by) {
            auto pi = part_of.find(kv.first);
            int part;
            if (pi != part_of.end()) part = pi->second;
            else {
                if (untagged < 0) untagged = cc_add_part(M, kAutoRoom);
                part = untagged;
            }
            std::map<std::array<int, 3>, int> vid;   // each place one vertex in the part
            auto vert = [&](const MVert& v) {
                const std::array<int, 3> k = {v.x, v.y, v.z};
                auto it = vid.find(k);
                if (it != vid.end()) return it->second;
                const int i = cc_add_vert(M, (float)v.x, (float)v.y, (float)v.z);
                vid[k] = i;
                return i;
            };
            int tris_now = cc_tris(M);
            for (const MTri* t : kv.second) {
                if (tris_now + 1 > kCamTris) {
                    cut++;
                    continue;
                }
                const int a = vert(t->v[0]), b = vert(t->v[1]), c = vert(t->v[2]);
                if (a == b || b == c || a == c) continue;
                cc_add_face(M, part, {a, b, c});
                tris_now++;
                nf++;
            }
        }
        cc_compact(M);
        msg = strfmt("Made %d faces from the room's upright faces", nf);
        if (nparts) msg += strfmt(", %d part%s on while the game shows their groups", nparts, nparts == 1 ? "" : "s");
        if (dropped) msg += strfmt("; %d group%s more than the game takes: always on", dropped, dropped == 1 ? "" : "s");
    }
    if (cut) msg += strfmt("; %d left out (the game takes %d triangles)", cut, kCamTris);
    E.ccam = std::move(M);
    ccam_pick_.clear();
    for (int f = f0; f < E.ccam.nfaces(); f++) ccam_pick_.push_back(f);
    ccam_pick_f_ = L.c.file;
    if (manip_.busy()) manip_.reset();
    E.hist_next = from == 0 ? "Make from the walls" : from == 1 ? "Make from the room" : "Make from the shapes";
    E.msg = msg;
}

// ---------------------------------------------------------------- the menus
void App::ccam_menu(Loaded& L) {
    ensure_edit(L);
    if (ImGui::MenuItem("Add box here")) ccam_add(L, 0, add_at_);
    if (ImGui::MenuItem("Add wall here")) ccam_add(L, 1, add_at_);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "2 x 2.5 m, facing the view");
    if (ccam_pick_f_ == L.c.file && !ccam_pick_.empty()) {
        const int n = (int)ccam_pick_.size();
        if (ImGui::MenuItem(strfmt("Delete %d face%s###ccdel", n, n == 1 ? "" : "s").c_str(), "Del")) ccam_delete(L);
        if (ImGui::MenuItem("Duplicate", "Ctrl+D")) ccam_dup(L);
        if (ImGui::MenuItem("Look at it", "F")) act_ask('F');
        if (ImGui::MenuItem("Pick none", "Esc")) ccam_pick_.clear();
    }
    ImGui::Separator();
}

void App::ccam_add_items(Loaded& L, const float at[3]) {
    auto item = [&](int id, const char* label) {
        if (ImGui::MenuItem(label)) {
            RoomAdd a;
            a.k = K_CCOLL;
            a.what = 10;
            a.id = id;
            for (int k = 0; k < 3; k++) a.at[k] = at[k];
            room_add_ask(L, a);
        }
    };
    item(0, "Box");
    item(1, "Wall");
}

// ---------------------------------------------------------------- the panel
void App::ccam_panel(Loaded& L) {
    ensure_edit(L);
    states_fresh(L);
    RoomEdit& E = L.ed;
    CamMesh& M = E.ccam;
    edit_bar(L, 7, E.dirty_ccam);
    hint_line(move_hint(true, false, "Sides, top, foot: size", "add a box or a wall").c_str(),
              "Pick: click a face - the ones of its part that touch it come too; Alt+click - one face; a double click - its part; Shift - add or take away; Esc: none\n"
              "Edges (A click picks: Edge): click an edge, Shift+click one more; drag the diamond along X, Y or Z - the way you drag it; Alt -\n"
              "across; a box's top edge onto the next one makes a wedge (onto a corner on its way; Ctrl - anywhere); Chamfer cuts the picked\n"
              "edges, its size live\n"
              "The room's polygons: Ctrl+click one, Ctrl+Shift+click one more, Ctrl+double click adds its whole object; Make collision for it -\n"
              "one simple shape round them: a box turned with them, cut by their slanted faces\n\n"
              "Move: drag the middle - faces (A click picks: Face, or Alt+click) along their normal, the faces round them following (Alt: across);\n"
              "a piece across; Shift in a drag: height\nThe squares on its sides: size; the triangles on top and at its foot: height\n"
              "In a drag: Ctrl - no step; Esc or right click - back\nDelete: delete the picked; Ctrl+D: a copy beside it; Ctrl+A: all\n\n"
              "View: F looks at it\n\n"
              "Right click: add a box or a wall there\n\n"
              "The camera behind Regina stops at these faces. A part with groups of the room (cyan - always, pink - with groups) is on\n"
              "only while the game shows one of its groups; the view's state of the room dims the parts it leaves off.");
    ImGui::Separator();
    const ImVec4 warn(1.0f, 0.75f, 0.3f, 1);
    // the file: its name, where the shown one is from
    ImGui::Text("collision\\%s", E.ccam_name.c_str());
    if (ImGui::IsItemHovered()) {
        CcFind f;
        ccam_find(f, L.c.file->stem);
        std::string names;
        for (const std::string& n : f.names) names += (names.empty() ? "" : ", ") + n;
        ImGui::SetTooltip("The game takes the first of %s - the mods first, then its own.\nIts own: %s\nSave writes it into %s\\collision",
                          names.empty() ? "(none: not in its room library)" : names.c_str(),
                          f.base.label.empty() ? "not found" : (f.base.label + (f.base.dir.empty() ? std::string() : " (" + path_u8(f.base.dir) + ")")).c_str(),
                          work_label().c_str());
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", E.ccam_from.empty() ? "new" : ("from " + E.ccam_from).c_str());
    // each part's faces (a part with none - Maya's "g default" before the faces - is not listed)
    auto part_n = [&]() {
        std::vector<int> nf(M.parts.size(), 0);
        for (int p : M.fp)
            if (p >= 0 && p < (int)nf.size()) nf[(size_t)p]++;
        return nf;
    };
    int nparts = 0;
    for (int k : part_n()) nparts += k > 0 ? 1 : 0;
    const int tris = cc_tris(M);
    ImGui::TextDisabled("%d part%s, %d face%s, %d of %d triangles", nparts, nparts == 1 ? "" : "s", M.nfaces(), M.nfaces() == 1 ? "" : "s",
                        tris, kCamTris);
    ImGui::PushTextWrapPos(0);
    if (tris > kCamTris) ImGui::TextColored(warn, "The game drops the triangles over %d", kCamTris);
    if ((int)ccx_tag_sets(M).size() > kCamTagParts) ImGui::TextColored(warn, "The game takes %d parts with groups: the rest are always on", kCamTagParts);
    if (!E.ccam_note.empty()) ImGui::TextColored(warn, "%s", E.ccam_note.c_str());
    if (M.empty()) ImGui::TextDisabled("%s", E.ccam_orig.empty() && !E.ccam_mod ? "No file yet: the camera collides with nothing here" : "No faces: the camera collides with nothing here");
    ImGui::PopTextWrapPos();
    // what a click picks
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("A click picks");
    ImGui::SameLine();
    ImGui::RadioButton("Touching", &ccam_mode_, 0);   // (S65, the audit's A4) was "Piece": a piece is a placed piece
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The faces of its part that touch it");
    ImGui::SameLine();
    ImGui::RadioButton("Face", &ccam_mode_, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "One face (Alt+click too)");
    ImGui::SameLine();
    ImGui::RadioButton("Part", &ccam_mode_, 2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All of its part (a double click too)");
    ImGui::SameLine();
    if (ImGui::RadioButton("Edge", &ccam_mode_, 3)) ccam_pick_.clear();   // (S89) faces picked take it back to faces
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "An edge (Shift+click: one more). The diamond drags the picked edges: a box's top edge onto the next one -\na wedge. Chamfer cuts them");
    // add, copies, delete, automatic
    if (ImGui::Button("Add box")) {
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_add(L, 0, a.at);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "1 x 1 x 2.5 m at the floor the view looks at (right click in the view: there)");
    ImGui::SameLine();
    if (ImGui::Button("Add wall")) {
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_add(L, 1, a.at);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "2 x 2.5 m, facing the view, at the floor it looks at");
    ImGui::SameLine();
    if (ImGui::Button("Make automatically...")) ImGui::OpenPopup("ccauto");
    if (ImGui::BeginPopup("ccauto")) {
        if (ImGui::MenuItem("From the floor collision's walls")) ccam_auto(L, 0);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "A box over each wall of the room's collision that is on, as high as the room over it (part \"auto walls\";\nmade again, it replaces that part)");
        if (ImGui::MenuItem("From the room's upright faces")) ccam_auto(L, 1);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The room's own upright faces over 0.04 m2 (parts \"auto room\"): the faces of a piece the script shows only at\n"
                                    "times go into a part with its group - on only while the game shows it. Made again, it replaces those parts");
        if (ImGui::MenuItem("From the room's shapes")) ccam_auto(L, 2);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The room in a few simple shapes that follow its own faces. Each story (a walkable level of the floor\n"
                                    "collision 2.2 m or more over the one under it starts a new one) gets its outline: walls round it, its floor\n"
                                    "and its ceiling - none under the sky, no wall where another story goes on. Each thing standing on the floor\n"
                                    "or hanging from the ceiling gets one shape: a box turned with it, cut by its slanted faces and chamfers.\n"
                                    "Each shape is a part of its own (\"auto shape ...\"): pick it with Part to move or resize it. A shape made\n"
                                    "only of pieces the script shows at times is on only while the game shows them. Made again, it replaces those parts");
        ImGui::EndPopup();
    }
    const bool picked = ccam_pick_f_ == L.c.file && !ccam_pick_.empty();
    // the parts (dim: off in the view's state of the room): a click picks one
    if (nparts > 0 && ImGui::TreeNodeEx(strfmt("Parts (%d)###ccparts", nparts).c_str(), 0)) {
        const std::vector<int> nf = part_n();
        int cur = picked ? M.fp[(size_t)ccam_pick_[0]] : -1;
        for (int f : ccam_pick_)
            if (cur >= 0 && (f < 0 || f >= M.nfaces() || M.fp[(size_t)f] != cur)) cur = -1;
        for (int p = 0; p < (int)M.parts.size(); p++) {
            if (nf[(size_t)p] == 0) continue;
            const bool on = ccam_part_on(L, p);
            if (!on) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if (ImGui::Selectable(strfmt("%s  (%d)###ccpr%d", cc_title(M, p).c_str(), nf[(size_t)p], p).c_str(),
                                  p == cur && (int)ccam_pick_.size() == nf[(size_t)p])) {
                ccam_pick_ = cc_part_faces(M, p);
                ccam_pick_f_ = L.c.file;
            }
            if (!on) ImGui::PopStyleColor();
        }
        ImGui::TreePop();
    }
    // (S89, the player: "I pick an edge, press Chamfer, then set its size; or several edges - chamfers everywhere, their size all
    // at once"): the Edge way's picked edges, Chamfer, its size live while the mesh is one it made
    if (ccam_mode_ == 3) {
        const int ne = g_edges_f == L.c.file ? (int)g_edges.size() : 0;
        const bool cham = g_cham.on && g_cham.f == L.c.file;
        ImGui::SeparatorText(cham ? "Chamfer###ccedges" : strfmt("Edges: %d picked###ccedges", ne).c_str());
        if (cham) {
            int sz = g_cham.size;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
            if (ImGui::DragInt("Size, mm###ccchs", &sz, 2.0f, 5, 2000, "%d", ImGuiSliderFlags_AlwaysClamp) && sz != g_cham.size &&
                ccx_cham_size(M, sz))
                E.hist_next = "Chamfer size";
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "How far back along both faces each picked edge is cut (a double click: type it)");
            ImGui::SameLine();
            if (ImGui::SmallButton("Done###ccchd")) ccx_cham_over();
            ImGui::TextDisabled("%d edge%s cut", g_cham.done, g_cham.done == 1 ? "" : "s");
            if (!g_cham.why.empty()) {
                ImGui::PushTextWrapPos(0);
                ImGui::TextColored(warn, "Not that big: %s", g_cham.why.c_str());
                ImGui::PopTextWrapPos();
            }
        } else if (ne > 0) {
            if (ImGui::SmallButton("Chamfer###ccch")) {
                std::string msg;
                if (ccx_cham_start(M, L.c.file, msg)) {
                    E.msg = msg;
                    E.hist_next = g_cham.done == 1 ? std::string("Chamfer an edge") : strfmt("Chamfer %d edges", g_cham.done);
                } else
                    say_no(E, msg);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "Cut off the picked edges of a box or another closed convex shape; then set the size of them all at once");
            ImGui::SameLine();
            if (ImGui::SmallButton("None###ccenone")) g_edges.clear();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Esc");
        } else
            ImGui::TextDisabled("%s", "Click an edge in the view (Shift+click: one more)");
    }
    // (S89, the player: "pick a polygon of an object, the whole object, and click Make collision for this object - a simplified
    // one"): the room's polygons picked with Ctrl in the view
    if (g_rpick_f == L.c.file && !g_rpick.empty()) {
        ImGui::SeparatorText(strfmt("Room polygons: %d triangle%s###ccrpick", (int)g_rpick.size(), g_rpick.size() == 1 ? "" : "s").c_str());
        if (ImGui::SmallButton("Object###ccrobj")) g_rgrow = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All of the object they are of (in the view: Ctrl+double click adds a polygon's object to the picked)");
        ImGui::SameLine();
        if (ImGui::SmallButton("Make collision for it###ccrmake")) g_rmake = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "One simple shape round them (a part \"object\"): a box turned with them, cut by their slanted faces and\n"
                                    "45-degree chamfers. Of pieces the script shows at times alone - on while the game shows them");
        ImGui::SameLine();
        if (ImGui::SmallButton("None###ccrnone")) g_rpick.clear();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Esc");
    }
    if (!picked) {
        ImGui::TextDisabled("%s", ccam_mode_ == 3 ? "Ctrl+click the room's polygons: a collision for an object"
                                                  : "Click a face in the view to edit it; Ctrl+click the room's polygons: a collision for an object");
        return;
    }
    // the picked: its middle, its size, its part
    const int n = (int)ccam_pick_.size();
    ImGui::SeparatorText(strfmt("Picked: %d face%s###ccpicked", n, n == 1 ? "" : "s").c_str());
    if (ImGui::SmallButton("Duplicate")) ccam_dup(L);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Ctrl+D: a copy 0.5 m beside it, picked");
    ImGui::SameLine();
    if (ImGui::SmallButton(strfmt("Delete###ccdelb").c_str())) {
        ccam_delete(L);
        return;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Del");
    std::vector<int> verts = cc_face_verts(M, ccam_pick_);
    float mn[3], mx[3];
    if (cc_bounds(M, verts, mn, mx) && !manip_.busy()) {
        int pos[3] = {(int)std::lround((mn[0] + mx[0]) * 0.5f), (int)std::lround((mn[1] + mx[1]) * 0.5f), (int)std::lround((mn[2] + mx[2]) * 0.5f)};
        int size[3] = {(int)std::lround(mx[0] - mn[0]), (int)std::lround(mx[1] - mn[1]), (int)std::lround(mx[2] - mn[2])};
        const int p0[3] = {pos[0], pos[1], pos[2]}, s0[3] = {size[0], size[1], size[2]};
        // (S90) faces of a piece keep to the rest of it, as in a drag (ccx_attach)
        std::vector<std::vector<int>> pcs;
        if (pos_field("Position###ccpos", pos, "xyz", -32768, 32767, "The middle of the picked")) {
            const bool att = ccx_attach(M, ccam_pick_, pcs);
            verts = cc_face_verts(M, ccam_pick_);
            const float d[3] = {(float)(pos[0] - p0[0]), (float)(pos[1] - p0[1]), (float)(pos[2] - p0[2])};
            cc_move(M, verts, d);
            if (att) ccx_attach_end(M, pcs, ccam_pick_);
            const int nf = (int)ccam_pick_.size();
            E.hist_next = att || ccam_mode_ == 1 ? (nf == 1 ? std::string("Move face") : strfmt("Move %d faces", nf)) : std::string("Move camera collision");
        }
        if (pos_field("Size###ccsize", size, "sss", (int)kMinSide, 65535, "Along X, up (from its foot), along Z")) {
            const bool att = ccx_attach(M, ccam_pick_, pcs);
            verts = cc_face_verts(M, ccam_pick_);
            for (int k = 0; k < 3; k++) {
                if (size[k] == s0[k] || mx[k] - mn[k] < 1) continue;   // flat that way: nothing to scale
                if (k == 1) ccx_scale(M, verts, 1, mn[1], mx[1], mx[1] - (float)size[1], mx[1]);   // Y down: its foot stays
                else {
                    const float cc = (mn[k] + mx[k]) * 0.5f, h = (float)size[k] * 0.5f;
                    ccx_scale(M, verts, k, mn[k], mx[k], cc - h, cc + h);
                }
            }
            if (att) ccx_attach_end(M, pcs, ccam_pick_);
            E.hist_next = "Resize camera collision";
        }
    }
    if (ccam_pick_.empty()) return;
    int part = M.fp[(size_t)ccam_pick_[0]];
    for (int f : ccam_pick_)
        if (M.fp[(size_t)f] != part) part = -1;
    if (part < 0) {
        ImGui::TextDisabled("%s", "Of more than one part");
    } else {
        // its name (without its groups)
        if (g_npart != part || g_nfile != L.c.file || (g_nfrom != M.parts[(size_t)part] && !g_nactive)) {
            snprintf(g_nbuf, sizeof g_nbuf, "%s", cc_base(M.parts[(size_t)part]).c_str());
            g_npart = part;
            g_nfile = L.c.file;
            g_nfrom = M.parts[(size_t)part];
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
        ImGui::InputText("Part###ccname", g_nbuf, sizeof g_nbuf);
        g_nactive = ImGui::IsItemActive();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Its name in the file (the game reads only its groups)");
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::string nb = g_nbuf;
            for (char& ch : nb)
                if (ch == '#') ch = ' ';
            while (!nb.empty() && nb.back() == ' ') nb.pop_back();
            while (!nb.empty() && nb[0] == ' ') nb.erase(0, 1);
            const std::string nn = cc_named(nb, cc_tags(M.parts[(size_t)part]));
            if (nn != M.parts[(size_t)part]) {
                if (std::find(M.parts.begin(), M.parts.end(), nn) != M.parts.end()) say_no(E, "Another part has the name " + cc_base(nn));
                else {
                    M.parts[(size_t)part] = nn;
                    E.hist_next = "Rename part";
                }
            }
            g_nfrom.clear();
        }
        // its groups: on while the game shows one of them
        const std::vector<uint32_t> tg = cc_tags(M.parts[(size_t)part]);
        auto set_tags = [&](const std::vector<uint32_t>& t) {
            const std::string nn = cc_named(cc_base(M.parts[(size_t)part]), t);
            if (nn == M.parts[(size_t)part]) return;
            if (std::find(M.parts.begin(), M.parts.end(), nn) != M.parts.end()) {
                say_no(E, "Another part has these groups and this name");
                return;
            }
            M.parts[(size_t)part] = nn;
            E.hist_next = "Groups of a part";
        };
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tg.empty() ? "Always on" : "On while shown:");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "A part with groups of the room is on only while the game shows one of them (a piece of the script)");
        for (size_t i = 0; i < tg.size(); i++) {
            ImGui::SameLine();
            if (ImGui::SmallButton(strfmt("%06X x###cctag%d", tg[i], (int)i).c_str())) {
                std::vector<uint32_t> t = tg;
                t.erase(t.begin() + (long)i);
                set_tags(t);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Take this group away");
        }
        // the groups of the script's pieces, in how many of the room's states each is shown
        std::map<uint32_t, int> cand;
        if (const MeshPart* mp = ccx_room_mesh(L.c))
            for (const auto& p : E.pieces) {
                const int gi = p.value("gi", -1);
                if (p.value("from", std::string()).empty() && gi >= 0 && gi < (int)mp->hdrs.size()) cand[ccx_group_addr(*mp, gi)] = 0;
            }
        for (const RoomState& s : E.states.list)
            for (uint32_t a : s.groups) {
                auto it = cand.find(a);
                if (it != cand.end()) it->second++;
            }
        if (cand.empty()) ImGui::TextDisabled("%s", "The script shows no pieces here: its parts are always on");
        else if (tg.size() < 8) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
            if (ImGui::BeginCombo("###ccaddtag", "Add a group of the room...", ImGuiComboFlags_HeightLargest)) {
                const int ns = (int)E.states.list.size();
                for (const auto& kv : cand) {
                    if (std::find(tg.begin(), tg.end(), kv.first) != tg.end()) continue;
                    if (ImGui::Selectable(strfmt("%06X  -  shown in %d of %d states###cg%06X", kv.first, kv.second, ns, kv.first).c_str())) {
                        std::vector<uint32_t> t = tg;
                        t.push_back(kv.first);
                        set_tags(t);
                    }
                }
                ImGui::EndCombo();
            }
        }
    }
    // the picked into another part
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
    if (ImGui::BeginCombo("###ccmoveto", "Move to part...", ImGuiComboFlags_HeightLargest)) {
        int to = -2;
        const std::vector<int> nf = part_n();
        for (int p = 0; p < (int)M.parts.size(); p++)
            if (p != part && nf[(size_t)p] > 0 && ImGui::Selectable(strfmt("%s###ccmv%d", cc_title(M, p).c_str(), p).c_str())) to = p;
        if (ImGui::Selectable("New part###ccmvnew")) to = -1;
        if (to != -2) {
            if (to < 0) to = cc_add_part(M, "part");
            for (int f : ccam_pick_) M.fp[(size_t)f] = to;
            cc_compact(M);
            E.hist_next = "Move to part";
        }
        ImGui::EndCombo();
    }
}

// ---------------------------------------------------------------- checks: --ccam-probe <dir> (with --select <room> --item ccoll)
void App::ccam_feed() {
    if (ccam_probe_.empty() || !g_gest.on) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = ++g_gest.f;
    io.AddMouseViewportEvent(g_gest.vp ? g_gest.vp : ImGui::GetMainViewport()->ID);
    if (f == 1) {   // (S89) Ctrl, Shift down through it
        if (g_gest.mods & 1) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (g_gest.mods & 2) io.AddKeyEvent(ImGuiMod_Shift, true);
        if (g_gest.mods & 4) io.AddKeyEvent(ImGuiMod_Alt, true);
    }
    if (f <= 3) io.AddMousePosEvent(g_gest.x, g_gest.y);
    else if (g_gest.clicks == 2) {   // (S89) a double click: down 4, up 6, down 8, up 10
        if (f == 4 || f == 8) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        else if (f == 6 || f == 10) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (g_gest.clicks == 3) {   // (S90) a slow double click: down 4, up 6, down gap s after the first, up 2 frames on
        if (f == 4) {
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            g_gest.t1 = ImGui::GetTime();
        } else if (f == 6) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        else if (f > 6 && !g_gest.second && ImGui::GetTime() - g_gest.t1 >= g_gest.gap) {
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            g_gest.second = true;
            g_gest.f2 = f;
        } else if (g_gest.second && f == g_gest.f2 + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    else if (f <= 12) {
        const float k = (f - 4) / 8.0f;
        io.AddMousePosEvent(g_gest.x + g_gest.dx * k, g_gest.y + g_gest.dy * k);
    } else if (f == 13) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (g_gest.clicks == 3 ? (g_gest.second && f >= g_gest.f2 + 6) || f > 2000 : f >= 16) {
        if (g_gest.mods & 1) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        if (g_gest.mods & 2) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (g_gest.mods & 4) io.AddKeyEvent(ImGuiMod_Alt, false);
        g_gest.on = false;
    }
}

void App::ccam_probes(Loaded& L) {
    if (ccam_probe_.empty() || ccam_probe_n_ < 0) return;
    const int n = ++ccam_probe_n_;
    RoomEdit& E = L.ed;
    CamMesh& M = E.ccam;
    static std::string rep;
    static int step = 0, wait = 0;
    static std::vector<int> want;
    static float mn0[3], mx0[3];
    static std::vector<CcRoomTri> pT;   // (S89) the view's triangles, the room's shell among them (ccx_shell)
    static std::vector<char> pS;
    static std::vector<CcRoomTri> pK;   // (S90) the room's polygons picked before a double click
    static float pn[3];                 // (S90) the picked face's normal
    static CcEdge pE;                   // (S90) the picked edge before its drag
    auto line = [&](const std::string& s) { rep += s + "\n"; };
    auto ok = [&](bool c, const std::string& s) { line((c ? "ok   " : "FAIL ") + s); };
    auto box = [&](float mn[3], float mx[3]) { return cc_bounds(M, cc_face_verts(M, ccam_pick_), mn, mx); };
    auto gesture = [&](float x, float y, float dx, float dy) {
        g_gest = CcGesture();
        g_gest.on = true;
        g_gest.x = g_img[0] + x;
        g_gest.y = g_img[1] + y;
        g_gest.dx = dx;
        g_gest.dy = dy;
        g_gest.vp = g_vp;
    };
    auto counts = [&](const CamMesh& m) { return strfmt("%d parts, %d faces, %d triangles", (int)m.parts.size(), m.nfaces(), cc_tris(m)); };
    const std::string stem = L.c.file ? L.c.file->stem : std::string();
    if (n == 1) {
        rep.clear();
        step = wait = 0;
        std::error_code ec;
        fs::create_directories(u8path(ccam_probe_), ec);
        line("ccam probe (S22g): " + stem);
        CcFind f;
        ccam_find(f, stem);
        std::string names;
        for (const std::string& s : f.names) names += (names.empty() ? "" : ", ") + s;
        line("names the game tries: " + names + (f.in_lib ? "" : " (not in the room library)"));
        line("its own: " + (f.base.label.empty() ? std::string("not found") : f.base.label) + (f.base.dir.empty() ? "" : " " + path_u8(f.base.dir)) +
             (f.base.pack ? strfmt(" (%d files)", (int)f.base.pack->size()) : std::string()) + (ccam_pack_err_.empty() ? "" : ", pack: " + ccam_pack_err_));
        line(strfmt("layers: %d, work %d (%s)", (int)f.layers.size(), f.work, path_u8(f.work_dir).c_str()));
        line("the file: collision\\" + E.ccam_name + ", shown from " + (E.ccam_from.empty() ? "-" : E.ccam_from) + (E.ccam_mod ? ", the mod has it" : ""));
        line("shown: " + counts(M) + "; the game's: " + counts(E.ccam_orig));
        if (!E.ccam_note.empty()) line("note: " + E.ccam_note);
        if (!ccam_probe_exe_.empty()) {   // --ccam-pack: that game's pack, only read
            std::map<std::string, std::string> pk;
            std::string err;
            const bool got = cc_pack_files(u8path(ccam_probe_exe_).wstring(), {"exported_rooms/collision/", "exported_rooms/library/manifest.txt"}, pk, &err);
            ok(got, got ? strfmt("pack of %s: %d files of exported_rooms/collision and its manifest", ccam_probe_exe_.c_str(), (int)pk.size())
                        : "pack of " + ccam_probe_exe_ + ": " + err);
            if (got) {
                auto it = pk.find("exported_rooms/library/manifest.txt");
                const std::vector<std::string> nm = cc_names(it != pk.end() ? it->second : std::string(), stem);
                ok(it != pk.end() && !nm.empty(), strfmt("pack manifest: %s, the room's names %d", it != pk.end() ? "yes" : "no", (int)nm.size()));
                for (const std::string& s : nm) {
                    auto fi = pk.find("exported_rooms/collision/" + ccx_lower(s));
                    if (fi == pk.end()) {
                        line("  " + s + ": -");
                        continue;
                    }
                    CamMesh m;
                    std::string note;
                    cc_read(fi->second, m, &note);
                    std::string dev;
                    const bool same = !f.base.dir.empty() && ccx_slurp(f.base.dir / u8path(s), dev) && dev == fi->second;
                    line(strfmt("  %s: %d bytes, %s%s%s", s.c_str(), (int)fi->second.size(), counts(m).c_str(), note.empty() ? "" : (", " + note).c_str(),
                                f.base.dir.empty() ? "" : same ? ", the same bytes as the dev's" : ", not the dev's bytes"));
                }
            }
        }
        ccam_mode_ = 0;
        if (getenv("DCME_CCAM_SHAPES")) step = 30;   // 21.11.2026 (S82): only Make automatically from the room's shapes
        if (getenv("DCME_CCAM_EDGES")) step = 60;    // 21.11.2026 (S89): only the foot, the edges, Chamfer, the object
        if (getenv("DCME_CCAM_DRAG")) step = 60;     // 22.11.2026 (S90): those, then the drags of faces and edges, the adding
        return;
    }
    if (n < 45 || g_gest.on) return;   // the view built; a gesture under way
    if (wait > 0) {
        wait--;
        return;
    }
    switch (step) {
    case 0: {   // a click on a face picks its piece
        if (M.empty()) {
            RoomAdd a;
            a.mid = true;
            room_add_mid(L, a);
            ccam_add(L, 0, a.at);
            ccam_pick_.clear();
            line("no faces here: a box added at the view's middle");
        }
        int face = -1;
        float sx = 0, sy = 0;
        for (int f = 0; f < M.nfaces() && face < 0; f++) {
            float c3[3] = {0, 0, 0};
            const int k = M.ncorn(f);
            for (int i = 0; i < k; i++)
                for (int j = 0; j < 3; j++) c3[j] += M.vert(M.corn(f)[i])[j] / (float)k;
            if (!v3d_.project(c3[0], c3[1], c3[2], sx, sy) || sx < 30 || sy < 30 || sx > g_vwh[0] - 30 || sy > g_vwh[1] - 30) continue;
            if (ccam_hit(L, sx, sy) == f) face = f;
        }
        if (face < 0) {
            line("FAIL no face of it to click in the view");
            step = 20;
            break;
        }
        want = ccx_faces_for(M, face, 0);
        ccam_pick_.clear();
        gesture(sx, sy, 0, 0);
        step = 1;
        wait = 4;
        break;
    }
    case 1:
        ok(ccam_pick_ == want, strfmt("a click on a face picks its piece: %d faces (picked %d)", (int)want.size(), (int)ccam_pick_.size()));
        if (ccam_pick_.empty()) ccam_pick_ = want;
        if (!g_hon[10] || !box(mn0, mx0)) {
            line("FAIL no middle knob");
            step = 7;
            break;
        }
        gesture(g_hxy[10][0], g_hxy[10][1], 120, 0);
        step = 2;
        wait = 4;
        break;
    case 2: {
        float mn[3], mx[3];
        box(mn, mx);
        const bool moved = std::fabs(mn[0] - mn0[0]) + std::fabs(mn[2] - mn0[2]) > 0.5f;
        const bool same = std::fabs((mx[0] - mn[0]) - (mx0[0] - mn0[0])) < 0.5f && std::fabs((mx[2] - mn[2]) - (mx0[2] - mn0[2])) < 0.5f &&
                          std::fabs(mn[1] - mn0[1]) < 0.5f;
        ok(moved && same, strfmt("the middle dragged 120 px: moved by %.0f, %.0f mm, the same size and height", mn[0] - mn0[0], mn[2] - mn0[2]));
        step = 3;
        wait = 40;   // the history takes the step
        break;
    }
    case 3: {
        ok(!E.undo.empty() && E.undo.back().what == "Move camera collision", "the step: " + (E.undo.empty() ? std::string("-") : E.undo.back().what));
        float a[3], b[3];
        edit_undo(L);
        box(a, b);
        ok(std::fabs(a[0] - mn0[0]) < 0.5f && std::fabs(a[2] - mn0[2]) < 0.5f, "undone: back where it was");
        edit_redo(L);
        box(a, b);
        ok(std::fabs(a[0] - mn0[0]) + std::fabs(a[2] - mn0[2]) > 0.5f, "redone: moved again");
        step = 4;
        wait = 4;
        break;
    }
    case 4: {   // a box at the view's middle: its sides and its top in the view
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_add(L, 0, a.at);
        line("a box added at the view's middle for its sides and top");
        step = 41;
        wait = 3;
        break;
    }
    case 41: {   // a side knob in the view dragged 80 px outwards along its axis on the screen
        if (!box(mn0, mx0)) {
            line("FAIL no box picked");
            step = 7;
            break;
        }
        const float cx = (mn0[0] + mx0[0]) * 0.5f, cy = (mn0[1] + mx0[1]) * 0.5f, cz = (mn0[2] + mx0[2]) * 0.5f;
        int id = -1;
        float dir[2] = {0, 0};
        for (int k : {21, 23, 20, 22}) {
            if (id >= 0 || !g_hon[k]) continue;
            const float* s = g_hxy[k];
            if (s[0] < 30 || s[1] < 30 || s[0] > g_vwh[0] - 30 || s[1] > g_vwh[1] - 30) continue;
            const int ax = k < 22 ? 0 : 2;
            const float out = k == 21 || k == 23 ? 1.0f : -1.0f;
            const float p[3] = {k == 20 ? mn0[0] : k == 21 ? mx0[0] : cx, cy, k == 22 ? mn0[2] : k == 23 ? mx0[2] : cz};
            float q[3] = {p[0], p[1], p[2]};
            q[ax] += out * 1000.0f;
            float a0, b0, a1, b1;
            if (!v3d_.project(p[0], p[1], p[2], a0, b0) || !v3d_.project(q[0], q[1], q[2], a1, b1)) continue;
            const float len = std::hypot(a1 - a0, b1 - b0);
            if (len < 5) continue;   // that axis along the view
            dir[0] = (a1 - a0) / len;
            dir[1] = (b1 - b0) / len;
            id = k;
        }
        if (id < 0) {
            line("FAIL no side knob in the view");
            step = 51;
            break;
        }
        line(strfmt("side knob %d", id));
        gesture(g_hxy[id][0], g_hxy[id][1], dir[0] * 80, dir[1] * 80);
        step = 5;
        wait = 4;
        break;
    }
    case 5: {
        float mn[3], mx[3];
        box(mn, mx);
        const bool grew = (mx[0] - mn[0]) - (mx0[0] - mn0[0]) > 0.5f || (mx[2] - mn[2]) - (mx0[2] - mn0[2]) > 0.5f;
        const bool kept = std::fabs((mx[1] - mn[1]) - (mx0[1] - mn0[1])) < 0.5f;
        ok(grew && kept, strfmt("a side dragged 80 px out: %.0f x %.0f mm, was %.0f x %.0f, the same height", mx[0] - mn[0], mx[2] - mn[2],
                                mx0[0] - mn0[0], mx0[2] - mn0[2]));
        step = 51;
        break;
    }
    case 51:
        if (!box(mn0, mx0) || !g_hon[30]) {
            line("FAIL no top knob");
            step = 7;
            break;
        }
        gesture(g_hxy[30][0], g_hxy[30][1], 0, -60);
        step = 6;
        wait = 4;
        break;
    case 6: {
        float mn[3], mx[3];
        box(mn, mx);
        ok(mx[1] - mn[1] > mx0[1] - mn0[1] + 0.5f && std::fabs(mx[1] - mx0[1]) < 0.5f,
           strfmt("the top dragged 60 px up: %.0f mm high, was %.0f, its foot stays", mx[1] - mn[1], mx0[1] - mn0[1]));
        step = 7;
        wait = 40;
        break;
    }
    case 7: {   // add, delete, copies, automatic
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        int nf = M.nfaces();
        ccam_add(L, 0, a.at);
        ok(M.nfaces() == nf + 6 && ccam_pick_.size() == 6, strfmt("Add box: %d faces more, %d picked", M.nfaces() - nf, (int)ccam_pick_.size()));
        const std::vector<int> boxf = ccam_pick_;
        ccam_add(L, 1, a.at);
        ok(M.nfaces() == nf + 7 && ccam_pick_.size() == 1, strfmt("Add wall: %d faces more, picked %d (into the box's part)", M.nfaces() - nf - 6, (int)ccam_pick_.size()));
        if (ccam_pick_.size() == 1) {
            const int* k = M.corn(ccam_pick_[0]);
            const float* p = M.vert(k[0]);
            const float* q = M.vert(k[1]);
            float e[3], t[3];
            v3d_.eye_mm(e);
            v3d_.target_mm(t);
            const float wx = q[0] - p[0], wz = q[2] - p[2], dx = t[0] - e[0], dz = t[2] - e[2];
            const float dot = (wx * dx + wz * dz) / std::max(1e-3f, std::sqrt((wx * wx + wz * wz) * (dx * dx + dz * dz)));
            ok(std::fabs(dot) < 0.01f, strfmt("the wall faces the view (along it %.3f)", dot));
        }
        ccam_delete(L);
        ok(M.nfaces() == nf + 6 && ccam_pick_.empty(), "Delete: the wall gone, none picked");
        ccam_pick_ = boxf;
        float bmn[3], bmx[3], cmn[3], cmx[3];
        box(bmn, bmx);
        ccam_dup(L);
        box(cmn, cmx);
        ok(M.nfaces() == nf + 12 && ccam_pick_.size() == 6 && std::fabs(cmn[0] - bmn[0] - 500) < 0.5f && std::fabs(cmn[2] - bmn[2] - 500) < 0.5f,
           strfmt("Duplicate: %d faces more, the copy 0.5 m beside it", M.nfaces() - nf - 6));
        nf = M.nfaces();
        ccam_auto(L, 0);
        line("Make from the walls: " + counts(M) + " (" + E.msg + ")");
        ccam_auto(L, 0);
        ok(true, "again from the walls: " + counts(M) + " (replaces its part)");
        ccam_auto(L, 1);
        int tagged = 0;
        for (const std::string& s : M.parts) tagged += cc_tags(s).empty() ? 0 : 1;
        ok(cc_tris(M) <= kCamTris, "Make from the room: " + counts(M) + strfmt(", %d parts with groups", tagged) + " (" + E.msg + ")");
        {   // the script's pieces of the room and in how many of its states each is shown (what gets a group)
            int ncg = 0;
            std::string sh;
            const MeshPart* mp = ccx_room_mesh(L.c);
            for (const auto& p : E.pieces) {
                const int gi = p.value("gi", -1);
                if (!p.value("from", std::string()).empty() || gi < 0) continue;
                ncg++;
                if (!mp) continue;
                const uint32_t ad = ccx_group_addr(*mp, gi);
                int s = 0;
                for (const RoomState& st : E.states.list) s += st.groups.count(ad) ? 1 : 0;
                sh += strfmt(" %06X:%d", ad, s);
            }
            line(strfmt("  pieces %d (of the room %d), states %d%s;%s", (int)E.pieces.size(), ncg, (int)E.states.list.size(),
                        E.states_ok ? "" : " (not read)", sh.c_str()));
        }
        step = 8;
        wait = 40;
        break;
    }
    case 8: {   // Save to the work folder, read again, Revert
        const CamMesh was = M;
        const bool saved = save_edit(L, 7, false);
        const fs::path p = work_root() / "collision" / u8path(E.ccam_name);
        std::string text;
        const bool have = ccx_slurp(p, text);
        CamMesh back, expect;
        cc_read(text, back);
        cc_read(cc_write(was, stem), expect);
        ok(saved && have && back == expect, "Save: " + path_u8(p) + strfmt(" (%d bytes), read back the same", (int)text.size()));
        ccam_load(L);
        ok(E.ccam_mod && M == expect && E.ccam_from == work_label(), "read again: the mod's file, from " + E.ccam_from);
        edit_saved(L, 7);
        revert_edit(L, 7);
        std::error_code ec;
        ok(!fs::exists(p, ec) && M == E.ccam_orig && !E.ccam_mod, "Revert: the file gone, as the game's (" + counts(M) + ")");
        {
            CcFind f;
            ccam_find(f, stem);
            ok(E.ccam_from == f.base.label, "after Revert shown from " + E.ccam_from);
        }
        step = 9;
        wait = 20;
        break;
    }
    case 9:   // pictures: Make automatically from the walls, then from the room (the pick of each)
        ccam_auto(L, 0);
        step = 10;
        wait = 6;
        break;
    case 10:
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_auto_walls.png");
        step = 11;
        wait = 3;
        break;
    case 11:
        ccam_auto(L, 1);
        step = 12;
        wait = 6;
        break;
    case 12:
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_auto_room.png");
        step = 13;
        wait = 3;
        break;
    case 13: {   // the Room tab's "+" of Camera collision (room_add_ask as its list asks): a wall at the view's middle
        RoomAdd a;
        a.k = K_CCOLL;
        a.what = 10;
        a.id = 1;
        a.mid = true;
        want = {M.nfaces()};
        room_add_ask(L, a);
        step = 14;
        wait = 3;
        break;
    }
    case 14: {
        ok(!want.empty() && M.nfaces() == want[0] + 1 && ccam_pick_.size() == 1,
           strfmt("the \"+\" of the Room tab, Wall: %d face more, picked %d", want.empty() ? 0 : M.nfaces() - want[0], (int)ccam_pick_.size()));
        RoomAdd a;   // the group's right click: Pick all
        a.k = K_CCOLL;
        a.what = -1;
        a.act = 'A';
        room_add_ask(L, a);
        step = 15;
        wait = 3;
        break;
    }
    case 15:
        ok((int)ccam_pick_.size() == M.nfaces(), strfmt("Pick all of the Room tab: %d of %d faces picked", (int)ccam_pick_.size(), M.nfaces()));
        step = 60;
        wait = 3;
        break;
    // ---- 21.11.2026 (S89): the foot, the edges (a wedge of a box), Chamfer, the room's polygons and Make collision for it
    case 60: {   // a box at the view's middle: its foot dragged 30 px up - lower, its top where it was
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_mode_ = 0;
        ccam_add(L, 0, a.at);
        line("(S89) a box added at the view's middle for its foot and its edges");
        step = 61;
        wait = 3;
        break;
    }
    case 61:
        if (!box(mn0, mx0) || !g_hon[31]) {
            line("FAIL no foot knob");
            step = 65;
            break;
        }
        gesture(g_hxy[31][0], g_hxy[31][1], 0, -30);
        step = 62;
        wait = 4;
        break;
    case 62: {
        float mn[3], mx[3];
        box(mn, mx);
        ok(mx[1] < mx0[1] - 0.5f && std::fabs(mn[1] - mn0[1]) < 0.5f,
           strfmt("the foot dragged 30 px up: %.0f mm high, was %.0f, its top stays", mx[1] - mn[1], mx0[1] - mn0[1]));
        box(mn0, mx0);   // the Edge way: a click on its top edge nearest the eye
        ccam_mode_ = 3;
        ccam_pick_.clear();
        g_edges.clear();
        step = 63;
        wait = 3;
        break;
    }
    case 63:
    case 64:
    case 641: {
        auto top = [&](int k, float* o) {   // the top's corners round (Y down: the top is the least y)
            k &= 3;
            o[0] = k == 1 || k == 2 ? mx0[0] : mn0[0];
            o[1] = mn0[1];
            o[2] = k >= 2 ? mx0[2] : mn0[2];
        };
        if (step == 63) {
            float eye[3];
            v3d_.eye_mm(eye);
            int best = -1;
            float bd = 0, bsx = 0, bsy = 0;
            for (int k = 0; k < 4; k++) {
                float a[3], b[3], sx, sy;
                top(k, a);
                top(k + 1, b);
                const float m[3] = {(a[0] + b[0]) * 0.5f, a[1], (a[2] + b[2]) * 0.5f};
                if (!v3d_.project(m[0], m[1], m[2], sx, sy) || sx < 30 || sy < 30 || sx > g_vwh[0] - 30 || sy > g_vwh[1] - 30) continue;
                const float d = (m[0] - eye[0]) * (m[0] - eye[0]) + (m[1] - eye[1]) * (m[1] - eye[1]) + (m[2] - eye[2]) * (m[2] - eye[2]);
                if (best < 0 || d < bd) {
                    best = k;
                    bd = d;
                    bsx = sx;
                    bsy = sy;
                }
            }
            if (best < 0) {
                line("FAIL no top edge of the box in the view");
                step = 65;
                break;
            }
            want = {best};
            gesture(bsx, bsy, 0, 0);
            step = 64;
            wait = 4;
            break;
        }
        const int k = want.empty() ? 0 : want[0];
        float a[3], b[3], c3[3], d3[3];
        top(k, a);
        top(k + 1, b);
        top(k + 2, c3);
        top(k + 3, d3);
        if (step == 64) {   // the edge picked; its diamond dragged onto the opposite top edge: a wedge
            const bool one = g_edges.size() == 1 && ((ccx_near3(g_edges[0].a, a, 0.5f) && ccx_near3(g_edges[0].b, b, 0.5f)) ||
                                                     (ccx_near3(g_edges[0].a, b, 0.5f) && ccx_near3(g_edges[0].b, a, 0.5f)));
            ok(one, strfmt("a click on the top edge in the Edge way: %d picked, that edge: %s", (int)g_edges.size(), one ? "yes" : "no"));
            if (!one || !g_hon[40]) {
                if (!g_hon[40]) line("FAIL no diamond knob");
                step = 65;
                break;
            }
            float sx, sy;
            v3d_.project((c3[0] + d3[0]) * 0.5f, c3[1], (c3[2] + d3[2]) * 0.5f, sx, sy);
            gesture(g_hxy[40][0], g_hxy[40][1], sx - g_hxy[40][0], sy - g_hxy[40][1]);
            step = 641;
            wait = 4;
            break;
        }
        std::vector<int> pc;   // 641: the box's piece now - by the edge where it went
        if (!g_edges.empty()) {
            const std::vector<int> ef = ccx_edge_faces(M, g_edges[0]);
            if (!ef.empty()) pc = ccx_piece(M, ef[0]);
        }
        const int nv = (int)cc_face_verts(M, pc).size();
        const bool there = !g_edges.empty() && ((ccx_near3(g_edges[0].a, d3, 0.5f) && ccx_near3(g_edges[0].b, c3, 0.5f)) ||
                                                (ccx_near3(g_edges[0].a, c3, 0.5f) && ccx_near3(g_edges[0].b, d3, 0.5f)));
        ok(pc.size() == 5 && nv == 6 && there, strfmt("the edge dragged onto the opposite one: a wedge of %d faces, %d corners (5, 6), the edge picked there: %s",
                                                     (int)pc.size(), nv, there ? "yes" : "no"));
        step = 642;
        wait = 40;   // the history takes the step
        break;
    }
    case 642: {
        ok(!E.undo.empty() && E.undo.back().what == "Move edge", "the step: " + (E.undo.empty() ? std::string("-") : E.undo.back().what));
        const int n2 = M.nfaces();
        edit_undo(L);
        const int n1 = M.nfaces();
        edit_redo(L);
        ok(n1 == n2 + 1 && M.nfaces() == n2, strfmt("undone: %d faces (the box), redone: %d (the wedge)", n1, M.nfaces()));
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_wedge.png");
        step = 65;
        wait = 6;
        break;
    }
    case 65: {   // Chamfer: an upright edge of a box; then 8 edges of another (4 upright, 4 on top) at once; their size changed
        auto piece_at = [&](const float* p) {
            for (int f = 0; f < M.nfaces(); f++)
                for (int i = 0; i < M.ncorn(f); i++)
                    if (ccx_near3(M.vert(M.corn(f)[i]), p, 0.5f)) return ccx_piece(M, f);
            return std::vector<int>();
        };
        auto new_box = [&](float dx, float* bm, float* bx, std::string& part) {
            RoomAdd a;
            a.mid = true;
            room_add_mid(L, a);
            ccam_mode_ = 0;
            ccam_pick_.clear();
            const float at[3] = {a.at[0] + dx, a.at[1], a.at[2]};
            ccam_add(L, 0, at);
            box(bm, bx);
            part = ccam_pick_.empty() ? std::string() : M.parts[(size_t)M.fp[(size_t)ccam_pick_[0]]];
            ccam_mode_ = 3;
            ccam_pick_.clear();
            g_edges.clear();
        };
        auto edge = [&](const std::string& part, float ax, float ay, float az, float bx, float by, float bz) {
            CcEdge e;
            e.part = part;
            e.a[0] = ax, e.a[1] = ay, e.a[2] = az;
            e.b[0] = bx, e.b[1] = by, e.b[2] = bz;
            g_edges.push_back(e);
        };
        float bm[3], bx[3];
        std::string part, msg;
        new_box(1600.0f, bm, bx, part);
        edge(part, bm[0], bm[1], bm[2], bm[0], bx[1], bm[2]);
        bool did = ccx_cham_start(M, L.c.file, msg);
        int nf = (int)piece_at(bx).size();
        ok(did && nf == 7 && g_cham.done == 1, strfmt("Chamfer an upright edge of a box: %d faces (7), %d cut - ", nf, g_cham.done) + msg);
        bool sized = ccx_cham_size(M, 300);
        nf = (int)piece_at(bx).size();
        ok(sized && nf == 7, strfmt("its size 300 mm: %d faces", nf) + (g_cham.why.empty() ? std::string() : ", " + g_cham.why));
        sized = ccx_cham_size(M, 2000);
        ok(!sized && !g_cham.why.empty() && g_cham.size == 300, "2000 mm (eats a 1 m box): kept at 300 - " + g_cham.why);
        new_box(-1600.0f, bm, bx, part);
        for (int k = 0; k < 4; k++) {
            const float x0 = k == 1 || k == 2 ? bx[0] : bm[0], z0 = k >= 2 ? bx[2] : bm[2];
            const int k1 = (k + 1) & 3;
            const float x1 = k1 == 1 || k1 == 2 ? bx[0] : bm[0], z1 = k1 >= 2 ? bx[2] : bm[2];
            edge(part, x0, bm[1], z0, x0, bx[1], z0);   // upright
            edge(part, x0, bm[1], z0, x1, bm[1], z1);   // on top
        }
        const float foot[3] = {(bm[0] + bx[0]) * 0.5f, bx[1], (bm[2] + bx[2]) * 0.5f};
        did = ccx_cham_start(M, L.c.file, msg);
        std::vector<int> pc;
        for (int f = 0; f < M.nfaces() && pc.empty(); f++) {   // by its foot's middle (a face of its foot holds no corner there)
            float c3[3] = {0, 0, 0};
            const int k = M.ncorn(f);
            for (int i = 0; i < k; i++)
                for (int j = 0; j < 3; j++) c3[j] += M.vert(M.corn(f)[i])[j] / (float)k;
            if (std::fabs(c3[0] - foot[0]) < 1 && std::fabs(c3[1] - foot[1]) < 1 && std::fabs(c3[2] - foot[2]) < 1) pc = ccx_piece(M, f);
        }
        ok(did && pc.size() == 14 && g_cham.done == 8, strfmt("Chamfer 8 edges of a box at once (4 upright, 4 on top): %d faces (14), %d cut - ",
                                                            (int)pc.size(), g_cham.done) + msg);
        sized = ccx_cham_size(M, 100);
        pc.clear();
        for (int f = 0; f < M.nfaces() && pc.empty(); f++) {
            float c3[3] = {0, 0, 0};
            const int k = M.ncorn(f);
            for (int i = 0; i < k; i++)
                for (int j = 0; j < 3; j++) c3[j] += M.vert(M.corn(f)[i])[j] / (float)k;
            if (std::fabs(c3[0] - foot[0]) < 1 && std::fabs(c3[1] - foot[1]) < 1 && std::fabs(c3[2] - foot[2]) < 1) pc = ccx_piece(M, f);
        }
        ok(sized && pc.size() == 14, strfmt("all 8 sized 100 mm at once: %d faces", (int)pc.size()));
        E.hist_next = "Chamfer 8 edges";
        step = 66;
        wait = 6;
        break;
    }
    case 66:
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_chamfer.png");
        step = 67;
        wait = 3;
        break;
    case 67:   // (S89b) the chamfer being sized: Undo past its start - asleep; Redo - its size live again
        ok(g_cham.on && g_cham.size == 100, strfmt("the chamfer being sized: %s, %d mm", g_cham.on ? "on" : "off", g_cham.size));
        edit_undo(L);
        step = 671;
        wait = 3;
        break;
    case 671:
        ok(!g_cham.on && !g_cham.made.empty(), strfmt("undone past its start: %s", g_cham.on ? "still on" : "asleep"));
        edit_redo(L);
        step = 672;
        wait = 3;
        break;
    case 672: {   // (S89b) then a box with corners of its own on each face (as one imported): one piece, its edge chamfered
        const bool live = g_cham.on && g_cham.size == 100;
        const bool sized = live && ccx_cham_size(M, 150);
        ok(live && sized && g_cham.size == 150, strfmt("redone: the chamfer on again at %d mm, sized 150 mm: %s", g_cham.size, sized ? "yes" : "no"));
        E.hist_next = "Chamfer size";
        ccx_cham_over();
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_mode_ = 0;
        ccam_pick_.clear();
        const float at[3] = {a.at[0], a.at[1], a.at[2] + 1600.0f};
        ccam_add(L, 0, at);
        float bm[3], bx[3];
        box(bm, bx);
        const std::vector<int> bf = ccam_pick_;
        for (int f : bf)
            for (int k = 0; k < M.ncorn(f); k++) {
                const int v = M.corn(f)[k];
                const float p[3] = {M.vert(v)[0], M.vert(v)[1], M.vert(v)[2]};
                M.fv[(size_t)M.fs[(size_t)f] + (size_t)k] = cc_add_vert(M, p[0], p[1], p[2]);
            }
        cc_compact(M);
        const int nv = (int)cc_face_verts(M, bf).size();
        const int np = bf.empty() ? 0 : (int)ccx_piece(M, bf[0]).size();
        ok(bf.size() == 6 && nv == 24 && np == 6, strfmt("a box with corners of its own on each face (%d corners): its piece %d faces (6)", nv, np));
        ccam_mode_ = 3;
        ccam_pick_.clear();
        g_edges.clear();
        CcEdge e;
        e.part = bf.empty() ? std::string() : M.parts[(size_t)M.fp[(size_t)bf[0]]];
        e.a[0] = bm[0], e.a[1] = bm[1], e.a[2] = bm[2];
        e.b[0] = bm[0], e.b[1] = bx[1], e.b[2] = bm[2];
        g_edges.push_back(e);
        std::string msg;
        const bool did = ccx_cham_start(M, L.c.file, msg);
        int nf = 0;
        for (int f = 0; f < M.nfaces() && !nf; f++)
            for (int i = 0; i < M.ncorn(f) && !nf; i++)
                if (ccx_near3(M.vert(M.corn(f)[i]), bx, 0.5f)) nf = (int)ccx_piece(M, f).size();
        ok(did && nf == 7 && g_cham.done == 1, strfmt("its upright edge chamfered: %d faces (7), %d cut - ", nf, g_cham.done) + msg);
        E.hist_next = "Chamfer";
        step = 68;
        wait = 6;
        break;
    }
    case 68: {   // (S89) the room's shell in the view: Ctrl+double click on it - its polygon alone; the thing nearest the view's middle
                 // (its object 6 triangles or more): Ctrl+click - its polygon, Ctrl+double click - its object, none of the shell in it
        ccx_cham_over();
        ccam_mode_ = 0;
        ccam_pick_.clear();
        g_edges.clear();
        g_rpick.clear();
        pT = pick_f_ == L.c.file ? ccx_view_tris(pick_tris_) : std::vector<CcRoomTri>();
        std::vector<CaFloor> fl;
        std::vector<std::array<float, 2>> fy;
        Collision own;
        if (const Collision* cc = ccx_coll(E, L.c, own)) ccx_floors(*cc, fl, &fy);
        pS = ccx_shell(pT, fl, fy);
        int cnt[5] = {0, 0, 0, 0, 0};
        for (char s : pS) cnt[(unsigned char)s < 5 ? (unsigned char)s : 0]++;
        line(strfmt("the room's shell: %d floor, %d ceiling, %d wall, %d big flat triangles; %d of %d a thing's (%d floors in its DAT)", cnt[1], cnt[2],
                    cnt[3], cnt[4], cnt[0], (int)pT.size(), (int)fl.size()));
        static const char* const kShellName[5] = {"thing", "floor", "ceiling", "wall", "big flat"};
        struct Cand {
            float x, y, d;
            int ti;
        };
        std::vector<Cand> cand;
        float sx = -1, sy = -1;
        int sk = 0;
        for (int j = 0; j < 13; j++)
            for (int i = 0; i < 13; i++) {
                const float x = g_vwh[0] * (0.2f + 0.05f * (float)i), y = g_vwh[1] * (0.2f + 0.05f * (float)j);
                MeshHit h;
                if (!mesh_pick(L, x, y, h, false) || h.kind > 2 || h.fntri <= 0) continue;
                CcRoomTri r;
                std::copy(h.ftri, h.ftri + 9, r.v);
                int ti = -1;
                for (int q = 0; q < (int)pT.size() && ti < 0; q++)
                    if (ccx_same_tri(pT[(size_t)q], r)) ti = q;
                if (ti < 0) continue;
                if (pS[(size_t)ti]) {
                    if (sx < 0) {
                        sx = x;
                        sy = y;
                        sk = (unsigned char)pS[(size_t)ti] < 5 ? (unsigned char)pS[(size_t)ti] : 0;
                    }
                    continue;
                }
                cand.push_back({x, y, std::hypot(x - 0.5f * g_vwh[0], y - 0.5f * g_vwh[1]), ti});
            }
        std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return a.d < b.d; });
        float tx = -1, ty = -1;
        std::vector<int> expect;
        for (const Cand& q : cand) {
            int why = 0;
            expect = ccx_object_of(pT, {q.ti}, &pS, &why);
            if (expect.size() >= 6) {
                tx = q.x;
                ty = q.y;
                break;
            }
        }
        if (tx < 0) {
            line(strfmt("FAIL no thing of 6 triangles or more in the view (%d polygons of things there)", (int)cand.size()));
            step = getenv("DCME_CCAM_DRAG") ? 94 : 20;
            break;
        }
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (int i : expect)
            for (int k = 0; k < 9; k++) {
                lo[k % 3] = std::min(lo[k % 3], pT[(size_t)i].v[k]);
                hi[k % 3] = std::max(hi[k % 3], pT[(size_t)i].v[k]);
            }
        int uniq = 0;   // (S90) each polygon once, as the pick keeps them (the room's model draws some twice)
        for (size_t a = 0; a < expect.size(); a++) {
            bool dup = false;
            for (size_t b = 0; b < a && !dup; b++) dup = ccx_same_tri(pT[(size_t)expect[a]], pT[(size_t)expect[b]]);
            uniq += dup ? 0 : 1;
        }
        line(strfmt("a thing at %.0f, %.0f of the view: its object %d triangles (and %d lying on them, drawn twice), %.0f x %.0f x %.0f mm", tx,
                    ty, uniq, (int)expect.size() - uniq, hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]));
        int seed_key = -1;   // (S89b) its seed's model group; a big seed (over 1.2 m) grows by its own groups alone
        bool big_seed = false;
        {
            std::string dbg;
            int why = 0;
            for (const Cand& q : cand)
                if (q.x == tx && q.y == ty) {
                    ccx_object_of(pT, {q.ti}, &pS, &why, &dbg);
                    seed_key = ((int)pT[(size_t)q.ti].kind << 16) | (int)pT[(size_t)q.ti].group;
                    break;
                }
            big_seed = dbg.find("any part of its model groups") != std::string::npos;
            if (!dbg.empty() && dbg.back() == '\n') dbg.pop_back();
            line(dbg);
        }
        want = {(int)tx, (int)ty, uniq, big_seed ? 1 : 0, seed_key, (int)sx, (int)sy};   // (S90) the shell's place too
        if (sx < 0) {
            line("FAIL no polygon of the room's floor, walls or ceiling in the view");
            gesture(tx, ty, 0, 0);
            g_gest.mods = 1;
            step = 69;
        } else {
            line(strfmt("the room's %s at %.0f, %.0f of the view", kShellName[sk], sx, sy));
            gesture(sx, sy, 0, 0);
            g_gest.mods = 1;
            g_gest.clicks = 2;
            step = 680;
        }
        wait = 4;
        break;
    }
    case 680: {   // its polygon alone, the reason said
        const int n0 = (int)g_rpick.size();
        ok(n0 >= 1 && n0 <= 2 && E.msg.find("not a thing") != std::string::npos,
           strfmt("Ctrl+double click on it: %d triangle%s picked (", n0, n0 == 1 ? "" : "s") + E.msg + ")");
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_shell_pick.png");
        gesture((float)want[0], (float)want[1], 0, 0);
        g_gest.mods = 1;
        step = 69;
        wait = 4;
        break;
    }
    case 69: {
        if (ImGui::GetTime() - g_rclick_t <= ccx_dbl_time() + 0.05) break;   // (S90) its double click's first click not one with the
                                                                              // click before (a double click as slow as Windows takes)
        const int n1 = (int)g_rpick.size();
        ok(n1 >= 1 && n1 <= 2, strfmt("Ctrl+click on the thing: %d triangle%s picked (its polygon)", n1, n1 == 1 ? "" : "s"));
        gesture((float)want[0], (float)want[1], 0, 0);
        g_gest.mods = 1;
        g_gest.clicks = 2;
        step = 70;
        wait = 4;
        break;
    }
    case 70: {
        const int n2 = (int)g_rpick.size();
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        int of_shell = 0;
        for (const CcRoomTri& t : g_rpick) {
            for (int k = 0; k < 9; k++) {
                lo[k % 3] = std::min(lo[k % 3], t.v[k]);
                hi[k % 3] = std::max(hi[k % 3], t.v[k]);
            }
            for (size_t q = 0; q < pT.size(); q++)
                if (ccx_same_tri(pT[q], t)) {
                    of_shell += pS[q] ? 1 : 0;
                    break;
                }
        }
        const double dg = n2 ? std::sqrt((double)(hi[0] - lo[0]) * (hi[0] - lo[0]) + (double)(hi[1] - lo[1]) * (hi[1] - lo[1]) +
                                         (double)(hi[2] - lo[2]) * (hi[2] - lo[2]))
                             : 0.0;
        ok(n2 == want[2] && of_shell == 0 && dg < 6000.0,
           strfmt("Ctrl+double click on the thing: its object, %d triangles (%d expected, %d of the shell), %.0f x %.0f x %.0f mm, x %.0f..%.0f y "
                  "%.0f..%.0f z %.0f..%.0f",
                  n2, want[2], of_shell, hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]));
        {   // (S89b) its model groups (a big one grows by its own alone)
            std::map<int, int> gs;
            for (const CcRoomTri& t : g_rpick) gs[((int)t.kind << 16) | (int)t.group]++;
            std::string s;
            for (const auto& g : gs) s += strfmt(" kind %d group %d - %d tris;", g.first >> 16, g.first & 0xFFFF, g.second);
            if (want.size() >= 5 && want[3]) {   // a big one: each part of it (triangles sharing a corner) has a triangle of its seed's
                                                 // group (a part may mix the room's mesh groups)
                const size_t nr = g_rpick.size();
                std::vector<int> pu(nr);
                for (size_t i = 0; i < nr; i++) pu[i] = (int)i;
                auto top_of = [&](int a) {
                    while (pu[(size_t)a] != a) a = pu[(size_t)a] = pu[(size_t)pu[(size_t)a]];
                    return a;
                };
                std::map<std::array<long, 3>, int> cat;
                for (size_t i = 0; i < nr; i++)
                    for (int c = 0; c < 3; c++) {
                        const float* q3 = g_rpick[i].v + c * 3;
                        const auto e = cat.emplace(std::array<long, 3>{std::lround(q3[0]), std::lround(q3[1]), std::lround(q3[2])}, (int)i);
                        if (!e.second) pu[(size_t)top_of((int)i)] = top_of(e.first->second);
                    }
                std::map<int, bool> has;
                for (size_t i = 0; i < nr; i++) {
                    bool& h = has[top_of((int)i)];
                    h = h || ((((int)g_rpick[i].kind << 16) | (int)g_rpick[i].group) == want[4]);
                }
                int bad = 0;
                for (const auto& q : has) bad += q.second ? 0 : 1;
                ok(bad == 0, strfmt("a big one: %d parts, %d of them with none of its seed's model group (kind %d group %d) - by triangle:", (int)has.size(),
                                    bad, want[4] >> 16, want[4] & 0xFFFF) + s);
            } else
                line("  its model groups:" + s);
        }
        std::copy(lo, lo + 3, mn0);
        std::copy(hi, hi + 3, mx0);
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_object_pick.png");
        step = 701;
        wait = 3;
        break;
    }
    case 701:
        g_rmake = true;   // the panel's Make collision for it (the view makes it this frame)
        step = 71;
        wait = 3;
        break;
    case 71: {   // one simple shape round the object: within its box (a turned box's corners a quarter of it out at most)
        int obj = -1;
        for (int p = 0; p < (int)M.parts.size(); p++)
            if (cc_base(M.parts[(size_t)p]).rfind("object", 0) == 0) obj = p;
        const std::vector<int> pf = obj >= 0 ? cc_part_faces(M, obj) : std::vector<int>();
        float lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
        const bool got = !pf.empty() && cc_bounds(M, cc_face_verts(M, pf), lo, hi);
        double dg = 0;
        for (int a = 0; a < 3; a++) dg += (double)(mx0[a] - mn0[a]) * (mx0[a] - mn0[a]);
        const float mg = (float)std::max(300.0, 0.25 * std::sqrt(dg));
        bool inside = got;
        for (int a = 0; a < 3 && inside; a++) inside = lo[a] >= mn0[a] - mg && hi[a] <= mx0[a] + mg;
        ok(obj >= 0 && pf.size() >= 4 && inside && !ccam_pick_.empty(),
           "Make collision for it: " + (obj >= 0 ? M.parts[(size_t)obj] : std::string("-")) +
               strfmt(", %d faces, %.0f x %.0f x %.0f mm (the object's %.0f x %.0f x %.0f), %d picked (", (int)pf.size(), hi[0] - lo[0], hi[1] - lo[1],
                      hi[2] - lo[2], mx0[0] - mn0[0], mx0[1] - mn0[1], mx0[2] - mn0[2], (int)ccam_pick_.size()) +
               E.msg + strfmt("); the room's turn %.1f deg", g_rmake_yaw * 180.0f / 3.14159265f));
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_object.png");
        step = getenv("DCME_CCAM_DRAG") ? 90 : 20;
        wait = 3;
        break;
    }
    case 30: {   // (S82) Make automatically from the room's shapes: each shape's part in the report
        int f0 = 0;   // (S86) the other parts' faces: Make takes away the earlier "auto shape" parts first
        for (int f = 0; f < M.nfaces(); f++) {
            const int q = M.fp[(size_t)f];
            if (q < 0 || q >= (int)M.parts.size() || cc_base(M.parts[(size_t)q]).rfind(kAutoShape, 0) != 0) f0++;
        }
        line("before: " + counts(M));
        ccam_auto(L, 2);
        ok(M.nfaces() > f0, "Make from the shapes: " + counts(M) + " (" + E.msg + ")");
        for (size_t a = 0, b; a < g_ca_log.size(); a = b + 1) {   // (S86) the generator's report
            b = g_ca_log.find('\n', a);
            if (b == std::string::npos) b = g_ca_log.size();
            line("  | " + g_ca_log.substr(a, b - a));
        }
        for (int p = 0; p < (int)M.parts.size(); p++) {
            if (cc_base(M.parts[(size_t)p]).rfind(kAutoShape, 0) != 0) continue;
            const std::vector<int> pf = cc_part_faces(M, p);
            float a[3] = {0, 0, 0}, b[3] = {0, 0, 0};
            cc_bounds(M, cc_face_verts(M, pf), a, b);
            line(strfmt("  %s: %d faces, x %.0f..%.0f y %.0f..%.0f z %.0f..%.0f", M.parts[(size_t)p].c_str(), (int)pf.size(), a[0], b[0], a[1], b[1], a[2],
                        b[2]));
        }
        if (getenv("DCME_CCAM_SHAPES_SAVE")) {   // 21.11.2026 (S83): the shapes alone saved into the work package (the probe's copy)
            std::vector<int> other;
            for (int f = 0; f < M.nfaces(); f++) {
                const int q = M.fp[(size_t)f];
                if (q < 0 || q >= (int)M.parts.size() || cc_base(M.parts[(size_t)q]).rfind(kAutoShape, 0) != 0) other.push_back(f);
            }
            if (!other.empty()) cc_del_faces(M, other);
            const bool saved = ccam_save(L);
            const fs::path sp = work_root() / "collision" / u8path(E.ccam_name);
            std::string text;
            const bool have = ccx_slurp(sp, text);
            CamMesh back, expect;
            cc_read(text, back);
            cc_read(cc_write(M, stem), expect);
            ok(saved && have && back == expect && back.nfaces() == M.nfaces(),
               "Save of the shapes alone: " + path_u8(sp) + strfmt(" (%d bytes, %d faces of other parts left out), read back: ", (int)text.size(), (int)other.size()) +
                   counts(back));
        }
        want = {M.nfaces(), cc_tris(M), (int)M.parts.size()};
        step = 31;
        wait = 6;
        break;
    }
    case 31:
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_auto_shapes.png");
        step = 32;
        wait = 3;
        break;
    case 32: {   // made again: the same shapes in place of the old ones
        const CamMesh was = M;
        ccam_auto(L, 2);
        ok(want.size() == 3 && M.nfaces() == want[0] && cc_tris(M) == want[1] && (int)M.parts.size() == want[2],
           "made again: " + counts(M) + (M == was ? ", the same mesh" : ", not the same mesh"));
        ccam_pick_.clear();
        step = 33;
        wait = 6;
        break;
    }
    case 33:
        snap_path = path_u8(u8path(ccam_probe_) / "ccam_auto_shapes_all.png");
        step = 20;
        wait = 3;
        break;
    case 90: {   // (S90) a Ctrl+click on the room's shell, then a Ctrl+double click on the thing: its object added to that polygon
        ccam_mode_ = 0;
        ccam_pick_.clear();
        g_rpick.clear();
        if (want.size() < 7 || want[5] < 0) {
            line("FAIL no polygon of the room's shell in the view: Ctrl+double click's adding not checked");
            step = 94;
            break;
        }
        gesture((float)want[5], (float)want[6], 0, 0);
        g_gest.mods = 1;
        step = 91;
        wait = 4;
        break;
    }
    case 91:
    case 93: {   // the shell's polygon picked: a Ctrl+double click on the thing (93: a slow one, between ImGui's time and Windows')
        pK = g_rpick;
        gesture((float)want[0], (float)want[1], 0, 0);
        g_gest.mods = 1;
        if (step == 91) g_gest.clicks = 2;
        else {
            g_gest.clicks = 3;
            g_gest.gap = ImGui::GetIO().MouseDoubleClickTime + 0.03f;
        }
        step = step == 91 ? 92 : 931;
        wait = 4;
        break;
    }
    case 92:
    case 931: {
        bool has = !pK.empty();
        for (const CcRoomTri& t : pK) {
            bool in = false;
            for (const CcRoomTri& p : g_rpick) in = in || ccx_same_tri(p, t);
            has = has && in;
        }
        const bool slow = step == 931;
        if (!slow || ccx_dbl_time() >= ImGui::GetIO().MouseDoubleClickTime + 0.1f) {
            const std::string how = slow ? strfmt("a slow Ctrl+double click (%.2f s apart, Windows takes %.2f)", g_gest.gap, ccx_dbl_time()) : "Ctrl+double click";
            ok(has && pK.size() <= 2 && (int)g_rpick.size() == want[2] + (int)pK.size(),
               strfmt("%s on the thing after a Ctrl+click on the shell: %d triangles picked (its object %d + the shell's %d), the shell's in: %s", how.c_str(),
                      (int)g_rpick.size(), want[2], (int)pK.size(), has ? "yes" : "no"));
        } else
            line(strfmt("a slow double click not checked: Windows takes one within %.2f s, ImGui %.2f", ccx_dbl_time(), ImGui::GetIO().MouseDoubleClickTime));
        if (!slow) {   // the shell's polygon alone again, then a slow one
            gesture((float)want[5], (float)want[6], 0, 0);
            g_gest.mods = 1;
            step = 93;
        } else {
            snap_path = path_u8(u8path(ccam_probe_) / "ccam_object_added.png");
            step = 94;
        }
        wait = 4;
        break;
    }
    case 94: {   // (S90) a box with corners of its own on each face (as one imported), the Face way: its upright face facing the view
        g_rpick.clear();
        g_edges.clear();
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_mode_ = 0;
        ccam_pick_.clear();
        float at[3] = {a.at[0], a.at[1], a.at[2] - 1600.0f};
        v3d_.ground(g_vwh[0] * 0.25f, g_vwh[1] * 0.72f, a.at[1], at[0], at[2]);   // on the floor low left in the view
        ccam_add(L, 0, at);
        const std::vector<int> bf = ccam_pick_;
        for (int f : bf)
            for (int k = 0; k < M.ncorn(f); k++) {
                const int v = M.corn(f)[k];
                const float p[3] = {M.vert(v)[0], M.vert(v)[1], M.vert(v)[2]};
                M.fv[(size_t)M.fs[(size_t)f] + (size_t)k] = cc_add_vert(M, p[0], p[1], p[2]);
            }
        cc_compact(M);
        float eye[3];
        v3d_.eye_mm(eye);
        int best = -1;
        float bd = 0;
        for (int f : bf) {   // an upright one facing the view, its normal the longest on the screen (the best for a drag along it)
            float nf[3], c[3] = {0, 0, 0}, sx0, sy0, sx1, sy1;
            if (!ccx_normal(M, {f}, nf) || std::fabs(nf[1]) > 0.5f) continue;
            for (int k = 0; k < M.ncorn(f); k++)
                for (int j = 0; j < 3; j++) c[j] += M.vert(M.corn(f)[k])[j] / (float)M.ncorn(f);
            const float l = std::sqrt((eye[0] - c[0]) * (eye[0] - c[0]) + (eye[1] - c[1]) * (eye[1] - c[1]) + (eye[2] - c[2]) * (eye[2] - c[2]));
            const float to = (nf[0] * (eye[0] - c[0]) + nf[1] * (eye[1] - c[1]) + nf[2] * (eye[2] - c[2])) / std::max(l, 1.0f);
            if (to < 0.1f || !v3d_.project(c[0], c[1], c[2], sx0, sy0) ||
                !v3d_.project(c[0] + nf[0] * 500, c[1] + nf[1] * 500, c[2] + nf[2] * 500, sx1, sy1))
                continue;
            const float sl = std::hypot(sx1 - sx0, sy1 - sy0);
            if (best < 0 || sl > bd) {
                best = f;
                bd = sl;
            }
        }
        if (best < 0 || bf.size() != 6) {
            line("FAIL no box for the face's drag");
            step = 97;
            break;
        }
        ccx_normal(M, {best}, pn);
        const int nv = (int)cc_face_verts(M, bf).size();
        ccam_mode_ = 1;
        ccam_pick_ = {best};
        ccam_pick_f_ = L.c.file;
        box(mn0, mx0);
        line(strfmt("(S90) a box of 6 faces with corners of their own (%d), the Face way: its face facing the view picked, its normal %.2f %.2f %.2f", nv,
                    pn[0], pn[1], pn[2]));
        step = 95;
        wait = 4;
        break;
    }
    case 95:
    case 96: {   // its middle dragged 50 px along its normal on the screen and 30 px across it: along its normal alone (95); with Alt, across (96)
        const float c[3] = {(mn0[0] + mx0[0]) * 0.5f, (mn0[1] + mx0[1]) * 0.5f, (mn0[2] + mx0[2]) * 0.5f};
        float sx0, sy0, sx1, sy1;
        const bool seen = g_hon[10] && v3d_.project(c[0], c[1], c[2], sx0, sy0) &&
                          v3d_.project(c[0] + pn[0] * 500, c[1] + pn[1] * 500, c[2] + pn[2] * 500, sx1, sy1) && std::hypot(sx1 - sx0, sy1 - sy0) >= 1;
        if (!seen) {
            line("FAIL no middle knob for the face, or its normal end on in the view");
            step = 97;
            break;
        }
        const float ul = std::hypot(sx1 - sx0, sy1 - sy0), ux = (sx1 - sx0) / ul, uy = (sy1 - sy0) / ul;
        gesture(g_hxy[10][0], g_hxy[10][1], ux * 50 - uy * 30, uy * 50 + ux * 30);
        if (step == 96) g_gest.mods = 4;
        step = step == 95 ? 951 : 961;
        wait = 40;   // the history takes the step
        break;
    }
    case 951:
    case 961: {
        float mn[3], mx[3];
        box(mn, mx);
        float d[3], along = 0, across = 0;
        for (int k = 0; k < 3; k++) {
            d[k] = (mn[k] + mx[k]) * 0.5f - (mn0[k] + mx0[k]) * 0.5f;
            along += d[k] * pn[k];
        }
        for (int k = 0; k < 3; k++) across += (d[k] - along * pn[k]) * (d[k] - along * pn[k]);
        across = std::sqrt(across);
        const std::vector<int> pc = ccam_pick_.size() == 1 ? ccx_piece(M, ccam_pick_[0]) : std::vector<int>();
        const int nv = (int)cc_face_verts(M, pc).size();
        const std::string st = E.undo.empty() ? std::string("-") : E.undo.back().what;
        if (step == 951)
            ok(pc.size() == 6 && nv == 8 && along > 1 && across < 0.5f && st == "Move face",
               strfmt("its middle dragged 50 px along its normal and 30 px across: %.0f mm along it, %.0f across (0); its piece %d faces, %d corners "
                      "(6, 8: the faces round it went with it); the step: %s",
                      along, across, (int)pc.size(), nv, st.c_str()));
        else
            ok(pc.size() == 6 && nv == 8 && across > 1 && std::fabs(d[1]) < 0.5f && st == "Move face",
               strfmt("with Alt: %.0f mm along its normal, %.0f across it, %.0f up (0); its piece %d faces, %d corners (6, 8); the step: %s", along, across,
                      -d[1], (int)pc.size(), nv, st.c_str()));
        box(mn0, mx0);
        if (step == 951) {
            step = 96;
            wait = 3;
        } else {
            snap_path = path_u8(u8path(ccam_probe_) / "ccam_face_drag.png");
            step = 97;
            wait = 6;
        }
        break;
    }
    case 97: {   // (S90) the Edge way: a box's top edge nearest the view - its diamond dragged up, then (Ctrl) across it on the floor, then
                 // (Alt) across: each the way it goes alone
        g_rpick.clear();
        RoomAdd a;
        a.mid = true;
        room_add_mid(L, a);
        ccam_mode_ = 0;
        ccam_pick_.clear();
        float at[3] = {a.at[0] + 1600.0f, a.at[1], a.at[2] - 1600.0f};
        v3d_.ground(g_vwh[0] * 0.75f, g_vwh[1] * 0.72f, a.at[1], at[0], at[2]);   // on the floor low right in the view
        ccam_add(L, 0, at);
        float bm[3], bx[3];
        const bool got = box(bm, bx);
        const std::string part = ccam_pick_.empty() ? std::string() : M.parts[(size_t)M.fp[(size_t)ccam_pick_[0]]];
        float eye[3];
        v3d_.eye_mm(eye);
        int best = -1;
        float bd = 0;
        CcEdge be;
        auto top = [&](int j, float* o) {
            j &= 3;
            o[0] = j == 1 || j == 2 ? bx[0] : bm[0];
            o[1] = bm[1];
            o[2] = j >= 2 ? bx[2] : bm[2];
        };
        for (int k = 0; k < 4 && got; k++) {
            CcEdge e;
            e.part = part;
            top(k, e.a);
            top(k + 1, e.b);
            const float m[3] = {(e.a[0] + e.b[0]) * 0.5f, e.a[1], (e.a[2] + e.b[2]) * 0.5f};
            float sx, sy;
            if (!v3d_.project(m[0], m[1], m[2], sx, sy) || sx < 60 || sy < 60 || sx > g_vwh[0] - 60 || sy > g_vwh[1] - 60) continue;
            const float dd = (m[0] - eye[0]) * (m[0] - eye[0]) + (m[1] - eye[1]) * (m[1] - eye[1]) + (m[2] - eye[2]) * (m[2] - eye[2]);
            if (best < 0 || dd < bd) {
                best = k;
                bd = dd;
                be = e;
            }
        }
        if (best < 0) {
            line("FAIL no top edge of a box in the view for the edge's drag");
            step = 99;
            break;
        }
        ccam_pick_.clear();
        ccam_mode_ = 3;
        g_edges.assign(1, be);
        g_edges_f = L.c.file;
        line(strfmt("(S90) the Edge way: a box's top edge along %s nearest the view picked", (best & 1) ? "Z" : "X"));
        step = 971;
        wait = 4;
        break;
    }
    case 971:
    case 972:
    case 973:
    case 974: {
        const int ax = !want.empty() && want[0] == 0 ? 0 : 2;
        const char* an = ax == 0 ? "X" : "Z";
        if (step > 971) {   // where the drag before took it
            const bool one = g_edges.size() == 1;
            float d[3] = {0, 0, 0};
            bool same = one;
            for (int k = 0; k < 3 && one; k++) {
                d[k] = g_edges[0].a[k] - pE.a[k];
                same = same && std::fabs(g_edges[0].b[k] - pE.b[k] - d[k]) < 0.5f;
            }
            if (step == 972)
                ok(same && -d[1] > 1 && std::fabs(d[0]) < 0.5f && std::fabs(d[2]) < 0.5f,
                   strfmt("the diamond dragged 40 px up and 8 px aside: up %.0f mm, X %.0f, Z %.0f (0)", -d[1], d[0], d[2]));
            else if (step == 973)
                ok(same && std::fabs(d[ax]) > 1 && std::fabs(d[1]) < 0.5f && std::fabs(d[2 - ax]) < 0.5f,
                   strfmt("with Ctrl 40 px along %s on the screen and 12 px across it: %s %.0f mm, up %.0f, %s %.0f (0)", an, an, d[ax], -d[1],
                          ax == 0 ? "Z" : "X", d[2 - ax]));
            else
                ok(same && std::fabs(d[0]) > 1 && std::fabs(d[2]) > 1 && std::fabs(d[1]) < 0.5f,
                   strfmt("with Ctrl+Alt across, between X and Z on the screen: X %.0f mm, Z %.0f, up %.0f (0)", d[0], d[2], -d[1]));
            if (!one) {
                step = 99;
                break;
            }
        }
        if (step == 974) {
            snap_path = path_u8(u8path(ccam_probe_) / "ccam_edge_axis.png");
            step = 99;
            wait = 6;
            break;
        }
        if (!g_hon[40] || g_edges.size() != 1) {
            line("FAIL no diamond knob");
            step = 99;
            break;
        }
        pE = g_edges[0];
        const float c[3] = {(pE.a[0] + pE.b[0]) * 0.5f, (pE.a[1] + pE.b[1]) * 0.5f, (pE.a[2] + pE.b[2]) * 0.5f};
        auto on_screen = [&](int k, float& ux, float& uy) {   // the axis's way on the screen there (of length 1)
            float q[3] = {c[0], c[1], c[2]}, sx0, sy0, sx1, sy1;
            q[k] += 500;
            ux = uy = 0;
            if (!v3d_.project(c[0], c[1], c[2], sx0, sy0) || !v3d_.project(q[0], q[1], q[2], sx1, sy1)) return;
            const float l = std::hypot(sx1 - sx0, sy1 - sy0);
            if (l < 1e-3f) return;
            ux = (sx1 - sx0) / l;
            uy = (sy1 - sy0) / l;
        };
        float dx = 8, dy = -40;
        if (step == 972) {   // along X or Z, the one the most level on the screen (up and down is Y's), 12 px across it
            float xx, xy, zx, zy;
            on_screen(0, xx, xy);
            on_screen(2, zx, zy);
            const int k = std::fabs(xy) <= std::fabs(zy) ? 0 : 2;
            want = {k};
            const float ux = k == 0 ? xx : zx, uy = k == 0 ? xy : zy;
            dx = ux * 40 - uy * 12;
            dy = uy * 40 + ux * 12;
        } else if (step == 973) {   // (Ctrl too: no corner it might go onto)
            float xx, xy, zx, zy;
            on_screen(0, xx, xy);
            on_screen(2, zx, zy);
            const float l = std::max(1e-3f, std::hypot(xx + zx, xy + zy));
            dx = (xx + zx) / l * 40;
            dy = (xy + zy) / l * 40;
        }
        gesture(g_hxy[40][0], g_hxy[40][1], dx, dy);
        if (step == 972) g_gest.mods = 1;
        if (step == 973) g_gest.mods = 5;
        step++;
        wait = 6;
        break;
    }
    default: {   // the biggest part picked for the shot, the report
        int best = -1, bn = 0;
        for (int p = 0; p < (int)M.parts.size(); p++) {
            const int k = (int)cc_part_faces(M, p).size();
            if (k > bn) {
                bn = k;
                best = p;
            }
        }
        if (best >= 0) {
            ccam_pick_ = cc_part_faces(M, best);
            ccam_pick_f_ = L.c.file;
        }
        int fails = 0;
        for (size_t at = rep.find("FAIL "); at != std::string::npos; at = rep.find("FAIL ", at + 5)) fails++;
        line(strfmt("\n%s: %d FAIL", fails ? "BAD" : "OK", fails));
        write_text(u8path(ccam_probe_) / "ccam_probe.txt", rep);
        ccam_probe_n_ = -1000;
        break;
    }
    }
}

}  // namespace dc
