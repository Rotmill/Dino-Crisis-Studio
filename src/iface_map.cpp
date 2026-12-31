// The inventory's MAP screen of the game: its elements, its tables in the program, its software render (iface_map.h).
// 21.11.2026: everything here is read from the game's code; the functions and addresses named are USA v1.1's (SLUS_009.22). 25.12.2026
// (S191): in every other program they are found by the same code (ui_map_read).
#include "iface_map.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <iostream>
#include <set>
#include <sstream>

#include "../deps/stb/stb_image.h"
#include "convert.h"
#include "export.h"

namespace dc {

namespace {

// ---------------------------------------------------------------- the elements

// colors: 0xRRGGBB (the code has them as the GPU's 0xBBGGRR)
const std::vector<UiColor> kCol = {
    {"room_unseen", "Rooms", "Room not visited", "The floor's map found, the room not visited yet (layer 3)", {0x101010, 0x101010}, false, "func_8006D848: 8006DB00 lui 0x10 / 8006DB04 ori 0x1010; 8006DAA4 / 8006DAEC (the dot's room: the color Destination covers it)"},
    {"room_seen", "Rooms", "Room visited", "A room she has been in (layer 2)", {0x001000, 0x001000}, false, "8006DB98 addiu 0x1000"},
    {"here", "Rooms", "Your position", "Her room and the legend's square of YOUR POSITION (layer 1)", {0x000060, 0x000060}, false, "8006DBD0 lui 0x60 (room); 8006D008 0x600000 (legend)"},
    {"target", "Rooms", "Destination", "The room to go to and the legend's square of DESTINATION; pulses (layer 1)", {0x200000, 0x600000}, true,
     "func_80071C50(0x20, 0x60, 4): 8006DC1C (room), 8006CFDC (legend)"},
    {"room_lines", "Rooms", "Lines", "Lines over a room (command 3: a line of 4 points)", {0x606060, 0x606060}, false, "8006E2C0 lui 0x4C60 / 8006E2CC ori 0x6060"},
    {"room_blocks", "Rooms", "Blocks", "Grey blocks (command 8)", {0x606060, 0x606060}, false, "8006E0E8 lui 0x6060 / 8006E100 ori 0x6060"},
    {"room_hatch", "Rooms", "Hatching", "The lines over a hatched part, every 2 pixels across or 4 lines down (commands 7, 6)", {0xC0C0C0, 0xC0C0C0}, false,
     "8006DC48 lui 0x40C0 / 8006DC4C ori 0xC0C0"},
    {"door_locked", "Doors", "Door locked", "A door mark (commands 4, 20) while it is locked", {0xFF4040, 0xFF4040}, false, "8006E228 lui 0x40 / 8006E230 ori 0x40FF"},
    {"door_key", "Doors", "Door: key found", "Locked, its key found; pulses", {0x200000, 0xFF0000}, true, "func_80071C50(0x20, 0xFF, 4) at 8006E218"},
    {"door_open", "Doors", "Door opened", "", {0xC0C0C0, 0xC0C0C0}, false, "8006E1FC lui 0xC0 / 8006E234 ori 0xC0C0"},
    {"floor_name", "Floor", "Floor name", "The tint of its letters (func_800675AC's a2 = 0x6098 at 8006D754). Its words: All texts, messages 0x110..0x116",
     {0x986000, 0x986000}, false, "8006D754: a2 = 0x6098"},
    {"floor_arrows", "Floor", "Arrows", "The tint of the arrows; pulses", {0x404040, 0xA0A0A0}, true, "func_80071C50(0x404040, 0xA0A0A0, 4) at 8006D7A8, 8006D7F8"},
    {"compass_needle_back", "Compass", "Needle, back", "The needle's two back corners (the needle turns with her)", {0x404050, 0x404050}, false, "8006D5D4 lui 0x3050 / ori 0x4040"},
    {"compass_needle_tip", "Compass", "Needle, tip", "", {0xC0C0D0, 0xC0C0D0}, false, "8006D5DC lui 0x30D0 / ori 0xC0C0"},
    {"tab_picked", "Frame", "Tab picked", "The tint of the picked tab's plate: while a tab is chosen and on the pages ITEM and EQUIP. The open map has no tabs", {0x6840C8, 0x6840C8}, false, "func_80067F60: 0x02C84068 (80067FE8)"},
    {"mark_save_tint", "Marks", "Save point tint", "The tint of the save point mark (map and legend)", {0xA08000, 0xA08000}, false, "0x020080A0: 8006DCB4 (map), 8006D058 (legend)"},
};

inline uint32_t rgba(int r, int g, int b) {
    return (uint32_t)std::clamp(r, 0, 255) | (uint32_t)std::clamp(g, 0, 255) << 8 | (uint32_t)std::clamp(b, 0, 255) << 16 | 0xFF000000u;
}
inline int ch(uint32_t c, int s) { return (int)((c >> s) & 0xFF); }

// func_80071C50(a, b, 4): 16 frames from b to a, 16 back (LoadAverageCol: a * t + b * (4096 - t))
uint32_t pulse(uint32_t a, uint32_t b, int frame) {
    int k = frame & 15;
    if (frame & 16) k = 16 - k;
    const int t = k << 8;
    uint32_t o = 0;
    for (int s = 0; s < 24; s += 8) o |= (uint32_t)((ch(a, s) * t + ch(b, s) * (4096 - t)) >> 12) << s;
    return o;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return s.substr(i);
}

}  // namespace

const std::vector<UiColor>& ui_map_colors() { return kCol; }
const UiColor* ui_map_color(const std::string& id) {
    for (auto& c : kCol) if (id == c.id) return &c;
    return nullptr;
}

std::array<uint32_t, 2> ui_color_of(const UiColors* mod, const std::string& id) {
    if (mod) {
        auto it = mod->find(id);
        if (it != mod->end()) return it->second;
    }
    const UiColor* c = ui_map_color(id);
    return c ? std::array<uint32_t, 2>{c->game[0], c->game[1]} : std::array<uint32_t, 2>{0x808080, 0x808080};
}

bool ui_colors_read(const fs::path& p, UiColors& out, std::string* why) {
    out.clear();
    Bytes b;
    if (!read_file(p, b)) return false;
    std::istringstream in(std::string(b.begin(), b.end()));
    std::string line, bad;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string id = trim(line.substr(0, eq));
        const UiColor* c = ui_map_color(id);
        uint32_t v[2] = {0, 0};
        int n = 0;
        std::istringstream vs(line.substr(eq + 1));
        std::string w;
        while (n < 2 && vs >> w) {
            if (!w.empty() && w[0] == '#') w.erase(0, 1);
            else if (w.size() > 2 && w[0] == '0' && (w[1] == 'x' || w[1] == 'X')) w.erase(0, 2);
            char* e = nullptr;
            const unsigned long x = strtoul(w.c_str(), &e, 16);
            if (w.size() != 6 || !e || *e) break;
            v[n++] = (uint32_t)x;
        }
        if (!c || !n) {
            bad += (bad.empty() ? "" : ", ") + id;
            continue;
        }
        out[id] = {v[0], c->pulse && n > 1 ? v[1] : v[0]};   // one color for a pulse: it stays
    }
    if (why) *why = bad.empty() ? std::string() : "not known or not #RRGGBB: " + bad;
    return true;
}

