// The program's tables edited (02.11.2026, STUDIO_REVIEW_1101 4.2.18): Items and Door scenes of SLUS_009.22, Dinosaurs of the
// stage of STn.BIN. Every cell the build writes (placement.cpp apply_exe, apply_roster) is a field: numbers within their range,
// lists by name (texts of the program, rooms, actions, scene files, flags); a cell unlike the game's is tinted and has a small
// reset beside it. A settled change is a step of the one history (ui_history.cpp). Save to mods and Save all write only the
// entries and fields unlike the game's (the build merges them onto the game's file), then Convert all. The columns that matter
// are in view, the rest under More columns. Checks: --table-cell, --table-more, --table-edit-probe.
// 02.11.2026 (4.2.18 rest, b2b_tables): Save merges into the file as it is on disk (the modder's own keys and entries stay);
// a step clicked in History opens its table at its row (marked); Items show Stack and Effect by what the program does with a
// and b. Checks: --table-merge-probe, --table-hist-probe.
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

#include "i18n.h"
#include "iface_map.h"   // (S187) the items' icons
#include "placement.h"
#include "script.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

// 02.11.2026 (4.2.18 rest, b2b_tables): TC_STACK and TC_EFFECT name a raw field by what the program does with it (Stack: byte 1
// of a, Effect: b of a healing item); the raw field stays under More columns
// 08.11.2026 (review 4.4): TC_DIGITS - a code's digits (as many as the game compares), TC_WHERE - words only (the code's stages)
enum TcType { TC_RO, TC_U8, TC_U16, TC_S16, TC_HEX, TC_NAME, TC_XYZ, TC_TEXT, TC_ROOM, TC_FLAG, TC_PLACE, TC_TURN, TC_ACTION, TC_FILE, TC_STACK, TC_EFFECT,
              TC_DIGITS, TC_WHERE };
struct TabCol {
    const char* key;               // the build's key (TC_PLACE: x, y, z)
    const char *en, *ru;           // the header
    const char *tip_en, *tip_ru;   // its tooltip
    int t;
    bool more;                     // under More columns
    float w;                       // 0: stretch
};

constexpr const char* kRaw = "A value of the game's record, not decoded yet";
constexpr const char* kRawRu = "Значение записи игры, пока не разобрано";

const TabCol kItemCols[] = {
    {"name_text", "Name", "Имя", "A text of the program by number (its words: All texts)", "Текст программы по номеру (его слова: Все тексты)", TC_TEXT, false, 0},
    {"short_text", "Short text", "Краткий текст", "A second text of the item (Shotgun: Shotgun Model PA3)", "Второй текст предмета (Shotgun: Shotgun Model PA3)",
     TC_TEXT, false, 0},
    {"description_text", "Description", "Описание", "A text of the program by number", "Текст программы по номеру", TC_TEXT, false, 0},
    // 02.11.2026 (4.2.18 rest, b2b_tables): byte 1 of a is the most of the item in one bag cell (the bag's merge at 0x8006FF58 joins
    // cells of one item up to it); b of a healing item is what Use does (0x8006BCD4, the handler 1 of the table 0x800A5FA4 that
    // the low 4 bits of byte 0 pick); full health is 1200, or 2400 with 600 for "Heals 300" (G+0x9AA8, the title's difficulty)
    {"a", "Stack", "Стопка", "The most of it in one bag cell (ammo: rounds); weapons and keys: 0. Byte 1 of a",
     "Сколько в одной ячейке сумки (патроны - штук); у оружия и ключей 0. Байт 1 поля a", TC_STACK, false, 64},
    {"b", "Effect", "Эффект", "What Use does (b). Full health: 1200, or 2400 by the difficulty (then Heals 300 heals 600)",
     "Что делает «Использовать» (b). Полное здоровье: 1200 или 2400 по сложности (тогда «Лечит 300» лечит 600)", TC_EFFECT, false, 120},
    {"a", "a", "a", "Byte 0: its low 4 bits pick what Use runs (1: Effect); byte 1: Stack", "Байт 0: младшие 4 бита - что запускает «Использовать» (1: Эффект); байт 1: Стопка",
     TC_U16, true, 70},
    {"b", "b", "b", "Healing items: Effect; key items (a = 1): the flag of bank 11 that holds it; others not decoded yet",
     "Лечебные: Эффект; ключевые (a = 1): флаг банка 11, которым игра его держит; у остальных пока не разобрано", TC_U8, true, 60},
    {"class", "Class", "Класс", kRaw, kRawRu, TC_U8, true, 60},
};
// 02.11.2026 (b2 fixes, finding 22): a place is three short numbers - a fixed width (kPlaceW); the words (a name, a death flag)
// take the rest
constexpr float kPlaceW = 180;
const TabCol kDoorCols[] = {
    // 15.12.2026 (S148, the player: "keep Dinosaurs of the stage and Door scenes, but take out everything extra in them: only what
    // the user really needs and can change"): the scene's name is its label (shown, not changed: the build's key), its camera in
    // sight, the raw values (Model A, Model B, Model B x) gone - nothing under More columns
    {"name", "Name", "Имя", "The scene's name in the program (its label: not changed here)", "Имя сцены в программе (подпись: здесь не меняется)", TC_NAME, false, 0},
    {"handler", "Action", "Действие", "The program's code that plays the scene", "Код программы, который играет сцену", TC_ACTION, false, 140},
    {"file", "File", "Файл", "The scene's file: its door model and motions", "Файл сцены: модель двери и движения", TC_FILE, false, 130},
    // 02.11.2026 (4.2.22): places in metres, up positive - the one position field (the game: mm, Y down)
    {"regina", "Regina (m)", "Регина (м)", "Her place in the scene: X, height, Z", "Её место в сцене: X, высота, Z", TC_XYZ, false, kPlaceW},
    {"camera_eye", "Camera eye (m)", "Глаз камеры (м)", "Where the scene's camera stands: X, height, Z", "Где стоит камера сцены: X, высота, Z", TC_XYZ, false, kPlaceW},
    {"camera_target", "Camera target (m)", "Цель камеры (м)", "Where the scene's camera looks: X, height, Z", "Куда смотрит камера сцены: X, высота, Z", TC_XYZ, false, kPlaceW},
};
const TabCol kRosterCols[] = {
    {"room", "Room", "Комната", "Where it waits: a room of the stage", "Где он ждёт: комната этапа", TC_ROOM, false, 150},
    {"x", "Place (m)", "Место (м)", "X, height, Z in metres (the game: mm, Y down)", "X, высота, Z в метрах (в игре: мм, Y вниз)", TC_PLACE, false, kPlaceW},
    {"rotation", "Turn (°)", "Поворот (°)", "", "", TC_TURN, false, 84},   // 02.11.2026 (b2 fixes, finding 20): one spelling
    {"hp", "HP", "HP", "0: by its kind", "0: по виду", TC_S16, false, 70},
    // 15.12.2026 (S148, the player: "...only what the user really needs and can change"): where it waits, its place, its turn, its
    // health; its death flag (the game's link to the flags), the raw values, the index and the empty records - gone
};

// 08.11.2026 (review 4.4): the codes of keypads and safes (placement.cpp code_rows)
const TabCol kCodeCols[] = {
    {"digits", "Code", "Код", "The digits the game takes. The note in the game that tells the code is a text: change it too (Texts)",
     "Цифры, которые принимает игра. Записка в игре, где сказан код, - текст: поменяй и её (Тексты)", TC_DIGITS, false, 110},
    {"where", "Stages", "Этапы", "The stage files that hold it (the same rooms later in the story): the build writes it into each.\nRooms after them: the keypads that take it",
     "Файлы этапов, где он лежит (те же комнаты дальше по сюжету): сборка пишет его в каждый.\nКомнаты после них: панели, которые его берут", TC_WHERE, false, 0},
};

const TabCol* tab_cols(Kind k, int& n) {
    if (k == K_CODES) { n = (int)(sizeof kCodeCols / sizeof kCodeCols[0]); return kCodeCols; }
    if (k == K_EXE_ITEMS) { n = (int)(sizeof kItemCols / sizeof kItemCols[0]); return kItemCols; }
    if (k == K_EXE_DOORS) { n = (int)(sizeof kDoorCols / sizeof kDoorCols[0]); return kDoorCols; }
    n = (int)(sizeof kRosterCols / sizeof kRosterCols[0]);
    return kRosterCols;
}

// the actions the program names (placement.cpp exe_door_scenes_json, handler_name)
const struct { uint32_t a; const char *en, *ru; } kActions[] = {
    {0x8007BB08, "push", "толкнуть"}, {0x8007B68C, "pull", "потянуть"}, {0x8007B22C, "slide left", "сдвинуть влево"},
    {0x8007B254, "slide right", "сдвинуть вправо"}, {0x8007C520, "open", "открыть"}, {0x8007C998, "close", "закрыть"},
    {0x8007D060, "up", "вверх"}, {0x8007D088, "down", "вниз"}, {0x8007D0B0, "up 2", "вверх 2"}, {0x8007D0D8, "down 2", "вниз 2"},
    {0x8007ABD8, "stairs up", "ступени вверх"}, {0x8007ADD8, "stairs down", "ступени вниз"}, {0x8007D8EC, "ladder up", "лестница вверх"},
    {0x8007D964, "ladder down", "лестница вниз"}};

typedef std::vector<std::pair<int64_t, std::string>> Opts;
struct Action { uint32_t a = 0; const char* en = nullptr; const char* ru = nullptr; std::string like; };
std::vector<std::string> s_texts;   // the program's main texts, one line each
std::vector<std::string> s_texts_raw;   // 08.11.2026 (S18, D11): the same with their lines and codes (a cell's tooltip)
std::vector<Action> s_actions;      // the named ones, then the others the game's scenes use
std::map<int, std::string> s_files; // a scene file's number -> its file on the disc
Opts s_text_opts, s_file_opts, s_action_opts;
int s_action_lang = -1;
std::map<int, Opts> s_room_opts;    // by stage

uint32_t exe_off(uint32_t a) { return 0x800 + (a - exe().addr); }

std::string lower_ascii(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

// a text on one line (08.11.2026, S18, D11: a new line - a pilcrow, as in All texts; " / " read as the font's slash; the font's {#70} a space, {#76} &); 02.11.2026 (b2 fixes, finding 24): {#66} the opening
// quote (the closing one is the font's "), {#83} {#84} brackets ("Digital Disc Key{#83}DDK{#84}"), {#63} the ellipsis (room.cpp)
// 02.11.2026 (4.2 rest, b2b_wording, finding 24): every code the game's texts use, as the sign the font's image draws for it
// (font_signs, room.cpp): also {#75} /, {#81} a triangle, {#86}-{#88} alpha, beta, gamma; {#70} is + ("Shotgun+Stock"), not a space
std::string one_line(const std::string& s) {
    std::string o;
    for (char c : s) o += c == '\n' ? std::string(" \xC2\xB6 ") : std::string(1, c);
    return font_signs(o);
}

// a scene's name for reading: without the spaces that pad it to 8 (the cell keeps them)
std::string scene_name(const std::string& s) {
    return s.substr(0, s.find_last_not_of(' ') + 1);
}

void center_text(const char* s) {
    ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (av.x - ts.x) * 0.5f, ImGui::GetCursorPosY() + av.y * 0.45f));
    ImGui::TextDisabled("%s", s);
}

