// 21.11.2026 (the player: "people want to replace the game's interface... the map is drawn half procedurally - make it its
// elements, each to replace and to see the result; the same for every icon of the game; a section of the studio: the UI
// elements, the map and its elements, sorted by folders and groups, named right"). 25.12.2026 (S191, GitHub issue 39: the section on
// the Spanish disc): on every disc of the game - the functions named below are found in its program by their shape, every address is
// taken from their code, a picture's window from the disc's own sprites (ui_map_open). Stage 1 - the inventory's MAP screen as
// the game's code draws it (SLUS_009.22 of USA v1.1: func_8006CF90 the page, func_80067F60 the inventory's frame,
// func_8006D690 the floor, func_8006D848 the rooms, func_8006AD34 the sprites, func_80067D2C the letters; the whole map of the
// code: WORK_2026-11-21_UI\ui_elements.md), drawn here in software, and what it is made of: the pictures of CORE.DAT
// (CORE00.DAT: the portrait) and the colors the code paints with. A picture replaced: <mods>\textures\ui\map\<id>.png (any
// size, over the element's window: Convert all puts it into textures\index.txt, as any texture of the game); the colors:
// colors.txt in the same folder (the game's side reads it).
#pragma once
#include <array>
#include <map>
#include <string>
#include <vector>
#include "core.h"
#include "script.h"