bool ui_colors_write(const fs::path& p, const UiColors& cols) {
    std::string t = "# Dino Crisis ME Studio: colors of the map screen (id = #RRGGBB; a pulse - two: #RRGGBB #RRGGBB). Only those not as the game has them\n";
    int n = 0;
    for (auto& c : kCol) {
        auto it = cols.find(c.id);
        if (it == cols.end()) continue;
        const auto& v = it->second;
        if (v[0] == c.game[0] && v[1] == c.game[1]) continue;
        t += c.pulse ? strfmt("%s = #%06X #%06X\n", c.id, v[0], v[1]) : strfmt("%s = #%06X\n", c.id, v[0]);
        n++;
    }
    std::error_code ec;
    if (!n) {
        fs::remove(p, ec);
        return true;
    }
    return write_text(p, t, WF_DISK);
}

// ---------------------------------------------------------------- the tables of the program
// 25.12.2026 (S191): the program differs from disc to disc, the functions that draw the screen do not: each is found by its shape
// (script.h), an address is read where its instructions make it. The offsets are the instructions' numbers from the function's start
namespace {

const CodeShape kPage = {90, 0x27BD0000u, 0xEAE1789EAEB193EBull};       // func_8006CF90 of USA v1.1
const CodeShape kCompass = {184, 0x27BD0000u, 0x01441E91DD142743ull};   // func_8006D328
const CodeShape kRooms = {292, 0x27BD0000u, 0x0EF17AD320B14E8Eull};     // func_8006D848
const CodeShape kFrame = {62, 0x27BD0000u, 0xA20BBDD64F8787ACull};      // func_80067F60

const char* const kFloorName[7] = {"Facility 1F", "Facility 2F", "Facility B1", "Facility Outdoors", "Outdoors B1", "Facility B2", "Facility B3"};

// the number a lui and the instruction with the low half make
uint32_t made(const ExeImage& x, uint32_t fn, int hi, int lo) {
    const uint32_t a = x.u32(fn + 4u * hi), b = x.u32(fn + 4u * lo);
    return (a << 16) + (b >> 26 == 13 ? b & 0xFFFFu : (uint32_t)(int32_t)(int16_t)b);
}
bool is_jal(uint32_t w) { return w >> 26 == 3; }
uint32_t jal_to(uint32_t w) { return 0x80000000u | (w & 0x03FFFFFFu) << 2; }
// the n-th call of a function's first words (0: none)
uint32_t call_of(const ExeImage& x, uint32_t fn, int n, int words) {
    for (int i = 0; i < words; i++)
        if (is_jal(x.u32(fn + 4u * i)) && n-- == 0) return jal_to(x.u32(fn + 4u * i));
    return 0;
}
// the addresses the first words of a function make, in the order of their low halves; add - by addiu only (a table's start)
std::vector<uint32_t> made_by(const ExeImage& x, uint32_t fn, int words, bool add) {
    std::vector<uint32_t> o;
    uint32_t hi[32] = {};
    bool has[32] = {};
    for (int i = 0; i < words; i++) {
        const uint32_t w = x.u32(fn + 4u * i), op = w >> 26, rs = w >> 21 & 31, rt = w >> 16 & 31;
        if (op == 15) {
            hi[rt] = w << 16;
            has[rt] = true;
            continue;
        }
        const bool load = op >= 32 && op <= 38;
        if (has[rs] && (op == 9 || (!add && (op == 13 || load))))
            o.push_back(hi[rs] + (op == 13 ? w & 0xFFFFu : (uint32_t)(int32_t)(int16_t)w));
        if (op == 9 || op == 13 || load) has[rt] = false;
        else if (op == 0) has[w >> 11 & 31] = false;
    }
    return o;
}

}  // namespace

