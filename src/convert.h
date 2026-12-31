// «Сконвертировать всё»: папка mods (как её выгружает приложение) → то, что берёт игра.
//   Модели (mods\characters\<имя>, weapons\, items\, doors\, тела комнат rooms\<ИМЯ>\<ИМЯ>.gltf): изменённый меш — строкой
//   в mods\<папка>\index.txt (ключ по содержимому: игра подменяет модель везде, где она есть, dc_meshrep.cpp); анимации
//   <набор>_<NN> glTF персонажа — в движения набора во ВСЕХ файлах, где он лежит (родные файлы mods\<папка>\<ИМЯ>.DAT).
//   Комнаты — коллизия, камеры, шаги, тексты, скрипт, расстановка; экраны 320x240 — картинка; предметы — картинки ITEM;
//   программа и оверлеи этапов — таблицы. Списком для игры: текстуры PNG любого размера (mods\textures\index.txt; картинки
//   лежат рядом с моделями), экраны PNG крупнее 320x240 (mods\screens\index.txt). Звуки WAV и ролики MP4 игра берёт сама.
#pragma once
#include <memory>

#include "convert_out.h"      // 07.12.2026 (S109): ConvertReport, the marks of a build
#include "convert_tex.h"      // 07.12.2026 (S109): textures and screens
#include "export.h"
#include "gltf_read.h"
#include "placement.h"

namespace dc {

// 05.12.2026 (S104, review): the copies of placed pieces as a room block has them (blk - its bytes, base - its address; the block of
// the room's DAT the game reads): a copy at its place stays (its header - the pointers to its records and their counts - and the sig
// of its records, as bk_check reads them); else its place is the first one in the block with a copy of its counts and sig (none of
// another copy's); none - a copy the build put into the room's block is not there (in_room false, unbuilt), one in the memory for
// mods stays so. The count of copies found at another place
int copies_in_block(const Bytes& blk, uint32_t base, std::map<std::string, PieceCopyPut>& put);

// анимация из glTF персонажа — в одно место движения каталога (набор и номер в файле игры)
struct MotionJob {
    std::shared_ptr<GDoc> doc;
    std::string doc_name;                // путь от mods (для отчёта)
    std::shared_ptr<ActorPart> actor;    // модель каталога (имена костей)
    const GAnim* anim = nullptr;         // анимация в doc
    int set_index = -1;                  // набор в FileContent::motion_sets этого файла
    int motion = -1;                     // движение в наборе
};
using MotionJobs = std::map<const DiscFile*, std::vector<MotionJob>>;

// lib — готовый каталог (приложение); nullptr — построить (~2 с)
void convert_all(Disc& d, const fs::path& mods_root, ConvertReport& rep, ExportLog* log = nullptr, const Library* lib = nullptr);
// 13.12.2026 (S124): a game mode the studio works in - its folder (top) and the layers under it (the top one first): a room's file the
// mode's folder of the room has not got is read from theirs (top empty - none)
void convert_under_set(const fs::path& top, const std::vector<fs::path>& under);
// одна комната: patch_dir = mods\rooms\ST100 (пусто — только движения), out = mods\rooms\ST100.DAT
// edits (S158): a package's build (Convert all, the merged rooms) - the room's edit as "what to change" beside it (convert_out.h)
bool convert_room(Disc& d, const DiscFile& f, const fs::path& patch_dir, const fs::path& out, ConvertReport& rep,
                  const std::vector<MotionJob>* jobs = nullptr, PlacementCtx* pctx = nullptr, bool edits = false);

// 01.11.2026 (4.2.12): one record of cameras.json as the build writes it (68 bytes: raw, then the named fields over it)
Bytes camera_rec_from_json(const json& x);
// 01.11.2026 (4.2.13): collision.json's rows over c (the room's collision; false - err), one zone of footsteps.json (orig: the
// game's record of that number, nullptr - none) - as the build reads them
bool collision_from_json(const json& j, Collision& c, std::string& err);
Bytes footstep_rec_from_json(const json& x, const uint8_t* orig);
// 01.11.2026 (STUDIO_REVIEW_1101 4.2.14): the pictures of an enemy kind of another room (its model m) placed in this room's
// video memory as the build places them (kind_pics_here: pages and palettes where no upload of the room or CORE goes, its own
// place first) and written into tv - the Studio's view draws the kind as the game draws it. sv - the video memory of the
// kind's room, tv - of this room (both with CORE's); known - what this room and CORE upload; taken - that and the places of the
// kinds before (the build's order). ok - all have places; page / clut - what moved where (the rest stays as it is)
struct KindPicsAt { bool ok = false; std::map<uint16_t, uint16_t> page, clut; std::string where; };
KindPicsAt kind_pics_view(const Model& m, const Vram& sv, Vram& tv, const std::vector<uint8_t>& known, std::vector<uint8_t>& taken);
// 08.11.2026 (review item 24, pack_merge.h): the animations a mods root carries (characters\<name>, rooms\<ROOM>\scene) as
// Convert all puts them into the game's files - only read, nothing written; and whether the studio built a file of mods from
// the disc (its mark: the same sha1, base "disc")
MotionJobs catalog_motion_jobs(Disc& d, const Library& lib, const fs::path& root, ConvertReport& rep);
bool built_from_disc(const fs::path& out);

}  // namespace dc
