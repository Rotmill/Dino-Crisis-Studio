// The cheats file (01.11.2026, item 21): see cheats.h. The format is that of the game's dc_user.cfg (dc_settings.c menu_write):
// "version=1", then key=%.4f, CRLF (the game writes it in text mode). Its reader takes the key of a line up to the first '=' as
// it is and the value with atof (the last line of a key wins) - this one does the same, so the window shows what the game applies.
#define CHEATS_DEF_IMPL
#include "cheats.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <io.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace dc {

static int choice_count(const char** ch) {
    int n = 0;
    while (ch && ch[n]) n++;
    return n;
}

// the key of a file line: up to the first '=' as it is; no '=' - empty
static std::string line_key(const std::string& l, std::string* val = nullptr) {
    const size_t eq = l.find('=');
    if (eq == std::string::npos) return std::string();
    if (val) *val = l.substr(eq + 1);
    return l.substr(0, eq);
}

static int key_index(const std::string& k) {
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (k == g_cheat_defs[i].key) return i;
    return -1;
}

int cheats_line_index(const std::string& line) {
    const std::string k = line_key(line);
    return k == "version" ? -2 : key_index(k);
}

// 01.11.2026 (item 21 review): a file read now - 1 read, 0 not there, -1 there but not readable this moment (the game or an
// antivirus has it open: try again later, nothing changes)
static int read_now(const fs::path& p, Bytes& b) {
    b.clear();
    std::error_code ec;
    if (p.empty() || !fs::exists(p, ec)) return 0;
    return read_file(p, b) ? 1 : -1;
}

static std::vector<std::string> split_lines(const Bytes& b) {
    std::vector<std::string> out;
    size_t at = (b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) ? 3 : 0;   // a BOM of an editor: off
    std::string cur;
    for (; at < b.size(); at++) {
        if (b[at] != '\n') { cur.push_back((char)b[at]); continue; }
        if (!cur.empty() && cur.back() == '\r') cur.pop_back();
        out.push_back(cur);
        cur.clear();
    }
    if (!cur.empty()) {
        if (cur.back() == '\r') cur.pop_back();
        out.push_back(cur);
    }
    return out;
}

static fs::path cfg_dir(const fs::path& game) {
    std::error_code ec;
    return fs::is_directory(game / "data", ec) ? game / "data" : game;
}

fs::path cheats_game_dir(const fs::path& candidate) {
    std::error_code ec;
    if (candidate.empty() || !fs::is_regular_file(candidate / "DinoCrisisME.exe", ec)) return fs::path();
    return candidate;
}

void cheats_open(CheatsFile& c, const fs::path& game) {
    c = CheatsFile();
    c.game = game;
    for (int i = 0; i < CHEAT_COUNT; i++) c.v[i] = g_cheat_defs[i].def;
    if (game.empty()) return;
    const fs::path dir = cfg_dir(game);
    c.path = dir / "dc_cheats.cfg";
    c.caps_path = dir / "dc_cheats_caps.cfg";
    cheats_load(c);
    cheats_load_caps(c);
}

// the text of the file taken in: the values of the keys not changed here (dirty) from it, its lines and version
static void take_text(CheatsFile& c, const Bytes& b, bool exists) {
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (!c.dirty[i]) c.v[i] = g_cheat_defs[i].def;
    c.exists = exists;
    c.version = 0;
    c.disk.assign(b.begin(), b.end());
    c.lines = split_lines(b);
    for (const std::string& l : c.lines) {
        std::string val;
        const std::string k = line_key(l, &val);
        if (k == "version") {
            c.version = atoi(val.c_str());
            continue;
        }
        const int i = key_index(k);
        if (i >= 0 && !c.dirty[i]) c.v[i] = cheats_clamp(i, (float)atof(val.c_str()), false);
    }
    if (c.mode) c.v[CHEAT_ON] = 1.0f;   // 13.12.2026 (S124): a mode's settings are on whatever the player's cheat.on is
}

// 13.12.2026 (S124, MODES_SPEC 4): a game mode's mode.cfg - read as the game's file is, the game's caps (cheats_open) kept
void cheats_open_mode(CheatsFile& c, const fs::path& file) {
    for (int i = 0; i < CHEAT_COUNT; i++) {
        c.v[i] = g_cheat_defs[i].def;
        c.dirty[i] = false;
    }
    c.mode = true;
    c.path = file;
    c.exists = false;
    c.version = 0;
    c.lines.clear();
    c.disk.clear();
    cheats_load(c);
    c.v[CHEAT_ON] = 1.0f;
}