bool ui_map_read(const ExeImage& prog, UiMapData& d) {
    d = UiMapData();
    auto fail = [&](const char* w) {
        d.floors.clear();
        d.why = w;
        return false;
    };
    if (!prog.ok()) return fail("The map screen is not shown: the image's program is not read");
    ExeImage run;   // a program with its translators' code first (the Polish, the Arabic, PT-BR): as it is once that has run
    const bool packed = (!exe_plain(prog) || !code_find(prog, kRooms)) && exe_unpack(prog, kRooms, run);
    const ExeImage& x = packed ? run : prog;
    const uint32_t page = code_find(x, kPage), comp = code_find(x, kCompass), rooms = code_find(x, kRooms), frame = code_find(x, kFrame);
    if (!page || !comp || !rooms || !frame) return fail("The map screen is not shown: its code is not found in this disc's program (another build of the game)");
    auto bad = [&] { return fail("The map screen is not shown: its tables are not found in this disc's program"); };
    UiMapAt& A = d.at;
    A.save_line = made(x, page, 34, 35);
    A.mark_save = made(x, page, 44, 45);
    A.destination = made(x, page, 52, 53);
    A.your_position = made(x, page, 60, 61);
    A.background = made(x, page, 84, 85);
    A.ring = made(x, comp, 179, 180);
    A.dot = made(x, rooms, 97, 98);
    A.tabs = made(x, frame, 5, 6);
    A.plate = made(x, frame, 29, 30);
    A.name = made(x, frame, 42, 43);
    A.portrait = made(x, frame, 50, 51);
    const uint32_t t_comp = made(x, comp, 1, 2), t_needle = made(x, comp, 124, 125), t_org = made(x, rooms, 1, 17), t_n = made(x, rooms, 4, 5),
                   t_rec = made(x, rooms, 47, 48);
    // the floor's function (8006D690: its code is not the same on the Japanese disc): the one that calls the rooms'
    uint32_t call = 0;
    for (uint32_t a = x.addr; x.has(a, 4) && !call; a += 4)
        if (x.u32(a) == (3u << 26 | (rooms & 0x0FFFFFFFu) >> 2)) call = a;
    uint32_t fl0 = call;
    for (int i = 0; call && i < 256 && (x.u32(fl0) & 0xFFFF8000u) != 0x27BD8000u; i++) fl0 -= 4;   // back to its addiu sp, sp, -N
    if (!call || (x.u32(fl0) & 0xFFFF8000u) != 0x27BD8000u) return bad();
    // the names' places: the first address it makes. The name: its call after the tint 0x6098 (a2), a3 = the message's number + the floor
    const std::vector<uint32_t> places = made_by(x, fl0, 24, true);
    uint32_t say = 0;
    int msg = -1;
    for (uint32_t a = fl0; a < call && !say; a += 4) {
        const uint32_t w = x.u32(a);
        if (w == 0x24066098u) msg = 0;   // addiu a2, zero, 0x6098
        else if (msg == 0 && (w & 0xFC1F0000u) == 0x24070000u) msg = (int)(w & 0xFFFFu);   // addiu a3, .., the number
        else if (msg > 0 && is_jal(w)) say = jal_to(w);
    }
    // that call's two: the message's letters (its offsets, the letters), the drawing (through one more; the letters' widths, none on the Japanese)
    const uint32_t f_msg = say ? call_of(x, say, 0, 21) : 0, f_draw = say ? call_of(x, say, 1, 21) : 0, f_let = f_draw ? call_of(x, f_draw, 0, 8) : 0;
    const std::vector<uint32_t> text = f_msg ? made_by(x, f_msg, 9, true) : std::vector<uint32_t>();
    if (places.empty() || text.size() < 2 || !f_let) return bad();
    bool half = false;   // the offsets of 16 bits (the Polish)
    for (int i = 0; i < 9; i++) half = half || x.u32(f_msg + 4u * i) >> 26 == 33;
    memset(d.glyph_w, 14, sizeof d.glyph_w);
    const std::vector<uint32_t> wid = made_by(x, f_let, 24, true);
    if (!wid.empty() && x.has(wid[0], sizeof d.glyph_w)) memcpy(d.glyph_w, x.ptr(wid[0]), sizeof d.glyph_w);
    // the arrows: its calls of the page's sprite function, the first and the second
    const uint32_t f_spr = call_of(x, page + 4 * 35, 0, 12);
    std::vector<uint32_t> arrows;
    for (uint32_t a = fl0; a < call; a += 4)
        if (is_jal(x.u32(a)) && jal_to(x.u32(a)) == f_spr)
            for (uint32_t b = a + 4; b > fl0; b -= 4)   // its a0: ori a0, a0, .. after lui a0
                if ((x.u32(b) & 0xFFFF0000u) == 0x34840000u && (x.u32(b - 4) & 0xFFFF0000u) == 0x3C040000u) {
                    arrows.push_back(made(x, b - 4, 0, 1));
                    break;
                }
    if (arrows.size() != 2) return bad();
    A.arrow_up = arrows[0];
    A.arrow_down = arrows[1];
    if (!x.has(t_org, 28) || !x.has(t_rec, 28) || !x.has(t_n, 7) || !x.has(t_comp, 28) || !x.has(places[0], 28) || !x.has(t_needle, 24) || !x.has(text[0], 4u * (msg + 7)))
        return bad();
    for (int i = 0; i < 3; i++) {   // SVECTORs
        d.needle[i][0] = s16(x.ptr(t_needle + 8u * i));
        d.needle[i][1] = s16(x.ptr(t_needle + 8u * i + 4));
    }
    for (int fl = 0; fl < 7; fl++) {
        UiMapFloor F;
        F.ox = s16(x.ptr(t_org + 4 * fl));
        F.oy = s16(x.ptr(t_org + 4 * fl + 2));
        F.name_x = s16(x.ptr(places[0] + 4 * fl));
        F.name_y = s16(x.ptr(places[0] + 4 * fl + 2));
        F.comp_x = s16(x.ptr(t_comp + 4 * fl));
        F.comp_y = s16(x.ptr(t_comp + 4 * fl + 2));
        const int n = *x.ptr(t_n + fl);
        const uint32_t rec = x.u32(t_rec + 4 * fl);
        if (n < 1 || n > 64 || !x.has(rec, 16u * n)) return bad();
        for (int i = 0; i < n; i++) {
            const uint8_t* r = x.ptr(rec + 16u * i);
            const uint32_t vp = le32(r), cp = le32(r + 4);
            UiMapRec R;
            R.seen_bit = r[8];
            R.key = r[9] << 8 | r[10];
            R.kind = r[11];
            if (!x.has(cp, 8)) return bad();
            int need = x.ptr(cp)[1];
            if (fl == 2 && i == 4 && x.has(cp + 8, 8)) need = std::max(need, 1 + x.ptr(cp + 8)[1]);   // its special case (rooms)
            // none: the record draws nothing (ST60E's; the code counts down from the first's count, 0 - no turn)
            if (need > 255 || (need > 0 && !x.has(cp, 8u * need))) return bad();
            for (int k = 0; k < need; k++) {
                UiMapCmd C;
                memcpy(C.c, x.ptr(cp + 8u * k), 8);
                if (C.c[0] == 0 || C.c[0] == 1 || C.c[0] == 3)
                    for (int j = 0; j < (C.c[0] == 0 ? 3 : 4); j++) {
                        const uint32_t a = vp + 4u * C.c[4 + j];
                        if (!x.has(a, 4)) return bad();
                        C.pt[j][0] = s16(x.ptr(a)) + F.ox;
                        C.pt[j][1] = s16(x.ptr(a) + 2) + F.oy;
                    }
                R.cmds.push_back(C);
            }
            F.recs.push_back(std::move(R));
        }
        // its name (func_80067584 of USA v1.1: message 0x110 + floor)
        const uint32_t a = text[1] + 2u * (half ? (uint32_t)(int32_t)s16(x.ptr(text[0] + 2u * (msg + fl))) : x.u32(text[0] + 4u * (msg + fl)));
        for (int i = 0; i < 64 && x.has(a + 2u * i, 2); i++) {
            const uint16_t c = le16(x.ptr(a + 2u * i));
            if (c == 0xA000) break;
            F.text.push_back(c);
        }
        F.name = kFloorName[fl];
        d.floors.push_back(std::move(F));
    }
    d.ok = true;
    return true;
}

