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
    // 13.12.2026 (S124, MODES_SPEC 4): a game mode's mode.cfg in place of the game's file - the same format, only the keys not at
    // their default written, no cheat.on (the mode's settings work whatever the player's cheat.on is); the game's caps kept
    bool mode = false;
};

fs::path cheats_game_dir(const fs::path& candidate);   // the candidate if DinoCrisisME.exe is there (as Test in game), else empty
void cheats_open(CheatsFile& c, const fs::path& game); // the paths of that game, its file and caps read (no game: defaults)
bool cheats_load(CheatsFile& c);                       // false: no file (all values at default)
void cheats_open_mode(CheatsFile& c, const fs::path& file);   // (S124) a game mode's mode.cfg (cheats_open of the game first: its caps)
void cheats_load_caps(CheatsFile& c);
std::string cheats_text(const CheatsFile& c);          // what cheats_save writes
bool cheats_save(CheatsFile& c, std::string& err);     // the file read again (its changes kept), <file>.tmp, put in place in one step
bool cheats_poll(CheatsFile& c);                       // read again what changed on disk (its text): true - something did
float cheats_clamp(int i, float v, bool snap);         // into the range; toggles and lists whole; snap: sliders on their step
bool cheats_changed(const CheatsFile& c, int i);       // not at its default
int cheats_on_count(const CheatsFile& c);              // the window's rows not at default (cheat.on, the hidden ones and the keys
                                                       // that are ends of rows not counted: an end counts as its row - S131)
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

// 14.12.2026 (S131, the game's CHEATS tab since 02.11 night, main.cpp opt_chz_*): a key with no row of its own (CHEAT_EDGE) is an end
// of a row, as the game's menu shows it - Health: No damage, the left end of Damage taken, and Always full, the right end of
// Regeneration; Infinite ammo: the left end of Ammo per pickup; One-hit kills: of Dinosaur health; Frozen dinosaurs: of Dinosaur
// speed. While the key is at its value on, the row shows the end (its own value kept); a value past cut sets the key, one before
// it sets the row and turns the key off
struct CheatEdge {
    int row, key;          // the row, the key of its end
    float on;              // the key's value at that end (Health: 2 No damage, 1 Always full)
    bool hi;               // the right end (else the left)
    float at, cut;         // the row's number at the end (its slider's end), the middle between the end and the row's range
    const char *en, *ru;   // the end's name
};
const CheatEdge* cheats_edge(int row);                 // the end of this row, nullptr none
bool cheats_at_end(const CheatsFile& c, int row);      // the row is at its end (a finer row from 0: at 0, its kind's end)
int cheats_row_key(const CheatsFile& c, int row);      // the key the row shows now: the end's key at its end, else its own
float cheats_row_value(const CheatsFile& c, int row);  // the row's number: at its end the end's (at), else its value
std::string cheats_row_text(const CheatsFile& c, int row, bool ru);   // "No damage" at its end, else cheats_value_text
bool cheats_row_changed(const CheatsFile& c, int row); // not at default, or at its end
int cheats_row_overrider(const CheatsFile& c, int row);   // cheats_overrider, but not its own end
int cheats_end_row(const CheatsFile& c, int key);      // the row whose end this key is now (at its value on), -1 none
std::vector<std::pair<int, float>> cheats_row_writes(const CheatsFile& c, int row, float v);   // the keys and values a row's v sets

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
// 13.12.2026 (S126, MODES_SPEC 0.4 and 4): a game mode's mode.cfg takes the settings keys of dc_user.cfg too, but not the ones the
// game and all its modes share (preset_common_key: the language, the screen mode and size, the RetroAchievements notices, the auto
// low graphics, the cheats' preset) and never the controls (the player's own). preset_take of a mode's file: its cheats and its
// settings lines; preset_apply_mode: the preset's settings but the common ones into mode.cfg (made with its version line when
// there is none; its cheats' lines as they are), skipped - the common ones left out
bool preset_common_key(const std::string& key);
bool preset_apply_mode(const fs::path& cfg, const CheatPreset& p, int& changed, int& skipped, std::string& err);
bool game_running_in(const fs::path& dir);             // DinoCrisisME.exe or psx-runtime-hle.exe of that folder (or under it) runs
void* cheats_probe_start(const fs::path& exe, const std::wstring& args);   // checks: a program started hidden (its process)
void cheats_probe_stop(void* proc);                    // ... stopped and waited for

}  // namespace dc