namespace dc {

struct ConvertReport;
struct ExportLog;

// a picture of the screen: a window of a page of video memory, as the game's sprites take it
struct UiTex {
    const char* id;        // its file: <id>.png
    const char* group;     // Background, Frame, Legend, Floor, Compass, Marks, Letters
    const char* name;      // as the studio lists it
    const char* tip;       // what the game draws it as, where
    uint16_t tpage, clut;  // the page as the GPU has it (x / 64, y / 256, depth) and the palette
    int u, v, w, h;        // the window
    const char* file;      // the game's file the picture comes from
};
const std::vector<UiTex>& ui_map_textures();   // (S191) as the image open draws them (ui_map_open); USA v1.1's while none is
const UiTex* ui_map_texture(const std::string& id);
void ui_map_textures_set(std::vector<UiTex> list);   // (S191) none - USA v1.1's
std::string ui_pic_of(const std::string& id);        // (S191) a further part of a picture (<id>_2, _3: another disc's) - the picture's id
// 16.12.2026 (S150, the player: "where are the icons of the weapons... the ammo, the items - the mini icons of the weapon switch
// and of the inventory"; "yes, add the icons"): the items' icons - func_8006795C(x, y, N) draws descriptor N of the 12 at
// 0x8001948C (SLUS): one 16x16 window of page 0x2D, palette 0x7D72 (CORE.DAT) each. N of an item: the high nibble of byte 0 of
// its record (0x800A576C); 9 and 10 func_8006CAA4 draws itself. The ME weapon switch draws the weapons' and the ammo's. A
// picture replaced: <mods>\textures\ui\icons\<id>.png (any size), into textures\index.txt as the map's
const std::vector<UiTex>& ui_icon_textures();                       // in the order of N
const UiTex* ui_icon_texture(const std::string& id);
const UiTex* ui_any_texture(const std::string& id);                 // a picture of the map screen or an icon
int ui_icon_number(const std::string& id);                          // its N (-1: not an icon)

// a color the code paints with; one that pulses has two ends (func_80071C50: 16 frames from one to the other, 16 back)
struct UiColor {
    const char* id;
    const char* group;
    const char* name;
    const char* tip;
    uint32_t game[2];      // 0xRRGGBB as the game has it; [1] - the pulse's other end (= [0] for a steady one)
    bool pulse;
    const char* code;      // where the code has it (for the game's side)
};
const std::vector<UiColor>& ui_map_colors();
const UiColor* ui_map_color(const std::string& id);
// a mod's colors: id -> both ends (0xRRGGBB). colors.txt: "id = #RRGGBB" or "id = #RRGGBB #RRGGBB" (a pulse); "#" first - a
// note. Ids it does not know are left out (why: which)
using UiColors = std::map<std::string, std::array<uint32_t, 2>>;
bool ui_colors_read(const fs::path& p, UiColors& out, std::string* why = nullptr);
bool ui_colors_write(const fs::path& p, const UiColors& cols);   // only those not as the game has them; none left - removed
std::array<uint32_t, 2> ui_color_of(const UiColors* mod, const std::string& id);   // the mod's, else the game's

// the floors of the map as the program has them (func_8006D848's tables)
struct UiMapCmd {
    uint8_t c[8] = {};      // the command: type, count (the first), w, h / flags, then 4 vertex numbers or s16 x, y
    int pt[4][2] = {};      // types 0, 1, 3: its vertices with the floor's origin
};
struct UiMapRec {
    int key = 0, kind = 0, seen_bit = 0;   // 0xSRR; 1 - drawn only while she is in it, 2 - only visited or the dot's
    std::vector<UiMapCmd> cmds;            // all the record has (the count of the first, or of the second for its special case)
};
struct UiMapFloor {
    int ox = 0, oy = 0;                    // the origin of the floor
    std::vector<UiMapRec> recs;
    std::vector<uint16_t> text;            // its name (message 0x110 + floor) as the game's letters
    std::string name;                      // as the studio lists it: USA v1.1's words (a translation draws its letters over any codes)
    int name_x = 0, name_y = 0, comp_x = 0, comp_y = 0;   // where the name and the compass are
};
// 25.12.2026 (S191): the sprites of the screen in CORE.DAT's block, as the code asks for them
struct UiMapAt {
    uint32_t save_line = 0, mark_save = 0, destination = 0, your_position = 0, background = 0;   // the page
    uint32_t ring = 0, arrow_up = 0, arrow_down = 0, dot = 0;                                   // the compass, the floor, the rooms
    uint32_t tabs = 0, plate = 0, name = 0, portrait = 0;                                       // the inventory's frame
};
struct UiMapData {
    std::vector<UiMapFloor> floors;        // 7: Facility 1F, 2F, B1, Outdoors, Outdoors B1, Facility B2, B3
    uint8_t glyph_w[512] = {};             // the letters' widths (0x80098EC0, by the code's number >> 1); the Japanese program: 14 each
    int needle[3][2] = {};                 // the compass's needle: x, z of its corners (0x80019508)
    UiMapAt at;
    bool ok = false;
    std::string why;
};
// the destination dot: Dr. Kirk's place. The item Pulse Receiver (0x58), used in the inventory, opens the map on one of four rooms, as the
// story goes (8006C550..8006C664): that room is the destination then, the dot is drawn on its floor (8006D94C)
struct UiMapDot { int room, x, y; };
const UiMapDot* ui_map_dot(int n);   // 0..3; none for another number
bool ui_map_read(const ExeImage& x, UiMapData& d);   // any version's program, a packed one too (exe_unpack)
// 25.12.2026 (S191): after load_exe - the map of the image open, its pictures (ui_map_textures)
void ui_map_open(Disc& d);
const UiMapData& ui_map_data();
int ui_map_floor_of(const UiMapData& d, int key);   // the floor a room is drawn on (-1 none)

// what the screen shows (the game's state for it)
struct UiMapState {
    int floor = 0;
    int seen = 2;       // 0 - nothing visited, the floor's map not found; 1 - its map found; 2 - every room visited
    int here = -1;      // her room 0xSRR (-1: none; the compass shows on her floor only)
    int target = -1;    // the destination 0xSRR (-1: none)
    int doors = 0;      // 0 locked, 1 its key found (pulses), 2 opened
    int mark = -1;      // the destination dot: 0..3 (ui_map_dot; its room is the destination then, whatever target is), -1 none
    int frame = 0;      // the pulses' frame
    int facing = 0;     // her facing, 4096 a turn (the compass's needle)
    int tab = 2;        // the inventory's tab picked (0 ITEM, 1 EQUIP, 2 MAP, 3 MIX, 4 EXIT)
    bool inventory = false;   // the inventory's frame too (tabs, portrait): while a tab is picked; on the map itself (and by
                              // the map button) the game leaves it out
};
struct UiPic { int w = 0, h = 0; std::vector<uint32_t> px; };   // RGBA (bytes R, G, B, A)
struct UiMapSrc {
    const Vram* vram = nullptr;                          // CORE.DAT, CORE00.DAT over it
    const RamBlock* core = nullptr;                      // CORE.DAT's block at 0x80180000: the sprites' parts
    const UiMapData* data = nullptr;
    const std::map<std::string, UiPic>* pics = nullptr;  // the mod's pictures by id
    const UiColors* colors = nullptr;                    // the mod's colors
};
// where an element is drawn (menu pixels: 320 x 480 lines), in the order drawn: id - the picture or color, id2 - the color
// that tints that picture
struct UiHit { std::string id, id2; int x0 = 0, y0 = 0, x1 = 0, y1 = 0; };
// the screen into rgba: 640k x 480k, square pixels (a menu pixel is 2k wide, k high)
bool ui_map_draw(const UiMapSrc& s, const UiMapState& st, int k, std::vector<uint32_t>& rgba, std::vector<UiHit>* hits,
                 std::string* why = nullptr);
// a picture element's window decoded (RGBA), as Export writes it and as Convert all compares the mod's with
void ui_tex_pixels(const Vram& v, const UiTex& t, std::vector<uint32_t>& rgba);
// the video memory and the sprites' block the screen is drawn from (CORE.DAT, CORE00.DAT over it)
bool ui_map_vram(Disc& d, Vram& v, RamBlock& core, std::string* why = nullptr);
// the mod's textures\ui\map: its pictures and colors
fs::path ui_map_dir(const fs::path& mods);
fs::path ui_icons_dir(const fs::path& mods);                        // (S150) <mods>\textures\ui\icons
fs::path ui_tex_dir(const fs::path& mods, const std::string& id);   // (S150) its picture's folder: ui\icons or ui\map
void ui_map_load_mod(const fs::path& mods, std::map<std::string, UiPic>& pics, UiColors& cols);
// Convert all: the changed pictures of ui\map and (S150) ui\icons into textures\index.txt (lines added to what convert_textures
// wrote); the mod's pictures (ui_map_load_mod): of both folders, by their ids
int ui_map_index_lines(Disc& d, const fs::path& mods, std::string& lines, std::vector<std::string>& notes);
void convert_ui_textures(Disc& d, const fs::path& mods, ConvertReport& rep, ExportLog* log);   // after convert_textures
// the command line: uimap <image> <out.png> [floor= seen= here= target= doors= mark= facing= frame= scale= mods= hits= list=]
int ui_map_cli(Disc& d, int argc, char** argv);

}  // namespace dc