// ---------------------------------------------------------------- the pictures of the image open
namespace {

struct SprPart { int u, v, w, h, dx, dy; };
// a sprite's parts (func_8006AD34): {u, v, w, h, count (the first), -, s8 dx, s8 dy}
std::vector<SprPart> sprite_parts(const RamBlock& b, uint32_t desc) {
    std::vector<SprPart> o;
    if (desc < b.dest || (size_t)(desc - b.dest) + 8 > b.data.size()) return o;
    const size_t at = desc - b.dest;
    const int n = b.data[at + 4] & 0x1F;
    for (int i = 0; i < n && at + 8u * i + 8 <= b.data.size(); i++) {
        const uint8_t* p = &b.data[at + 8u * i];
        if (p[2] >= 2 && p[3] >= 2) o.push_back({p[0], p[1], p[2], p[3], (int8_t)p[6], (int8_t)p[7]});   // less - nothing drawn
    }
    return o;
}

// which sprite draws the picture, on which of its lines (USA v1.1's dy)
struct PicAt { const char* id; uint32_t UiMapAt::*at; int row; };
const PicAt kPicAt[] = {
    {"frame_background", &UiMapAt::background, 0},      {"frame_tab_item", &UiMapAt::tabs, 7},
    {"frame_tab_equip", &UiMapAt::tabs, 26},            {"frame_tab_map", &UiMapAt::tabs, 45},
    {"frame_tab_mix", &UiMapAt::tabs, 64},              {"frame_tab_exit", &UiMapAt::tabs, 83},
    {"frame_tab_plate", &UiMapAt::plate, 0},            {"frame_name", &UiMapAt::name, 0},
    {"frame_portrait", &UiMapAt::portrait, 0},          {"legend_save_point", &UiMapAt::save_line, 0},
    {"legend_save_point_t", &UiMapAt::save_line, 0},    {"legend_dash", &UiMapAt::save_line, 0},
    {"legend_destination", &UiMapAt::destination, 0},
    {"legend_your_position", &UiMapAt::your_position, 0},
    {"floor_arrow_up", &UiMapAt::arrow_up, 0},
    {"floor_arrow_down", &UiMapAt::arrow_down, 0},      {"compass_ring_top", &UiMapAt::ring, 0},
    {"compass_ring_bottom", &UiMapAt::ring, 0},         {"compass_left", &UiMapAt::ring, 0},
    {"compass_top", &UiMapAt::ring, 0},                 {"compass_right", &UiMapAt::ring, 0},
    {"compass_bottom", &UiMapAt::ring, 0},              {"mark_save", &UiMapAt::mark_save, 0},
    {"mark_destination", &UiMapAt::dot, 0},
};

// USA v1.1's list with the disc's windows: a part of a sprite no picture of the list holds is the picture of its line whose own window
// this disc does not take (a word of another length), the widest first; what is left - a further part of that picture (<id>_2, _3)
std::vector<UiTex> pictures_of(const UiMapAt& A, const RamBlock& core) {
    static std::deque<std::string> names;   // the further parts' ids and names (they stay)
    std::vector<UiTex> L = ui_map_textures();
    auto find = [&](const char* id) { return std::find_if(L.begin(), L.end(), [&](const UiTex& t) { return !strcmp(t.id, id); }); };
    std::set<uint32_t> done;
    for (const PicAt& s : kPicAt) {
        const uint32_t desc = A.*(s.at);
        if (!done.insert(desc).second) continue;
        const uint16_t tp = find(s.id)->tpage, cl = find(s.id)->clut;   // a sprite has one page, one palette
        std::vector<SprPart> left;
        std::set<std::string> used;
        for (const SprPart& p : sprite_parts(core, desc)) {
            bool in = false;
            for (const UiTex& t : L)
                if (t.tpage == tp && t.clut == cl && p.u >= t.u && p.v >= t.v && p.u + p.w <= t.u + t.w && p.v + p.h <= t.v + t.h) {
                    in = true;
                    used.insert(t.id);
                }
            if (!in) left.push_back(p);
        }
        if (left.empty()) continue;
        std::stable_sort(left.begin(), left.end(), [](const SprPart& a, const SprPart& b) { return a.w * a.h > b.w * b.h; });
        std::map<std::string, int> more;
        for (const SprPart& p : left) {
            const PicAt* to = nullptr;
            auto far_of = [&](const PicAt* q) { return std::abs(p.dy - q->row) * 2 + (used.count(q->id) ? 1 : 0); };   // its line, a free one first
            for (const PicAt& q : kPicAt)
                if (A.*(q.at) == desc && (!to || far_of(&q) < far_of(to))) to = &q;
            auto it = find(to->id);
            if (!used.count(to->id)) {
                used.insert(to->id);
                it->u = p.u;
                it->v = p.v;
                it->w = p.w;
                it->h = p.h;
                continue;
            }
            const int n = 2 + more[to->id]++;
            if (n > 9) break;
            UiTex t = *it;
            names.push_back(strfmt("%s_%d", to->id, n));
            t.id = names.back().c_str();
            names.push_back(strfmt("%s, part %d", it->name, n));
            t.name = names.back().c_str();
            t.tip = "This disc's words have one more part";
            t.u = p.u;
            t.v = p.v;
            t.w = p.w;
            t.h = p.h;
            L.insert(it + (n - 1), t);
        }
    }
    return L;
}

UiMapData g_map;   // of the image open

}  // namespace

void ui_map_open(Disc& d) {
    ui_map_textures_set({});
    if (!ui_map_read(exe_any(), g_map)) return;
    Vram v;
    RamBlock core;
    if (d.v11 || !ui_map_vram(d, v, core)) return;   // the list is USA v1.1's
    ui_map_textures_set(pictures_of(g_map.at, core));
}
const UiMapData& ui_map_data() { return g_map; }

const UiMapDot* ui_map_dot(int n) {
    static const UiMapDot kDot[4] = {{0x607, 170, 255}, {0x503, 70, 83}, {0x60D, 173, 78}, {0x610, 51, 223}};
    return n >= 0 && n < 4 ? &kDot[n] : nullptr;
}

int ui_map_floor_of(const UiMapData& d, int key) {
    for (size_t f = 0; f < d.floors.size(); f++)
        for (auto& r : d.floors[f].recs) if (r.key == key) return (int)f;
    return -1;
}

// ---------------------------------------------------------------- the render
namespace {

struct Prim {
    int layer = 0, seq = 0;
    int kind = 0;                 // 0 textured quad, 1 flat polygon (3 or 4 points), 2 line, 3 rectangle, 4 shaded triangle
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // 0, 3: [x0, x1) x [y0, y1) of the menu; 2: the ends (both drawn)
    float dv = 1;                 // 0: texels a menu line (1 / the sprite's line scale)
    uint16_t tp = 0, cl = 0;      // 0: the page, the palette, the part's window
    int u = 0, v = 0, tw = 0, th = 0;
    uint32_t col = 0x808080;      // 0xRRGGBB: the fill, the line, the tint of a texture (0x80 - as it is)
    int n = 0;                    // 1: points
    float p[4][2] = {};
    uint32_t gc[3] = {};          // 4: the corners' colors
    const UiTex* rep = nullptr;   // 0: the element whose window has it (its picture of the mod, if any)
    std::string id, id2;
};

struct Build {
    const UiMapSrc& s;
    const UiMapState& st;
    std::vector<Prim> prims;
    int layer = 1, seq = 0;