bool read_json(const fs::path& p, json& j, std::string& err) {
    Bytes b;
    if (!read_file(p, b)) { err = "cannot read"; return false; }
    try {
        j = json::parse(b.begin(), b.end());
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

// where the build reads a table's json (convert.cpp convert_all: other\SLUS_009\, other\STn\)
fs::path tab_json(const fs::path& work, Kind k, const std::string& file) {
    if (k == K_CODES) return work / "other" / "codes.json";   // 08.11.2026 (review 4.4): one file, the build reads it for every STn.BIN
    const fs::path d = work / "other" / u8path(k == K_ROSTER ? file.substr(0, file.find('.')) : std::string("SLUS_009"));
    return d / (k == K_EXE_ITEMS ? "items.json" : k == K_EXE_DOORS ? "door_scenes.json" : "roster.json");
}

// the records as the build's keys, read from a file's bytes (placement.cpp exe_items_json, exe_door_scenes_json, roster_json
// read the same places of the game's)
json items_rows(const Bytes& f) {
    json rows = json::array();
    for (uint32_t i = 0; i < 0x70; i++) {
        const uint32_t o = exe_off(0x800A576Cu + 12u * i);
        if ((size_t)o + 12 > f.size()) break;
        const uint8_t* r = &f[o];
        rows.push_back({{"a", (int)le16(r)}, {"b", (int)r[2]}, {"class", (int)r[3]}, {"name_text", (int)le16(r + 4)},
                        {"short_text", (int)le16(r + 6)}, {"description_text", (int)le16(r + 8)}});
    }
    return rows;
}

json door_rows(const Bytes& f) {
    json rows = json::array();
    for (uint32_t i = 0; i < 160; i++) {
        const uint32_t o = exe_off(0x800A87D0u + 40u * i), fo = exe_off(0x800AA0D0u + 2u * i);
        if ((size_t)o + 40 > f.size() || (size_t)fo + 2 > f.size()) break;
        const uint8_t* r = &f[o];
        char nm[9] = {};
        memcpy(nm, r + 0x20, 8);
        for (auto& ch : nm) if (ch && (ch < 32 || ch > 126)) ch = '?';
        auto v3 = [&](int at) { return json::array({(int)s16(r + at), (int)s16(r + at + 2), (int)s16(r + at + 4)}); };
        rows.push_back({{"name", std::string(nm)}, {"model_a", strfmt("%08X", le32(r))}, {"model_b", strfmt("%08X", le32(r + 4))},
                        {"handler", strfmt("%08X", le32(r + 8))}, {"model_b_x", (int)s16(r + 0x0C)}, {"camera_target", v3(0x0E)},
                        {"camera_eye", v3(0x14)}, {"regina", v3(0x1A)}, {"file", (int)le16(&f[fo])}});
    }
    return rows;
}

// a row per record of every variant (row = variant * 10 + record)
json roster_rows(const Bytes& ovl, int stage, const std::vector<uint32_t>& offs, std::vector<char>* empty) {
    json rows = json::array();
    if (empty) empty->clear();
    for (uint32_t off : offs)
        for (uint32_t i = 0; i < 10; i++) {
            if ((size_t)off + 24 * (i + 1) > ovl.size()) return json::array();
            const uint8_t* b = &ovl[off + i * 24];
            rows.push_back({{"index", (int)b[0]}, {"room", room_code((stage << 8) | b[1])}, {"death_flag", (int)b[2]}, {"state", (int)b[3]},
                            {"x", (int)s16(b + 4)}, {"y", (int)s16(b + 6)}, {"z", (int)s16(b + 8)}, {"hp", (int)s16(b + 10)},
                            {"rotation", (int)s16(b + 12)}, {"ai_e", (int)s16(b + 14)}, {"ai_10", (int)s16(b + 16)}, {"ai_12", (int)s16(b + 18)},
                            {"ai_14", (int)b[20]}});
            if (empty) empty->push_back(!std::any_of(b + 1, b + 0x16, [](uint8_t v) { return v != 0; }));
        }
    return rows;
}

int room_low(const std::string& s) {
    std::string u = upper(s);
    if (u.rfind("ST", 0) == 0) u = u.substr(2);
    return (int)(strtol(u.c_str(), nullptr, 16) & 0xFF);
}

void lists_clear() {
    s_texts.clear();
    s_texts_raw.clear();
    s_actions.clear();
    s_files.clear();
    s_text_opts.clear();
    s_file_opts.clear();
    s_action_opts.clear();
    s_action_lang = -1;
    s_room_opts.clear();
}

void lists_texts() {
    if (!s_texts.empty()) return;
    const json j = exe_texts_json();
    for (auto& p : j["pools"])
        if (p.value("pool", std::string()) == "main")
            for (auto& t : p["texts"]) {
                s_texts.push_back(one_line(t.value("text", std::string())));
                s_texts_raw.push_back(t.value("text", std::string()));
            }
    for (size_t i = 0; i < s_texts.size(); i++) s_text_opts.push_back({(int64_t)i, strfmt("%d  %s", (int)i, s_texts[i].c_str())});
}

// the scene files: the number of each door file of the disc in the program's file table (0x80099310, 12 bytes each, the lba
// first: ui_mods.cpp mods_of_door), then the numbers the game's scenes use that are none of them; the actions: the named ones,
// then each other code a scene of the game uses (by the first such scene)
void lists_doors(const std::vector<DiscFile>& files, const json& game) {
    if (!s_actions.empty()) return;
    const ExeImage& x = exe();
    std::map<uint32_t, const DiscFile*> by_lba;
    for (const DiscFile& f : files)
        if (f.cat == "doors") by_lba[f.lba] = &f;
    std::set<std::string> named;
    for (int n = 0; n < 1024; n++) {
        const uint32_t e = 0x80099310u + 12u * n;
        if (!x.has(e, 4)) break;
        auto it = by_lba.find(x.u32(e));
        if (it == by_lba.end() || named.count(it->second->name)) continue;
        named.insert(it->second->name);
        s_files[n] = it->second->name;
    }
    for (auto& r : game) {
        const int n = r.value("file", 0);
        if (!s_files.count(n)) s_files[n] = strfmt("#%d", n);
    }
    for (auto& kv : s_files) s_file_opts.push_back({kv.first, strfmt("%s  (%d)", kv.second.c_str(), kv.first)});
    std::stable_sort(s_file_opts.begin(), s_file_opts.end(), [](const Opts::value_type& a, const Opts::value_type& b) { return a.second < b.second; });
    for (auto& a : kActions) s_actions.push_back({a.a, a.en, a.ru, std::string()});
    for (auto& r : game) {
        const uint32_t h = (uint32_t)strtoul(r.value("handler", std::string("0")).c_str(), nullptr, 16);
        if (std::none_of(s_actions.begin(), s_actions.end(), [&](const Action& a) { return a.a == h; }))
            s_actions.push_back({h, nullptr, nullptr, scene_name(r.value("name", std::string()))});
    }
}

std::string action_label(uint32_t a) {
    for (const Action& x : s_actions)
        if (x.a == a) return x.en ? std::string(T(x.en, x.ru)) : x.like.empty() ? strfmt("%08X", a) : strfmt(T("%08X (like %s)", "%08X (как %s)"), a, x.like.c_str());
    return strfmt("%08X", a);
}

const Opts& action_opts() {
    if (s_action_lang != g_lang) {
        s_action_opts.clear();
        for (const Action& x : s_actions) s_action_opts.push_back({(int64_t)x.a, action_label(x.a)});
        s_action_lang = g_lang;
    }
    return s_action_opts;
}

std::string text_label(int i) { return i >= 0 && i < (int)s_texts.size() ? s_texts[i] : strfmt("#%d", i); }

std::string file_label(int n) {
    auto it = s_files.find(n);
    return it != s_files.end() ? it->second : strfmt("#%d", n);
}

int num_of(const json& r, const char* k) { return r.contains(k) && r[k].is_number() ? r[k].get<int>() : 0; }
std::string str_of(const json& r, const char* k) { return r.contains(k) && r[k].is_string() ? r[k].get<std::string>() : std::string(); }

// 02.11.2026 (4.2.18 rest, b2b_tables): a healing item - Use runs 0x8006BCD4 for it (the low 4 bits of byte 0 are 1) and it is
// among the healing items (parts and key items run the same code, but their b is not an effect)
bool heal_row(int r, const json& row) { return (num_of(row, "a") & 0x0F) == 1 && item_group(r) == kItemHeal; }

// what Use does with a healing item by its b (0x8006BCD4): 0 stops the bleeding (bit 4 of G+0x1BFC), 1 adds 300 (600 at full
// health 2400), 2 fills the health, 3 fills it and stops the bleeding; 4 and more - nothing (Resuscitation works at death, by its
// number: 0x8004874C)
std::string effect_label(int b) {
    switch (b) {
    case 0: return T("Stops bleeding", "Останавливает кровь");
    case 1: return T("Heals 300", "Лечит 300");
    case 2: return T("Full health", "Лечит полностью");
    case 3: return T("Full health, stops bleeding", "Лечит полностью и останавливает кровь");
    default: return T("Nothing from the menu", "Из меню - ничего");
    }
}

// 02.11.2026 (4.2 rest, b2b fixes): the same in the cell, short (the column of 5 rows in 112 was 300 px wide); its tooltip and
// the list it opens keep effect_label
std::string effect_short(int b) {
    switch (b) {
    case 0: return T("Stops bleeding", "Унимает кровь");
    case 1: return "+300";
    case 2: return T("Full", "Полное");
    case 3: return T("Full + stops bleeding", "Полное + унимает кровь");
    default: return "-";
    }
}

Opts s_effect_opts;
int s_effect_lang = -1;
const Opts& effect_opts() {
    if (s_effect_lang != g_lang) {
        s_effect_opts.clear();
        for (int b = 0; b <= 4; b++) s_effect_opts.push_back({b, effect_label(b)});
        s_effect_lang = g_lang;
    }
    return s_effect_opts;
}

// a named column's value written into its raw field (Stack: byte 1 of a; Effect: b) - the field and the checks use it alike
void put_part(json& row, int t, int v) {
    if (t == TC_STACK) row["a"] = (num_of(row, "a") & 0xFF) | ((v & 0xFF) << 8);
    else if (t == TC_EFFECT) row["b"] = v & 0xFF;
}

// the build's keys of a table's entries (an entry's other keys are the modder's: kept on Save)
const std::vector<std::string>& tab_fields(Kind k) {
    static const std::vector<std::string> items = {"a", "b", "class", "name_text", "short_text", "description_text"};
    static const std::vector<std::string> doors = {"name", "model_a", "model_b", "handler", "model_b_x", "camera_target", "camera_eye", "regina", "file"};
    static const std::vector<std::string> roster = {"room", "death_flag", "state", "x", "y", "z", "hp", "rotation", "ai_e", "ai_10", "ai_12", "ai_14"};
    static const std::vector<std::string> codes = {"digits"};
    return k == K_CODES ? codes : k == K_EXE_ITEMS ? items : k == K_EXE_DOORS ? doors : roster;
}

// a cell in words (the reset's tooltip, the name of a step)
std::string cell_text(const json& r, const TabCol& c) {
    switch (c.t) {
    case TC_PLACE: {   // 02.11.2026 (4.2.22): as the one position field shows it
        const int v[3] = {num_of(r, "x"), num_of(r, "y"), num_of(r, "z")};
        return pos_text(v, "xyz");
    }
    case TC_TURN: return strfmt("%.2f", num_of(r, c.key) * 360.0 / 4096.0);   // 02.11.2026 (b2 fixes, finding 10): as the field
    case TC_XYZ: {
        if (!r.contains(c.key) || !r[c.key].is_array() || r[c.key].size() != 3) return "?";
        const json& j = r[c.key];
        const int v[3] = {j[0].get<int>(), j[1].get<int>(), j[2].get<int>()};
        return pos_text(v, "xyz");   // 02.11.2026 (4.2.22): metres, up positive
    }
    case TC_TEXT: {
        const int i = num_of(r, c.key);
        std::string s = text_label(i);
        if (s.size() > 28) s = s.substr(0, 26) + "...";
        return strfmt("%d %s", i, s.c_str());
    }
    case TC_ROOM: case TC_HEX: case TC_NAME: case TC_DIGITS: case TC_WHERE: return str_of(r, c.key);
    case TC_ACTION: return action_label((uint32_t)strtoul(str_of(r, c.key).c_str(), nullptr, 16));
    case TC_FILE: return file_label(num_of(r, c.key));
    case TC_STACK: return strfmt("%d", (num_of(r, c.key) >> 8) & 0xFF);   // 02.11.2026 (4.2.18 rest)
    case TC_EFFECT: return effect_label(num_of(r, c.key));
    default: return strfmt("%d", num_of(r, c.key));
    }
}

bool same_cell(const json& a, const json& b, const TabCol& c) {
    auto eq = [&](const char* k) { return a.contains(k) == b.contains(k) && (!a.contains(k) || a[k] == b[k]); };
    if (c.t == TC_STACK) return ((num_of(a, c.key) ^ num_of(b, c.key)) & 0xFF00) == 0;   // 02.11.2026 (4.2.18 rest): byte 1 only
    return c.t == TC_PLACE ? eq("x") && eq("y") && eq("z") : eq(c.key);
}

// 02.11.2026 (4.2.18 rest): a cell counts in a step's name where its column applies (Effect: the healing items), and a raw field
// is not counted again when a named column shows its whole change (b of a healing item; a changed in byte 1 only)
bool cell_counts(Kind k, const TabCol* cols, int n, const TabCol& c, int r, const json& before, const json& after) {
    if (c.t == TC_EFFECT) return k == K_EXE_ITEMS && heal_row(r, after);
    if (c.t == TC_STACK || k != K_EXE_ITEMS) return true;
    for (int q = 0; q < n; q++) {
        const TabCol& d = cols[q];
        if ((d.t != TC_STACK && d.t != TC_EFFECT) || strcmp(d.key, c.key) != 0 || same_cell(before, after, d)) continue;
        if (d.t == TC_EFFECT && heal_row(r, after)) return false;
        if (d.t == TC_STACK && ((num_of(before, "a") ^ num_of(after, "a")) & 0xFF) == 0) return false;
    }
    return true;
}

void copy_cell(json& to, const json& from, const TabCol& c) {
    if (c.t == TC_STACK || c.t == TC_EFFECT) {   // 02.11.2026 (4.2.18 rest): only the part the column shows
        put_part(to, c.t, c.t == TC_STACK ? (num_of(from, c.key) >> 8) & 0xFF : num_of(from, c.key));
    } else if (c.t == TC_PLACE) {
        for (const char* k : {"x", "y", "z"})
            if (from.contains(k)) to[k] = from[k];
    } else if (from.contains(c.key)) {
        to[c.key] = from[c.key];
    }
}

std::string row_title(Kind k, int r, const json& row) {
    if (k == K_EXE_ITEMS) {
        const std::string n = item_title(r);
        return n.empty() ? strfmt("#%d", r) : n;
    }
    if (k == K_EXE_DOORS) return strfmt("%d %s", r, scene_name(str_of(row, "name")).c_str());
    if (k == K_CODES) return strfmt("#%d", r);
    return (r >= 10 ? strfmt(T("variant %d #%d", "вариант %d #%d"), r / 10 + 1, r % 10) : strfmt("#%d", r)) + " " + str_of(row, "room");
}

// "Items: Med. Pak S b 1 -> 2"; several cells: their count
std::string step_name(const std::string& title, Kind k, const std::vector<int>& rows, const std::vector<json>& before, const std::vector<json>& after) {
    int n = 0, cells = 0, at = -1;
    const TabCol* cols = tab_cols(k, n);
    const TabCol* one = nullptr;
    for (size_t i = 0; i < rows.size(); i++)
        for (int c = 0; c < n; c++)
            if (!same_cell(before[i], after[i], cols[c]) && cell_counts(k, cols, n, cols[c], rows[i], before[i], after[i])) {
                cells++;
                one = &cols[c];
                at = (int)i;
            }
    // 02.11.2026 (b2b fixes): the column named as every other ("Items: Med. Pak S Effect Heals 300 -> Full health")
    if (cells == 1 && one)
        return title + ": " + row_title(k, rows[at], after[at]) + " " + T(one->en, one->ru) + " " + cell_text(before[at], *one) + " -> " +
               cell_text(after[at], *one);
    if (rows.size() == 1) return title + ": " + row_title(k, rows[0], after[0]) + strfmt(T(" (%d cells)", " (ячеек: %d)"), cells);
    return title + ": " + strfmt(T("%d cells", "ячеек: %d"), cells);
}

// a small reset beside a changed cell: a circular arrow; true - clicked
}  // namespace
bool reset_dot(const std::string& tip) {
    const float h = ImGui::GetFrameHeight(), w = h * 0.8f;
    ImGui::SameLine(0, 2);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton("##rs", ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 col = ImGui::GetColorU32(hov ? ImVec4(1, 0.88f, 0.6f, 1) : ImVec4(1, 0.68f, 0.3f, 1));
    const ImVec2 c(p.x + w * 0.5f, p.y + h * 0.5f);
    const float r = h * 0.22f, a0 = -0.6f, a1 = 3.9f;
    dl->PathArcTo(c, r, a0, a1, 14);
    dl->PathStroke(col, 0, 1.5f);
    const ImVec2 e(c.x + cosf(a0) * r, c.y + sinf(a0) * r), d(sinf(a0), -cosf(a0)), n(cosf(a0), sinf(a0));
    const float s = r * 0.85f;
    dl->AddTriangleFilled(ImVec2(e.x + d.x * s, e.y + d.y * s), ImVec2(e.x + n.x * s * 0.6f, e.y + n.y * s * 0.6f),
                          ImVec2(e.x - n.x * s * 0.6f, e.y - n.y * s * 0.6f), col);
    if (hov) ImGui::SetTooltip("%s", tip.c_str());
    return hit;
}
namespace {

int ascii_only(ImGuiInputTextCallbackData* d) { return d->EventChar < 32 || d->EventChar > 126; }

}  // namespace

std::string App::tab_key_of_sel() const {
    if (!sel_.f) return std::string();
    if (sel_.k == K_EXE_ITEMS) return "items";
    if (sel_.k == K_EXE_DOORS) return "door_scenes";
    if (sel_.k == K_CODES) return "codes";
    const std::string& s = sel_.f->stem;
    if (sel_.k == K_ROSTER && s.size() == 3 && s[0] == 'S' && s[1] == 'T' && s[2] >= '1' && s[2] <= '9') return "roster:" + s;
    return std::string();
}

std::string App::tab_title(const std::string& key) const {
    if (key == "items") return T("Items", "Предметы");
    if (key == "door_scenes") return T("Door scenes", "Сцены дверей");
    if (key == "codes") return T("Codes", "Коды");
    return std::string(T("Dinosaurs ", "Динозавры ")) + key.substr(key.find(':') + 1);
}

void App::tab_read_saved(TabState& t) {
    t.err.clear();
    t.work = set_.mods.empty() ? fs::path() : work_root();
    t.saved = t.game;
    if (t.work.empty()) return;
    const fs::path p = tab_json(t.work, t.k, t.file);
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    if (t.k == K_CODES) {   // 08.11.2026 (review 4.4): the entries' digits over the game's (as apply_codes takes them)
        json j;
        std::string err;
        if (!read_json(p, j, err)) {
            t.err = path_u8(p.filename()) + ": " + err;
            return;
        }
        const auto& rows = code_rows();
        if (j.is_object() && j.contains("codes") && j["codes"].is_array())
            for (const json& e : j["codes"]) {
                if (!e.is_object() || !e.contains("index") || !e["index"].is_number_integer() || !e.contains("digits") || !e["digits"].is_string()) continue;
                const int r = e["index"].get<int>();
                const std::string d = e["digits"].get<std::string>();
                bool ok = r >= 0 && r < (int)rows.size() && r < (int)t.saved.size() && (int)d.size() == rows[r].n;
                for (char c : d) ok &= c >= '0' && c <= '9';
                if (!ok) {
                    t.err = path_u8(p.filename()) + ": " + strfmt("code %d: ?", r);
                    t.saved = t.game;
                    return;
                }
                t.saved[r]["digits"] = d;
            }
        return;
    }
    Bytes b;
    if (t.k == K_ROSTER) {
        const DiscFile* f = disc_.find(t.file);
        if (!f || !disc_.read_file(*f, b)) return;
    } else {
        b = exe().data;
    }
    json j;
    std::string err;
    bool ok = read_json(p, j, err);
    if (ok) ok = t.k == K_ROSTER ? apply_roster(j, b, t.stage, err) : apply_exe(j, t.k == K_EXE_ITEMS ? "items" : "door_scenes", b, err);
    if (!ok) {
        t.err = path_u8(p.filename()) + ": " + err;
        return;
    }
    t.saved = t.k == K_EXE_ITEMS ? items_rows(b) : t.k == K_EXE_DOORS ? door_rows(b) : roster_rows(b, t.stage, t.voff, nullptr);
    if (t.saved.size() != t.game.size()) {
        t.err = path_u8(p.filename()) + ": ?";
        t.saved = t.game;
    }
}

App::TabState* App::tab_get(const std::string& key) {
    auto it = tabs_.find(key);
    if (it != tabs_.end()) {
        TabState& t = it->second;
        const fs::path work = set_.mods.empty() ? fs::path() : work_root();
        if (work != t.work) {   // another mods folder or package: a table without changes follows it
            // 22.12.2026 (S182, the audit): a table with changes not saved follows it too - every field not changed here is the new
            // package's (the table as the package before had it was written over the new one's own values); the changes brought
            // along are one step (tables_history)
            const bool dirty = t.now != t.saved;
            const json was = t.saved;
            tab_read_saved(t);
            if (dirty) {
                for (size_t r = 0; r < t.now.size() && r < was.size() && r < t.saved.size(); r++)
                    for (const std::string& f : tab_fields(t.k))
                        if (t.now[r].contains(f) && was[r].contains(f) && t.saved[r].contains(f) && t.now[r][f] == was[r][f]) t.now[r][f] = t.saved[r][f];
            } else t.now = t.saved;
            t.hist = t.saved;
            t.hist_t = -1;
            t.hist_next = t.now != t.saved ? T("Unsaved changes kept from the other package", "Несохранённые правки из другого пакета") : "";
            auto other = [&](const TabStep& s) { return s.tab == key; };
            tab_undo_.erase(std::remove_if(tab_undo_.begin(), tab_undo_.end(), other), tab_undo_.end());
            tab_redo_.erase(std::remove_if(tab_redo_.begin(), tab_redo_.end(), other), tab_redo_.end());
        }
        return &t;
    }
    if (!disc_.is_open() || !exe().ok()) return nullptr;
    TabState t;
    if (key == "items" || key == "door_scenes") {
        t.k = key == "items" ? K_EXE_ITEMS : K_EXE_DOORS;
        t.file = "SLUS_009.22";
        t.game = t.k == K_EXE_ITEMS ? items_rows(exe().data) : door_rows(exe().data);
        lists_texts();
        if (t.k == K_EXE_DOORS) lists_doors(disc_.files, t.game);
    } else if (key == "codes") {   // 08.11.2026 (review 4.4): a row a code, its digits from the first stage file that has them
        t.k = K_CODES;
        t.file = "SLUS_009.22";   // its leaf in the tree
        std::map<int, Bytes> ovl;
        for (const CodeRow& row : code_rows()) {
            std::string d, where;
            for (const CodeSpot& s : row.spots) {
                if (!ovl.count(s.stage)) {
                    const DiscFile* f = disc_.find(strfmt("ST%d.BIN", s.stage));
                    if (!f || !disc_.read_file(*f, ovl[s.stage])) ovl[s.stage].clear();
                }
                const std::string here = code_at(ovl[s.stage], s, row.n, row.plus1);
                if (here.empty() || (!d.empty() && here != d)) return nullptr;   // another version of the game
                d = here;
                where += (where.empty() ? "" : ", ") + strfmt("ST%d", s.stage);
            }
            t.game.push_back({{"digits", d}, {"n", row.n}, {"where", where}});
        }
    } else if (key.rfind("roster:", 0) == 0) {
        const std::string stem = key.substr(7);
        t.k = K_ROSTER;
        t.file = stem + ".BIN";
        t.stage = stem.size() == 3 && stem[2] >= '1' && stem[2] <= '9' ? stem[2] - '0' : 0;
        const DiscFile* f = t.stage ? disc_.find(t.file) : nullptr;
        Bytes ovl;
        if (!f || !disc_.read_file(*f, ovl)) return nullptr;
        t.voff = roster_offsets(ovl, t.stage);
        if (t.voff.empty()) return nullptr;
        t.game = roster_rows(ovl, t.stage, t.voff, &t.empty);
    } else {
        return nullptr;
    }
    if (t.game.empty()) return nullptr;
    tab_read_saved(t);
    t.now = t.hist = t.saved;
    return &(tabs_[key] = std::move(t));
}

bool App::tab_unsaved(const std::string& key) const {
    auto it = tabs_.find(key);
    return it != tabs_.end() && it->second.now != it->second.saved;
}

int App::tables_unsaved(std::string* names) const {
    int n = 0;
    for (auto& kv : tabs_) {
        if (kv.second.now == kv.second.saved) continue;
        n++;
        if (names) *names += (names->empty() ? "" : ", ") + tab_title(kv.first);
    }
    return n;
}

void App::tables_reset() {
    tabs_.clear();
    tab_undo_.clear();
    tab_redo_.clear();
    tab_scroll_key_.clear();
    tab_scroll_row_ = -1;
    tab_focus_key_.clear();
    tab_focus_row_ = -1;
    lists_clear();
}

void App::tables_work_changed() {
    std::vector<std::string> keys;
    for (auto& kv : tabs_) keys.push_back(kv.first);
    for (auto& k : keys) tab_get(k);
}

// the change of a table, once settled (no field typed in, the mouse let go), is a step: the rows it changed before and after;
// the same rows again closer than 0.4 s after the newest step of the history are that step
void App::tables_history(bool force) {
    if (tabs_.empty()) return;
    if (!force && (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left))) return;
    for (auto& kv : tabs_) {
        TabState& t = kv.second;
        if (t.now == t.hist) continue;
        TabStep s;
        s.tab = kv.first;
        for (size_t r = 0; r < t.now.size() && r < t.hist.size(); r++)
            if (t.now[r] != t.hist[r]) {
                s.rows.push_back((int)r);
                s.before.push_back(t.hist[r]);
                s.after.push_back(t.now[r]);
            }
        t.hist = t.now;
        if (s.rows.empty()) continue;
        const double tm = ImGui::GetTime();
        const std::string title = tab_title(kv.first);
        if (t.hist_next.empty() && t.hist_t >= 0 && tm - t.hist_t < 0.4 && !tab_undo_.empty() && tab_undo_.back().serial == hist_serial_ &&
            tab_undo_.back().tab == s.tab && tab_undo_.back().rows == s.rows) {
            TabStep& b = tab_undo_.back();
            b.after = s.after;
            b.what = step_name(title, t.k, b.rows, b.before, b.after);
        } else {
            s.what = !t.hist_next.empty() ? t.hist_next : step_name(title, t.k, s.rows, s.before, s.after);
            s.serial = ++hist_serial_;
            tab_undo_.push_back(std::move(s));
            if (tab_undo_.size() > 200) tab_undo_.erase(tab_undo_.begin());
        }
        t.hist_next.clear();
        t.hist_t = tm;
        hist_drop_redo();
    }
}

void App::tables_step(bool undo) {
    std::vector<TabStep>& from = undo ? tab_undo_ : tab_redo_;
    if (from.empty()) return;
    TabStep s = std::move(from.back());
    from.pop_back();
    auto it = tabs_.find(s.tab);
    if (it != tabs_.end()) {
        TabState& t = it->second;
        const std::vector<json>& v = undo ? s.before : s.after;
        for (size_t i = 0; i < s.rows.size(); i++)
            if (s.rows[i] >= 0 && s.rows[i] < (int)t.now.size()) t.now[s.rows[i]] = t.hist[s.rows[i]] = v[i];
        t.msg = (undo ? T("Undone: ", "Отменено: ") : T("Redone: ", "Повторено: ")) + s.what;
        t.hist_t = -1;
        tables_show(s.tab, s.rows.empty() ? -1 : s.rows[0]);
    }
    (undo ? tab_redo_ : tab_undo_).push_back(std::move(s));
}

void App::tables_show(const std::string& key, int row) {
    auto it = tabs_.find(key);
    const DiscFile* f = it != tabs_.end() ? disc_.find(it->second.file) : nullptr;
    if (!f) return;
    if (sel_.f != f || sel_.k != it->second.k) {
        select(Sel{f, it->second.k, -1, -1});
        open_req_ = f;
    }
    if (key == "items" && row >= 0) tab_item_ = row;   // (S187) its card
    tab_scroll_key_ = key;
    tab_scroll_row_ = row;
    tab_focus_key_ = key;   // 02.11.2026 (4.2.18 rest, b2b_tables): the row marked (-1: none)
    tab_focus_row_ = row;
    tab_focus_lit_ = true;
}

// 09.11.2026 (S24): the table as in the game, its file gone from mods (the header's Revert to game..., My mod's Revert); not read
// yet - it reads the game's when it is. had: it had a file there (the build follows)
void App::tab_reverted(const std::string& key, bool had) {
    auto it = tabs_.find(key);
    if (it == tabs_.end()) return;
    TabState& t = it->second;
    t.now = t.game;
    t.hist_next = tab_title(key) + T(" as in the game", " как в игре");
    tables_history(true);
    tab_read_saved(t);
    t.msg = had ? std::string(T("As in the game, building...", "Как в игре, сборка...")) : std::string(T("As in the game", "Как в игре"));
}

// the table's json into the work folder (none left: the file leaves it). 02.11.2026 (4.2.18 rest, b2b_tables): the file as it is
// on disk now, read again; only the entries and fields of the rows edited since the last save change (a field back as in the
// game leaves its entry, an entry with nothing left for the build and nothing of the modder's goes); keys written by hand, unknown
// keys and entries the table did not touch stay; written through a temporary file, then renamed (as flags.json, ui_flags.cpp)
bool App::table_save(TabState& t, const std::string& key) {
    if (set_.mods.empty() && !choose_mods()) return false;   // the game's mods folder
    const fs::path p = tab_json(work_root(), t.k, t.file);
    std::error_code ec;
    bool had = fs::exists(p, ec);
    json doc = json::object();
    std::string bak;
    if (had) {
        // 22.12.2026 (S182): a file that does not read (when it was read, or changed outside since) goes aside as .bak and the table
        // is written anew: the changes here were not saved at all, and nothing said how to go on
        std::string err;
        if (!t.err.empty() || !read_json(p, doc, err) || !doc.is_object()) {
            bak = put_aside(p);
            if (bak.empty()) {
                t.msg = T("Not saved: its file in mods does not read and cannot be put aside", "Не сохранено: его файл в mods не читается и не отодвигается");
                return false;
            }
            had = false;
            doc = json::object();
        }
    }
    const bool roster = t.k == K_ROSTER;
    const char* list = t.k == K_EXE_ITEMS ? "items" : t.k == K_EXE_DOORS ? "scenes" : t.k == K_CODES ? "codes" : "variants";
    const char* id = t.k == K_EXE_ITEMS ? "id" : t.k == K_EXE_DOORS || t.k == K_CODES ? "index" : "offset";
    if (!doc.contains(list) || !doc[list].is_array()) doc[list] = json::array();
    json& arr = doc[list];
    auto is_id = [&](const json& e, int v) { return e.is_object() && e.contains(id) && e[id].is_number() && e[id].get<int>() == v; };   // as the build reads it
    std::set<int> touched_vars;   // the roster's variants (offsets) this save changed
    for (size_t r = 0; r < t.now.size() && r < t.saved.size() && r < t.game.size(); r++) {
        if (t.now[r] == t.saved[r]) continue;   // not edited since it was saved: its entry stays as the file has it
        const size_t v = r / 10, i = r % 10;    // the roster: the variant and the record's place
        if (roster && v >= t.voff.size()) continue;
        const int want = roster ? (int)t.voff[v] : (int)r;
        std::vector<size_t> same;   // the entries of this row (the build applies them in order: the last one says it)
        for (size_t e = 0; e < arr.size(); e++)
            if (is_id(arr[e], want)) same.push_back(e);
        // the record of a roster variant's entry at this place (nullptr: none)
        auto rec = [&](size_t e, bool make) -> json* {
            json& x = arr[e];
            if (!roster) return &x;
            if (!x.contains("dinosaurs") || !x["dinosaurs"].is_array()) {
                if (!make) return nullptr;
                x["dinosaurs"] = json::array();
            }
            json& d = x["dinosaurs"];
            while (make && d.size() <= i) d.push_back(json::object());   // {} - as it is (the records go by their place)
            if (i >= d.size()) return nullptr;
            if (!d[i].is_object()) {
                if (!make) return nullptr;
                d[i] = json::object();
            }
            return &d[i];
        };
        if (roster) touched_vars.insert(want);
        for (const std::string& f : tab_fields(t.k)) {
            const json* nv = t.now[r].contains(f) ? &t.now[r][f] : nullptr;
            const json* sv = t.saved[r].contains(f) ? &t.saved[r][f] : nullptr;
            if (!nv || (sv && *nv == *sv)) continue;   // this field not edited
            for (size_t q = 0; q + 1 < same.size(); q++)
                if (json* e = rec(same[q], false)) e->erase(f);   // an earlier entry of the row: the last one says it
            if (t.game[r].contains(f) && t.game[r][f] == *nv) {   // back as in the game
                if (!same.empty())
                    if (json* e = rec(same.back(), false)) e->erase(f);
                continue;
            }
            if (same.empty()) {   // a new entry, in the order of the rows
                json e = {{id, want}};
                if (t.k == K_EXE_ITEMS) e["name"] = item_name((int)r);   // for reading only
                if (roster) e["dinosaurs"] = json::array();
                size_t at = 0;
                while (at < arr.size() && !(arr[at].is_object() && arr[at].contains(id) && arr[at][id].is_number() && arr[at][id].get<int>() > want)) at++;
                arr.insert(arr.begin() + (std::ptrdiff_t)at, e);
                same.push_back(at);
            }
            json* e = rec(same.back(), true);
            (*e)[f] = *nv;
            if (roster) e->erase("empty");   // the build skips a record marked empty: an edited one is written
        }
        if (roster) continue;   // the variants are tidied below
        for (size_t q = same.size(); q-- > 0;) {   // an entry with nothing for the build and nothing of the modder's goes
            bool keep = false;   // (an item's name is for reading only; a scene's name is the build's)
            for (auto& kv : arr[same[q]].items()) keep |= kv.key() != id && !(t.k == K_EXE_ITEMS && kv.key() == "name");
            if (!keep) arr.erase(arr.begin() + (std::ptrdiff_t)same[q]);
        }
    }
    for (size_t e = arr.size(); roster && e-- > 0;) {   // a variant this save changed: without its trailing {}; empty - it goes
        json& x = arr[e];
        if (!x.is_object() || !x.contains(id) || !x[id].is_number() || !touched_vars.count(x[id].get<int>())) continue;
        if (!x.contains("dinosaurs") || !x["dinosaurs"].is_array()) continue;
        json& d = x["dinosaurs"];
        while (!d.empty() && d.back().is_object() && d.back().empty()) d.erase(d.size() - 1);
        bool keep = !d.empty();
        for (auto& kv : x.items()) keep |= kv.key() != id && kv.key() != "dinosaurs";
        if (!keep) arr.erase(arr.begin() + (std::ptrdiff_t)e);
    }
    bool extra = false;   // the modder's own keys beside the build's
    for (auto& kv : doc.items()) extra |= kv.key() != "format" && kv.key() != "about" && kv.key() != "stage" && kv.key() != list;
    const int entries = (int)arr.size();
    bool ok = true;
    if (!entries && !extra) {
        if (had) ok = remove_gone(p);
    } else {
        if (!had) {   // a new file says what it is (a file already there keeps its top as it is)
            doc["format"] = t.k == K_EXE_ITEMS ? "dc-items-table-1" : t.k == K_EXE_DOORS ? "dc-door-scenes-1" : t.k == K_CODES ? "dc-codes-1" : "dc-roster-1";
            if (roster) doc["stage"] = t.stage;
            doc["about"] = t.k == K_CODES ? "Codes of keypads and safes, edited in the Studio: index - the code's row, digits - its new digits "
                                            "(as many as the game's). The build writes them into every stage file that holds the code."
                         : t.k == K_EXE_ITEMS ? "Item table, edited in the Studio: the items and fields unlike the game's. name_text, short_text, description_text "
                                                "are indices of the main pool in texts.json; name is for reading only."
                         : t.k == K_EXE_DOORS ? "Door, stairs and lift scenes, edited in the Studio: the scenes and fields unlike the game's. camera_eye looks at "
                                                "camera_target; regina: her place in the scene; file: scene file number."
                                              : "Dinosaurs of the stage, edited in the Studio: the records unlike the game's ({} - as it is). hp 0 = by kind. "
                                                "Coordinates: mm, Y down; rotation 4096 = 360.";
        }
        fs::create_directories(p.parent_path(), ec);
        ok = write_text(p, doc.dump(1), WF_DISK);
    }
    if (!ok) {
        put_back(p, bak);   // (S182, the review) the file that does not read back in its place
        t.msg = T("Cannot write to the mods folder", "Не пишется в папку mods");
        return false;
    }
    const json was = t.saved;
    tab_read_saved(t);
    // a field not edited here that the file changed outside (by hand, a second Studio) follows the file: not an unsaved edit
    for (size_t r = 0; t.err.empty() && r < t.now.size() && r < t.hist.size() && r < was.size() && r < t.saved.size(); r++)
        for (const std::string& f : tab_fields(t.k))
            if (t.now[r].contains(f) && was[r].contains(f) && t.saved[r].contains(f) && t.now[r][f] == was[r][f] && t.saved[r][f] != was[r][f])
                t.now[r][f] = t.hist[r][f] = t.saved[r][f];
    t.hist_t = -1;   // the next change is a step of its own
    t.msg = entries || extra ? strfmt(T("Saved: %s, %d entries", "Сохранено: %s, записей: %d"), path_u8(p.filename()).c_str(), entries)
            : had            ? strfmt(T("%s left mods: as in the game", "%s убран из mods: как в игре"), path_u8(p.filename()).c_str())
                             : std::string(T("Nothing to save: as in the game", "Сохранять нечего: как в игре"));
    if (!bak.empty()) t.msg += strfmt(T("; the old file did not read: kept as %s", "; старый файл не читался: оставлен как %s"), bak.c_str());
    (void)key;
    return true;
}

// 22.12.2026 (S187, the audit 4.8: "an item lives in three places: tables - Items, All textures, ui - Item icons"; the player: "I agree
// with all your proposals"): the item of the row clicked, at the right of the table - its picture, its icon, its texts and the rooms
// whose script names it (it lies there, she needs it, it is given), each the way there. item_show is the way back
void App::item_show(int id) {
    room_tab_ = false;
    if (tab_get("items")) tables_show("items", id);
}

void App::item_card(int id, int icon, int name_text, int about_text) {
    ImGui::BeginChild("##itemcard", ImVec2(0, 0), ImGuiChildFlags_Borders);
    const float pw = ImGui::GetContentRegionAvail().x;
    if (id < 0) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", "Click a row: the item's picture, icon, texts and the rooms with it");
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        return;
    }
    const std::string nm = item_title(id);
    ImGui::SeparatorText(nm.empty() ? strfmt("Item %d", id).c_str() : nm.c_str());
    ImGui::TextDisabled("#%d  %s", id, nm.empty() ? "no name" : item_group_title(item_group(id)));
    auto shown = [&](unsigned tex, int w, int h, float maxw, float maxh) {   // a picture at a whole scale, a frame under it
        float s = std::min(maxw / (float)std::max(1, w), maxh / (float)std::max(1, h));
        if (s >= 1) s = floorf(s);
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w * s, p.y + h * s);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
        dl->AddRectFilled(p, q, IM_COL32(12, 13, 15, 255));
        if (pio.DrawCallback_SetSamplerNearest) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
        dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)tex), p, q);
        if (pio.DrawCallback_SetSamplerLinear) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
        ImGui::Dummy(ImVec2(w * s, h * s));
    };
    // its picture: ITEM.DAT, ITEM2.DAT (read once an image)
    if (item_pics_of_ != path_u8(disc_.image_path)) {
        item_pics_of_ = path_u8(disc_.image_path);
        item_pics_.clear();
        for (const DiscFile& f : disc_.files)
            if (f.cat == "items")
                if (Loaded* L = load(&f))
                    for (int i = 0; i < (int)L->c.images.size(); i++)
                        if (L->c.images[(size_t)i].id >= 0) item_pics_.emplace(L->c.images[(size_t)i].id, std::make_pair(&f, i));
    }
    auto pi = item_pics_.find(id);
    if (pi != item_pics_.end()) {
        TexCrop c;
        c.hash = strfmt("tl:%s:%d", pi->second.first->stem.c_str(), pi->second.second);   // (as All textures names it: one texture)
        const TexPic* p = &tex_game_pic(c);
        if (!p->tex)
            if (Loaded* L = load(pi->second.first)) {
                const ImagePart& im = L->c.images[(size_t)pi->second.second];
                c.u1 = im.w - 1;
                c.v1 = im.h - 1;
                c.rgba = im.rgba;
                p = &tex_game_pic(c);
            }
        if (p->tex) shown(p->tex, p->w, p->h, pw, 200.0f);
        if (ImGui::Button("Picture###itpic")) texlib_show(pi->second.first, pi->second.second);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "All textures with it picked: Replace... puts yours instead of it");
    } else
        ImGui::TextDisabled("%s", "No picture of its own");
    // its icon in the inventory's lists: the high 4 bits of byte 0 (the lists have the items 1 to 35)
    if (id >= 1 && id <= 0x23) {
        const auto& ic = ui_icon_textures();
        int w = 0, h = 0;
        const unsigned tex = iface_icon_tex(icon, &w, &h);
        if (tex) {
            ImGui::Spacing();
            shown(tex, w, h, 48.0f, 48.0f);
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextUnformatted(ic[(size_t)icon].name);
            if (ImGui::Button("Icon###iticon")) pick_folder(std::string(kPageIfaceIcons) + "/" + ic[(size_t)icon].id);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Item icons with it picked: Replace... puts yours instead of it");
            ImGui::EndGroup();
        }
    }
    // its words
    ImGui::Spacing();
    if (ImGui::Button("Name###itname")) texts_jump(strfmt("main/%d", name_text));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Text %d of the program on All texts: change its words there", "Текст %d программы на странице «Все тексты»"), name_text);
    ImGui::SameLine();
    if (ImGui::Button("Description###itdesc")) texts_jump(strfmt("main/%d", about_text));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Text %d of the program on All texts: change its words there", "Текст %d программы на странице «Все тексты»"), about_text);
    // the rooms: the lines of their scripts that name it (Find in game's index)
    find_codes_want_ = true;   // the index is read for it (find_tick)
    ImGui::Spacing();
    if (!find_ix_) {
        ImGui::SeparatorText("In rooms");
        ImGui::TextDisabled("%s", "Reading the rooms...");
        ImGui::EndChild();
        return;
    }
    auto li = find_ix_->by_item.find(id);
    const int n = li == find_ix_->by_item.end() ? 0 : (int)li->second.size();
    ImGui::SeparatorText(strfmt("In rooms: %d", n).c_str());
    if (!n) ImGui::TextDisabled("%s", "No room's script names it");
    else {
        ImGui::BeginChild("##itrooms", ImVec2(0, 0));
        int go = -1;
        ImGuiListClipper clip;
        clip.Begin(n);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                const int line = li->second[(size_t)i];
                const std::string t = find_line_label(line, true);
                if (ImGui::Selectable(strfmt("%s###itl%d", t.c_str(), line).c_str())) go = line;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nClick: the line in the room's Script", t.c_str());
            }
        ImGui::EndChild();
        if (go >= 0) find_go_line(go);
    }
    ImGui::EndChild();
}

