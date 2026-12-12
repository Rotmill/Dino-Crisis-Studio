// The player's cheats for the game (01.11.2026, item 21; player: "set up the cheats in the studio, all parameters, and the game
// applies them"). dc_cheats.cfg next to the game's dc_user.cfg: read (a key not there - its default; the lines the studio does
// not know - kept, in their order), written whole and atomically on every change in the format of dc_user.cfg; the game's
// dc_cheats_caps.cfg says which keys this version of the game does. Options - cheats_def.h; the window - ui_cheats.cpp; the CLI -
// "cheats". Player settings, not a mod: not in the undo history.
#pragma once
#include "cheats_def.h"
#include "core.h"

namespace dc {

struct CheatsFile {
    fs::path game;                        // the game folder (empty: none found)
    fs::path path, caps_path;             // dc_cheats.cfg and dc_cheats_caps.cfg: <game>\data\ (installed) or <game>\ (dev)
    float v[CHEAT_COUNT] = {};            // the values (a key not in the file: its def)
    std::vector<std::string> lines;       // the file as read, line ends off: ours get the new values, the rest stays as it is
    bool exists = false;                  // the file is there
    int version = 0;                      // its version= line (0: none); newer than 1 - the studio does not write it
    bool have_caps = false;               // dc_cheats_caps.cfg is there: this game version reads cheats
    bool caps[CHEAT_COUNT] = {};          // ... and does this key
    // 01.11.2026 (item 21 review): the files' text as last read or written (the game compares the text too: a rewrite of the
    // same size within one tick of the file date is still seen); the keys changed here since - only they go over the file's
    // values, which a save reads again first (the game's menu may have written it meanwhile)
    std::string disk, caps_disk;
    bool dirty[CHEAT_COUNT] = {};
};

fs::path cheats_game_dir(const fs::path& candidate);   // the candidate if DinoCrisisME.exe is there (as Test in game), else empty
void cheats_open(CheatsFile& c, const fs::path& game); // the paths of that game, its file and caps read (no game: defaults)
bool cheats_load(CheatsFile& c);                       // false: no file (all values at default)
void cheats_load_caps(CheatsFile& c);
std::string cheats_text(const CheatsFile& c);          // what cheats_save writes
bool cheats_save(CheatsFile& c, std::string& err);     // the file read again (its changes kept), <file>.tmp, put in place in one step
bool cheats_poll(CheatsFile& c);                       // read again what changed on disk (its text): true - something did
float cheats_clamp(int i, float v, bool snap);         // into the range; toggles and lists whole; snap: sliders on their step
bool cheats_changed(const CheatsFile& c, int i);       // not at its default
int cheats_on_count(const CheatsFile& c);              // cheats not at default (cheat.on and the hidden ones not counted)
int cheats_live_count(const CheatsFile& c);            // 01.11.2026 (item 21 review): ... of them the ones the caps file confirms
int cheats_overrider(const CheatsFile& c, int i);      // ... the key that makes this one do nothing now, -1 none
std::string cheats_num(float v);                       // 35, 12.5
std::string cheats_value_text(int i, float v, bool ru);   // "On", "35%", "12 HP/s", "Always full"
int cheats_choice(int i, float v);                     // 06.12.2026 (S107): a list's choice for a value (Fire speed: 1 - x5)
float cheats_choice_value(int i, int k);               // ... the value its choice k writes (the index; Fire speed: 0, 2..10)
bool cheats_parse(int i, const std::string& s, float& v);  // a number (35, 35%), on / off, a choice by its name, default
int cheats_find(const std::string& key);               // "cheat.inf_ammo" or "inf_ammo" -> its index; -1
int cheats_line_index(const std::string& line);        // a line of the file: its key's index, -1 not the studio's, -2 version
std::vector<std::string> cheats_close(const std::string& key);   // the keys close to a wrong one, closest first

// 12.11.2026 (S41, the player: "a preset of settings, cheats - for the game"): presets of the Cheats window - the cheats, the
// game's settings and its controls under a name, loaded back in one step. <presets>\<name>.cfg, the format of the game's files
// in parts: "version=1", then [cheats] (cheat.<id>=%.4f, every key of the studio that saved it), [settings] and [controls] (lines
// of dc_user.cfg as the game wrote them, the value's text kept). Never in a preset: the version line, boot.* (the screens seen),
// pad.device (the gamepad of that PC), cheat.* of dc_user.cfg
enum { PRESET_CHEATS = 1, PRESET_SETTINGS = 2, PRESET_CONTROLS = 4 };
struct CheatPreset {
    int parts = 0;                                                        // what it holds (PRESET_*)
    std::vector<std::pair<std::string, float>> cheats;                    // key, value
    std::vector<std::pair<std::string, std::string>> settings, controls;  // key, value - in dc_user.cfg's order
};
extern const char* const kPresetBefore;                // "Before the last load": what a load replaced (Load it to go back)
fs::path cheats_user_cfg(const CheatsFile& c);         // the game's dc_user.cfg next to dc_cheats.cfg ("" - no game)
int preset_part(const std::string& key);               // a key of dc_user.cfg: PRESET_SETTINGS / PRESET_CONTROLS, 0 never
std::vector<std::string> presets_list(const fs::path& dir);   // the names (the stems of its .cfg), A to Z
bool preset_take(const CheatsFile& c, int parts, CheatPreset& p, std::string& err);   // the window's values, dc_user.cfg's lines
bool preset_read(const fs::path& file, CheatPreset& p, std::string& err);
bool preset_write(const fs::path& file, const CheatPreset& p, std::string& err);      // <file>.tmp, put in place in one step
// dc_user.cfg: the lines of the preset's keys (of those parts) get its values, its keys not there go at the end, every other line
// stays as it is (its order, its line ends); changed - the keys whose value changed (0: the file not written)
bool preset_apply_cfg(const fs::path& cfg, const CheatPreset& p, int parts, int& changed, std::string& err);
bool game_running_in(const fs::path& dir);             // DinoCrisisME.exe or psx-runtime-hle.exe of that folder (or under it) runs
void* cheats_probe_start(const fs::path& exe, const std::wstring& args);   // checks: a program started hidden (its process)
void cheats_probe_stop(void* proc);                    // ... stopped and waited for

}  // namespace dc