    uint32_t color(const char* id) const {
        const auto c = ui_color_of(s.colors, id);
        const UiColor* d = ui_map_color(id);
        return d && d->pulse ? pulse(c[0], c[1], st.frame) : c[0];
    }
    static const UiTex* element_of(uint16_t tp, uint16_t cl, int u, int v, int w, int h) {
        for (auto& t : ui_map_textures())
            if ((t.tpage & 0x19F) == (tp & 0x19F) && t.clut == cl && u >= t.u && v >= t.v && u + w <= t.u + t.w && v + h <= t.v + t.h) return &t;
        return nullptr;
    }
    Prim& add(int kind) {
        prims.emplace_back();
        Prim& q = prims.back();
        q.kind = kind;
        q.layer = layer;
        q.seq = seq++;
        return q;
    }
    // func_8006AD34: a sprite of parts; the flags' 0x7F000000 - two lines a row
    void sprite(uint32_t desc, int x, int y, uint16_t tp, uint16_t cl, uint32_t tint, int ys, const char* id2 = nullptr) {
        for (const SprPart& p : sprite_parts(*s.core, desc)) {
            const int w = p.w, h = p.h;   // (the GPU leaves out the last column and row)
            Prim& q = add(0);
            q.x0 = (float)(x + p.dx);
            q.x1 = q.x0 + (w - 1);
            q.y0 = (float)(y + p.dy * ys);
            q.y1 = (float)(y + (p.dy + h - 1) * ys);
            q.dv = 1.0f / ys;
            q.tp = tp;
            q.cl = cl;
            q.u = p.u;
            q.v = p.v;
            q.tw = w;
            q.th = h;
            q.col = tint;
            q.rep = element_of(tp, cl, q.u, q.v, w, h);
            // a part no element holds (the catalog is wrong): the command line's hits show it
            q.id = q.rep ? std::string(q.rep->id) : strfmt("unlisted %02x %04x %d,%d %dx%d", tp, cl, q.u, q.v, w, h);
            if (id2) q.id2 = id2;
        }
    }
    void rect(int x, int y, int w, int h, uint32_t c, const char* id) {   // GP0 0x60 (func_8006AF90)
        Prim& q = add(3);
        q.x0 = (float)x;
        q.y0 = (float)y;
        q.x1 = (float)(x + w);
        q.y1 = (float)(y + h);
        q.col = c;
        q.id = id;
    }
    void line(int x0, int y0, int x1, int y1, uint32_t c, const char* id) {
        Prim& q = add(2);
        q.x0 = (float)x0;
        q.y0 = (float)y0;
        q.x1 = (float)x1;
        q.y1 = (float)y1;
        q.col = c;
        q.id = id;
    }
    void poly(const int (*pt)[2], int n, uint32_t c, const char* id) {
        Prim& q = add(1);
        q.n = n;
        for (int i = 0; i < n; i++) {
            q.p[i][0] = (float)pt[i][0];
            q.p[i][1] = (float)pt[i][1];
        }
        q.col = c;
        q.id = id;
    }
    // func_80067D2C: the letters (16 x 16 cells of the pages 0x2C / 0x3C, palette 0x7E30 / 0x7E31 by the code's bit 0); the
    // menu's text proportional (0x800C5F20 = 14: x += the letter's width), bit 0x4000 - a new line 14 lower
    void text(int x, int y, const std::vector<uint16_t>& t, uint32_t tint, const uint8_t* gw) {
        const int x00 = x;
        for (uint16_t c : t) {
            const int a1 = c & 0x3FF, g = a1 >> 1;
            Prim& q = add(0);
            q.x0 = (float)x;
            q.x1 = (float)(x + 15);
            q.y0 = (float)y;
            q.y1 = (float)(y + 15);
            q.dv = 1;
            q.tp = (a1 & 0x200) ? 0x3C : 0x2C;
            q.cl = (a1 & 1) ? 0x7E31 : 0x7E30;
            q.u = (g & 15) << 4;
            q.v = ((a1 >> 5) << 4) & 0xFF;
            q.tw = q.th = 16;
            q.col = tint;
            q.rep = element_of(q.tp, q.cl, q.u, q.v, 16, 16);
            q.id = "floor_name";
            q.id2 = "letters";
            x += gw[g];
            if (c & 0x4000) {
                x = x00;
                y += 14;
            }
        }
    }
    // func_8006D328: the needle (shaded, turned with her about the vertical: RotMatrix, ApplyMatrixSV; y twice), then the ring
    void compass(const UiMapFloor& F) {
        int base = 0x1000;   // the room's turn of the map (0x611, 0x614: as while flag 3:0x3F is clear)
        switch (st.here) {
            case 0x201: case 0x501: case 0x607: base = 0xC00; break;
            case 0x109: case 0x403: case 0x614: base = 0x1400; break;
            case 0x509: case 0x50A: case 0x611: base = 0x1800; break;
            default: break;
        }
        // the GTE's way: sine and cosine 4096 a unit, the products >> 12
        const double a = (double)((base - st.facing) & 0xFFF) * 6.283185307179586 / 4096.0;
        const int c = (int)std::lround(4096.0 * std::cos(a)), sn = (int)std::lround(4096.0 * std::sin(a));
        auto sh = [](int v) { return v >= 0 ? v >> 12 : -((-v + 4095) >> 12); };
        const auto& vx = s.data->needle;
        Prim& q = add(4);
        for (int i = 0; i < 3; i++) {
            const int x = sh(c * vx[i][0] + sn * vx[i][1]), z = sh(-sn * vx[i][0] + c * vx[i][1]);
            q.p[i][0] = (float)(x + F.comp_x + 28);
            q.p[i][1] = (float)(z * 2 + F.comp_y + 53);
        }
        q.gc[0] = q.gc[1] = color("compass_needle_back");
        q.gc[2] = color("compass_needle_tip");
        q.id = "compass_needle_tip";
        q.id2 = "compass_needle_back";
        sprite(s.data->at.ring, F.comp_x, F.comp_y, 0x3D, 0x7D77, 0x808080, 2);
    }
    void rooms(int fl, const UiMapFloor& F) {
        // the destination dot (ctx 0xFF bit 4), on the floor of its room; that room is the destination then
        const UiMapDot* dot = ui_map_dot(st.mark);
        if (dot && ui_map_floor_of(*s.data, dot->room) == fl) {
            layer = 1;
            sprite(s.data->at.dot, dot->x, dot->y, 0x2D, 0x7D78, 0x808080, 2);
        }
        const int goal = dot ? dot->room : st.target;
        const char* door = st.doors == 2 ? "door_open" : st.doors == 1 ? "door_key" : "door_locked";
        for (size_t i = 0; i < F.recs.size(); i++) {
            const UiMapRec& R = F.recs[i];
            const bool here = R.key == st.here, target = R.key == goal, seen = st.seen >= 2 || here;
            if (R.kind == 1 && !here) continue;
            if (R.kind == 2 && !seen && !(target && dot)) continue;   // (8006DAA0) the story's destination does not show it, the dot's room it does
            const char* fill = "room_unseen";
            layer = 3;
            if (seen) {
                layer = 2;
                fill = "room_seen";
            } else if (st.seen < 1 && !target)
                continue;
            if (here) {
                layer = 1;
                fill = "here";
            }
            if (target) {
                layer = 1;
                fill = "target";
            }
            const uint32_t fc = color(fill);
            size_t j0 = 0;
            size_t cnt = R.cmds.empty() ? 0 : R.cmds[0].c[1];
            if (fl == 2 && i == 4 && st.doors != 2 && R.cmds.size() > 1) {   // its first piece only once door 9:0x26 is open
                j0 = 1;
                cnt = R.cmds[1].c[1];
            }
            for (size_t j = j0; j < j0 + cnt && j < R.cmds.size(); j++) {
                const UiMapCmd& C = R.cmds[j];
                const int x = s16(C.c + 4) + F.ox, y = s16(C.c + 6) + F.oy, w = C.c[2], h = C.c[3];
                switch (C.c[0]) {
                    case 0: poly(C.pt, 3, fc, fill); break;
                    case 1: poly(C.pt, 4, fc, fill); break;
                    case 3: {
                        const uint32_t lc = color("room_lines");
                        for (int k = 0; k < 3; k++) line(C.pt[k][0], C.pt[k][1], C.pt[k + 1][0], C.pt[k + 1][1], lc, "room_lines");
                        break;
                    }
                    case 4: line(x, y, x, y + 8, color(door), door); break;
                    case 20: line(x, y, x + 4, y, color(door), door); break;
                    case 6:
                    case 7: {
                        const uint32_t hc = color("room_hatch");
                        if (C.c[0] == 7)
                            for (int k = 0; k < w; k += 2) line(x + k, y, x + k, y + h, hc, "room_hatch");
                        else
                            for (int k = 0; k < h; k += 4) line(x, y + k, x + w, y + k, hc, "room_hatch");
                        const int q[4][2] = {{x, y}, {x + w, y}, {x, y + h}, {x + w, y + h}};
                        poly(q, 4, fc, fill);
                        break;
                    }
                    case 8: rect(x, y, w, h, color("room_blocks"), "room_blocks"); break;
                    case 9:
                        if (seen) sprite(s.data->at.mark_save, s16(C.c + 4), s16(C.c + 6), 0x2D, 0x7D78, color("mark_save_tint"), 2, "mark_save_tint");
                        break;
                    default: break;
                }
            }
        }
    }
};

struct Canvas {
    int k = 1, W = 0, H = 0;
    std::vector<uint32_t>& px;
    const UiMapSrc& s;
    std::map<uint64_t, std::vector<uint32_t>> win;   // decoded windows of the parts

