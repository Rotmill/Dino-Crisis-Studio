// The merge of mod packages by records (08.11.2026, STUDIO_REVIEW_1101 3.7, item 24). The game takes a file of the same path
// from the later layer whole (dc_mods.c): a package that changes the enemies of ST10D and one that changes its texts - one of
// them loses all of its ST10D. Here: the rooms that two or more layers that are on carry (the own files of mods, the packages)
// are built once more from the edits of each (rooms\<ROOM>\*.json, script.txt - by records, the script by lines) and the
// animations of each, in the game's order - into the package mods\_merged (Merged rooms), which the studio keeps last. The same
// record changed by two of them: the later one's is taken and the window says so. The game itself is not changed: it takes
// the merged room from the last layer as any other file.
#pragma once
#include <map>

#include "convert.h"

namespace dc {

struct MergeLayer {
    std::string dir;                  // the package's folder ("" - the own files of mods)
    std::string name;                 // its name (mod.json)
    std::string dat_sha1;             // its rooms\<ROOM>.DAT
    bool edits = false;               // it has rooms\<ROOM>\ with edits
    std::map<std::string, std::vector<std::string>> changed;   // kind (texts, enemies, script...) -> what of it, shown
};

struct MergeRoom {
    std::string stem;
    std::vector<MergeLayer> layers;   // in the game's order, each carries rooms\<ROOM>.DAT
    std::vector<std::string> clashes; // "script @060C: A, B" - the later one's taken
    std::string why_not;              // not merged by records (the later layer's file is taken whole, as the game does): why
    bool fresh = false;               // the merged package has it built from these very layers
};

struct MergePlan {
    std::vector<MergeRoom> rooms;     // every room two or more layers carry
    bool pack = false, pack_on = false;   // mods\_merged is there; it is on
    int mergeable() const { int n = 0; for (auto& r : rooms) n += r.why_not.empty(); return n; }
    int stale() const { int n = 0; for (auto& r : rooms) n += r.why_not.empty() && !r.fresh; return n; }
};

// what two or more layers change in the same rooms and whether it goes together (the disc's rooms read; no file written)
MergePlan merge_plan(Disc& d, const fs::path& mods);
// the merged package made again: every room of the plan that merges, built (a room built already from the same layers stays);
// the rooms that need it no more leave it; no room left - the package stays empty (the studio's sign to merge again when the
// packages change; nothing made when it is not there). lib: the catalog (the layers' animations), nullptr - built here (~2 s).
// False: errors (in rep)
bool merge_build(Disc& d, const fs::path& mods, MergePlan& plan, ConvertReport& rep, const Library* lib = nullptr, ExportLog* log = nullptr);
// the merged package away (only a folder Merge made: mod.json "generated": "merge")
bool merge_drop(const fs::path& mods, std::string& err);
// mods\_merged is there (made by Merge); on: it is on in load_order.txt
bool merge_pack_there(const fs::path& mods, bool* on = nullptr);

}  // namespace dc