bool cheats_load(CheatsFile& c) {
    Bytes b;
    const int r = read_now(c.path, b);
    if (r < 0) return c.exists;   // busy: as it was, the next poll reads it
    take_text(c, b, r > 0);
    return r > 0;
}

void cheats_load_caps(CheatsFile& c) {
    Bytes b;
    const int r = read_now(c.caps_path, b);
    if (r < 0) return;   // busy: as it was
    c.have_caps = r > 0;
    for (bool& x : c.caps) x = false;
    c.caps_disk.assign(b.begin(), b.end());
    for (const std::string& l : split_lines(b)) {
        std::string val;
        const int i = key_index(line_key(l, &val));
        if (i >= 0) c.caps[i] = atof(val.c_str()) >= 0.5;
    }
}

static std::string num4(float v) {
    char b[48];
    snprintf(b, sizeof b, "%.4f", v);
    return b;
}

// the lines as read with ours set (the same key twice: one line - the game took the last, the value is ours now), the keys not
// there after them in the table's order; the version line first. 01.11.2026 (item 21 review): a key not changed here keeps its
// lines as they are (a value the game's menu wrote, even out of the studio's range, stays the game's)
std::string cheats_text(const CheatsFile& c) {
    std::string out = "version=1\r\n";
    bool done[CHEAT_COUNT] = {};
    for (const std::string& l : c.lines) {
        const std::string k = line_key(l);
        if (k == "version") continue;
        const int i = key_index(k);
        if (c.mode && i >= 0 && (i == CHEAT_ON || c.v[i] == g_cheat_defs[i].def)) {   // (S124) mode.cfg: only what the mode changes
            done[i] = true;
            continue;
        }
        if (i < 0 || !c.dirty[i]) {
            out += l + "\r\n";   // not the studio's, or not changed here: as it was
            if (i >= 0) done[i] = true;
            continue;
        }
        if (done[i]) continue;
        done[i] = true;
        out += k + "=" + num4(c.v[i]) + "\r\n";
    }
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (!done[i] && !(c.mode && (i == CHEAT_ON || c.v[i] == g_cheat_defs[i].def))) out += std::string(g_cheat_defs[i].key) + "=" + num4(c.v[i]) + "\r\n";
    return out;
}

