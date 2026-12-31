// My mod (09.11.2026, S24; D9 "the My mod panel - yes"; the critic of 08.11: "the package and the list of what the mod changes
// (rooms, tables, texts, files), Show and Revert at each row, Save, Test in game, Build .zip... next to it; now only the * in the
// tree and the steps in History show it"). What the folder of a mod (mods itself or a package) changes in the game, row by
// row, by the places the game takes things from (the rules - mymod.cpp). A look reads the folder only (the disc's list of files
// and the catalog are in memory); which pictures are the game's own and which files are copies of the disc's is what
// mod_check says (modcheck.h), checked again only when those files change. The window - ui_mymod.cpp.
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <set>

#include "core.h"

namespace dc {

class Library;

enum MmGroup { MMG_ROOMS, MMG_MODELS, MMG_TEXTURES, MMG_PICTURES, MMG_SOUNDS, MMG_MOVIES, MMG_TABLES, MMG_FILES, MMG_COUNT };
const char* mm_group_name(int g);

enum MmKind {
    MMK_PART,         // a room's part: a - 0 texts, 1 actors, 2 items, 3 script, 4 cameras, 5 collision, 6 footsteps, 11 lights, 12 polygon textures,
                      // 13 a public studio's edits of the room in Edit Mesh (rooms\<ROOM>\edit_mesh.json, S118)
    MMK_OLD,          // a room's file of old builds: a - 8 doors.json, 9 zones.json, 10 script.json
    MMK_CCOLL,        // a room's camera collision (collision\<name>.obj)
    MMK_ROOM_MODEL,   // a room's model (rooms\<ROOM>\<ROOM>.gltf ...): dir, id
    MMK_SCENE,        // a room's scene motions (rooms\<ROOM>\scene\*.gltf)
    MMK_MODEL,        // a model of the catalog (characters\<id>, weapons\, items\, doors\, rooms\<id>): f, a - its place, b - 0 a
                      // model (K_MODEL), 1 a mesh (K_MESH); dir, id
    MMK_TEX,          // a texture: f - the owner's file, a - its part (-1: look in every part), id - the picture's file name
    MMK_PIC,          // a screen or item picture: id - its name (image, image_2, item_012)
    MMK_SAMPLE,       // a, b - the bank and the sample
    MMK_SONG,         // a - the song
    MMK_XA,           // a - the channel
    MMK_MOVIE,
    MMK_TABLE,        // id - the table's key (items, door_scenes, codes, roster:STn)
    MMK_EXE_TEXTS,    // the program's texts (other\SLUS_009\texts.json)
    MMK_FILE,         // a file of the game replaced as it is
    MMK_BASE,         // your own file of the game the build goes over (<cat>\.dcme\<NAME>.base)
    MMK_UI,           // 15.12.2026 (S140): a picture of the studio's Interface (textures\ui\map\<id>.png): id - its element
    MMK_UI_COLORS,    // 22.12.2026 (S187d): the colors of the map screen (textures\ui\map\colors.txt)
    MMK_FACE,         // 25.12.2026 (S191): the contours of an animated face (characters\<id>\face_<id>.json, faces.h): f, a - the model, id - the face, b - a costume
};

struct MmRow {
    int group = 0;
    std::vector<std::string> path;   // the lines it is under in its group: a room (and its Textures), a texture's owner, a file
    std::string label, hint;         // its name; dim after it
    int kind = 0;
    const DiscFile* f = nullptr;     // the game's file it changes
    int a = -1, b = -1;
    std::string id;
    fs::path dir;                    // a model: its folder
    bool build = false;              // the game takes it from the build: its Revert builds the mod
    std::vector<fs::path> files;     // its files in the folder (Revert puts them into the Recycle Bin)
};

struct MmCheck {                     // the game's own pictures and the copies of the disc's files, as mod_check found them
    fs::path root;
    uint64_t key = 0;                // the names, sizes and times of the files it was for (0: a build's, not stamped yet)
    std::set<std::string> game, tex, pic;   // from the folder with '/' (CheckReport game_paths, tex_paths, pic_paths)
};

struct MmLook {
    fs::path root;
    std::vector<MmRow> rows;
    uint64_t key = 0;                // every file's name, size and time: the same - the same rows
    int files = 0;                   // the folder's files looked at
    bool checked = false;            // mod_check ran for this look
    std::string err;
    double ms = 0;
    std::map<std::string, int> under;   // "group|line|line..." -> the rows under that line (the window fills it)
};

struct MmIn {
    fs::path root, source;           // the mod's folder; the export folder (mod_check's fingerprints)
    std::string manifest;            // the room library's manifest (cc_names): the rooms a camera collision file is for
    std::shared_ptr<const MmLook> last;    // its rows stay when no file changed
    std::shared_ptr<const MmCheck> check;  // the last check, or a build's to take (key 0)
};

// the look (on a thread of its own); check - the check it used (new, the build's stamped, or the last one)
std::shared_ptr<MmLook> mm_look(Disc& d, const Library& lib, const MmIn& in, std::shared_ptr<const MmCheck>& check,
                                const std::atomic<bool>* cancel, std::atomic<int>* stage);

}  // namespace dc
