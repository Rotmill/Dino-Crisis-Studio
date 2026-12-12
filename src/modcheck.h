// Mod check (31.10.2026, player: "yes" to "one report before Convert all and before handing a mod out: a validator plus a
// search for the disc's own files"). A mod folder (mods or a package), file by file:
//   errors - what the game cannot read: a glTF that does not load, its picture or buffer missing, a PNG, JSON, WAV or MP4
//     that does not open, a list (index.txt) naming a file that is not there;
//   the game's own files - what every player has on the disc: copies of disc files, untouched exports (the fingerprint in
//     <name>.json, the game skips them), textures, screens and item pictures with the game's pixels. A zip of the package
//     goes without them (pack_build_zip skip);
//   junk - files nothing reads (Thumbs.db, desktop.ini, .bak, .tmp, archives, .git);
//   notes - files the game does not read where they lie (the top of the folder, a folder it does not know, a texture window
//     the file does not have, several models in one folder, changed textures Convert all has not listed) and the limits:
//     changed textures against the places the game holds at once (512, Intel 57) and the video memory they take.
#pragma once
#include <atomic>
#include <set>

#include "core.h"

namespace dc {

class Library;

struct CheckItem {
    int level = 0;          // 3 error, 2 the game's own file, 1 junk, 0 note
    std::string group;      // what is the matter (the report groups by it)
    std::string path;       // from the folder, with '\'
    std::string detail;     // about this file (may be empty)
    uint64_t bytes = 0;
};

struct CheckReport {
    fs::path root;
    std::vector<CheckItem> items;
    std::set<std::string> game_paths, junk_paths;   // from the folder with '/'; a folder ends with '/' (zip_write_dir skip)
    int files = 0, errors = 0, game = 0, junk = 0, notes = 0;
    uint64_t bytes = 0, game_bytes = 0, junk_bytes = 0;
    int hd = 0;                 // changed textures (the game replaces them by textures\index.txt)
    uint64_t hd_vram = 0;       // their pixels, RGBA
    int kept = 0;               // the game's textures that stay: changed models next to them use them
    // 09.11.2026 (S24, My mod): the changed textures (tp*.png with other pixels in a window of their file) and the changed
    // screen and item pictures, from the folder with '/'
    std::set<std::string> tex_paths, pic_paths;
    std::vector<std::string> lines(size_t per_group = 12) const;   // the summary, then the items by group
    std::string summary() const;                                    // one line
};

// root - mods or a package folder; source - the export folder (the fingerprint of an untouched copy whose <name>.json was
// not copied along); cancel - stops it
void mod_check(Disc& d, const Library& lib, const fs::path& root, const fs::path& source, CheckReport& rep,
               const std::atomic<bool>* cancel = nullptr);
std::string human_bytes(uint64_t b);

}  // namespace dc
