// 07.12.2026 (S109): the pictures of mods for the game - out of convert.cpp: textures PNG -> textures\index.txt (the game shows
// a picture of any size instead of its texture), the 2D screens into their files or screens\index.txt. Apart from convert.cpp so
// that the texture pack import (texpacks.h) builds without the rest of it
#pragma once
#include <atomic>
#include <map>

#include "convert_report.h"
#include "export_log.h"
#include "library.h"

namespace dc {

// 31.10.2026: textures for the mod check (modcheck.cpp) as Convert all takes them
bool texture_owner_file(const DiscFile& f);   // a file whose models carry textures (rooms, doors, characters, items)
// the game file one of whose texture windows a picture of a folder of mods is (characters\regina, rooms\ST100, textures\ST100...): the
// model's first file; (S192) another look of the model - the file it is in (Library::later_look)
const DiscFile* texture_owner(Disc& d, const Library& lib, const std::string& cat, const std::string& folder, const std::string& name);
// (S192) the folder of mods where a PNG of this window of the file f is taken under the window's own name: dir, its model's
// (characters/regina), when the name means these pixels there, else textures/<FILE>
std::string texture_home(const Library& lib, const std::string& dir, const DiscFile* f, const TexCrop& c);
// the PNG is the game's picture (size and pixels; where both are transparent, only that): not edited
bool png_same_pixels(const fs::path& p, int w, int h, const std::vector<uint32_t>& rgba);
// 21.11.2026 (the section Interface, iface_map.cpp): the content key of a texture window, as the game's (trep_key_vram)
uint64_t texture_window_key(const Vram& v, uint16_t tpage, int cx, int cy, int u0, int v0, int u1, int v1);
bool png_same_as_crop(const fs::path& p, const TexCrop& c);
// Convert all's pictures: the textures of the folders of mods (textures, characters, weapons, items, doors, rooms) into
// textures\index.txt; one 2D screen (pd - mods\screens\<FILE>, out - its file in mods); the list of the screens bigger than
// 320x240 (mods\screens\index.txt)
void convert_textures(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep, ExportLog* log);
bool convert_screen(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep);
void write_screen_index(const fs::path& mods, ConvertReport& rep);
// a package of pictures only (Texture Packs: what hd_import writes) built as Convert all builds its pictures - the screens, the
// textures, the map screen's pictures, screens\index.txt; rooms, models, motions and their lists are not looked at (Convert all
// builds them)
void convert_tex_pack(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep);

// 15.12.2026 (S146, the audit 15.12 O2; the player: "yes, do B2" - "it won't slow the studio down? the user won't wait each time
// something is updated"): textures\index.txt kept by the studio itself, in the background (ui.cpp tix_tick: after Replace and
// Revert of a texture or an Interface picture, when the window takes the focus again) - the text convert_textures and
// convert_ui_textures write, to the byte, made again from what changed only. What it keeps between runs:
struct TexIndexCache {
    std::string image;                    // the image all of it is of (another one: nothing kept)
    size_t nfiles = 0;
    fs::path root;                        // the mods folder its pictures are of
    struct Place { std::string hash, line; };   // a window of the game: its pixels' hash, its line without the picture
    std::map<const DiscFile*, std::vector<Place>> places;   // each file with models (texture_owner_file), read once
    // a picture by its path, looked at again when its size or time is another. state: 1 changed (hash - its window's), 2 the
    // game's own pixels, 3 no such window in its folder's file, 4 not a PNG
    struct Pic { uintmax_t size = 0; int64_t time = 0; int state = 0; std::string hash; };
    std::map<std::string, Pic> pics;
    std::string ui_sig, ui_lines;         // the Interface's pictures (textures\ui\map): their files (names, sizes, times), their lines
    int ui_n = 0;
};
// 25.12.2026 (S191): lines of the list that are not pictures' - the changed face contours of the folder (faces.h), after them; time - the
// newest of their files
struct TexIndexTail { std::string lines; int n = 0; int64_t time = 0; };
// more lines at the end of textures\index.txt (none there yet - a new one)
bool tex_index_append(const fs::path& mods, const std::string& lines, ConvertReport& rep);
// 1 written or removed, 0 as it was, -1 stopped (said empty) or not written (said why). Written when its text is another, or
// when a picture it lists changed since (a running game with live mods reads the pictures again when the index changes: a
// picture under characters\ or rooms\ alone does not tell it). said - one line for the status bar
int tex_index_update(Disc& d, const Library& lib, const fs::path& mods, TexIndexCache& tc, std::string& said,
                     const std::atomic<bool>* stop = nullptr, const TexIndexTail& tail = {});

}  // namespace dc
