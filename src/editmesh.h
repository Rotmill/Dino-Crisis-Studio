// editmesh.h - a mod's edits of a room's bake: mods\<package>\rooms\STxxx\edit_mesh.json (10.12.2026, S118).
// The player (10.12): his changes of the static rooms, the light and the rest made in the studio are the game as installed - the
// default, the original state; a modder changes his rooms further, and that goes into mods, into the room's folder when he edits a
// room; there are two levels only: his mod and the mods over it. So the room as the game has it - his bake (RoomBake\display in the
// dev, roombake/display in the release's program) - is the base, and a mod's file holds only what its maker changed against it.
// The game and the studio lay it over the base by one rule (the main session builds the game's side by this text):
//   the sections and their records' keys
//     groups, layers (objects)                     - the record's name: gp
//     pieces                                       - gp
//     marks, smooth, poly_layers                   - the polygon: gp, t, i (a mark of a whole group, with no t and i: gp alone)
//     two_sided_tex, one_sided_tex                 - tpage, clut
//     orig_cut                                     - off, shot
//     scenes                                       - id
//     any other (all_scenes, calc_decisions, ...)  - the section whole
//   hex keys (gp, tpage, clut, off) by their value: case and leading zeros do not matter
//   a record of the mod replaces every record of the base with its key (marks: every mark of that polygon); a key in "removed"
//   takes them out; the rest stays the base's: its records in their order, the mod's after them. A whole section of the mod
//   replaces the base's; "removed": {"<section>": true} takes it out. The top keys are the base's (version, room, base, made_by,
//   made); a mod has no rules, rules_set, from_data, from_export, export_fnv. A room with no bake: the base {"version": 1,
//   "room": "30A", "base": "room"}. Packages in the game's order (mods' own files, then the packages that are on): each over the
//   room as the ones before it left it - a later one's record of a key wins.
//   The file: {"format": "dcme-edit-mesh-1", "room": "30A", "made_by": "DinoCrisisME Studio", "made": "...", "base_made": the base's
//   made, <the changed sections: only the changed keys' records, as a bake has them>, "removed": {"marks": [{"gp", "t", "i"}],
//   "pieces": [{"gp"}], "groups": [{"gp"}], "two_sided_tex": [{"tpage", "clut"}], "orig_cut": [{"off", "shot"}],
//   "scenes": [{"id"}], "all_scenes": true, ...}}
// The studio writes only what its maker changed (em_own, 10.12.2026): it bakes the room of his Save and the base with no change of
// his the same way (its rules and decisions of now); a key both bake alike stays the base's (the studio's own way of baking it over
// an older bake of the base is no change of his) - in a group whose geometry is not the base's (another sig in "groups", a group only
// one of them has there) every change is his. So a Save with no change writes nothing
#pragma once
#include <string>

#include "core.h"
#include "json_inc.h"

namespace dc {

extern const char* const kEditMeshFormat;   // "dcme-edit-mesh-1"
extern const char* const kEditMeshFile;     // "edit_mesh.json"

// the room's bake with a mod's edits laid over it (mod not an object: the base as it is)
json em_apply(const json& base, const json& mod);
// the edits that make full of base: only its changed keys (made - the file's "made"); em_empty - nothing changed
json em_diff(const json& full, const json& base, const std::string& room, const std::string& made);
// of edits = em_diff(full, base) the ones its maker made: again - the studio's own bake of the base with no change of his (the same
// room, rules and decisions): a key whose records full and again have the same, or one taken out that again has not either, is left
// out (the base's stays), unless its group's geometry is not the base's (its sig in full's "groups" not the base's, or the group in
// only one of them; a group in neither is the base's)
json em_own(const json& edits, const json& full, const json& again, const json& base);
// two files of edits as one, b over a: em_apply(em_apply(x, a), b) == em_apply(x, em_compose(a, b))
json em_compose(const json& a, const json& b);
bool em_empty(const json& mod);                 // no section, nothing removed
json em_canon(const json& v);                   // every list sorted by its records' text: two that differ only in order are one
json em_base_none(const std::string& room);     // a room with no bake
std::string em_summary(const json& mod);        // "marks 3, two_sided_tex 1; removed: marks 1"; "" - empty
bool em_read(const fs::path& f, json& mod, std::string* err = nullptr);   // a file of edits (its format checked)
bool em_write(const fs::path& f, const json& mod, std::string& err);       // .tmp, then a rename (indent 1, LF)

}  // namespace dc
