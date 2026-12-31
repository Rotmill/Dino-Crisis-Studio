// 07.12.2026 (S109): the studio's own output in mods - out of convert.cpp: a block into its container, the mark of what a build
// wrote (mods\<folder>\.dcme\<NAME>.json), the player's own file under it (.base), the base of the next build. Apart from
// convert.cpp so that the texture pack import (texpacks.h) builds without the rest of it
#pragma once
#include "convert_report.h"
#include "json_inc.h"

namespace dc {

uint32_t align2k(uint32_t v);   // up to whole sectors (2048 bytes)
// пересборка контейнера с новым блоком (plain - распакованный вид); каждый блок - в прежнем числе секторов (иначе загрузчик
// игры блок не принимает), файл - того же размера, что на диске
// grow_last (06.10.2026): the block is the file's last one and may outgrow its sectors - the file grows past its place on
// the disc (Dino Crisis ME reads such a room from mods by virtual sectors, dc_mods.c)
bool rebuild_container(const Bytes& orig, const std::vector<DatEntry>& ents, int entry, const Bytes& plain,
                       uint32_t limit, Bytes& out, std::string& err, bool grow_last = false);
bool load_json(const fs::path& p, json& j, std::string& err);
std::string rel_to(const fs::path& p, const fs::path& base);   // the path from base with "/" (as the lists index.txt write it)
fs::path built_marker(const fs::path& out);                    // the mark of a build's output: mods\<folder>\.dcme\<NAME>.json
bool marker_ours(const fs::path& out, const fs::path& old_marker);   // out is the studio's own output (the mark's sha1)
void write_marker(const fs::path& out, const json& mk, const fs::path& old_marker);
fs::path player_base(const fs::path& out);                     // the player's own file under ours: mods\<folder>\.dcme\<NAME>.base
void drop_output(const fs::path& out, const fs::path& old_marker);
void drop_unchanged(const fs::path& out, const fs::path& old_marker, bool base_mods);
bool keep_player_file(const DiscFile& f, const fs::path& out, const fs::path& old_marker, ConvertReport& rep);
bool load_base(Disc& d, const DiscFile& f, const fs::path& out, const fs::path& old_marker, Bytes& orig, bool& base_mods,
               ConvertReport& rep);

// 16.12.2026 (S158, versions stage 2 - the player: "Teach the studio to work with other versions of the game, so that mods are
// universal for any version"): the disc a build was made on goes into its mark ("disc": Disc::version_id); a room built into a
// package gets its edit as "what to change" beside it - the installer's dc-room-edits-2 for one room (make_room_edits.py,
// room_edits.py), with "back" (the base block as pieces of the new one) and "made_on"
void mark_disc(json& mk, const Disc& d);
fs::path built_edits(const fs::path& out);                     // the room's edit: mods\<folder>\.dcme\<NAME>.edits.json
struct RoomEdits {
    std::string room;                     // "ST10D"
    std::string disc, disc_name;          // the disc the build was made on (Disc::version_id, version_name)
    std::string base;                     // what the build went over: "disc", "mods file", "mods file under the mode"
    std::string key;                      // the room's pack_key (convert.cpp): the edit there is fresh while it is the same
    const Bytes* base_file = nullptr;     // the file the build went over
    const Bytes* base_block = nullptr;    // its room block, unpacked
    const Bytes* block = nullptr;         // the room block built
    std::string out_file_sha1;            // the room file built
    std::vector<int> other_blocks;        // other blocks of the file the build changed (motions): their numbers
    int ours = 0;                         // the studio's own blocks after them (models and pictures of other rooms' enemies)
};
bool room_edits_fresh(const fs::path& out, const std::string& key, const std::string& disc);   // there for this build and disc
bool room_edits_write(const fs::path& out, const RoomEdits& e, std::string& err);

}  // namespace dc
