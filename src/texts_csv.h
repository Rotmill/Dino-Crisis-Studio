// All texts of the game in one table (31.10.2026; player decision 10.10.2026: "translations in one file: all texts into a table
// (CSV) and back"). Rows: the texts of every room (mods\rooms\STxxx\texts.json) and of the game program
// (mods\other\SLUS_009\texts.json). CSV: UTF-8 with BOM, columns id, game, text; a text keeps its new lines inside quotes.
#pragma once
#include <atomic>

#include "core.h"

namespace dc {

struct TextRow {
    std::string id;     // "ST10D/3" - text 3 of room ST10D; "main/12", "system/5" - texts of the game program
    std::string room;   // "ST10D"; empty - the program
    std::string pool;   // the program: "main" or "system"
    int index = 0;
    std::string game;   // as on the disc
    std::string text;   // with the mods
};

// texts of every room of the disc (rooms by name); done/total - progress for a thread
void texts_collect_rooms(Disc& d, std::vector<TextRow>& rows, std::atomic<int>* done = nullptr, std::atomic<int>* total = nullptr);
// texts of the game program (exe() - loaded with the image)
void texts_collect_program(std::vector<TextRow>& rows);
// text = the game's, then texts.json of the work folder on top; broken - files that do not read (they stay as they are)
void texts_read_mods(const fs::path& work, std::vector<TextRow>& rows, std::vector<std::string>* broken = nullptr);

std::string texts_to_csv(const std::vector<TextRow>& rows);
struct TextsImport {
    int changed = 0, same = 0, empty = 0, unknown = 0, bad = 0;
    std::vector<std::string> notes;   // rows not taken and why (row of the table, id)
};
// the text column of a table onto rows by id. An empty cell leaves the text as it is; a text the game font can not show, or a
// row whose game cell is not the game's text there (rows moved in a table program), is not taken
bool texts_from_csv(const std::string& csv, std::vector<TextRow>& rows, TextsImport& rep, std::string& err);

// rows into texts.json files of the work folder, only where they differ from what the folder holds now: a room - all its
// texts, the program - its texts unlike the game's; all as the game's - the file goes. lines - what was written or removed
bool texts_write_mods(const fs::path& work, const std::vector<TextRow>& rows, std::vector<std::string>& lines, std::string& err);

}  // namespace dc