void App::tables_view() {
    const std::string key = tab_key_of_sel();
    TabState* tp = key.empty() ? nullptr : tab_get(key);
    if (!tp) {
        center_text(T("The game program is not available", "Программа игры недоступна"));
        return;
    }
    TabState& t = *tp;
    int ncol = 0;
    const TabCol* cols = tab_cols(t.k, ncol);
    const bool items = t.k == K_EXE_ITEMS, roster = t.k == K_ROSTER, codes = t.k == K_CODES;
    // --table-cell ROW,KEY,VALUE (checks): one cell changed through the same path as a field (a/b/c: three numbers)
    if (!tab_cell_req_.empty() && frame_no >= 20) {
        const std::string q = tab_cell_req_;
        tab_cell_req_.clear();
        const size_t c1 = q.find(','), c2 = c1 == std::string::npos ? std::string::npos : q.find(',', c1 + 1);
        const int r = atoi(q.c_str());
        if (c2 != std::string::npos && r >= 0 && r < (int)t.now.size()) {
            const std::string k = q.substr(c1 + 1, c2 - c1 - 1), v = q.substr(c2 + 1);
            if (t.now[r].contains(k)) {
                json& cell = t.now[r][k];
                if (cell.is_array()) {
                    json a = json::array();
                    for (size_t p = 0, e; p <= v.size(); p = e + 1) {
                        e = v.find('/', p);
                        if (e == std::string::npos) e = v.size();
                        a.push_back(atoi(v.substr(p, e - p).c_str()));
                    }
                    if (a.size() == cell.size()) cell = a;
                } else if (cell.is_string()) {
                    cell = v;
                } else {
                    cell = atoi(v.c_str());
                }
                tables_history(true);
                tab_scroll_key_ = key;
                tab_scroll_row_ = r;
            }
        }
    }
    // --table-save (checks, 08.11.2026): the picked table saved as Save does it, without the build
    if (tab_save_req_ && tab_cell_req_.empty() && frame_no >= 40) {
        tab_save_req_ = false;
        table_save(t, key);
    }
    // ---- the bar: filter, Changed only, More columns (08.11.2026, S17: Save, Undo, Redo and Revert to game... - the header's)
    bool flt_changed = false;   // 02.11.2026 (4.2.18 rest): a filter changed - the marked row is a row as any other
    if (!roster && !codes) {
        ImGui::SetNextItemWidth(220);
        flt_changed |= ImGui::InputTextWithHint("##tabf", items ? T("Filter: name, number", "Фильтр: имя, номер") : T("Filter: name, action, file", "Фильтр: имя, действие, файл"),
                                                tab_flt_, sizeof tab_flt_);
        ImGui::SameLine();
    }
    flt_changed |= checkbox(T("Changed only", "Только изменённые"), &tab_changed_only_);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Rows unlike the game's or not saved", "Строки не как в игре или не сохранённые"));
    if (items) {   // 08.11.2026 (review 4.4): the codes have no other values; (S148) nor the door scenes and the dinosaurs of the stage
        ImGui::SameLine();
        flt_changed |= checkbox(T("More columns", "Ещё столбцы"), &tab_more_);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", roster ? T("The record's other values, and the empty records", "Остальные значения записи и пустые записи")
                                           : T("The record's other values", "Остальные значения записи"));
    }
    {   // what the header's Revert to game... takes back: the table (its file leaves mods)
        const fs::path jp = t.work.empty() ? fs::path() : tab_json(t.work, t.k, t.file);
        std::error_code ec;
        const bool have = !jp.empty() && fs::exists(jp, ec);
        const std::string what = have ? strfmt(T("%s leaves mods: the table as in the game.", "%s уходит из mods: таблица как в игре."), path_u8(jp.filename()).c_str())
                                      : std::string(T("The unsaved changes go: the table as in the game.", "Несохранённые правки уходят: таблица как в игре."));
        revert_decl("tabreset", have || t.now != t.game, what, [this, key, jp, have] {
            std::error_code ec2;
            if (have) fs::remove(jp, ec2);
            tab_reverted(key, have);
            if (have) start_convert();
        });
        // 16.11.2026 (S70, the audit's B13): To last save - the table as its file in mods has it (as the game's when it has none)
        revert_saved_decl(t.now != t.saved, "The changes of the table since the last save go.", [this, key] {
            auto ti = tabs_.find(key);
            if (ti == tabs_.end()) return;
            ti->second.hist_next = tab_title(key) + ": back to the last save";
            ti->second.now = ti->second.saved;
            tables_history(true);
            ti->second.msg = "As saved last";
        });
    }
    if (!t.err.empty()) ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), "%s", (T("Does not read (Save keeps it as .bak): ", "Не читается (Save оставит его как .bak): ") + t.err).c_str());
    else if (!t.msg.empty()) ImGui::TextDisabled("%s", t.msg.c_str());
    else if (codes) ImGui::TextDisabled("%s", T("The note in the game that tells a code is a text: change it too (Texts)", "Записка в игре, где сказан код, - текст: поменяй и её (Тексты)"));
    // ---- the rows: the filter, Changed only; the roster's empty records with More columns. 02.11.2026 (4.2.18 rest, b2b_tables):
    // the row Undo, Redo or a step of History went to stays in view and marked until a filter changes
    if (flt_changed) tab_focus_row_ = -1;
    const int focus = tab_focus_key_ == key ? tab_focus_row_ : -1;
    const std::string flt = lower_ascii(tab_flt_);
    std::vector<int> vis;
    for (int r = 0; r < (int)t.now.size(); r++) {
        const bool unlike = t.now[r] != t.game[r], unsaved = t.now[r] != t.saved[r];
        if (r == focus) {
            vis.push_back(r);
            continue;
        }
        if (tab_changed_only_ && !unlike && !unsaved) continue;
        if (roster && r < (int)t.empty.size() && t.empty[r] && !unlike) continue;   // (S148) the empty records: not shown
        if (!roster && !codes && !flt.empty()) {
            std::string hay = strfmt("%d|", r);
            if (items) hay += text_label(num_of(t.now[r], "name_text")) + "|" + item_title(r);
            else hay += str_of(t.now[r], "name") + "|" + cell_text(t.now[r], kDoorCols[1]) + "|" + cell_text(t.now[r], kDoorCols[2]);
            if (lower_ascii(hay).find(flt) == std::string::npos) continue;
        }
        vis.push_back(r);
    }
    if (vis.empty()) {
        center_text(T("Nothing under the filter", "Под фильтром ничего"));
        return;
    }
    std::vector<const TabCol*> vc;
    for (int c = 0; c < ncol; c++)
        if (!cols[c].more || tab_more_) vc.push_back(&cols[c]);
    const bool vars = roster && t.voff.size() > 1;
    const int nc = 1 + (vars ? 1 : 0) + (int)vc.size();
    const float avail_h = ImGui::GetContentRegionAvail().y;
    // (S187) an item's card at the right of the table
    const float card_w = items ? std::clamp(ImGui::GetContentRegionAvail().x * 0.26f, 240.0f, 380.0f) : 0.0f;
    if (!ImGui::BeginTable(strfmt("tabed%d_%d", (int)t.k, nc).c_str(), nc, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable,
                           ImVec2(items ? std::max(200.0f, ImGui::GetContentRegionAvail().x - card_w - ImGui::GetStyle().ItemSpacing.x) : 0.0f, avail_h)))
        return;
    // 08.11.2026 (audit: "the fields of the striped rows are hard to see"): the fields a step lighter than the stripe
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.235f, 0.245f, 0.275f, 1));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.29f, 0.30f, 0.33f, 1));
    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 44);
    if (vars) ImGui::TableSetupColumn(T("Variant", "Вариант"), ImGuiTableColumnFlags_WidthFixed, 60);
    const float hpad = ImGui::GetStyle().CellPadding.x * 2 + 6;   // a fixed column fits its header in either language
    for (const TabCol* c : vc) {
        const char* h = T(c->en, c->ru);
        float w = c->w > 0 ? std::max(c->w, ImGui::CalcTextSize(h).x + hpad) : 0.0f;
        if (c->t == TC_EFFECT)   // 02.11.2026 (4.2.18 rest): the longest effect fits, with the reset beside it (b2b fixes: short, and its arrow)
            for (int b = 0; b <= 4; b++)
                w = std::max(w, ImGui::CalcTextSize(effect_short(b).c_str()).x + hpad + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight() * 1.8f + 2);
        ImGui::TableSetupColumn(h, c->w > 0 ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch, w);
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int c = 0; c < nc; c++) {
        ImGui::TableSetColumnIndex(c);
        ImGui::TableHeader(ImGui::TableGetColumnName(c));
        const int ci = c - 1 - (vars ? 1 : 0);
        const char* tip = c == 0 ? (items ? T("The item's number", "Номер предмета") : roster ? T("The record's place in the stage's list", "Место записи в списке этапа")
                                    : codes ? T("The code's number in this list", "Номер кода в этом списке")
                                                                                     : T("The scene's number (a room's door line: scene)", "Номер сцены (строка двери комнаты: scene)"))
                          : ci >= 0 ? T(vc[ci]->tip_en, vc[ci]->tip_ru)
                                    : T("The stage has two lists: the story picks one", "У этапа два списка: сюжет выбирает один");
        if (*tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    }
    // the stage's rooms (the roster's list)
    const Opts* rooms = nullptr;
    if (roster) {
        auto ri = s_room_opts.find(t.stage);
        if (ri == s_room_opts.end()) {
            Opts o;
            for (int r = 0; r < 256; r++)
                if (room_file((t.stage << 8) | r)) o.push_back({(t.stage << 8) | r, room_label((t.stage << 8) | r)});
            ri = s_room_opts.emplace(t.stage, std::move(o)).first;
        }
        rooms = &ri->second;
    }
    // a list with a search on top (texts, rooms, actions, files); true - another one picked into out
    bool lp_hov = false;   // the closed list under the mouse (its tooltip)
    auto list_pick = [&](const char* id, const std::string& preview, const Opts& opts, int64_t cur, float w, int64_t& out) {
        bool picked = false;
        ImGui::SetNextItemWidth(w);
        const bool open = ImGui::BeginCombo(id, preview.c_str(), ImGuiComboFlags_HeightLargest | ImGuiComboFlags_NoArrowButton);   // a lean row: the field opens it
        lp_hov = !open && ImGui::IsItemHovered();
        if (open) {
            const bool first = ImGui::IsWindowAppearing();
            if (first) {
                tab_find_[0] = 0;
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##find", T("Search", "Поиск"), tab_find_, sizeof tab_find_);
            const std::string q = lower_ascii(tab_find_);
            std::vector<int> fl;
            int cur_at = -1;
            for (size_t k = 0; k < opts.size(); k++) {
                if (!q.empty() && lower_ascii(opts[k].second).find(q) == std::string::npos) continue;
                if (opts[k].first == cur) cur_at = (int)fl.size();
                fl.push_back((int)k);
            }
            const float lh = ImGui::GetTextLineHeightWithSpacing();
            // 30.11.2026 (S94, the player: "...so the whole list shows"): as many rows as most of the screen holds (were 14)
            ImGui::BeginChild("##opts", ImVec2(std::max(260.0f, ImGui::GetContentRegionAvail().x),
                                               lh * std::min(std::max(14.0f, std::floor(ImGui::GetMainViewport()->WorkSize.y * 0.6f / lh)), (float)fl.size() + 0.5f)));
            if (fl.empty()) ImGui::TextDisabled("%s", T("Nothing found", "Ничего не найдено"));
            ImGuiListClipper lc;
            lc.Begin((int)fl.size());
            if (first && cur_at >= 0) lc.IncludeItemByIndex(cur_at);
            while (lc.Step())
                for (int j = lc.DisplayStart; j < lc.DisplayEnd; j++) {
                    const auto& o = opts[fl[j]];
                    ImGui::PushID(j);
                    if (ImGui::Selectable(o.second.c_str(), o.first == cur)) {
                        out = o.first;
                        picked = o.first != cur;
                        ImGui::CloseCurrentPopup();
                    }
                    if (first && j == cur_at) ImGui::SetScrollHereY();
                    ImGui::PopID();
                }
            ImGui::EndChild();
            ImGui::EndCombo();
        }
        return picked;
    };
    // a cell's field; true - changed (written into row; r: its row)
    auto edit = [&](json& row, int r, const TabCol& c, float w) {
        bool ch = false;
        switch (c.t) {
        case TC_STACK: {   // 02.11.2026 (4.2.18 rest, b2b_tables): byte 1 of a, the rest of a as it is
            const int was = (num_of(row, c.key) >> 8) & 0xFF;
            int v = was;
            ImGui::SetNextItemWidth(w);
            if (ImGui::InputScalar("##v", ImGuiDataType_S32, &v, nullptr, nullptr, "%d") && std::clamp(v, 0, 255) != was) {
                put_part(row, TC_STACK, std::clamp(v, 0, 255));
                ch = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("0..255");
            break;
        }
        case TC_EFFECT: {   // 02.11.2026 (4.2.18 rest, b2b_tables): b of a healing item by what it does
            const int v = num_of(row, c.key);
            if (!heal_row(r, row)) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("-");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Healing items only (b: More columns)", "Только у лечебных (b: Ещё столбцы)"));
                break;
            }
            ImGui::SetNextItemWidth(w);
            if (ImGui::BeginCombo("##e", effect_short(v).c_str())) {   // 02.11.2026 (b2b fixes): its arrow says it opens a list
                for (const auto& o : effect_opts())
                    if (ImGui::Selectable(o.second.c_str(), o.first == v) && o.first != v) {
                        put_part(row, TC_EFFECT, (int)o.first);
                        ch = true;
                    }
                ImGui::EndCombo();
            } else if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s (b = %d)", effect_label(v).c_str(), v);
            }
            break;
        }
        case TC_DIGITS: {   // 08.11.2026 (review 4.4): only digits, as many as the game compares; fewer - not taken yet
            const std::string was = str_of(row, c.key);
            const int n = std::clamp(num_of(row, "n"), 1, 15);
            char b[16];
            snprintf(b, sizeof b, "%s", was.c_str());
            ImGui::SetNextItemWidth(w);
            // 08.11.2026 (audit: "3 digits of 4 typed - not a word, the old code came back"): a red frame while typed and short
            static std::string typing;   // what the field typed in holds now
            const bool edited = ImGui::InputText("##d", b, (size_t)n + 1, ImGuiInputTextFlags_CharsDecimal);
            if (ImGui::IsItemActivated()) typing = was;
            if (edited) typing = b;
            if (edited && (int)strlen(b) == n && was != b) {
                row[c.key] = std::string(b);
                ch = true;
            }
            const bool short_now = ImGui::IsItemActive() && (int)typing.size() != n;
            if (short_now)
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(235, 85, 70, 255),
                                                    ImGui::GetStyle().FrameRounding, 0, 1.5f);
            if (ImGui::IsItemHovered() || short_now) ImGui::SetTooltip(T("%d digits: fewer are not taken", "Цифр: %d, меньше - не берётся"), n);
            break;
        }
        case TC_WHERE: {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", str_of(row, c.key).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T(c.tip_en, c.tip_ru));
            if (!codes || r < 0 || r >= (int)t.game.size()) break;
            // 08.11.2026 (audit): the note that tells the code - All texts with the game's digits (a changed code needs it too)
            const std::string d = str_of(t.game[r], "digits");
            const int nt = texts_with(d);   // -1: the texts are still read
            ImGui::SameLine();
            ImGui::BeginDisabled(nt == 0);
            if (ImGui::SmallButton(nt > 0 ? strfmt(T("Note (%d)###note", "Записка (%d)###note"), nt).c_str() : T("Note###note", "Записка###note")))
                texts_find(d);
            ImGui::EndDisabled();
            // 16.12.2026 (S149, the player: "what is this bug when I hover the button in Keypad codes?"): the tip is the string's
            // text - the std::string itself went into the "..." of SetTooltip and its bytes were printed (garbage); the build takes
            // such a call for an error now (C4840, CMakeLists.txt)
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", (nt == 0 ? std::string(T("No text of the game has these digits: the game tells this code another way",
                                                                  "Ни в одном тексте игры нет этих цифр: этот код игра сообщает иначе"))
                                                 : strfmt(T("All texts with %s: change the note too", "Все тексты с %s: поменяй и записку"), d.c_str())).c_str());
            // 09.11.2026 (S27, "which keypad takes which code"): the rooms whose keypad takes it - a click: the keypad's line in Script
            find_codes_want_ = true;   // the index of the game is read for them (find_tick)
            if (find_ix_) {
                int kn = 0;
                for (const FindKeypad& k : find_ix_->keypads) {
                    if (k.row != r) continue;
                    ImGui::SameLine();
                    ImGui::PushID(1000 + kn++);
                    if (ImGui::SmallButton(k.room.c_str())) find_go_line(k.line);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", (k.zone ? strfmt("The keypad of %s (zone %d) takes this code.\nClick: its line in Script", k.room.c_str(), k.zone_index)
                                                        : strfmt("The keypad of %s takes this code (the room's events open it).\nClick: its line in Script",
                                                                 k.room.c_str())).c_str());
                    ImGui::PopID();
                }
            } else if (find_running_.load()) {
                ImGui::SameLine();
                ImGui::TextDisabled("Keypads...");
            }
            break;
        }
        case TC_RO:
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%d", num_of(row, c.key));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T(c.tip_en, c.tip_ru));
            break;
        case TC_U8: case TC_U16: case TC_S16: {
            const int lo = c.t == TC_S16 ? -32768 : 0, hi = c.t == TC_U8 ? 255 : c.t == TC_U16 ? 65535 : 32767;
            const int was = num_of(row, c.key);
            int v = was;
            ImGui::SetNextItemWidth(w);
            if (ImGui::InputScalar("##v", ImGuiDataType_S32, &v, nullptr, nullptr, "%d") && std::clamp(v, lo, hi) != was) {
                row[c.key] = std::clamp(v, lo, hi);
                ch = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%d..%d", lo, hi);
            break;
        }
        case TC_NAME:   // (S148) the door scene's name: its label - shown, not changed
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(str_of(row, c.key).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T(c.tip_en, c.tip_ru));
            break;
        case TC_HEX: {
            const std::string was = str_of(row, c.key);
            char b[16];
            snprintf(b, sizeof b, "%s", was.c_str());
            ImGui::SetNextItemWidth(w);
            const bool hex = c.t == TC_HEX;
            if (ImGui::InputText("##s", b, 9, hex ? ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase : ImGuiInputTextFlags_CallbackCharFilter,
                                 hex ? nullptr : ascii_only)) {
                const std::string s = hex ? strfmt("%08X", (unsigned)strtoul(b, nullptr, 16)) : std::string(b);
                if (s != was) {
                    row[c.key] = s;
                    ch = true;
                }
            }
            break;
        }
        case TC_XYZ: {
            if (!row.contains(c.key) || !row[c.key].is_array() || row[c.key].size() != 3) break;
            int a[3] = {row[c.key][0].get<int>(), row[c.key][1].get<int>(), row[c.key][2].get<int>()};
            ImGui::SetNextItemWidth(w);
            if (pos_field("##x", a, "xyz")) {   // 02.11.2026 (4.2.22): the one position field
                json nv = json::array({std::clamp(a[0], -32768, 32767), std::clamp(a[1], -32768, 32767), std::clamp(a[2], -32768, 32767)});
                if (nv != row[c.key]) {
                    row[c.key] = nv;
                    ch = true;
                }
            }
            break;
        }
        case TC_TEXT: {
            const int v = num_of(row, c.key);
            int64_t out = v;
            if (list_pick("##t", text_label(v), s_text_opts, v, w, out)) {
                row[c.key] = (int)out;
                ch = true;
            }
            if (lp_hov) {   // 08.11.2026 (S18, D11): the whole text - its lines, the codes as boxes
                ImGui::BeginTooltip();
                ImGui::Text(T("Text %d of the program", "Текст %d программы"), v);
                if (v >= 0 && v < (int)s_texts_raw.size()) text_rich(s_texts_raw[v], ImGui::GetColorU32(ImGuiCol_Text), false);
                ImGui::EndTooltip();
            }
            break;
        }
        case TC_ROOM: {
            const int code = (t.stage << 8) | room_low(str_of(row, c.key));
            int64_t out = code;
            if (rooms && list_pick("##r", room_label(code), *rooms, code, w, out)) {
                row[c.key] = room_code((int)out);
                ch = true;
            }
            break;
        }
        case TC_FLAG: {
            const int v = num_of(row, c.key);
            int k = 4000 + v;
            if (flag_pick("##f", k, 4, 4, 256, w) && k / 1000 == 4 && k % 1000 != v) {
                row[c.key] = k % 1000;
                ch = true;
            }
            break;
        }
        case TC_PLACE: {
            const int was[3] = {num_of(row, "x"), num_of(row, "y"), num_of(row, "z")};
            int v[3] = {was[0], was[1], was[2]};
            ImGui::SetNextItemWidth(w);
            if (pos_field("##p", v, "xyz")) {   // 02.11.2026 (4.2.22): the one position field (exact to the mm)
                if (v[0] != was[0] || v[1] != was[1] || v[2] != was[2]) {
                    row["x"] = v[0];
                    row["y"] = v[1];
                    row["z"] = v[2];
                    ch = true;
                }
            }
            break;
        }
        case TC_TURN: {
            const int was = num_of(row, c.key);
            float d = was * 360.0f / 4096.0f;
            ImGui::SetNextItemWidth(w);
            // 02.11.2026 (b2 fixes, finding 10): two decimals - one game unit is 0.088 degrees, the shown text typed back is the same
            // number (one decimal moved it by a unit)
            if (ImGui::InputFloat("##d", &d, 0, 0, "%.2f")) {
                const int v = std::clamp((int)lroundf(d * 4096.0f / 360.0f), -32768, 32767);
                if (v != was) {
                    row[c.key] = v;
                    ch = true;
                }
            }
            break;
        }
        case TC_ACTION: {
            const std::string cur = str_of(row, c.key);
            const int64_t a = (int64_t)strtoul(cur.c_str(), nullptr, 16);
            int64_t out = a;
            if (list_pick("##a", action_label((uint32_t)a), action_opts(), a, w, out)) {
                row[c.key] = strfmt("%08X", (unsigned)out);
                ch = true;
            }
            if (lp_hov) ImGui::SetTooltip("%s", cur.c_str());
            break;
        }
        case TC_FILE: {
            const int v = num_of(row, c.key);
            int64_t out = v;
            if (list_pick("##fl", file_label(v), s_file_opts, v, w, out)) {
                row[c.key] = (int)out;
                ch = true;
            }
            if (lp_hov) ImGui::SetTooltip(T("File number %d", "Номер файла %d"), v);
            break;
        }
        default: break;
        }
        return ch;
    };
    int scroll_at = -1;
    if (tab_scroll_key_ == key && tab_scroll_row_ >= 0)
        for (size_t i = 0; i < vis.size(); i++)
            if (vis[i] == tab_scroll_row_) scroll_at = (int)i;
    const ImVec4 orange(1, 0.7f, 0.3f, 1);
    const float rw = ImGui::GetFrameHeight() * 0.8f + 2;
    ImGuiListClipper clip;
    clip.Begin((int)vis.size());
    if (scroll_at >= 0) clip.IncludeItemByIndex(scroll_at);
    tab_focus_seen_ = -1;
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const int r = vis[i];
            ImGui::TableNextRow();
            if ((r == focus && tab_focus_lit_) || (items && r == tab_item_)) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_Header));   // 02.11.2026 (4.2.18 rest)
            ImGui::PushID(r);
            ImGui::TableNextColumn();
            const float ry = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().CellPadding.y;   // (S187) the row: a click anywhere in it - its card
            ImGui::AlignTextToFramePadding();
            const int num = roster ? r % 10 : r;
            if (t.now[r] != t.saved[r]) ImGui::TextColored(orange, "%d*", num);
            else ImGui::TextDisabled("%d", num);
            if (r == focus) {   // checks (--table-hist-probe): where the marked row is drawn, and the table's view
                tab_focus_seen_ = ImGui::IsItemVisible() ? 1 : 0;
                tab_focus_y_[0] = ImGui::GetItemRectMin().y;
                tab_focus_y_[1] = ImGui::GetWindowPos().y;
                tab_focus_y_[2] = ImGui::GetWindowPos().y + ImGui::GetWindowHeight();
            }
            if (ImGui::IsItemHovered()) {
                std::string tip = items ? item_title(r) : roster && r < (int)t.empty.size() && t.empty[r] ? std::string(T("An empty record", "Пустая запись")) : std::string();
                if (t.now[r] != t.saved[r]) tip += (tip.empty() ? "" : "\n") + std::string(T("Not saved (Save, Ctrl+S)", "Не сохранено (Сохранить, Ctrl+S)"));
                if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
            }
            if (i == scroll_at) {
                ImGui::SetScrollHereY(0.5f);
                tab_scroll_row_ = -1;
            }
            if (vars) {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%d", r / 10 + 1);
            }
            for (const TabCol* c : vc) {
                ImGui::TableNextColumn();
                ImGui::PushID((const void*)c);   // 02.11.2026 (4.2.18 rest): by the column (Stack and a, Effect and b share a key)
                const bool changed = c->t != TC_RO && c->t != TC_WHERE && !same_cell(t.now[r], t.game[r], *c) && (c->t != TC_EFFECT || heal_row(r, t.now[r]));
                if (changed) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(255, 150, 50, 46));
                edit(t.now[r], r, *c, changed ? -rw : -FLT_MIN);
                if (changed && reset_dot(T("Back to the game's: ", "Вернуть как в игре: ") + cell_text(t.game[r], *c))) copy_cell(t.now[r], t.game[r], *c);
                ImGui::PopID();
            }
            if (items && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                const float my = ImGui::GetIO().MousePos.y;
                if (my >= ry && my < ry + ImGui::GetFrameHeight() + ImGui::GetStyle().CellPadding.y * 2) tab_item_ = r;
            }
            ImGui::PopID();
        }
    // 02.11.2026 (4.2 rest, b2b fixes): the next click in the rows takes the mark off (two rows looked picked); the row stays in view
    if (focus >= 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1))) tab_focus_lit_ = false;
    ImGui::PopStyleColor(2);
    ImGui::EndTable();
    if (items) {
        ImGui::SameLine();
        const bool in = tab_item_ >= 0 && tab_item_ < (int)t.now.size();
        item_card(in ? tab_item_ : -1, in ? (num_of(t.now[tab_item_], "a") & 0xFF) >> 4 : 0, in ? num_of(t.now[tab_item_], "name_text") : 0,
                  in ? num_of(t.now[tab_item_], "description_text") : 0);
    }
}

