// camcoll.h - the camera collision of a room (08.11.2026, S22f; player: "in the editing of the rooms and the geometry - tools to
// edit the collision, my added collision, in these rooms; or its automatic making and its editing"). The shapes the camera
// behind Regina stops at: one OBJ file per room the player made (exported_rooms/collision/STxxx.obj in the game's pack; a mod's
// mods/collision/<the same name> over it). Read as the game reads it (memory.c cammesh_load): "v x y z" - the game's own
// millimetres, Y down (0 the floor, up negative), the same as the Studio's view; "f" - any polygon of the vertices before it (the
// first number of each corner, a negative one counts back, up to 64 corners), cut into triangles round its first corner; "g
// name" - a part: a name with groups of the room's model ("__" + 6 hex digits 100000..1FFFFF, up to 8) is on only while the game
// shows one of them, a name without - always. The rest of the file (normals, uvs, materials) the game does not read, nor this.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dc {

struct CamMesh {
    std::vector<float> v;              // x y z of each vertex
    std::vector<int> fv;               // the faces' corners (vertex numbers from 0), face after face
    std::vector<int> fs;               // where each face's corners start in fv
    std::vector<int> fp;               // each face's part
    std::vector<std::string> parts;    // each part's name as in the file ("" - the faces before any g)
    int nverts() const { return (int)(v.size() / 3); }
    int nfaces() const { return (int)fs.size(); }
    int ncorn(int f) const { return (f + 1 < nfaces() ? fs[f + 1] : (int)fv.size()) - fs[f]; }
    const int* corn(int f) const { return fv.data() + fs[f]; }
    const float* vert(int i) const { return v.data() + (size_t)i * 3; }
    bool empty() const { return fs.empty(); }
    bool operator==(const CamMesh& o) const { return v == o.v && fv == o.fv && fs == o.fs && fp == o.fp && parts == o.parts; }
    bool operator!=(const CamMesh& o) const { return !(*this == o); }
};

constexpr int kCamTris = 20000;        // the game's limit of triangles (CAMMESH_MAX), the rest it drops
constexpr int kCamTagParts = 31;       // the game's limit of parts with groups (CAMTAG_MAX)

// the file as the game reads it; note - what the game drops of it ("" - nothing). The same name of g twice - one part
void cc_read(const std::string& text, CamMesh& m, std::string* note = nullptr);
// the file the Studio writes: the vertices, then each part (g) with its faces; the numbers as the game reads them back
std::string cc_write(const CamMesh& m, const std::string& room);
int cc_tris(const CamMesh& m);                                  // the triangles the game makes of it
// a part's groups of the room's model (the RAM address & 0x1FFFFF, as the game takes them), in the order of the name; none -
// the part is always on
std::vector<uint32_t> cc_tags(const std::string& name);
std::string cc_base(const std::string& name);                   // the name without its groups ("hall__10CA04" -> "hall")
std::string cc_named(const std::string& base, const std::vector<uint32_t>& tags);   // the name of a part of these groups
std::string cc_title(const CamMesh& m, int part);               // as the lists show it ("default", "Part 3" for "")

