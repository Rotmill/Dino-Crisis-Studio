// 12.11.2026 (S42; the player: "Если нет, то делай. Дорабатывай" - my model instead of Regina's, a room changed in Blender):
// what the game will make of a model file before Replace... puts it in place of the game's model, read by the game's rules
// (dc_meshrep.cpp): a character - its bones by name (spine, arm_r_upper ... for Regina, bone_NN for the others), where the
// weight of joints with other names goes, the rest pose against the game's, the meshes without a skin; a model of parts (a
// room, a mesh of groups) - the nodes group_NN the game takes (the exact name), the meshes outside them, names close to them;
// any model - its size, its longest side and its place against the game's. glTF / GLB as the studio reads them (gltf_read.h),
// FBX / OBJ through ufbx with the game's options (deps\ufbx).
#pragma once
#include <array>

#include "content.h"

namespace dc {

struct ModelRef {                          // the game's model a file goes in place of
    int kind = 0;                          // 0 a character (bones), 1 a still model of one part, 2 a still model of parts
    int groups = 1;                        // kind 2: its parts (the nodes group_00 ... of a file)
    std::vector<int> group_tris;           // kind 2: the game's triangles of each part
    std::vector<std::string> bone_names;   // kind 0: each bone's node name, as Export writes it (motions.h bone_node_name)
    std::vector<int> parent;               // kind 0: each bone's parent (-1 - none)
    std::vector<std::array<float, 3>> rest;   // kind 0: each bone's place at rest (the game's mm, Y down, Z forward)
    int root = 0;                          // kind 0: the bone the game moves unknown weights with
    bool regina = false;                   // kind 0: Regina's 15 named bones (right and left known)
    bool box = false;                      // the game's model has triangles: their box (the game's mm)
    float lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    int tris = 0;                          // the game's triangles
};
void model_ref_actor(const ActorPart& a, ModelRef& r);
void model_ref_mesh(const MeshPart& m, int groups, ModelRef& r);

struct CheckLine {
    std::string text;
    bool warn = false;
};
struct ModelCheck {
    std::vector<CheckLine> lines;          // what the game will make of it, a thing a line
    int warns = 0;                         // the lines that warn
    bool read = false;                     // the file was read (false: the first line says why)
    bool retarget = false;                 // 12.11.2026 (S43): a character with something off - retarget.h can put it on the game's bones
    std::string summary;                   // one line for the status bar
};
// file - .gltf, .glb, .fbx, .obj; false - it cannot be read (the lines say why)
bool model_check(const fs::path& file, const ModelRef& ref, ModelCheck& out);

}  // namespace dc
