// 09.11.2026 (S25, STUDIO_NOTES_1108 D9: "search across the whole game - do it"): every line of every room's script as the Script
// page says it, with what it names (flags, items, rooms, enemy kinds, the room's texts), and every text of the game - read once in
// a thread of its own; the Find in game window (ui_find.cpp) finds words in it and opens the place of a row (a line: the Script
// page with it picked)
#pragma once
#include <atomic>
#include <map>

#include "core.h"
#include "texts_csv.h"

namespace dc {

struct FindLine {
    std::string room;    // "ST10D"
    std::string key;     // the Script page's key of the line ("@XXXX", a new one "#N"); a condition is its IF's line
    std::string sub;     // the event it is in, as the Script's list names it ("Room start", "Camera 3", "Event 5")
    std::string phrase;  // as the Script says it
    std::string hay;     // lower case: room, event, phrase, "flag B/b" of its flags
    std::vector<int> flags, items, rooms, kinds, texts;   // what it names: bank*1000+bit, item ids, room codes, enemy kinds, the room's text numbers
};

// 09.11.2026 (S27, "which keypad takes which code"): a keypad a room's script puts (Effect 0x42 of a stage's keypad type,
// placement.h keypad_code_row) - its line, the row of code_rows it takes, the zone the player opens it at (an event zone that
// runs its subroutine or one that calls it; zone false - none found: the room's own events start it)
struct FindKeypad {
    std::string room;
    int line = -1;                   // in FindIndex::lines
    int stage = 0, type = 0, variant = 0, row = -1;
    bool zone = false;
    int zone_index = -1;
    int quad[8] = {};                // the zone's corners x, z (mm)
};

struct FindIndex {
    fs::path work;                                       // the work folder it was read with
    std::vector<FindLine> lines;
    std::vector<FindKeypad> keypads;                     // by room, as the lines
    std::vector<TextRow> texts;                          // every text: the rooms', then the program's (with the work folder's)
    std::vector<std::string> text_hay;                   // each one's words in lower case (the font's signs, the game's text too)
    std::map<std::string, std::vector<int>> text_lines;  // "ST10D/3" -> the lines that show it
    std::vector<std::string> rooms;                      // every room of the disc, by name
    std::vector<int> flag_keys, kinds;                   // the flags and enemy kinds the lines name
    std::map<int, std::vector<int>> by_flag, by_item, by_kind, by_room;   // the lines that name each (flag key, item, kind, room code)
    std::vector<std::string> broken;                     // script.txt of the work folder that did not read (the disc's lines there)
    int failed = 0;                                      // rooms whose script did not read
    double ms = 0;
};

// read in a thread: d (its reads are locked); work - the work folder (rooms\NAME\script.txt over the disc's script, texts.json over
// its texts; empty - none); flag_names - the names of flags the lines say (bank*1000+bit); cancel - stop early (out left part done)
void find_index_build(Disc& d, const fs::path& work, const std::map<int, std::string>& flag_names, FindIndex& out,
                      std::atomic<int>* done, std::atomic<int>* total, const std::atomic<bool>* cancel);

std::string find_lower(std::string s);   // A-Z to a-z (other bytes as they are)

}  // namespace dc