// edits (the vertices of a face stay shared with the faces round it)
int cc_add_part(CamMesh& m, const std::string& name);           // a new part (its name made unique), its number
int cc_add_vert(CamMesh& m, float x, float y, float z);
int cc_add_face(CamMesh& m, int part, const std::vector<int>& corners);
// a box from mn to mx (6 faces of 4 corners, 8 vertices of its own) - the faces' numbers
std::vector<int> cc_add_box(CamMesh& m, int part, const float mn[3], const float mx[3]);
// an upright wall of w mm round the point at (its foot), h mm up, turned by yaw (radians, 0: along X) - its face
int cc_add_wall(CamMesh& m, int part, const float at[3], float w, float h, float yaw);
void cc_del_faces(CamMesh& m, const std::vector<int>& faces);   // and the vertices no face uses any more, the parts left empty
void cc_compact(CamMesh& m);                                    // the vertices no face uses, the empty parts - out
// copies of the faces (with vertices of their own) moved by d, into the part `into` (-1: a new part named after the first's);
// the copies' numbers
std::vector<int> cc_dup_faces(CamMesh& m, const std::vector<int>& faces, const float d[3], int into = -1);
std::vector<int> cc_part_faces(const CamMesh& m, int part);
std::vector<int> cc_face_verts(const CamMesh& m, const std::vector<int>& faces);   // each vertex once, in order
// 21.11.2026 (S89b): the faces of f0's piece (sorted): of its part, sharing a vertex with it, and theirs; then the open ones (a
// side only one face of the part has) joined where just two open sides lie at one place (within tol mm): a box with vertices of
// its own on each face (imported) or with a face moved alone and back is one piece again, a closed box touching another stays apart
std::vector<int> cc_piece(const CamMesh& m, int f0, float tol = 0.5f);
bool cc_bounds(const CamMesh& m, const std::vector<int>& verts, float mn[3], float mx[3]);
void cc_move(CamMesh& m, const std::vector<int>& verts, const float d[3]);
// the faces the ray o + t d (t > 0) meets, the nearest first: (t, face)
std::vector<std::pair<double, int>> cc_ray(const CamMesh& m, const float o[3], const float d[3]);
// 21.11.2026 (S89, the player: "to move the edges of the cubes ... out of a square drag a triangle"): the faces of the part (-1:
// any) with a side from a to b (either way, within tol mm)
std::vector<int> cc_edge_faces(const CamMesh& m, int part, const float a[3], const float b[3], float tol = 0.5f);
// the corners of these faces at one place (within tol mm) made one vertex: what moves one of them moves them all
void cc_weld(CamMesh& m, const std::vector<int>& faces, float tol = 0.5f);
// these faces made sound after their corners moved: a corner at the place of the one before it out, a face left with fewer than
// 3 corners or no area out, one bent off its plane by more than 1 mm cut into triangles round its first corner (as the game cuts
// it); then the vertices no face uses and the parts left empty out. Their faces' numbers now (sorted)
std::vector<int> cc_tidy(CamMesh& m, const std::vector<int>& faces);

// 21.11.2026 (S82): the camera collision of simple shapes (the player: "all the polygons the room has ... repeat exactly, but in far
// simpler geometry: cubes, boxes and shapes like octagons"). A shape: an upright box, or one with its four upright edges cut off
// (an octagon from above), turned round Y; the shell - the room's main walls, floor and ceiling as one box seen from inside
struct CaShape {
    int kind = 1;                      // 0 the shell (its faces inward), 1 a box, 2 a box with its corners cut
    float yaw = 0;                     // its turn round Y (radians): its a axis (cos, sin) in x z, its b axis (-sin, cos)
    float a0 = 0, a1 = 0, b0 = 0, b1 = 0;
    float y0 = 0, y1 = 0;              // its top (the smaller y: Y down) and its foot
    float cut[4][2] = {};              // each corner's cut, along a and along b: the corners a0 b0, a1 b0, a1 b1, a0 b1
};
struct CaReport {
    float yaw = 0, voxel = 0, floor = 0, ceiling = 0;   // the room's turn (radians), the voxel (mm), the floor's and ceiling's y
    int things = 0, octagons = 0, wall_boxes = 0;       // standing free (of them octagons), the boxes at the walls
    int joined = 0;                                     // pairs of boxes at the walls made one
};
// the shapes of a room's faces (tris: 9 numbers a triangle, the game's millimetres, Y down): the shell first, then a box or an
// octagon for each thing standing free, then the boxes of what stands at the walls or hangs from the ceiling. false - err: why
bool ca_make(const std::vector<float>& tris, std::vector<CaShape>& out, CaReport* rep = nullptr, std::string* err = nullptr);
// one box or octagon round the points (3 numbers each) seen from above (square to yaw when within 3 degrees of it), from the
// highest of them to the lowest; at least 10 cm each way
bool ca_fit(const std::vector<float>& pts, float yaw, CaShape& out);
// the shape's faces into the part (corners of its own): the faces' numbers
std::vector<int> ca_add(CamMesh& m, int part, const CaShape& s);

// 08.11.2026 (S22g): the names the game tries for a room's file, in its order (memory.c cammesh_load): room_NNN.obj (NNN the
// room's number in the room library's manifest.txt, "room_13.dcroom ST10D ..."), STxxx_C.obj, STxxx.obj. A room the manifest
// does not name: none (the game reads no camera collision for it)
std::vector<std::string> cc_names(const std::string& manifest, const std::string& room);
// the files of the game's pack (the resource DCME_DATA of its exe, read as dc_pak.c reads it) whose names (lower case, '/')
// start with one of prefixes: name -> its bytes. false - no pack there (err: why)
bool cc_pack_files(const std::wstring& exe, const std::vector<std::string>& prefixes, std::map<std::string, std::string>& out,
                   std::string* err = nullptr);

}  // namespace dc
