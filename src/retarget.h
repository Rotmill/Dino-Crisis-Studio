// 12.11.2026 (S43; the player: "Если нет, то делай. Дорабатывай" - my model instead of Regina's): a model with a skeleton of
// its own (glTF, GLB, FBX; the names of Mixamo, Blender, Daz, UE, CC, VRM, 3ds Max Biped) put on the game's bones. Each bone
// of the game takes a joint of the file (the game's own names first, then the usual rig names - Regina only), the joints not
// taken go with the taken one above them; the model is turned to face as the game's, posed as the game's model stands at rest
// (arms down), scaled to the game's height, stood on its ground; the weights go to the game's bones (4 a vertex). Written as
// a glTF laid out as the studio's Export: the game reads it with the model's own proportions (dc_meshrep.cpp).
#pragma once
#include <array>

#include "modelcheck.h"

namespace dc {

struct RtJoint {
    std::string name, key;       // as in the file; as compared (a glTF's name, an FBX's after its last '|' or ':')
    int parent = -1;             // the nearest joint above it (-1: none)
    int depth = 0;
    float p[3] = {0, 0, 0};      // its place at the file's pose (metres, Y up)
};
struct RtInf {                   // a joint (-1: the game's root bone) and its weight
    int j = -1;
    float w = 0.f;
};
struct RtMat {
    std::string name;
    float col[4] = {1, 1, 1, 1};
    int alpha = 0;               // 0 opaque, 1 mask, 2 blend
    float cutoff = 0.5f;
    bool two_sided = false;
    fs::path img_path;           // its picture: a file, or
    Bytes img;                   // the bytes the model holds
};
struct RtPrim {
    int mat = -1;
    std::vector<float> pos, nrm, uv, col;    // the file's pose (metres, Y up) by 3; uv by 2 (glTF's v); colour by 4 (none: empty)
    std::vector<std::array<RtInf, 8>> inf;   // each vertex's joints
    std::vector<uint32_t> idx;
};
struct RtModel {
    std::vector<RtJoint> joints;
    std::vector<RtPrim> prims;
    std::vector<RtMat> mats;
    bool skinned = false;
    size_t verts = 0, tris = 0;
};
// .gltf, .glb - the joints a skin names (no skin: every node); .fbx - the bones of its skins and skeleton (no skin: every node)
bool rt_read(const fs::path& file, RtModel& m, std::string& err);
// each bone of the game: its joint (-1: none) - the game's own names, then (Regina) the usual rig names, the topmost of a kind
std::vector<int> rt_auto(const RtModel& m, const ModelRef& ref);

struct RtResult {
    int bones = 0;               // the game's bones with a joint
    float scale = 1.f;           // scaled by
    float turn = 0.f;            // turned by, degrees
    int rounds = 0;              // of the whole turn and the limbs' (until nothing turns; 65 - it did not settle in 64)
    int pictures = 0, missing = 0;
};
// out - the .gltf (its .bin and pictures next to it)
bool rt_write(const RtModel& m, const ModelRef& ref, const std::vector<int>& map, bool fit, const fs::path& out, RtResult& res,
              std::string& err);

}  // namespace dc
