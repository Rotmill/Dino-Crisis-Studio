// Скрипт комнаты: длины опкодов и листинг для просмотра (известные — по имени, прочие — байтами).
#pragma once
#include "core.h"

namespace dc {

struct ExeImage {
    Bytes data;           // файл PS-X EXE с диска игрока
    uint32_t addr = 0;    // адрес загрузки
    bool ok() const { return !data.empty(); }
    bool has(uint32_t a, uint32_t n) const { return a >= addr && (size_t)(a - addr) + 0x800 + n <= data.size(); }
    uint32_t u32(uint32_t a) const { return has(a, 4) ? le32(&data[0x800 + (a - addr)]) : 0; }
    const uint8_t* ptr(uint32_t a) const { return has(a, 1) ? &data[0x800 + (a - addr)] : nullptr; }
};
// the boot program of the image (SYSTEM.CNF), shared by the app; (S157) exe(): USA v1.1's only - none on another version (its tables are
// read at that version's addresses)
bool load_exe(Disc& d);
const ExeImage& exe();
// 25.12.2026 (S191): the image's program whatever its version - for what is found in it by the code that reads it (iface_map.cpp)
const ExeImage& exe_any();
// a piece of the game's code known by its shape: n instructions without their numbers (the addresses, places, sizes in them), the first
// one, FNV-1a 64 of all. Where the program has it (0: not there, or more than once)
struct CodeShape { int n; uint32_t head; uint64_t hash; };
uint32_t code_find(const ExeImage& x, const CodeShape& s);
// a program whose translators put their own code before the game's (its texts gathered, the whole of it unpacked once it runs): not
// exe_plain. Run as the console does, from its entry, else from the start of its text (a small interpreter over 2 MB of memory) - up to
// the game's start code, its return, or the first thing asked of the console. true: `s` is in the memory then, x = it
bool exe_plain(const ExeImage& x);
bool exe_unpack(const ExeImage& packed, const CodeShape& s, ExeImage& x);

int script_op_size(const uint8_t* pc, size_t avail);   // 0 — неизвестно/конец
struct ScriptOp { uint32_t off = 0; int op = 0, size = 0; std::string text; };
// подпрограмма [a, b) от начала секции скрипта (script_off — смещение секции в блоке)
std::vector<ScriptOp> script_listing(const Bytes& blk, uint32_t script_off, uint32_t a, uint32_t b);

}  // namespace dc