// --table-edit-probe: one cell of each table changed through the edit path (Items #28 b, Door scenes 0 camera eye Y, Dinosaurs
// ST1 #0 HP), Save all and the build; each built file read back at the cell's offset; three Undos, Save all again (the files
// leave mods, the built ones are dropped): <shot>.tables.txt
void App::tables_probe_tick() {
    if (tab_probe_ <= 0 || tab_probe_ >= 100 || !disc_.is_open()) return;
    auto say = [&](const std::string& s) {
        tab_probe_log_ += s;
        write_text(u8path(shot_path + ".tables.txt"), tab_probe_log_);
    };
    const int s = tab_probe_, f = frame_no - tab_probe_at_;
    auto next = [&](int to) {
        tab_probe_ = to;
        tab_probe_at_ = frame_no;
    };
    if (frame_no > 9000) {
        say(strfmt("FAIL: timed out at step %d\n", s));
        next(100);
        return;
    }
    struct Cell { const char* tab; int row; const char* key; int part; int add; };
    static const Cell kCells[3] = {{"items", 28, "b", -1, 1}, {"door_scenes", 0, "camera_eye", 1, 100}, {"roster:ST1", 0, "hp", -1, 150}};
    static int was[3] = {0, 0, 0}, now[3] = {0, 0, 0};
    // the cell's offset in the built file and its size
    auto cell_at = [&](int i, uint32_t& off, int& size) -> bool {
        if (i == 0) { off = exe_off(0x800A576Cu + 12u * 28 + 2); size = 1; return true; }
        if (i == 1) { off = exe_off(0x800A87D0u + 0x14 + 2); size = 2; return true; }
        TabState* t = tab_get("roster:ST1");
        if (!t || t->voff.empty()) return false;
        off = t->voff[0] + 10;
        size = 2;
        return true;
    };
    auto cell_val = [&](const Cell& c, const json& row) {
        return c.part >= 0 ? row[c.key][c.part].get<int>() : row[c.key].get<int>();
    };
    const fs::path out_exe = work_root() / "other" / "SLUS_009.22", out_ovl = work_root() / "other" / "ST1.BIN";
    if (s == 1 && frame_no >= 30) {
        say(strfmt("work folder: %s\n", path_u8(work_root()).c_str()));
        for (int i = 0; i < 3; i++) {
            const Cell& c = kCells[i];
            TabState* t = tab_get(c.tab);
            if (!t || c.row >= (int)t->now.size()) {
                say(strfmt("FAIL: no table %s\n", c.tab));
                next(100);
                return;
            }
            json& row = t->now[c.row];
            was[i] = cell_val(c, row);
            now[i] = was[i] + c.add;
            if (c.part >= 0) row[c.key][c.part] = now[i];
            else row[c.key] = now[i];
            tables_history(true);   // as a field once settled
            tab_probe_names_.push_back(tab_undo_.empty() ? std::string("?") : tab_undo_.back().what);
            say(strfmt("edit %d: %s.%s row %d: %d -> %d, step '%s'\n", i + 1, c.tab, c.key, c.row, was[i], now[i], tab_probe_names_.back().c_str()));
        }
        say(strfmt("unsaved tables: %d\n", tables_unsaved()));
        next(2);
    } else if (s == 2 && f >= 5) {
        const int n = save_all(true);
        say(strfmt("Save all: %d saved, build %s\n", n, job_ ? "started" : "NOT started"));
        for (int i = 0; i < 3; i++) {
            TabState* t = tab_get(kCells[i].tab);
            const fs::path jp = tab_json(work_root(), t->k, t->file);
            Bytes b;
            read_file(jp, b);
            say(strfmt("  %s: %s\n", path_u8(jp.lexically_relative(work_root())).c_str(), std::string(b.begin(), b.end()).c_str()));
        }
        next(3);
    } else if (s == 3 && f >= 2 && !job_) {
        say(strfmt("build done: %s\n", status_.c_str()));
        Bytes bx, bo, dx = exe().data, dov;
        read_file(out_exe, bx);
        read_file(out_ovl, bo);
        if (const DiscFile* df = disc_.find("ST1.BIN")) disc_.read_file(*df, dov);
        auto changed = [](const Bytes& a, const Bytes& b) {
            size_t n = 0;
            for (size_t k = 0; k < a.size() && k < b.size(); k++) n += a[k] != b[k];
            return (int)n + (int)(a.size() > b.size() ? a.size() - b.size() : b.size() - a.size());
        };
        say(strfmt("built SLUS_009.22: %d bytes, %d bytes unlike the disc; built ST1.BIN: %d bytes, %d bytes unlike the disc\n", (int)bx.size(),
                   bx.empty() ? -1 : changed(bx, dx), (int)bo.size(), bo.empty() ? -1 : changed(bo, dov)));
        int ok = 0;
        for (int i = 0; i < 3; i++) {
            uint32_t off = 0;
            int size = 0;
            const Bytes& b = i < 2 ? bx : bo;
            if (!cell_at(i, off, size) || (size_t)off + size > b.size()) {
                say(strfmt("%s: FAIL (no built file or offset)\n", kCells[i].tab));
                continue;
            }
            const int got = size == 1 ? b[off] : (int)s16(&b[off]);
            const int disc = size == 1 ? (i < 2 ? dx : dov)[off] : (int)s16(&(i < 2 ? dx : dov)[off]);
            say(strfmt("%s: cell %s row %d%s: old %d, new %d; built %s offset 0x%X (%u): read %d (disc %d): %s\n", tab_title(kCells[i].tab).c_str(),
                       kCells[i].key, kCells[i].row, kCells[i].part >= 0 ? strfmt("[%d]", kCells[i].part).c_str() : "", was[i], now[i],
                       i < 2 ? "SLUS_009.22" : "ST1.BIN", off, off, got, disc, got == now[i] && disc == was[i] ? "ok" : "MISMATCH"));
            ok += got == now[i] && disc == was[i];
        }
        say(strfmt("read back: %d of 3 ok\n", ok));
        next(4);
    } else if (s == 4 && f >= 5) {
        for (int i = 0; i < 3; i++) hist_undo();
        int same = 0;
        for (int i = 0; i < 3; i++) {
            TabState* t = tab_get(kCells[i].tab);
            same += t && t->now == t->game;
        }
        say(strfmt("3 x Undo: tables as in the game: %d of 3; redo steps: %d; unsaved tables: %d\n", same, (int)tab_redo_.size(), tables_unsaved()));
        next(5);
    } else if (s == 5 && f >= 5) {
        const int n = save_all(true);
        say(strfmt("Save all again: %d saved, build %s\n", n, job_ ? "started" : "not started"));
        next(6);
    } else if (s == 6 && f >= 2 && !job_) {
        std::error_code ec;
        int gone = 0;
        for (int i = 0; i < 3; i++) {
            TabState* t = tab_get(kCells[i].tab);
            gone += !fs::exists(tab_json(work_root(), t->k, t->file), ec);
        }
        const bool ex = fs::exists(out_exe, ec), ov = fs::exists(out_ovl, ec);
        say(strfmt("after Undo + Save all: json files gone %d of 3; built SLUS_009.22 %s, ST1.BIN %s; unsaved tables: %d\n", gone,
                   ex ? "STILL THERE" : "dropped", ov ? "STILL THERE" : "dropped", tables_unsaved()));
        say(gone == 3 && !ex && !ov ? "RESULT: ok\n" : "RESULT: MISMATCH\n");
        next(100);
    }
}

