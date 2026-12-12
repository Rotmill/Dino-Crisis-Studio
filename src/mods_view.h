// 01.11.2026 (STUDIO_REVIEW_1101 item 20, player: "the editor window should show the applied mods: if I replaced a model,
// the editor shows the replaced model; textures too"). The models of mods as the game takes and builds them (dc_meshrep.cpp):
// the file of a model's folder (model_in), read in its own thread into the game's rest pose and coordinates (build_mesh), with
// the build's test that it is changed at all (convert.cpp convert_catalog: meshsig). The views draw them (ui_mods.cpp).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "content.h"
#include "gltf_read.h"

namespace dc {

// a model of mods as the game builds it (dc_meshrep.cpp RMesh): game coordinates (mm, Y down), the glTF's rest pose; 4 bones
// of the game per vertex (255 - the root); per triangle its material (a picture and a colour)
struct MvPic { std::vector<uint8_t> rgba; int w = 0, h = 0; bool repeat = true; };
struct MvMat { int pic = -1; float col[4] = {1, 1, 1, 1}; };
struct MvMesh {
    std::vector<float> pos, nrm, uv, col;   // col RGBA 0..1 per vertex (empty - no COLOR_0)
    std::vector<uint8_t> jb;
    std::vector<float> jw;
    std::vector<uint32_t> idx;              // the game's winding (the glTF's reversed)
    std::vector<int> tmat;
    std::vector<MvMat> mats;
    std::vector<MvPic> pics;
    float jpos[64][3] = {};                 // joints named as bones of the game: their rest places (own proportions)
    uint8_t jhave[64] = {};
    int nverts() const { return (int)(pos.size() / 3); }
    int ntris() const { return (int)(idx.size() / 3); }
};
// actor - vertices to the game's bones by the skin (node names as the export writes them), else node (with its subtree; "" -
// every mesh of the file) standing still. No mesh at all - true with no triangles (the game hides its model)
bool mv_build(const GDoc& d, const fs::path& file, bool actor, const std::string& node, MvMesh& m, std::string& err);

// the model file the game takes from a folder (dc_meshrep.cpp model_in): <id>.gltf (not the untouched export: export_fnv in
// <id>.json), <id>.glb, <id>.fbx, <id>.obj, then any other model of the folder; empty - none
fs::path mv_model_in(const fs::path& dir, const std::string& id);
// every model file of the folder the game would take, in its order (mv_model_in is the first)
std::vector<fs::path> mv_models_in(const fs::path& dir, const std::string& id);
// names, sizes and times of the files of a folder (the model, its .bin and pictures): another value - read it again
uint64_t mv_dir_stamp(const fs::path& dir);

// one model file for one model of the game (a group of it: node)
struct MvEntry {
    fs::path file;
    std::string rel, node;                  // the path shown (the layer's folder name in front), group_NN or ""
    uint64_t stamp = 0;
    bool actor = false;
    // by its name (names.txt): drawn only when it differs from the game's model, as the build decides (meshsig.h); index.txt
    // lines are the build's decision already (cf null)
    const DiscFile* cf = nullptr;
    int cpart = -1, cgroup = -1;            // the model (actors) or mesh (meshes; -1 - the room's body) of cf, its group
    std::atomic<int> state{0};              // 0 waits, 1 replaced (no triangles - the game's model hidden), 2 the same as the
                                            // game's (not drawn), -1 cannot be read (err), 3 FBX / OBJ (the game reads them,
                                            // the Studio does not show them), 4 not in this file (its node: the game's own)
    std::string err;
    MvMesh mesh;
    float ms = 0;                           // reading and building, ms
    // the UI thread's
    std::vector<unsigned> gl;               // mesh.pics in GL
    bool gl_done = false;
    bool ready() const { return state.load() == 1 && gl_done; }
};
using MvEntryP = std::shared_ptr<MvEntry>;

// the reading thread: entries in the order asked, each once
class ModLoader {
public:
    ~ModLoader() { stop(); }
    void push(Disc* d, const MvEntryP& e);
    void stop();
    int waiting() const { return waiting_.load(); }
private:
    void run();
    std::thread th_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<MvEntryP> q_;
    bool quit_ = false;
    Disc* disc_ = nullptr;
    std::atomic<int> waiting_{0};
};

}  // namespace dc