    void put(int x, int y, uint32_t c, int a = 255) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        uint32_t& d = px[(size_t)y * W + x];
        if (a >= 255) d = c | 0xFF000000u;
        else d = rgba((ch(c, 0) * a + ch(d, 0) * (255 - a)) / 255, (ch(c, 8) * a + ch(d, 8) * (255 - a)) / 255, (ch(c, 16) * a + ch(d, 16) * (255 - a)) / 255);
    }
    static uint32_t from_rgb(uint32_t c) { return rgba(ch(c, 16), ch(c, 8), ch(c, 0)); }
    void block(int mx, int my, uint32_t c) {   // a menu pixel
        for (int y = my * k; y < (my + 1) * k; y++)
            for (int x = mx * 2 * k; x < (mx + 1) * 2 * k; x++) put(x, y, c);
    }
    const std::vector<uint32_t>& window(const Prim& q) {
        const uint64_t key = (uint64_t)q.tp << 48 | (uint64_t)q.cl << 32 | (uint64_t)q.u << 24 | (uint64_t)q.v << 16 | (uint64_t)q.tw << 8 | (uint64_t)q.th;
        auto it = win.find(key);
        if (it != win.end()) return it->second;
        std::vector<uint32_t>& w = win[key];
        s.vram->decode_rect(q.tp, clut_x(q.cl), clut_y(q.cl), q.u, q.v, q.tw, q.th, w);
        return w;
    }
    void textured(const Prim& q) {
        const UiPic* pic = nullptr;
        if (q.rep && s.pics) {
            auto it = s.pics->find(q.rep->id);
            if (it != s.pics->end() && it->second.w > 0 && it->second.h > 0) pic = &it->second;
        }
        const std::vector<uint32_t>& w = window(q);
        const int ox0 = (int)std::floor(q.x0 * 2 * k), ox1 = (int)std::ceil(q.x1 * 2 * k);
        const int oy0 = (int)std::floor(q.y0 * k), oy1 = (int)std::ceil(q.y1 * k);
        const int tr = ch(q.col, 16), tg = ch(q.col, 8), tb = ch(q.col, 0);
        for (int oy = std::max(0, oy0); oy < std::min(H, oy1); oy++) {
            const float my = (oy + 0.5f) / k;
            if (my < q.y0 || my >= q.y1) continue;
            const float tv = (my - q.y0) * q.dv;
            for (int ox = std::max(0, ox0); ox < std::min(W, ox1); ox++) {
                const float mx = (ox + 0.5f) / (2 * k);
                if (mx < q.x0 || mx >= q.x1) continue;
                const float tu = mx - q.x0;
                uint32_t c;
                if (pic) {   // the mod's picture over the element's window (as the game's textures\index.txt)
                    const float fu = (q.u + tu - q.rep->u) / q.rep->w, fv = (q.v + tv - q.rep->v) / q.rep->h;
                    const int ix = std::clamp((int)(fu * pic->w), 0, pic->w - 1), iy = std::clamp((int)(fv * pic->h), 0, pic->h - 1);
                    c = pic->px[(size_t)iy * pic->w + ix];
                } else {
                    const int ix = std::clamp((int)tu, 0, q.tw - 1), iy = std::clamp((int)tv, 0, q.th - 1);
                    c = w[(size_t)iy * q.tw + ix];
                }
                const int a = ch(c, 24);
                if (!a) continue;
                put(ox, oy, rgba(ch(c, 0) * tr / 128, ch(c, 8) * tg / 128, ch(c, 16) * tb / 128), a);
            }
        }
    }
    // a triangle of the menu: the output pixels whose middles are in it; shade - the corners' colors
    void tri(const float (&p)[3][2], const uint32_t* cols, bool shade) {
        float X[3], Y[3];
        for (int i = 0; i < 3; i++) {
            X[i] = p[i][0] * 2 * k;
            Y[i] = p[i][1] * k;
        }
        const float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
        if (std::fabs(area) < 1e-6f) return;
        const int y0 = std::max(0, (int)std::floor(std::min({Y[0], Y[1], Y[2]}))), y1 = std::min(H - 1, (int)std::ceil(std::max({Y[0], Y[1], Y[2]})));
        const uint32_t flat = from_rgb(cols[0]);
        for (int y = y0; y <= y1; y++) {   // a row: where its middle line crosses the edges
            const float py = y + 0.5f;
            float xl = 1e30f, xr = -1e30f;
            for (int e = 0; e < 3; e++) {
                const int a = e, b = (e + 1) % 3;
                if (Y[a] == Y[b] || (py < Y[a] && py < Y[b]) || (py > Y[a] && py > Y[b])) continue;
                const float x = X[a] + (py - Y[a]) * (X[b] - X[a]) / (Y[b] - Y[a]);
                xl = std::min(xl, x);
                xr = std::max(xr, x);
            }
            if (xl > xr) continue;
            const int xa = std::max(0, (int)std::ceil(xl - 0.5f)), xb = std::min(W - 1, (int)std::floor(xr - 0.5f));
            for (int x = xa; x <= xb; x++) {
                if (!shade) {
                    put(x, y, flat);
                    continue;
                }
                const float px = x + 0.5f;
                const float w0 = std::clamp(((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) / area, 0.0f, 1.0f);
                const float w1 = std::clamp(((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) / area, 0.0f, 1.0f);
                const float w2 = std::max(0.0f, 1.0f - w0 - w1);
                put(x, y, rgba((int)(ch(cols[0], 16) * w0 + ch(cols[1], 16) * w1 + ch(cols[2], 16) * w2),
                               (int)(ch(cols[0], 8) * w0 + ch(cols[1], 8) * w1 + ch(cols[2], 8) * w2),
                               (int)(ch(cols[0], 0) * w0 + ch(cols[1], 0) * w1 + ch(cols[2], 0) * w2)));
            }
        }
    }
    void draw(const Prim& q) {
        switch (q.kind) {
            case 0: textured(q); break;
            case 1: {
                const float a[3][2] = {{q.p[0][0], q.p[0][1]}, {q.p[1][0], q.p[1][1]}, {q.p[2][0], q.p[2][1]}};
                tri(a, &q.col, false);
                if (q.n == 4) {   // the GPU's quad: 0 1 2, then 1 2 3
                    const float b[3][2] = {{q.p[1][0], q.p[1][1]}, {q.p[2][0], q.p[2][1]}, {q.p[3][0], q.p[3][1]}};
                    tri(b, &q.col, false);
                }
                break;
            }
            case 2: {   // both ends drawn
                int x0 = (int)q.x0, y0 = (int)q.y0;
                const int x1 = (int)q.x1, y1 = (int)q.y1, dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
                int e = dx + dy;
                const uint32_t c = from_rgb(q.col);
                for (int guard = 0; guard < 4096; guard++) {
                    block(x0, y0, c);
                    if (x0 == x1 && y0 == y1) break;
                    const int e2 = 2 * e;
                    if (e2 >= dy) { e += dy; x0 += sx; }
                    if (e2 <= dx) { e += dx; y0 += sy; }
                }
                break;
            }
            case 3:
                for (int y = (int)q.y0; y < (int)q.y1; y++)
                    for (int x = (int)q.x0; x < (int)q.x1; x++) block(x, y, from_rgb(q.col));
                break;
            case 4: {
                const float a[3][2] = {{q.p[0][0], q.p[0][1]}, {q.p[1][0], q.p[1][1]}, {q.p[2][0], q.p[2][1]}};
                tri(a, q.gc, true);
                break;
            }
            default: break;
        }
    }
};

}  // namespace

bool ui_map_draw(const UiMapSrc& s, const UiMapState& st0, int k, std::vector<uint32_t>& out, std::vector<UiHit>* hits, std::string* why) {
    k = std::clamp(k, 1, 8);
    const int W = 640 * k, H = 480 * k;
    out.assign((size_t)W * H, 0xFF000000u);
    if (hits) hits->clear();
    if (!s.vram || !s.core || !s.data || !s.data->ok || s.data->floors.size() != 7) {
        if (why) *why = s.data && !s.data->why.empty() ? s.data->why : "the game's map is not read";
        return false;
    }
    UiMapState st = st0;
    st.floor = std::clamp(st.floor, 0, 6);
    const UiMapData& D = *s.data;
    const UiMapFloor& F = D.floors[(size_t)st.floor];
    Build b{s, st};
    // func_8006CF90, the page: the legend (layer 1)
    b.layer = 1;
    b.rect(226, 300, 7, 14, b.color("target"), "target");
    b.rect(226, 325, 7, 14, b.color("here"), "here");
    b.sprite(D.at.save_line, 235, 275, 0x2D, 0x7D78, 0x808080, 2);
    b.sprite(D.at.mark_save, 225, 275, 0x2D, 0x7D78, b.color("mark_save_tint"), 2, "mark_save_tint");
    b.sprite(D.at.destination, 235, 300, 0x2D, 0x7D78, 0x808080, 2);
    b.sprite(D.at.your_position, 235, 325, 0x2D, 0x7D78, 0x808080, 2);
    // func_8006D690: the floor's name, the compass on her floor, the arrows (a floor open before / after in the list)
    b.text(F.name_x, F.name_y, F.text, b.color("floor_name"), D.glyph_w);
    const int her = st.here >= 0 ? ui_map_floor_of(D, st.here) : -1;
    if (her == st.floor) b.compass(F);
    auto open = [&](int f) { return st.seen >= 1 || f == her; };
    bool up = false, down = false;
    for (int f = st.floor - 1; f >= 0 && !up; f--) up = open(f);
    for (int f = st.floor + 1; f < 7 && !down; f++) down = open(f);
    if (up) b.sprite(D.at.arrow_up, 103, 30, 0x3D, 0x7D79, b.color("floor_arrows"), 2, "floor_arrows");
    if (down) b.sprite(D.at.arrow_down, 103, 415, 0x3D, 0x7D79, b.color("floor_arrows"), 2, "floor_arrows");
    // func_8006D848: the rooms
    b.rooms(st.floor, F);
    // the page's background (layer 4: behind everything)
    b.layer = 4;
    b.sprite(D.at.background, 146, 192, 0x2D, 0x7D70, 0x808080, 2);
    // func_80067F60: the inventory's frame (layer 3; func_800669EC calls it while a tab is chosen and after the page of tab 0 or 1: ITEM, EQUIP)
    if (st.inventory) {
        b.layer = 3;
        b.sprite(D.at.tabs, 252, 28, 0x3D, 0x7D79, 0x808080, 2);
        for (int i = 0; i < 5; i++)
            b.sprite(D.at.plate, 250, 22 + 38 * i, 0x3D, 0x7D79, i == st.tab ? b.color("tab_picked") : 0x808080, 2, i == st.tab ? "tab_picked" : nullptr);
        b.sprite(D.at.name, 252, 356, 0x3D, 0x7D70, 0x808080, 2);
        b.sprite(D.at.portrait, 244, 230, 0xAD, 0x7D7C, 0x808080, 2);
        b.sprite(D.at.background, 146, 192, 0x2D, 0x7D70, 0x808080, 2);
    }
    // the GPU's order: the higher layer first; in a layer, what was linked last first
    std::stable_sort(b.prims.begin(), b.prims.end(), [](const Prim& a, const Prim& c) { return a.layer != c.layer ? a.layer > c.layer : a.seq > c.seq; });
    Canvas cv{k, W, H, out, s, {}};
    for (const Prim& q : b.prims) {
        cv.draw(q);
        if (!hits || (q.id.empty() && q.id2.empty())) continue;
        UiHit h;
        h.id = q.id;
        h.id2 = q.id2;
        if (q.kind == 1 || q.kind == 4) {
            const int n = q.kind == 1 ? q.n : 3;
            float a = 1e9f, bb = 1e9f, c = -1e9f, d = -1e9f;
            for (int i = 0; i < n; i++) {
                a = std::min(a, q.p[i][0]);
                bb = std::min(bb, q.p[i][1]);
                c = std::max(c, q.p[i][0]);
                d = std::max(d, q.p[i][1]);
            }
            h.x0 = (int)a, h.y0 = (int)bb, h.x1 = (int)c, h.y1 = (int)d;
        } else if (q.kind == 2) {
            h.x0 = (int)std::min(q.x0, q.x1), h.y0 = (int)std::min(q.y0, q.y1);
            h.x1 = (int)std::max(q.x0, q.x1) + 1, h.y1 = (int)std::max(q.y0, q.y1) + 1;
        } else {
            h.x0 = (int)std::floor(q.x0), h.y0 = (int)std::floor(q.y0), h.x1 = (int)std::ceil(q.x1), h.y1 = (int)std::ceil(q.y1);
        }
        hits->push_back(std::move(h));
    }
    return true;
}

void ui_map_load_mod(const fs::path& mods, std::map<std::string, UiPic>& pics, UiColors& cols) {
    pics.clear();
    cols.clear();
    std::error_code ec;
    for (int set = 0; set < 2; set++) {   // 16.12.2026 (S150): the map's pictures, then the items' icons (their own folder)
        const fs::path dir = set ? ui_icons_dir(mods) : ui_map_dir(mods);
        if (!fs::is_directory(dir, ec)) continue;
        for (auto& t : set ? ui_icon_textures() : ui_map_textures()) {
            const fs::path p = dir / (std::string(t.id) + ".png");
            if (!fs::is_regular_file(p, ec)) continue;
            int w = 0, h = 0, n = 0;
            unsigned char* px = stbi_load(path_u8(p).c_str(), &w, &h, &n, 4);
            if (!px) continue;
            UiPic& q = pics[t.id];
            q.w = w;
            q.h = h;
            q.px.resize((size_t)w * h);
            memcpy(q.px.data(), px, q.px.size() * 4);
            stbi_image_free(px);
        }
    }
    const fs::path dir = ui_map_dir(mods);
    if (fs::is_directory(dir, ec)) ui_colors_read(dir / "colors.txt", cols);
}

// ---------------------------------------------------------------- the CLI: uimap <image> <out.png> [key=value ...]
int ui_map_cli(Disc& d, int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "uimap <image> <out.png> [floor=0..6] [seen=0..2] [here=SRR] [target=SRR] [doors=0..2] [mark=0..3] [facing=N] [frame=N] "
                     "[inventory=1] [scale=1..4] [mods=<folder>] [hits=1] [export=<folder>] [index=1] [list=1]\n";
        return 2;
    }
    UiMapState st;
    int k = 1;
    bool show_hits = false, show_index = false, show_list = false;
    fs::path mods, exp;
    for (int i = 4; i < argc; i++) {
        const std::string a = argv[i];
        const size_t eq = a.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = a.substr(0, eq), val = a.substr(eq + 1);
        const int iv = (int)strtol(val.c_str(), nullptr, (key == "here" || key == "target") ? 16 : 10);
        if (key == "floor") st.floor = iv;
        else if (key == "seen") st.seen = iv;
        else if (key == "here") st.here = iv;
        else if (key == "target") st.target = iv;
        else if (key == "doors") st.doors = iv;
        else if (key == "mark") st.mark = iv;
        else if (key == "facing") st.facing = iv;
        else if (key == "frame") st.frame = iv;
        else if (key == "scale") k = iv;
        else if (key == "mods") mods = u8path(val);
        else if (key == "hits") show_hits = iv != 0;
        else if (key == "inventory") st.inventory = iv != 0;
        else if (key == "export") exp = u8path(val);       // every picture as the game has it, <id>.png (as the studio's Export)
        else if (key == "index") show_index = iv != 0;     // the lines Convert all would add to textures\index.txt for mods=
        else if (key == "list") show_list = iv != 0;       // (S191) the pictures' windows, the floors' names as the game's letters
    }
    const UiMapData& data = ui_map_data();   // (S191) read as the image was opened (cli_main.cpp)
    if (!data.ok) {
        std::cerr << "uimap: " << data.why << "\n";
        return 1;
    }
    if (show_list) {
        for (auto& t : ui_map_textures()) std::cout << strfmt("  picture %s: %03x %04x %d,%d %dx%d (%s)\n", t.id, t.tpage, t.clut, t.u, t.v, t.w, t.h, t.name);
        for (auto& F : data.floors) {
            std::cout << "  floor " << F.name << ": " << F.recs.size() << " rooms, letters";
            for (uint16_t c : F.text) std::cout << strfmt(" %X", (c & 0x3FF) >> 1);
            std::cout << "\n";
        }
    }
    Vram v;
    RamBlock core;
    std::string why;
    if (!ui_map_vram(d, v, core, &why)) {
        std::cerr << "uimap: " << why << "\n";
        return 1;
    }
    std::map<std::string, UiPic> pics;
    UiColors cols;
    if (!mods.empty()) ui_map_load_mod(mods, pics, cols);
    UiMapSrc s;
    s.vram = &v;
    s.core = &core;
    s.data = &data;
    s.pics = &pics;
    s.colors = &cols;
    std::vector<uint32_t> px;
    std::vector<UiHit> hits;
    if (!ui_map_draw(s, st, k, px, &hits, &why)) {
        std::cerr << "uimap: " << why << "\n";
        return 1;
    }
    if (!write_png(u8path(argv[3]), 640 * std::clamp(k, 1, 8), 480 * std::clamp(k, 1, 8), px.data())) {
        std::cerr << "uimap: cannot write " << argv[3] << "\n";
        return 1;
    }
    const UiMapFloor& F = data.floors[(size_t)std::clamp(st.floor, 0, 6)];
    std::cout << "uimap: floor " << st.floor << " \"" << F.name << "\": " << F.recs.size() << " rooms, " << hits.size() << " elements drawn, mod: "
              << pics.size() << " pictures, " << cols.size() << " colors -> " << argv[3] << "\n";
    if (show_hits) {
        std::cout << "  rooms (key, kind):";
        for (auto& r : F.recs) std::cout << strfmt(" %03X/%d", r.key, r.kind);
        std::cout << "\n";
        for (auto& h : hits) std::cout << "  " << h.id << (h.id2.empty() ? "" : " / " + h.id2) << "  " << h.x0 << "," << h.y0 << " .. " << h.x1 << "," << h.y1 << "\n";
    }
    if (!exp.empty()) {
        std::error_code ec;
        fs::create_directories(exp, ec);
        int n = 0;
        for (auto& t : ui_map_textures()) {
            std::vector<uint32_t> tp;
            ui_tex_pixels(v, t, tp);
            if (write_png(exp / (std::string(t.id) + ".png"), t.w, t.h, tp.data())) n++;
        }
        std::cout << "uimap: " << n << " of " << ui_map_textures().size() << " pictures -> " << path_u8(exp) << "\n";
    }
    if (show_index && !mods.empty()) {
        std::string lines;
        std::vector<std::string> notes;
        const int n = ui_map_index_lines(d, mods, lines, notes);
        for (auto& s2 : notes) std::cout << "uimap: " << s2 << "\n";
        std::cout << "uimap: " << n << " index lines\n" << lines;
    }
    return 0;
}

}  // namespace dc