// 02.11.2026 (4.2.18 rest, b2b_tables): --table-merge-probe - items.json and the ST1 roster.json written as by hand (a key of the
// modder's on top, in an entry, in a variant and a record; an entry the table never touches), read by the tables; cells edited
// (Items #28 Effect, #22 Stack, Door scenes 2 name, Dinosaurs ST1 #0 HP and #3 place), Save all and the build; the files and every
// byte of the built files checked; the edited cells back as in the game, Save all again: <shot>.merge.txt
void App::tables_merge_probe_tick() {
    if (tab_merge_probe_ <= 0 || tab_merge_probe_ >= 100 || !disc_.is_open()) return;
    auto say = [&](const std::string& s) {
        tab_merge_log_ += s;
        write_text(u8path(shot_path + ".merge.txt"), tab_merge_log_);
    };
    const int s = tab_merge_probe_, f = frame_no - tab_merge_at_;
    auto next = [&](int to) {
        tab_merge_probe_ = to;
        tab_merge_at_ = frame_no;
    };
    if (frame_no > 9000) {
        say(strfmt("FAIL: timed out at step %d\n", s));
        next(100);
        return;
    }
    static int fails = 0, b28 = 0, st22 = 0, hp0 = 0, hp1 = 0, z3 = 0, c28 = 0, c40 = 0;
    static std::string nm2;
    static json hand_items, hand_roster;
    auto check = [&](bool ok, const std::string& what) {
        say(strfmt("  %s: %s\n", ok ? "ok" : "MISMATCH", what.c_str()));
        fails += !ok;
    };
    auto col = [](Kind k, const char* key, int t) -> const TabCol* {
        int n = 0;
        const TabCol* c = tab_cols(k, n);
        for (int i = 0; i < n; i++)
            if (!strcmp(c[i].key, key) && c[i].t == t) return &c[i];
        return nullptr;
    };
    const fs::path pi = tab_json(work_root(), K_EXE_ITEMS, "SLUS_009.22"), pd = tab_json(work_root(), K_EXE_DOORS, "SLUS_009.22"),
                   pr = tab_json(work_root(), K_ROSTER, "ST1.BIN");
    auto file = [&](const fs::path& p) {
        json j;
        std::string err;
        return read_json(p, j, err) && j.is_object() ? j : json::object();
    };
    auto entry = [&](const json& j, const char* list, const char* id, int v) {
        if (j.is_object() && j.contains(list) && j[list].is_array())
            for (auto& e : j[list])
                if (e.is_object() && e.contains(id) && e[id].is_number() && e[id].get<int>() == v) return e;
        return json::object();
    };
    auto count = [](const json& j, const char* list) { return j.contains(list) && j[list].is_array() ? (int)j[list].size() : -1; };
    TabState* ti = tab_get("items");
    TabState* td = tab_get("door_scenes");
    TabState* tr = tab_get("roster:ST1");
    if (!ti || !td || !tr || tr->voff.empty() || tr->now.size() < 4) {
        say("FAIL: no tables\n");
        next(100);
        return;
    }
    const int voff = (int)tr->voff[0];
    // every byte of a built file against the disc's with the expected cells changed
    auto built = [&](const char* name, const Bytes& disc, auto expect) {
        Bytes b, want = disc;
        read_file(work_root() / "other" / u8path(name), b);
        expect(want);
        int diff = 0;
        for (size_t k = 0; k < b.size() && k < disc.size(); k++) diff += b[k] != disc[k];
        check(b == want, strfmt("built %s: %d bytes, %d unlike the disc, every byte as expected", name, (int)b.size(), diff));
    };
    auto put_s16 = [](Bytes& b, uint32_t o, int v) {
        b[o] = (uint8_t)(v & 0xFF);
        b[o + 1] = (uint8_t)((v >> 8) & 0xFF);
    };
    auto item_at = [](int id, int k) { return exe_off(0x800A576Cu + 12u * (uint32_t)id) + (uint32_t)k; };
    const uint32_t name_at = exe_off(0x800A87D0u + 40u * 2 + 0x20);
    Bytes dov;
    if (const DiscFile* df = disc_.find("ST1.BIN")) disc_.read_file(*df, dov);
    if (s == 1 && frame_no >= 30) {
        fails = 0;
        std::error_code ec;
        for (const fs::path& p : {pi, pd, pr}) fs::remove(p, ec);
        say(strfmt("work folder: %s\n", path_u8(work_root()).c_str()));
        const json& g = ti->game;
        c28 = num_of(g[28], "class") + 2;
        c40 = num_of(g[40], "class") + 1;
        hp1 = num_of(tr->game[1], "hp") + 10;
        hand_items = {{"format", "dc-items-table-1"}, {"made_by", "hand (probe)"},
                      {"items", json::array({json{{"id", 28}, {"name", "Med. Pak S"}, {"note", "by hand"}, {"class", c28}},
                                             json{{"id", 40}, {"class", c40}, {"comment", "by hand, the table never touches it"}}})}};
        hand_roster = {{"format", "dc-roster-1"}, {"stage", 1}, {"note", "by hand"},
                       {"variants", json::array({json{{"offset", voff}, {"tag", "by hand"},
                                                      {"dinosaurs", json::array({json::object(), json{{"hp", hp1}, {"tag", "by hand"}}})}}})}};
        fs::create_directories(pi.parent_path(), ec);
        fs::create_directories(pr.parent_path(), ec);
        write_text(pi, hand_items.dump(1));
        write_text(pr, hand_roster.dump(1));
        for (TabState* t : {ti, td, tr}) {   // as if opened with these files
            tab_read_saved(*t);
            t->now = t->hist = t->saved;
        }
        say("hand-written files read by the tables:\n");
        check(ti->err.empty() && tr->err.empty(), ti->err.empty() && tr->err.empty() ? std::string("both read") : "errors: " + ti->err + " " + tr->err);
        check(num_of(ti->saved[28], "class") == c28 && num_of(ti->saved[40], "class") == c40,
              strfmt("Items #28 class %d, #40 class %d (the game's %d, %d)", num_of(ti->saved[28], "class"), num_of(ti->saved[40], "class"),
                     num_of(g[28], "class"), num_of(g[40], "class")));
        check(num_of(tr->saved[1], "hp") == hp1, strfmt("Dinosaurs ST1 #1 HP %d (the game's %d)", num_of(tr->saved[1], "hp"), num_of(tr->game[1], "hp")));
        say("edits (each a step):\n");
        b28 = num_of(g[28], "b") == 1 ? 2 : 1;
        put_part(ti->now[28], TC_EFFECT, b28);
        tables_history(true);
        say("  " + tab_undo_.back().what + "\n");
        st22 = ((num_of(g[22], "a") >> 8) & 0xFF) + 6;
        put_part(ti->now[22], TC_STACK, st22);
        tables_history(true);
        say("  " + tab_undo_.back().what + "\n");
        nm2 = str_of(td->game[2], "name");
        if (nm2.empty()) nm2 = "X";
        else nm2[0] = nm2[0] == 'X' ? 'Y' : 'X';
        td->now[2]["name"] = nm2;
        tables_history(true);
        say("  " + tab_undo_.back().what + "\n");
        hp0 = num_of(tr->game[0], "hp") + 150;
        tr->now[0]["hp"] = hp0;
        tables_history(true);
        say("  " + tab_undo_.back().what + "\n");
        z3 = num_of(tr->game[3], "z") + 500;
        tr->now[3]["z"] = z3;
        tables_history(true);
        say("  " + tab_undo_.back().what + "\n");
        next(2);
    } else if (s == 2 && f >= 5) {
        const int n = save_all(true);
        say(strfmt("Save all: %d saved, build %s, unsaved tables now %d\n", n, job_ ? "started" : "NOT started", tables_unsaved()));
        const json ji = file(pi), jd = file(pd), jr = file(pr);
        say("items.json:\n" + ji.dump(1) + "\nroster.json:\n" + jr.dump(1) + "\ndoor_scenes.json:\n" + jd.dump(1) + "\n");
        const json e28 = entry(ji, "items", "id", 28), e22 = entry(ji, "items", "id", 22), e40 = entry(ji, "items", "id", 40);
        check(ji.value("made_by", std::string()) == "hand (probe)", "items.json: the key on top kept");
        check(e28.value("note", std::string()) == "by hand" && e28.value("class", -1) == c28 && e28.value("b", -1) == b28,
              "items #28: its note and class by hand kept, b written");
        check(e40 == hand_items["items"][1], "items #40 (never touched): as written by hand");
        check(e22.value("a", -1) == ((num_of(ti->game[22], "a") & 0xFF) | (st22 << 8)), "items #22: a written (Stack in byte 1)");
        check(count(ji, "items") == 3 && ji["items"][0].is_object() && ji["items"][0].value("id", -1) == 22, "items.json: 3 entries, the new one in the order of the rows");
        const json e2 = entry(jd, "scenes", "index", 2);
        check(count(jd, "scenes") == 1 && e2.value("name", std::string()) == nm2, "door_scenes.json: scene 2 with its name (the build's key)");
        const json v = entry(jr, "variants", "offset", voff);
        const json want_d = json::array({json{{"hp", hp0}}, json{{"hp", hp1}, {"tag", "by hand"}}, json::object(), json{{"z", z3}}});
        check(jr.value("note", std::string()) == "by hand" && v.value("tag", std::string()) == "by hand" && v.contains("dinosaurs") && v["dinosaurs"] == want_d,
              "roster.json: the keys on top and in the variant kept; records #0 hp, #1 by hand as it was, #2 {}, #3 z");
        next(3);
    } else if (s == 3 && f >= 2 && !job_) {
        say(strfmt("build done: %s\n", status_.c_str()));
        built("SLUS_009.22", exe().data, [&](Bytes& b) {
            b[item_at(28, 2)] = (uint8_t)b28;
            b[item_at(28, 3)] = (uint8_t)c28;
            b[item_at(40, 3)] = (uint8_t)c40;
            b[item_at(22, 1)] = (uint8_t)st22;
            memset(&b[name_at], 0, 8);
            memcpy(&b[name_at], nm2.data(), std::min<size_t>(8, nm2.size()));
        });
        built("ST1.BIN", dov, [&](Bytes& b) {
            put_s16(b, voff + 10, hp0);
            put_s16(b, voff + 24 + 10, hp1);
            put_s16(b, voff + 72 + 8, z3);
        });
        say("back as in the game (each a step): Items #28 Effect, Door scenes 2 name, Dinosaurs ST1 #0 HP, #3 place\n");
        copy_cell(ti->now[28], ti->game[28], *col(K_EXE_ITEMS, "b", TC_EFFECT));
        tables_history(true);
        copy_cell(td->now[2], td->game[2], *col(K_EXE_DOORS, "name", TC_NAME));
        tables_history(true);
        copy_cell(tr->now[0], tr->game[0], *col(K_ROSTER, "hp", TC_S16));
        tables_history(true);
        copy_cell(tr->now[3], tr->game[3], *col(K_ROSTER, "x", TC_PLACE));
        tables_history(true);
        next(4);
    } else if (s == 4 && f >= 5) {
        const int n = save_all(true);
        say(strfmt("Save all again: %d saved, build %s, unsaved tables now %d\n", n, job_ ? "started" : "NOT started", tables_unsaved()));
        next(5);
    } else if (s == 5 && f >= 2 && !job_) {
        std::error_code ec;
        const json ji = file(pi), jr = file(pr);
        say("items.json:\n" + ji.dump(1) + "\nroster.json:\n" + jr.dump(1) + "\n");
        const json e28 = entry(ji, "items", "id", 28);
        check(ji.value("made_by", std::string()) == "hand (probe)" && count(ji, "items") == 3, "items.json: the key on top and 3 entries kept");
        check(!e28.contains("b") && e28.value("note", std::string()) == "by hand" && e28.value("class", -1) == c28, "items #28: b gone (as in the game), note and class kept");
        check(entry(ji, "items", "id", 40) == hand_items["items"][1], "items #40: as written by hand");
        check(!fs::exists(pd, ec), "door_scenes.json: gone (its only entry was the table's, back as in the game)");
        check(jr == hand_roster, "roster.json: exactly as written by hand again");
        built("SLUS_009.22", exe().data, [&](Bytes& b) {
            b[item_at(28, 3)] = (uint8_t)c28;
            b[item_at(40, 3)] = (uint8_t)c40;
            b[item_at(22, 1)] = (uint8_t)st22;
        });
        built("ST1.BIN", dov, [&](Bytes& b) { put_s16(b, voff + 24 + 10, hp1); });
        say(fails ? strfmt("RESULT: MISMATCH (%d)\n", fails) : std::string("RESULT: ok\n"));
        next(100);
    }
}

