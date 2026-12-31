// Mod packages (10.10.2026, player: "each mod in its own folder, a manager in the studio: on, off, order, conflicts").
// A package is a folder of mods with mod.json and the layout of mods inside (textures, characters, rooms, sound, other...).
// The game reads them itself (dc_mods.c): the own files of mods first, then the packages that are on, in the order of
// mods\load_order.txt (a line - a folder, "-" in front - off; the ones not listed - on, after them, by name); a file with the
// same path is taken from the later one, the lists (index.txt, names.txt) and the game's program data are merged.
#pragma once
#include <set>

#include "core.h"

namespace dc {

// 26.12.2026 (S198): is this folder right in mods a mod - the game's own rule (dc_mods.c is_pack_dir; the player, 25.12: "he just puts his
// texture into mods, into a folder, into his mod of some kind, and the game picks it up"): one with mod.json, or one made by hand with none,
// when a folder of the game is in it (characters, rooms, textures...). Not by hand: a folder of the game itself, source, modes, the texture
// packs', a name that begins with ".", "-" or "_". Ask it of a folder right in mods only: mods itself looks the same
bool pack_folder(const fs::path& dir);
bool pack_name(const fs::path& dir);   // only its name: could it be one made by hand

struct ModPack {
    std::string dir;                      // folder under mods (UTF-8)
    std::string name, author, version, description;
    bool by_hand = false;                 // (S198) no mod.json: a folder put in by hand (the studio writes one with its first name)
    bool on = true;
    int files = 0;                        // files it carries (mod.json, preview.png, readme.txt not counted)
    std::vector<std::string> wins;        // its files that a layer before it has too (it wins)
    std::vector<std::string> loses;       // its files that a later layer takes over
    bool merged = false;                  // 08.11.2026: mods\_merged, made by Merge (pack_merge.h): kept last, not a layer of the others
    bool mode = false;                    // 13.12.2026 (S124): a game mode (a "mode" block in its mod.json): a layer only in its mode
    std::string mode_title;               // (S124) its line in the game's menu
    std::string made_on, made_on_name;    // 16.12.2026 (S158): the disc its game files were built on (mod.json "made_on")
};

struct PackSet {
    fs::path mods;
    int own_files = 0;                    // files of mods outside the packages (names.txt, load_order.txt not counted)
    std::vector<ModPack> packs;           // in the game's order
    bool scan(const fs::path& mods_dir);  // false: no mods folder
    bool save_order(std::string& err) const;
    int find(const std::string& dir) const;
};

// 02.11.2026 (b2 fixes, finding 5): the packages' folders in the game's order, each on or off (load_order.txt as dc_mods.c reads
// it) - PackSet::scan and the mods views (mods_scan.cpp) both take it
std::vector<std::pair<std::string, bool>> pack_order(const fs::path& mods);
// 08.11.2026 (review item 24): the package the merge of rooms makes (pack_merge.h) - its folder; pack_order puts it last
extern const char* const kMergedPack;
bool is_merged_pack(const std::string& dir);
std::string pack_dir_name(const fs::path& mods, const std::string& name);   // a free folder name for a mod name
bool pack_create(const fs::path& mods, const std::string& name, std::string& dir_out, std::string& err);
bool pack_save_info(const fs::path& mods, const ModPack& p, std::string& err);   // mod.json (S124: its other fields kept)

// 13.12.2026 (S124, game modes - WORKS\WORK_2026-12-13_MODES\MODES_SPEC.md; the player: "so that through the studio I could use
// all of the studio's functions to make a new mode"): a mode is a folder laid out as a package whose mod.json has a "mode" block.
// His modes: DevMod\modes\<id>\ beside his mods (the installer puts them into data\modes); the players': packages of mods with the
// block. A mode is never a layer of the game outside itself; in it the game reads its own mod, the packages the mode uses and the
// mode over them (MODES_SPEC 0.5)
struct ModeInfo {
    std::string id, title, about, base = "normal", start, settings;
    int order = 0;
    std::vector<std::string> uses;        // the packages it uses: their names (mod.json "name"), under it
    std::vector<std::string> disc;        // the versions of the disc it is for (mod\versions ids); none - any
    bool player_cheats = true;            // the player's cheats over its settings (false: only its settings, CHEATS locked)
};
bool mode_read(const fs::path& dir, ModeInfo& m);        // false: no mod.json in dir or no "mode" block in it
bool mode_write(const fs::path& dir, const ModeInfo& m, std::string& err);   // the block into mod.json, its other fields kept
bool mode_id_ok(const std::string& id);                  // [a-z0-9_], 1-24
bool mode_title_ok(const std::string& title);            // 1-16 of A-Z a-z 0-9 space - ! ? .
std::string mode_id_of(const std::string& title);        // an id made of a title (may be taken already)
// the layers of the game in its order (dc_mods.c): mods' own files, then the packages that are on (load_order.txt; a game mode's
// package never). With a mode view set for this mods folder (mode_view_set): the layers the game reads in that mode - his studio:
// the same (his mod), a public one: mods' own files; then the packages the mode uses and the mode on top. (path, label)
std::vector<std::pair<fs::path, std::string>> mods_layers(const fs::path& root);
struct ModeView {
    fs::path mods;                        // the mods folder it is for
    fs::path dir;                         // the mode's folder (the top layer)
    std::string label;                    // the top layer's label ("mode: <title>")
    std::vector<std::pair<fs::path, std::string>> uses;   // the packages it uses, in its order (path, label)
    bool packs = true;                    // mods' packages that are on stay under it (his studio: his mod); false: only mods' own files
};
void mode_view_set(const ModeView& v);
void mode_view_clear();
// 07.12.2026 (S108, the player: "a person downloads the studio, opens it, just drops the HD pack, his folder of textures, on the
// studio's window, and that's all ... they show in his installed game and lie in the folder Texture Packs"): the package the HD
// texture packs go into (a folder or an archive dropped on the window, Import HD pack..., the CLI's texpacks) - mods\Texture Packs
// 08.12.2026 (S111, the player: "rename texture packs - it is unclear here, something like third-party texture packs"; mods has
// textures too, the studio's own): mods\Third-Party Texture Packs (dcme_texpacks.h DCME_TEXPACKS_DIR); kTexPacksOld - its name
// till S110
extern const char* const kTexPacks;
extern const char* const kTexPacksOld;
// the folder of kTexPacksOld moved to kTexPacks once (texpacks_run and the studio's HD import call it first): renamed whole (its
// .packs and skip.txt with it: the packs taken are not imported again), then its line of load_order.txt renamed in its place (on
// or off as it was) and the name in its mod.json; a program that stopped between gets them put right the next time. A folder of
// kTexPacks with no file in it (made by hand over the old one) is taken away first, as if not there. 0 - nothing to move, 1 -
// moved, 2 - both folders there (nothing merged; kTexPacks is the one used), -1 - the old one could not be renamed (a program has
// it open: nothing changed, tried again next time). msg - the line for 1, 2 and -1 (English)
int tex_packs_move_old(const fs::path& mods, std::string& msg);
// made when missing (a folder of that name without mod.json gets one), on; a new one first in the order (a package of one's own
// wins over it; the own files of mods are under every package - the import keeps their pictures). was: 0 - it was on, 1 - it
// was off (on now), 2 - made now. False: err says why
bool tex_packs_ready(const fs::path& mods, int& was, std::string& err);
// the import wrote nothing: back as before tex_packs_ready - made (2): away again (a folder that was there keeps its files, only
// the mod.json goes); turned on (1): off again. cancelled (the import stopped by Cancel - what it wrote is not counted): made -
// it stays a package when anything is in it
void tex_packs_undo(const fs::path& mods, int was, bool cancelled = false);

}  // namespace dc
