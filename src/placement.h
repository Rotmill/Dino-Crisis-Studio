// Расстановка и параметры: враги, предметы, двери, зоны (скрипт комнаты), зоны звука шагов (hdr[6]), ростер
// динозавров этапа (оверлей /PSX/BIN/STn.BIN), таблицы EXE (сцены дверей, предметы, тексты). Разбор 05.10.2026
// (скретчпад re/placement.md). Все правки — на месте: длины записей не меняются.
#pragma once
#include <set>

#include "content.h"
#include "gltf.h"

namespace dc {

struct ScriptOpAt { int sub = 0; uint32_t pc = 0; int op = 0, size = 0; };
// обход скрипта по потоку управления от входов подпрограмм (тексты внутри скрипта не задеваются)
std::vector<ScriptOpAt> script_walk(const Bytes& blk, uint32_t script_off, uint32_t script_size, const std::vector<uint32_t>& dir);

// JSON комнаты: enemies, items, doors, zones, footsteps; exe — для имён предметов (может быть пустым)
json room_enemies_json(const FileContent& c);
json room_items_json(const FileContent& c);
// 01.11.2026: one item record (op 28 type 4, its 44 bytes from p) as an entry of items.json, without its place in a script
json item_record_json(const uint8_t* p);
json room_doors_json(const FileContent& c);
json room_zones_json(const FileContent& c);
json room_footsteps_json(const FileContent& c);
// правки полей в блоке комнаты (тот же размер) — у записей с "offset"; добавленные ("copy_of") и убранные ("removed": true)
// — room_placement_structure; false — ошибка в err
bool apply_room_placement(const json& j, const char* what, Bytes& blk, const RoomInfo& r, std::string& err);

// что занято во всей игре: флаги «взят» предметов (банк 7) и биты банка 7, которые трогают скрипты; 06.10.2026 - номера
// флагов смерти врагов: команда появления 0x20 не ставит врага, если поднят бит банка 4 с номером из байта +4 записи, ИИ
// поднимает его при смерти (0x8003D824) и держит тем же номером состояние в банке 5 - занятым считается номер любого из двух
std::set<int> used_enemy_flags(Disc& d);
struct PlacementCtx {
    bool ready = false;
    std::set<int> used7;
    int bits7 = 512;
    std::set<int> used45;                   // 06.10.2026: death flags of enemies (banks 4 and 5, one number for both)
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the disc's first plain item of the common box (CORE, group 80180000, in the memory
    // of every room; not hidden, no special pickup, not random) - what a new item from nothing (copy_of -1) is made of
    Bytes core_item;                        // its 44 bytes (empty: none)
    std::string core_item_room;
    uint32_t core_item_off = 0;             // its place in that room's script
    // 01.11.2026 (review UX7): when given - (index in the array, actor slot) of each new enemy record (who holds the slots)
    std::vector<std::pair<int, int>>* new_slots = nullptr;
    // 14.12.2026 (S133): the new enemy records without a slot of their own (room_placement_structure, the enemies): the free
    // actor slots 0..9 they find, how many of them the creature queue takes (actor_queueable) and how many need a slot
    int q_free = 0, q_dino = 0, q_ppl = 0;
    void ensure(Disc& d);
};
struct ScriptAtom;
// враги и предметы: убрать (removed) и добавить копию (copy_of: смещение записи-образца; поля — как у неё, свои — из
// записи). Свободные слот актёра (0..9), номер зоны (0..27), флаг «взят» (банк 7), флаг смерти врага (банки 4/5) и секция
// модели предмета (0..31) берутся сами, если не заданы. 06.10.2026 (игрок: «добавленный враг появляется один раз, убил - больше
// нет; как предметы»): новые враги (0x20) и предметы встают в начало кода входа в комнату (подпрограмма 0 до первой проверки
// флага или перехода) - их не прячут ветки сюжета; копия врага с флагом 0 (появлялся бы всегда) получает свой флаг.
bool room_placement_structure(const json& j, const char* what, std::vector<ScriptAtom>& atoms, PlacementCtx& ctx,
                              std::vector<std::string>& notes, std::string& err);
// 14.12.2026 (S133, the player: "yes, do the queue"): the game's creature queue over a room's 10 actor slots (its dc_cheats.c
// aq_*, the dev's game since 14.12; Dino Crisis ME 1.08 and older write such a slot past the table, into Regina): an ACTOR
// record (0x20) with slot 10 and up waits in it. At the entry it comes in at a free slot (not live, one the room's script neither
// places nor addresses, from 9 down), the rest one at a time as others die; in the order of their records, 64 a visit. It does
// not follow Regina and the script reaches none of them. room_placement_structure puts the new dinosaurs there when the new
// records do not all fit the free slots
constexpr int kQueueMax = 64;
bool actor_queueable(const Bytes& b);     // a 0x20 the queue takes: a dinosaur (kind 2 and up), not a scene's (ai 0x80), a model and motions
bool enemy_rec_queueable(const json& e);  // the same of an enemies.json record as its copy is built (a copy of 59 / 5B: op 20, ai 0)
int enemy_clip_queueable(const json& c);  // of the clipboard's enemy or group of enemies: how many of them the queue takes
// 06.10.2026: an item of the common box (CORE, group 80180000) with id < 11 and no turn of its own - the game would lay it on
// its side; the build gives it a turn 0, 0, 0
bool item_core_upright(const json& e);
// 06.10.2026: actor kinds with behaviour code in stage n (1..9): the ACTOR op starts a kind by the stage overlay's table
// (STn.BIN at 0x800E8000; a kind with a null entry gets a model but no behaviour). Bit k - kind k has code.
uint32_t stage_kinds(const Bytes& ovl);
// 06.10.2026: the kind table itself - its offset in the overlay (RAM 0x800E8000 + off) and its 32 entries (0 - no kind)
bool stage_kind_table(const Bytes& ovl, uint32_t& off, uint32_t ent[32]);
// banks of other stages' overlays in the memory for mods (runtime memory.c memory_fk_code): 8 x 128 KB from here
static const uint32_t kForeignBankBase = 0x82E00000u, kForeignBankSize = 0x20000u, kForeignBanks = 8;
static const uint32_t kOverlayBase = 0x800E8000u;

// ростер этапа n (1..9) в файле оверлея: смещения записей (10 × 24 Б) — один или два варианта
std::vector<uint32_t> roster_offsets(const Bytes& ovl, int stage);
json roster_json(const Bytes& ovl, int stage);
bool apply_roster(const json& j, Bytes& ovl, int stage, std::string& err);

// 08.11.2026 (review 4.4): the codes of keypads and safes (USA v1.1) - digits in the stage overlays that the program compares the
// player's input with (a loop ending in slti/sltiu N); one code is in two or three overlays (the same rooms later in the story): a
// row is the code, the build writes it into each. A spot counts only where its compare loop is (another version of the game: none)
struct CodeSpot { int stage; uint32_t at, loop; };
struct CodeRow { int n; std::vector<CodeSpot> spots; bool plus1 = false; };   // plus1: kept as digit+1 (the keypads' button table)
const std::vector<CodeRow>& code_rows();
std::string code_at(const Bytes& ovl, const CodeSpot& s, int n, bool plus1 = false);   // its digits, "" - not there
bool apply_codes(const json& j, Bytes& ovl, int stage, std::string& err);   // mods\other\codes.json onto STn.BIN
// 09.11.2026 (S27, "which keypad takes which code"): a keypad is a room script's Effect (0x42) - its type (byte 2) the stage
// overlay's keypad handler (stages 1, 3, 7: 14; 2, 5, 8: 18; the six digits of stage 2: 15), its variant (byte 3) the code it
// takes (the object's +0x2F, an index of the keypads' table). The row of code_rows it takes, -1 - no keypad
int keypad_code_row(int stage, int type, int variant);

// EXE: сцены дверей, предметы, тексты
json exe_door_scenes_json();
json exe_items_json();
json exe_texts_json();
bool apply_exe(const json& j, const char* what, Bytes& exe_file, std::string& err);

// имена
std::string item_name(int id);
// 02.11.2026 (4.2 rest, F16): the item the game holds as bit `bit` of flag bank 11 - the program's item table (a = 1, the bit in b;
// the table's first named record with it, as the Give item / Take item blocks pick them); -1 - none
int key_item_of_bit(int bit);
// 15.12.2026 (S148, All texts' kinds): the main pool's texts the program's item table names - role[i] 1: an item's name, 2: its
// short text or its description (a name wins); 0 or past the end - not the items'
void item_text_roles(std::vector<uint8_t>& role);
// 01.11.2026: the group of an item in Add here of the 3D view, by its number (the same on every disc; the names are not):
// the program's table (CLI itemtable) - 1-10 weapons, 11-15 their parts, 16-26 ammo, 27-35 healing and its mixers, from 43
// keys and cards, discs, other key items; -1 - no item there
enum { kItemWeapon, kItemPart, kItemAmmo, kItemHeal, kItemKey, kItemDisc, kItemOther, kItemGroups };
int item_group(int id);
const char* item_group_name(int g);   // English (the interface's T() is the caller's)
std::string enemy_kind_name(int kind);
std::string room_code(int v);   // 0x10A → "ST10A"

}  // namespace dc