// 02.11.2026 (4.2.18 rest, b2b_tables): --table-hist-probe - three steps in Items (#100 class, #29 Effect, #22 Stack) while the room
// of --select is shown, the History window open, the first step clicked (the jump a click makes): Items shown at #100, marked, in
// the table's view; the two later steps undone: <shot>.tabhist.txt
void App::tables_hist_probe_tick() {
    if (tab_hist_probe_ <= 0 || tab_hist_probe_ >= 100 || !disc_.is_open()) return;
    auto say = [&](const std::string& s) {
        tab_hist_log_ += s;
        write_text(u8path(shot_path + ".tabhist.txt"), tab_hist_log_);
    };
    const int s = tab_hist_probe_, f = frame_no - tab_hist_at_;
    auto next = [&](int to) {
        tab_hist_probe_ = to;
        tab_hist_at_ = frame_no;
    };
    if (frame_no > 9000) {
        say(strfmt("FAIL: timed out at step %d\n", s));
        next(100);
        return;
    }
    TabState* t = tab_get("items");
    if (!t || t->now.size() <= 100) {
        say("FAIL: no Items table\n");
        next(100);
        return;
    }
    auto shown = [&]() { return strfmt("%s, %s", sel_.f ? sel_.f->name.c_str() : "-", sel_.k == K_EXE_ITEMS ? "the Items table" : "another view"); };
    if (s == 1 && frame_no >= 40) {
        say("shown: " + shown() + "\n");
        t->now[100]["class"] = num_of(t->game[100], "class") + 1;
        tables_history(true);
        tab_hist_serials_.push_back(tab_undo_.back().serial);
        put_part(t->now[29], TC_EFFECT, num_of(t->game[29], "b") == 3 ? 2 : 3);
        tables_history(true);
        tab_hist_serials_.push_back(tab_undo_.back().serial);
        put_part(t->now[22], TC_STACK, ((num_of(t->game[22], "a") >> 8) & 0xFF) + 6);
        tables_history(true);
        tab_hist_serials_.push_back(tab_undo_.back().serial);
        for (const HistRow& r : hist_rows()) say(strfmt("step %llu: %s [%s, row %d]\n", (unsigned long long)r.serial, r.what.c_str(), r.room.c_str(), r.row));
        show_history_ = true;
        next(2);
    } else if (s == 2 && f >= 10) {
        say(strfmt("History: step %llu clicked\n", (unsigned long long)tab_hist_serials_[0]));
        hist_jump(tab_hist_serials_[0]);
        next(3);
    } else if (s == 3 && f >= 20) {
        uint64_t cur = 0;
        for (const HistRow& r : hist_rows())
            if (r.done) cur = std::max(cur, r.serial);
        const bool undone = t->now[29] == t->game[29] && t->now[22] == t->game[22] && t->now[100] != t->game[100];
        const bool in_view = tab_focus_seen_ == 1 && tab_focus_y_[0] >= tab_focus_y_[1] && tab_focus_y_[0] < tab_focus_y_[2];
        say("shown: " + shown() + "\n");
        say(strfmt("current step %llu (expected %llu); steps 2 and 3 undone, step 1 kept: %s\n", (unsigned long long)cur,
                   (unsigned long long)tab_hist_serials_[0], undone ? "yes" : "NO"));
        say(strfmt("marked row %d (expected 100): drawn %s, its top at y %.0f, the table's view y %.0f..%.0f: %s\n", tab_focus_key_ == "items" ? tab_focus_row_ : -1,
                   tab_focus_seen_ < 0 ? "no" : "yes", tab_focus_y_[0], tab_focus_y_[1], tab_focus_y_[2], in_view ? "in view" : "NOT in view"));
        const bool ok = sel_.k == K_EXE_ITEMS && cur == tab_hist_serials_[0] && undone && tab_focus_key_ == "items" && tab_focus_row_ == 100 && in_view;
        say(ok ? "RESULT: ok\n" : "RESULT: MISMATCH\n");
        next(100);
    }
}

}  // namespace dc