bool cheats_save(CheatsFile& c, std::string& err) {
    if (c.path.empty()) {
        err = "no game folder";
        return false;
    }
    // 01.11.2026 (item 21 review): the file as it is now - the game's menu may have written it since it was read: its values of
    // the keys not changed here are taken first (the game or an antivirus holding it: a few tries, then the next change tries)
    Bytes now;
    int r = read_now(c.path, now);
    for (int k = 0; r < 0 && k < 5; k++) {
        Sleep(10);
        r = read_now(c.path, now);
    }
    if (r < 0) {
        err = "the file is busy (another program has it open)";
        return false;
    }
    if (std::string(now.begin(), now.end()) != c.disk || (r > 0) != c.exists) take_text(c, now, r > 0);
    if (c.version > 1) {
        err = strfmt("the file is of a newer version (%d)", c.version);
        return false;
    }
    const std::string t = cheats_text(c);
    fs::path tmp = c.path;
    tmp += L".tmp";
    FILE* f = _wfopen(tmp.wstring().c_str(), L"wb");
    if (!f) {
        err = "cannot write " + path_u8(tmp);
        return false;
    }
    bool ok = fwrite(t.data(), 1, t.size(), f) == t.size() && fflush(f) == 0 && _commit(_fileno(f)) == 0;
    if (fclose(f) != 0) ok = false;
    // the game may be reading the file this very moment, an antivirus may hold the new one: a few tries (dc_replace_file of the game)
    for (int k = 0; ok && k < 10; k++) {
        if (MoveFileExW(tmp.wstring().c_str(), c.path.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            c.lines = split_lines(Bytes(t.begin(), t.end()));
            c.exists = true;
            c.version = 1;
            c.disk = t;   // our own write is not a change from outside
            for (bool& d : c.dirty) d = false;
            return true;
        }
        Sleep(10);
    }
    std::error_code ec;
    fs::remove(tmp, ec);
    err = "cannot write " + path_u8(c.path);
    return false;
}

bool cheats_poll(CheatsFile& c) {
    if (c.game.empty() && !c.mode) return false;
    if (!c.mode && cfg_dir(c.game) != c.path.parent_path()) {   // the data folder came or went: the file is elsewhere now
        cheats_open(c, c.game);
        return true;
    }
    // 01.11.2026 (item 21 review): by the text, as the game does (two small files, read once a second)
    bool any = false;
    Bytes b;
    int r = read_now(c.path, b);
    if (r >= 0 && (std::string(b.begin(), b.end()) != c.disk || (r > 0) != c.exists)) {
        take_text(c, b, r > 0);
        any = true;
    }
    r = read_now(c.caps_path, b);
    if (r >= 0 && (std::string(b.begin(), b.end()) != c.caps_disk || (r > 0) != c.have_caps)) {
        cheats_load_caps(c);
        any = true;
    }
    return any;
}

float cheats_clamp(int i, float v, bool snap) {
    const CheatDef& d = g_cheat_defs[i];
    if (!std::isfinite(v)) v = d.def;
    v = std::min(std::max(v, d.lo), d.hi);
    if ((snap || d.type != CHEAT_SLIDER) && d.step > 0) v = std::min(d.hi, d.lo + std::round((v - d.lo) / d.step) * d.step);
    return v;
}

bool cheats_changed(const CheatsFile& c, int i) { return std::fabs(c.v[i] - g_cheat_defs[i].def) > 1e-4f; }

// 14.12.2026 (S131, the game's CHEATS tab since 02.11 night - main.cpp opt_chz_*: the getters show the end while its key is on, the
// setters past the cut set the key alone, before it the row's value and the key off): see cheats.h CheatEdge
static const CheatEdge kEdges[] = {
    {CHEAT_DMG_TAKEN, CHEAT_HEALTH, 2, false, 0, 5, "No damage", "Без урона"},
    {CHEAT_REGEN, CHEAT_HEALTH, 1, true, 10.5f, 10.25f, "Always full", "Всегда полное"},
    {CHEAT_PICKUP, CHEAT_INF_AMMO, 1, false, 0, 12.5f, "Infinite", "Бесконечно"},
    {CHEAT_ENEMY_HP, CHEAT_ONE_HIT, 1, false, 0, 5, "One hit", "С одного попадания"},
    {CHEAT_ENEMY_SPEED, CHEAT_FREEZE, 1, false, 0, 5, "Frozen", "Неподвижны"},
};

const CheatEdge* cheats_edge(int row) {
    for (const CheatEdge& e : kEdges)
        if (e.row == row) return &e;
    return nullptr;
}

// a finer row (CHEAT_MORE) from 0: at 0 the lower end of the row it multiplies, for its kind (Damage from raptors 0 - No damage,
// Handgun bullets 0 - Infinite, Raptor health 0 - One hit: the game's rows)
static const CheatEdge* own_end(int row) {
    const CheatDef& d = g_cheat_defs[row];
    if (!(d.flags & CHEAT_MORE) || d.type != CHEAT_SLIDER || d.lo > 0) return nullptr;
    int n = 0;
    while (n < CHEAT_COUNT && g_cheat_order[n] != row) n++;
    if (n == CHEAT_COUNT) return nullptr;
    while (--n >= 0 && (g_cheat_defs[g_cheat_order[n]].flags & CHEAT_MORE)) {
    }
    const CheatEdge* e = n >= 0 ? cheats_edge(g_cheat_order[n]) : nullptr;
    return e && !e->hi ? e : nullptr;
}

static bool at_key(const CheatsFile& c, const CheatEdge& e) { return std::lround(c.v[e.key]) == std::lround(e.on); }

bool cheats_at_end(const CheatsFile& c, int row) {
    if (const CheatEdge* e = cheats_edge(row)) return at_key(c, *e);
    return own_end(row) && c.v[row] <= g_cheat_defs[row].lo + 1e-4f;
}

int cheats_row_key(const CheatsFile& c, int row) {
    const CheatEdge* e = cheats_edge(row);
    return e && at_key(c, *e) ? e->key : row;
}

float cheats_row_value(const CheatsFile& c, int row) {
    const CheatEdge* e = cheats_edge(row);
    return e && at_key(c, *e) ? e->at : c.v[row];
}

std::string cheats_row_text(const CheatsFile& c, int row, bool ru) {
    const CheatEdge* e = cheats_edge(row);
    if (e && at_key(c, *e)) return ru ? e->ru : e->en;
    return cheats_value_text(row, c.v[row], ru);
}

bool cheats_row_changed(const CheatsFile& c, int row) {
    const CheatEdge* e = cheats_edge(row);
    return cheats_changed(c, row) || (e && at_key(c, *e));
}

int cheats_row_overrider(const CheatsFile& c, int row) {
    const int o = cheats_overrider(c, row);
    const CheatEdge* e = cheats_edge(row);
    return e && o == e->key && at_key(c, *e) ? -1 : o;   // at its own end: that end is the row's value, nothing overrides it
}

int cheats_end_row(const CheatsFile& c, int key) {
    for (const CheatEdge& e : kEdges)
        if (e.key == key && at_key(c, e)) return e.row;
    return -1;
}

std::vector<std::pair<int, float>> cheats_row_writes(const CheatsFile& c, int row, float v) {
    const CheatEdge* e = cheats_edge(row);
    if (!e) return {{row, v}};
    if (e->hi ? v > e->cut : v < e->cut) return {{e->key, e->on}};   // the end: the key alone, the row's own value kept
    std::vector<std::pair<int, float>> w;
    if (at_key(c, *e)) w.push_back({e->key, 0.0f});
    w.push_back({row, v});
    return w;
}

// (S131) the window's rows: an end of a row counts as that row, the key of an end has no count of its own
int cheats_on_count(const CheatsFile& c) {
    int n = 0;
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (i != CHEAT_ON && !(g_cheat_defs[i].flags & (CHEAT_HIDDEN | CHEAT_EDGE)) && cheats_row_changed(c, i)) n++;
    return n;
}

int cheats_live_count(const CheatsFile& c) {
    int n = 0;
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (i != CHEAT_ON && !(g_cheat_defs[i].flags & (CHEAT_HIDDEN | CHEAT_EDGE)) && cheats_row_changed(c, i) && c.have_caps &&
            c.caps[cheats_row_key(c, i)])
            n++;
    return n;
}

// 01.11.2026 (item 21 review): as the game applies them (dc_cheats.c): Health not Normal - no damage taken by the multipliers
// (Always full - no regeneration either); One-hit kills - damage dealt and the dinosaurs' health count for the Tyrannosaurus
// only; Infinite ammo - No reload and the ammo per pickup; Frozen dinosaurs - their speed; Play as another - the costume. An
// overriding key this game version does not do (caps) overrides nothing
int cheats_overrider(const CheatsFile& c, int i) {
    auto on = [&](int k) { return (!c.have_caps || c.caps[k]) && std::lround(c.v[k]) != 0; };
    switch (i) {
    case CHEAT_DMG_TAKEN: case CHEAT_DMG_TAKEN_RAPTOR: case CHEAT_DMG_TAKEN_PTERA: case CHEAT_DMG_TAKEN_TREX:
    case CHEAT_DMG_TAKEN_THERI: case CHEAT_DMG_TAKEN_COMPY:   // 06.12.2026 (S105, the review): the game's rows of 02.11 too
        return on(CHEAT_HEALTH) ? CHEAT_HEALTH : -1;
    case CHEAT_REGEN:
        return on(CHEAT_HEALTH) && std::lround(c.v[CHEAT_HEALTH]) == 1 ? CHEAT_HEALTH : -1;
    case CHEAT_DMG_DEALT: case CHEAT_DMG_HG: case CHEAT_DMG_SG: case CHEAT_DMG_GL: case CHEAT_DMG_DART:
    case CHEAT_ENEMY_HP: case CHEAT_ENEMY_HP_RAPTOR: case CHEAT_ENEMY_HP_PTERA:
    case CHEAT_ENEMY_HP_THERI: case CHEAT_ENEMY_HP_COMPY:   // 06.12.2026 (S105, the review): One-hit kills every kind but the Tyrannosaurus
        return on(CHEAT_ONE_HIT) ? CHEAT_ONE_HIT : -1;
    case CHEAT_NO_RELOAD: case CHEAT_PICKUP: case CHEAT_PICKUP_HG: case CHEAT_PICKUP_SG: case CHEAT_PICKUP_GL: case CHEAT_PICKUP_DART:
        return on(CHEAT_INF_AMMO) ? CHEAT_INF_AMMO : -1;
    case CHEAT_ENEMY_SPEED:
        return on(CHEAT_FREEZE) ? CHEAT_FREEZE : -1;
    case CHEAT_COSTUME:
        return on(CHEAT_PLAY_AS) ? CHEAT_PLAY_AS : -1;
    default:
        return -1;
    }
}

std::string cheats_num(float v) {
    char b[48];
    snprintf(b, sizeof b, "%.2f", v);
    std::string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}

// 06.12.2026 (S107, the game's Fire Speed): a list's choice and its value. A list's value is the index of its choice, but Fire
// speed (cheat.rapid_fire) keeps the number the game's file has: the factor itself - 0 as in game (the first choice), 2..10 x2..x10
// (choices 1..9); 1 - Rapid fire on of a file older than 06.12: the game takes its DC_CHEAT_RAPID_FIRE_X, 5 by default (the
// studio does not read the game's env): shown x5 and kept as 1 until another choice (dc_cheats.c dc_cheat_fire_speed)
static const int kFireOldOn = 5;   // the factor of 1: the game's DC_CHEAT_RAPID_FIRE_X by default
int cheats_choice(int i, float v) {
    const int n = (int)std::lround(v);
    if (i == CHEAT_ALL_WEAPONS) return n == 1 ? 2 : n == 2 ? 1 : n;   // 14.12.2026 (S131): the game's order Off, Best only, All - 1 All, 2 Best only
    if (i != CHEAT_RAPID_FIRE) return n;
    return n <= 0 ? 0 : (n == 1 ? kFireOldOn : n) - 1;
}

float cheats_choice_value(int i, int k) {
    if (i == CHEAT_ALL_WEAPONS) return (float)(k == 1 ? 2 : k == 2 ? 1 : k);   // (S131) the game's numbers in its order of choices
    if (i != CHEAT_RAPID_FIRE) return (float)k;
    return k <= 0 ? 0.0f : (float)(k + 1);
}

std::string cheats_value_text(int i, float v, bool ru) {
    const CheatDef& d = g_cheat_defs[i];
    if (d.type == CHEAT_TOGGLE) return v >= 0.5f ? (ru ? "Вкл." : "On") : (ru ? "Выкл." : "Off");
    if (d.type == CHEAT_LIST) {
        const char** ch = ru ? d.choices_ru : d.choices_en;
        const int k = cheats_choice(i, v);
        return k >= 0 && k < choice_count(ch) ? std::string(ch[k]) : cheats_num(v);
    }
    const CheatEdge* oe = own_end(i);   // 14.12.2026 (S131): a finer row at 0 - its kind's end (No damage, Infinite, One hit)
    if (oe && v <= d.lo + 1e-4f) return ru ? oe->ru : oe->en;
    if (d.pct < 0) {   // (S131) a multiplier, as the game's -0.01: 150 - x1.5 (3 decimals: a typed 137.5 - x1.375)
        char b[48];
        snprintf(b, sizeof b, "%.3f", (double)v * -(double)d.pct);
        std::string s = b;
        while (s.size() > 1 && s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
        return "x" + s;
    }
    if (d.pct > 0) return cheats_num(v * d.pct) + (ru ? " %" : "%");
    const char* u = ru ? d.unit_ru : d.unit_en;
    return u ? cheats_num(v) + " " + u : cheats_num(v);
}

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

// letters and digits only, Latin in lower case: "Always full" = "always_full" = "alwaysfull"
static std::string norm(const std::string& s) {
    std::string o;
    for (unsigned char ch : s)
        if (ch >= 0x80) o.push_back((char)ch);
        else if (isalnum(ch)) o.push_back((char)tolower(ch));
    return o;
}

bool cheats_parse(int i, const std::string& s0, float& v) {
    const CheatDef& d = g_cheat_defs[i];
    std::string s = trim(s0);
    const std::string n = norm(s);
    if (n == "default") {
        v = d.def;
        return true;
    }
    if (d.type == CHEAT_TOGGLE) {
        if (n == "on" || n == "true" || n == "yes") { v = 1; return true; }
        if (n == "off" || n == "false" || n == "no") { v = 0; return true; }
    }
    if (d.type == CHEAT_LIST)
        for (int k = 0; k < choice_count(d.choices_en); k++)
            if (n == norm(d.choices_en[k]) || n == norm(d.choices_ru[k])) {
                v = cheats_choice_value(i, k);   // 06.12.2026 (S107): Fire speed's x7 is 7
                return true;
            }
    const CheatEdge* oe = own_end(i);   // 14.12.2026 (S131): a finer row's end by its name ("No damage" - 0)
    if (oe && (n == norm(oe->en) || n == norm(oe->ru))) {
        v = d.lo;
        return true;
    }
    if (d.pct < 0 && !s.empty() && (s[0] == 'x' || s[0] == 'X')) {   // (S131) a multiplier as shown: "x1.5" - 150
        const std::string m = trim(s.substr(1));
        char* end = nullptr;
        const double x = strtod(m.c_str(), &end);
        if (m.empty() || end == m.c_str() || *end || !std::isfinite(x)) return false;
        v = (float)(x / -(double)d.pct);
        return true;
    }
    if (!s.empty() && s.back() == '%') s = trim(s.substr(0, s.size() - 1));   // a percent slider: "35%"
    if (s.empty()) return false;
    char* end = nullptr;
    const double x = strtod(s.c_str(), &end);
    if (end == s.c_str() || *end || !std::isfinite(x)) return false;
    v = (float)x;
    return true;
}

static std::string lower(std::string s) {
    for (char& ch : s) ch = (char)tolower((unsigned char)ch);
    return s;
}

int cheats_find(const std::string& key) {
    std::string k = lower(trim(key));
    if (k.rfind("cheat.", 0) != 0) k = "cheat." + k;
    return key_index(k);
}

static int edit_distance(const std::string& a, const std::string& b) {
    std::vector<int> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++) row[j] = (int)j;
    for (size_t i = 1; i <= a.size(); i++) {
        int diag = row[0];
        row[0] = (int)i;
        for (size_t j = 1; j <= b.size(); j++) {
            const int up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diag + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diag = up;
        }
    }
    return row[b.size()];
}

std::vector<std::string> cheats_close(const std::string& key) {
    std::string k = lower(trim(key));
    if (k.rfind("cheat.", 0) == 0) k = k.substr(6);
    std::vector<std::pair<int, std::string>> c;
    for (int i = 0; i < CHEAT_COUNT; i++) {
        const std::string id = g_cheat_defs[i].key + 6;   // without "cheat."
        int dist = edit_distance(k, id);
        if (!k.empty() && (id.find(k) != std::string::npos || k.find(id) != std::string::npos)) dist = std::min(dist, 1);
        if (dist <= std::max(2, (int)id.size() / 3)) c.push_back({dist, g_cheat_defs[i].key});
    }
    std::sort(c.begin(), c.end());
    std::vector<std::string> out;
    for (size_t i = 0; i < c.size() && i < 5; i++) out.push_back(c[i].second);
    return out;
}

// ---------------------------------------------------------------- presets (12.11.2026, S41; see cheats.h)
const char* const kPresetBefore = "Before the last load";

fs::path cheats_user_cfg(const CheatsFile& c) { return c.path.empty() ? fs::path() : c.path.parent_path() / L"dc_user.cfg"; }

int preset_part(const std::string& key) {
    if (key.empty() || key[0] == '#' || key[0] == ';' || key.find_first_of(" \t[]") != std::string::npos) return 0;
    if (key == "version" || key == "pad.device" || key.rfind("boot.", 0) == 0 || key.rfind("cheat.", 0) == 0) return 0;
    if (key.rfind("bind.", 0) == 0 || key.rfind("inp.", 0) == 0 || key.rfind("pad.", 0) == 0) return PRESET_CONTROLS;
    return PRESET_SETTINGS;
}

// (S126, MODES_SPEC 4) the keys of dc_user.cfg the game and all its modes share: never in a mode's file (cheats.h)
bool preset_common_key(const std::string& key) {
    static const char* const kCommon[] = {"ui.lang", "scr.mode", "scr.res", "ra.notify", "gfx.autolow", "cheats.preset"};
    for (const char* k : kCommon)
        if (key == k) return true;
    return false;
}

std::vector<std::string> presets_list(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        std::error_code e2;
        if (!it->is_regular_file(e2) || _wcsicmp(p.extension().wstring().c_str(), L".cfg") != 0) continue;
        out.push_back(path_u8(p.stem()));
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

// the lines of dc_user.cfg of those parts: key, value - the last line of a key wins (as the game reads it), the file's order
static void cfg_take(const std::vector<std::string>& ls, int parts, CheatPreset& p) {
    std::map<std::string, size_t> at;
    for (const std::string& l : ls) {
        std::string v;
        const std::string k = line_key(l, &v);
        const int part = preset_part(k) & parts;
        if (!part) continue;
        auto& list = part == PRESET_SETTINGS ? p.settings : p.controls;
        auto it = at.find(k);
        if (it != at.end()) {
            list[it->second].second = v;
        } else {
            at[k] = list.size();
            list.push_back({k, v});
        }
    }
    if (!p.settings.empty()) p.parts |= PRESET_SETTINGS;
    if (!p.controls.empty()) p.parts |= PRESET_CONTROLS;
}

static int read_cfg(const fs::path& p, Bytes& b) {   // the game or an antivirus may hold it a moment: a few tries
    int r = read_now(p, b);
    for (int k = 0; r < 0 && k < 5; k++) {
        Sleep(10);
        r = read_now(p, b);
    }
    return r;
}

bool preset_take(const CheatsFile& c, int parts, CheatPreset& p, std::string& err) {
    p = CheatPreset();
    if (parts & PRESET_CHEATS) {
        for (int i = 0; i < CHEAT_COUNT; i++) p.cheats.push_back({g_cheat_defs[i].key, c.v[i]});
        p.parts |= PRESET_CHEATS;
    }
    if (parts & (PRESET_SETTINGS | PRESET_CONTROLS)) {
        Bytes b;
        const fs::path src = c.mode ? c.path : cheats_user_cfg(c);   // (S126) a mode: the settings lines of its own file
        const int r = read_cfg(src, b);
        if (r < 0) {
            err = path_u8(src.filename()) + " is busy (another program has it open)";
            return false;
        }
        // none: the game not started yet (a mode: no settings of its own yet); a mode has no controls
        if (r > 0) cfg_take(split_lines(b), parts & (c.mode ? PRESET_SETTINGS : PRESET_SETTINGS | PRESET_CONTROLS), p);
        if (c.mode) {   // (S126) the settings all modes share are the player's: never a mode's
            p.settings.erase(std::remove_if(p.settings.begin(), p.settings.end(), [](const auto& kv) { return preset_common_key(kv.first); }),
                             p.settings.end());
            if (p.settings.empty()) p.parts &= ~PRESET_SETTINGS;
        }
    }
    return true;
}

bool preset_read(const fs::path& file, CheatPreset& p, std::string& err) {
    p = CheatPreset();
    Bytes b;
    if (!read_file(file, b)) {
        err = "cannot read " + path_u8(file);
        return false;
    }
    int part = 0, version = 1;
    std::vector<std::string> cfg;   // the lines of [settings] and [controls]: taken as dc_user.cfg's
    std::map<std::string, size_t> at;
    for (const std::string& l : split_lines(b)) {
        if (!l.empty() && l[0] == '[') {
            part = l == "[cheats]" ? PRESET_CHEATS : l == "[settings]" ? PRESET_SETTINGS : l == "[controls]" ? PRESET_CONTROLS : -1;
            if (part == PRESET_CHEATS) p.parts |= PRESET_CHEATS;   // an empty [cheats]: every cheat at its default
            continue;
        }
        std::string v;
        const std::string k = line_key(l, &v);
        if (k.empty()) continue;
        if (part == 0) {
            if (k == "version") version = atoi(v.c_str());
        } else if (part == PRESET_CHEATS) {
            if (k.rfind("cheat.", 0) != 0) continue;
            const float f = (float)atof(v.c_str());
            auto it = at.find(k);
            if (it != at.end()) {
                p.cheats[it->second].second = f;
            } else {
                at[k] = p.cheats.size();
                p.cheats.push_back({k, f});
            }
        } else if (part > 0 && preset_part(k) == part) {   // a key of the other part, or one never in a preset: not taken
            cfg.push_back(l);
        }
    }
    if (version > 1) {
        p = CheatPreset();
        err = strfmt("a preset of a newer studio (version %d)", version);
        return false;
    }
    cfg_take(cfg, PRESET_SETTINGS | PRESET_CONTROLS, p);
    if (!p.parts) {
        err = "not a preset: no [cheats], [settings] or [controls]";
        return false;
    }
    return true;
}

// a file written whole: <file>.tmp, then put in place in one step (as cheats_save: the game or an antivirus may hold it a moment)
static bool put_file(const fs::path& path, const std::string& t, std::string& err) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += L".tmp";
    FILE* f = _wfopen(tmp.wstring().c_str(), L"wb");
    if (!f) {
        err = "cannot write " + path_u8(tmp);
        return false;
    }
    bool ok = fwrite(t.data(), 1, t.size(), f) == t.size() && fflush(f) == 0 && _commit(_fileno(f)) == 0;
    if (fclose(f) != 0) ok = false;
    for (int k = 0; ok && k < 10; k++) {
        if (MoveFileExW(tmp.wstring().c_str(), path.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        Sleep(10);
    }
    fs::remove(tmp, ec);
    err = "cannot write " + path_u8(path);
    return false;
}

bool preset_write(const fs::path& file, const CheatPreset& p, std::string& err) {
    std::string t = "version=1\r\n";
    if (p.parts & PRESET_CHEATS) {
        t += "[cheats]\r\n";
        for (auto& kv : p.cheats) t += kv.first + "=" + num4(kv.second) + "\r\n";
    }
    if (p.parts & PRESET_SETTINGS) {
        t += "[settings]\r\n";
        for (auto& kv : p.settings) t += kv.first + "=" + kv.second + "\r\n";
    }
    if (p.parts & PRESET_CONTROLS) {
        t += "[controls]\r\n";
        for (auto& kv : p.controls) t += kv.first + "=" + kv.second + "\r\n";
    }
    return put_file(file, t, err);
}

bool preset_apply_cfg(const fs::path& cfg, const CheatPreset& p, int parts, int& changed, std::string& err) {
    changed = 0;
    Bytes b;
    const int r = read_cfg(cfg, b);
    if (r < 0) {
        err = "dc_user.cfg is busy (another program has it open)";
        return false;
    }
    if (r == 0) {
        err = "the game has no dc_user.cfg yet: start it once";
        return false;
    }
    const std::string old(b.begin(), b.end());
    const bool bom = old.size() >= 3 && (uint8_t)old[0] == 0xEF && (uint8_t)old[1] == 0xBB && (uint8_t)old[2] == 0xBF;
    const bool crlf = old.find("\r\n") != std::string::npos || old.find('\n') == std::string::npos;
    const bool end_nl = !old.empty() && old.back() == '\n';
    std::map<std::string, std::string> want;
    std::vector<std::string> order;   // the preset's keys in its order: the ones not in the file go at the end so
    auto add = [&](const std::vector<std::pair<std::string, std::string>>& v, int part) {
        if (!(parts & p.parts & part)) return;
        for (auto& kv : v)
            if (preset_part(kv.first) == part && want.emplace(kv.first, kv.second).second) order.push_back(kv.first);
    };
    add(p.settings, PRESET_SETTINGS);
    add(p.controls, PRESET_CONTROLS);
    std::vector<std::string> ls = split_lines(b);
    std::set<std::string> seen, diff;
    for (std::string& l : ls) {
        std::string v;
        const std::string k = line_key(l, &v);
        auto it = want.find(k);
        if (it == want.end()) continue;
        seen.insert(k);
        if (v != it->second) {
            l = k + "=" + it->second;
            diff.insert(k);
        }
    }
    for (const std::string& k : order)
        if (!seen.count(k)) {
            ls.push_back(k + "=" + want[k]);
            diff.insert(k);
        }
    changed = (int)diff.size();
    if (!changed) return true;
    std::string t = bom ? std::string("\xEF\xBB\xBF") : std::string();
    for (size_t i = 0; i < ls.size(); i++) {
        t += ls[i];
        if (i + 1 < ls.size() || end_nl) t += crlf ? "\r\n" : "\n";
    }
    return put_file(cfg, t, err);
}

// (S126) see cheats.h
bool preset_apply_mode(const fs::path& cfg, const CheatPreset& p, int& changed, int& skipped, std::string& err) {
    changed = skipped = 0;
    CheatPreset q;
    for (const auto& kv : p.settings) {
        if (preset_common_key(kv.first)) skipped++;
        else if (preset_part(kv.first) == PRESET_SETTINGS) q.settings.push_back(kv);
    }
    if (q.settings.empty()) return true;
    q.parts = PRESET_SETTINGS;
    Bytes b;
    const int r = read_cfg(cfg, b);
    if (r < 0) {
        err = path_u8(cfg.filename()) + " is busy (another program has it open)";
        return false;
    }
    if ((r == 0 || b.empty()) && !put_file(cfg, "version=1\r\n", err)) return false;   // the format of dc_cheats.cfg: its version line first
    return preset_apply_cfg(cfg, q, PRESET_SETTINGS, changed, err);
}

bool game_running_in(const fs::path& dir) {
    if (dir.empty()) return false;
    std::error_code ec;
    std::wstring want = fs::absolute(dir, ec).lexically_normal().wstring();
    while (!want.empty() && (want.back() == L'\\' || want.back() == L'/')) want.pop_back();
    want += L'\\';
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof pe;
    bool hit = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !hit; ok = Process32NextW(snap, &pe)) {
        if (pe.th32ProcessID == GetCurrentProcessId()) continue;
        if (_wcsicmp(pe.szExeFile, L"DinoCrisisME.exe") != 0 && _wcsicmp(pe.szExeFile, L"psx-runtime-hle.exe") != 0) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!h) continue;
        wchar_t buf[1024];
        DWORD n = 1024;
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
            const std::wstring got = fs::path(std::wstring(buf, n)).lexically_normal().wstring();
            hit = got.size() > want.size() && _wcsnicmp(got.c_str(), want.c_str(), want.size()) == 0;
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    return hit;
}

void* cheats_probe_start(const fs::path& exe, const std::wstring& args) {
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const std::wstring cwd = exe.parent_path().wstring();
    if (!CreateProcessW(exe.wstring().c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.c_str(), &si, &pi))
        return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

void cheats_probe_stop(void* proc) {
    if (!proc) return;
    TerminateProcess((HANDLE)proc, 0);
    WaitForSingleObject((HANDLE)proc, 3000);
    CloseHandle((HANDLE)proc);
}

}  // namespace dc
