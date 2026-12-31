// All texts in one table (31.10.2026): texts_csv.h.
#include "texts_csv.h"

#include <algorithm>
#include <map>

#include "gltf.h"        // json
#include "placement.h"   // exe_texts_json
#include "script.h"      // exe

namespace dc {

static const char* kRoomAbout = "Texts of the room. \\n = new line, {#N} = game glyph N, {XXXX} = control code. Any length: the script is rebuilt.";
static const char* kExeAbout = "Texts of the game program unlike the game's (the rest as on the disc). \\n = new line, {#N} = game glyph N, "
                               "{XXXX} = control code. A pool is repacked when converting: texts may grow while the whole pool fits.";

static fs::path room_file(const fs::path& work, const std::string& room) { return work / "rooms" / u8path(room) / "texts.json"; }
static fs::path exe_file(const fs::path& work) { return work / "other" / "SLUS_009" / "texts.json"; }

static bool read_json(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return j.is_object();
}

void texts_collect_rooms(Disc& d, std::vector<TextRow>& rows, std::atomic<int>* done, std::atomic<int>* total) {
    std::vector<const DiscFile*> rooms;
    for (auto& f : d.files) if (f.cat == "rooms") rooms.push_back(&f);
    std::sort(rooms.begin(), rooms.end(), [](const DiscFile* a, const DiscFile* b) { return a->name < b->name; });
    if (total) *total = (int)rooms.size();
    for (const DiscFile* f : rooms) {
        Bytes raw;
        if (d.read_file(*f, raw))
            for (const RamBlock& b : ram_blocks(raw, parse_container(raw))) {   // the room block, as analyze() finds it
                RoomInfo r;
                if (b.dest != 0x80100000 || !parse_room(b.data, b.dest, r)) continue;
                for (size_t i = 0; i < r.strings.size(); i++) {
                    TextRow t;
                    t.id = f->stem + "/" + std::to_string(i);
                    t.room = f->stem;
                    t.index = (int)i;
                    t.game = t.text = t.disc = r.strings[i].text;
                    rows.push_back(std::move(t));
                }
                break;
            }
        if (done) (*done)++;
    }
}

void texts_collect_program(std::vector<TextRow>& rows) {
    if (!exe().ok()) return;
    const json j = exe_texts_json();
    for (auto& p : j["pools"]) {
        const std::string pn = p["pool"];
        for (auto& t : p["texts"]) {
            TextRow r;
            r.pool = pn;
            r.index = t["index"];
            r.id = pn + "/" + std::to_string(r.index);
            r.game = r.text = r.disc = t["text"].get<std::string>();
            rows.push_back(std::move(r));
        }
    }
}

void texts_read_mods(const fs::path& work, std::vector<TextRow>& rows, std::vector<std::string>* broken, const std::vector<fs::path>* under) {
    for (auto& r : rows) r.text = r.game = r.disc;
    if (work.empty()) return;
    std::map<std::string, std::vector<size_t>> by;   // room, or "#" + pool -> rows by index
    for (size_t k = 0; k < rows.size(); k++) {
        auto& v = by[rows[k].room.empty() ? "#" + rows[k].pool : rows[k].room];
        if ((size_t)rows[k].index >= v.size()) v.resize((size_t)rows[k].index + 1, (size_t)-1);
        v[rows[k].index] = k;
    }
    auto put = [&](const std::string& key, const json& texts) {
        auto it = by.find(key);
        if (it == by.end() || !texts.is_array()) return;
        for (auto& t : texts) {
            if (!t.is_object() || !t.count("index") || !t["index"].is_number_integer() || !t.count("text") || !t["text"].is_string()) continue;
            const int i = t["index"];
            if (i >= 0 && i < (int)it->second.size() && it->second[i] != (size_t)-1) rows[it->second[i]].text = t["text"].get<std::string>();
        }
    };
    std::error_code ec;
    // 22.12.2026 (S182): a game mode - a room's texts as the game has them under it: the strongest layer's file (as the build and the
    // room's editor take it, room_under_file); the page showed the disc's there, and its Save put them into the mode over the mod's
    for (auto& kv : by) {
        if (kv.first[0] == '#' || !under) continue;
        for (const fs::path& u : *under) {
            const fs::path p = u / u8path(kv.first) / "texts.json";
            if (!fs::is_regular_file(p, ec)) continue;
            json j;
            if (read_json(p, j) && j.count("texts")) put(kv.first, j["texts"]);
            for (size_t k : kv.second)
                if (k != (size_t)-1) rows[k].game = rows[k].text;
            break;
        }
    }
    for (auto& kv : by) {
        if (kv.first[0] == '#') continue;
        const fs::path p = room_file(work, kv.first);
        if (!fs::is_regular_file(p, ec)) continue;
        json j;
        // (S182, the review) one with no list of texts is no file of them either: kept as .bak at the next Save
        if (!read_json(p, j) || !j.is_object() || !j.count("texts") || !j["texts"].is_array()) { if (broken) broken->push_back(path_u8(p)); continue; }
        put(kv.first, j["texts"]);
    }
    const fs::path p = exe_file(work);
    if (fs::is_regular_file(p, ec)) {
        json j;
        if (!read_json(p, j) || !j.is_object() || !j.count("pools") || !j["pools"].is_array()) {
            if (broken) broken->push_back(path_u8(p));
        } else {
            for (auto& pj : j["pools"])
                if (pj.is_object() && pj.count("pool") && pj["pool"].is_string() && pj.count("texts")) put("#" + pj["pool"].get<std::string>(), pj["texts"]);
        }
    }
}

// ---------------------------------------------------------------- CSV
static std::string csv_cell(const std::string& s) {
    const bool quote = s.find_first_of(",;\t\"\r\n") != std::string::npos || (!s.empty() && (s.front() == ' ' || s.back() == ' '));
    if (!quote) return s;
    std::string o = "\"";
    for (char c : s) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}

std::string texts_to_csv(const std::vector<TextRow>& rows) {
    std::string o = "\xEF\xBB\xBF" "id,game,text\r\n";   // the BOM: Excel reads the file as UTF-8
    for (auto& r : rows) o += csv_cell(r.id) + "," + csv_cell(r.game) + "," + csv_cell(r.text) + "\r\n";
    return o;
}

// RFC 4180: quoted cells may hold the separator, quotes ("") and new lines (CRLF in a cell -> LF). The separator is the first
// of , ; tab on the first line: a table program saves with the one of its language (Excel in Russian: ;)
static bool csv_parse(const std::string& s, std::vector<std::vector<std::string>>& out, std::string& err) {
    size_t i = s.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    char sep = ',';
    for (size_t k = i; k < s.size() && s[k] != '\n' && s[k] != '\r'; k++)
        if (s[k] == ',' || s[k] == ';' || s[k] == '\t') { sep = s[k]; break; }
    std::vector<std::string> row;
    std::string cell;
    bool inq = false, any = false;
    int line = 1, row_line = 1;
    for (; i < s.size(); i++) {
        const char c = s[i];
        if (inq) {
            if (c == '"') {
                if (i + 1 < s.size() && s[i + 1] == '"') { cell += '"'; i++; }
                else inq = false;
            } else if (c != '\r') {
                if (c == '\n') line++;
                cell += c;
            }
            continue;
        }
        if (c == '"') { inq = any = true; continue; }
        if (c == sep) { row.push_back(cell); cell.clear(); any = true; continue; }
        if (c == '\r') continue;
        if (c == '\n') {
            row.push_back(cell);
            out.push_back(row);
            row.clear();
            cell.clear();
            any = false;
            row_line = ++line;
            continue;
        }
        cell += c;
        any = true;
    }
    if (inq) { err = strfmt("a quote opened on line %d is not closed", row_line); return false; }
    if (any) { row.push_back(cell); out.push_back(row); }
    return true;
}

static std::string trim_ws(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

bool texts_from_csv(const std::string& csv, std::vector<TextRow>& rows, TextsImport& rep, std::string& err) {
    rep = TextsImport();
    std::vector<std::vector<std::string>> t;
    if (!csv_parse(csv, t, err)) return false;
    if (t.empty()) { err = "the file is empty"; return false; }
    int ci = -1, cg = -1, ct = -1;
    for (size_t c = 0; c < t[0].size(); c++) {
        std::string h = trim_ws(t[0][c]);
        for (auto& ch : h) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (h == "id") ci = (int)c;
        else if (h == "game") cg = (int)c;
        else if (h == "text") ct = (int)c;
    }
    if (ci < 0 || ct < 0) { err = "the first line must name the columns: id, game, text"; return false; }
    std::map<std::string, size_t> by;
    for (size_t k = 0; k < rows.size(); k++) by[rows[k].id] = k;
    auto note = [&](size_t r, const std::string& id, const std::string& why) {   // r + 1: the row as a table program numbers it
        if (rep.notes.size() < 200) rep.notes.push_back(strfmt("row %d, %s: %s", (int)r + 1, id.c_str(), why.c_str()));
    };
    for (size_t r = 1; r < t.size(); r++) {
        const auto& row = t[r];
        auto cell = [&](int c) { return c >= 0 && c < (int)row.size() ? row[c] : std::string(); };
        const std::string id = trim_ws(cell(ci));
        if (id.empty()) continue;   // an empty line
        auto it = by.find(id);
        if (it == by.end()) { rep.unknown++; note(r, id, "no such text"); continue; }
        TextRow& tr = rows[it->second];
        const std::string text = cell(ct);
        if (text.empty()) { rep.empty++; continue; }
        // spaces and new lines at the ends do not count: table programs may trim them
        const std::string game = trim_ws(cell(cg));
        if (!game.empty() && game != trim_ws(tr.game)) {
            rep.bad++;
            note(r, id, "its game cell is not the game's text here (rows moved?), not taken; empty the game cell to take it anyway");
            continue;
        }
        std::vector<uint16_t> codes;
        std::string e;
        if (!encode_text(text, codes, e)) { rep.bad++; note(r, id, e); continue; }
        if (trim_ws(text) == trim_ws(tr.text)) { rep.same++; continue; }
        tr.text = text;
        rep.changed++;
    }
    return true;
}

// ---------------------------------------------------------------- texts.json of the work folder
bool texts_write_mods(const fs::path& work, const std::vector<TextRow>& rows, std::vector<std::string>& lines, std::string& err,
                      const std::vector<fs::path>* under) {
    if (work.empty()) { err = "no mods folder"; return false; }
    std::vector<TextRow> now = rows;   // what the folder holds now
    std::vector<std::string> broken;
    texts_read_mods(work, now, &broken, under);
    std::map<std::string, std::vector<size_t>> grp;   // room, or "#" - the program
    std::vector<std::string> order;
    for (size_t k = 0; k < rows.size(); k++) {
        const std::string key = rows[k].room.empty() ? std::string("#") : rows[k].room;
        auto& v = grp[key];
        if (v.empty()) order.push_back(key);
        v.push_back(k);
    }
    std::error_code ec;
    for (const std::string& key : order) {
        const auto& v = grp[key];
        bool differs = false, modded = false;
        for (size_t k : v) {
            differs |= rows[k].text != now[k].text;
            modded |= rows[k].text != rows[k].game;
        }
        if (!differs) continue;
        const fs::path p = key == "#" ? exe_file(work) : room_file(work, key);
        const std::string rel = path_u8(p.lexically_relative(work));
        if (!modded) {
            if (!remove_gone(p)) { err = "cannot delete " + path_u8(p); return false; }   // (S182) said removed, it was still there
            lines.push_back("removed " + rel + " (as in the game)");
            continue;
        }
        json j;
        if (key == "#") {
            std::vector<std::string> porder;
            std::map<std::string, json> by;
            for (size_t k : v) {
                if (rows[k].text == rows[k].game) continue;
                if (!by.count(rows[k].pool)) { by[rows[k].pool] = json::array(); porder.push_back(rows[k].pool); }
                by[rows[k].pool].push_back({{"index", rows[k].index}, {"text", rows[k].text}});
            }
            json pools = json::array();
            for (auto& pn : porder) pools.push_back({{"pool", pn}, {"texts", by[pn]}});
            j = {{"format", "dc-exe-texts-1"}, {"about", kExeAbout}, {"pools", pools}};
        } else {
            json arr = json::array();
            for (size_t k : v) arr.push_back({{"index", rows[k].index}, {"text", rows[k].text}});
            j = {{"format", "dc-texts-1"}, {"room", key}, {"about", kRoomAbout}, {"texts", arr}};
        }
        std::string body;
        try {
            body = j.dump(1);
        } catch (const std::exception& e) {
            err = rel + ": " + e.what();
            return false;
        }
        std::string bak;
        if (std::find(broken.begin(), broken.end(), path_u8(p)) != broken.end()) {   // (S182) the texts changed here were not saved at all
            bak = put_aside(p);
            if (bak.empty()) { err = rel + " does not read as JSON and cannot be put aside"; return false; }
        }
        if (!write_text(p, body, WF_DISK)) {
            put_back(p, bak);
            err = "cannot write " + path_u8(p);
            return false;
        }
        lines.push_back("wrote " + rel + (bak.empty() ? std::string() : " (the old one did not read: kept as " + bak + ")"));
    }
    return true;
}

}  // namespace dc
